// Drawing on its own thread. The main thread writes its OpenGL calls into a ring; the render thread owns the
// context and carries them out, at most one picture behind. g_real[] points at the recorders made by gen.py.
// Known state is answered from a copy kept here; any other question makes both threads wait for each other.
#pragma once

namespace rt
{
    using U = unsigned;

    // sizes in 4-byte units. A command: number | length << 12, arguments, copied data
    enum
    {
        RING = 1 << 23,
        CHUNK = 1024,
        MOST = 1 << 19,
        C_PAD = 4095,
        C_SYNC = 4094,
        C_CALL = 4093,
        C_STD = 4092,
        C_SWAP = 4091,
        C_ERR = 4090 // glGetError; the game gets the answer a picture late
    };

    static_assert(NFUNC < C_ERR, "command numbers");
    static void* tru[NFUNC];
    static bool ready;
    static volatile bool want;
    // the thread being recorded; 0: drawing is where it always was
    static volatile DWORD owner;
    // W, published, consumed: counted from the start, never reset
    static U *ring, *wp, *limit, *unpublished, W;
    static volatile U published, consumed;
    static HANDLE ring_event, main_event, thread;
    static volatile LONG render_sleeps, main_sleeps;
    static volatile U sync_asked, sync_answered, shown;
    static U swaps;
    static volatile u64 answers[8];
    static volatile LONG err;
    static HMODULE sysgl;
    static HDC dc;
    static HGLRC rc;
    static BOOL(__stdcall* sys_make_current)(HDC, HGLRC);
    static HDC(__stdcall* sys_current_dc)();
    static HGLRC(__stdcall* sys_current_rc)();
    static PROC(__stdcall* true_gpa)(LPCSTR);

    static struct
    {
        U pics, cmds, stops, starts;
        u64 bytes, tstop, tswap, idle, begun;
    } cn;

    static U nstop[NFUNC];
    static volatile u64 idle;
    static volatile U ncmd;

    static __forceinline bool here()
    {
        return __readfsdword(0x24) == owner;
    }

    extern void* const rec[NFUNC];
    extern const unsigned char na[NFUNC];

    // waits for the render thread. If that takes suspiciously long, it may itself be waiting for our window to answer
    template <class F>
    static void wait_until(F ok)
    {
        if (ok())
            return;
        for (int i = 0; i < 1500; i++)
        {
            _mm_pause();
            if (ok())
                return;
        }
        DWORD t = GetTickCount();
        while (!ok())
        {
            main_sleeps = 1;
            _mm_mfence();
            if (ok())
                break;
            WaitForSingleObject(main_event, 2);
            if (GetTickCount() - t > 1000)
            {
                MSG m;
                PeekMessageA(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
            }
        }
        main_sleeps = 0;
    }

    static void publish()
    {
        W += static_cast<U>(wp - unpublished);
        unpublished = wp;
        _InterlockedExchange(reinterpret_cast<volatile long*>(&published), W);
        if (render_sleeps)
            SetEvent(ring_event);
    }

    // publishes what is written and makes room for n in one piece
    static __declspec(noinline) void make_room(U n)
    {
        publish();
        U at = W & (RING - 1), left = RING - at;
        auto wait_space = [](U k)
        {
            wait_until([=] { return RING - (W - consumed) >= k; });
        };
        if (left < n)
        {
            wait_space(left);
            ring[at] = C_PAD | left << 12;
            wp = unpublished = ring;
            W += left;
            left = RING;
        }
        else
            wp = unpublished = ring + at;
        U k = min(left, max(n, static_cast<U>(CHUNK)));
        wait_space(k);
        limit = wp + k;
    }

    static __forceinline void room(U n)
    {
        if (static_cast<U>(limit - wp) < n)
            make_room(n);
    }

    static __forceinline U* put(U id, U n)
    {
        room(n);
        U* p = wp;
        wp += n;
        *p = id | n << 12;
        return p + 1;
    }

    // full stop: everything so far is carried out; returns the result of the last call
    static u64 sync(U id)
    {
        U* p = put(C_SYNC, 2);
        U me = ++sync_asked;
        p[0] = me;
        publish();
        u64 t = __rdtsc();
        wait_until([=] { return static_cast<int>(sync_answered - me) >= 0; });
        cn.tstop += __rdtsc() - t;
        cn.stops++;
        if (id < NFUNC)
            nstop[id]++;
        return answers[me & 7];
    }

    // runs our own drawing code on the render thread, in its turn
    static void run(void (*f)(U), U a)
    {
        if (!here())
        {
            f(a);
            return;
        }
        U* p = put(C_CALL, 3);
        p[0] = reinterpret_cast<U>(f);
        p[1] = a;
    }

    // Pictures too big for the ring wait in copies of their own, 64 MB at most: memory is short while the game loads.
    static volatile long held;

    static void* big(const void* from, U n)
    {
        if (n > 40u << 20)
            return nullptr;
        if (held && held + n > 64u << 20)
        {
            publish();
            wait_until([=] { return !held || held + n <= 64u << 20; });
        }
        U* c = static_cast<U*>(VirtualAlloc(nullptr, n + 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!c)
            return nullptr;
        *c = n;
        c += 1024;
        __try
        {
            memcpy(c, from, n);
        }
        __except (1)
        {
            VirtualFree(c - 1024, 0, MEM_RELEASE);
            return nullptr;
        }
        _InterlockedExchangeAdd(&held, n);
        return c;
    }

    // The driver keeps a copy of every picture and list until the card has it, and never gives that memory back.
    // So while many are sent, wait for the card every 24 MB.
    static U uploaded;

    static void pace_upload(U n)
    {
        if ((uploaded += n) > 24u << 20)
        {
            uploaded = 0;
            (static_cast<void(__stdcall*)()>(tru[F_glFinish]))();
        }
    }

    static void unbig(U c)
    {
        U* p = reinterpret_cast<U*>(c) - 1024;
        pace_upload(*p);
        _InterlockedExchangeAdd(&held, -static_cast<long>(*p));
        VirtualFree(p, 0, MEM_RELEASE);
        if (main_sleeps)
            SetEvent(main_event);
    }

    static u64 call_there(void* f, U n, const U* a)
    {
        U* p = put(C_STD, 3 + n);
        p[0] = reinterpret_cast<U>(f);
        p[1] = n;
        memcpy(p + 2, a, n * 4);
        return sync(~0u);
    }

    // calls f with n arguments of 4 bytes
    static u64 call(void* f, U n, const U* a)
    {
#define T(...) return reinterpret_cast<u64(__stdcall*)(__VA_ARGS__)>(f)
        switch (n)
        {
        case 0:
            T()();
        case 1:
            T(U)(a[0]);
        case 2:
            T(U, U)(a[0], a[1]);
        case 3:
            T(U, U, U)(a[0], a[1], a[2]);
        case 4:
            T(U, U, U, U)(a[0], a[1], a[2], a[3]);
        case 5:
            T(U, U, U, U, U)(a[0], a[1], a[2], a[3], a[4]);
        case 6:
            T(U, U, U, U, U, U)(a[0], a[1], a[2], a[3], a[4], a[5]);
        case 7:
            T(U, U, U, U, U, U, U)(a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
        case 8:
            T(U, U, U, U, U, U, U, U)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
        case 9:
            T(U, U, U, U, U, U, U, U, U)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]);
        }
#undef T
        u64 r;
        __asm
        {
            mov ecx, n
            mov edx, a
            push esi
            mov esi, esp
        next: push dword ptr [edx + ecx * 4 - 4]
            dec ecx
            jnz next
            call f
            mov esp, esi
            pop esi
            mov dword ptr r, eax
            mov dword ptr r + 4, edx
        }
        return r;
    }

#include "texcache.h"

    static struct
    {
        U csr;
        unsigned short cw;
    } fpu;

    static U* volatile doing; // the command being carried out, for profile()

    static DWORD WINAPI work(void*)
    {
        U pos = consumed, count = 0, listed = pos;
        u64 result = 0;
        _mm_setcsr(fpu.csr);
        __asm { fldcw fpu.cw }
        for (;;)
        {
            U end = published;
            if (end == pos)
            {
                consumed = pos;
                doing = nullptr;
                _mm_mfence();
                if (main_sleeps)
                    SetEvent(main_event);
                u64 idle_start = __rdtsc();
                for (int i = 0; i < 1500 && published == pos; i++)
                    _mm_pause();
                while (published == pos)
                {
                    render_sleeps = 1;
                    _mm_mfence();
                    if (published == pos)
                        WaitForSingleObject(ring_event, INFINITE);
                    render_sleeps = 0;
                }
                idle += __rdtsc() - idle_start;
                continue;
            }
            for (; pos != end;)
            {
                U *p = ring + (pos & (RING - 1)), id = *p & 4095, n = *p >> 12;
                doing = p++;
                if (id == F_glTexImage2D && (pace_upload(n * 4), cached_picture(p)))
                    result = 0;
                else if (id < NFUNC)
                    result = call(tru[id], na[id], p);
                else if (id == C_CALL)
                    (reinterpret_cast<void (*)(U)>(p[0]))(p[1]);
                else if (id == C_STD)
                    result = call(reinterpret_cast<void*>(p[0]), p[1], p + 2);
                else if (id == C_ERR)
                {
                    LONG x = (static_cast<LONG(__stdcall*)()>(tru[F_glGetError]))();
                    if (x)
                        err = x;
                }
                else if (id == C_SYNC)
                {
                    answers[p[0] & 7] = result;
                    _InterlockedExchange(reinterpret_cast<volatile long*>(&sync_answered), p[0]);
                    if (main_sleeps)
                        SetEvent(main_event);
                }
                else if (id == C_SWAP)
                {
                    (reinterpret_cast<BOOL(__stdcall*)(HDC)>(p[1]))(reinterpret_cast<HDC>(p[0]));
                    uploaded = 0;
                    listed = pos;
                    _InterlockedIncrement(reinterpret_cast<volatile long*>(&shown));
                    if (main_sleeps)
                        SetEvent(main_event);
                }
                pos += n;
                if (id == F_glEndList)
                {
                    pace_upload((pos - listed) * 4);
                    listed = pos;
                }
                if (!(++count & 63))
                {
                    consumed = pos;
                    ncmd += 64;
                }
            }
        }
    }

    // What the game has set, as far as it is known, so that questions need no stop. -1: not known.
    // mode 0: not known, and neither are the matrix stacks. view_slot: number in views[]
    struct State
    {
        U list_base; // ~0: not known
        int viewport[4], view_slot;
        bool viewport_known;
        signed char depth_mask;
        U mode, unit;
        int cull, prog, fbo;
        signed char cap[128], tex[8][9];
    };

    static State S;

    struct Mat
    {
        float m[16];
        bool known;
    };

    static Mat matrices[2][64];
    static int stack_top[2], stack_size[2];

    static struct
    {
        State s;
        U mask;
    } attr[32];

    static int attr_depth;
    static unsigned char cap_slot[65536];
    static int slot_count;
    static U lmode, lcur;
    // fx[list]: what calling it changes of the above. 1: unknown
    static U** fx;
    static U* fx_buf;
    static U nfx, fx_buf_cap;
    static bool fx_unknown;

    // which questions stop, for rthread.csv
    static struct
    {
        U pname, n;
    } asks[32];

    template <class T>
    static void ask(U pname, int id, T* v)
    {
        for (auto& a : asks)
            if (a.pname == pname || !a.n)
            {
                a.pname = pname;
                a.n++;
                break;
            }
        U* p = put(id, 3);
        p[0] = pname;
        p[1] = reinterpret_cast<U>(v);
        sync(id);
    }

    static void forget_state()
    {
        State o = S;
        memset(&S, 0xff, sizeof S);
        S.viewport_known = false;
        S.mode = S.unit = 0;
        S.prog = o.prog;
        S.fbo = o.fbo;
        for (auto& s : matrices)
            for (auto& m : s)
                m.known = false;
    }

    // asks which matrix stack is in use, and how full they are
    static void stacks()
    {
        if (S.mode)
            return;
        int v = 0;
        for (auto& s : matrices)
            for (auto& m : s)
                m.known = false;
        ask(0xBA3, F_glGetIntegerv, &v);
        stack_top[0] = (v - 1) & 63;
        ask(0xBA4, F_glGetIntegerv, &v);
        stack_top[1] = (v - 1) & 63;
        ask(GL_MATRIX_MODE, F_glGetIntegerv, &v);
        S.mode = v;
        if (!stack_size[0])
        {
            ask(0xD36, F_glGetIntegerv, &v);
            stack_size[0] = min(v, 64);
            ask(0xD38, F_glGetIntegerv, &v);
            stack_size[1] = min(v, 64);
        }
    }

    static int texcap(U c)
    {
        return c == 0xde0                 ? 0
               : c == 0xde1               ? 1
               : c == 0x806f              ? 2
               : c == 0x8513              ? 3
               : c == 0x84f5              ? 4
               : c >= 0xc60 && c <= 0xc63 ? 5 + c - 0xc60
                                          : -1;
    }

    // 0: off, 1: on, -1: not known; null if it cannot be kept
    static signed char* cap(U c)
    {
        int t = texcap(c);
        if (t >= 0 && !S.unit)
        {
            int v;
            ask(0x84E0, F_glGetIntegerv, &v);
            S.unit = v - 0x84C0 + 1;
        }
        if (t >= 0)
            return S.unit <= 8 ? &S.tex[S.unit - 1][t] : nullptr;
        if (c > 0xffff)
            return nullptr;
        if (!cap_slot[c])
        {
            if (slot_count == 127)
                return nullptr;
            cap_slot[c] = ++slot_count;
        }
        return &S.cap[cap_slot[c]];
    }

    static void multiply(const float* b)
    {
        Mat& c = matrices[S.mode - GL_MODELVIEW][stack_top[S.mode - GL_MODELVIEW]];
        if (!c.known)
            return;
        float a[16];
        memcpy(a, c.m, 64);
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                c.m[i * 4 + j] = a[j] * b[i * 4] + a[4 + j] * b[i * 4 + 1] + a[8 + j] * b[i * 4 + 2] + a[12 + j] * b[i * 4 + 3];
    }

    static void matrix(U id, const U* a)
    {
        // the call was already carried out when the depth is asked for
        if (!S.mode && (id == F_glPushMatrix || id == F_glPopMatrix))
        {
            stacks();
            return;
        }
        stacks();
        if (S.mode != GL_MODELVIEW && S.mode != GL_PROJECTION)
            return;
        int s = S.mode - GL_MODELVIEW;
        Mat& c = matrices[s][stack_top[s]];
        const auto* f = reinterpret_cast<const float*>(a);
        const auto* d = reinterpret_cast<const double*>(a);
        float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        switch (id)
        {
        case F_glPushMatrix:
            if (stack_top[s] + 1 < stack_size[s])
            {
                matrices[s][stack_top[s] + 1] = c;
                stack_top[s]++;
            }
            return;
        case F_glPopMatrix:
            if (stack_top[s])
                stack_top[s]--;
            return;
        case F_glLoadIdentity:
            memcpy(c.m, m, 64);
            c.known = true;
            return;
        case F_glLoadMatrixf:
            memcpy(c.m, f + 1, 64);
            c.known = true;
            return;
        case F_glLoadMatrixd:
            for (int i = 0; i < 16; i++)
                c.m[i] = static_cast<float>(reinterpret_cast<const double*>(a + 1)[i]);
            c.known = true;
            return;
        case F_glMultMatrixf:
            memcpy(m, f + 1, 64);
            break;
        case F_glMultMatrixd:
            for (int i = 0; i < 16; i++)
                m[i] = static_cast<float>(reinterpret_cast<const double*>(a + 1)[i]);
            break;
        case F_glTranslatef:
            m[12] = f[0];
            m[13] = f[1];
            m[14] = f[2];
            break;
        case F_glTranslated:
            m[12] = static_cast<float>(d[0]);
            m[13] = static_cast<float>(d[1]);
            m[14] = static_cast<float>(d[2]);
            break;
        case F_glScalef:
            m[0] = f[0];
            m[5] = f[1];
            m[10] = f[2];
            break;
        case F_glScaled:
            m[0] = static_cast<float>(d[0]);
            m[5] = static_cast<float>(d[1]);
            m[10] = static_cast<float>(d[2]);
            break;
        case F_glRotatef:
        case F_glRotated:
        {
            double angle = id == F_glRotatef ? f[0] : d[0], x = id == F_glRotatef ? f[1] : d[1], y = id == F_glRotatef ? f[2] : d[2],
                   z = id == F_glRotatef ? f[3] : d[3], length = sqrt(x * x + y * y + z * z);
            if (length == 0)
            {
                c.known = false;
                return;
            }
            x /= length;
            y /= length;
            z /= length;
            angle *= 3.14159265358979323846 / 180;
            double sine = sin(angle), cosine = cos(angle), k = 1 - cosine;
            m[0] = static_cast<float>(x * x * k + cosine);
            m[1] = static_cast<float>(y * x * k + z * sine);
            m[2] = static_cast<float>(x * z * k - y * sine);
            m[4] = static_cast<float>(x * y * k - z * sine);
            m[5] = static_cast<float>(y * y * k + cosine);
            m[6] = static_cast<float>(y * z * k + x * sine);
            m[8] = static_cast<float>(x * z * k + y * sine);
            m[9] = static_cast<float>(y * z * k - x * sine);
            m[10] = static_cast<float>(z * z * k + cosine);
            break;
        }
        case F_glOrtho:
            m[0] = static_cast<float>(2 / (d[1] - d[0]));
            m[5] = static_cast<float>(2 / (d[3] - d[2]));
            m[10] = static_cast<float>(-2 / (d[5] - d[4]));
            m[12] = static_cast<float>(-(d[1] + d[0]) / (d[1] - d[0]));
            m[13] = static_cast<float>(-(d[3] + d[2]) / (d[3] - d[2]));
            m[14] = static_cast<float>(-(d[5] + d[4]) / (d[5] - d[4]));
            break;
        case F_glFrustum:
            m[0] = static_cast<float>(2 * d[4] / (d[1] - d[0]));
            m[5] = static_cast<float>(2 * d[4] / (d[3] - d[2]));
            m[8] = static_cast<float>((d[1] + d[0]) / (d[1] - d[0]));
            m[9] = static_cast<float>((d[3] + d[2]) / (d[3] - d[2]));
            m[10] = static_cast<float>(-(d[5] + d[4]) / (d[5] - d[4]));
            m[11] = -1;
            m[14] = static_cast<float>(-2 * d[5] * d[4] / (d[5] - d[4]));
            m[15] = 0;
            break;
        // a matrix call the game does not use
        default:
            c.known = false;
            return;
        }
        multiply(m);
    }

    static void apply(U id, const U* a);

    // applies what calling a list changes. false: not known, everything has been forgotten
    static bool apply_list(U list)
    {
        // unknown halfway: asking does not help any more, as OpenGL has already carried out the rest of the list
        U* changes = list < MAXLIST ? fx[list] : reinterpret_cast<U*>(1);
        if (!changes)
            return true;
        if (changes == reinterpret_cast<U*>(1) || !S.mode)
        {
            forget_state();
            return false;
        }
        for (U *end = changes + *changes, *p = changes + 1; p < end; p += p[1])
        {
            apply(p[0], p + 2);
            if (!S.mode)
            {
                forget_state();
                return false;
            }
        }
        return true;
    }

    // one call that changes something kept here; a: its arguments, then the copied data
    static void apply(U id, const U* a)
    {
        switch (id)
        {
        case F_glEnable:
        case F_glDisable:
        {
            if (texcap(a[0]) >= 0 && !S.unit)
            {
                for (auto& t : S.tex)
                    t[texcap(a[0])] = -1;
                return;
            }
            signed char* c = cap(a[0]);
            if (c)
                *c = id == F_glEnable;
            return;
        }
        case F_glMatrixMode:
            stacks();
            S.mode = a[0];
            return;
        case F_glActiveTexture:
        case F_glActiveTextureARB:
            S.unit = a[0] - 0x84c0 + 1;
            return;
        case F_glDepthMask:
            S.depth_mask = (a[0] & 255) != 0;
            return;
        case F_glCullFace:
            S.cull = a[0];
            return;
        case F_glViewport:
            memcpy(S.viewport, a, 16);
            S.viewport_known = g_chain != 1;
            S.view_slot = -1;
            return;
        case F_glUseProgram:
        case F_glUseProgramObjectARB:
            S.prog = a[0];
            return;
        case F_glBindFramebuffer:
        case F_glBindFramebufferEXT:
            if (a[0] != 0x8CA8)
                S.fbo = a[1];
            return;
        case F_glPushAttrib:
            if (S.mode == 0)
                stacks();
            if (attr_depth < 32)
            {
                attr[attr_depth].s = S;
                attr[attr_depth].mask = a[0];
            }
            attr_depth++;
            return;
        case F_glPopAttrib:
        {
            if (!attr_depth)
                return;
            if (--attr_depth >= 32)
            {
                forget_state();
                return;
            }
            State& old = attr[attr_depth].s;
            U mask = attr[attr_depth].mask;
            if (mask & 0x1000 && old.mode)
                S.mode = old.mode;
            if (mask & 0x800)
            {
                memcpy(S.viewport, old.viewport, 16);
                S.viewport_known = old.viewport_known;
                S.view_slot = old.view_slot;
            }
            if (mask & 0x100)
                S.depth_mask = old.depth_mask;
            if (mask & 8)
                S.cull = old.cull;
            if (mask & 0x20000)
                S.list_base = old.list_base;
            if (mask & 0x40000)
                S.unit = old.unit;
            for (int i = 0; i < 128; i++)
                if (S.cap[i] != old.cap[i])
                    S.cap[i] = mask & 0x2000 ? old.cap[i] : -1;
            for (int u = 0; u < 8; u++)
                for (int i = 0; i < 9; i++)
                    if (S.tex[u][i] != old.tex[u][i])
                        S.tex[u][i] = mask & 0x42000 ? old.tex[u][i] : -1;
            return;
        }
        case F_glCallList:
            apply_list(a[0]);
            return;
        case F_glListBase:
            S.list_base = a[0];
            return;
        // text: one list per letter
        case F_glCallLists:
        {
            U count = a[0], type = a[1], base = S.list_base;
            if (!count)
                return;
            if (type != GL_UNSIGNED_BYTE && type != GL_UNSIGNED_SHORT && type != GL_UNSIGNED_INT && type != GL_INT)
            {
                forget_state();
                return;
            }
            if (base == ~0u)
            {
                ask(0xB32, F_glGetIntegerv, &base);
                S.list_base = base;
            }
            const void* letters = a + 3;
            for (U i = 0; i < count; i++)
                if (!apply_list(base + (type == GL_UNSIGNED_BYTE    ? static_cast<const BYTE*>(letters)[i]
                                        : type == GL_UNSIGNED_SHORT ? static_cast<const WORD*>(letters)[i]
                                                                    : static_cast<const U*>(letters)[i])))
                    return;
            return;
        }
        default:
            matrix(id, a);
        }
    }

    // Coke scales the viewport, and glGet gives its numbers, not the caller's. So the render thread looks what became
    // of every rectangle; that only changes with the window.
    static struct __declspec(align(16)) View
    {
        int real[4], asked[4], fbo;
        volatile int known;
    } views[64];

    static int view_count;

    static void note_view(const U* a)
    {
        int i = 0;
        while (i < view_count && (views[i].fbo != S.fbo || memcmp(views[i].asked, a, 16)))
            i++;
        if (i == 64)
        {
            int x;
            ask(GL_MATRIX_MODE, F_glGetIntegerv, &x);
            i = view_count = 0;
            for (auto& t : attr)
                t.s.view_slot = -1;
        }
        S.view_slot = i;
        if (i == view_count)
        {
            View& v = views[view_count++];
            v.known = 0;
            v.fbo = S.fbo;
            memcpy(v.asked, a, 16);
        }
        run(
            [](U i)
            {
                __declspec(align(16)) int t[4];
                (static_cast<void(__stdcall*)(GLenum, GLint*)>(tru[F_glGetIntegerv]))(GL_VIEWPORT, t);
                _mm_store_si128(reinterpret_cast<__m128i*>(views[i].real), _mm_load_si128(reinterpret_cast<__m128i*>(t)));
                views[i].known = 1;
            },
            i);
    }

    static bool grow(U*& buf, U& cap, U need)
    {
        if (need <= cap)
            return true;
        U new_cap = need * 2 + 1024;
        U* bigger = static_cast<U*>(realloc(buf, new_cap * 4));
        if (!bigger)
            return false;
        buf = bigger;
        cap = new_cap;
        return true;
    }

    // n: length of the command
    static __forceinline void note(U id, const U* a, U n)
    {
        if (!lmode)
        {
            apply(id, a);
            if (id == F_glViewport && g_chain == 1)
                note_view(a);
            return;
        }
        if (!fx_unknown && grow(fx_buf, fx_buf_cap, nfx + n + 1))
        {
            fx_buf[nfx] = id;
            fx_buf[nfx + 1] = n + 1;
            memcpy(fx_buf + nfx + 2, a, (n - 1) * 4);
            nfx += n + 1;
        }
        else
            fx_unknown = true;
        if (lmode != GL_COMPILE)
            apply(id, a);
    }

    static void endlist()
    {
        if ((nfx || fx_unknown) && lcur < MAXLIST && lcur)
        {
            U* f = fx_unknown ? nullptr : static_cast<U*>(malloc((nfx + 1) * 4));
            if (f)
            {
                *f = nfx + 1;
                memcpy(f + 1, fx_buf, nfx * 4);
            }
            fx[lcur] = f ? f : reinterpret_cast<U*>(1);
        }
        lmode = nfx = 0;
        fx_unknown = false;
    }

    // A list being built while drawing is not recorded (before the takeover, e.g. the letters): what it does is noted
    // for later.
    static struct
    {
        volatile DWORD tid;
        U list, n, cap;
        U* buf;
        bool unknown;
    } early;

    static void freefx(U l, U n);

    // two threads at once are not followed
    static void ebegin(U l)
    {
        if (!fx)
            return;
        freefx(l, 1);
        if (early.tid && early.tid != GetCurrentThreadId())
        {
            if (l < MAXLIST)
                fx[l] = reinterpret_cast<U*>(1);
            return;
        }
        early.tid = GetCurrentThreadId();
        early.list = l;
        early.n = 0;
        early.unknown = false;
    }

    static __declspec(noinline) void enote(U id, const U* a, U n)
    {
        auto& e = early;
        if (e.tid != GetCurrentThreadId())
            return;
        if (e.unknown || !grow(e.buf, e.cap, e.n + n + 1))
        {
            e.unknown = true;
            return;
        }
        e.buf[e.n] = id;
        e.buf[e.n + 1] = n + 1;
        memcpy(e.buf + e.n + 2, a, (n - 1) * 4);
        e.n += n + 1;
    }

    static void eend()
    {
        auto& e = early;
        if (e.tid != GetCurrentThreadId())
            return;
        if ((e.n || e.unknown) && e.list && e.list < MAXLIST)
        {
            U* f = e.unknown ? nullptr : static_cast<U*>(malloc((e.n + 1) * 4));
            if (f)
            {
                *f = e.n + 1;
                memcpy(f + 1, e.buf, e.n * 4);
            }
            fx[e.list] = f ? f : reinterpret_cast<U*>(1);
        }
        e.tid = 0;
    }

    static void freefx(U l, U n)
    {
        if (l < MAXLIST)
            for (U e = n < MAXLIST - l ? l + n : MAXLIST; l < e; l++)
                if (fx[l])
                {
                    if (fx[l] != reinterpret_cast<U*>(1))
                        free(fx[l]);
                    fx[l] = nullptr;
                }
    }

    // Client arrays and buffers. The render thread's array settings are only brought up to date for a draw.
    // Slots 0-6 as in ARRAY_CAPS, 8-15: texture coordinates of units 0-7
    struct Arr
    {
        U size, type, stride, ptr, vbo;
    };

    enum
    {
        SLOTS = 16
    };

    static const int ARRAY_CAPS[] = {GL_VERTEX_ARRAY, GL_NORMAL_ARRAY, GL_COLOR_ARRAY, GL_INDEX_ARRAY, GL_EDGE_FLAG_ARRAY, 0x8457, 0x845E};

    // px: pixel storage, unpack 0-5, pack 6-11
    struct Client
    {
        Arr a[SLOTS];
        U on, unit;
        int px[12];
    } static C, sent;

    static struct
    {
        Client c;
        U mask, abuf, ebuf, ubuf, pbuf;
    } client_stack[16];

    static int client_depth;
    static U abuf, ebuf, ubuf, pbuf, attribs;
    static int bind_id, unit_id;

    static int slotof(U c)
    {
        if (c == GL_TEXTURE_COORD_ARRAY)
            return C.unit < 8 ? 8 + C.unit : -1;
        for (int i = 0; i < 7; i++)
            if (ARRAY_CAPS[i] == static_cast<int>(c))
                return i;
        return -1;
    }

    static int width(U t)
    {
        return t == GL_BYTE || t == GL_UNSIGNED_BYTE                    ? 1
               : t == GL_SHORT || t == GL_UNSIGNED_SHORT || t == 0x140B ? 2
               : t == GL_DOUBLE                                         ? 8
                                                                        : 4;
    }

    static U element_size(const Arr& a)
    {
        return a.type > 0x8000 ? 4 : a.size * width(a.type);
    }

    static void put_arg(U id, U v)
    {
        put(id, 2)[0] = v;
    }

    // brings slot s of the render thread up to date, with 15 units at most; returns where its address stands
    static U* send_array(int s, bool on, bool all = false)
    {
        U bit = 1u << s;
        const Arr& a = C.a[s];
        if (s >= 8 && sent.unit != static_cast<U>(s) - 8 && unit_id >= 0)
        {
            sent.unit = s - 8;
            put_arg(unit_id, 0x84C0 + s - 8);
        }
        U kind = s >= 8 ? GL_TEXTURE_COORD_ARRAY : ARRAY_CAPS[s];
        if (((sent.on & bit) != 0) != on)
        {
            put_arg(on ? F_glEnableClientState : F_glDisableClientState, kind);
            sent.on ^= bit;
        }
        if (!on && !(all && a.size))
            return nullptr;
        if (a.vbo && !memcmp(&a, &sent.a[s], sizeof a))
            return nullptr;
        sent.a[s] = a;
        if (a.vbo != abuf)
        {
            U* p = put(bind_id, 3);
            p[0] = 0x8892;
            p[1] = a.vbo;
        }
        static const int id[] = {F_glVertexPointer,   F_glNormalPointer,   F_glColorPointer,         F_glIndexPointer,
                                 F_glEdgeFlagPointer, F_glFogCoordPointer, F_glSecondaryColorPointer};
        int f = s >= 8 ? F_glTexCoordPointer : id[s];
        U *p = put(f, 1 + na[f]), *q;
        if (na[f] == 4)
            *p++ = a.size;
        if (na[f] > 2)
            *p++ = a.type;
        p[0] = a.stride;
        p[1] = a.ptr;
        q = p + 1;
        if (a.vbo != abuf)
        {
            p = put(bind_id, 3);
            p[0] = 0x8892;
            p[1] = abuf;
        }
        return q;
    }

    // sends the real addresses: only while the game waits, or when the context goes back
    static void raw(bool all)
    {
        room(16 * 15 + 2);
        for (int s = 0; s < SLOTS; s++)
        {
            bool on = C.on >> s & 1;
            if (on || all || sent.on >> s & 1)
                send_array(s, on, all);
        }
        if (sent.unit != C.unit && unit_id >= 0)
        {
            sent.unit = C.unit;
            put_arg(unit_id, 0x84C0 + C.unit);
        }
    }

    // records a draw of vertices lo..hi together with their data. false: not possible
    static bool drawn(U id, const U* args, U lo, U hi, const void* indices, U index_bytes, int index_arg)
    {
        if (attribs)
            return false;

        struct
        {
            U lo, hi, at;
        } ranges[SLOTS];

        int range_count = 0, range_of[SLOTS];
        U data_len = (index_bytes + 3) / 4;
        for (int s = 0; s < SLOTS; s++)
            if (C.on >> s & 1 && !C.a[s].vbo)
            {
                const Arr& a = C.a[s];
                U size = element_size(a), stride = a.stride ? a.stride : size, first = a.ptr + lo * stride,
                  last = a.ptr + hi * stride + size;
                if (!a.ptr)
                    return false;
                int i = 0;
                for (; i < range_count; i++)
                    if (first <= ranges[i].hi && last >= ranges[i].lo)
                    {
                        ranges[i].lo = min(ranges[i].lo, first);
                        ranges[i].hi = max(ranges[i].hi, last);
                        break;
                    }
                if (i == range_count)
                {
                    ranges[range_count].lo = first;
                    ranges[range_count++].hi = last;
                }
                range_of[s] = i;
            }
        for (int i = 0; i < range_count; i++)
        {
            ranges[i].lo &= ~3u;
            ranges[i].at = data_len;
            data_len += (ranges[i].hi - ranges[i].lo + 3) / 4;
        }
        U arg_count = na[id];
        if (data_len > MOST || hi - lo > 1u << 24)
            return false;
        room(16 * 15 + 1 + arg_count + data_len);
        U* address_at[SLOTS];
        for (U m = C.on | sent.on; m; m &= m - 1)
        {
            unsigned long s;
            _BitScanForward(&s, m);
            address_at[s] = send_array(s, C.on >> s & 1);
        }
        U *p = put(id, 1 + arg_count + data_len), *data = p + arg_count;
        memcpy(p, args, arg_count * 4);
        if (index_bytes)
        {
            memcpy(data, indices, index_bytes);
            p[index_arg] = reinterpret_cast<U>(data);
        }
        for (int i = 0; i < range_count; i++)
            memcpy(data + ranges[i].at, reinterpret_cast<void*>(ranges[i].lo), ranges[i].hi - ranges[i].lo);
        for (U m = C.on; m; m &= m - 1)
        {
            unsigned long s;
            _BitScanForward(&s, m);
            if (!C.a[s].vbo)
                *address_at[s] = reinterpret_cast<U>(data + ranges[range_of[s]].at) + (C.a[s].ptr - ranges[range_of[s]].lo);
        }
        return true;
    }

    static void settle()
    {
        room(16 * 15);
        for (U m = C.on | sent.on; m; m &= m - 1)
        {
            unsigned long s;
            _BitScanForward(&s, m);
            send_array(s, C.on >> s & 1);
        }
    }

    // every array in use lies in a buffer
    static bool vbos()
    {
        for (U m = C.on; m; m &= m - 1)
        {
            unsigned long s;
            _BitScanForward(&s, m);
            if (!C.a[s].vbo)
                return false;
        }
        return !attribs;
    }

    template <class T>
    static void index_range(const T* p, U n, U& lo, U& hi)
    {
        U a = ~0u, b = 0;
        for (U i = 0; i < n; i++)
        {
            U v = p[i];
            a = v < a ? v : a;
            b = v > b ? v : b;
        }
        lo = a;
        hi = b;
    }

    static bool elements(U id, const U* args, U n, U type, const void* indices, int index_arg, U lo, U hi)
    {
        if (ebuf)
        {
            if (!vbos())
                return false;
            return drawn(id, args, 0, 0, nullptr, 0, 0);
        }
        if (static_cast<int>(n) <= 0 || !indices)
            return false;
        if (hi < lo || hi - lo > n * 4 + 64)
        {
            if (type == GL_UNSIGNED_SHORT)
                index_range(static_cast<const unsigned short*>(indices), n, lo, hi);
            else if (type == GL_UNSIGNED_INT)
                index_range(static_cast<const U*>(indices), n, lo, hi);
            else
                index_range(static_cast<const BYTE*>(indices), n, lo, hi);
        }
        return drawn(id, args, lo, hi, indices, n * width(type), index_arg);
    }

    static void buffer(U id, U target, U b)
    {
        bind_id = id;
        if (target == 0x8892)
            abuf = b;
        else if (target == 0x8893)
            ebuf = b;
        else if (target == 0x88EC)
            ubuf = b;
        else if (target == 0x88EB)
            pbuf = b;
    }

    static void nobuffers(int n, const U* b)
    {
        for (int i = 0; i < n; i++)
            if (b[i])
            {
                for (U* p : {&abuf, &ebuf, &ubuf, &pbuf})
                    if (*p == b[i])
                        *p = 0;
                for (Client* c : {&C, &sent})
                    for (Arr& a : c->a)
                        if (a.vbo == b[i])
                            a.vbo = a.ptr = 0;
            }
    }

    static void pushc(U m)
    {
        if (client_depth < 16)
        {
            auto& k = client_stack[client_depth];
            k.c = C;
            k.mask = m;
            k.abuf = abuf;
            k.ebuf = ebuf;
            k.ubuf = ubuf;
            k.pbuf = pbuf;
        }
        client_depth++;
    }

    // the render thread only pushes and pops the pixel storage
    static void popc()
    {
        if (!client_depth || --client_depth >= 16)
            return;
        auto& k = client_stack[client_depth];
        int px[12];
        memcpy(px, k.mask & 1 ? k.c.px : C.px, sizeof px);
        if (k.mask & 2)
        {
            C = k.c;
            for (int i = 0; i < 2; i++)
            {
                U &now = i ? ebuf : abuf, was = i ? k.ebuf : k.abuf;
                if (now != was)
                {
                    U* p = put(bind_id, 3);
                    p[0] = 0x8892 + i;
                    p[1] = now = was;
                }
            }
        }
        memcpy(C.px, px, sizeof px);
        if (k.mask & 1 && (ubuf != k.ubuf || pbuf != k.pbuf))
        {
            ask(0x88EF, F_glGetIntegerv, &ubuf);
            ask(0x88ED, F_glGetIntegerv, &pbuf);
        }
    }

    // index in px: swap, lsb first, row length, skip rows, skip pixels, alignment
    static int store(U n)
    {
        return n >= 0xCF0 && n <= 0xCF5 ? n - 0xCF0 : n >= 0xD00 && n <= 0xD05 ? n - 0xD00 + 6 : -1;
    }

    // bytes the game's picture takes up; ~0: cannot tell
    static U image(int w, int h, int d, U fmt, U type)
    {
        if (ubuf || w <= 0 || h <= 0 || d <= 0)
            return 0;
        if (d > 1 || w > 16384 || h > 16384)
            return ~0u;
        int channels = fmt >= 0x1900 && fmt <= 0x1906 || fmt == 0x1909    ? 1
                       : fmt == 0x190A || fmt == 0x8227                   ? 2
                       : fmt == GL_RGB || fmt == 0x80E0                   ? 3
                       : fmt == GL_RGBA || fmt == 0x80E1 || fmt == 0x8000 ? 4
                                                                          : 0,
            bytes;
        const int* px = C.px;
        U row = px[2] > 0 ? px[2] : w, align = px[5] > 0 ? px[5] : 4;
        if (type == GL_BITMAP)
            return ((row + 7) / 8 + align - 1) / align * align * (px[3] + h);
        if (type >= GL_BYTE && type <= GL_FLOAT || type == 0x140B)
        {
            if (!channels)
                return ~0u;
            bytes = channels * width(type);
        }
        else if (type == 0x8032 || type == 0x8362)
            bytes = 1;
        else if (type == 0x8033 || type == 0x8034 || type >= 0x8363 && type <= 0x8366)
            bytes = 2;
        else if (type == 0x8035 || type == 0x8036 || type == 0x8367 || type == 0x8368 || type == 0x84FA)
            bytes = 4;
        else
            return ~0u;
        return (row * bytes + align - 1) / align * align * (px[3] + h - 1) + (px[4] + w) * bytes;
    }

    // answers a question from the copy: how many values, 0: not known here
    static int known_values(U pname, double* v)
    {
        switch (pname)
        {
        case GL_MODELVIEW_MATRIX:
        case GL_PROJECTION_MATRIX:
        {
            stacks();
            int s = pname - GL_MODELVIEW_MATRIX;
            Mat& m = matrices[s][stack_top[s]];
            if (!m.known)
            {
                ask(pname, F_glGetFloatv, m.m);
                m.known = true;
            }
            for (int i = 0; i < 16; i++)
                v[i] = m.m[i];
            return 16;
        }
        case GL_VIEWPORT:
            if (!S.viewport_known && S.view_slot >= 0 && views[S.view_slot].known)
            {
                __declspec(align(16)) int t[4];
                _mm_store_si128(reinterpret_cast<__m128i*>(t), _mm_load_si128(reinterpret_cast<__m128i*>(views[S.view_slot].real)));
                for (int i = 0; i < 4; i++)
                    v[i] = t[i];
                return 4;
            }
            if (!S.viewport_known)
            {
                ask(pname, F_glGetIntegerv, S.viewport);
                S.viewport_known = true;
            }
            for (int i = 0; i < 4; i++)
                v[i] = S.viewport[i];
            return 4;
        case GL_DEPTH_WRITEMASK:
            if (S.depth_mask < 0)
            {
                int x = 0;
                ask(pname, F_glGetIntegerv, &x);
                S.depth_mask = x != 0;
            }
            *v = S.depth_mask;
            return 1;
        case 0x84E0:
            if (!S.unit)
            {
                int u;
                ask(pname, F_glGetIntegerv, &u);
                S.unit = u - 0x84C0 + 1;
            }
            *v = S.unit + 0x84C0 - 1;
            return 1;
        case GL_CULL_FACE_MODE:
            if (S.cull < 0)
                ask(pname, F_glGetIntegerv, &S.cull);
            *v = S.cull;
            return 1;
        case 0x8B8D:
            if (S.prog < 0)
                ask(pname, F_glGetIntegerv, &S.prog);
            *v = S.prog;
            return 1;
        case 0x8CA6:
            if (S.fbo < 0)
                ask(pname, F_glGetIntegerv, &S.fbo);
            *v = S.fbo;
            return 1;
        case GL_MATRIX_MODE:
            stacks();
            *v = S.mode;
            return 1;
        case 0x8894:
            *v = abuf;
            return 1;
        case 0x8895:
            *v = ebuf;
            return 1;
        case 0x88EF:
            *v = ubuf;
            return 1;
        case 0x88ED:
            *v = pbuf;
            return 1;
        case 0x84E1:
            *v = 0x84C0 + C.unit;
            return 1;
        case GL_DEPTH_TEST:
        case GL_CULL_FACE:
        case GL_LIGHTING:
        case GL_BLEND:
        case GL_ALPHA_TEST:
        case GL_FOG:
        case GL_TEXTURE_2D:
        {
            signed char* c = cap(pname);
            if (!c)
                return 0;
            if (*c < 0)
            {
                int x = 0;
                ask(pname, F_glGetIntegerv, &x);
                *c = x != 0;
            }
            *v = *c;
            return 1;
        }
        }
        int i = store(pname);
        if (i >= 0)
        {
            *v = C.px[i];
            return 1;
        }
        // it may be about the arrays
        raw(true);
        return 0;
    }

    template <class T>
    static void get(int id, U pname, T* out)
    {
        double v[16];
        int n = known_values(pname, v);
        if (!n)
        {
            ask(pname, id, out);
            return;
        }
        for (int i = 0; i < n; i++)
            out[i] = sizeof(T) == 1 ? static_cast<T>(v[i] != 0) : static_cast<T>(v[i]);
    }

    static GLboolean enabled(U c)
    {
        int s = c < 0x8080 || c == 0x8457 || c == 0x845E ? slotof(c) : -1;
        if (s >= 0)
            return C.on >> s & 1;
        signed char* p = cap(c);
        if (p && *p >= 0)
            return *p;
        put_arg(F_glIsEnabled, c);
        auto r = static_cast<GLboolean>(sync(F_glIsEnabled));
        if (p)
            *p = r != 0;
        return r;
    }

    static struct Stock
    {
        U n, next, v[256];
    } lists, texs;

    static U next_texs[256], texs_ordered;
    static volatile long texs_arrived;

    static U genlists(int n)
    {
        if (n != 1)
        {
            put_arg(F_glGenLists, n);
            return static_cast<U>(sync(F_glGenLists));
        }
        if (!lists.n)
        {
            put_arg(F_glGenLists, 256);
            lists.next = static_cast<U>(sync(F_glGenLists));
            if (!lists.next)
                return 0;
            lists.n = 256;
        }
        lists.n--;
        return lists.next++;
    }

    static void on_texs_arrived(U)
    {
        texs_arrived = 1;
        if (main_sleeps)
            SetEvent(main_event);
    }

    static void gentex(int n, U* out)
    {
        for (int i = 0; i < n; i++)
        {
            if (texs.n == 128 && !texs_ordered)
            {
                texs_ordered = 1;
                texs_arrived = 0;
                U* p = put(F_glGenTextures, 3);
                p[0] = 256;
                p[1] = reinterpret_cast<U>(next_texs);
                run(on_texs_arrived, 0); // the next ones are ordered early
            }
            if (!texs.n && texs_ordered)
            {
                publish();
                wait_until([] { return texs_arrived != 0; });
                memcpy(texs.v, next_texs, 1024);
                texs.n = 256;
                texs_ordered = 0;
            }
            if (!texs.n)
            {
                U* p = put(F_glGenTextures, 3);
                p[0] = 256;
                p[1] = reinterpret_cast<U>(texs.v);
                sync(F_glGenTextures);
                texs.n = 256;
            }
            out[i] = texs.v[256 - texs.n--];
        }
    }

    static struct
    {
        U prog;
        int loc;
        char name[24];
    } uniforms[64];

    static U nuni;

    // the menus ask twice per picture
    static int location(int id, U prog, const char* name)
    {
        for (U i = 0; i < nuni; i++)
            if (uniforms[i].prog == prog && !strcmp(uniforms[i].name, name))
                return uniforms[i].loc;
        U* p = put(id, 3);
        p[0] = prog;
        p[1] = reinterpret_cast<U>(name);
        int l = static_cast<int>(sync(id));
        if (strlen(name) < 24)
        {
            auto& u = uniforms[nuni % 64];
            nuni = nuni < 64 ? nuni + 1 : 64;
            u.prog = prog;
            u.loc = l;
            strcpy(u.name, name);
        }
        return l;
    }

    // The depth around the sun, which the game reads at the end of a picture (0x79a5d0) to fade the glare. It gets
    // the numbers of the picture before, as waiting would undo all the gain.
    static struct
    {
        float* p;
        int w, h;
    } glare[3];

    static volatile U glared;
    static U glare_count;

    static bool late(int x, int y, int w, int h, U fmt, U type, void* out)
    {
        if (reinterpret_cast<DWORD>(out) != g_exe + 0xa83660 || fmt != GL_DEPTH_COMPONENT || type != GL_FLOAT || pbuf || w * h > 240 * 240)
            return false;
        // 8 times the size: room for what Coke makes of it
        if (!glare[0].p && !(glare[0].p = static_cast<float*>(VirtualAlloc(nullptr, 3 * 8 * 240 * 240 * 4, MEM_COMMIT, PAGE_READWRITE))))
            return false;
        glare[1].p = glare[0].p + 8 * 240 * 240;
        glare[2].p = glare[1].p + 8 * 240 * 240;
        auto& g = glare[glare_count % 3];
        g.w = w;
        g.h = h;
        U* p = put(F_glReadPixels, 8);
        p[0] = x;
        p[1] = y;
        p[2] = w;
        p[3] = h;
        p[4] = fmt;
        p[5] = type;
        p[6] = reinterpret_cast<U>(g.p);
        run([](U n) { glared = n; }, ++glare_count);
        static U pic;
        bool fresh = pic == swaps - 1;
        pic = swaps;
        U f = glared;
        auto& o = glare[(f + 2) % 3];
        if (!fresh || !f || glare_count - f > 2 || o.w != w || o.h != h)
        {
            sync(F_glReadPixels);
            memcpy(out, g.p, w * h * 4);
        }
        else
            memcpy(out, o.p, w * h * 4);
        return true;
    }

    // reads the settings as they are now, on the thread that still has the context
    static bool load_state()
    {
#define Q(n) reinterpret_cast<decltype(&::n)>(tru[F_##n])
#define NEED(n)                                                                                                                            \
    if (!tru[F_##n])                                                                                                                       \
    tru[F_##n] = reinterpret_cast<void*>(true_gpa(#n))
        NEED(glClientActiveTexture);
        NEED(glBindBuffer);
        NEED(glFogCoordPointer);
        NEED(glSecondaryColorPointer);
        unit_id = tru[F_glClientActiveTexture] ? F_glClientActiveTexture : -1;
        if (!tru[F_glBindBuffer])
            return false;
        bind_id = F_glBindBuffer;
        auto get_int = [](U n)
        {
            GLint v = 0;
            Q(glGetIntegerv)(n, &v);
            return static_cast<U>(v);
        };
        auto get_ptr = [](U n)
        {
            void* v = nullptr;
            Q(glGetPointerv)(n, &v);
            return reinterpret_cast<U>(v);
        };
        memset(&S, 0xff, sizeof S);
        S.viewport_known = false;
        S.mode = 0;
        S.unit = get_int(0x84E0) - 0x84C0 + 1;
        attr_depth = 0;
        for (auto& s : matrices)
            for (auto& m : s)
                m.known = false;
        // inside glPushAttrib
        if (get_int(0xBB0))
            return false;
        abuf = get_int(0x8894);
        ebuf = get_int(0x8895);
        ubuf = get_int(0x88EF);
        pbuf = get_int(0x88ED);
        attribs = 0;
        client_depth = 0;
        memset(&C, 0, sizeof C);
        C.unit = get_int(0x84E1) - 0x84C0;
        for (int i = 0; i < 12; i++)
            C.px[i] = get_int(i < 6 ? 0xCF0 + i : 0xD00 + i - 6);
        // inside glPushClientAttrib
        if (get_int(0xBB1))
            return false;
        auto read_array = [&](int s, U size, U type, U stride, U ptr, U buf, U n)
        {
            Arr& a = C.a[s];
            a.size = size;
            a.type = type;
            a.stride = get_int(stride);
            a.ptr = get_ptr(ptr);
            a.vbo = get_int(buf);
            if (Q(glIsEnabled)(n))
                C.on |= 1u << s;
        };
        read_array(0, get_int(0x807A), get_int(0x807B), 0x807C, 0x808E, 0x8896, GL_VERTEX_ARRAY);
        read_array(1, 3, get_int(0x807E), 0x807F, 0x808F, 0x8897, GL_NORMAL_ARRAY);
        read_array(2, get_int(0x8081), get_int(0x8082), 0x8083, 0x8090, 0x8898, GL_COLOR_ARRAY);
        read_array(3, 1, get_int(0x8085), 0x8086, 0x8091, 0x8899, GL_INDEX_ARRAY);
        read_array(4, 1, GL_UNSIGNED_BYTE, 0x808C, 0x8093, 0x889B, GL_EDGE_FLAG_ARRAY);
        if (tru[F_glFogCoordPointer])
            read_array(5, 1, get_int(0x8454), 0x8455, 0x8456, 0x889D, 0x8457);
        if (tru[F_glSecondaryColorPointer])
            read_array(6, get_int(0x845A), get_int(0x845B), 0x845C, 0x845D, 0x889C, 0x845E);
        for (U u = 0; u < 8 && unit_id >= 0; u++)
        {
            using A = void(__stdcall*)(GLenum);
            (static_cast<A>(tru[unit_id]))(0x84C0 + u);
            read_array(8 + u, get_int(0x8088), get_int(0x8089), 0x808A, 0x8092, 0x889A, GL_TEXTURE_COORD_ARRAY);
            if (u == 7)
                (static_cast<A>(tru[unit_id]))(0x84C0 + C.unit);
        }
        sent = C;
        if (U e = Q(glGetError)())
            err = e;
        return true;
    }

    // Coke has its own copy of Windows' opengl32.dll, and a context can only be switched by the copy that made it
    static bool find_windows_gl()
    {
        HMODULE modules[1024], coke_gl = nullptr;
        DWORD count = 0;
        int found = 0;
        if (g_chain != 1)
            return true;
        if (!K32EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &count))
            return false;
        count = min(count / 4, 1024);
        for (DWORD i = 0; i < count; i++)
            if (modules[i] != g_self && modules[i] != g_sys && modules[i] != sysgl && GetProcAddress(modules[i], "wglMakeCurrent") &&
                GetProcAddress(modules[i], "wglSwapBuffers"))
            {
                coke_gl = modules[i];
                found++;
            }
        if (found > 1)
            return false;
        if (found)
            sysgl = coke_gl;
        *reinterpret_cast<FARPROC*>(&sys_make_current) = GetProcAddress(sysgl, "wglMakeCurrent");
        *reinterpret_cast<FARPROC*>(&sys_current_dc) = GetProcAddress(sysgl, "wglGetCurrentDC");
        *reinterpret_cast<FARPROC*>(&sys_current_rc) = GetProcAddress(sysgl, "wglGetCurrentContext");
        return sys_make_current && sys_current_dc && sys_current_rc;
    }

    // between two pictures, on the main thread
    static bool begin()
    {
        static int found = find_windows_gl();
        if (!found)
        {
            want = false;
            return false;
        }
        if (t_compiling || g_mode != GL_RENDER || !(rc = sys_current_rc()) || !(dc = sys_current_dc()))
            return false;
        if (!ring)
        {
            ring = static_cast<U*>(VirtualAlloc(nullptr, RING * 4, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            if (!fx)
                fx = static_cast<U**>(VirtualAlloc(nullptr, MAXLIST * 4, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            ring_event = CreateEventA(nullptr, 0, 0, nullptr);
            main_event = CreateEventA(nullptr, 0, 0, nullptr);
            if (!ring || !fx)
            {
                want = false;
                return false;
            }
            wp = unpublished = limit = ring;
        }
        if (!load_state())
            return false;
        static HGLRC old;
        if (old != rc)
        {
            old = rc;
            lists.n = texs.n = texs_ordered = 0;
        }
        nuni = 0;
        if (!thread)
        {
            fpu.csr = _mm_getcsr();
            unsigned short cw;
            __asm { fnstcw cw }
            fpu.cw = cw;
            thread = CreateThread(nullptr, 0, work, nullptr, 0, nullptr);
            if (!thread)
            {
                want = false;
                return false;
            }
        }
        // straight to Windows: for Coke nothing changes
        if (!sys_make_current(nullptr, nullptr))
            return false;
        U a[2] = {reinterpret_cast<U>(dc), reinterpret_cast<U>(rc)};
        if (!static_cast<BOOL>(call_there(static_cast<void*>(sys_make_current), 2, a)))
        {
            sys_make_current(dc, rc);
            want = false;
            return false;
        }
        swaps = shown;
        cn.starts++;
        owner = GetCurrentThreadId();
        return true;
    }

    // waits until everything is carried out and takes the context back
    static void end()
    {
        if (!here())
            return;
        raw(true);
        U a[2] = {};
        call_there(static_cast<void*>(sys_make_current), 2, a);
        owner = 0;
        sys_make_current(dc, rc);
    }

    static BOOL swap(HDC d, BOOL(__stdcall* f)(HDC))
    {
        U* p = put(C_SWAP, 3);
        p[0] = reinterpret_cast<U>(d);
        p[1] = reinterpret_cast<U>(f);
        if (g_chain == 1)
        {
            S.viewport_known = false;
            S.view_slot = -1;
        }
        swaps++;
        publish();
        u64 t = __rdtsc();
        wait_until([] { return static_cast<int>(swaps - shown) <= 1; });
        cn.tswap += __rdtsc() - t;
        cn.pics++;
        return TRUE;
    }

#include "recorders.inc"

    static int func_index(const char* n)
    {
        for (int i = 0; i < NFUNC; i++)
            if (!strcmp(g_name[i], n))
                return i;
        return -1;
    }

    static void* p_interval;
    static void* p_get_interval;

    static BOOL __stdcall h_interval(int n)
    {
        U a = n;
        return static_cast<BOOL>(here() ? call_there(p_interval, 1, &a) : call(p_interval, 1, &a));
    }

    static int __stdcall h_get_interval()
    {
        return static_cast<int>(here() ? call_there(p_get_interval, 0, nullptr) : call(p_get_interval, 0, nullptr));
    }

    // extension functions: returns the recorder and keeps the real one behind it
    static PROC __stdcall h_gpa(LPCSTR n)
    {
        U a = reinterpret_cast<U>(n);
        void* p = here() ? reinterpret_cast<void*>(call_there(static_cast<void*>(true_gpa), 1, &a)) : static_cast<void*>(true_gpa(n));
        if (reinterpret_cast<U>(p) <= 3 || reinterpret_cast<U>(p) == ~0u)
            return static_cast<PROC>(p);
        if (!strcmp(n, "wglSwapIntervalEXT"))
        {
            p_interval = p;
            return reinterpret_cast<PROC>(h_interval);
        }
        if (!strcmp(n, "wglGetSwapIntervalEXT"))
        {
            p_get_interval = p;
            return static_cast<PROC>(h_get_interval);
        }
        int i = func_index(n);
        if (i < 0)
            return static_cast<PROC>(p);
        tru[i] = p;
        return static_cast<PROC>(rec[i]);
    }

    static HGLRC(__stdcall* o_rc)();
    static HDC(__stdcall* o_dc)();

    static HGLRC __stdcall h_rc()
    {
        return here() ? rc : o_rc();
    }

    static HDC __stdcall h_dc()
    {
        return here() ? dc : o_dc();
    }

    static FARPROC proc(HMODULE m, LPCSTR n)
    {
        if (ready && m == g_sys)
        {
            if (!strcmp(n, "wglGetCurrentContext"))
                return reinterpret_cast<FARPROC>(h_rc);
            int i = func_index(n);
            if (i >= 0 && i < NBASE)
                return static_cast<FARPROC>(rec[i]);
        }
        return GetProcAddress(m, n);
    }

    // from DllMain
    static void install(HMODULE win)
    {
        fx = static_cast<U**>(VirtualAlloc(nullptr, MAXLIST * 4, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        memcpy(tru, g_real, sizeof tru);
        for (int i = 0; i < NBASE; i++)
            if (tru[i])
                g_real[i] = rec[i];
        true_gpa = r_GPA;
        r_GPA = h_gpa;
        sysgl = win;
        *reinterpret_cast<FARPROC*>(&sys_make_current) = GetProcAddress(win, "wglMakeCurrent");
        *reinterpret_cast<FARPROC*>(&sys_current_dc) = GetProcAddress(win, "wglGetCurrentDC");
        *reinterpret_cast<FARPROC*>(&sys_current_rc) = GetProcAddress(win, "wglGetCurrentContext");
        for (int i = 0; i < NSTUB; i++)
            if (!strcmp(g_stubname[i], "wglGetCurrentContext"))
            {
                *reinterpret_cast<void**>(&o_rc) = static_cast<void*>(g_stub[i]);
                g_stub[i] = static_cast<void*>(h_rc);
            }
            else if (!strcmp(g_stubname[i], "wglGetCurrentDC"))
            {
                *reinterpret_cast<void**>(&o_dc) = static_cast<void*>(g_stub[i]);
                g_stub[i] = static_cast<void*>(h_dc);
            }
        ready = want = true;
    }
}

static void __cdecl rt_leave()
{
    rt::end();
}
