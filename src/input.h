// Quicker reaction. The game takes one Windows message per picture. Its loop has a flag (0xe7a76d) for "take the
// next one too"; we set it while more is waiting. Only a button event after a button or key waits for the next
// picture: a press must be seen, and the game must act on what came before it.
#pragma once
#include "units.h"

namespace input
{
    static bool on;
    // messages in this picture; seen: 1 button, 2 key
    static int count, seen;
    static double started;
    static LRESULT(__stdcall* next)(const MSG*);

    static double ms(LONGLONG t)
    {
        static LARGE_INTEGER f;
        if (!f.QuadPart)
            QueryPerformanceFrequency(&f);
        return t * 1e3 / f.QuadPart;
    }

    static LONGLONG tick()
    {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        return q.QuadPart;
    }

    static int kind(UINT m)
    {
        return m > WM_MOUSEMOVE && m < WM_MOUSEWHEEL ? 1 : m >= WM_KEYFIRST && m <= WM_KEYLAST && m != WM_KEYUP && m != WM_SYSKEYUP ? 2 : 0;
    }

    static LRESULT __stdcall dispatch(const MSG* m)
    {
        int type = kind(m->message);
        if (!count++)
            started = ms(tick());
        LRESULT result = next(m);
        seen |= type;
        if (!on || count > 60 || ms(tick()) - started > 10)
            return result;
        MSG waiting;
        if (!PeekMessageA(&waiting, nullptr, 0, 0, PM_NOREMOVE))
            return result;
        if (waiting.message != WM_QUIT && !(kind(waiting.message) == 1 && seen))
            units::exe[0xa7a76d] = 1;
        return result;
    }

    static void shown()
    {
        count = seen = 0;
    }

    static bool install()
    {
        BYTE* p = units::exe;
        // the loop clears the flag at 0x61975c and tests it at 0x6197ee
        if (!units::ok() || p[0x21975c] != 0xC6 || p[0x21975d] != 5 || *reinterpret_cast<BYTE**>(p + 0x21975e) != p + 0xa7a76d ||
            p[0x219762] || p[0x2197ee] != 0x80 || p[0x2197ef] != 0x3D || *reinterpret_cast<BYTE**>(p + 0x2197f0) != p + 0xa7a76d)
            return false;
        return on = true;
    }
}
