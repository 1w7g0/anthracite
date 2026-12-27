// The player's own units, read from the game's memory, and selecting one the way a click on its icon does.
// Addresses are for one build of CM Cold War.exe; with any other ok() is false. Main thread only, between frames.
#pragma once
#include <windows.h>
#include <string.h>

namespace units
{
    using U = unsigned;
    static BYTE* exe;
    static int state; // 0 not checked, 1 usable, -1 other program

    // the game's std::string. Ours points at a big buffer, so the game never allocates
    struct Text
    {
        union
        {
            char in[16];
            char* p;
        };

        U len, cap;
    };

    struct Name
    {
        char b[256];
        Text t;

        Name()
        {
            b[0] = 0;
            t.p = b;
            t.len = 0;
            t.cap = 255;
        }

        const char* c()
        {
            return t.p == b ? b : "";
        }
    };

    static bool ok()
    {
        if (state)
            return state > 0;
        state = -1;
        exe = reinterpret_cast<BYTE*>(GetModuleHandleA(nullptr));
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(exe + reinterpret_cast<IMAGE_DOS_HEADER*>(exe)->e_lfanew);
        if (nt->OptionalHeader.SizeOfImage != 0xb2b000)
            return false;

        static const struct
        {
            U rva, n;
            const char* bytes;
        } checks[] = {{0x3473e0, 6, "\x55\x8b\xec\x6a\xff\x68"},     {0x3473ea, 9, "\x64\xa1\x00\x00\x00\x00\x50\x83\xec"},
                      {0x347414, 7, "\x80\xbb\xac\x00\x00\x00\x00"}, {0x1d07e0, 10, "\xff\x71\x18\x69\x41\x24\xbc\x01\x00\x00"},
                      {0x347360, 7, "\x56\x8b\xf1\x57\x8b\x46\x38"}, {0x33ae76 - 6, 4, "\x80\x78\x29\x00"}};

        for (auto& c : checks)
            if (memcmp(exe + c.rva, c.bytes, c.n))
                return false;
        state = 1;
        return true;
    }

    static U at(const void* p, U off)
    {
        return *reinterpret_cast<const U*>(static_cast<const BYTE*>(p) + off);
    }

    static BYTE* game()
    {
        return ok() ? *reinterpret_cast<BYTE**>(exe + 0xa7810c) : nullptr;
    }

    // clock, window size, frame time
    static BYTE* input()
    {
        return ok() ? *reinterpret_cast<BYTE**>(exe + 0xa73e24) : nullptr;
    }

    static BYTE* world()
    {
        return ok() ? *reinterpret_cast<BYTE**>(exe + 0xa78104) : nullptr;
    }

    static U me()
    {
        return at(game(), 0x428);
    }

    template <class R, class... A>
    static R method(void* o, U slot, A... a)
    {
        return (static_cast<R(__thiscall*)(void*, A...)>((*static_cast<void***>(o))[slot / 4]))(o, a...);
    }

    static void name(void* unit, Name& n)
    {
        method<void>(unit, 0xb0, &n.t, 1);
    }

    static void formation_name(void* f, Name& n)
    {
        (reinterpret_cast<void(__thiscall*)(void*, Text*, int, int)>(exe + 0x1d07e0))(f, &n.t, 1, 0);
    }

    static void* formation(void* unit)
    {
        return reinterpret_cast<void*>(at(unit, 0xf0));
    }

    static void* parent(void* f)
    {
        return reinterpret_cast<void*>(at(f, 0x30));
    }

    // 0 also when a vehicle without crew is selected
    static void* selected()
    {
        BYTE* g = game();
        BYTE* c = g ? *reinterpret_cast<BYTE**>(g + 0x8a0) : nullptr;
        return c && !at(c, 0x18) ? c - 0xbc : nullptr;
    }

    // number of selected units; the first may be in the set of the others too
    static U marked()
    {
        struct Node
        {
            Node *l, *up, *r;
            BYTE red, nil;
            U key;
        };

        BYTE* g = game();
        if (!g)
            return 0;
        U lead = at(g, 0x8a0), n = at(g, 0x8ac);
        if (!lead)
            return n;
        if (n)
            for (Node* q = reinterpret_cast<Node*>(at(g, 0x8a8))->up; !q->nil; q = lead < q->key ? q->l : q->r)
                if (q->key == lead)
                    return n;
        return n + 1;
    }

    // contact with the unit's headquarters, as the game's panel shows it
    enum
    {
        NONE,
        RADIO,
        VOICE
    };

    enum
    {
        UNSEEN,
        FAR_SIGHT,
        CLOSE_SIGHT
    };

    static U voice(void* unit)
    {
        return at(unit, 0x17c);
    }

    static U sight(void* unit)
    {
        return at(unit, 0x178);
    }

    // 0 = OK
    static U morale(void* unit)
    {
        return method<U>(unit, 0x108);
    }

    static void* vehicle(void* unit)
    {
        return method<void*>(unit, 0xe0, 0);
    }

    static U orders(void* unit)
    {
        return (at(unit, 0xfc) - at(unit, 0xf8)) / 72;
    }

    // kind of the i-th order
    static U order(void* unit, U i)
    {
        return at(reinterpret_cast<void*>(at(unit, 0xf8)), i * 72);
    }

    template <class F>
    static void each(F f)
    {
        BYTE* w = world();
        if (!w)
            return;
        const U lists[] = {0xc5a8, 0xc5cc};
        for (U o : lists)
            for (BYTE **p = reinterpret_cast<BYTE**>(at(w, o)), **e = reinterpret_cast<BYTE**>(at(w, o + 4)); p < e; p++)
                if (at(*p, 0xc0) == me() && at(*p, 0xf0) && (*p)[0xac])
                    f(*p);
    }

    static bool mine(void* unit)
    {
        bool found = false;
        each([&](void* u) { found |= u == unit; });
        return found;
    }

    // unit 0: select nothing. add: as if Shift were held. False if it is not one of the player's units.
    // 0x747360 cancels a half-given order first; 0x7473e0 would make the unit its target and crashes on 0
    static bool select(void* unit, bool add)
    {
        BYTE* g = game();
        BYTE* keys = ok() ? *reinterpret_cast<BYTE**>(exe + 0xa73e24) : nullptr;
        if (!g || !keys || !world() || (unit && !mine(unit)))
            return false;
        BYTE was = keys[0x29];
        keys[0x29] = add;
        (reinterpret_cast<void(__thiscall*)(void*, void*)>(exe + 0x347360))(g, unit);
        keys[0x29] = was;
        return true;
    }
}
