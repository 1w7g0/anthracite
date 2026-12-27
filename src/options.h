// Resolution and refresh rate on the Options screen, in place of the game's "Display Size".
// A new setting counts at once and is taken back unless it is confirmed.
#pragma once
#include "menu.h"
#include "display.h"

namespace options
{
    using namespace ulist;
    static const Col EDGE = RGBC(0xffc84e), ARROW = RGBC(0xefb65e), DIM = RGBC(0xa5a694);

    // y from the top, in the unenlarged picture
    struct Box
    {
        int x, y, w, h;

        bool in(int px, int py) const
        {
            return px >= x && py >= y && px < x + w && py < y + h;
        }
    };

    static bool on = true;
    static BYTE *hid, *note;
    // open: 1 sizes, 2 rates
    static int open, first, px, py, held;
    static Box res, hzb, yes, no;
    static display::Mode size[200], before;
    static int nsize, rates[64], nrate;
    static DWORD until;
    static bool asking;
    static const int LINE = 20, MOST = 14;

    // the options screen, if its first page is what one sees
    static BYTE* screen()
    {
        BYTE* f = menu::front();
        if (!f)
            return nullptr;
        static unsigned vt;
        if (!vt)
        {
            const char* n = ".?AVMainOptionsScreen@@";
            vt = menu::classof(n);
            if (!vt)
                vt = 1;
        }
        BYTE* s = menu::child(f, [&](BYTE* w) { return *reinterpret_cast<BYTE**>(w) == units::exe + vt ? w : nullptr; });
        if (!s || menu::child(s,
                              [](BYTE* w)
                              {
                                  short* r = menu::rect(w);
                                  return r[2] > 900 && r[3] > 600 ? w : nullptr;
                              }))
            return nullptr;
        BYTE* d = *reinterpret_cast<BYTE**>(s + 0x60);
        return d && !IsBadReadPtr(d, 0x60) && menu::is(d, menu::DROPDOWN) ? s : nullptr;
    }

    static display::Mode want()
    {
        return display::wish.w ? display::wish : display::desktop();
    }

    static void lists()
    {
        display::list();
        nsize = 0;
        for (int i = 0; i < display::nall; i++)
            if (!nsize || size[nsize - 1].w != display::all[i].w || size[nsize - 1].h != display::all[i].h)
            {
                if (nsize < 200)
                    size[nsize++] = display::all[i];
            }
        display::Mode m = want();
        nrate = 0;
        for (int i = 0; i < display::nall && nrate < 64; i++)
            if (display::all[i].w == m.w && display::all[i].h == m.h)
                rates[nrate++] = display::all[i].hz;
    }

    static int count()
    {
        return open == 1 ? nsize : open == 2 ? nrate : 0;
    }

    static Box row(int i)
    {
        Box& b = open == 1 ? res : hzb;
        return {b.x, b.y + b.h - 2 + 3 + (i - first) * LINE, b.w, LINE};
    }

    static void ask(display::Mode m)
    {
        if (m == want())
            return;
        if (!asking)
            before = want();
        if (!display::set(m))
            return;
        asking = true;
        until = GetTickCount() + 15000;
        lists();
    }

    static void settle(bool keep)
    {
        asking = false;
        if (keep)
            display::save();
        else
            display::set(before);
        lists();
    }

    static void pick(int i)
    {
        display::Mode m = want();
        if (open == 1)
        {
            int best = 0;
            for (int k = 0; k < display::nall; k++)
            {
                auto& a = display::all[k];
                if (a.w == size[i].w && a.h == size[i].h && (!best || abs(a.hz - m.hz) < abs(best - m.hz)))
                    best = a.hz;
            }
            m = {size[i].w, size[i].h, best};
        }
        else
            m.hz = rates[i];
        open = 0;
        ask(m);
    }

    // true: the game does not get it
    static bool mouse(int m, int x, int yb)
    {
        if (!hid || !menu::busy && !screen())
            return false;
        int y = menu::sh - 1 - yb;
        px = x;
        py = y;
        bool press = m == 2 || m == 3;
        if (m == 4 && held)
        {
            held = 0;
            return true;
        }
        if (press)
            held = 1;
        if (asking)
        {
            if (press)
            {
                if (yes.in(x, y))
                    settle(true);
                else if (no.in(x, y))
                    settle(false);
            }
            return true;
        }
        if (open)
        {
            if (press)
            {
                for (int i = first; i < min(count(), first + MOST); i++)
                    if (row(i).in(x, y))
                    {
                        pick(i);
                        return true;
                    }
                open = 0;
            }
            return true;
        }
        if (press && (res.in(x, y) || hzb.in(x, y)))
        {
            lists();
            open = res.in(x, y) ? 1 : 2;
            first = 0;
            display::Mode c = want();
            for (int i = 0; i < count(); i++)
                if (open == 1 ? size[i].w == c.w && size[i].h == c.h : rates[i] == c.hz)
                    first = max(0, min(i - MOST / 2, count() - MOST));
            return true;
        }
        if (press)
            held = 0;
        return res.in(x, y) || hzb.in(x, y);
    }

    static bool key(const MSG* m)
    {
        static bool ate;
        if (m->message == WM_CHAR && ate)
            return true;
        if (m->message == WM_KEYDOWN)
            ate = false;
        if (!hid || !menu::busy)
            return false;
        if (m->message == WM_MOUSEWHEEL)
        {
            if (open)
                first = max(0, min(first - static_cast<short>(HIWORD(m->wParam)) / WHEEL_DELTA * 3, count() - MOST));
            return true;
        }
        if (m->message == WM_KEYDOWN && (m->wParam == VK_ESCAPE || m->wParam == VK_RETURN))
        {
            if (asking)
                settle(m->wParam == VK_RETURN);
            open = 0;
            ate = true;
            return true;
        }
        return false;
    }

    // the game's own drop-down frame
    static void box(const Box& b)
    {
        framed("box", static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.w), static_cast<float>(b.h), 9);
    }

    static void highlight(const Box& b)
    {
        const Pic* p = pic("box-hi");
        if (!p)
            return;
        auto x = static_cast<float>(b.x) + 2, y = static_cast<float>(b.y), w = static_cast<float>(b.w) - 4, h = static_cast<float>(b.h),
             ph = static_cast<float>(p->h);
        part(p, 0, 0, 11, ph, x, y, 11, h);
        part(p, 13, 0, 28, ph, x + 11, y, w - 22, h);
        part(p, 43, 0, 11, ph, x + w - 11, y, 11, h);
    }

    static void field(const Box& b, const char* s)
    {
        box(b);
        text(2, s, b.x + 13, b.y + (b.h - fonts[2].ch) / 2, WHITE);
        art("down", static_cast<float>(b.x) + b.w - 21, b.y + b.h / 2 - 3.f);
    }

    // the game's black button
    static void button(const Box& b, const char* s, bool down)
    {
        bool hot = b.in(px, py);
        framed(hot ? down ? "big-d" : "big-h" : "big", static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.w),
               static_cast<float>(b.h), 5);
        text(2, s, b.x + b.w / 2, b.y + (b.h - fonts[2].ch) / 2, WHITE, 2);
    }

    // on the enlarged picture, before Coke's own additions
    static void show()
    {
        // it may be away for a moment while the game follows a new size
        if (!on)
            return;
        static DWORD last;
        DWORD t0 = GetTickCount();
        BYTE* s = menu::lit ? screen() : nullptr;
        if (s)
            last = t0;
        else
        {
            menu::busy = false;
            if (hid && t0 - last > 2000)
            {
                hid = nullptr;
                open = 0;
                if (asking)
                    settle(false);
            }
            return;
        }
        BYTE* d = *reinterpret_cast<BYTE**>(s + 0x60);
        short* r = menu::rect(d);
        if (d != hid)
        {
            hid = d;
            note = menu::child(s,
                               [&](BYTE* w)
                               {
                                   short* q = menu::rect(w);
                                   return q[0] >= r[0] && q[0] < r[0] + 30 && q[1] + q[3] <= r[1] + 2 && q[1] + q[3] > r[1] - 12 &&
                                                  !menu::is(w, menu::DROPDOWN) && !menu::is(w, menu::BUTTON)
                                              ? w
                                              : nullptr;
                               });
            d[0x1e] = 0;
            if (note)
                note[0x1e] = 0;
            (reinterpret_cast<void(__thiscall*)(void*)>(units::exe + 0x3994f0))(s);
            lists();
            return;
        }
        int top = menu::sh - r[1] - r[3];
        res = {r[0], top, r[2] - 94, r[3]};
        hzb = {r[0] + r[2] - 88, top, 88, r[3]};
        if (asking && static_cast<int>(GetTickCount() - until) >= 0)
            settle(false);
        nv = nrun = 0;
        sc = menu::scale;
        ox = menu::sw / 2.f * (1 - sc);
        oy = menu::sh / 2.f * (1 - sc);
        cy0 = 0;
        cy1 = 1e6f;
        display::Mode m = want(), dt = display::desktop();
        char t[96];
        sprintf(t, "%d x %d", m.w, m.h);
        field(res, t);
        sprintf(t, "%d Hz", m.hz);
        field(hzb, t);
        if (open)
        {
            int n = min(count() - first, MOST);
            Box b = row(first);
            box({b.x, b.y - 3, b.w, n * LINE + 6});
            for (int i = first; i < first + n; i++)
            {
                Box q = row(i);
                bool cur = open == 1 ? size[i].w == m.w && size[i].h == m.h : rates[i] == m.hz;
                if (q.in(px, py))
                    highlight(q);
                int ty = q.y + (LINE - fonts[2].ch) / 2;
                if (cur)
                    art(p_dot, static_cast<float>(q.x) + 2, static_cast<float>(q.y) + 4);
                if (open == 1)
                    sprintf(t, "%d x %d", size[i].w, size[i].h);
                else
                    sprintf(t, "%d Hz", rates[i]);
                int e = q.x + 13 + text(2, t, q.x + 13, ty, WHITE);
                if (open == 1 && size[i].w == dt.w && size[i].h == dt.h)
                    text(1, "desktop", max(e + 8, q.x + q.w - 52), q.y + (LINE - fonts[1].ch) / 2, DIM);
            }
            if (count() > MOST)
            {
                auto y0 = static_cast<float>(b.y), h = static_cast<float>(n * LINE);
                rect(static_cast<float>(b.x) + b.w - 6, y0 + h * first / count(), 2, h * MOST / count(), EDGE);
            }
        }
        if (asking)
        {
            Box b = {menu::sw / 2 - 190, menu::sh / 2 - 70, 380, 140};
            box(b);
            text(2, "Keep this display setting?", menu::sw / 2, b.y + 22, WHITE, 2);
            sprintf(t, "%d x %d, %d Hz", m.w, m.h, m.hz);
            text(2, t, menu::sw / 2, b.y + 44, ARROW, 2);
            sprintf(t, display::follow ? "Going back in %d seconds" : "Going back in %d seconds. The game itself follows after a restart",
                    static_cast<int>(until - GetTickCount()) / 1000 + 1);
            text(1, t, menu::sw / 2, b.y + 68, DIM, 2);
            yes = {b.x + 70, b.y + 94, 100, 26};
            no = {b.x + 210, b.y + 94, 100, 26};
            button(yes, "Keep", held != 0);
            button(no, "Go back", held != 0);
        }
        menu::busy = open || asking;
        put(menu::sw, menu::sh);
    }
}
