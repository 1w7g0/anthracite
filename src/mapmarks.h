// The writing on the topographic map: heights, doors and windows, and the size of the grid.
// Laid over the finished picture together with the unit list, so it stays sharp at any supersampling.
#pragma once
#include "look.h"
#include "unitlist.h"

namespace mapmarks
{
    using namespace ulist;

    static const Col INK = RGBC(0x1c1c22), BROWN = RGBC(0x6e4018), GLASS = RGBC(0x3c5478), BREACH = RGBC(0xc24a00), PAPER = RGBC(0xffffff);

    struct Height
    {
        float x, y, z;
        bool top;
        int i, k; // which square of the map it stands for
    };

    static Height heights[3000];
    static int nheight;

    static const int CELL = 8, SQUARE = 40; // metres between heights, heights between numbers

    static void add(float x, float y, float z, bool top, int i, int k)
    {
        if (nheight < 3000)
            heights[nheight++] = {x, y, z, top, i, k};
    }

    static bool summit(const float* at, int w, int h, int i, int k)
    {
        float z = at[k * w + i], low = z;
        for (int y = max(0, k - 12); y <= min(h - 1, k + 12); y++)
            for (int x = max(0, i - 12); x <= min(w - 1, i + 12); x++)
            {
                float o = at[y * w + x];
                if (o > z || o == z && (y < k || y == k && x < i))
                    return false;
                low = min(low, o);
            }
        return z - low > 4;
    }

    // one number per square on the 10 metre line nearest its middle, and one on every hilltop
    static void survey(const float* at, int w, int h)
    {
        nheight = 0;
        for (int k0 = 0; k0 < h; k0 += SQUARE)
            for (int i0 = 0; i0 < w; i0 += SQUARE)
            {
                float best = 1e9f, x = 0, y = 0, z = 0;
                for (int k = k0; k < min(k0 + SQUARE, h - 1); k++)
                    for (int i = i0; i < min(i0 + SQUARE, w - 1); i++)
                    {
                        if (i > 2 && k > 2 && i < w - 3 && k < h - 3 && summit(at, w, h, i, k))
                            add(i * CELL + CELL / 2.f, k * CELL + CELL / 2.f, at[k * w + i], true, i0 / SQUARE, k0 / SQUARE);
                        float a = at[k * w + i], b = at[k * w + i + 1], line = floorf(max(a, b) / 10) * 10;
                        if (a == b || line <= min(a, b))
                            continue;
                        float di = i - i0 - SQUARE / 2.f, dk = k - k0 - SQUARE / 2.f, d = di * di + dk * dk;
                        if (d >= best)
                            continue;
                        best = d;
                        x = (i + (line - a) / (b - a)) * CELL + CELL / 2.f;
                        y = k * CELL + CELL / 2.f;
                        z = line;
                    }
                if (best < 1e9f)
                    add(x, y, z, false, i0 / SQUARE, k0 / SQUARE);
            }
    }

    // under a unit's icon, the game's line at the top or its compass
    static bool taken(const View& v, float x, float y)
    {
        if (y < v.y0 + 44 || y < v.y0 + 116 && x > v.x1 - 96)
            return true;
        for (int i = 0; i < app6::nspot; i++)
        {
            auto& s = app6::spot[i];
            if (x > s.x0 - 4 && x < s.x1 + 4 && y > s.y0 - 4 && y < s.y1 + 4)
                return true;
        }
        return false;
    }

    static void outlined(const char* s, float x, float y, Col c)
    {
        int left = static_cast<int>(x / sc) - width(1, s) / 2, top = static_cast<int>(y / sc) - fonts[1].ch / 2;
        for (int k = -1; k <= 1; k++)
            for (int i = -1; i <= 1; i++)
                if (i || k)
                    text(1, s, left + i, top + k, faint(PAPER, .8f));
        text(1, s, left, top, c);
    }

    static void draw_heights(const View& v)
    {
        // far away only every second, fourth, .. square has a number
        float across = SQUARE * CELL * v.scale();
        int every = 1;
        while (across * every < 150 * sc && every < 64)
            every *= 2;
        for (int n = 0; n < nheight; n++)
        {
            const Height& p = heights[n];
            if (p.i % every || p.k % every)
                continue;
            float o[3];
            if (!v.to(p.x, p.y, p.z, o) || !v.inside(o, 14 * sc) || v.steep(p.x, p.y, p.z) < .3f || taken(v, o[0], o[1]))
                continue;
            char t[16];
            sprintf(t, "%.0f", p.z);
            if (p.top)
            {
                rect(o[0] / sc - 2.5f, o[1] / sc - 2.5f, 5, 5, faint(PAPER, .8f));
                rect(o[0] / sc - 1.5f, o[1] / sc - 1.5f, 3, 3, BROWN);
                o[1] -= 9 * sc;
            }
            outlined(t, o[0], o[1], BROWN);
        }
    }

    // BUILDINGS, as the game keeps them
    struct Opening
    {
        U type; // 1 window, 2 long window, 3 door, 4 hole, 5 tall window
        float along, cell;
    };

    enum
    {
        DOOR = 3,
        HOLE = 4,
        BLOWN_OUT = 36,
        NO_WALL = 37,
        FACADES = 70
    };

    struct Mark
    {
        const View& v;
        float x, y, z, nx, ny; // on the ground at the wall, and the way out
        float a;

        // out: metres from the wall, side: metres along it
        bool at(float out, float side, float* o) const
        {
            return v.to(x + nx * out - ny * side, y + ny * out + nx * side, z, o) && v.inside(o, 1);
        }

        void bar(float out, float half, float px, Col c) const
        {
            float p[3], q[3];
            if (at(out, -half, p) && at(out, half, q))
                stroke(p[0], p[1], q[0], q[1], px, faint(c, a));
        }

        // points at the way in
        void wedge(float near_end, float far_end, float half, Col c) const
        {
            float p[3], q[3], r[3];
            if (!at(near_end, 0, p) || !at(far_end, -half, q) || !at(far_end, half, r))
                return;
            int n = nv;
            rect(0, cy0, 1, 1, faint(c, a));
            if (nv != n + 4)
                return;
            const float* corner[4] = {p, q, r, r};
            for (int i = 0; i < 4; i++)
                vs[n + i].x = corner[i][0], vs[n + i].y = corner[i][1];
        }
    };

    static void draw_wall(const View& v, BYTE* levels, int storeys, int wall, const float* a, const float* b, const float* centre,
                          float tall)
    {
        float dx = b[0] - a[0], dy = b[1] - a[1], l = sqrtf(dx * dx + dy * dy);
        if (l < 1)
            return;
        float nx = dy / l, ny = -dx / l;
        if ((a[0] - centre[0]) * nx + (a[1] - centre[1]) * ny < 0)
            nx = -nx, ny = -ny;

        // on the far side: fainter from above, left out when the walls themselves can be seen
        float back = -((v.e.p[0] - a[0]) * nx + (v.e.p[1] - a[1]) * ny), up = v.e.p[2] - a[2], seen = 1;
        if (back > 0 && up / (back + 1) < tall)
            seen = .5f * max(0.f, min(1.f, (v.steep(a[0], a[1], a[2]) - .8f) / .12f));
        float s = v.scale(a[0], a[1], a[2]) / sc, close = min(1.f, s / 2 - 1.5f), windows = min(1.f, s / 2 - 2.5f);
        if (seen <= 0 || close <= 0)
            return;

        const auto* table = units::exe + 0x694e80;
        float big = max(1.f, 4.5f / s), done[32];
        int ndone = 0;
        for (int n = 0; n < storeys; n++)
        {
            BYTE* w = levels + n * 0x208 + 4 + wall * 0x7c;
            int facade = *reinterpret_cast<int*>(w + 4);
            if (w[3] || facade <= 0 || facade >= FACADES || facade == NO_WALL)
                continue;
            Mark m = {v, a[0] + dx / 2, a[1] + dy / 2, a[2], nx, ny, seen * close * .7f};
            if (facade == BLOWN_OUT)
            {
                if (!n)
                    m.bar(.4f, l * .35f, 2 * sc, BREACH);
                continue;
            }
            auto* o = reinterpret_cast<const Opening*>(table + facade * 0x90 + 0x44);
            for (int i = 0; i < 6; i++)
            {
                if (!o[i].type)
                    continue;
                float along = o[i].along * l;
                bool again = false; // one mark for the windows above one another
                for (int k = 0; k < ndone; k++)
                    again |= fabsf(done[k] - along) < .8f;
                if (again || ndone == 32)
                    continue;
                bool door = !n && (o[i].type == DOOR || o[i].type == HOLE);
                if (!door && windows <= 0)
                    continue;
                done[ndone++] = along;
                m.x = a[0] + dx * o[i].along;
                m.y = a[1] + dy * o[i].along;
                m.a = seen * (door ? close * .7f : windows * .7f);
                if (door)
                    m.wedge(.3f, .3f + .9f * big, .5f * big, o[i].type == HOLE ? BREACH : INK);
                else
                    m.bar(1, o[i].type == 2 ? .9f : .5f, 1.6f * sc, GLASS);
            }
        }
    }

    static void draw_buildings(const View& v)
    {
        BYTE* w = units::world();
        BYTE **b = *reinterpret_cast<BYTE***>(w + 0xc6d4), **e = *reinterpret_cast<BYTE***>(w + 0xc6d8);
        if (!b || e < b || e - b > 20000)
            return;
        for (; b < e; b++)
        {
            BYTE* h = *b;
            auto* c = reinterpret_cast<float*>(h + 0x9c);
            float centre[2] = {(c[0] + c[8]) / 2, (c[1] + c[9]) / 2}, o[3];
            if (!v.to(centre[0], centre[1], c[2], o) || !v.inside(o, -200) || v.f / o[2] < 3 * sc)
                continue;
            if (v.steep(centre[0], centre[1], c[2]) < .2f)
                continue;
            int storeys = *reinterpret_cast<int*>(h + 0x150), levels = *reinterpret_cast<int*>(h + 0x154);
            int state = *reinterpret_cast<int*>(h + 0x3d0);
            BYTE* level = *reinterpret_cast<BYTE**>(h + 0x174);
            if (!level || levels < 1 || levels > 20 || state < 0 || state > 3) // 4: rubble
                continue;
            storeys = min(storeys, levels) - max(0, state - 1); // the upper ones have come down
            float tall = *reinterpret_cast<float*>(h + 0x13c) * storeys + 1.5f;
            for (int k = 0; k < 4; k++)
                draw_wall(v, level, storeys, k, c + k * 4, c + (k + 1) % 4 * 4, centre, tall);
        }
    }

    // how far it is to the ground in the middle of the picture: the nearest known height will do
    static float look_at(const View& v)
    {
        float best = 1e18f, z = 0, dx = v.ky * v.kp, dy = v.sy * v.kp;
        float far_end = v.sp < -.05f ? min(5000.f, max(v.e.p[2], 1.f) / -v.sp) : 5000.f;
        for (int turn = 0; turn < 3; turn++)
        {
            float x = v.e.p[0] + dx * far_end, y = v.e.p[1] + dy * far_end;
            best = 1e18f;
            for (int n = 0; n < nheight; n++)
            {
                float a = heights[n].x - x, b = heights[n].y - y, d = a * a + b * b;
                if (d < best)
                    best = d, z = heights[n].z;
            }
            far_end = v.sp < -.05f ? min(5000.f, max(v.e.p[2] - z, 1.f) / -v.sp) : 5000.f;
        }
        return far_end;
    }

    // as the shader chooses them
    static void draw_scale(const View& v, float right)
    {
        float s = v.scale();
        static const int steps[] = {10, 50, 100, 500, 1000};
        int grid = 1000;
        for (int n = 4; n >= 0; n--)
            if (steps[n] * s > 65)
                grid = steps[n];
        char t[64];
        sprintf(t, "Contours %d m", s > .4f ? 2 : 10);
        if (look::grid)
            sprintf(t + strlen(t), "   Grid %d m", grid);
        outlined(t, right - (width(1, t) / 2 + 10) * sc, v.y1 - 12 * sc, INK);
    }

    static void draw(int sh)
    {
        View v;
        if (look::view != 2 || !v.now(sh))
            return;
        v.ground = look_at(v);
        float was[4] = {ox, oy, cy0, cy1};
        ox = oy = 0;
        cy0 = v.y0 / sc;
        cy1 = v.y1 / sc;
        draw_heights(v);
        if (look::doors)
            draw_buildings(v);
        draw_scale(v, left ? v.x1 : min(v.x1, was[0]));
        ox = was[0];
        oy = was[1];
        cy0 = was[2];
        cy1 = was[3];
    }
}
