// The unit list beside the map, drawn over the finished picture with the game's own fonts and art. Main thread only.
// Mouse: every event goes through 0x7017f0. The game does not see those on the list, or of a press that began there.
#pragma once
#include <GL/gl.h>
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "units.h"
#include "app6.h"
#include "camera.h"

namespace ulist
{
    using U = unsigned;
    using Col = DWORD;
#define RGBC(h) (0xff000000u | ((h) & 0xff) << 16 | ((h) & 0xff00) | ((h) >> 16 & 0xff))
    static const Col WHITE = 0xffffffff, FORM = RGBC(0x21ba00), SELBG = RGBC(0x3c5a26), TEXT = RGBC(0xa5a694), HOVER = RGBC(0xe78200),
                     KEY = RGBC(0x84be18), WELL = RGBC(0x12160f), GOOD = RGBC(0x17c400), WEAK = RGBC(0xffe000), BAD = RGBC(0xf72c00),
                     INSIDE = RGBC(0x57f80f);
    static const int W = 326, LH = 16, TOP = 48, INDENT = 12;

    // pictures and fonts, from anthracite_ui.dat (made by tools/uipack.py from the game's own files)
    struct Pic
    {
        char n[12];
        WORD x, y, w, h;
    };

    struct Font
    {
        char n[8];
        WORD cw, ch;
        BYTE w[224];
    };

    static BYTE* file;
    static Pic* pics;
    static Font* fonts;
    static U npic, nfont, aw, ah;
    static GLuint atlas;
    static HGLRC atlasctx;
    static const Pic *p_white, *p_dot, *p_cross, *p_crossb, *p_font[3];

    static const Pic* pic(const char* n)
    {
        for (U i = 0; i < npic; i++)
            if (!strncmp(pics[i].n, n, 12))
                return pics + i;
        return nullptr;
    }

    static bool load(const char* path)
    {
        FILE* f = fopen(path, "rb");
        if (!f)
            return false;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        rewind(f);
        file = static_cast<BYTE*>(malloc(n));
        bool ok = file && n > 24 && fread(file, 1, n, f) == static_cast<size_t>(n) && !memcmp(file, "CMUI0001", 8);
        fclose(f);
        if (!ok)
            return false;
        U* h = reinterpret_cast<U*>(file + 8);
        aw = h[0];
        ah = h[1];
        npic = h[2];
        nfont = h[3];
        pics = reinterpret_cast<Pic*>(file + 24);
        fonts = reinterpret_cast<Font*>(pics + npic);
        if (nfont < 3 || static_cast<U>(n) != 24 + npic * sizeof(Pic) + nfont * sizeof(Font) + aw * ah * 4)
            return false;
        p_white = pic("white");
        p_dot = pic("dot");
        p_cross = pic("cross");
        p_crossb = pic("cross-b");
        p_font[0] = pic("font-title");
        p_font[1] = pic("font-text");
        p_font[2] = pic("font-msg");
        return p_white && p_dot && p_cross && p_crossb && p_font[0] && p_font[1] && p_font[2];
    }

    // rectangles are collected and sent in one go
    struct V
    {
        float x, y, u, v;
        Col c;
    };

    struct Run
    {
        GLuint t;
        int n;
    };

    static V vs[40000];
    static Run runs[600];
    static int nv, nrun;
    // cy0..cy1: only this height is drawn
    static float ox, oy, sc = 1, cy0, cy1;

    static void quad(GLuint t, float x, float y, float w, float h, float u0, float v0, float u1, float v1, Col c)
    {
        if (y + h <= cy0 || y >= cy1 || w <= 0 || h <= 0 || nv + 4 > 40000)
            return;
        if (y < cy0)
        {
            v0 += (v1 - v0) * (cy0 - y) / h;
            h -= cy0 - y;
            y = cy0;
        }
        if (y + h > cy1)
        {
            v1 -= (v1 - v0) * (y + h - cy1) / h;
            h = cy1 - y;
        }
        if (!nrun || runs[nrun - 1].t != t)
        {
            if (nrun == 600)
                return;
            runs[nrun].t = t;
            runs[nrun++].n = 0;
        }
        runs[nrun - 1].n += 4;
        V* q = vs + nv;
        nv += 4;
        float X = ox + x * sc, Y = oy + y * sc, X1 = X + w * sc, Y1 = Y + h * sc;
        q[0] = {X, Y, u0, v0, c};
        q[1] = {X1, Y, u1, v0, c};
        q[2] = {X1, Y1, u1, v1, c};
        q[3] = {X, Y1, u0, v1, c};
    }

    static float inset; // keeps smoothing from reaching the next picture of the atlas

    static void part(const Pic* p, float px, float py, float pw, float ph, float x, float y, float w, float h, Col c = WHITE)
    {
        px += inset;
        py += ph < 0 ? -inset : inset;
        pw -= 2 * inset;
        ph += ph < 0 ? 2 * inset : -2 * inset;
        quad(atlas, x, y, w, h, (p->x + px) / aw, (p->y + py) / ah, (p->x + px + pw) / aw, (p->y + py + ph) / ah, c);
    }

    static bool whole()
    {
        return sc == static_cast<int>(sc);
    }

    static void art(const Pic* p, float x, float y, float w = 0, float h = 0, Col c = WHITE)
    {
        if (p)
            part(p, 0, 0, p->w, p->h, x, y, w ? w : p->w, h ? h : p->h, c);
    }

    static void art(const char* n, float x, float y, float w = 0, float h = 0)
    {
        art(pic(n), x, y, w, h);
    }

    static void rect(float x, float y, float w, float h, Col c)
    {
        part(p_white, 1, 1, 2, 2, x, y, w, h, c);
    }

    static int width(int f, const char* s)
    {
        int w = 0;
        for (; *s; s++)
            if (static_cast<BYTE>(*s) >= 32)
                w += fonts[f].w[static_cast<BYTE>(*s) - 32];
        return w;
    }

    // 1 = ends at x, 2 = centred on x
    static int text(int f, const char* s, int x, int y, Col c, int align = 0)
    {
        int w = width(f, s);
        if (align == 1)
            x -= w;
        if (align == 2)
            x -= w >> 1;
        const Font& F = fonts[f];
        for (; *s; s++)
            if (static_cast<BYTE>(*s) >= 32)
            {
                int n = static_cast<BYTE>(*s) - 32, q = F.w[n];
                if (n)
                    part(p_font[f], static_cast<float>(n % 16 * F.cw), (n >> 4) * F.ch + .5f, static_cast<float>(q), F.ch - 1.f,
                         static_cast<float>(x), y + .5f, static_cast<float>(q), F.ch - 1.f, c); // inset, or the row above shows
                x += q;
            }
        return w;
    }

    // shortened with .. if it is too long
    static void fit(int f, const char* s, int x, int y, int room, Col c)
    {
        if (width(f, s) <= room)
        {
            text(f, s, x, y, c);
            return;
        }
        char b[100];
        strncpy(b, s, 96);
        b[96] = 0;
        int n = static_cast<int>(strlen(b));
        while (n > 1)
        {
            b[--n] = 0;
            while (n && b[n - 1] == ' ')
                b[--n] = 0;
            strcpy(b + n, "..");
            if (width(f, b) <= room)
                break;
            b[n] = 0;
        }
        text(f, b, x, y, c);
    }

    // a picture with a border that keeps its width, stretched to any size
    static void framed(const char* n, float x, float y, float w, float h, float edge)
    {
        const Pic* p = pic(n);
        if (!p)
            return;
        float sx[4] = {0, edge, p->w - edge, static_cast<float>(p->w)}, sy[4] = {0, edge, p->h - edge, static_cast<float>(p->h)},
              dx[4] = {x, x + edge, x + w - edge, x + w}, dy[4] = {y, y + edge, y + h - edge, y + h};
        for (float& v : dx)
            v = (floorf(ox + v * sc + .5f) - ox) / sc; // on whole pixels, so that all its lines are equally sharp
        for (float& v : dy)
            v = (floorf(oy + v * sc + .5f) - oy) / sc;
        for (int k = 0; k < 3; k++)
            for (int i = 0; i < 3; i++)
                part(p, sx[i], sy[k], sx[i + 1] - sx[i], sy[k + 1] - sy[k], dx[i], dy[k], dx[i + 1] - dx[i], dy[k + 1] - dy[k]);
    }

    // plus or minus, as in the purchase screen's tree
    static void sign(int x, int y, bool plus, Col c)
    {
        rect(static_cast<float>(x), y + 2.f, 5, 1, c);
        if (plus)
            rect(x + 2.f, static_cast<float>(y), 1, 5, c);
    }

    // the olive panel at the bottom of the screen, in any size
    static void frame(int w, int h)
    {
        static const Pic* metal = pic("metal");
        if (!metal)
            return;
        inset = whole() ? 0 : .5f;
        for (int y = 0; y < h; y += metal->h)
            for (int x = 0; x < w; x += metal->w)
            {
                auto pw = static_cast<float>(min(static_cast<int>(metal->w), w - x)),
                     ph = static_cast<float>(min(static_cast<int>(metal->h), h - y));
                part(metal, 0, 0, pw, ph, static_cast<float>(x), static_cast<float>(y), pw, ph);
            }
        inset = 0;
        framed("edge", 0, 0, static_cast<float>(w), static_cast<float>(h), 6);
    }

    // sunk into the panel, for lists
    static void well(float x, float y, float w, float h)
    {
        framed("well", x, y, w, h, 8);
    }

    // like the M, C, S and A of the command panel: raised, or lit when it is the one chosen
    static void button(float x, float y, float w, float h, bool hot, bool lit)
    {
        framed(lit ? "tab-s" : hot ? "tab-h" : "tab", x, y, w, h, 5);
    }

    static void close_button(float x, float y, bool hot, bool down)
    {
        button(x, y, 16, 15, hot, down);
        art(p_cross, x + 2, y + 2, 0, 0, hot ? WHITE : TEXT);
    }

    // the game's own functions
    static const struct
    {
        U rva, n;
        const char* b;
    } CODE[] = {

#include "ulcode.inc"
    };

    struct Str
    {
        units::Text t;

        Str()
        {
            t.in[0] = 0;
            t.len = 0;
            t.cap = 15;
        }

        ~Str()
        {
            if (t.cap > 15)
                (reinterpret_cast<void(__cdecl*)(void*, U)>(units::exe + 0x5597aa))(t.p, t.cap + 1);
        }

        const char* c()
        {
            return t.cap > 15 ? t.p : t.in;
        }
    };

    // its vehicle, if this is the vehicle's own crew
    static void* crew(void* u)
    {
        void* v = units::vehicle(u);
        return v && reinterpret_cast<void*>(units::at(v, 0x110)) == u ? v : nullptr;
    }

    // a headquarters
    static bool head(void* top)
    {
        void* f = units::formation(top);
        return f && units::method<bool>(top, 0x118, 0) && *reinterpret_cast<U*>(units::exe + 0x8a2b88 + units::at(f, 0x24) * 0x1bc) != 4;
    }

    // as the panel writes it: "2nd Platoon HQ", "1st Main Battle Tank"
    static void title(void* u, char* out, U n)
    {
        Str s;
        units::Text* p = &s.t;
        void *top = units::method<void*>(u, 0x110), *f = units::formation(top), *v = crew(u);
        U hq = head(top), fn = reinterpret_cast<U>(units::exe) + 0x3376f0;
        __asm
            {
            push 0
            push 0
            push 0
            push top
            push 0
            push v
            push f
            push hq
            xor ecx, ecx
            mov edx, p
            call fn
            add esp, 32
            }
        strncpy(out, s.c(), n - 1);
        out[n - 1] = 0;
    }

    static void vehicle_name(void* v, Str& s)
    {
        (reinterpret_cast<void(__thiscall*)(void*, units::Text*, int, int)>(units::exe + 0x35afe0))(v, &s.t, 1, 0);
    }

    static void form_name(void* f, Str& s, int form)
    {
        (reinterpret_cast<void(__thiscall*)(void*, units::Text*, int, int)>(units::exe + 0x1d07e0))(f, &s.t, form, 0);
    }

    // as Ctrl-click on the map; the selection stays
    static void look(void* u)
    {
        if (!units::world() || !units::mine(u))
            return;

        struct
        {
            void* vt;
            float x, y, z;
        } v = {units::exe + 0x82127c, 0, 0, 0}, *p = &v;

        units::method<void>(u, 0x4c, p);
        if (!v.x && !v.y)
            return;
        U fn = reinterpret_cast<U>(units::exe) + 0x3c01a0;
        float far_ = 100;
        __asm
        {
            movss xmm2, far_
            push p
            call fn
        }
    }

    // the player's units and formations
    // bad: 1 warning, 2 serious
    struct Unit
    {
        void *u, *f;
        char name[72], type[56];
        bool sel, hq, contact;
        U orders, kind;
        const char* st;
        int bad;
        DWORD fresh;
        GLuint tex, texsel;
        U group;
        bool placed;
    };

    struct Item
    {
        void* f;
        Unit* u;
        int d;
        void* up;
        char name[64];
    };

    static Unit unit[1200], old[1200];
    static int nunit, nold;
    static Item item[2400];
    static int nitem;
    static U sig;
    static DWORD built;
    static BYTE* wasworld;
    // folded: a formation, a group, or a tab's own copy (address + tab number)
    static void* shut[512];
    static int nshut;

    static bool isshut(void* k)
    {
        for (int i = 0; i < nshut; i++)
            if (shut[i] == k)
                return true;
        return false;
    }

    static void setshut(void* k, bool s)
    {
        for (int i = 0; i < nshut; i++)
            if (shut[i] == k)
            {
                if (!s)
                    shut[i] = shut[--nshut];
                return;
            }
        if (s && nshut < 512)
            shut[nshut++] = k;
    }

    static Unit* find(void* u)
    {
        for (int i = 0; i < nunit; i++)
            if (unit[i].u == u)
                return unit + i;
        return nullptr;
    }

    static bool under(void* f, void* top)
    {
        for (int i = 0; f && i < 12; i++, f = units::parent(f))
            if (f == top)
                return true;
        return false;
    }

    static void add(Unit* x, int d, void* up)
    {
        if (nitem < 2400 && !x->placed)
        {
            x->placed = true;
            Item& i = item[nitem++];
            i.f = nullptr;
            i.u = x;
            i.d = d;
            i.up = up;
            i.name[0] = 0;
        }
    }

    static void walk(void* f, int d, void* up)
    {
        bool any = false;
        for (int i = 0; i < nunit && !any; i++)
            any = under(unit[i].f, f);
        if (!any || d > 11 || nitem >= 2400)
            return;
        Item& it = item[nitem++];
        it.f = f;
        it.u = nullptr;
        it.d = d;
        it.up = up;
        {
            Str s;
            form_name(f, s, 3);
            strncpy(it.name, s.c(), 63);
            it.name[63] = 0;
            char* m = strstr(it.name, " [mixed]");
            if (m)
                *m = 0;
        }
        for (U p = units::at(f, 0x3c), e = units::at(f, 0x40); p < e; p += 4)
        {
            Unit* x = find(*reinterpret_cast<void**>(p));
            if (x && x->f == f)
            {
                add(x, d + 1, f);
                for (int i = 0; i < nunit; i++)
                    if (unit[i].f == f && reinterpret_cast<void*>(units::at(unit[i].u, 0x294)) == x->u)
                        add(unit + i, d + 1, f);
            }
        }
        for (int i = 0; i < nunit; i++)
            if (unit[i].f == f)
                add(unit + i, d + 1, f);
        for (U p = units::at(f, 0x48), e = units::at(f, 0x4c); p < e; p += 4)
            if (units::parent(*reinterpret_cast<void**>(p)) == f)
                walk(*reinterpret_cast<void**>(p), d + 1, f);
    }

    static void describe(Unit& x)
    {
        title(x.u, x.name, sizeof x.name);
        void *top = units::method<void*>(x.u, 0x110), *v = crew(x.u);
        x.hq = head(top);
        Str s;
        if (v)
            vehicle_name(v, s);
        else if (x.hq)
            form_name(x.f, s, 1);
        else
            units::method<void>(x.u, 0xb0, &s.t, 1);
        strncpy(x.type, s.c(), sizeof x.type - 1);
        x.type[sizeof x.type - 1] = 0;
        for (char* cut : {strstr(x.type, " ["), strstr(x.type, " Patton (")})
            if (cut)
                *cut = 0;
        // unnumbered: "Forward Observer Team"
        if (!strcmp(x.name, "Team") || !strcmp(x.name, "Crew"))
        {
            char b[72];
            _snprintf(b, 71, "%s %s", x.type, x.name);
            b[71] = 0;
            strcpy(x.name, b[0] == ' ' ? b + 1 : b);
            x.type[0] = 0;
        }
    }

    // for app6.h. c: the unit +0xbc, or a vehicle +0x54
    static void low(char* o, U n, const char* s)
    {
        U i = 0;
        for (; s[i] && i < n - 1; i++)
            o[i] = static_cast<char>(tolower(static_cast<BYTE>(s[i])));
        o[i] = 0;
    }

    static bool facts(void* c, app6::Facts& f)
    {
        BYTE *g = units::game(), *w = units::world(), *b = static_cast<BYTE*>(c);
        U k = units::at(c, 0x18);
        if (!g || !w || k > 1)
            return false;
        void *v = k ? b - 0x54 : nullptr, *x = k ? reinterpret_cast<void*>(units::at(v, 0x110)) : b - 0xbc;
        if (!v)
            v = crew(x);
        // the game's own test for showing an enemy's exact type (0x7b7861)
        f.own = units::at(c, 4) == units::me();
        f.exact = units::exe[0x819e5b + units::at(g, 0x8c0) * 0x30] || units::at(w, 0x44);
        if (v)
        {
            Str s;
            vehicle_name(v, s);
            low(f.vehicle, sizeof f.vehicle, s.c());
        }
        if (!f.own || !x || !units::formation(x))
            return true;
        char n[72];
        title(x, n, sizeof n);
        low(f.name, sizeof f.name, n);
        f.hq = head(units::method<void*>(x, 0x110));
        Str s;
        if (f.hq)
            form_name(units::formation(x), s, 1), low(f.form, sizeof f.form, s.c());
        else if (!v)
            units::method<void>(x, 0xb0, &s.t, 1), low(f.team, sizeof f.team, s.c());
        return true;
    }

    static void rebuild()
    {
        memcpy(old, unit, sizeof(Unit) * nunit);
        nold = nunit;
        nunit = 0;
        nitem = 0;
        units::each(
            [](void* u)
            {
                if (nunit < 1200)
                {
                    Unit& x = unit[nunit++];
                    memset(&x, 0, sizeof x);
                    x.u = u;
                    x.f = units::formation(u);
                    for (int i = 0; i < nold; i++)
                        if (old[i].u == u)
                        {
                            x.st = old[i].st;
                            x.bad = old[i].bad;
                            x.fresh = old[i].fresh;
                            break;
                        }
                }
            });
        for (int i = 0; i < nunit; i++)
            describe(unit[i]);
        for (int i = 0; i < nunit; i++)
            if (!unit[i].placed)
            {
                void* f = unit[i].f;
                for (int n = 0; n < 11 && units::parent(f); n++)
                    f = units::parent(f);
                walk(f, 0, nullptr);
            }
    }

    // the word shown instead of the type, most serious first
    static void state(Unit& x)
    {
        static const char* M[] = {nullptr, nullptr, "Nervous", "Rattled", "Shaken", "Panic", "Broken"};
        U m = units::morale(x.u);
        const char* s = nullptr;
        int b = 0;
        void* v = crew(x.u);
        int mob = v ? (reinterpret_cast<int(__thiscall*)(void*)>(units::exe + 0x375960))(v) : 0;
        if (m >= 4 && m < 7)
            s = M[m], b = 2;
        else if (!v && (reinterpret_cast<bool(__thiscall*)(void*)>(units::exe + 0x109110))(x.u) && units::method<bool>(x.u, 0x14c))
            s = "Pinned", b = 2;
        else if (mob == 2)
            s = "Immobilized", b = 2;
        else if (mob == 1)
            s = "Bogged", b = 1;
        else if (m < 4 && M[m])
            s = M[m], b = 1;
        if (s != x.st)
        {
            x.st = s;
            x.bad = b;
            x.fresh = s ? GetTickCount() : 0;
        }
    }

    // The map icon, by name from the game's store, which only prepares icons that are on the screen
    struct Tex
    {
        WORD w, h;
        U id, a;
        BYTE b;
        U c, d, spare[4];
    };

    struct Icon
    {
        U idx, side, nation;
        Tex t[2];
    };

    static Icon icon[64];
    static int nicon;

    // the store counts its users
    static void forget()
    {
        for (int i = 0; i < nicon; i++)
            for (Tex& t : icon[i].t)
                (reinterpret_cast<void(__thiscall*)(void*)>(units::exe + 0x211bf0))(&t);
        nicon = 0;
    }

    static void dress(Unit& x)
    {
        BYTE *c = static_cast<BYTE*>(x.u) + 0xbc, *g = units::game(), *v = static_cast<BYTE*>(crew(x.u));
        U idx = units::method<U>(v ? v + 0x54 : c, 4), side = units::at(c, 4), nation = units::at(c, 8);
        if (idx >= 46 || side > 1)
            return;
        int i = 0;
        while (i < nicon && !(icon[i].idx == idx && icon[i].side == side && icon[i].nation == nation))
            i++;
        if (i == nicon)
        {
            if (i == 64)
                return;
            Icon& n = icon[nicon++];
            memset(&n, 0, sizeof n);
            n.idx = idx;
            n.side = side;
            n.nation = nation;
            U was = units::at(g, 0xa80);
            *reinterpret_cast<U*>(g + 0xa80) = 0;
            for (int k = 0; k < 2; k++)
            {
                Str s;
                (reinterpret_cast<void(__thiscall*)(void*, U, U, U, units::Text*)>(units::exe + 0x23c880))(
                    units::exe + 0x817c40 + idx * 0x2c, side, nation, k + 1, &s.t);
                (reinterpret_cast<void(__thiscall*)(void*, units::Text*, U, U, U, float, U)>(units::exe + 0x211c50))(&n.t[k], &s.t, 0, 2, 2,
                                                                                                                     0, 0);
            }
            *reinterpret_cast<U*>(g + 0xa80) = was;
        }
        x.tex = icon[i].t[0].id;
        x.texsel = icon[i].t[1].id;
    }

    // the game's std::set and std::map
    struct Node
    {
        Node *l, *p, *r;
        BYTE color, nil;
        U key;
    };

    template <class F>
    static void tree(Node* n, F f, int d = 0)
    {
        if (!n || n->nil || d > 40)
            return;
        tree(n->l, f, d + 1);
        f(n);
        tree(n->r, f, d + 1);
    }

    // every frame: only plain reads
    static void refresh()
    {
        BYTE *g = units::game(), *w = units::world();
        DWORD t = GetTickCount();
        U h = reinterpret_cast<U>(w);
        units::each([&](void* u) { h = h * 31 + reinterpret_cast<U>(u); });
        if (w != wasworld)
        {
            wasworld = w;
            nunit = nshut = 0;
            forget();
        }
        if (h != sig || t - built > 1500)
        {
            sig = h;
            built = t;
            rebuild();
            for (int i = 0; i < nunit; i++)
                dress(unit[i]);
        }
        static DWORD slow;
        bool now = t - slow > 200 || built == t;
        if (now)
            slow = t;
        for (int i = 0; i < nunit; i++)
        {
            Unit& x = unit[i];
            x.sel = false;
            x.group = 0;
            x.contact = units::voice(x.u) || units::sight(x.u);
            x.orders = units::orders(x.u);
            x.kind = x.orders ? units::order(x.u, 0) : 0;
            if (now)
                state(x);
        }
        void* c = units::selected();
        if (c)
        {
            Unit* x = find(c);
            if (x)
                x->sel = true;
        }
        if (units::at(g, 0x8ac))
            tree(reinterpret_cast<Node*>(units::at(g, 0x8a8))->p,
                 [](Node* n)
                 {
                     Unit* x = find(reinterpret_cast<BYTE*>(n->key) - 0xbc);
                     if (x)
                         x->sel = true;
                 });
        Node* gr = *reinterpret_cast<Node**>(units::exe + 0xa79c78);
        if (gr)
            tree(gr->p,
                 [](Node* n)
                 {
                     U k = n->key - '1';
                     if (k < 9)
                         for (U *p = (&n->key)[1] ? reinterpret_cast<U*>((&n->key)[1]) : nullptr, *e = reinterpret_cast<U*>((&n->key)[2]);
                              p < e; p++)
                         {
                             Unit* x = find(reinterpret_cast<BYTE*>(*p) - 0xbc);
                             if (x)
                                 x->group |= 1 << k;
                         }
                 });
    }

    // what is on screen
    enum
    {
        ALL,
        IDLE,
        ALERTS,
        GROUPS
    };

    enum
    {
        NOTHING,
        PANEL,
        CLOSE,
        OPENKEY,
        EXPAND,
        COLLAPSE,
        TAB,
        SIGN,
        FORMROW,
        UNITROW,
        UP,
        DOWN,
        THUMB
    };

    struct Row
    {
        Item* it;
        int group, d, total, warn, serious;
        void* key;
        bool closed, allsel, anysel;
    };

    struct Hit
    {
        int x, y, w, h, id;
        void* arg;
    };

    // reading, laying out, sending, all: ms, smoothed
    static Row row[2600];
    static int nrow;
    static Hit hit[400];
    static int nhit;
    static int tab;
    static bool hidden, on, visible, modal, left;
    static float scroll, shown;
    static int maxscroll, wellh;
    static int mx = -1, my = -1, hot, press;
    static void *hotarg, *pressarg, *lastsel;
    static bool held;
    static int dragy;
    static float drags, dragper;
    static DWORD repeat;
    static void* clicked;
    static float userscale = 1;
    static double cost[4];

    static bool wanted(const Unit& x)
    {
        return tab == ALL || (tab == IDLE && !x.orders) || (tab == ALERTS && (x.st || !x.contact)) || (tab == GROUPS && x.group);
    }

    static bool in(const Row& r, const Unit& x)
    {
        return wanted(x) && (tab == GROUPS ? (x.group >> r.group & 1) != 0 : under(x.f, r.it->f));
    }

    static void* key(void* f)
    {
        return static_cast<BYTE*>(f) + tab;
    }

    static void count(Row& r)
    {
        r.total = r.warn = r.serious = 0;
        r.allsel = true;
        r.anysel = false;
        for (int i = 0; i < nunit; i++)
            if (in(r, unit[i]))
            {
                Unit& x = unit[i];
                r.total++;
                if (x.st || !x.contact)
                {
                    r.warn++;
                    if (!x.st || x.bad == 2)
                        r.serious++;
                }
                if (x.sel)
                    r.anysel = true;
                else
                    r.allsel = false;
            }
        r.closed = isshut(r.key);
    }

    static void rows()
    {
        nrow = 0;
        if (tab == GROUPS)
        {
            for (int g = 0; g < 9; g++)
            {
                Row r = {};
                r.group = g;
                r.key = reinterpret_cast<void*>(8 * (g + 1) + 1);
                count(r);
                if (!r.total)
                    continue;
                row[nrow++] = r;
                if (!r.closed)
                    for (int i = 0; i < nitem && nrow < 2590; i++)
                        if (item[i].u && item[i].u->group >> g & 1)
                        {
                            Row& q = row[nrow++];
                            memset(&q, 0, sizeof q);
                            q.it = item + i;
                            q.d = 1;
                        }
            }
            return;
        }
        int skip = 99;
        for (int i = 0; i < nitem && nrow < 2590; i++)
        {
            Item& it = item[i];
            if (it.d > skip)
                continue;
            skip = 99;
            if (it.u)
            {
                if (!wanted(*it.u))
                    continue;
                Row& q = row[nrow++];
                memset(&q, 0, sizeof q);
                q.it = &it;
                q.d = it.d;
                continue;
            }
            Row r = {};
            r.it = &it;
            r.d = it.d;
            r.key = key(it.f);
            count(r);
            if (!r.total)
            {
                skip = it.d;
                continue;
            }
            row[nrow++] = r;
            if (r.closed)
                skip = it.d;
        }
    }

    static bool over(int x, int y, int w, int h, int id, void* arg = nullptr)
    {
        if (nhit < 400)
            hit[nhit++] = {static_cast<int>(ox + x * sc),
                           static_cast<int>(oy + y * sc),
                           static_cast<int>(w * sc + .5f),
                           static_cast<int>(h * sc + .5f),
                           id,
                           arg};
        return hot == id && hotarg == arg;
    }

    static const struct
    {
        U kind;
        const char* n;
        Col c;
    } CMD[] = {{1, "FAST", RGBC(0xd2872a)},     {3, "QUICK", RGBC(0xd8d20c)},     {5, "MOVE", RGBC(0x12b4d8)},
               {7, "SLOW", RGBC(0x8a35c9)},     {9, "HUNT", RGBC(0xd212d8)},      {10, "ASSAULT", RGBC(0xe01616)},
               {11, "REVERSE", RGBC(0x6fc40e)}, {15, "HULL DOWN", RGBC(0xe01616)}};

    static Unit* hqof(void* f)
    {
        for (int i = 0; i < nunit; i++)
            if (unit[i].f == f && unit[i].hq)
                return unit + i;
        return nullptr;
    }

    static void line(float x, float y, float h, Col c, bool whole)
    {
        if (whole)
            rect(x, y, 1, h, c);
        else
            for (float q = y; q < y + h; q += 4)
                rect(x, q, 1, min(2.f, y + h - q), c);
    }

    // the selected unit's way up to its headquarters, traced along the rows
    static void wire(int y0)
    {
        int i = -1, n = 0;
        for (int k = 0; k < nunit; k++)
            n += unit[k].sel;
        if (n != 1 || tab != ALL)
            return;
        for (int k = 0; k < nrow; k++)
            if (row[k].it && row[k].it->u && row[k].it->u->sel)
                i = k;
        if (i < 0)
            return;
        Unit* c = row[i].it->u;
        float y = y0 + 2 + i * LH - floorf(shown + .5f) + 8;
        int j = i, d = row[i].d;
        bool ok = c->contact;
        void* f = nullptr;
        for (int n = 0; d > 0; n++)
        {
            while (j >= 0 && !(!row[j].it->u && row[j].d < d))
                j--;
            if (j < 0)
                break;
            if (n)
            {
                Unit* h = hqof(f);
                ok = !h || h->contact;
            }
            float x = 32.f + row[j].d * INDENT, top = y0 + 2 + j * LH - floorf(shown + .5f) + 14;
            Col k = ok ? GOOD : BAD;
            line(x, top, y - top, k, ok);
            rect(x, y, (n ? 28.f : 26.f) + d * INDENT - x - 4, 1, k);
            y = top - 5;
            d = row[j].d;
            f = row[j].it->f;
        }
    }

    static int gave;
    // aimed: the unit whose icon is under the pointer. The last one drawn lies on top
    static void* aimed;

    static void aim_map(int sh)
    {
        aimed = nullptr;
        if (hot || held || gave || mx < 0)
            return;
        int y = sh - 1 - my;
        const int* p = app6::port;
        if (!app6::nspot || mx < p[0] || mx >= p[0] + p[2] || y < p[1] || y >= p[1] + p[3])
            return;
        for (int i = app6::nspot; i--;)
        {
            auto& s = app6::spot[i];
            if (mx >= s.x0 && mx <= s.x1 && y >= s.y0 && y <= s.y1)
            {
                aimed = s.unit;
                return;
            }
        }
    }

    static Col faint(Col c, float a)
    {
        return (c & 0xffffff) | static_cast<U>(a * 255) << 24;
    }

    static float fade(void* what, void*& was, DWORD& since)
    {
        DWORD t = GetTickCount();
        if (what != was)
            was = what, since = t;
        return min(1.f, (t - since) / 120.f);
    }

    // marks the units of the row under the pointer on the map
    static void outline(int sh, float px, float py, float pw, float ph)
    {
        static void* was;
        static DWORD since;
        float a = fade(hot == UNITROW || hot == FORMROW ? hotarg : nullptr, was, since);
        if (hot != UNITROW && hot != FORMROW)
            return;
        const Row* f = nullptr;
        if (hot == FORMROW)
        {
            for (int i = 0; i < nrow && !f; i++)
                if (!(row[i].it && row[i].it->u) && row[i].key == hotarg)
                    f = row + i;
            if (!f)
                return;
        }
        Col c = faint(HOVER, a * (f ? .5f : .8f));
        float t = max(1.f, floorf(sc + .25f));
        for (int i = 0; i < app6::nspot; i++)
        {
            auto& s = app6::spot[i];
            if (f)
            {
                Unit* u = find(s.unit);
                if (!u || !in(*f, *u))
                    continue;
            }
            else if (s.unit != hotarg)
                continue;
            float sw = s.x1 - s.x0, sv = s.y1 - s.y0, x = floorf(s.x0 + sw * s.in[0] - t - .5f),
                  y = floorf(sh - s.y0 - sv * s.in[3] - t - .5f), w = ceilf(s.x0 + sw * s.in[2] + t + .5f) - x,
                  h = ceilf(sh - s.y0 - sv * s.in[1] + t + .5f) - y;
            if (x + w > px && x < px + pw && y + h > py && y < py + ph)
                continue;
            auto r = [&](float x, float y, float w, float h)
            {
                rect((x - ox) / sc, (y - oy) / sc, w / sc, h / sc, c);
            };
            r(x, y, w, t);
            r(x, y + h - t, w, t);
            r(x, y + t, t, h - 2 * t);
            r(x + w - t, y + t, t, h - 2 * t);
        }
    }

    // screen pixels
    static void stroke(float x0, float y0, float x1, float y1, float w, Col c)
    {
        float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
        if (l < .01f)
            return;
        dx *= w * .5f / l;
        dy *= w * .5f / l;
        int n = nv;
        rect(0, 0, 1, 1, c);
        if (nv != n + 4)
            return;
        const float q[4][2] = {
            {x0 - dx + dy, y0 - dy - dx}, {x0 - dx - dy, y0 - dy + dx}, {x1 + dx - dy, y1 + dy + dx}, {x1 + dx + dy, y1 + dy - dx}};
        for (int i = 0; i < 4; i++)
            vs[n + i].x = q[i][0], vs[n + i].y = q[i][1];
    }

    // from the map to the picture
    struct View
    {
        camera::Pose e;
        float x0, y0, x1, y1, f, sy, ky, sp, kp;

        bool now(int sh)
        {
            BYTE *c = camera::cam(), *w = *reinterpret_cast<BYTE**>(units::world() + 0x20);
            if (!c || !w)
                return false;
            auto* p = reinterpret_cast<short*>(w + 0x10);
            if (p[2] <= 0 || p[3] <= 0)
                return false;
            x0 = p[0];
            x1 = x0 + p[2];
            y0 = static_cast<float>(sh - p[1] - p[3]);
            y1 = y0 + p[3];
            e = camera::on && c == camera::last ? camera::shown : camera::read(c);
            sy = sinf(e.yaw);
            ky = cosf(e.yaw);
            sp = sinf(e.pitch);
            kp = cosf(e.pitch);
            f = p[3] * .5f / tanf(*reinterpret_cast<float*>(c + 0x34) * .00872665f);
            return true;
        }

        // to the right, down, ahead
        void turn(float x, float y, float z, float* o) const
        {
            x -= e.p[0];
            y -= e.p[1];
            z -= e.p[2];
            float ahead = x * ky + y * sy;
            o[0] = x * sy - y * ky;
            o[1] = ahead * sp - z * kp;
            o[2] = ahead * kp + z * sp;
        }

        bool to(float x, float y, float z, float* o) const
        {
            turn(x, y, z, o);
            if (o[2] < 1)
                return false;
            o[0] = (x0 + x1) / 2 + o[0] / o[2] * f;
            o[1] = (y0 + y1) / 2 + o[1] / o[2] * f;
            return true;
        }

        bool inside(const float* o, float edge) const
        {
            return o[0] > x0 + edge && o[0] < x1 - edge && o[1] > y0 + edge && o[1] < y1 - edge;
        }

        // pixels per metre at a point
        float scale(float x, float y, float z) const
        {
            float o[3];
            turn(x, y, z, o);
            return f / max(o[2], 1.f);
        }

        // and in the middle of the picture, on the level ground there
        float scale() const
        {
            return ground > 0 ? f / ground : .01f;
        }

        // how steeply it is looked down on: 0 along the ground, 1 from above
        float steep(float x, float y, float z) const
        {
            float dx = x - e.p[0], dy = y - e.p[1], dz = e.p[2] - z;
            return dz / max(sqrtf(dx * dx + dy * dy + dz * dz), 1.f);
        }

        float ground = 0; // how far away it is there
    };

    // drawn under the list
    static void (*beneath)(int sh);

    // a small > at the edge towards a unit that is out of view
    static void pointer(int sh, float px, float pw)
    {
        static void* was;
        static DWORD since;
        float a = fade(hot == UNITROW ? hotarg : nullptr, was, since);
        if (hot != UNITROW || !units::mine(hotarg))
            return;
        View eye;
        if (!eye.now(sh))
            return;

        struct
        {
            void* vt;
            float x, y, z;
        } v = {units::exe + 0x82127c, 0, 0, 0}, *q = &v;

        units::method<void>(hotarg, 0x4c, q);
        if (!v.x && !v.y)
            return;
        float x0 = eye.x0, x1 = eye.x1, y0 = eye.y0, y1 = eye.y1, cx, cy = (y0 + y1) / 2;
        if (left)
            x0 = max(x0, px + pw);
        else
            x1 = min(x1, px);
        if (x1 - x0 < 60 * sc)
            return;
        for (int i = 0; i < app6::nspot; i++)
        {
            auto& s = app6::spot[i];
            if (s.unit == hotarg && s.x1 > x0 && s.x0 < x1)
                return;
        }
        float o[3], x, y, l;
        if (eye.to(v.x, v.y, v.z, o) && o[0] > x0 && o[0] < x1 && o[1] > y0 && o[1] < y1)
            return;
        eye.turn(v.x, v.y, v.z, o);
        x = o[0];
        y = o[1];
        l = sqrtf(x * x + y * y);
        if (l < 1e-3f)
            return;
        x /= l;
        y /= l;
        cx = (x0 + x1) / 2;
        float in = 16 * sc, k = 1e9f;
        if (x > 0)
            k = min(k, (x1 - in - cx) / x);
        if (x < 0)
            k = min(k, (x0 + in - cx) / x);
        if (y > 0)
            k = min(k, (y1 - in - cy) / y);
        if (y < 0)
            k = min(k, (y0 + in - cy) / y);
        cx += x * k;
        cy += y * k;
        float h = 7 * sc, bx = cx - x * h, by = cy - y * h;
        for (int i = 0; i < 2; i++)
        {
            Col col = i ? faint(HOVER, a * .8f) : faint(0, a * .45f);
            float t = (i ? 2 : 4) * sc;
            stroke(bx - y * h, by + x * h, cx, cy, t, col);
            stroke(bx + y * h, by - x * h, cx, cy, t, col);
        }
    }

    static void draw(int sw, int sh)
    {
        nv = nrun = nhit = 0;
        cy0 = -1e6f;
        cy1 = 1e6f;
        sc = userscale;
        int top = left ? 30 : 112, bot = left ? sh - 300 : sh - 166;
        ox = left ? 0.f : static_cast<float>(static_cast<int>(sw - W * sc));
        oy = static_cast<float>(top);
        int H = static_cast<int>((bot - top) / sc);
        H -= (H - TOP - 16) % LH; // whole rows
        if (H < 160)
        {
            visible = false;
            return;
        }
        if (beneath)
            beneath(sh);
        char b[80];
        int warn = 0, serious = 0, idle = 0, nsel = 0;
        for (int i = 0; i < nunit; i++)
        {
            Unit& x = unit[i];
            idle += !x.orders;
            nsel += x.sel;
            if (x.st || !x.contact)
            {
                warn++;
                serious += !x.st || x.bad == 2;
            }
        }
        if (hidden)
        {
            if (!left)
                ox = static_cast<float>(static_cast<int>(sw - 40 * sc));
            frame(40, 36);
            bool h = over(0, 0, 40, 36, OPENKEY);
            art(h ? "form" : "form-dim", 9, 8);
            if (warn)
            {
                sprintf(b, "%d", warn);
                text(1, b, 37, 24, serious ? BAD : WEAK, 1);
            }
            return;
        }
        over(0, 0, W, H, PANEL);
        frame(W, H);
        bool h = over(8, 7, 16, 15, CLOSE);
        close_button(9, 7, h, h && press == CLOSE);
        int tx = 36 + text(0, "UNITS", 36, 7, WHITE);
        if (nsel > 1)
        {
            sprintf(b, "%d selected", nsel);
            text(0, b, tx + 16, 7, WHITE);
        }
        h = over(W - 44, 5, 17, 17, EXPAND);
        button(W - 44, 7, 15, 15, h, h && press == EXPAND);
        sign(W - 39, 12, true, WHITE);
        h = over(W - 27, 5, 17, 17, COLLAPSE);
        button(W - 26, 7, 15, 15, h, h && press == COLLAPSE);
        sign(W - 21, 12, false, WHITE);
        static const char* TN[] = {"ALL", "IDLE", "ALERTS", "GROUPS"};
        for (int i = 0; i < 4; i++)
        {
            int x = 10 + i * 77, n = i == IDLE ? idle : i == ALERTS ? warn : 0;
            h = over(x, 25, 75, 18, TAB, reinterpret_cast<void*>(i));
            button(static_cast<float>(x), 25, 75, 18, h, tab == i);
            sprintf(b, n ? "%s %d" : "%s", TN[i], n);
            text(1, b, x + 38, 28, WHITE, 2);
        }
        int y0 = TOP, wh = wellh = H - y0 - 12, ww = W - 20;
        well(6, y0 - 4.f, ww + 8.f, wh + 8.f);
        rows();
        maxscroll = max(0, nrow * LH - wh + 4);
        bool bar = maxscroll > 0;
        scroll = max(0.f, min(static_cast<float>(maxscroll), scroll));
        int rw = ww - (bar ? 15 : 0);
        static LARGE_INTEGER was, fq;
        LARGE_INTEGER q;
        if (!fq.QuadPart)
            QueryPerformanceFrequency(&fq);
        QueryPerformanceCounter(&q);
        float dt = static_cast<float>(q.QuadPart - was.QuadPart) / fq.QuadPart;
        was = q;
        shown += (scroll - shown) * (held && press == THUMB ? 1 : 1 - expf(-dt / .03f));
        if (fabsf(scroll - shown) < .5f)
            shown = scroll;
        int off = static_cast<int>(shown + .5f);
        cy0 = static_cast<float>(y0);
        cy1 = static_cast<float>(y0 + wh);
        DWORD now = GetTickCount();
        static void* litwas;
        static DWORD litsince;
        float lit = fade(aimed, litwas, litsince);
        if (!nrow)
        {
            static const char* E[] = {"No units.", "Every unit has an order.", "No unit needs attention.",
                                      "Ctrl + 1-9 puts the selected units in a group."};
            text(1, E[tab], 20, y0 + 12, TEXT);
        }
        for (int i = off / LH; i < nrow; i++)
        {
            Row& r = row[i];
            int y = y0 + 2 + i * LH - off;
            if (y >= y0 + wh)
                break;
            int vis = max(y, y0), vh = min(y + LH, y0 + wh) - vis;
            if (vh <= 0)
                continue;
            int x = 10 + rw - 6;
            if (!r.it || !r.it->u)
            {
                char gn[24];
                const char* nm = r.it ? r.it->name : gn;
                if (!r.it)
                    sprintf(gn, "Group %d", r.group + 1);
                if (r.allsel)
                    rect(10, static_cast<float>(y), static_cast<float>(rw), LH, SELBG);
                bool hs = over(10, vis, 18, vh, SIGN, r.key), h = over(28, vis, rw - 18, vh, FORMROW, r.key);
                Col c = h ? HOVER : FORM;
                if (!h && r.closed && aimed)
                    if (Unit* q = find(aimed))
                        if (in(r, *q))
                            rect(10, static_cast<float>(y), static_cast<float>(rw), LH, faint(HOVER, lit * .13f));
                sign(14, y + 5, r.closed, hs ? HOVER : FORM);
                int w = text(1, nm, 28 + r.d * INDENT, y + 3, c);
                sprintf(b, "%d", r.total);
                x -= text(1, b, x, y + 3, c, 1) + 7;
                if (r.closed)
                {
                    if (r.warn)
                    {
                        sprintf(b, "%d", r.warn);
                        text(1, b, x, y + 3, r.serious ? BAD : WEAK, 1);
                    }
                    if (!r.allsel && r.anysel)
                        rect(28.f + r.d * INDENT + w + 6, y + 6.f, 5, 5, INSIDE);
                }
                else if (!r.it)
                {
                    sprintf(b, "Alt+%d", r.group + 1);
                    text(1, b, x - 4, y + 3, KEY, 1);
                }
                continue;
            }
            // the game keeps its pictures bottom row first
            Unit& u = *r.it->u;
            bool h = over(10, vis, rw, vh, UNITROW, u.u);
            if (u.sel)
                rect(10, static_cast<float>(y), static_cast<float>(rw), LH, SELBG);
            if (u.u == aimed)
                rect(10, static_cast<float>(y), static_cast<float>(rw), LH, faint(HOVER, lit * .16f));
            int ix = 26 + r.d * INDENT;
            GLuint tx = app6::token(u.sel && u.texsel ? u.texsel : u.tex, static_cast<BYTE*>(u.u) + 0xbc);
            if (tx)
                quad(tx, static_cast<float>(ix), static_cast<float>(y), 16, 16, 0, 1, 1, 0, WHITE);
            if (h && !u.contact)
                x -= text(1, "NO CONTACT", x, y + 3, BAD, 1) + 7;
            else if (u.st)
            {
                if (!(u.fresh && now - u.fresh < 2400 && now / 300 % 2))
                    text(1, u.st, x, y + 3, u.bad == 2 ? BAD : WEAK, 1);
                x -= width(1, u.st) + 7;
            }
            else if (u.orders)
            {
                const char* n = "ORDER";
                Col c = TEXT;
                for (auto& k : CMD)
                    if (k.kind == u.kind)
                        n = k.n, c = k.c;
                int w = text(1, n, x, y + 3, h ? HOVER : TEXT, 1);
                art(p_dot, x - w - 13.f, y + 2.f, 0, 0, c);
                x -= w + 16;
            }
            else if (u.type[0] && 10 + rw - 6 - width(1, u.type) > ix + 26 + width(1, u.name))
                x -= text(1, u.type, x, y + 3, h ? HOVER : TEXT, 1) + 7;
            if (!u.contact)
            {
                art(p_crossb, 11, y + 2.f, 0, 0, 0xff000000);
                art(p_cross, 11, y + 2.f, 0, 0, BAD);
            }
            fit(1, u.name, ix + 20, y + 3, x - ix - 20, h ? HOVER : WHITE);
        }
        wire(y0);
        cy0 = -1e6f;
        cy1 = 1e6f;
        outline(sh, ox, oy, W * sc, H * sc);
        pointer(sh, ox, W * sc);
        if (bar)
        {
            int x = 10 + ww - 14, bh = wh - 28;
            float th = max(18.f, bh * static_cast<float>(wh) / (wh + maxscroll)), ty = y0 + 14 + (bh - th) * shown / maxscroll;
            rect(static_cast<float>(x), static_cast<float>(y0), 14, static_cast<float>(wh), RGBC(0x0c0c0c));
            h = over(x, y0, 14, 14, UP);
            art(press == UP ? "arr-d-up" : h ? "arr-h-up" : "arr-up", x + 1.f, y0 + 1.f);
            h = over(x, y0 + wh - 14, 14, 14, DOWN);
            art(press == DOWN ? "arr-d-dn" : h ? "arr-h-dn" : "arr-dn", x + 1.f, y0 + wh - 13.f);
            h = over(x, static_cast<int>(ty), 14, static_cast<int>(th), THUMB) || press == THUMB;
            dragper = maxscroll / (bh - th) / sc;
            ty = floorf(ty);
            th = floorf(th);
            rect(x + 1.f, ty, 12, th, 0xff000000);
            rect(x + 2.f, ty + 1, 10, th - 2, h ? RGBC(0x6a6a6a) : RGBC(0x3c3c3c));
            rect(x + 2.f, ty + 1, 10, 1, h ? RGBC(0x8c8c8c) : RGBC(0x5a5a5a));
        }
    }

    // doing things
    static void pick(Unit** l, int n)
    {
        if (!n)
        {
            units::select(nullptr, false);
            return;
        }
        BYTE* k = *reinterpret_cast<BYTE**>(units::exe + 0xa73e24);
        BYTE ctrl = k[0x2a];
        k[0x2a] = 0;
        units::select(nullptr, false);
        for (int i = 0; i < n; i++)
            units::select(l[i]->u, i > 0);
        k[0x2a] = ctrl;
    } // with Ctrl held the game would move the camera. Cleared first, or a unit's group stays selected

    static void choose(Unit** l, int n, bool shift)
    { // plain: exactly these. Shift: add them, or take them away if all are selected already
        static Unit* r[1200];
        int m = 0;
        if (shift)
        {
            bool all = true;
            for (int i = 0; i < n; i++)
                all &= l[i]->sel;
            for (int i = 0; i < nunit; i++)
            {
                bool mine = false;
                for (int j = 0; j < n; j++)
                    mine |= l[j] == unit + i;
                if (mine ? !all : unit[i].sel)
                    r[m++] = unit + i;
            }
        }
        else
            for (int i = 0; i < n; i++)
                r[m++] = l[i];
        pick(r, m);
        lastsel = units::selected();
        for (int i = 0; i < nunit; i++)
            unit[i].sel = false;
        for (int i = 0; i < m; i++)
            r[i]->sel = true;
    }

    static void fold(bool s)
    {
        for (int i = 0; i < nitem; i++)
            if (item[i].f)
                setshut(key(item[i].f), s);
        if (tab == GROUPS)
            for (int g = 0; g < 9; g++)
                setshut(reinterpret_cast<void*>(8 * (g + 1) + 1), s);
    }

    static void reveal(void* u)
    { // a unit was selected elsewhere: show its row
        Unit* x = find(u);
        if (!x)
            return;
        if (!wanted(*x))
            tab = ALL;
        if (tab != GROUPS)
            for (void* f = x->f; f; f = units::parent(f))
                setshut(key(f), false);
        rows();
        for (int i = 0; i < nrow; i++)
            if (row[i].it && row[i].it->u == x)
            {
                int y = i * LH;
                if (y < scroll + 4 || y > scroll + wellh - 24)
                    scroll = static_cast<float>(y - wellh / 2);
                break;
            }
    }

    static bool again; // this press is the second of a double-click

    static void act(int id, void* arg, bool shift, bool ctrl)
    {
        if (id == TAB)
        {
            tab = reinterpret_cast<int>(arg);
            scroll = shown = 0;
        }
        else if (id == EXPAND)
            fold(false);
        else if (id == COLLAPSE)
            fold(true);
        else if (id == SIGN)
            setshut(arg, !isshut(arg));
        else if (id == UP)
            scroll -= 48;
        else if (id == DOWN)
            scroll += 48;
        else if (id == CLOSE)
            hidden = true;
        else if (id == OPENKEY)
            hidden = false;
        else if (id == FORMROW)
        {
            static Unit* l[1200];
            int n = 0;
            for (int i = 0; i < nrow; i++)
                if (!(row[i].it && row[i].it->u) && row[i].key == arg)
                {
                    for (int k = 0; k < nunit; k++)
                        if (in(row[i], unit[k]))
                            l[n++] = unit + k;
                    if (row[i].it)
                    {
                        Unit* h = hqof(row[i].it->f);
                        for (int k = 1; k < n; k++)
                            if (l[k] == h)
                            {
                                l[k] = l[0];
                                l[0] = h;
                            }
                    }
                    break;
                }
            if (n)
            {
                if (ctrl)
                    look(l[0]->u);
                else
                    choose(l, n, shift);
            }
        } // headquarters first, so the panel shows it
        else if (id == UNITROW)
        {
            Unit* x = find(arg);
            if (!x)
                return;
            bool twice = again && clicked == arg && !shift && !ctrl;
            clicked = arg;
            if (ctrl)
                look(x->u);
            else if (twice)
            {
                static Unit* l[1200];
                int n = 0;
                l[n++] = x;
                for (int i = 0; i < nunit; i++)
                    if (unit[i].f == x->f && unit + i != x)
                        l[n++] = unit + i;
                choose(l, n, false);
            }
            else
                choose(&x, 1, shift);
        }
    }

    static void aim()
    {
        hot = 0;
        hotarg = nullptr;
        if (!visible || modal)
            return;
        for (int i = nhit; i--;)
        {
            Hit& h = hit[i];
            if (mx >= h.x && mx < h.x + h.w && my >= h.y && my < h.y + h.h)
            {
                hot = h.id;
                hotarg = h.arg;
                return;
            }
        }
    }

    static void(__fastcall* r_mouse)(BYTE*, int, int, int, int);

    static void leave(BYTE* in, int x, int y)
    {
        void*& last = *reinterpret_cast<void**>(units::exe + 0xabcb58);
        if (last && (reinterpret_cast<bool(__thiscall*)(void*, void*)>(units::exe + 0x301780))(in, last))
            (reinterpret_cast<void(__thiscall*)(void*, int, int, int, int)>(units::exe + 0x398fc0))(last, 1, x, y, 0);
        last = nullptr;
    }

    // gave: buttons (1 left, 2 right) whose press the game has seen. It must see the release too
    static void pass(BYTE* in, int edx, int m, int x, int y)
    {
        if (m == 2 || m == 3)
            gave |= 1;
        else if (m == 5)
            gave |= 2;
        else if (m == 4)
            gave &= ~1;
        else if (m == 6)
            gave &= ~2;
        r_mouse(in, edx, m, x, y);
    }

    static bool (*over_all)(int, int, int);
    static bool (*wheel)(const MSG*); // graphics.h: gets the mouse first

    static void __fastcall h_mouse(BYTE* in, int edx, int m, int x, int y)
    { // y from the bottom. m: 0 moved, 2 left down, 3 double-click, 4 left up, 5 right down, 6 right up
        int H = *reinterpret_cast<int*>(in + 4);
        if (over_all && !gave && !held && over_all(m, x, H - 1 - y))
        {
            mx = my = -1;
            hot = 0;
            leave(in, x, y);
            return;
        }
        mx = x;
        my = H - 1 - y;
        if (!visible || modal || in[0x25])
        {
            held = false;
            press = 0;
            hot = 0;
            pass(in, edx, m, x, y);
            return;
        }
        if (m == 2 || m == 3)
            gave &= ~1;
        else if (m == 5)
            gave &= ~2;
        if (gave && !held)
        {
            hot = 0;
            pass(in, edx, m, x, y);
            return;
        }
        bool theirs = *reinterpret_cast<void**>(units::exe + 0xabcb5c) != nullptr;
        if (held && m == 0 && !*reinterpret_cast<int*>(units::exe + 0xabcb44))
        {
            held = false;
            press = 0;
        }
        if (!held && (theirs || (m == 0 && !left && x >= *reinterpret_cast<int*>(in) - 1)))
        {
            hot = 0;
            pass(in, edx, m, x, y);
            return;
        } // the outermost column still scrolls the camera
        if (!held)
        {
            aim();
            if (!hot)
            {
                pass(in, edx, m, x, y);
                return;
            }
        }
        leave(in, x, y);
        bool shift = in[0x29] != 0, ctrl = in[0x2a] != 0;
        if (m == 2 || m == 3)
        {
            held = true;
            aim();
            again = m == 3;
            press = hot;
            pressarg = hotarg;
            repeat = GetTickCount() + 300;
            if (press == THUMB)
                dragy = my, drags = scroll;
            else if (press != CLOSE && press != OPENKEY)
                act(press, pressarg, shift, ctrl);
        }
        else if (m == 5)
        {
            held = true;
            press = 0;
        }
        else if (m == 4 || m == 6)
        {
            aim();
            if (held && (press == CLOSE || press == OPENKEY) && hot == press)
                act(press, nullptr, false, false);
            held = false;
            press = 0;
        }
        else if (press == THUMB)
            scroll = max(0.f, min(static_cast<float>(maxscroll), drags + (my - dragy) * dragper));
        else
            aim();
    }

    static LRESULT(__stdcall* r_dispatch)(const MSG*);

    static LRESULT __stdcall h_dispatch(const MSG* m)
    {
        if (wheel && wheel(m))
            return 0;
        if (m->message == WM_MOUSEWHEEL && visible && !modal && !hidden && hot)
        {
            scroll -= static_cast<float>(static_cast<short>(HIWORD(m->wParam))) / WHEEL_DELTA * 3 * LH;
            scroll = max(0.f, min(static_cast<float>(maxscroll), scroll));
            return 0;
        }
        return r_dispatch(m);
    }

    // when to show it: in a battle, and not under one of the game's own windows
    static bool seen(BYTE* v)
    {
        for (int i = 0; v && i < 12; i++, v = *reinterpret_cast<BYTE**>(v + 4))
            if (!v[0x1e])
                return false;
        return true;
    }

    static void where(int sw, int sh)
    {
        visible = modal = false;
        BYTE *w = units::world(), *in = *reinterpret_cast<BYTE**>(units::exe + 0xa73e24),
             *view = w ? *reinterpret_cast<BYTE**>(w + 0x20) : nullptr, *top = view,
             *root = in ? *reinterpret_cast<BYTE**>(in + 0x34) : nullptr;
        if (!view || !root || !seen(view))
            return;
        for (int i = 0; i < 12 && *reinterpret_cast<BYTE**>(top + 4) && *reinterpret_cast<BYTE**>(top + 4) != root; i++)
            top = *reinterpret_cast<BYTE**>(top + 4);
        bool found = false;
        int x0 = left ? 0 : static_cast<int>(sw - W * userscale), x1 = left ? static_cast<int>(W * userscale) : sw;
        for (BYTE **p = *reinterpret_cast<BYTE***>(root + 0x3c), **e = *reinterpret_cast<BYTE***>(root + 0x40); p < e; p++)
        {
            if (*p == top)
            {
                found = true;
                continue;
            }
            if (!found || !(*p)[0x1e])
                continue;
            auto* r = reinterpret_cast<short*>(*p + 0x10);
            modal = true;
            int y = sh - r[1] - r[3];
            if (r[0] < x1 && r[0] + r[2] > x0 && y < sh - 166 && y + r[3] > 30)
                return;
        }
        visible = found && units::at(w, 0x2c) && units::me() != 0xffffffff;
    }

    // leaves OpenGL exactly as it was
    struct GL
    {
#define G(r, n, ...) r(__stdcall* n)(__VA_ARGS__);
#define GLS                                                                                                                                \
    G(HGLRC, wglGetCurrentContext)                                                                                                         \
    G(void, glPushAttrib, GLbitfield)                                                                                                      \
    G(void, glPopAttrib)                                                                                                                   \
    G(void, glPushClientAttrib, GLbitfield) G(void, glPopClientAttrib) G(void, glMatrixMode, GLenum) G(void, glPushMatrix)                 \
        G(void, glPopMatrix) G(void, glLoadIdentity) G(void, glOrtho, double, double, double, double, double, double)                      \
            G(void, glViewport, int, int, int, int) G(void, glEnable, GLenum) G(void, glDisable, GLenum)                                   \
                G(void, glBlendFunc, GLenum, GLenum) G(void, glColorMask, BYTE, BYTE, BYTE, BYTE) G(void, glBindTexture, GLenum, GLuint)   \
                    G(void, glTexParameteri, GLenum, GLenum, int)                                                                          \
                        G(void, glTexImage2D, GLenum, int, int, int, int, int, GLenum, GLenum, const void*)                                \
                            G(void, glPixelStorei, GLenum, int) G(void, glGenTextures, int, GLuint*)                                       \
                                G(void, glVertexPointer, int, GLenum, int, const void*)                                                    \
                                    G(void, glTexCoordPointer, int, GLenum, int, const void*)                                              \
                                        G(void, glColorPointer, int, GLenum, int, const void*) G(void, glEnableClientState, GLenum)        \
                                            G(void, glDisableClientState, GLenum) G(void, glDrawArrays, GLenum, int, int)                  \
                                                G(void, glGetIntegerv, GLenum, int*) G(void, glPolygonMode, GLenum, GLenum)                \
                                                    G(void, glTexEnvi, GLenum, GLenum, int) G(void, glShadeModel, GLenum)
#define GLX                                                                                                                                \
    G(void, glUseProgram, GLuint)                                                                                                          \
    G(void, glActiveTexture, GLenum)                                                                                                       \
    G(void, glClientActiveTexture, GLenum)                                                                                                 \
    G(void, glBindBuffer, GLenum, GLuint) G(void, glBlendEquation, GLenum) G(void, glDisableVertexAttribArray, GLuint)
        GLS GLX
#undef G
    };

    static GL gl;
    static int glstate;

    static bool ready(HMODULE m, PROC(__stdcall* gpa)(LPCSTR))
    {
        if (glstate)
            return glstate > 0;
        glstate = -1;
        bool ok = true;
#define G(r, n, ...) ok &= (*reinterpret_cast<void**>(&gl.n) = reinterpret_cast<void*>(GetProcAddress(m, #n))) != nullptr;
        GLS
#undef G
#define G(r, n, ...) ok &= (*reinterpret_cast<void**>(&gl.n) = reinterpret_cast<void*>(gpa(#n))) != nullptr;
            GLX
#undef G
            if (ok) glstate = 1;
        return ok;
    }

    static void put(int sw, int sh)
    {
        HGLRC c = gl.wglGetCurrentContext();
        int prog = 0, ab = 0, ub = 0;
        gl.glGetIntegerv(0x8B8D, &prog);
        gl.glGetIntegerv(0x8894, &ab);
        gl.glGetIntegerv(0x88EF, &ub);
        gl.glPushAttrib(GL_ALL_ATTRIB_BITS);
        gl.glPushClientAttrib(0xffffffff);
        if (prog)
            gl.glUseProgram(0);
        if (ab)
            gl.glBindBuffer(0x8892, 0);
        if (ub)
            gl.glBindBuffer(0x88EC, 0);
        for (int i = 7; i >= 0; i--)
        {
            gl.glActiveTexture(0x84C0 + i);
            gl.glDisable(GL_TEXTURE_2D);
            gl.glDisable(0x806F);
            gl.glDisable(0x8513);
            for (U g = GL_TEXTURE_GEN_S; g <= GL_TEXTURE_GEN_Q; g++)
                gl.glDisable(g);
            gl.glClientActiveTexture(0x84C0 + i);
            gl.glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        }
        for (int i = 0; i < 16; i++)
            gl.glDisableVertexAttribArray(i);
        if (!atlas || atlasctx != c)
        {
            atlasctx = c;
            gl.glGenTextures(1, &atlas);
            gl.glBindTexture(GL_TEXTURE_2D, atlas);
            gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            gl.glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
            gl.glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
            GLenum f = userscale == static_cast<int>(userscale) ? GL_NEAREST : GL_LINEAR;
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
            gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, aw, ah, 0, GL_RGBA, GL_UNSIGNED_BYTE, reinterpret_cast<BYTE*>(fonts + nfont));
            for (int i = 0; i < nrun; i++)
                if (!runs[i].t)
                    runs[i].t = atlas;
        }
        for (GLenum e : {GL_LIGHTING, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_ALPHA_TEST, GL_FOG,
                         GL_COLOR_LOGIC_OP, GL_POLYGON_STIPPLE, 0x0BA1 /*normalize*/, 0x809D /*multisample*/})
            gl.glDisable(e);
        gl.glEnable(GL_BLEND);
        gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gl.glBlendEquation(0x8006);
        gl.glColorMask(1, 1, 1, 0);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glShadeModel(GL_FLAT);
        gl.glEnable(GL_TEXTURE_2D);
        gl.glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        gl.glViewport(0, 0, sw, sh);
        gl.glMatrixMode(GL_TEXTURE);
        gl.glPushMatrix();
        gl.glLoadIdentity();
        gl.glMatrixMode(GL_MODELVIEW);
        gl.glPushMatrix();
        gl.glLoadIdentity();
        gl.glMatrixMode(GL_PROJECTION);
        gl.glPushMatrix();
        gl.glLoadIdentity();
        gl.glOrtho(0, sw, sh, 0, -1, 1);
        for (GLenum e : {GL_NORMAL_ARRAY, GL_INDEX_ARRAY, GL_EDGE_FLAG_ARRAY, 0x8457, 0x845E})
            gl.glDisableClientState(e);
        gl.glEnableClientState(GL_VERTEX_ARRAY);
        gl.glEnableClientState(GL_COLOR_ARRAY);
        gl.glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        gl.glVertexPointer(2, GL_FLOAT, sizeof(V), &vs->x);
        gl.glTexCoordPointer(2, GL_FLOAT, sizeof(V), &vs->u);
        gl.glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(V), &vs->c);
        gl.glBindTexture(GL_TEXTURE_2D, atlas);
        for (GLenum e : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
            gl.glTexParameteri(GL_TEXTURE_2D, e, sc == static_cast<int>(sc) ? GL_NEAREST : GL_LINEAR);
        for (int i = 0, at = 0; i < nrun; at += runs[i++].n)
        {
            gl.glBindTexture(GL_TEXTURE_2D, app6::on ? app6::swap(runs[i].t) : runs[i].t);
            gl.glDrawArrays(GL_QUADS, at, runs[i].n);
        }
        gl.glPopMatrix();
        gl.glMatrixMode(GL_MODELVIEW);
        gl.glPopMatrix();
        gl.glMatrixMode(GL_TEXTURE);
        gl.glPopMatrix();
        gl.glPopClientAttrib();
        gl.glPopAttrib();
        if (ub)
            gl.glBindBuffer(0x88EC, ub);
        if (ab)
            gl.glBindBuffer(0x8892, ab);
        if (prog)
            gl.glUseProgram(prog);
    }

    static void show(HMODULE m, PROC(__stdcall* gpa)(LPCSTR))
    { // just before the picture is shown
        if (!on || !units::ok())
            return;
        if (!units::world())
        {
            visible = false;
            if (wasworld)
                forget(), wasworld = nullptr;
            return;
        }
        LARGE_INTEGER t[4], f;
        QueryPerformanceCounter(t);
        BYTE* in = *reinterpret_cast<BYTE**>(units::exe + 0xa73e24);
        int sw = *reinterpret_cast<int*>(in), sh = *reinterpret_cast<int*>(in + 4);
        where(sw, sh);
        if (!visible || !ready(m, gpa))
            return;
        refresh();
        void* s = units::selected();
        if (s != lastsel)
        {
            lastsel = s;
            if (s && !hidden)
                reveal(s);
        }
        QueryPerformanceCounter(t + 1);
        if (held && (press == UP || press == DOWN))
            for (int n = 0; n < 8 && static_cast<int>(GetTickCount() - repeat) > 0; n++)
            {
                repeat += 70;
                act(press, nullptr, false, false);
            } // same speed at any frame rate
        aim_map(sh);
        draw(sw, sh);
        if (!held)
            aim();
        QueryPerformanceCounter(t + 2);
        if (visible)
            put(sw, sh);
        QueryPerformanceCounter(t + 3);
        QueryPerformanceFrequency(&f);
        for (int i = 0; i < 4; i++)
            cost[i] = cost[i] * .98 + .02 * (i < 3 ? t[i + 1].QuadPart - t[i].QuadPart : t[3].QuadPart - t[0].QuadPart) * 1e3 / f.QuadPart;
    }

    static bool install(const char* dat, bool atleft, float size)
    { // between frames
        if (on || !units::ok())
            return on;
        for (auto& c : CODE)
            if (memcmp(units::exe + c.rva, c.b, c.n))
                return false;
        if (!load(dat))
            return false;
        left = atleft;
        userscale = size >= .75f && size <= 3 ? size : 1;
        BYTE* p = units::exe + 0x3017f0;
        BYTE* t = static_cast<BYTE*>(VirtualAlloc(nullptr, 64, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        if (!t)
            return false;
        memcpy(t, p, 5);
        t[5] = 0xE9;
        *reinterpret_cast<U*>(t + 6) = reinterpret_cast<U>(p + 5) - reinterpret_cast<U>(t + 10);
        r_mouse = reinterpret_cast<void(__fastcall*)(BYTE*, int, int, int, int)>(t); // push ecx / push ebx / mov ebx,ecx / push esi
        DWORD o;
        if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &o))
            return false;
        *p = 0xE9;
        *reinterpret_cast<U*>(p + 1) = reinterpret_cast<U>(h_mouse) - reinterpret_cast<U>(p) - 5;
        VirtualProtect(p, 5, o, &o);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
        return on = true;
    }
}
