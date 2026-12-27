// Faster versions of three slow places in the game's code, with the same results.
// install() again with another mask puts the original bytes back. Main thread, between frames only.
#pragma once
#include <windows.h>
#include <string.h>
#include <emmintrin.h>
#pragma warning(push)
#pragma warning(disable : 4731)

namespace patch
{
    using U = unsigned;
    using U64 = unsigned long long;

    enum
    {
        SCAN = 1, // path search: finds a node in the open list by its address (0x4e6e46)
        LOOK = 2, // path search: a bitmap instead of a tree walk for the avoid set (0x4e67ed)
        EVENT = 4, // replay: events already played are not read again (0x7dc1a8)
        SHADOW = 8 // the original decides, ours is compared (cn.bad)
    };

    struct Stats
    {
        U64 scanned, evskip; // nodes not read, events not read
        U scan, scanlost; // searches; node not in the list, original loop used
        U look, miss, hit, orig, builds; // lookups: answered no, answered yes, left to the original; bitmaps built
        U ev, evhit; // event loops, and those that skipped something
        U cmp[3], bad[3]; // SHADOW: comparisons and differences for SCAN, LOOK, EVENT
    };

    static Stats cn;
    static U shadow, tid, live; // live: installed sites
    static BYTE* exe;

    // SCAN. In: edi = edx = begin, ecx = end, esi = node. Compares the node's address where the game compares ids.
    // Same answer, as ids in the open list are unique: a node is only made if the hash has none with that id, and
    // the start node, which is not in the hash, has left the list before the first scan.
    static void *scan_found, *scan_loop;

    static __declspec(naked) void h_scan()
    {
        __asm
        {
            inc cn.scan
            movd xmm0, esi
            pshufd xmm0, xmm0, 0
            lea esi, [ecx - 64]
            cmp edx, esi
            ja tail
        more:
            movdqu xmm1, [edx]
            movdqu xmm2, [edx + 16]
            movdqu xmm3, [edx + 32]
            movdqu xmm4, [edx + 48]
            pcmpeqd xmm1, xmm0
            pcmpeqd xmm2, xmm0
            pcmpeqd xmm3, xmm0
            pcmpeqd xmm4, xmm0
            packssdw xmm1, xmm2
            packssdw xmm3, xmm4
            packsswb xmm1, xmm3
            pmovmskb eax, xmm1
            test eax, eax
            jne hit
            add edx, 64
            cmp edx, esi
            jbe more
        tail:
            movd eax, xmm0
        one:
            cmp edx, ecx
            je lost
            cmp [edx], eax
            je got
            add edx, 4
            jmp one
        hit:
            bsf eax, eax
            lea edx, [edx + eax * 4]
            movd eax, xmm0
        got:
            mov esi, edx
            sub esi, edi
            shr esi, 2
            add dword ptr cn.scanned, esi
            adc dword ptr cn.scanned + 4, 0
            add edx, 4
            mov esi, [eax + 10h]
            jmp scan_found
        lost:
            inc cn.scanlost
            mov esi, [eax + 10h]
            mov edx, edi
            jmp scan_loop
        }
    }

    static void __cdecl shadow_scan(U** b, U** e, U* node)
    {
        U **p = b, **q = b;
        while (p != e && *p != node)
            p++;
        while (q != e && (*q)[4] != node[4])
            q++;
        cn.cmp[0]++;
        if (p != q)
            cn.bad[0]++;
    }

    static __declspec(naked) void h_scan_shadow()
    {
        __asm
        {
            push ecx
            push esi
            push ecx
            push edi
            call shadow_scan
            add esp, 12
            pop ecx
            mov edx, edi
            mov esi, [esi + 10h]
            jmp scan_loop
        }
    }

    // LOOK. The avoid set does not change during a search (0x4e64a0), so its bitmap is built once enough lookups
    // have come to repay it. A tile is x << 15 | y, and tiles 256 apart share a bit: a clear bit always means "not in
    // the set", a set bit only means "in the set" if the set fits in 256 x 256 tiles. Else the original decides.
    // std::set<unsigned>
    struct Node
    {
        Node *left, *parent, *right;
        BYTE color, isnil;
        U key;
    };

    struct Set
    {
        Node* head;
        U size;
    };

    static U tile_bits[2048], bitmap_ready, bitmap_exact, lookups, min_x, min_y, span_x, span_y;
    static Set* bitmap_set;
    static void *look_orig, *look_no, *look_yes, *enter_back;

    static U __cdecl build_bitmap(Set* s)
    {
        if (++lookups < s->size / 8)
            return 0;
        U max_x = 0, max_y = 0;
        min_x = min_y = ~0u;
        span_x = span_y = 0;
        bitmap_exact = 1;
        memset(tile_bits, 0, sizeof tile_bits);
        cn.builds++;
        Node* stack[128];
        int depth = 0;
        if (!s->head->parent->isnil)
            stack[depth++] = s->head->parent;
        // a red-black tree is at most 64 deep, and one entry waits per level
        while (depth)
        {
            Node* p = stack[--depth];
            U x = p->key >> 15, y = p->key & 0x7fff, i = (x & 255) << 8 | (y & 255);
            tile_bits[i >> 5] |= 1u << (i & 31);
            if (x < min_x)
                min_x = x;
            if (x > max_x)
                max_x = x;
            if (y < min_y)
                min_y = y;
            if (y > max_y)
                max_y = y;
            if (depth > 125)
                return 0;
            if (!p->right->isnil)
                stack[depth++] = p->right;
            if (!p->left->isnil)
                stack[depth++] = p->left;
        }
        if (min_x != ~0u)
        {
            span_x = max_x - min_x;
            span_y = max_y - min_y;
            bitmap_exact = span_x < 256 && span_y < 256;
        }
        bitmap_set = s;
        return bitmap_ready = 1;
    }

    static __declspec(naked) void h_enter()
    {
        __asm
        {
            mov dword ptr [ebp - 4], 0
            mov bitmap_ready, 0
            mov lookups, 0
            jmp enter_back
        }
    }

    // in: ecx = set, [ebp-448h] = tile; eax, ecx, edx are free at both exits
    static __declspec(naked) void h_look()
    {
        __asm
        {
            mov eax, fs:[24h]
            cmp eax, tid
            jne orig
            inc cn.look
            cmp bitmap_ready, 0
            je stale
        have:
            cmp ecx, bitmap_set
            jne orig
            mov eax, [ebp - 448h]
            mov edx, eax
            shr edx, 15
            and eax, 7fffh
            mov ecx, edx
            sub ecx, min_x
            cmp ecx, span_x
            ja no
            mov ecx, eax
            sub ecx, min_y
            cmp ecx, span_y
            ja no
            shl edx, 8
            and edx, 0ff00h
            and eax, 0ffh
            or eax, edx
            mov ecx, eax
            shr ecx, 5
            mov ecx, tile_bits[ecx * 4]
            bt ecx, eax
            jnc no
            cmp bitmap_exact, 0
            je orig
            inc cn.hit
            jmp look_yes
        no:
            inc cn.miss
            jmp look_no
        stale:
            push ecx
            call build_bitmap
            pop ecx
            test eax, eax
            jne have
        orig:
            inc cn.orig
            mov ecx, [ebx + 18h]
            mov ecx, [ecx + 30h]
            mov eax, [ecx]
            mov [ebp - 41ch], eax
            jmp look_orig
        }
    }

    static void __cdecl shadow_look(Set* s, U id)
    {
        if (GetCurrentThreadId() != tid)
            return;
        cn.look++;
        if (!bitmap_ready && !build_bitmap(s))
            return;
        // 0: no, 1: yes, 2: unknown
        U x = id >> 15, y = id & 0x7fff, i = (x & 255) << 8 | (y & 255);
        int r = 1;
        if (s != bitmap_set)
            r = 2;
        else if (x - min_x > span_x || y - min_y > span_y || !(tile_bits[i >> 5] >> (i & 31) & 1))
            r = 0;
        else if (!bitmap_exact)
            r = 2;
        Node *b = s->head, *p = b->parent;
        while (!p->isnil)
            if (p->key >= id)
            {
                b = p;
                p = p->left;
            }
            else
                p = p->right;
        int o = !b->isnil && id >= b->key;
        cn.cmp[1]++;
        if (r != 2 && r != o)
            cn.bad[1]++;
    }

    static __declspec(naked) void h_look_shadow()
    {
        __asm
        {
            push dword ptr [ebp - 448h]
            push ecx
            call shadow_look
            pop ecx
            pop eax
            mov eax, [ecx]
            mov [ebp - 41ch], eax
            jmp look_orig
        }
    }

    // EVENT. The last pass read known_count events from known_from on, none later than known_time. If all that has
    // been played, the next pass starts at the last of them. Adding at the back of the queue leaves them alone;
    // clear, sort and erase (hooked below) raise queue_gen, and then nothing is known.
    static U known_count, known_from, known_time, known_gen, queue_gen = 1, pass_frame, pass_from, pass_gen;
    static U *q_proxy, *q_off;
    static void *ev_loop, *ev_empty, *ev_exit;

    static void __cdecl shadow_event(U off, U n, U done, U limit)
    {
        U** map = reinterpret_cast<U**>(q_proxy[1]);
        U mask = q_proxy[2] - 1;
        cn.cmp[2]++;
        for (U i = off; i < off + n; i++)
        {
            U t = reinterpret_cast<U**>(map[i >> 2 & mask])[i & 3][2];
            if (t > done || t > limit)
            {
                cn.bad[2]++;
                return;
            }
        }
    }

    // in: esi = first, eax = end, edx = time limit, edi = game; ecx = [ebp-24h] at the exit
    static __declspec(naked) void h_ev_in()
    {
        __asm
        {
            cmp esi, eax
            je empty
            inc cn.ev
            mov pass_frame, 0
            cmp dword ptr [ebp - 1ch], 2
            je plain
            mov pass_frame, ebp
            mov pass_from, esi
            mov ecx, queue_gen
            mov pass_gen, ecx
            cmp ecx, known_gen
            jne plain
            cmp esi, known_from
            jne plain
            mov ecx, known_count
            cmp ecx, 2
            jb plain
            sub eax, esi
            cmp eax, ecx
            jb plain
            mov eax, [edi + 0c51ch]
            cmp eax, known_time
            jb plain
            cmp edx, known_time
            jb plain
            cmp shadow, 0
            jne check
            dec ecx
            add esi, ecx
            add dword ptr cn.evskip, ecx
            adc dword ptr cn.evskip + 4, 0
            inc cn.evhit
        plain:
            mov ecx, [ebp - 24h]
            jmp ev_loop
        empty:
            jmp ev_empty
        check:
            push edx
            push edx
            push eax
            push ecx
            push esi
            call shadow_event
            add esp, 16
            pop edx
            jmp plain
        }
    }

    // esi = first event not read
    static __declspec(naked) void h_ev_out()
    {
        __asm
        {
            cmp pass_frame, ebp
            jne no
            mov eax, queue_gen
            cmp eax, pass_gen
            jne no
            mov ecx, q_off
            mov ecx, [ecx]
            cmp ecx, pass_from
            jne no
            mov known_gen, eax
            mov known_from, ecx
            mov eax, esi
            sub eax, ecx
            mov known_count, eax
            mov eax, [ebp - 14h]
            mov known_time, eax
            jmp done
        no:
            mov known_count, 0
        done:
            mov pass_frame, 0
            mov ecx, q_proxy
            mov ecx, [ecx]
            jmp ev_exit
        }
    }

    // rel: offsets of absolute addresses in bytes, 0 ends
    struct Code
    {
        U site, rva, size;
        const char* bytes;
        BYTE rel[8];
    };

    static const Code expected_code[] = {
        {SCAN,
         0xe6e30,
         85,
         "\x8b\x85\x04\xfc\xff\xff\x8b\x78\x0c\x8b\xd7\x8b\x48\x10\x3b\xf9\x0f\x84\xa4\x00\x00\x00\x8b\x76"
         "\x10\x0f\x1f\x80\x00\x00\x00\x00\x8b\x02\x83\xc2\x04\x39\x70\x10\x74\x09\x3b\xd1\x75\xf2\xe9\x87"
         "\x00\x00\x00\x2b\xd7\xc1\xfa\x02\x83\xfa\x02\x7c\x7d\xff\xb5\xf0\xfb\xff\xff\x89\x85\x14\xfc\xff"
         "\xff\x8d\x85\x14\xfc\xff\xff\x50\x51\x8b\xcf\xeb\x5c",
         {0}},
        {SCAN, 0xe6eea, 6, "\x8b\x85\x08\xfc\xff\xff", {0}},
        {LOOK, 0xe6521, 19, "\xc7\x45\xfc\x00\x00\x00\x00\x8b\x06\xc7\x85\xa4\xfb\xff\xff\x00\x00\x00\x00", {0}},
        {LOOK,
         0xe67e3,
         114,
         "\x8b\x4b\x18\x8b\x49\x30\x85\xc9\x74\x62\x8b\x01\x89\x85\xe4\xfb\xff\xff\x8d\x85\xb8\xfb\xff\xff"
         "\x50\x8d\x85\x5c\xfb\xff\xff\x50\xe8\x08\x11\x00\x00\x8b\x95\x64\xfb\xff\xff\x80\x7a\x0d\x00\x75"
         "\x0f\x8b\x85\x10\xfc\xff\xff\x3b\x42\x10\x72\x04\xb1\x01\xeb\x02\x32\xc9\x8b\x85\xe4\xfb\xff\xff"
         "\x84\xc9\x0f\x45\xc2\x3b\x85\xe4\xfb\xff\xff\x74\x17\x8b\x85\xd0\xfb\xff\xff\xbf\x27\x23\x00\x00"
         "\x89\xbc\x85\x60\xfd\xff\xff\xe9\xc8\x00\x00\x00\x8b\x4b\x18\x8b\x95\xcc",
         {0}},
        {LOOK,
         0xe7910,
         73,
         "\x8b\x09\x8b\x54\x24\x04\x8b\x41\x04\x89\x02\xc7\x42\x04\x00\x00\x00\x00\x89\x4a\x08\x80\x78\x0d"
         "\x00\x75\x29\x8b\x4c\x24\x08\x56\x8b\x31\x89\x02\x39\x70\x10\x73\x07\x8b\x40\x08\x33\xc9\xeb\x0a"
         "\x89\x42\x08\xb9\x01\x00\x00\x00\x8b\x00\x89\x4a\x04\x80\x78\x0d\x00\x74\xdf\x5e\x8b\xc2\xc2\x08"
         "\x00",
         {0}},
        {EVENT,
         0x3dc1a8,
         192,
         "\x3b\xf0\x0f\x84\xae\x00\x00\x00\xeb\x03\x8b\x4d\xdc\x85\xc9\x74\x04\x8b\x09\xeb\x02\x33\xc9\x89"
         "\x4d\xcc\x8b\xc6\x8b\x49\x08\xc1\xe8\x02\x49\x23\xc8\x89\x45\xbc\x8b\xc6\x83\xe0\x03\x89\x45\xe0"
         "\x8b\x45\xcc\x8b\x40\x04\x8b\x04\x88\x8b\x4d\xe0\x8b\x04\x88\x8b\x48\x08\x3b\xca\x77\x67\x83\x7d"
         "\xe4\x02\x75\x0b\x8b\x45\xdc\x85\xc0\x74\x29\x8b\x00\xeb\x27\x3b\x8f\x1c\xc5\x00\x00\x76\x3a\xa1"
         "\x24\x3e\xe7\x00\x85\xc9\xba\x01\x00\x00\x00\x0f\x44\xca\x89\x48\x10\x8b\x45\xdc\x85\xc0\x74\x04"
         "\x8b\x00\xeb\x02\x33\xc0\x8b\x48\x08\x8b\x40\x04\x49\x23\x4d\xbc\x8b\x04\x88\x8b\x4d\xe0\x8b\x0c"
         "\x88\x8b\x01\xff\x50\x10\x8b\x55\xec\xa1\xd0\x8e\xe7\x00\x46\x03\x05\xcc\x8e\xe7\x00\x3b\xf0\x0f"
         "\x85\x5d\xff\xff\xff\x8b\x0d\xc0\x8e\xe7\x00\x89\x4d\xe0\x83\x7d\xe4\x02\x0f\x85\xbe\x00\x00\x00",
         {96, 154, 161, 175}},
        {EVENT, 0x3dc7ec, 23, "\x8b\x7d\xe8\x8b\x45\xec\x8b\x75\xd8\x89\x87\x1c\xc5\x00\x00\x3b\xc6\x0f\x82\x6d\xf9\xff\xff", {0}},
        {EVENT, 0x24b8f0, 7, "\x51\x8b\x0d\xcc\x8e\xe7\x00", {3}},
        {EVENT, 0x24ba30, 6, "\x53\x8b\xdc\x83\xec\x08", {0}},
        {EVENT, 0x25eef0, 6, "\x55\x8b\xec\x83\xe4\xf8", {0}},
    };

    static bool code_matches(const Code& c)
    {
        BYTE b[256];
        memcpy(b, c.bytes, c.size);
        U d = reinterpret_cast<U>(exe) - 0x400000;
        for (int i = 0; c.rel[i]; i++)
            *reinterpret_cast<U*>(b + c.rel[i]) += d;
        return !memcmp(exe + c.rva, b, c.size);
    }

    struct Site
    {
        U site, rva, size;
        BYTE old[8];
    };

    static Site sites[] = {{SCAN, 0xe6e46, 5},   {LOOK, 0xe6521, 7},   {LOOK, 0xe67ed, 8},   {EVENT, 0x3dc1a8, 8},
                           {EVENT, 0x3dc255, 6}, {EVENT, 0x24b8f0, 7}, {EVENT, 0x24ba30, 6}, {EVENT, 0x25eef0, 6}};

    static bool write_code(U rva, const BYTE* b, U n)
    {
        DWORD o, o2;
        if (!VirtualProtect(exe + rva, n, PAGE_EXECUTE_READWRITE, &o))
            return false;
        memcpy(exe + rva, b, n);
        VirtualProtect(exe + rva, n, o, &o2);
        FlushInstructionCache(GetCurrentProcess(), exe + rva, n);
        return true;
    }

    static bool hook(Site& s, void* to)
    {
        memcpy(s.old, exe + s.rva, s.size);
        BYTE b[8];
        memset(b, 0x90, 8);
        b[0] = 0xe9;
        *reinterpret_cast<U*>(b + 1) = reinterpret_cast<U>(to) - reinterpret_cast<U>(exe + s.rva + 5);
        return write_code(s.rva, b, s.size);
    }

    static bool uninstall_site(U site)
    {
        bool ok = true;
        for (auto& s : sites)
            if (s.site == site)
                ok &= write_code(s.rva, s.old, s.size);
        if (ok)
            live &= ~site;
        return ok;
    }

    static BYTE* stubs; // "inc gen", the function's first instructions, jump back

    static bool install_site(U site)
    {
        for (auto& c : expected_code)
            if (c.site == site && !code_matches(c))
                return false;
        void* to[8] = {shadow ? h_scan_shadow : h_scan, h_enter, shadow ? h_look_shadow : h_look, h_ev_in, h_ev_out};
        bool ok = true;
        if (site == SCAN)
        {
            scan_found = exe + 0xe6e63;
            scan_loop = exe + 0xe6e50;
        }
        if (site == LOOK)
        {
            enter_back = exe + 0xe6528;
            look_orig = exe + 0xe67f5;
            look_no = exe + 0xe684f;
            look_yes = exe + 0xe6838;
            bitmap_ready = lookups = 0;
        }
        if (site == EVENT)
        {
            if (!stubs)
                stubs = static_cast<BYTE*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
            if (!stubs)
                return false;
            for (int i = 5; i < 8; i++)
            {
                BYTE* p = stubs + (i - 5) * 32;
                Site& s = sites[i];
                to[i] = p;
                p[0] = 0xff;
                p[1] = 0x05;
                *reinterpret_cast<U**>(p + 2) = &queue_gen;
                memcpy(p + 6, exe + s.rva, s.size);
                p += 6 + s.size;
                p[0] = 0xe9;
                *reinterpret_cast<U*>(p + 1) = reinterpret_cast<U>(exe + s.rva + s.size) - reinterpret_cast<U>(p + 5);
            }
            FlushInstructionCache(GetCurrentProcess(), stubs, 96);
            ev_loop = exe + 0x3dc1b5;
            ev_empty = exe + 0x3dc25e;
            ev_exit = exe + 0x3dc25b;
            q_proxy = reinterpret_cast<U*>(exe + 0xa78ec0);
            q_off = q_proxy + 3;
            known_count = 0;
            pass_frame = 0;
            queue_gen++;
        }
        U done = 0;
        for (int i = 0; i < 8 && ok; i++)
            if (sites[i].site == site)
            {
                ok = hook(sites[i], to[i]);
                if (ok)
                    done |= 1 << i;
            }
        if (!ok)
        {
            for (int i = 0; i < 8; i++)
                if (done >> i & 1)
                    write_code(sites[i].rva, sites[i].old, sites[i].size);
            return false;
        }
        live |= site;
        return true;
    }

    // true: exactly the sites in mask are now installed. A site whose code is not as expected is left alone
    static bool install(HMODULE h, unsigned mask)
    {
        if (exe && exe != reinterpret_cast<BYTE*>(h) && live)
            return false;
        exe = reinterpret_cast<BYTE*>(h);
        auto* d = reinterpret_cast<IMAGE_DOS_HEADER*>(exe);
        if (d->e_magic != IMAGE_DOS_SIGNATURE)
            return false;
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(exe + d->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.SizeOfImage != 0xb2b000)
            return false;
        U new_shadow = mask & SHADOW;
        mask &= SCAN | LOOK | EVENT;
        tid = GetCurrentThreadId();
        for (U s = 1; s < 8; s *= 2)
            if (live & s && (!(mask & s) || new_shadow != shadow))
                uninstall_site(s);
        if (!live)
            shadow = new_shadow;
        else if (new_shadow != shadow)
            return false;
        for (U s = 1; s < 8; s *= 2)
            if (mask & ~live & s)
                install_site(s);
        return live == mask;
    }
}

#pragma warning(pop)
