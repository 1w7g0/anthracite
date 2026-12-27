// Resolution and refresh rate, chosen in the game's options, and frame pacing. Replaces "display size.txt".
// The chosen mode is on while the game is in front; otherwise the desktop's own comes back.
// Coke makes the window and layout follow the new size; without it a new choice counts from the next start.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

namespace display
{
    struct Mode
    {
        int w, h, hz;

        bool operator==(const Mode& o) const
        {
            return w == o.w && h == o.h && hz == o.hz;
        }
    };

    static Mode all[600], wish, saved; // wish.w 0: as the desktop
    static int nall;
    static char device[32], *ini;
    static HWND win;
    static bool pretend, follow; // pretend: never change the real mode. follow: Coke resizes the game
    static volatile bool away, stop;
    static volatile LONG hz = 60;
    static int limit = -1; // pictures a second, 0 none, -1 as the screen

    static bool query(DWORD which, Mode& m)
    {
        DEVMODEA d = {0};
        d.dmSize = sizeof d;
        if (!EnumDisplaySettingsA(*device ? device : nullptr, which, &d))
            return false;
        m = {static_cast<int>(d.dmPelsWidth), static_cast<int>(d.dmPelsHeight), static_cast<int>(d.dmDisplayFrequency)};
        return d.dmBitsPerPel == 32 && !(d.dmDisplayFlags & DM_INTERLACED);
    }

    static Mode desktop()
    {
        Mode m = {0};
        query(ENUM_REGISTRY_SETTINGS, m);
        return m;
    }

    static Mode current()
    {
        if (wish.w && !away)
            return wish;
        return desktop();
    }

    static RECT screen()
    {
        MONITORINFO info = {sizeof info};
        GetMonitorInfoA(MonitorFromWindow(win, win ? MONITOR_DEFAULTTONEAREST : MONITOR_DEFAULTTOPRIMARY), &info);
        return info.rcMonitor;
    }

    // modes of the screen the game is on: largest first, then fastest
    static void list()
    {
        MONITORINFOEXA info;
        info.cbSize = sizeof info;
        if (GetMonitorInfoA(MonitorFromWindow(win, win ? MONITOR_DEFAULTTONEAREST : MONITOR_DEFAULTTOPRIMARY), &info))
            strcpy(device, info.szDevice);
        nall = 0;
        Mode m;
        DEVMODEA d;
        for (DWORD k = 0; d.dmSize = sizeof d, d.dmDriverExtra = 0, EnumDisplaySettingsA(device, k, &d); k++)
            if (query(k, m) && m.w >= 1024 && m.h >= 768 && nall < 600)
            {
                bool known = false;
                for (int j = 0; j < nall; j++)
                    known |= all[j] == m;
                if (!known)
                    all[nall++] = m;
            }
        qsort(all, nall, sizeof *all,
              [](const void* a, const void* b)
              {
                  auto &x = *static_cast<const Mode*>(a), &y = *static_cast<const Mode*>(b);
                  return x.w * x.h != y.w * y.h ? y.w * y.h - x.w * x.h : x.w != y.w ? y.w - x.w : y.hz - x.hz;
              });
    }

    // null: the desktop's own
    static bool apply(const Mode* m)
    {
        if (!m)
            return pretend || ChangeDisplaySettingsExA(device, nullptr, nullptr, 0, nullptr) == DISP_CHANGE_SUCCESSFUL;
        DEVMODEA d = {0};
        d.dmSize = sizeof d;
        d.dmPelsWidth = m->w;
        d.dmPelsHeight = m->h;
        d.dmDisplayFrequency = m->hz;
        d.dmBitsPerPel = 32;
        d.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_BITSPERPEL;
        // CDS_FULLSCREEN: Windows undoes it when the game ends, even in a crash
        return ChangeDisplaySettingsExA(device, &d, nullptr, CDS_TEST, nullptr) == DISP_CHANGE_SUCCESSFUL &&
               (pretend || ChangeDisplaySettingsExA(device, &d, nullptr, CDS_FULLSCREEN, nullptr) == DISP_CHANGE_SUCCESSFUL);
    }

    static void updatehz()
    {
        Mode m;
        if (!pretend && query(ENUM_CURRENT_SETTINGS, m) && m.hz > 1)
            hz = m.hz;
        else
            hz = max(current().hz, 24);
    }

    // keeps a borderless window covering the screen, but for the line Coke may leave at the top (fullscreen_inset)
    static void refit()
    {
        if (!win || GetWindowLongA(win, GWL_STYLE) & WS_CAPTION)
            return;
        RECT r = screen(), was;
        int gap = GetWindowRect(win, &was) && was.top - r.top == 1;
        if (pretend)
        {
            Mode m = current();
            r.right = r.left + m.w;
            r.bottom = r.top + m.h;
        }
        SetWindowPos(win, nullptr, r.left, r.top + gap, r.right - r.left, r.bottom - r.top - gap,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }

    static void save()
    {
        char s[48];
        if (wish.w)
            sprintf(s, "%dx%d@%d", wish.w, wish.h, wish.hz);
        else
            strcpy(s, "auto");
        WritePrivateProfileStringA("display", "mode", s, ini);
    }

    static bool set(Mode m)
    {
        if (m == desktop())
            m.w = 0;
        if (!apply(m.w ? &m : nullptr))
            return false;
        wish = m;
        away = false;
        if (follow)
            refit();
        updatehz();
        return true;
    }

    // the desktop gets its own mode back while another program is in front
    static DWORD __stdcall watchfocus(void*)
    {
        for (int round = 0; !stop; Sleep(250), round++)
        {
            if (round % 20 == 19)
                updatehz();
            if (!wish.w || pretend)
                continue;
            DWORD pid = 0;
            HWND front = GetForegroundWindow();
            if (!front)
                continue;
            GetWindowThreadProcessId(front, &pid);
            bool other = pid != GetCurrentProcessId();
            if (other == away)
                continue;
            if (other)
            {
                away = true;
                apply(nullptr);
            }
            else
            {
                Mode m = wish;
                if (apply(&m))
                {
                    away = false;
                    if (follow)
                        refit();
                }
            }
            updatehz();
        }
        return 0;
    }

    static void start(char* inifile, bool test, bool coke)
    {
        ini = inifile;
        pretend = test;
        follow = coke;
        HMODULE user32 = GetModuleHandleA("user32.dll");
        if (!GetPrivateProfileIntA("display", "enable", 1, ini))
        {
            limit = 0;
            return;
        }
        auto aware = reinterpret_cast<BOOL(__stdcall*)(HANDLE)>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        // otherwise Windows scales the picture itself: blurred or cropped
        if (!aware || !aware(reinterpret_cast<HANDLE>(-4)) && !aware(reinterpret_cast<HANDLE>(-3)))
            SetProcessDPIAware();
        char s[48];
        GetPrivateProfileStringA("display", "fps", "auto", s, 48, ini);
        limit = *s >= '0' && *s <= '9' ? atoi(s) : -1;
        list();
        GetPrivateProfileStringA("display", "mode", "auto", s, 48, ini);
        sscanf(s, "%dx%d@%d", &saved.w, &saved.h, &saved.hz);
        updatehz();
        if (HANDLE thread = CreateThread(nullptr, 0, watchfocus, nullptr, 0, nullptr))
            CloseHandle(thread);
    }

    static BOOL(__stdcall* r_enum)(LPCSTR, DWORD, DEVMODEA*);

    // the game asks this just before it makes its window
    static BOOL __stdcall first(LPCSTR d, DWORD n, DEVMODEA* m)
    {
        if (saved.hz)
        {
            Mode s = saved;
            saved.hz = 0;
            set(s);
        }
        return r_enum(d, n, m);
    }

    // stops the game from setting the mode in "display size.txt". Coke does that itself
    static LONG __stdcall never(DEVMODEA*, DWORD)
    {
        return DISP_CHANGE_SUCCESSFUL;
    }

    // called after each picture. wake: a mouse or key event ends the wait (in the menus)
    static void pace(bool sync, bool wake)
    {
        static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        static LONGLONG next;
        LARGE_INTEGER freq, now;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&now);
        int fps = limit < 0 ? hz : limit;
        if (wake && (!fps || fps > 250))
            fps = 250;
        if (!fps || sync || !timer)
        {
            next = 0;
            return;
        }
        LONGLONG step = freq.QuadPart / fps;
        next = next + step < now.QuadPart ? now.QuadPart : next + step;
        LONGLONG left = next - now.QuadPart;
        if (left > step)
        {
            next = now.QuadPart + step;
            left = step;
        }
        if (left <= 0)
            return;
        LARGE_INTEGER due;
        due.QuadPart = -(left * 10000000 / freq.QuadPart - (wake ? 0 : 3000));
        if (due.QuadPart < 0)
        {
            SetWaitableTimer(timer, &due, 0, nullptr, nullptr, 0);
            if (wake)
                MsgWaitForMultipleObjectsEx(1, &timer, 20, QS_INPUT, MWMO_INPUTAVAILABLE);
            else
                WaitForSingleObject(timer, 50);
        }
        // the timer ends 0.3 ms early: spin for the rest
        if (!wake)
            do
            {
                YieldProcessor();
                QueryPerformanceCounter(&now);
            } while (now.QuadPart < next);
    }
}
