// Quick camera. Keys, screen edges and the mouse move the view at once. Only jumps (wheel, a click in the unit list)
// and the height over the ground glide. The game's own camera stays the exact target, so its height rules and map
// limits still work; drawing (0x701d80) and the mouse over the map (0x5d2bc0) see a copy.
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

    static float speed; // of a glide: 1 / s
    static float perpixel; // turning: radians for each pixel the mouse moves, 0 = as the game does it
    static bool on;
    static BYTE* last;
    static Pose goal, shown;
    static Pose direct; // moved by keys, edges and mouse since the last picture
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

    // turn: by angle to the left (0x54b130, of the camera). tilt: up (0x7c7460, of the world). Angle in xmm1
    static void __declspec(naked) __fastcall rotate(void* thing, U rva, float)
    {
        __asm
            {
            movss xmm1, dword ptr [esp + 4]
            add edx, units::exe
            call edx
            ret 4
            }
    }

    static void(__fastcall* volatile v_rotate)(void*, U, float) = rotate;

    // The game turns the view like a joystick: how far the mouse is from where it was pressed sets the speed, after a
    // wait of 175 ms. Here the view turns as far as the mouse moves, read right before the picture is drawn.
    // The pointer stays where it was pressed.
    namespace mouse
    {
        static bool pressed, turning;
        static POINT from;

        // the game's buttons: +4 dragging with the left, +5 with the right, +0x11 right pressed but not dragged yet
        static BYTE* buttons()
        {
            return *reinterpret_cast<BYTE**>(units::exe + 0xa78108);
        }

        // camera controls 1 and 2 in the options turn with the left button too
        static bool leftturns()
        {
            BYTE* game = units::game();
            U controls = game ? units::at(game, 0xa7c) : 0;
            return controls == 1 || controls == 2;
        }

        // Asks Windows: the game misses a button let go over a dialog or in another program
        static bool held(int button)
        {
            if (GetSystemMetrics(SM_SWAPBUTTON))
                button = button == VK_LBUTTON ? VK_RBUTTON : VK_LBUTTON;
            return (GetAsyncKeyState(button) & 0x8000) != 0;
        }

        static bool focused()
        {
            return GetWindowThreadProcessId(GetForegroundWindow(), nullptr) == GetCurrentThreadId();
        }

        static void stop()
        {
            if (turning)
                ShowCursor(TRUE);
            pressed = turning = false;
        }

        static void turn(BYTE* c)
        {
            BYTE* b = buttons();
            const bool drags = b && (((b[5] || b[0x11]) && held(VK_RBUTTON)) || (b[4] && leftturns() && held(VK_LBUTTON)));
            if (!perpixel || !drags || !focused())
            {
                stop();
                return;
            }
            POINT at;
            GetCursorPos(&at);
            if (!pressed)
            {
                pressed = true;
                from = at;
            }
            int x = at.x - from.x, y = at.y - from.y;
            if (!turning)
            {
                if (b[0x11] && abs(x) < 4 && abs(y) < 4)
                    return; // still a click
                if (b[0x11])
                {
                    b[0x11] = 0;
                    b[4] = 0;
                    b[5] = 1;
                }
                turning = true;
                ShowCursor(FALSE);
            }
            if (!x && !y)
                return;
            SetCursorPos(from.x, from.y);
            BYTE* world = units::world();
            float angle = perpixel * *reinterpret_cast<float*>(c + 0x34) / 38; // 38: field of view when not zoomed in
            if (x)
                v_rotate(c, 0x14b130, -x * angle);
            if (y)
                v_rotate(world, 0x3c7460, -y * angle);
            world[0xb2c8] = 0; // no longer turning with a unit
        }
    }

    static void add(Pose& to, const Pose& a, const Pose& b, float sign)
    {
        for (int i = 0; i < 3; i++)
            to.p[i] += sign * (a.p[i] - b.p[i]);
        to.yaw += sign * wrap(a.yaw - b.yaw);
        to.pitch += sign * (a.pitch - b.pitch);
    }

    // what the game does to the camera while this lives is shown at once
    struct Direct
    {
        BYTE* c;
        Pose before;

        Direct()
        {
            c = on ? cam() : nullptr;
            if (c)
                before = read(c);
        }

        ~Direct()
        {
            if (c && c == cam())
                add(direct, read(c), before, 1);
        }
    };

    // once per drawn frame
    static void step(BYTE* c)
    {
        LONGLONG ticks;
        double now = ms(&ticks);
        static double before;
        auto dt = static_cast<float>((now - before) / 1e3);
        before = now;
        {
            Direct d;
            mouse::turn(c);
        }
        Pose target = read(c), off = {};
        float dx = target.p[0] - shown.p[0], dy = target.p[1] - shown.p[1], dz = target.p[2] - shown.p[2],
              dist2 = dx * dx + dy * dy + dz * dz, reach = 400 + 2 * fabsf(target.p[2]);
        if (c == last && dt > 0 && dt <= 1 && dist2 <= reach * reach && target.len > 0)
        {
            direct.p[2] = 0; // height follows the bumps of the ground: always a glide
            add(off, shown, target, 1);
            for (int i = 0; i < 3; i++)
                off.p[i] += direct.p[i];
            off.yaw = wrap(off.yaw + direct.yaw);
            off.pitch += direct.pitch;
            float left = expf(-speed * dt);
            for (float* f : {&off.p[0], &off.p[1], &off.p[2], &off.yaw, &off.pitch})
                *f *= left;
            // close enough: exactly the game's camera
            if (fabsf(off.p[0]) + fabsf(off.p[1]) + fabsf(off.p[2]) < .002f && fabsf(off.yaw) + fabsf(off.pitch) < 2e-5f)
                off = {};
        }
        last = c;
        direct = {};
        goal = shown = target;
        if (memcmp(&off, &direct, sizeof off))
        {
            add(shown, off, direct, 1);
            // never through a hill
            void* map = *reinterpret_cast<void**>(units::world() + 0x14);
            float low = v_ground(map, 0, shown.p[0], shown.p[1]), room = target.p[2] - v_ground(map, 0, target.p[0], target.p[1]);
            if (room > 1.5f)
                room = 1.5f;
            if (shown.p[2] < low + room)
                shown.p[2] = low + room;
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

    static bool put(void* at, U value)
    {
        DWORD protect;
        if (!VirtualProtect(at, 4, PAGE_EXECUTE_READWRITE, &protect))
            return false;
        *static_cast<U*>(at) = value;
        VirtualProtect(at, 4, protect, &protect);
        FlushInstructionCache(GetCurrentProcess(), at, 4);
        return true;
    }

    // makes the call at this place go to ours instead of to rva
    static bool recall(U at, U rva, const void* ours)
    {
        BYTE* call = units::exe + at;
        const U next = reinterpret_cast<U>(call + 5);
        return *call == 0xe8 && next + *reinterpret_cast<U*>(call + 1) == reinterpret_cast<U>(units::exe + rva) &&
               put(call + 1, reinterpret_cast<U>(ours) - next);
    }

    // the same for an entry in a table of functions
    static bool retable(U at, U rva, const void* ours)
    {
        BYTE* entry = units::exe + at;
        return *reinterpret_cast<BYTE**>(entry) == units::exe + rva && put(entry, reinterpret_cast<U>(ours));
    }

    // held keys, once per picture
    static void __cdecl h_keys()
    {
        Direct d;
        reinterpret_cast<void(__cdecl*)()>(units::exe + 0x14fe50)();
    }

    // mouse: moved, pressed, let go
    static bool __fastcall h_mouse(void* game, int, int what, int x, int y)
    {
        Direct d;
        return reinterpret_cast<bool(__thiscall*)(void*, int, int, int)>(units::exe + 0x33fdf0)(game, what, x, y);
    }

    // pointer at an edge of the screen
    static void __fastcall h_edge(void* game, int, int side, int along)
    {
        Direct d;
        reinterpret_cast<void(__thiscall*)(void*, int, int)>(units::exe + 0x33fab0)(game, side, along);
    }

    // the game's joystick turning
    static void __fastcall h_stick(BYTE* buttons, int, int x, int y)
    {
        if (!perpixel || !(buttons[4] || buttons[5]))
            reinterpret_cast<void(__thiscall*)(void*, int, int)>(units::exe + 0x150940)(buttons, x, y);
    }

    // movement keys take 1.7 s to reach full speed (0x550b69: lea eax, [edx+6a4h]), with 0 there none
    static bool fullspeed(bool enable)
    {
        BYTE* p = units::exe + 0x150b69;
        if (p[0] != 0x8d || p[1] != 0x82 || (*reinterpret_cast<U*>(p + 2) != 0x6a4 && *reinterpret_cast<U*>(p + 2)))
            return false;
        return put(p + 2, enable ? 0 : 0x6a4);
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
        r_sight = reinterpret_cast<decltype(r_sight)>(units::exe + 0x14cbf0);
        g_get = reinterpret_cast<decltype(g_get)>(GetProcAddress(GetModuleHandleA("opengl32.dll"), "glGetIntegerv"));
        if (!g_get || !recall(0x14f07a, 0x14cbf0, static_cast<void*>(h_sight)))
        {
            r_sight = nullptr;
            return false;
        }
        if (BYTE* c = cam())
            c[0x11c] = 0; // a battle that is loading already
        return true;
    }

    // The game's list of small things on the map (0x79e5b0) is only made again when the camera moves, so the first
    // one, with everything in it, would stay. This does what the game does for trees: a new list every 3 s.
    static void freshlist()
    {
        if (mouse::turning && !cam())
            mouse::stop(); // the battle ended meanwhile
        static DWORD last;
        DWORD now = GetTickCount();
        if (!r_sight || now - last < 3000)
            return;
        last = now;
        for (U place : {0xa79bec, 0xa79bec + 0x44}) // where the camera was: shadows, picture
            *reinterpret_cast<float*>(units::exe + place) = 1e30f;
    }

    // time: ms until the picture has caught up after a jump, 0 = all as the game does it. percent: how fast the mouse
    // turns the view, 0 = as the game does it. Call between frames
    static bool install(int time, int percent)
    {
        mouse::stop();
        perpixel = 0;
        if (time <= 0)
        {
            if (on)
                fullspeed(false);
            on = false;
            return true;
        }
        speed = 3000.f / (time < 30 ? 30 : time > 1000 ? 1000 : time);
        static bool done, sticks;
        if (!done)
        {
            if (!units::ok() || memcmp(units::exe + 0xf6bc0, "\x55\x8b\xec\x83\xe4\xf8\x83\xec\x18\x83\x79\x1c", 12) ||
                !hook(0x1d2bc0, static_cast<void*>(h_map), reinterpret_cast<void**>(&r_map)) ||
                !hook(0x301d80, static_cast<void*>(h_draw), reinterpret_cast<void**>(&r_draw)) ||
                !recall(0x348b26, 0x14fe50, static_cast<void*>(h_keys)) || !retable(0x835de0, 0x33fdf0, static_cast<void*>(h_mouse)) ||
                !retable(0x835de4, 0x33fab0, static_cast<void*>(h_edge)))
                return false;
            sticks = recall(0x150410, 0x150940, static_cast<void*>(h_stick));
            done = true;
        }
        if (sticks)
            perpixel = .0035f * percent / 100;
        return on = fullspeed(true);
    }
}
