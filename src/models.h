// Between battles the game clears its store of 3D models (0x694450), but takes each one down as the plain kind
// (0x6923c0). What the two larger kinds add, OpenGL lists included, leaks: 15 to 25 MB per battle.
// It is given back here first, in the reverse order of the game's own clean-up of a failed load.
#pragma once
#include <windows.h>
#include <string.h>

namespace models
{
    using U = unsigned;
    using Member = void(__fastcall*)(void*);

    static BYTE* exe;
    static Member r_plain;

    enum Kind : U
    {
        SOLID = 0x83383c,
        MOVING = 0x833898
    };

    struct Part
    {
        U offset, destructor;
    };

    // destructor: that of a text, or of a list together with what its entries hold
    static const Part parts[] = {{0x398, 0x117570}, {0x38c, 0x7d5f0}, {0x380, 0x7d5f0}, {0x370, 0x297dd0},
                                 {0x318, 0x128c70}, {0x2d0, 0x513b0}, {0x160, 0x7f5c0}, {0x144, 0x513b0}};

    struct List
    {
        BYTE *begin, *end, *cap;
    };

    struct Node
    {
        Node *left, *up, *right;
        BYTE red, nil;
        WORD pad;
        U key;
        List list;
    };

    static_assert(sizeof(Node) == 0x20, "layout");

    static void game_free(void* p)
    {
        (reinterpret_cast<void(__cdecl*)(void*)>(exe + 0x55980a))(p);
    }

    // lists from 4 KB up start a little after their block, with its address in front
    static void free_list(List& l)
    {
        if (l.begin)
        {
            bool large = l.cap - l.begin >= 4096;
            game_free(large ? *reinterpret_cast<void**>(l.begin - 4) : l.begin);
        }
        l = {};
    }

    static void free_tree(Node* n)
    {
        while (!n->nil)
        {
            free_tree(n->right);
            Node* left = n->left;
            free_list(n->list);
            game_free(n);
            n = left;
        }
    }

    static void free_solid(BYTE* m)
    {
        Node*& tree = *reinterpret_cast<Node**>(m + 0x3a4);
        if (tree)
        {
            free_tree(tree->up);
            game_free(tree);
            tree = nullptr;
        }
        U& gl_list = *reinterpret_cast<U*>(m + 0x3ac);
        if (gl_list)
            (*reinterpret_cast<void(__stdcall**)(U, int)>(exe + 0x5d430c))(gl_list, 1); // glDeleteLists
        gl_list = 0;
        for (const Part& p : parts)
            (reinterpret_cast<Member>(exe + p.destructor))(m + p.offset);
    }

    static void free_moving(BYTE* m)
    {
        enum
        {
            FRAME = 0x15c
        };

        List& frames = *reinterpret_cast<List*>(m + 0x144);
        for (BYTE* frame = frames.begin; frame != frames.end; frame += FRAME)
        {
            auto down = **reinterpret_cast<void(__fastcall***)(void*, U, U)>(frame);
            down(frame, 0, 0);
        }
        free_list(frames);
        free_list(*reinterpret_cast<List*>(m + 0x150));
        free_list(*reinterpret_cast<List*>(m + 0x15c));
    }

    static void __fastcall h_plain(void* p)
    {
        BYTE* m = static_cast<BYTE*>(p);
        U kind = *reinterpret_cast<U*>(m) - reinterpret_cast<U>(exe);
        if (kind == SOLID)
            free_solid(m);
        else if (kind == MOVING)
            free_moving(m);
        r_plain(p);
    }

    static bool install(HMODULE h)
    {
        if (!fix::known(h))
            return false;
        exe = reinterpret_cast<BYTE*>(h);
        BYTE* call = exe + 0x29447a;
        static const BYTE call_code[] = {0x8b, 0xcf, 0xe8, 0x41, 0xdf, 0xff, 0xff, 0x68, 0x44, 0x01, 0x00, 0x00};
        static const BYTE plain_code[] = {0x56, 0x57, 0x8b, 0xf9, 0x8b, 0x87, 0x3c, 0x01, 0x00, 0x00};
        if (memcmp(call - 2, call_code, sizeof call_code) || memcmp(exe + 0x2923c0, plain_code, sizeof plain_code))
            return false;
        r_plain = reinterpret_cast<Member>(exe + 0x2923c0);
        DWORD o;
        if (!VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &o))
            return false;
        *reinterpret_cast<U*>(call + 1) = reinterpret_cast<U>(&h_plain) - reinterpret_cast<U>(call + 5);
        VirtualProtect(call, 5, o, &o);
        FlushInstructionCache(GetCurrentProcess(), call, 5);
        return true;
    }
}
