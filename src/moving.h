// Work the game does only while the camera moves, done with less.
//   SIGHT  whether the player sees each unit. With a still camera the game asks every 400 ms, with a moving one every picture
//   NEAR   how close the nearest tree is, for the depth range. The game looks at every tree of the map
//   LAND   which squares of the ground are in view. The game tests each one, also where all around it is in view
#pragma once
#include <windows.h>
#include <algorithm>
#include <intrin.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <vector>
#include "camera.h"
#include "units.h"

namespace moving
{
    using U = unsigned;

    static bool on;

    template <class T>
    static T field(U object, U offset)
    {
        return *reinterpret_cast<const T*>(object + offset);
    }

    static U global(U rva)
    {
        return *reinterpret_cast<const U*>(units::exe + rva);
    }

    struct Spot // where an enemy was last seen, as the game hands it out
    {
        U type;
        float x, y, z;
        U strength;
    };

    struct Sight
    {
        const void* unit;
        U round;
        U seen_until, spot_until; // ms
        bool seen, spotted;
        Spot spot;
    };

    enum : U
    {
        SIGHTS = 1 << 13,
        SHORTEST = 150 // ms an answer stays good. Up to 255 more, different for each unit, so that they do not all end at once
    };

    static Sight sights[SIGHTS];
    static U round = 1, now;

    // Everything else the answer depends on: who is selected, whose turn it is, how the view is set
    static void newpicture(U world)
    {
        now = field<U>(global(0xa73e24), 8);
        const U game = global(0xa7810c);
        const U selected = reinterpret_cast<U(__thiscall*)(U)>(units::exe + 0x348090)(game);
        const U state[] = {world,
                           selected,
                           field<U>(game, 0x38),
                           field<U>(game, 0x428),
                           field<U>(game, 0x434),
                           field<U>(game, 0x438),
                           field<U>(game, 0x8c0),
                           field<U>(game, 0x8c4),
                           global(0xa780fc),
                           field<U>(world, 0x44),
                           field<U>(world, 0xb2b0),
                           field<U>(world, 0xc5cc),
                           field<U>(world, 0xc5d0)};
        static U before[_countof(state)];
        if (memcmp(before, state, sizeof state))
        {
            memcpy(before, state, sizeof state);
            round++;
        }
    }

    static Sight& sight(U world, const void* unit)
    {
        if (now != field<U>(global(0xa73e24), 8))
            newpicture(world);
        const U hash = (reinterpret_cast<U>(unit) >> 4) * 2654435761u >> 19;
        Sight& s = sights[hash];
        if (s.unit != unit || s.round != round)
        {
            s.unit = unit;
            s.round = round;
            s.seen_until = s.spot_until = now;
        }
        return s;
    }

    static U until(const void* unit)
    {
        return now + SHORTEST + (reinterpret_cast<U>(unit) * 2654435761u >> 24);
    }

    static bool good(U limit)
    {
        return static_cast<int>(limit - now) > 0;
    }

    static bool __fastcall h_seen(U world, int, const void* unit)
    {
        const auto ask = reinterpret_cast<bool(__thiscall*)(U, const void*)>(units::exe + 0x3cbf90);
        if (!on)
            return ask(world, unit);
        Sight& s = sight(world, unit);
        if (!good(s.seen_until))
        {
            s.seen = ask(world, unit);
            s.seen_until = until(unit);
        }
        return s.seen;
    }

    static bool __stdcall h_spot(const void* unit, Spot* spot)
    {
        const auto ask = reinterpret_cast<bool(__stdcall*)(const void*, Spot*)>(units::exe + 0x3cc290);
        if (!on)
            return ask(unit, spot);
        Sight& s = sight(global(0xa78104), unit);
        if (!good(s.spot_until))
        {
            s.spotted = ask(unit, spot);
            s.spot = *spot;
            s.spot_until = until(unit);
        }
        else
            *spot = s.spot;
        return s.spotted;
    }

    struct Trees // the game's list
    {
        const U* first;
        const U* last;
    };

    enum : int
    {
        CELL = 32 // m
    };

    struct Cell
    {
        std::vector<U> trees; // numbers in the game's list
        float low = 1e9f, high = -1e9f;
    };

    static std::vector<Cell> cells;
    static std::vector<U> numbers, close;
    static Trees sorted, found;
    static U ends[2]; // first and last tree. A new battle may put its list in the same place
    static int across, down;

    static void sort(const Trees& all)
    {
        sorted = all;
        ends[0] = *all.first;
        ends[1] = all.last[-1];
        across = down = 1;
        for (const U* t = all.first; t != all.last; t++)
        {
            across = (std::max)(across, static_cast<int>(field<float>(*t, 0x30)) / CELL + 1);
            down = (std::max)(down, static_cast<int>(field<float>(*t, 0x34)) / CELL + 1);
        }
        cells.assign(static_cast<size_t>(across) * down, {});
        for (const U* t = all.first; t != all.last; t++)
        {
            const int x = (std::max)(static_cast<int>(field<float>(*t, 0x30)) / CELL, 0);
            const int y = (std::max)(static_cast<int>(field<float>(*t, 0x34)) / CELL, 0);
            Cell& c = cells[static_cast<size_t>(y) * across + x];
            c.trees.push_back(static_cast<U>(t - all.first));
            c.low = (std::min)(c.low, field<float>(*t, 0x38));
            c.high = (std::max)(c.high, field<float>(*t, 0x38));
        }
    }

    // The trees within the range found so far. Farther ones cannot shorten it
    static const Trees* __cdecl nearby(U world, float range)
    {
        const auto* all = reinterpret_cast<const Trees*>(field<U>(world, 0x14) + 0x117044);
        const U eye = field<U>(world, 0x10);
        const float x = field<float>(eye, 8), y = field<float>(eye, 0xc), z = field<float>(eye, 0x10);
        const float reach = range + 10; // the game takes 5 m off, and looks up to 2 m up the trunk
        if (!on || all->first == all->last || !(reach < 4000))
            return all;
        if (sorted.first != all->first || sorted.last != all->last || ends[0] != *all->first || ends[1] != all->last[-1])
            sort(*all);
        numbers.clear();
        const int left = (std::max)(static_cast<int>(floorf((x - reach) / CELL)), 0);
        const int right = (std::min)(static_cast<int>(floorf((x + reach) / CELL)), across - 1);
        const int bottom = (std::max)(static_cast<int>(floorf((y - reach) / CELL)), 0);
        const int top = (std::min)(static_cast<int>(floorf((y + reach) / CELL)), down - 1);
        for (int j = bottom; j <= top; j++)
            for (int i = left; i <= right; i++)
            {
                const Cell& c = cells[static_cast<size_t>(j) * across + i];
                const float dx = (std::max)({i * CELL - x, x - (i + 1) * CELL, 0.f});
                const float dy = (std::max)({j * CELL - y, y - (j + 1) * CELL, 0.f});
                const float dz = (std::max)({c.low - z, z - c.high - 2, 0.f});
                if (dx * dx + dy * dy + dz * dz < reach * reach)
                    numbers.insert(numbers.end(), c.trees.begin(), c.trees.end());
            }
        std::sort(numbers.begin(), numbers.end()); // its answer depends a little on the order
        close.assign(1, all->first[0]); // and with no tree at all it forgets the units it looked at before
        for (U t : numbers)
            close.push_back(all->first[t]);
        found.first = close.data();
        found.last = found.first + close.size();
        return &found;
    }

    // Stands where the game loads the address of its list. Its registers must survive
    static __declspec(naked) void h_trees()
    {
        __asm {
            sub esp, 128
            movups [esp], xmm0
            movups [esp + 16], xmm1
            movups [esp + 32], xmm2
            movups [esp + 48], xmm3
            movups [esp + 64], xmm4
            movups [esp + 80], xmm5
            movups [esp + 96], xmm6
            movups [esp + 112], xmm7
            push ecx
            push edx
            push dword ptr [ebp - 0x14]
            push edi
            call nearby
            add esp, 8
            pop edx
            pop ecx
            movups xmm0, [esp]
            movups xmm1, [esp + 16]
            movups xmm2, [esp + 32]
            movups xmm3, [esp + 48]
            movups xmm4, [esp + 64]
            movups xmm5, [esp + 80]
            movups xmm6, [esp + 96]
            movups xmm7, [esp + 112]
            add esp, 128
            ret
        }
    }

    struct Plane
    {
        float x, y, z, d;
        float unused[2];
    };

    struct Node // a square of the ground, or four of them
    {
        U* table;
        U ball_type, ball_unused;
        float ball[4]; // centre and radius
        U box_type;
        float box[6]; // west, east, south, north, low, high
        bool seen;
    };

    static_assert(offsetof(Node, seen) == 0x38);

    enum Side
    {
        OUTSIDE,
        ACROSS,
        INSIDE
    };

    static Side ball_side(const Node& n, const Plane* planes, int count)
    {
        Side side = INSIDE;
        for (const Plane* p = planes; p != planes + count; p++)
        {
            const float distance = n.ball[1] * p->y + n.ball[0] * p->x + n.ball[2] * p->z + p->d;
            if (distance < -n.ball[3])
                return OUTSIDE;
            if (distance <= n.ball[3])
                side = ACROSS;
        }
        return side;
    }

    static Side box_side(const Node& n, const Plane* planes, int count)
    {
        Side side = INSIDE;
        for (const Plane* p = planes; p != planes + count; p++)
        {
            const int x = p->x >= 0, y = p->y >= 0, z = p->z >= 0;
            if (p->y * n.box[2 + y] + p->x * n.box[x] + p->z * n.box[4 + z] + p->d < 0)
                return OUTSIDE;
            if (p->y * n.box[3 - y] + p->x * n.box[1 - x] + p->z * n.box[5 - z] + p->d < 0)
                side = ACROSS;
        }
        return side;
    }

    // A node of four. Its single squares have more to work out and stay with the game
    static void visit(Node* node, U eye, bool inside)
    {
        const U branch = reinterpret_cast<U>(units::exe) + 0x835800 - 8;
        if (reinterpret_cast<U>(node->table) != branch)
        {
            reinterpret_cast<void(__thiscall*)(Node*, U)>(node->table[2])(node, eye);
            return;
        }
        node->seen = true;
        Node* const* children = reinterpret_cast<Node* const*>(reinterpret_cast<U>(node) + 0x4c);
        for (int i = 0; i < 4; i++)
            if (children[i])
                for (int line = 0; line < 192; line += 64)
                    _mm_prefetch(reinterpret_cast<const char*>(children[i]) + line, _MM_HINT_T0);
        const auto* planes = reinterpret_cast<const Plane*>(eye + 0x14c);
        const int count = field<int>(eye, 0x140);
        const U round_view = eye + 0x104;
        const auto near_ball = reinterpret_cast<bool(__thiscall*)(U, const void*)>(field<U>(field<U>(round_view, 0), 0x10));
        const auto near_box = reinterpret_cast<bool(__thiscall*)(U, const void*)>(field<U>(field<U>(round_view, 0), 8));
        for (int i = 0; i < 4; i++)
        {
            Node* child = children[i];
            if (!child)
                continue;
            Side side = INSIDE;
            if (!inside)
            {
                side = near_ball(round_view, &child->ball_type) ? ball_side(*child, planes, count) : OUTSIDE;
                if (side == ACROSS)
                    side = near_box(round_view, &child->box_type) ? box_side(*child, planes, count) : OUTSIDE;
            }
            if (side == OUTSIDE)
                child->seen = false;
            else
                visit(child, eye, side == INSIDE);
        }
    }

    static void __fastcall h_land(Node* node, int, U eye)
    {
        if (on)
            visit(node, eye, false);
        else
            reinterpret_cast<void(__thiscall*)(Node*, U)>(units::exe + 0x31cea0)(node, eye);
    }

    static bool install()
    {
        if (!units::ok())
            return false;
        BYTE* load = units::exe + 0x3c607c; // mov eax, [edi + 0x14]; add eax, 0x117044
        if (memcmp(load, "\x8b\x47\x14\x05\x44\x70\x11\x00", 8) || !camera::recall(0x2bf57f, 0x3cbf90, static_cast<void*>(h_seen)) ||
            !camera::recall(0x2bf6d2, 0x3cbf90, static_cast<void*>(h_seen)) ||
            !camera::recall(0x2bf6f0, 0x3cc290, static_cast<void*>(h_spot)) ||
            !camera::retable(0x835800, 0x31cea0, static_cast<void*>(h_land)))
            return false;
        BYTE call[8] = {0xe8, 0, 0, 0, 0, 0x0f, 0x1f, 0x00};
        const U way = reinterpret_cast<U>(h_trees) - reinterpret_cast<U>(load + 5);
        memcpy(call + 1, &way, 4);
        DWORD protect;
        if (!VirtualProtect(load, sizeof call, PAGE_EXECUTE_READWRITE, &protect))
            return false;
        memcpy(load, call, sizeof call);
        VirtualProtect(load, sizeof call, protect, &protect);
        FlushInstructionCache(GetCurrentProcess(), load, sizeof call);
        return true;
    }
}
