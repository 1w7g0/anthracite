// Saved battles are packed twice: pairs of length and distance (0x6e45c0), then runs of equal bytes (0x6e3c70).
// The game unpacks into a block that grows by a quarter, so big battles run out of memory. Here the result gets
// its full size at once; while a battle loads it stays outside the address space, read through a 16 MB window.
#pragma once
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <intrin.h>

namespace stream
{
    using U = unsigned;

    // the game's memory stream. size: how much of it is valid
    struct Mem
    {
        U vt, x4;
        int bit;
        BYTE buf[0x424];
        BYTE *base, *cur;
        U cap, size;
    };

    static_assert(offsetof(Mem, base) == 0x430, "layout");
    static BYTE* exe;
    static U spilled, fast[2], slow[2];
    // for the log: stage, bytes in, bytes out, ms
    static void (*told)(int, U, U, double);
    static bool off;
    static char(__fastcall* r_runs)(Mem*, U, Mem*, U), (__fastcall * r_pairs)(Mem*, U, Mem*, U), (__fastcall * r_reserve)(Mem*, U, U);

    static double ms()
    {
        static LARGE_INTEGER f;
        LARGE_INTEGER q;
        if (!f.QuadPart)
            QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&q);
        return q.QuadPart * 1e3 / f.QuadPart;
    }

    // the malloc behind the game's new; may return null
    static void* game_malloc(U n)
    {
        return (*reinterpret_cast<void*(__cdecl**)(size_t)>(exe + 0x5d45ac))(n);
    }

    static void game_free(void* p)
    {
        (reinterpret_cast<void(__cdecl*)(void*)>(exe + 0x55980a))(p);
    }

    static bool is_plain(Mem* s)
    {
        return s->vt == reinterpret_cast<U>(exe) + 0x834a34 && s->base;
    }

    // room for n bytes. A growing stream asks for a quarter more than it needs, so without exact less will do
    static char __fastcall f_reserve(Mem* s, U edx, U n, bool exact = false)
    {
        U used = static_cast<U>(s->cur - s->base);
        if (n <= s->cap)
            return 1;
        if (n < 32u << 20 || off || !is_plain(s) || used > s->cap)
            return r_reserve(s, edx, n);
        // n / 64: or it would grow by a few bytes at a time
        U least = exact ? n : max(used, n / 5 * 4 + 64) + n / 64, want = n;
        BYTE* block = static_cast<BYTE*>(game_malloc(want));
        if (!block && !exact)
            block = static_cast<BYTE*>(game_malloc(want = least + (n - least) / 2));
        if (!block && !exact)
            block = static_cast<BYTE*>(game_malloc(want = least));
        if (block)
        {
            memcpy(block, s->base, used);
            game_free(s->base);
        }
        // no room for both: the old block waits outside the address space
        else
        {
            const U STEP = 8u << 20;
            HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, used + 1, nullptr);
            if (!mapping)
                return r_reserve(s, edx, n);
            for (U i = 0; i < used; i += STEP)
            {
                U part = min(STEP, used - i);
                void* view = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, i, part);
                if (!view)
                {
                    CloseHandle(mapping);
                    return r_reserve(s, edx, n);
                }
                memcpy(view, s->base + i, part);
                UnmapViewOfFile(view);
            }
            U cap = s->cap;
            game_free(s->base);
            s->base = s->cur = nullptr;
            s->cap = 0;
            block = static_cast<BYTE*>(game_malloc(want = n));
            if (!block)
                block = static_cast<BYTE*>(game_malloc(want = least));
            bool ok = block != nullptr;
            if (!block)
                block = static_cast<BYTE*>(game_malloc(want = cap));
            if (!block)
                block = static_cast<BYTE*>((reinterpret_cast<void*(__cdecl*)(size_t)>(exe + 0x559a91))(want = cap));
            for (U i = 0; i < used; i += STEP)
            {
                U part = min(STEP, used - i);
                void* view = nullptr;
                for (int t = 0; t < 200 && !(view = MapViewOfFile(mapping, FILE_MAP_READ, 0, i, part)); t++)
                    Sleep(10);
                if (!view)
                    FatalAppExitA(0, "Out of memory");
                memcpy(block + i, view, part);
                UnmapViewOfFile(view);
            }
            CloseHandle(mapping);
            s->base = block;
            s->cur = block + used;
            s->cap = want;
            spilled++;
            return ok ? 1 : r_reserve(s, edx, n);
        }
        s->base = block;
        s->cur = block + used;
        s->cap = want;
        return 1;
    }

    // other callers than the growing write (0x6e5a7e) fill all they ask for
    static char __fastcall h_reserve(Mem* s, U e, U n)
    {
        return f_reserve(s, e, n, static_cast<BYTE*>(_ReturnAddress()) != exe + 0x2e5a7e);
    }

    static void finish(Mem* d, BYTE* to)
    {
        d->cur = to;
        U n = static_cast<U>(to - d->base);
        if (d->size < n)
            d->size = n;
    }

    // One stream outside the address space, with its own table of functions. The loader uses nothing else, as it
    // also reads plain files.
    static const U VIEW_SIZE = 16u << 20, EDGE = 65536;

    static struct
    {
        Mem* of;
        HANDLE h;
        BYTE* ptr;
        U view_at, view_len, pos, total;
    } w;

    static void* wide_table[17];
    static U wides;

    static BYTE* map_view(HANDLE h, U at, U total, U* len)
    {
        for (int t = 0; t < 100; t++)
        {
            for (U k = VIEW_SIZE; k >= EDGE; k /= 4)
            {
                U n = min(k + EDGE, total - at);
                void* v = MapViewOfFile(h, FILE_MAP_WRITE, 0, at, n);
                if (v)
                {
                    *len = n;
                    return static_cast<BYTE*>(v);
                }
            }
            Sleep(10);
        }
        return nullptr;
    }

    static U __fastcall w_read(Mem*, U, BYTE* to, U n)
    {
        n = min(n, w.of->size - w.pos);
        U left = n;
        while (left)
        {
            if (w.pos - w.view_at >= w.view_len || !w.ptr)
            {
                if (w.ptr)
                    UnmapViewOfFile(w.ptr);
                w.view_at = w.pos & ~(EDGE - 1);
                w.ptr = map_view(w.h, w.view_at, w.total, &w.view_len);
                if (!w.ptr)
                    FatalAppExitA(0, "Out of memory");
            }
            U k = min(left, w.view_len - (w.pos - w.view_at));
            memcpy(to, w.ptr + (w.pos - w.view_at), k);
            to += k;
            w.pos += k;
            left -= k;
        }
        return n;
    }

    static U __fastcall w_seek(Mem* s, U, int off, int from)
    {
        long long p = static_cast<long long>(off) + (from == 1 ? w.pos : from == 2 ? s->size : 0);
        return w.pos = p < 0 ? 0 : p > s->size ? s->size : static_cast<U>(p);
    }

    static U __fastcall w_left(Mem* s, U)
    {
        return s->size - w.pos;
    }

    static U __fastcall w_cut(Mem* s, U)
    {
        return s->size = w.pos;
    }

    static char __fastcall w_room(Mem*, U, U)
    {
        return 1;
    }

    // never called while a battle is being loaded
    static U __fastcall w_write(Mem*, U, const void*, U)
    {
        return 0;
    }

    static void __fastcall w_copy(Mem* s, U, Mem* to, U n)
    {
        BYTE b[4096];
        for (n = min(n, s->size - w.pos); n;)
        {
            U k = w_read(s, 0, b, min(n, static_cast<U>(sizeof b)));
            (static_cast<U(__fastcall*)(Mem*, U, const void*, U)>((*reinterpret_cast<void***>(to))[0]))(to, 0, b, k);
            n -= k;
        }
    }

    static void close()
    {
        if (w.ptr)
            UnmapViewOfFile(w.ptr);
        if (w.h)
            CloseHandle(w.h);
        memset(&w, 0, sizeof w);
    }

    static void* __fastcall w_end(Mem* s, U, U del)
    {
        if (s == w.of)
            close();
        s->vt = reinterpret_cast<U>(exe) + 0x834a34;
        return (reinterpret_cast<void*(__fastcall*)(Mem*, U, U)>(exe + 0x2e5720))(s, 0, del);
    }

    static bool runs(Mem* d, Mem* s, bool apart = false)
    {
        if (!is_plain(d) || !is_plain(s) || d == s || s->cur < s->base || static_cast<U>(s->cur - s->base) > s->size)
            return false;
        const BYTE *data = s->cur, *data_end = s->base + s->size;
        if (data_end - data < 2)
            return false;
        BYTE mark = data[0], own_count = data[1], own_marks[3];
        if (own_count > 3 || data_end - data < 2 + own_count)
            return false;
        for (int i = 0; i < own_count; i++)
            own_marks[i] = data[2 + i];
        data += 2 + own_count;
        // 1: a run of any byte. 3 to 5: a run of that length
        BYTE kind[256] = {};
        for (int i = own_count; i--;)
            kind[own_marks[i]] = static_cast<BYTE>(i + 3);
        kind[mark] = 1;
        unsigned long long length = 0;
        for (const BYTE* q = data; q < data_end;)
        {
            BYTE t = kind[*q++];
            if (!t)
            {
                length++;
                continue;
            }
            if (q == data_end)
                return false;
            if (t == 1)
            {
                U c = *q++;
                if (!c)
                {
                    length++;
                    continue;
                }
                if (q == data_end)
                    return false;
                q++;
                length += c + 1;
            }
            else
            {
                q++;
                length += t;
            }
        }
        if (d->cur < d->base)
            d->cur = d->base;
        if (d->cur > d->base + d->size)
            d->cur = d->base + d->size;
        U at = static_cast<U>(d->cur - d->base);
        if (at + length + 16 > 0x7fffffff)
            return false;
        HANDLE mapping = nullptr;
        U total = static_cast<U>(length) + 2 * EDGE, len = 0, from = 0;
        BYTE* view = nullptr;
        if (apart && !at && !d->size && !w.of && length > 32u << 20 &&
            (mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, total, nullptr)) &&
            !(view = map_view(mapping, 0, total, &len)))
        {
            CloseHandle(mapping);
            mapping = nullptr;
        }
        if (!mapping && at + length + 16 > d->cap)
        {
            BYTE* b = static_cast<BYTE*>(game_malloc(at + static_cast<U>(length) + 16));
            if (b)
            {
                memcpy(b, d->base, at);
                game_free(d->base);
                d->base = b;
                d->cur = b + at;
                d->cap = at + static_cast<U>(length) + 16;
            }
            else if (!f_reserve(d, 0, (at + static_cast<U>(length)) / 4 * 5 + 64) || at + length + 16 > d->cap)
                return false;
        }
        BYTE *out = mapping ? view : d->cur, *edge = mapping ? view + len - EDGE : reinterpret_cast<BYTE*>(~0u);
        for (const BYTE* q = data; q < data_end;)
        {
            if (out >= edge)
            {
                U in = static_cast<U>(out - view);
                UnmapViewOfFile(view);
                from += in & ~(EDGE - 1);
                view = map_view(mapping, from, total, &len);
                if (!view)
                {
                    CloseHandle(mapping);
                    return false;
                }
                out = view + (in & EDGE - 1);
                edge = view + len - EDGE;
            }
            BYTE b = *q++, t = kind[b];
            if (!t)
            {
                *out++ = b;
                continue;
            }
            if (t == 1)
            {
                U c = *q++;
                if (!c)
                {
                    *out++ = b;
                    continue;
                }
                b = *q++;
                memset(out, b, c + 1);
                out += c + 1;
            }
            else
            {
                b = *q++;
                memset(out, b, t);
                out += t;
            }
        }
        // read position at the end, as the game leaves it
        if (mapping)
        {
            UnmapViewOfFile(view);
            w.of = d;
            w.h = mapping;
            w.total = total;
            wides++;
            BYTE* few = static_cast<BYTE*>(game_malloc(64));
            if (few)
            {
                game_free(d->base);
                d->base = few;
                d->cap = 64;
            }
            d->cur = d->base;
            d->size = w.pos = static_cast<U>(length);
            d->vt = reinterpret_cast<U>(wide_table + 1);
        }
        else
            finish(d, out);
        s->cur = const_cast<BYTE*>(data_end);
        return true;
    }

    static struct
    {
        BYTE sym, len;
    } code_table[8192];

    static int code_state;

    // from the game's tables: 13 bits to a symbol and the length of its code
    static bool codes()
    {
        if (code_state)
            return code_state > 0;
        const BYTE* t = exe + 0xa74080;
        const U* l = reinterpret_cast<const U*>(exe + 0x7f85bc);
        memset(code_table, 0, sizeof code_table);
        U n = 0;
        for (U b = 2; b <= 13; b++)
            for (U c = 0; c < 1u << b; c++)
            {
                BYTE s = t[1u << b | c];
                if (!s || s > 40 || l[s * 2] != b)
                    continue;
                for (U i = 0; i < 1u << (13 - b); i++)
                {
                    auto& x = code_table[c << (13 - b) | i];
                    if (!x.len)
                        x.sym = s, x.len = static_cast<BYTE>(b), n++;
                }
            }
        code_state = n > 8000 ? 1 : -1;
        return code_state > 0;
    }

    static bool pairs(Mem* d, Mem* s, U total)
    {
        if (!is_plain(d) || !is_plain(s) || d == s || s->cur < s->base || static_cast<U>(s->cur - s->base) > s->size || !codes())
            return false;
        U available = s->size - static_cast<U>(s->cur - s->base);
        if (!total)
            total = available;
        if (total > available || total < 4 || total > 0x1fffffff)
            return false;
        const BYTE* in = s->cur;
        Mem saved = *d;
        if (d->cur < d->base)
            d->cur = d->base;
        if (d->cur > d->base + d->size)
            d->cur = d->base + d->size;
        U at = static_cast<U>(d->cur - d->base);
        if (!f_reserve(d, 0, at + total * 2 + 128))
            return false;
        U bit = 0, bit_count = total * 8, dist_bits = 1, count = 0;
        BYTE *out = d->cur, *first = out, *end = d->base + d->cap - 64;
        bool ok = false;
        auto peek = [&](U bit) -> U
        {
            U i = bit >> 3;
            if (i + 4 <= total)
                return _byteswap_ulong(*reinterpret_cast<const U*>(in + i)) << (bit & 7);
            U window = 0;
            for (U k = 0; k < 4; k++)
                window = window << 8 | (i + k < total ? in[i + k] : 0);
            return window << (bit & 7);
        };
        for (;;)
        {
            if (out >= end)
            {
                U k = static_cast<U>(out - first);
                d->cur = out;
                if (!f_reserve(d, 0, d->cap / 4 * 5 + 128))
                    break;
                out = d->cur;
                first = out - k;
                end = d->base + d->cap - 64;
                if (out >= end)
                    break;
            }
            U window = peek(bit);
            auto c = code_table[window >> 19];
            if (!c.len || bit > bit_count)
                break;
            bit += c.len;
            if (c.sym == 1)
            {
                *out++ = static_cast<BYTE>(window << c.len >> 24);
                bit += 8;
                count++;
            }
            else
            {
                window = peek(bit);
                U n = dist_bits, dist;
                if (dist_bits >= 13)
                {
                    bit++;
                    if (window >> 31)
                        n = 9;
                    window <<= 1;
                }
                dist = window >> (32 - n);
                bit += n;
                if (!dist)
                {
                    ok = bit <= bit_count && total - (bit >> 3) <= 1000;
                    break;
                }
                if (dist > count)
                    break;
                const BYTE* src = out - dist;
                if (dist >= 8)
                    for (int i = 0; i < c.sym; i += 8)
                        *reinterpret_cast<unsigned long long*>(out + i) = *reinterpret_cast<const unsigned long long*>(src + i);
                else
                    for (int i = 0; i < c.sym; i++)
                        out[i] = src[i];
                out += c.sym;
                count += c.sym;
            }
            while (dist_bits < 14 && count >= (1u << dist_bits) - 1)
                dist_bits++;
        }
        // the game's code starts over
        if (!ok)
        {
            d->cur = d->base + (saved.cur < saved.base ? 0 : saved.cur - saved.base);
            return false;
        }
        finish(d, out);
        s->cur += total;
        s->bit = 0;
        return true;
    }

    static Mem* battle;
    static U(__fastcall* r_load)(Mem*, U, void*);

    // replaces only the call that loads a battle
    static U __fastcall f_load(Mem* d, U e, void* file)
    {
        close();
        battle = off ? nullptr : d;
        U r = r_load(d, e, file);
        battle = nullptr;
        return r;
    }

    static char __fastcall f_runs(Mem* d, U e, Mem* s, U x)
    {
        double t = ms();
        U n = s->size - static_cast<U>(s->cur - s->base);
        bool ok = !off && runs(d, s, d == battle);
        (ok ? fast : slow)[1]++;
        char r = ok ? 1 : r_runs(d, e, s, x);
        if (told)
            told(ok ? 1 : 3, n, d->size, ms() - t);
        return r;
    }

    static char __fastcall f_pairs(Mem* d, U e, Mem* s, U n)
    {
        double t = ms();
        bool ok = !off && pairs(d, s, n);
        (ok ? fast : slow)[0]++;
        char r = ok ? 1 : r_pairs(d, e, s, n);
        if (told)
            told(ok ? 0 : 2, n, static_cast<U>(d->cur - d->base), ms() - t);
        return r;
    }

    // between pictures
    static bool install(HMODULE m)
    {
        static bool did;
        if (did)
            return true;
        exe = reinterpret_cast<BYTE*>(m);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(exe + reinterpret_cast<IMAGE_DOS_HEADER*>(exe)->e_lfanew);
        if (nt->OptionalHeader.SizeOfImage != 0xb2b000)
            return false;

        struct
        {
            U rva;
            int n;
            const char* b;
            void* to;
            void** old;
        } hooks[] = {
            {0x2e5960, 5, "\x8b\x44\x24\x04\x56\x8b\xf1\x3b\x86", static_cast<void*>(h_reserve), reinterpret_cast<void**>(&r_reserve)},
            {0x2e3c70, 8, "\x83\xec\x14\x53\x8b\x5c\x24\x1c\x55", static_cast<void*>(f_runs), reinterpret_cast<void**>(&r_runs)},
            {0x2e45c0, 5, "\x83\xec\x20\x53\x55\x56\x57\x8b\xd9", static_cast<void*>(f_pairs), reinterpret_cast<void**>(&r_pairs)}};

        for (auto& hook : hooks)
            if (memcmp(exe + hook.rva, hook.b, 9))
                return false;
        if (memcmp(exe + 0x2e5a10, "\x57\x8b\xf9\x8b\x8f\x30\x04\x00\x00", 9))
            return false;
        U* call = reinterpret_cast<U*>(exe + 0x351767);
        void** old = reinterpret_cast<void**>(exe + 0x834a30);
        bool wide = exe[0x351766] == 0xe8 && *call + reinterpret_cast<U>(call + 1) == reinterpret_cast<U>(exe) + 0x2e3680 &&
                    old[1] == exe + 0x2e5a10 && old[2] == exe + 0x2e5b90 && old[3] == exe + 0x2e5c60 && old[8] == exe + 0x2e5720 &&
                    old[9] == exe + 0x2e5d10 && old[10] == exe + 0x2e5d10;
        BYTE* trampoline = static_cast<BYTE*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        if (!trampoline)
            return false;
        did = true;
        for (auto& hook : hooks)
        {
            BYTE* p = exe + hook.rva;
            memcpy(trampoline, p, hook.n);
            trampoline[hook.n] = 0xe9;
            *reinterpret_cast<U*>(trampoline + hook.n + 1) = reinterpret_cast<U>(p + hook.n) - reinterpret_cast<U>(trampoline + hook.n + 5);
            *hook.old = trampoline;
            trampoline += 16;
            DWORD o;
            if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &o))
                return false;
            *p = 0xe9;
            *reinterpret_cast<U*>(p + 1) = reinterpret_cast<U>(hook.to) - reinterpret_cast<U>(p) - 5;
            VirtualProtect(p, 5, o, &o);
            FlushInstructionCache(GetCurrentProcess(), p, 5);
        }
        if (wide)
        {
            memcpy(wide_table, old, sizeof wide_table);
            void* wide_functions[] = {
                static_cast<void*>(w_write), static_cast<void*>(w_read), static_cast<void*>(w_seek), wide_table[4],
                static_cast<void*>(w_left),  static_cast<void*>(w_cut),  static_cast<void*>(w_room), static_cast<void*>(w_end),
                static_cast<void*>(w_copy),  static_cast<void*>(w_copy)};
            memcpy(wide_table + 1, wide_functions, sizeof wide_functions);
            r_load = reinterpret_cast<U(__fastcall*)(Mem*, U, void*)>(exe + 0x2e3680);
            DWORD o;
            if (VirtualProtect(call, 4, PAGE_EXECUTE_READWRITE, &o))
            {
                *call = reinterpret_cast<U>(f_load) - reinterpret_cast<U>(call + 1);
                VirtualProtect(call, 4, o, &o);
                FlushInstructionCache(GetCurrentProcess(), call, 4);
            }
        }
        return true;
    }
}
