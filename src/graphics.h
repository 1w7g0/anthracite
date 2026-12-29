// The graphics page (Ctrl+Shift+F7, or the button on the Options screen): options of look.h, the icons and the render thread.
// Changes show at once and are saved when the page is closed.
#pragma once
#include "options.h"
#include "look.h"
#include "app6.h"

namespace graphics
{
    using namespace ulist;
    using options::Box;
    static const int WID = 352, ROW = 16, HEAD = 50;
    static const int LEFT = 198, VAL = 136, GAP = 20; // LEFT, VAL: place and width of the values, GAP: a heading
    static bool open, unsaved, held;
    static int px, py, slide = -1, hoverrow;
    // entry: the button on the Options screen
    static Box panel, entry;
    static float bx, by, zoom = 1;
    static bool inbattle;
    // the drawing thread, src/rthread.h
    static bool (*thread_get)(), (*thread_live)();
    static void (*thread_set)(bool);

    enum
    {
        NOPT = sizeof look::opts / sizeof *look::opts,
        ICONS = NOPT,
        THREAD,
        NROW
    };

    struct Preset
    {
        const char* name;
        int v[8];
    };

    static const char* const PKEY[8] = {"models", "ground", "ao", "aa", "tone", "sharp", "map", "haze"};
    static const Preset presets[] = {
        {"ORIGINAL", {0, 0, 0, 0, 0, 0, 0, 0}}, {"BETTER", {1, 1, 1, 1, 0, 1, 1, 0}}, {"BEST", {1, 1, 2, 1, 50, 1, 2, 40}}};

    static int value(int i)
    {
        return i < NOPT ? *look::opts[i].v : i == ICONS ? app6::on : thread_get && thread_get();
    }

    static const char* label(int i)
    {
        return i < NOPT ? look::opts[i].label : i == ICONS ? "Unit Icons" : "Separate Render Thread";
    }

    static const char* words(int i)
    {
        return i < NOPT ? look::opts[i].words : i == ICONS ? "Original|APP-6E" : "Off|On";
    }

    static int lo(int i)
    {
        return i < NOPT ? look::opts[i].lo : 0;
    }

    static int hi(int i)
    {
        return i < NOPT ? look::opts[i].hi : 1;
    }

    static int step(int i)
    {
        return i < NOPT ? look::opts[i].step : 1;
    }

    static bool can(int i)
    {
        return i != ICONS || app6::pics;
    }

    static void set(int i, int v)
    {
        v = max(lo(i), min(hi(i), v));
        if (!can(i) || v == value(i))
            return;
        unsaved = true;
        if (i < NOPT)
            look::set(look::opts[i].name, v);
        else if (i == ICONS)
            app6::set(v != 0, true);
        else if (thread_set)
            thread_set(v != 0);
    }

    // the finer settings do nothing while what they belong to is off
    static bool matters(int i)
    {
        if (i >= NOPT)
            return true;
        const char* n = look::opts[i].name;
        bool m = look::models != 0, g = look::ground != 0;
        if (!strcmp(n, "shine") || !strcmp(n, "leaves"))
            return m;
        if (!strcmp(n, "doors") || !strcmp(n, "trees"))
            return look::view == 2;
        for (const char* k : {"shadows", "sky", "contrast", "tint", "relief", "fog"})
            if (!strcmp(n, k))
                return m || g;
        return true;
    }

    static void keep()
    {
        if (unsaved)
        {
            look::save();
            unsaved = false;
        }
    }

    static void toggle()
    {
        open = !open;
        slide = -1;
        held = false;
        if (!open)
            keep();
    }

    static const char* heading(int i)
    {
        return i < NOPT ? look::opts[i].group : i == ICONS ? "GAME" : nullptr;
    }

    // from the top of the first row
    static int below(int row)
    {
        int y = row * ROW;
        for (int i = 0; i <= row && i < NROW; i++)
            if (heading(i))
                y += GAP;
        return y;
    }

    static Box rowbox(int i)
    {
        return {panel.x + 8, panel.y + HEAD + below(i), WID - 16, ROW};
    }

    static Box prebox(int i)
    {
        return {panel.x + 12 + i * 110, panel.y + 25, 108, 18};
    }

    static Box closebox()
    {
        return {panel.x + 6, panel.y + 5, 20, 18};
    }

    static void track(int i, int x)
    {
        int a = panel.x + LEFT + 16, w = VAL - 32, s = step(i),
            v = lo(i) + static_cast<int>((x - a) * static_cast<float>(hi(i) - lo(i)) / w + s / 2.f);
        set(i, lo(i) + (v - lo(i)) / s * s);
    }

    // in the panel's own coordinates. True: the game does not get it
    static bool mouse(int m, int x, int y)
    {
        px = x;
        py = y;
        bool press = m == 2 || m == 3;
        if (held && slide >= 0 && m == 0)
            track(slide, x);
        if (m == 4 && held)
        {
            held = false;
            slide = -1;
            keep();
            return true;
        }
        if (held)
            return true;
        if (!panel.in(x, y))
            return false;
        if (!press)
            return true;
        held = true;
        if (closebox().in(x, y))
        {
            toggle();
            held = true;
            return true;
        }
        for (int i = 0; i < 3; i++)
            if (prebox(i).in(x, y))
                for (int k = 0; k < 8; k++)
                    if (look::set(PKEY[k], presets[i].v[k]))
                        unsaved = true;
        for (int i = 0; i < NROW; i++)
            if (rowbox(i).in(x, y) && x >= panel.x + LEFT)
            {
                int r = x - panel.x - LEFT;
                if (r < 16)
                    set(i, value(i) - step(i));
                else if (r >= VAL - 16)
                    set(i, value(i) + step(i));
                else if (words(i))
                    set(i, value(i) >= hi(i) ? lo(i) : value(i) + step(i));
                else
                {
                    slide = i;
                    track(i, x);
                }
            }
        return true;
    }

    // from the unit list, screen coordinates from the top
    static bool battle(int m, int x, int y)
    {
        if (!open && !held || !inbattle)
            return false;
        bool r = mouse(m, static_cast<int>(floorf((x - bx) / zoom)), static_cast<int>(floorf((y - by) / zoom)));
        return r;
    }

    static bool menus(int m, int x, int yb)
    {
        int y = menu::sh - 1 - yb;
        if (open || held)
        {
            if (mouse(m, x, y) || open)
                return true;
        }
        if (options::screen() && !options::open && !options::asking && entry.w && entry.in(x, y))
        {
            px = x;
            py = y;
            if (m == 2 || m == 3)
            {
                toggle();
                held = true;
            }
            return true;
        }
        px = x;
        py = y;
        return options::mouse(m, x, yb);
    }

    static bool keys(const MSG* m)
    {
        static bool ate;
        if (open && m->message == WM_KEYDOWN && (m->wParam == VK_ESCAPE || m->wParam == VK_RETURN))
        {
            toggle();
            ate = true;
            return true;
        }
        if (ate && (m->message == WM_CHAR || m->message == WM_KEYUP))
            return m->message == WM_CHAR;
        ate = false;
        return options::key(m);
    }

    // in a battle: the wheel over the page, and Escape
    static bool wheel(const MSG* m)
    {
        static bool esc;
        if (m->wParam == VK_ESCAPE && inbattle)
        {
            if (m->message == WM_KEYDOWN && open)
            {
                toggle();
                esc = true;
                return true;
            }
            if (esc && (m->message == WM_KEYDOWN || m->message == WM_CHAR || m->message == WM_KEYUP))
            {
                if (m->message == WM_KEYUP)
                    esc = false;
                return true;
            }
        }
        if (!open || !inbattle || m->message != WM_MOUSEWHEEL || !panel.in(px, py))
            return false;
        for (int i = 0; i < NROW; i++)
            if (rowbox(i).in(px, py))
                set(i, value(i) + (static_cast<short>(HIWORD(m->wParam)) > 0 ? step(i) : -step(i)));
        return true;
    }

    static void small_button(const Box& b, const char* s, bool chosen)
    {
        bool hot = b.in(px, py);
        ulist::button(static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.w), static_cast<float>(b.h), hot,
                      chosen || hot && held);
        text(1, s, b.x + b.w / 2, b.y + (b.h - fonts[1].ch) / 2, WHITE, 2);
    }

    static void arrow(float x, float y, bool right, Col c)
    {
        for (int i = 0; i < 5; i++)
            rect(x + (right ? i : 4 - i), y - 4 + i, 1, 9.f - 2 * i, c);
    }

    // the word for a value: the v-th of "a|b|c"
    static void word(const char* all, int v, char* out, int size)
    {
        while (v-- > 0 && all)
            all = strchr(all, '|') ? strchr(all, '|') + 1 : nullptr;
        int n = all ? static_cast<int>(strcspn(all, "|")) : 0;
        n = min(n, size - 1);
        if (n)
            memcpy(out, all, n);
        out[n] = 0;
    }

    static void slider(int i, const Box& r, bool use)
    {
        float x = panel.x + LEFT + 16.f, y = r.y + 4.f, w = VAL - 32.f;
        float span = static_cast<float>(hi(i) - lo(i)), at = (value(i) - lo(i)) / span;
        rect(x - 1, y - 1, w + 2, ROW - 6.f, RGBC(0x0a0a0a));
        rect(x - 1, y + ROW - 7, w + 2, 1, RGBC(0x3f4f30));
        rect(x, y, w, ROW - 8.f, WELL);
        rect(x, y, w * at, ROW - 8.f, use ? RGBC(0x2f6b18) : RGBC(0x2c2c28));
    }

    static void draw()
    {
        static const Col GREY = RGBC(0x74756b);
        Box b = panel;
        ox += b.x * sc;
        oy += b.y * sc;
        frame(b.w, b.h);
        ox -= b.x * sc;
        oy -= b.y * sc;
        bool hot = closebox().in(px, py);
        close_button(b.x + 9.f, b.y + 7.f, hot, hot && held);
        well(b.x + 6.f, b.y + HEAD - 2.f, b.w - 12.f, b.h - HEAD - 6.f);
        text(0, "GRAPHICS", b.x + 36, b.y + 7, WHITE);
        bool wait = thread_get && thread_live && thread_get() != thread_live();
        text(1, wait ? "Render thread changes after a restart" : "Ctrl-Shift-F7", b.x + b.w - 14, b.y + 9, TEXT, 1);
        for (int i = 0; i < 3; i++)
        {
            bool now = true;
            for (int k = 0; k < 8; k++)
                for (auto& o : look::opts)
                    if (!strcmp(o.name, PKEY[k]) && *o.v != presets[i].v[k])
                        now = false;
            small_button(prebox(i), presets[i].name, now);
        }
        for (int i = 0; i < NROW; i++)
        {
            Box r = rowbox(i);
            int v = value(i), y = r.y + (ROW - fonts[1].ch) / 2, x = b.x + LEFT;
            bool use = can(i) && matters(i);
            hot = r.in(px, py) && !held || slide == i;
            if (const char* h = heading(i))
            {
                int w = text(1, h, r.x + 6, r.y - 13, FORM);
                rect(r.x + 12.f + w, r.y - 8.f, r.w - w - 18.f, 1, RGBC(0x37432b));
            }
            Col c = !use ? GREY : hot ? HOVER : WHITE;
            fit(1, label(i), r.x + 6, y, LEFT - 18, c);
            if (v > lo(i) && use)
                arrow(x + 5.f, r.y + ROW / 2.f, false, hot ? HOVER : TEXT);
            if (v < hi(i) && use)
                arrow(x + VAL - 10.f, r.y + ROW / 2.f, true, hot ? HOVER : TEXT);
            char t[40];
            if (words(i))
                word(words(i), v - lo(i), t, sizeof t);
            else
            {
                slider(i, r, use);
                sprintf(t, "%d%%", v);
            }
            text(1, t, x + VAL / 2, y, !use ? GREY : hot && words(i) ? HOVER : WHITE, 2);
        }
    }

    // after the unit list and the menus, before Coke's own additions
    static void show(HMODULE m, PROC(__stdcall* gpa)(LPCSTR))
    {
        bool world = units::world() != nullptr;
        BYTE* s = menu::lit ? options::screen() : nullptr;
        if (world != inbattle)
        {
            inbattle = world;
            if (open)
                toggle();
        }
        if (!open && !s)
        {
            entry.w = 0;
            return;
        }
        if (uiart::pics.empty() || !ulist::ready(m, gpa))
            return;
        int h = HEAD + below(NROW - 1) + ROW + 24;
        nv = nrun = 0;
        cy0 = 0;
        cy1 = 1e6f;
        if (world)
        {
            BYTE* in = units::input();
            if (!in)
                return;
            int sw = *reinterpret_cast<int*>(in), sh = *reinterpret_cast<int*>(in + 4);
            zoom = userscale;
            bx = by = 0;
            ox = oy = 0;
            sc = zoom;
            panel = {left ? static_cast<int>(sw / zoom) - WID - 30 : 30, 60, WID, h};
            if (open)
            {
                draw();
                put(sw, sh);
            }
            return;
        }
        if (!menu::lit)
        {
            if (open)
                toggle();
            return;
        }
        sc = menu::scale;
        ox = menu::sw / 2.f * (1 - sc);
        oy = menu::sh / 2.f * (1 - sc);
        panel = {menu::sw / 2 - WID / 2, menu::sh / 2 - h / 2, WID, h};
        if (s && options::hid)
        {
            entry = {options::res.x - 1, options::res.y + 288, options::hzb.x + options::hzb.w - options::res.x + 2, options::res.h};
            Box last = options::open ? options::row(min(options::count(), options::first + options::MOST) - 1) : Box{};
            if (!options::asking && last.y + last.h < entry.y)
            {
                text(2, "Graphics", entry.x - 234, entry.y + (entry.h - fonts[2].ch) / 2, WHITE);
                options::button(entry, "Improved Graphics", held);
            }
        }
        else
            entry.w = 0;
        if (open)
        {
            if (s) // the game's screen steps back
                rect(-menu::sw * 1.f, 0, menu::sw * 3.f, menu::sh * 3.f, 0xa0000000);
            draw();
        }
        if (nv)
            put(menu::sw, menu::sh);
    }
}
