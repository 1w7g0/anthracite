// While an order is being given, the game recolours the whole map on every picture: the marks are cleared
// (0x7ac0e7) and set again (0x7abf60), which sets the "changed" flag (world+0x4f). Here both raise bit 2 instead
// of bit 1, and only the patches of 7 x 7 m under marks that really changed are redone.
#pragma once
#include "units.h"
#include "camera.h"

namespace tint
{
    using U = unsigned;
    // 0: as the game does it, 1: on
    static int mode;
    static bool hooked;
    static U full, quick, painted_marks[3];
    static double tfull, tquick;
    static void(__fastcall* r_all)(BYTE*, int);

    // what was there before the marks
    struct Cell
    {
        int index;
        float color[3];
    };

    struct Tile
    {
        BYTE* ptr;
        int level;
    };

    static Cell cells[147];
    static Tile tiles[12];
    static int cell_count, tile_count;

    struct Key
    {
        BYTE *map, *col, *type;
        U points, width, a, b, c, d;
        U zone;
    } static key;

    static bool key_valid;

    static Key current_key(BYTE* w)
    {
        BYTE *m = *reinterpret_cast<BYTE**>(w + 0x14), *g = units::game();
        Key k = {};
        if (!m || !g)
            return k;
        k.map = m;
        k.col = *reinterpret_cast<BYTE**>(m + 0x116f44);
        k.type = *reinterpret_cast<BYTE**>(m + 0x117000);
        k.points = *reinterpret_cast<U*>(m + 0x20);
        k.width = *reinterpret_cast<U*>(m + 0xc);
        k.a = g[0x8d0];
        k.b = *reinterpret_cast<U*>(g + 0x428);
        k.c = *reinterpret_cast<U*>(g + 0x8c0);
        k.d = *reinterpret_cast<U*>(w + 0xb2b0);
        U h = 2166136261u;
        for (U* p = reinterpret_cast<U*>(w + 0xa4f4 - 14 * 0x44); p < reinterpret_cast<U*>(w + 0xa4f4 + 0x3fc + 0x44); p++)
            h = (h ^ *p) * 16777619u;
        k.zone = h;
        return k;
    }

    // darkening by the kind of ground, which the game takes off last
    static float shade(BYTE* m, int x, int y)
    {
        if (x < 0 || y < 0 || x > static_cast<int>(*reinterpret_cast<float*>(m + 4) - 1) ||
            y > static_cast<int>(*reinterpret_cast<float*>(m + 8) - 1))
            return 0;
        BYTE t = (*reinterpret_cast<BYTE**>(m + 0x117000))[(*reinterpret_cast<int*>(m + 0x11700c) * y + x) * 12];
        return (units::exe + 0x6839f4)[t * 0xa8] / *reinterpret_cast<float*>(units::exe + 0x839640);
    }

    static void undo_marks()
    {
        for (int i = cell_count; i--;)
            memcpy(reinterpret_cast<float*>(key.col) + cells[i].index * 3, cells[i].color, 12);
        for (int i = tile_count; i--;)
            *reinterpret_cast<int*>(tiles[i].ptr + 0x6c) = tiles[i].level;
        if (tile_count)
            key.map[0x44] = 1;
        cell_count = tile_count = 0;
    }

    // The game's own colouring of one marked square (0x7cf780). It also counts the square in a sorted list, for which
    // a ready-made list with one entry stands in.
    static void paint(BYTE* sq, int which, BYTE* m)
    {
        struct Node
        {
            Node *l, *p, *r;
            BYTE red, nil;
            short pad;
            int x, y, n;
        } head, one;

        int kx = *reinterpret_cast<WORD*>(sq + 4) / 2, ky = *reinterpret_cast<WORD*>(sq + 6) / 2;
        head = {&one, &one, &one, 1, 1, 0, 0, 0, 0};
        one = {&head, &head, &head, 1, 0, 0, kx, ky, 0};
        Node* list[2] = {&head, reinterpret_cast<Node*>(1)};
        void* f = units::exe + 0x3cf780;
        Node** lp = list;
        __asm
            {
            push lp
            push m
            mov ecx, sq
            mov edx, which
            call f
            add esp, 8
            }
        int width = *reinterpret_cast<int*>(m + 0x14), height = *reinterpret_cast<int*>(m + 0x18);
        BYTE** tile_ptrs = *reinterpret_cast<BYTE***>(m + 0x94);
        for (int i = 0; i < 4; i++)
        {
            int x = kx - (i & 1), y = ky - (i >> 1);
            if (x < 0 || y < 0 || x >= width || y >= height)
                continue;
            BYTE* tile = tile_ptrs[y * width + x];
            int& level = *reinterpret_cast<int*>(tile + 0x6c);
            if (level < 4)
            {
                tiles[tile_count++] = {tile, level};
                level = 4;
            }
            m[0x44] = 1;
        }
    }

    // volatile, or the compiler keeps values in floating point registers, which the game's code overwrites
    static void (*volatile v_paint)(BYTE*, int, BYTE*) = paint;

    // colours the marked squares. false: nothing done, the ground is too dark to know its colour before darkening
    static bool paint_marks(BYTE* w)
    {
        BYTE* m = key.map;
        auto* col = reinterpret_cast<float*>(key.col);
        float dark[147];
        BYTE* squares[3] = {*reinterpret_cast<BYTE**>(w + 0xb2d0), *reinterpret_cast<BYTE**>(w + 0xb2d4),
                            *reinterpret_cast<BYTE**>(w + 0xb2d8)};
        for (BYTE* q : squares)
            if (q)
                for (int y = 0; y < 7; y++)
                    for (int x = 0; x < 7; x++)
                    {
                        int X = *reinterpret_cast<WORD*>(q + 4) * 8 + x, Y = *reinterpret_cast<WORD*>(q + 6) * 8 + y,
                            i = Y * static_cast<int>(key.width) + X;
                        if (i < 0 || static_cast<U>(i) >= key.points)
                        {
                            cell_count = 0;
                            return false;
                        }
                        bool twice = false;
                        for (int j = cell_count - 1; j >= 0 && !twice; j--)
                            twice = cells[j].index == i;
                        if (twice)
                            continue;
                        cells[cell_count].index = i;
                        memcpy(cells[cell_count].color, col + i * 3, 12);
                        dark[cell_count] = shade(m, X, Y);
                        if (dark[cell_count] > 0)
                            for (float v : cells[cell_count].color)
                                if (v <= 0)
                                {
                                    cell_count = 0;
                                    return false;
                                }
                        cell_count++;
                    }
        for (int i = 0; i < cell_count; i++)
            if (dark[i] > 0)
                for (int k = 0; k < 3; k++)
                    col[cells[i].index * 3 + k] += dark[i];
        for (int i = 0; i < 3; i++)
            if (squares[i])
                v_paint(squares[i], i, m);
        for (int i = 0; i < cell_count; i++)
            if (dark[i] > 0)
                for (int k = 0; k < 3; k++)
                {
                    float& v = col[cells[i].index * 3 + k];
                    v -= dark[i];
                    if (v < 0)
                        v = 0;
                }
        memcpy(painted_marks, w + 0xb2d0, 12);
        return true;
    }

    static void __fastcall h_all(BYTE* w, int)
    {
        if (!mode)
        {
            key_valid = false;
            r_all(w, 0);
            return;
        }
        if (!w[0x4f])
            return;
        double t = camera::ms(nullptr);
        Key found = current_key(w);
        bool same_key = key_valid && !memcmp(&found, &key, sizeof found);
        if (w[0x4f] == 2 && same_key && !memcmp(painted_marks, w + 0xb2d0, 12))
        {
            w[0x4f] = 0;
            return;
        }
        if (w[0x4f] == 2 && same_key)
        {
            undo_marks();
            if (paint_marks(w))
            {
                w[0x4f] = 0;
                quick++;
                tquick += camera::ms(nullptr) - t;
                return;
            }
            key_valid = false;
        }
        // not more often than the game does it
        U now_ms = *reinterpret_cast<U*>(units::input() + 8);
        if (now_ms < *reinterpret_cast<U*>(w + 0x50) + 0x7d)
            return;
        U* marks = reinterpret_cast<U*>(w + 0xb2d0);
        U keep[3];
        memcpy(keep, marks, 12);
        memset(marks, 0, 12);
        r_all(w, 0);
        memcpy(marks, keep, 12);
        full++;
        tfull += camera::ms(nullptr) - t;
        cell_count = tile_count = 0;
        key = current_key(w);
        key_valid = key.map && key.col && key.type;
        if (key_valid && !paint_marks(w))
            key_valid = false;
        if (!key_valid)
        {
            w[0x4f] = 1;
            *reinterpret_cast<U*>(w + 0x50) = 0;
            r_all(w, 0);
        }
    }

    static void __fastcall h_mark(BYTE* w, int, U a, U b, U c)
    {
        U* marks = reinterpret_cast<U*>(w + 0xb2d0);
        if (!mode)
        {
            if (marks[0] == a && marks[1] == b && marks[2] == c)
                return;
        }
        if (c == a || c == b)
            c = 0;
        if (b == a)
            b = 0;
        if (mode && marks[0] == a && marks[1] == b && marks[2] == c)
            return;
        marks[0] = a;
        marks[1] = b;
        marks[2] = c;
        if (!mode)
            w[0x4f] = 1;
        else
            w[0x4f] |= 2;
    }

    // "mov byte ptr [ebx+4fh], 1" or "or byte ptr [ebx+4fh], 2"
    static bool patch_clearing(bool ours)
    {
        BYTE* p = units::exe + 0x3ac105;
        DWORD o;
        if (memcmp(p, ours ? "\xc6\x43\x4f\x01" : "\x80\x4b\x4f\x02", 4))
            return !memcmp(p, ours ? "\x80\x4b\x4f\x02" : "\xc6\x43\x4f\x01", 4);
        if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &o))
            return false;
        memcpy(p, ours ? "\x80\x4b\x4f\x02" : "\xc6\x43\x4f\x01", 4);
        VirtualProtect(p, 4, o, &o);
        FlushInstructionCache(GetCurrentProcess(), p, 4);
        return true;
    }

    // between frames
    static bool install(int m)
    {
        if (!m)
        {
            if (BYTE* w = units::world())
                if (w[0x4f] & 2)
                    w[0x4f] = 1;
            mode = 0;
            if (hooked)
                patch_clearing(false);
            return true;
        }
        if (!hooked)
        {
            BYTE* p = units::exe + 0x3abf60;
            if (!units::ok() || memcmp(p, "\x8b\x54\x24\x0c\x56\x8b\x74\x24\x0c\x57\x8b\x7c\x24\x0c\x39\xb9", 16) ||
                memcmp(units::exe + 0x3cf780, "\x55\x8b\xec\x83\xe4\xf8\x83\xec\x08\x85\xc9", 11) ||
                memcmp(units::exe + 0x3cf610, "\x55\x8b\xec\x83\xe4\xf8\x83\xec\x24", 9) ||
                memcmp(units::exe + 0x3ac105, "\xc6\x43\x4f\x01", 4) ||
                !camera::hook(0x3cf830, static_cast<void*>(h_all), reinterpret_cast<void**>(&r_all)))
                return false;
            DWORD o;
            if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &o))
                return false;
            *p = 0xE9;
            *reinterpret_cast<U*>(p + 1) = reinterpret_cast<U>(h_mark) - reinterpret_cast<U>(p) - 5;
            VirtualProtect(p, 5, o, &o);
            FlushInstructionCache(GetCurrentProcess(), p, 5);
            hooked = true;
        }
        if (!patch_clearing(true))
            return false;
        mode = m;
        return true;
    }
}
