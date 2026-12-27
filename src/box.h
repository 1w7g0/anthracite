// Selecting units with a box (Shift and drag). The game starts the box at the first movement and chooses only
// while drawing, so fast drags miss units. Here the box starts at the press, and release chooses once more,
// with the unit positions of the last picture.
#pragma once
#include "units.h"
#include <vector>

namespace box
{
    using U = unsigned;

    struct At
    {
        U unit;
        int x, y;
    };

    static std::vector<At> last; // icons of the last picture
    static BYTE* lastgame;
    static bool on;

    struct List
    {
        U *b, *e, *cap;
    };

    static void(__stdcall* r_choose)(List*);
    static char(__stdcall* r_mouse)(int, int, int);
    static U again; // times chosen on release

    // the map part of the window; box corners and icon positions are relative to it
    static BYTE* view()
    {
        BYTE* w = units::world();
        return w ? *reinterpret_cast<BYTE**>(w + 0x20) : nullptr;
    }

    // once per picture, with the units whose icons were drawn: the camera is only known here
    static void __stdcall f_choose(List* list)
    {
        BYTE* g = units::game();
        if (on)
        {
            double model[16], proj[16];
            int port[4];
            auto getdouble = *reinterpret_cast<void(__stdcall**)(U, double*)>(units::exe + 0x5d424c);
            auto getint = *reinterpret_cast<void(__stdcall**)(U, int*)>(units::exe + 0x5d42bc);
            last.clear();
            lastgame = g;
            if (list->b != list->e)
            {
                getint(0xba2, port);
                getdouble(0xba6, model);
                getdouble(0xba7, proj);
            }
            for (U* q = list->b; q < list->e; q++)
            {
                struct
                {
                    U vt;
                    float x, y, z;
                } pos = {reinterpret_cast<U>(units::exe) + 0x82127c};

                units::method<void*>(reinterpret_cast<void*>(*q), 0x18, &pos, 1);
                double eye[4], clip[4];
                for (int i = 0; i < 4; i++)
                    eye[i] = model[i] * pos.x + model[4 + i] * pos.y + model[8 + i] * pos.z + model[12 + i];
                for (int i = 0; i < 4; i++)
                    clip[i] = proj[i] * eye[0] + proj[4 + i] * eye[1] + proj[8 + i] * eye[2] + proj[12 + i] * eye[3];
                if (clip[3] > 1e-6)
                    last.push_back({*q, static_cast<int>((clip[0] / clip[3] + 1) * port[2] / 2 + .5),
                                    static_cast<int>((clip[1] / clip[3] + 1) * port[3] / 2 + .5)});
            }
        }
        if (g && *reinterpret_cast<int*>(g + 0x38) == 7)
            r_choose(list);
    }

    static void choose(BYTE* g)
    {
        int* corners = reinterpret_cast<int*>(g + 0x3f8);
        int was[4] = {corners[0], corners[1], corners[2], corners[3]}, x0 = min(corners[0], corners[2]), x1 = max(corners[0], corners[2]),
            y0 = min(corners[1], corners[3]), y1 = max(corners[1], corners[3]);
        std::vector<U> in;
        for (auto& a : last)
            if (a.x >= x0 && a.x <= x1 && a.y >= y0 && a.y <= y1)
                in.push_back(a.unit);
        // already checked against the box, so give the game one that holds everything
        U none = 0;
        List list = {in.empty() ? &none : in.data(), in.empty() ? &none : in.data() + in.size(), nullptr};
        list.cap = list.e;
        corners[0] = corners[1] = -10000000;
        corners[2] = corners[3] = 10000000;
        r_choose(&list);
        memcpy(corners, was, 16);
        again++;
    }

    // what: 0 moved, 2 left down, 4 left up
    static char __stdcall f_mouse(int what, int x, int y)
    {
        BYTE *g = units::game(), *mouse = units::ok() ? *reinterpret_cast<BYTE**>(units::exe + 0xa78108) : nullptr, *keys = units::input();
        if (!on || !g || !mouse || !keys)
            return r_mouse(what, x, y);
        int* mode = reinterpret_cast<int*>(g + 0x38);
        int* corners = reinterpret_cast<int*>(g + 0x3f8);
        BYTE* map = view();
        if (!map)
            return r_mouse(what, x, y);
        if (lastgame != g)
            last.clear();
        int left = *reinterpret_cast<short*>(map + 0x10), top = *reinterpret_cast<short*>(map + 0x12),
            pressx = *reinterpret_cast<int*>(mouse + 8), pressy = *reinterpret_cast<int*>(mouse + 12);
        auto start = [&](int was)
        {
            if (was != 7 && *mode == 7)
            {
                corners[0] = pressx - left;
                corners[1] = pressy - top;
                corners[2] = x - left;
                corners[3] = y - top;
            }
        };
        // press, drag and release between two pictures
        if (what == 4 && *mode == 0 && mouse[0x10] && keys[0x29] && (abs(x - pressx) >= 2 || abs(y - pressy) >= 2))
        {
            r_mouse(0, x, y);
            start(0);
        }
        if (what == 4 && *mode == 7)
        {
            if (corners[0] < 0)
                corners[0] = pressx - left, corners[1] = pressy - top;
            corners[2] = x - left;
            corners[3] = y - top;
            choose(g);
        }
        int was = *mode;
        char result = r_mouse(what, x, y);
        start(was);
        return result;
    }

    // call between pictures
    static bool install()
    {
        if (on || !units::ok())
            return on;
        BYTE* e = units::exe;
        if (memcmp(e + 0x1502e0, "\x55\x8b\xec\x6a\xff", 5) || memcmp(e + 0x342160, "\x55\x8b\xec\x6a\xff", 5) ||
            memcmp(e + 0x3b747f, "\x75\x5b", 2) || memcmp(e + 0x3b7ecd, "\x75\x1a", 2) ||
            *reinterpret_cast<U*>(e + 0x33fe57) + reinterpret_cast<U>(e + 0x33fe5b) != reinterpret_cast<U>(e) + 0x1502e0 ||
            *reinterpret_cast<U*>(e + 0x3b7ed7) + reinterpret_cast<U>(e + 0x3b7edb) != reinterpret_cast<U>(e) + 0x342160)
            return false;
        auto put = [](BYTE* p, const void* d, U n)
        {
            DWORD old;
            VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old);
            memcpy(p, d, n);
            VirtualProtect(p, n, old, &old);
            FlushInstructionCache(GetCurrentProcess(), p, n);
        };
        r_mouse = reinterpret_cast<char(__stdcall*)(int, int, int)>(e + 0x1502e0);
        r_choose = reinterpret_cast<void(__stdcall*)(List*)>(e + 0x342160);
        U a = reinterpret_cast<U>(f_mouse) - reinterpret_cast<U>(e + 0x33fe5b),
          b = reinterpret_cast<U>(f_choose) - reinterpret_cast<U>(e + 0x3b7edb);
        put(e + 0x33fe57, &a, 4);
        put(e + 0x3b7ed7, &b, 4);
        // list the units in every picture, not only once a box is open
        put(e + 0x3b747f, "\x90\x90", 2);
        put(e + 0x3b7ecd, "\x90\x90", 2);
        return on = true;
    }
}
