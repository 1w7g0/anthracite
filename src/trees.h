// Every tree keeps its own list of its branches, in the order in which they disappear with distance. On a map
// with 55,000 trees that takes 150 MB. Here trees of one kind share up to 28 such lists.
#pragma once
#include "fixes.h"

namespace trees
{
    using U = unsigned;
    using U64 = unsigned long long;

    enum : U
    {
        KINDS = 512,
        SIZE = 0x10000,
        LEAST = 64, // branches; shorter lists are not worth it
        MOST = 1023 // longer lists start a little after their block
    };

    struct Kind
    {
        U* lists;
        U branches;
        U64 sum, squares; // of the branches' addresses: the same in any order
        U list_count, users, next_list;
    };

    struct List
    {
        U *begin, *end, *room;
    };

    static Kind kinds[KINDS];
    static U kind_count; // slots in use, or free again if lists is null
    static SRWLOCK lock = SRWLOCK_INIT;
    static void* r_check;
    static U shared, copies;

    static Kind* find_kind(const Kind& wanted)
    {
        Kind* unused = kind_count < KINDS ? kinds + kind_count : nullptr;
        for (U i = 0; i < kind_count; i++)
        {
            Kind& o = kinds[i];
            if (!o.lists)
                unused = &o;
            else if (o.branches == wanted.branches && o.sum == wanted.sum && o.squares == wanted.squares)
                return &o;
        }
        if (!unused)
            return nullptr;
        U* at = static_cast<U*>(VirtualAlloc(nullptr, SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!at)
            return nullptr;
        *unused = wanted;
        unused->lists = at;
        if (unused == kinds + kind_count)
            kind_count++;
        arena::bigsize[arena::piece(at)] = unused - kinds;
        arena::owner[arena::piece(at)] = arena::SHARED;
        return unused;
    }

    static void __cdecl share(BYTE* tree)
    {
        List& list = *reinterpret_cast<List*>(tree + 0x174);
        Kind wanted = {};
        wanted.branches = list.end - list.begin;
        if (wanted.branches < LEAST || list.room - list.begin > static_cast<int>(MOST) || arena::ours(list.begin))
            return;
        for (U* p = list.begin; p < list.end; p++)
        {
            wanted.sum += *p;
            wanted.squares += static_cast<U64>(*p) * *p;
        }
        U bytes = wanted.branches * 4, room = SIZE / bytes;
        if (room > 28)
            room = 28;
        U* old = list.begin;
        AcquireSRWLockExclusive(&lock);
        Kind* kind = find_kind(wanted);
        if (kind)
        {
            U index = kind->list_count;
            if (index < room)
            {
                memcpy(kind->lists + index * wanted.branches, old, bytes);
                kind->list_count++;
                copies++;
            }
            else
                index = kind->next_list++ * 11 % room;
            kind->users++;
            shared++;
            list.begin = kind->lists + index * wanted.branches;
            list.end = list.room = list.begin + wanted.branches;
        }
        ReleaseSRWLockExclusive(&lock);
        if (kind)
            fix::f_free(old);
    }

    // the game frees the list of one tree
    static void release(void* p)
    {
        U i = arena::piece(p);
        AcquireSRWLockExclusive(&lock);
        Kind& k = kinds[arena::bigsize[i]];
        shared--;
        if (!--k.users)
        {
            arena::owner[i] = 0;
            VirtualFree(k.lists, 0, MEM_RELEASE);
            copies -= k.list_count;
            k = {};
        }
        ReleaseSRWLockExclusive(&lock);
    }

    // in place of the last call in the function that sets up a tree (0x731280)
    static __declspec(naked) void h_check()
    {
        __asm
        {
            pushad
            push dword ptr [ebp - 0x90] // the tree
            call share
            add esp, 4
            popad
            jmp r_check
        }
    }

    static bool install(HMODULE h)
    {
        if (!fix::known(h))
            return false;
        BYTE* exe = reinterpret_cast<BYTE*>(h);
        BYTE* call = exe + 0x332243;
        static const BYTE around[] = {0x8b, 0x4d, 0xf0, 0x33, 0xcd, 0xe8, 0xa7, 0x6f, 0x22, 0x00, 0x8b, 0xe5, 0x5d, 0xc2, 0x0c, 0x00};
        static const BYTE self[] = {0x8b, 0xb5, 0x70, 0xff, 0xff, 0xff}; // mov esi, [ebp - 0x90]
        if (memcmp(call - 5, around, sizeof around) || memcmp(exe + 0x3321da, self, sizeof self))
            return false;
        r_check = exe + 0x5591ef;
        arena::let = release;
        DWORD o;
        if (!VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &o))
            return false;
        *reinterpret_cast<U*>(call + 1) = reinterpret_cast<U>(&h_check) - reinterpret_cast<U>(call + 5);
        VirtualProtect(call, 5, o, &o);
        FlushInstructionCache(GetCurrentProcess(), call, 5);
        return true;
    }

    // Below 30 pictures a second the game draws less and less far, down to a twentieth, and woods disappear.
    // Trees that far away cost next to nothing by now, so it stops at the distance meant for 40 pictures a second.
    static bool keep(HMODULE h)
    {
        static const float least = 1;
        if (!fix::known(h))
            return false;
        BYTE* exe = reinterpret_cast<BYTE*>(h);
        BYTE* load = exe + 0x3cd028; // movss xmm6, [0xc37a9c]
        DWORD o;
        if (memcmp(load, "\xf3\x0f\x10\x35", 4) || *reinterpret_cast<BYTE**>(load + 4) != exe + 0x837a9c ||
            !VirtualProtect(load, 8, PAGE_EXECUTE_READWRITE, &o))
            return false;
        *reinterpret_cast<const float**>(load + 4) = &least;
        VirtualProtect(load, 8, o, &o);
        FlushInstructionCache(GetCurrentProcess(), load, 8);
        return true;
    }

    // The game adds detail until the frame rate falls to what it aims for: 60 at the lowest of its eight quality
    // levels, but only 30 at the higher ones. Here it aims for at least this many at all of them.
    static bool aim(HMODULE h, int fps)
    {
        struct Level
        {
            float unused, fps, detail, range;
        };

        if (!fix::known(h))
            return false;
        Level* levels = reinterpret_cast<Level*>(reinterpret_cast<BYTE*>(h) + 0x6828c0);
        DWORD o;
        if (levels[0].fps != 60 || levels[7].fps != 25 || !VirtualProtect(levels, 8 * sizeof(Level), PAGE_READWRITE, &o))
            return false;
        for (int i = 0; i < 8; i++)
            levels[i].fps = max(levels[i].fps, static_cast<float>(fps));
        VirtualProtect(levels, 8 * sizeof(Level), o, &o);
        return true;
    }
}
