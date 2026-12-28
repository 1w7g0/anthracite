// How far away things are drawn in full detail, and how far shadows reach.
// The game changes both all the time to hold a frame rate, so models visibly swap while nothing moves.
// Buildings and walls also swap back and forth when the camera sways around one of their distances, see ease().
#pragma once
#include <windows.h>
#include <algorithm>
#include <math.h>
#include "camera.h"
#include "look.h"
#include "units.h"

namespace detail
{
    using U = unsigned;

    // the game's settings for one step of its 3D Model Quality option
    struct Quality
    {
        int step;
        float fps, level, other;
    };

    static const float REACH[] = {0, 1000, 2000}; // metres, for look::reach
    static const float SLOPE = .34433f; // the game keeps the range as metres * tan(19 degrees)

    template <class T>
    static T& at(U object, U offset)
    {
        return *reinterpret_cast<T*>(object + offset);
    }

    static U global(U rva)
    {
        return *reinterpret_cast<U*>(units::exe + rva);
    }

    static const float LATER[] = {1, 1, 1.25f, 1.5f}; // how much farther out things swap, for look::steady
    static const float BAND = .08f; // part of the distance the camera has to move before it counts

    struct Held
    {
        U object;
        float distance;
    };

    // The distance the game measures for an object, following the real one with some play
    static void __cdecl ease(U object, float* square)
    {
        static Held held[1 << 14];
        float distance = sqrtf(*square);
        if (look::steady)
        {
            Held& h = held[(object >> 4) * 2654435761u >> 18];
            if (h.object != object)
                h = {object, distance};
            h.distance = (std::min)((std::max)(h.distance, distance * (1 - BAND)), distance * (1 + BAND));
            distance = h.distance / LATER[look::steady];
        }
        *square = distance;
    }

    // Stands in for the game's square root: xmm0 in and out, only xmm1 may change
    static __declspec(naked) void h_root()
    {
        __asm {
            push eax
            push ecx
            push edx
            mov eax, [esp + 16]
            sub esp, 100
            movss [esp], xmm0
            movups [esp + 4], xmm2
            movups [esp + 20], xmm3
            movups [esp + 36], xmm4
            movups [esp + 52], xmm5
            movups [esp + 68], xmm6
            movups [esp + 84], xmm7
            mov ecx, esp
            push ecx
            push eax
            call ease
            add esp, 8
            movss xmm0, [esp]
            movups xmm2, [esp + 4]
            movups xmm3, [esp + 20]
            movups xmm4, [esp + 36]
            movups xmm5, [esp + 52]
            movups xmm6, [esp + 68]
            movups xmm7, [esp + 84]
            add esp, 100
            pop edx
            pop ecx
            pop eax
            ret 4
        }
    }

    // The game keeps the object in a different register at each place
    static __declspec(naked) void h_ebx()
    {
        __asm {
            push ebx
            call h_root
            ret
        }
    }

    static __declspec(naked) void h_ecx()
    {
        __asm {
            push ecx
            call h_root
            ret
        }
    }

    static __declspec(naked) void h_esi()
    {
        __asm {
            push esi
            call h_root
            ret
        }
    }

    static __declspec(naked) void h_edi()
    {
        __asm {
            push edi
            call h_root
            ret
        }
    }

    static bool ease_swaps()
    {
        static const struct
        {
            U call;
            void (*ours)();
        } places[] = {{0x39ee36, h_ebx}, // walls
                      {0x13d993, h_ecx}, // floors of a building
                      {0x13e000, h_ebx}, // its roof
                      {0x13f56d, h_esi}, // the whole of it
                      {0x13f950, h_ebx}, // marks on it
                      {0x237d73, h_edi}, // other objects
                      {0x3aaa11, h_edi}}; // small ones

        bool ok = true;
        for (const auto& place : places)
            ok &= camera::recall(place.call, 0xe4570, reinterpret_cast<void*>(place.ours));
        return ok;
    }

    // The jumps that decide whether the level changes. The first one raises it a little above 60 fps
    static void hold(bool on)
    {
        camera::put(units::exe + 0x3cd030, on ? 0x280f0beb : 0x280f0b76);
        camera::put(units::exe + 0x3cd043, on ? 0x2f0f9090 : 0x2f0f1277);
        camera::put(units::exe + 0x3cd051, on ? 0x0097e990 : 0x0097860f);
    }

    static void __fastcall h_adjust(void* world)
    {
        static bool held;
        const U w = reinterpret_cast<U>(world);
        if (held != (look::steady != 0))
            hold(held = !held);
        if (held)
        {
            const auto* table = reinterpret_cast<const Quality*>(units::exe + 0x6828c0);
            at<float>(w, 0xb2b4) = table[at<U>(global(0xa7810c), 0x8e0) & 7].level;
        }
        reinterpret_cast<void(__thiscall*)(void*)>(units::exe + 0x3cce60)(world);
        const U shadows = global(0xa73e24);
        if (look::reach && shadows && at<BYTE>(w, 0x4e))
        {
            at<float>(shadows, 0x144) = REACH[look::reach] * SLOPE;
            at<BYTE>(shadows, 0x11b) = 1; // changed
        }
    }

    static bool install()
    {
        return units::ok() && !memcmp(units::exe + 0x3cd030, "\x76\x0b\x0f\x28", 4) &&
               !memcmp(units::exe + 0x3cd043, "\x77\x12\x0f\x2f\xd3", 5) && !memcmp(units::exe + 0x3cd051, "\x0f\x86\x97\x00\x00\x00", 6) &&
               camera::recall(0x3ac112, 0x3cce60, static_cast<void*>(h_adjust)) && ease_swaps();
    }
}
