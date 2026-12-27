// Smooth camera. The game's own camera stays the exact target, so its height rules and map limits still work.
// Only drawing (0x701d80) and the mouse over the map (0x5d2bc0) see a copy that glides to it.
#pragma once
#include <math.h>
#include "units.h"

namespace camera
{
    using U = unsigned;

    struct Pose
    {
        float p[3], yaw, pitch, len, up;
    };

    static float speed;
    static bool on;
    static BYTE* last;
    static Pose goal, shown, vel;
    static int depth; // nested Scopes

    static double ms(LONGLONG* ticks)
    {
        static LARGE_INTEGER freq;
        LARGE_INTEGER now;
        if (!freq.QuadPart)
            QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&now);
        if (ticks)
            *ticks = now.QuadPart;
        return now.QuadPart * 1e3 / freq.QuadPart;
    }

    static BYTE* cam()
    {
        BYTE* w = units::world();
        return w ? *reinterpret_cast<BYTE**>(w + 0x10) : nullptr;
    }

    static float wrap(float a)
    {
        while (a > 3.14159265f)
            a -= 6.28318531f;
        while (a < -3.14159265f)
            a += 6.28318531f;
        return a;
    }

    static Pose read(BYTE* c)
    {
        auto *pos = reinterpret_cast<float*>(c + 8), *dir = reinterpret_cast<float*>(c + 0x18), *up = reinterpret_cast<float*>(c + 0x28);
        Pose pose;
        memcpy(pose.p, pos, 12);
        float flat = sqrtf(dir[0] * dir[0] + dir[1] * dir[1]);
        pose.len = sqrtf(flat * flat + dir[2] * dir[2]);
        pose.pitch = atan2f(dir[2], flat);
        pose.up = 1;
        // looking straight up or down: take the direction from the up vector
        pose.yaw = flat > 1e-3f * pose.len ? atan2f(dir[1], dir[0]) : dir[2] < 0 ? atan2f(up[1], up[0]) : atan2f(-up[1], -up[0]);
        return pose;
    }

    static void write(BYTE* c, const Pose& pose)
    {
        float *pos = reinterpret_cast<float*>(c + 8), *dir = reinterpret_cast<float*>(c + 0x18), *up = reinterpret_cast<float*>(c + 0x28),
              cy = cosf(pose.yaw), sy = sinf(pose.yaw), cp = cosf(pose.pitch), sp = sinf(pose.pitch);
        memcpy(pos, pose.p, 12);
        dir[0] = cy * cp * pose.len;
        dir[1] = sy * cp * pose.len;
        dir[2] = sp * pose.len;
        up[0] = -cy * sp;
        up[1] = -sy * sp;
        up[2] = cp;
        c[0x11c] = 0; // visible area out of date
    }

    // the ground height at x, y: the game's function takes them in xmm1 and xmm2
    static float __declspec(naked) __fastcall ground(void* map, int, float, float)
    {
        __asm
            {
            movss xmm1, dword ptr [esp + 4]
            movss xmm2, dword ptr [esp + 8]
            mov eax, units::exe
            add eax, 0xf6bc0
            call eax
            sub esp, 4
            movss dword ptr [esp], xmm0
            fld dword ptr [esp]
            add esp, 4
            ret 8
            }
    }

    // volatile: the compiler must not keep values in registers the game's code overwrites
    static float(__fastcall* volatile v_ground)(void*, int, float, float) = ground;

    // critically damped: no overshoot, any step length
    static void glide(float& pos, float& vel, float target, float dt)
    {
        float off = pos - target, k = vel + speed * off, fade = expf(-speed * dt);
        pos = target + (off + k * dt) * fade;
        vel = (vel - speed * k * dt) * fade;
    }

    // once per drawn frame
    static void step(BYTE* c)
    {
        LONGLONG ticks;
        double now = ms(&ticks);
        static double before;
        auto dt = static_cast<float>((now - before) / 1e3);
        before = now;
        Pose target = read(c);
        goal = target;
        float dx = target.p[0] - shown.p[0], dy = target.p[1] - shown.p[1], dz = target.p[2] - shown.p[2],
              dist2 = dx * dx + dy * dy + dz * dz, reach = 400 + 2 * fabsf(target.p[2]);
        if (c != last || dt <= 0 || dt > 1 || dist2 > reach * reach || !(target.len > 0))
        {
            shown = target;
            memset(&vel, 0, sizeof vel);
            last = c;
        }
        else
        {
            for (int i = 0; i < 3; i++)
                glide(shown.p[i], vel.p[i], target.p[i], dt);
            shown.yaw = target.yaw + wrap(shown.yaw - target.yaw);
            glide(shown.yaw, vel.yaw, target.yaw, dt);
            glide(shown.pitch, vel.pitch, target.pitch, dt);
            shown.len = target.len;
            // close enough: exactly the game's camera
            if (sqrtf(dist2) < .002f && fabsf(shown.yaw - target.yaw) + fabsf(shown.pitch - target.pitch) < 2e-5f)
            {
                shown = target;
                memset(&vel, 0, sizeof vel);
            }
            else
            {
                // never through a hill
                void* map = *reinterpret_cast<void**>(units::world() + 0x14);
                float low = v_ground(map, 0, shown.p[0], shown.p[1]), room = target.p[2] - v_ground(map, 0, target.p[0], target.p[1]);
                if (room > 1.5f)
                    room = 1.5f;
                if (shown.p[2] < low + room)
                    shown.p[2] = low + room;
            }
        }
    }

    // puts the gliding camera in place of the game's for as long as it lives
    struct Scope
    {
        BYTE* c;
        float keep[12];
        float put[12];
        BYTE valid;
        bool in;

        Scope(bool advance)
        {
            in = false;
            c = on && !depth ? cam() : nullptr;
            depth++;
            if (!c)
                return;
            if (advance)
                step(c);
            else if (c != last)
                return;
            if (!memcmp(&shown, &goal, sizeof shown) && !memcmp(c + 8, goal.p, 12))
                return;
            memcpy(keep, c + 8, 48);
            valid = c[0x11c];
            write(c, shown);
            memcpy(put, c + 8, 48);
            in = true;
        }

        // if the game moved the camera meanwhile, that is the new target
        ~Scope()
        {
            depth--;
            if (in && c == cam() && !memcmp(put, c + 8, 48))
            {
                memcpy(c + 8, keep, 48);
                c[0x11c] = 0;
            }
        }
    };

    static bool(__fastcall* r_draw)(void*, int, int, int, int);
    static void(__fastcall* r_map)(void*, int, int, int, int, int);

    static bool __fastcall h_draw(void* t, int e, int a, int b, int c)
    {
        Scope s(true);
        return r_draw(t, e, a, b, c);
    }

    // a: 0 mouse moved, 2 pressed
    static void __fastcall h_map(void* t, int e, int a, int x, int y, int d)
    {
        Scope s(false);
        // load it into OpenGL and update the corner rays, as the game does after every pick
        if (s.in)
            units::method<void>(s.c, 8, 1);
        r_map(t, e, a, x, y, d);
    }

    // both functions start with push ebp; mov ebp, esp; push -1
    static bool hook(U rva, void* to, void** old)
    {
        BYTE* p = units::exe + rva;
        if (memcmp(p, "\x55\x8b\xec\x6a\xff\x68", 6))
            return false;
        BYTE* stub = static_cast<BYTE*>(VirtualAlloc(nullptr, 64, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        if (!stub)
            return false;
        memcpy(stub, p, 5);
        stub[5] = 0xE9;
        *reinterpret_cast<U*>(stub + 6) = reinterpret_cast<U>(p + 5) - reinterpret_cast<U>(stub + 10);
        *old = stub;
        DWORD protect;
        if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &protect))
            return false;
        *p = 0xE9;
        *reinterpret_cast<U*>(p + 1) = reinterpret_cast<U>(to) - reinterpret_cast<U>(p) - 5;
        VirtualProtect(p, 5, protect, &protect);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
        return true;
    }

    // movement keys take 1.7 s to reach full speed (0x550b69: lea eax, [edx+6a4h]), with 0 there none
    static bool fullspeed(bool enable)
    {
        BYTE* p = units::exe + 0x150b69;
        if (p[0] != 0x8d || p[1] != 0x82 || (*reinterpret_cast<U*>(p + 2) != 0x6a4 && *reinterpret_cast<U*>(p + 2)))
            return false;
        DWORD protect;
        if (!VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &protect))
            return false;
        *reinterpret_cast<U*>(p + 2) = enable ? 0 : 0x6a4;
        VirtualProtect(p, 6, protect, &protect);
        FlushInstructionCache(GetCurrentProcess(), p, 6);
        return true;
    }

    // While a battle loads, the game works out what the camera can see (0x54cbf0) with the progress bar as its window
    // and keeps that far too wide view until the camera moves: slow, and trees are left out to make up for it.
    static void(__fastcall* r_sight)(BYTE*);
    static void(__stdcall* g_get)(GLenum, int*);

    static void __fastcall h_sight(BYTE* c)
    {
        int window[4] = {};
        r_sight(c);
        g_get(GL_VIEWPORT, window);
        if (window[3] < 64)
            c[0x11c] = 0; // not valid, the next picture works it out again
    }

    static bool fixsight()
    {
        if (!units::ok())
            return false;
        BYTE *call = units::exe + 0x14f07a, *to = units::exe + 0x14cbf0;
        g_get = reinterpret_cast<decltype(g_get)>(GetProcAddress(GetModuleHandleA("opengl32.dll"), "glGetIntegerv"));
        DWORD protect;
        if (!g_get || *call != 0xe8 || call + 5 + *reinterpret_cast<int*>(call + 1) != to ||
            !VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &protect))
            return false;
        r_sight = reinterpret_cast<decltype(r_sight)>(to);
        *reinterpret_cast<int*>(call + 1) = reinterpret_cast<BYTE*>(&h_sight) - (call + 5);
        VirtualProtect(call, 5, protect, &protect);
        FlushInstructionCache(GetCurrentProcess(), call, 5);
        if (BYTE* c = cam())
            c[0x11c] = 0; // a battle that is loading already
        return true;
    }

    // The game's list of small things on the map (0x79e5b0) is only made again when the camera moves, so the first
    // one, with everything in it, would stay. This does what the game does for trees: a new list every 3 s.
    static void freshlist()
    {
        static DWORD last;
        DWORD now = GetTickCount();
        if (!r_sight || now - last < 3000)
            return;
        last = now;
        for (U place : {0xa79bec, 0xa79bec + 0x44}) // where the camera was: shadows, picture
            *reinterpret_cast<float*>(units::exe + place) = 1e30f;
    }

    // time: ms until the picture has caught up, 0 = off. Call between frames
    static bool install(int time)
    {
        if (time <= 0)
        {
            if (on)
                fullspeed(false);
            on = false;
            return true;
        }
        speed = 4200.f / (time < 30 ? 30 : time > 1000 ? 1000 : time);
        static bool done;
        if (!done)
        {
            if (!units::ok() || memcmp(units::exe + 0xf6bc0, "\x55\x8b\xec\x83\xe4\xf8\x83\xec\x18\x83\x79\x1c", 12) ||
                !hook(0x1d2bc0, static_cast<void*>(h_map), reinterpret_cast<void**>(&r_map)) ||
                !hook(0x301d80, static_cast<void*>(h_draw), reinterpret_cast<void**>(&r_draw)))
                return false;
            done = true;
        }
        return on = fullspeed(true);
    }
}
