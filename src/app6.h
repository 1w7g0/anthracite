// APP-6E symbols for the game's unit icons: we bind our texture when the game binds an icon. Drawing thread only.
// A unit's names pick its symbol (tools/app6_units.txt); for enemies only where the game shows their exact type.
// Blue and red in the file names are fixed sides, so who is the enemy depends on the player's side.
#pragma once
#include <GL/gl.h>
#include <stdio.h>
#include <stdlib.h>
#include "units.h"

namespace app6
{
    using U = unsigned;

    enum
    {
        SIZE = 128,
        MARK_LIGHT = 60, // how much lighter than the frame size marks and staffs are, per cent
        BYTES = 43690, // one symbol: all sizes from 128 to 1 pixels square, 2 bytes a pixel
        MOST = 1 << 18 // texture numbers we follow
    };

    struct Pic
    {
        char n[40];
        WORD sym[2]; // as a friend, as an enemy
        BYTE c[4];
    };

    // what: 'v' the vehicle's name begins with one of the words, 't' the team's type contains one,
    // 'h' the type of the formation it leads contains one. seen: also for enemies
    struct Rule
    {
        BYTE what, seen;
        WORD sym[2], pad;
        U types[2];
        char text[120];
    };

    static Pic* pics;
    static Rule* rules;
    // kind: icon type of each picture. sizeable: symbols that take a size mark
    static const BYTE *art, *kind, *sizeable;
    static U npic, nsym, nrule;

    // a unit's names, lower case. exact: an enemy whose true type the game shows
    struct Facts
    {
        bool own, exact, hq;
        char name[72], vehicle[64], team[64], form[96];
    };

    // facts: set by the unit list
    static bool (*facts)(void* c, Facts& f);
    static char ini[MAX_PATH];
    static bool on, used; // used: something was swapped in this frame
    static volatile LONG dirty; // the picture list must be read again
    static U seensize, scans, made;
    static WORD of[MOST]; // which picture a texture of the game holds, + 1

    static bool load(const char* path)
    {
        FILE* f = fopen(path, "rb");
        if (!f)
            return false;
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        rewind(f);
        BYTE* data = size > 16 ? static_cast<BYTE*>(malloc(size)) : nullptr;
        bool ok = data && fread(data, 1, size, f) == static_cast<size_t>(size) && !memcmp(data, "CMA60003", 8);
        fclose(f);

        if (ok)
        {
            U syms = *reinterpret_cast<U*>(data + 8), npics = *reinterpret_cast<U*>(data + 12), nrules = *reinterpret_cast<U*>(data + 16),
              marks = *reinterpret_cast<U*>(data + 20);
            Pic* pic = reinterpret_cast<Pic*>(data + 24);
            ok = syms && syms < 4096 && npics && npics <= 1024 && nrules <= 1024 && marks == 14 &&
                 static_cast<U>(size) == 24 + npics * sizeof(Pic) + nrules * sizeof(Rule) + npics + syms + (syms + marks) * BYTES;
            Rule* rule = reinterpret_cast<Rule*>(pic + npics);
            BYTE* types = reinterpret_cast<BYTE*>(rule + nrules);
            for (U i = 0; ok && i < npics; i++)
                ok = !pic[i].n[39] && pic[i].sym[0] < syms && pic[i].sym[1] < syms && types[i] < 64 &&
                     (!i || strcmp(pic[i - 1].n, pic[i].n) < 0);
            for (U i = 0; ok && i < nrules; i++)
                ok = !rule[i].text[119] && rule[i].sym[0] < syms && rule[i].sym[1] < syms;
            if (ok)
            {
                nsym = syms;
                npic = npics;
                nrule = nrules;
                rules = rule;
                kind = types;
                sizeable = types + npics;
                art = sizeable + syms;
                pics = pic;
                return true;
            }
        }
        free(data);
        return false;
    }

    struct GL
    {
#define A6GL                                                                                                                               \
    G(void, glBindTexture, GLenum, GLuint)                                                                                                 \
    G(void, glGetFloatv, GLenum, float*)                                                                                                   \
    G(void, glGenTextures, int, GLuint*)                                                                                                   \
    G(void, glGetIntegerv, GLenum, int*) G(void, glPixelStorei, GLenum, int) G(void, glPopClientAttrib)                                    \
        G(void, glPushClientAttrib, GLbitfield) G(void, glTexImage2D, GLenum, int, int, int, int, int, GLenum, GLenum, const void*)        \
            G(void, glTexParameteri, GLenum, GLenum, int)
#define G(r, n, ...) r(__stdcall* n)(__VA_ARGS__);
        A6GL
#undef G
    };

    static GL gl;
    static int glstate;

    // m: the Windows opengl32.dll, or Coke when it is chained
    static bool ready(HMODULE m)
    {
        if (glstate)
            return glstate > 0;
        bool ok = true;
#define G(r, n, ...) ok &= (*reinterpret_cast<void**>(&gl.n) = reinterpret_cast<void*>(GetProcAddress(m, #n))) != nullptr;
        A6GL
#undef G
            glstate = ok ? 1 : -1;
        return ok;
    }

    // the game's list of pictures: a std::map from the name without .bmp to the texture number
    struct Node
    {
        Node *l, *p, *r;
        BYTE color, nil;

        union
        {
            char in[16];
            char* s;
        };

        U len, cap;
        GLuint id;
    };

    struct Store
    {
        Node* head;
        U size;
    };

    static Store* store()
    {
        BYTE* g = units::input();
        return g ? reinterpret_cast<Store*>(g + 0x54 + 0x74) : nullptr;
    }

    // key: "icon usa blue tank 1", maybe followed by a season or the like in brackets
    static void matchname(Node* n, const char* key)
    {
        if (n->id >= MOST || of[n->id])
            return;
        char name[40];
        U i = 0;
        for (key += 5; key[i] && i < 39 && !(key[i] == ' ' && key[i + 1] == '['); i++)
            name[i] = static_cast<char>(tolower(static_cast<BYTE>(key[i])));
        name[i] = 0;
        for (int lo = 0, hi = static_cast<int>(npic) - 1; lo <= hi;)
        {
            int mid = (lo + hi) / 2, cmp = strcmp(name, pics[mid].n);
            if (!cmp)
            {
                of[n->id] = static_cast<WORD>(mid + 1);
                return;
            }
            if (cmp < 0)
                hi = mid - 1;
            else
                lo = mid + 1;
        }
    }

    // sorted by name, so only the part with the icons is visited
    static void walk(Node* n, int depth)
    {
        if (!n || n->nil || depth > 60)
            return;
        const char* key = n->cap > 15 ? n->s : n->in;
        int cmp = strncmp(key, "icon ", 5);
        if (cmp >= 0)
            walk(n->l, depth + 1);
        if (!cmp)
            matchname(n, key);
        if (cmp <= 0)
            walk(n->r, depth + 1);
    }

    static void scan()
    {
        Store* s = store();
        if (!s || !s->head)
            return;
        dirty = 0;
        seensize = s->size;
        scans++;
        walk(s->head->p, 0);
    }

    // a unit and its symbol
    struct Unit
    {
        void* c;
        DWORD at; // when its names were read
        U used; // tick when last drawn
        bool ready;
        int pic;
        WORD sym;
        BYTE mark;
        Facts f;
    };

    static Unit unit[1024];
    static int nunit;
    static U tick;
    static void* drawing; // the unit whose icon the game is drawing now
    static void* lastworld;

    // a texture of ours. src: the game's texture it last stood in for
    struct Made
    {
        WORD pic, sym;
        BYTE foe, mark;
        GLuint tex, src;
    };

    static Made made_[4096];
    static U nmade;

    enum
    {
        TOKEN = 0x40000000
    };

    // does t contain, or begin with, one of the words "a;b;c"
    static bool fits(const char* words, const char* t, bool begins)
    {
        if (!*t)
            return false;
        for (const char* w = words; *w;)
        {
            const char* end = strchr(w, ';');
            size_t n = end ? end - w : strlen(w);
            if (begins)
            {
                if (!strncmp(t, w, n))
                    return true;
            }
            else
                for (const char* p = t; *p; p++)
                    if (!strncmp(p, w, n))
                        return true;
            if (!end)
                break;
            w = end + 1;
        }
        return false;
    }

    // 1 team, 2 squad, 3 section, 4 platoon, 5 company, 6 battalion; a single vehicle has none
    static int size(const Facts& f)
    {
        auto has = [&](const char* w)
        {
            return strstr(f.name, w) != nullptr;
        };
        if (f.hq)
            return has("platoon")                                                                   ? 4
                   : has("section")                                                                 ? 3
                   : has("company") || has("battery") || has("troop") || has("squadron")            ? 5
                   : has("battalion") || has("regiment") || has("task force") || has("battlegroup") ? 6
                                                                                                    : 0;
        return f.vehicle[0] ? 0 : has("team") ? 1 : has("squad") ? 2 : has("section") ? 3 : has("detachment") ? 1 : 0;
    }

    static void choose(Unit& x, int pic, int foe)
    {
        const Facts& f = x.f;
        x.pic = pic;
        x.sym = pics[pic].sym[foe];
        x.mark = 0;
        U type = kind[pic];
        if (strstr(pics[pic].n, "fow_") || strstr(pics[pic].n, " contact "))
            return; // unidentified: keep the plain symbol
        for (U i = 0; i < nrule; i++)
        {
            const Rule& r = rules[i];
            if (!f.own && !(r.seen && f.exact))
                continue;
            if ((r.types[0] | r.types[1]) && !(r.types[type / 32] >> type % 32 & 1))
                continue;
            if (r.what == 'v'   ? fits(r.text, f.vehicle, true)
                : r.what == 'h' ? f.hq && !f.vehicle[0] && fits(r.text, f.form, false)
                                : !f.hq && !f.vehicle[0] && fits(r.text, f.team, false))
            {
                x.sym = r.sym[foe];
                break;
            }
        }
        if (f.own && sizeable[x.sym])
            x.mark = static_cast<BYTE>(size(f) * 2 + f.hq);
    }

    // null until learn() has read its names
    static Unit* getunit(void* c)
    {
        if (!c || !facts)
            return nullptr;
        for (int i = 0; i < nunit; i++)
            if (unit[i].c == c)
            {
                unit[i].used = tick;
                return unit[i].ready ? unit + i : nullptr;
            }
        if (nunit < 1024)
        {
            Unit& x = unit[nunit++];
            memset(&x, 0, sizeof x);
            x.c = c;
            x.used = tick;
            x.pic = -1;
        }
        return nullptr;
    }

    // Reads the names of units drawn in the last picture, as those surely still exist.
    // Known ones again every 2 s, a few per picture: ranks and crews change
    static void learn()
    {
        void* world = units::world();
        if (world != lastworld)
        {
            lastworld = world;
            nunit = 0;
        }
        DWORD now = GetTickCount();
        int todo = 6;
        for (int i = 0; i < nunit; i++)
        {
            Unit& x = unit[i];
            if (tick - x.used > 600)
            {
                x = unit[--nunit];
                i--;
                continue;
            }
            if (x.used != tick || (x.ready && (now - x.at < 2000 || todo <= 0)))
                continue;
            if (x.ready)
                todo--;
            memset(&x.f, 0, sizeof x.f);
            facts(x.c, x.f);
            x.ready = true;
            x.at = now;
            x.pic = -1;
        }
        tick++;
    }

    static U findmade(int pic, int foe, U sym, U mark, GLuint src)
    {
        for (U i = 0; i < nmade; i++)
        {
            Made& m = made_[i];
            if (m.pic == pic && m.sym == sym && m.mark == mark)
            {
                m.src = src;
                return i;
            }
        }
        if (nmade == 4096)
            return ~0u;
        Made& m = made_[nmade];
        m.pic = static_cast<WORD>(pic);
        m.sym = static_cast<WORD>(sym);
        m.foe = static_cast<BYTE>(foe);
        m.mark = static_cast<BYTE>(mark);
        m.tex = 0;
        m.src = src;
        return nmade++;
    }

    static GLuint maketexture(const Made& d)
    {
        const Pic& p = pics[d.pic];
        int was = 0, unpackbuf = 0;
        gl.glGetIntegerv(0x88EF /*GL_PIXEL_UNPACK_BUFFER_BINDING*/, &unpackbuf);
        if (unpackbuf)
            return 0;
        GLuint texture = 0;
        gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
        gl.glGenTextures(1, &texture);
        if (!texture)
            return 0;
        gl.glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        for (GLenum e : {GL_UNPACK_SWAP_BYTES, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS})
            gl.glPixelStorei(e, 0);
        gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        gl.glBindTexture(GL_TEXTURE_2D, texture);
        // every size is drawn for itself, so do not mix two; the bias picks the one about twice as fine as the screen
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        gl.glTexParameteri(GL_TEXTURE_2D, 0x8501 /*GL_TEXTURE_LOD_BIAS*/, -1);
        const BYTE *from = art + d.sym * BYTES, *mark = d.mark ? art + (nsym + d.mark) * BYTES : nullptr;
        static BYTE px[SIZE * SIZE * 4];
        for (int l = 0, n = SIZE; n; l++, n /= 2)
        {
            for (int i = 0; i < n * n; i++, from += 2)
            {
                int alpha = from[0], black = from[1], white = 0;
                if (mark)
                {
                    white = (255 - mark[1]) * mark[0] / 255 * MARK_LIGHT / 100;
                    black = (black * (255 - mark[0]) + mark[1] * mark[0]) / 255;
                    alpha = max(alpha, static_cast<int>(mark[0]));
                    mark += 2;
                }
                for (int c = 0; c < 3; c++)
                    px[i * 4 + c] = static_cast<BYTE>((p.c[c] + (255 - p.c[c]) * white / 255) * (255 - black) / 255);
                px[i * 4 + 3] = static_cast<BYTE>(alpha);
            }
            gl.glTexImage2D(GL_TEXTURE_2D, l, GL_RGBA8, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        }
        gl.glBindTexture(GL_TEXTURE_2D, was);
        gl.glPopClientAttrib();
        made++;
        return texture;
    }

    // names are like "red hq 1", "usa blue tank 2". Without a battle blue is the friend
    static bool foe(const Pic& p)
    {
        BYTE* g = units::game();
        U me = g ? units::at(g, 0x428) : 0;
        bool red = !strncmp(p.n, "red ", 4) || strstr(p.n, " red ");
        return red != (me == 1);
    }

    static GLuint tex(U i, GLuint id)
    {
        if (i >= nmade)
            return id;
        Made& m = made_[i];
        if (!m.tex)
            m.tex = maketexture(m);
        if (m.tex)
            used = true;
        return m.tex ? m.tex : id;
    }

    // for the unit list: a number that swap() turns into this unit's symbol
    static GLuint token(GLuint id, void* c)
    {
        if (!on || !id || id >= MOST || !of[id])
            return id;
        Unit* x = getunit(c);
        if (!x)
            return id;
        int i = of[id] - 1, f = foe(pics[i]);
        if (x->pic != i)
            choose(*x, i, f);
        U n = findmade(i, f, x->sym, 0, id); // no size mark: the list is too small for it
        return n < nmade ? TOKEN | n : id;
    }

    // the texture to bind instead of this one
    static GLuint swap(GLuint id)
    {
        if (id & TOKEN)
        {
            U n = id & ~TOKEN;
            return n < nmade ? glstate > 0 ? tex(n, made_[n].src) : made_[n].src : 0;
        }
        if (!on || glstate <= 0 || !id || id >= MOST)
            return id;
        // maybe loaded a moment ago; look at most four times per 100 ms
        if (!of[id])
        {
            static U tries, at;
            Store* s = store();
            if (!s || s->size == seensize)
                return id;
            DWORD t = GetTickCount();
            if (t - at > 100)
                at = t, tries = 0;
            if (tries++ > 3)
                return id;
            scan();
            if (!of[id])
                return id;
        }
        int i = of[id] - 1, f = foe(pics[i]);
        U sym = pics[i].sym[f], mark = 0;
        if (drawing)
            if (Unit* x = getunit(drawing))
            {
                if (x->pic != i)
                    choose(*x, i, f);
                sym = x->sym;
                mark = x->mark;
            }
        return tex(findmade(i, f, sym, mark, id), id);
    }

    // The game is about to change or read the bound texture: bind its own again. True if the binding was changed
    static bool real()
    {
        int bound = 0;
        gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        for (U i = 0; i < nmade; i++)
        {
            Made& m = made_[i];
            if (!m.tex || m.tex != static_cast<GLuint>(bound))
                continue;
            if (m.src < MOST && of[m.src] == m.pic + 1)
            {
                gl.glBindTexture(GL_TEXTURE_2D, m.src);
                return true;
            }
            for (U k = 1; k < MOST; k++)
                if (of[k] == m.pic + 1)
                {
                    gl.glBindTexture(GL_TEXTURE_2D, k);
                    return true;
                }
            return false;
        }
        return false;
    }

    // textures deleted: their numbers may come back for other pictures
    static void lost(int n, const GLuint* t)
    {
        if (t)
            for (int i = 0; i < n; i++)
                if (t[i] < MOST)
                    of[t[i]] = 0;
        dirty = 1;
    }

    static void newcontext()
    {
        for (U i = 0; i < nmade; i++)
            made_[i].tex = 0;
        memset(of, 0, sizeof of);
        dirty = 1;
    }

    // where the icon of one of the player's units is in this picture, in window pixels from the lower left corner
    struct Spot
    {
        void* unit;
        float x0, y0, x1, y1;
        float in[4]; // the symbol inside the square: left, bottom, right, top, 0 to 1
    };

    static Spot spot[1024];
    static int nspot;
    static bool camera_known;
    static float viewproj[16];
    static int port[4];

    static void frame(HMODULE m)
    {
        nspot = 0;
        camera_known = false;
        used = false;
        if (!ready(m) || !on)
            return;
        if (facts)
            learn();
        Store* s = store();
        if (s && (dirty || s->size != seensize))
            scan();
    }

    // keep: also for the next start. False without the symbol file or with another game version
    static bool set(bool v, bool keep = false)
    {
        if (v && !pics)
            return false;
        on = v;
        dirty = 1;
        if (keep && *ini)
            WritePrivateProfileStringA("ui", "app6", v ? "1" : "0", ini);
        return true;
    }

    // the part of the square that the unit's symbol fills. Pictures start with their bottom row
    static void inside(void* c, float* box)
    {
        box[0] = box[1] = 0;
        box[2] = box[3] = 1;
        Unit* x = on ? getunit(c) : nullptr;
        if (!x || x->pic < 0)
            return;
        static float cache[1024][4];
        U s = x->sym;
        if (s >= 1024 || s >= nsym)
            return;
        float* known = cache[s];
        if (!known[2])
        {
            int left = SIZE, right = -1, bottom = SIZE, top = -1;
            const BYTE* px = art + s * BYTES;
            for (int y = 0; y < SIZE; y++)
                for (int i = 0; i < SIZE; i++, px += 2)
                    if (px[0] > 127)
                        left = min(left, i), right = max(right, i), bottom = min(bottom, y), top = max(top, y);
            if (right < 0)
                left = bottom = 0, right = top = SIZE - 1;
            known[0] = static_cast<float>(left) / SIZE;
            known[1] = static_cast<float>(bottom) / SIZE;
            known[2] = (right + 1.f) / SIZE;
            known[3] = (top + 1.f) / SIZE;
        }
        memcpy(box, known, 16);
    }

    // the icon is a square standing in the world: project its corners with the game's camera
    static void note(BYTE* self, void* c)
    {
        if (glstate <= 0 || !c || nspot == 1024 || !units::game() || units::at(c, 4) != units::me())
            return;
        U type = units::at(c, 0x18);
        void* u = type == 0   ? static_cast<BYTE*>(c) - 0xbc
                  : type == 1 ? reinterpret_cast<void*>(units::at(static_cast<BYTE*>(c) - 0x54, 0x110))
                              : nullptr;
        if (!u)
            return;
        if (!camera_known)
        {
            float m[16], p[16];
            gl.glGetFloatv(GL_MODELVIEW_MATRIX, m);
            gl.glGetFloatv(GL_PROJECTION_MATRIX, p);
            gl.glGetIntegerv(GL_VIEWPORT, port);
            for (int i = 0; i < 16; i++)
            {
                viewproj[i] = 0;
                for (int j = 0; j < 4; j++)
                    viewproj[i] += p[i % 4 + j * 4] * m[i / 4 * 4 + j];
            }
            camera_known = true;
        }

        struct P
        {
            void* vt;
            float x, y, z;
        } p[5] = {};

        for (P& q : p)
            q.vt = units::exe + 0x82127c;
        (reinterpret_cast<void(__thiscall*)(void*, P*, P*, P*, P*, P*)>(units::exe + 0x122950))(self, p, p + 1, p + 2, p + 3, p + 4);
        Spot s = {u, 1e9f, 1e9f, -1e9f, -1e9f};
        for (int i = 1; i < 5; i++)
        {
            P& q = p[i];
            float v[4];
            for (int j = 0; j < 4; j++)
                v[j] = viewproj[j] * q.x + viewproj[4 + j] * q.y + viewproj[8 + j] * q.z + viewproj[12 + j];
            if (v[3] < 1e-3f)
                return;
            float x = port[0] + (v[0] / v[3] + 1) * .5f * port[2], y = port[1] + (v[1] / v[3] + 1) * .5f * port[3];
            s.x0 = min(s.x0, x);
            s.x1 = max(s.x1, x);
            s.y0 = min(s.y0, y);
            s.y1 = max(s.y1, y);
        }
        if (s.x1 > port[0] && s.x0 < port[0] + port[2] && s.y1 > port[1] && s.y0 < port[1] + port[3])
        {
            inside(c, s.in);
            spot[nspot++] = s;
        }
    }

    // the game draws one unit's icon
    using Draw = void(__fastcall*)(BYTE*, void*, float);
    static Draw r_draw;

    static void __fastcall h_draw(BYTE* self, void* z, float a)
    {
        drawing = *reinterpret_cast<void**>(self + 0x100);
        note(self, drawing);
        r_draw(self, z, a);
        drawing = nullptr;
    }

    // 0x8370b0 is a slot in the vtable of the icon class; +0x100 in an icon is its unit
    static bool hook()
    {
        U* slot = reinterpret_cast<U*>(units::exe + 0x8370b0);
        U want = reinterpret_cast<U>(units::exe) + 0x122ce0;
        if (*slot != want || memcmp(units::exe + 0x122d64, "\xff\xb6\xac\x00\x00\x00", 6) ||
            memcmp(units::exe + 0x122e2b, "\xe8\x20\xfb\xff\xff", 5) ||
            memcmp(units::exe + 0x3a2a20, "\x8b\x89\x00\x01\x00\x00\x8b\x41\x18", 9))
            return false;
        DWORD protect;
        if (!VirtualProtect(slot, 4, PAGE_READWRITE, &protect))
            return false;
        r_draw = reinterpret_cast<Draw>(want);
        *slot = reinterpret_cast<U>(h_draw);
        VirtualProtect(slot, 4, protect, &protect);
        return true;
    }

    // between frames
    static bool install(const char* dat, const char* settings)
    {
        if (pics)
            return true;
        if (!units::ok())
            return false;
        strncpy(ini, settings, MAX_PATH - 1);

        // give a picture back: the map at +0x74, the texture number at +0x28
        static const struct
        {
            U rva, n;
            const char* bytes;
        } checks[] = {{0x2935a0, 37,
                       "\x83\xec\x08\x8a\x41\x02\x55\x56\x8d\x69\x74\x88\x44\x24\x0b\x57\x8b\x7d\x00\x8b\x37\x89\x74\x24\x10"
                       "\x3b\xf7\x74\x5f\x53\x8b\x5c\x24\x1c\x39\x5e\x28"},
                      // find a name: end mark +0xd, text +0x10; the store at +0x54; file name of an icon
                      {0x602cb, 18, "\x80\x7f\x0d\x00\x75\x38\x83\x7f\x24\x10\x8d\x57\x10\x72\x03\x8b\x57\x10"},
                      {0x211c01, 4, "\x8d\x49\x54\xe8"},
                      {0x23c880, 4, "\x83\xec\x18\xa1"}};

        for (auto& c : checks)
            if (memcmp(units::exe + c.rva, c.bytes, c.n))
                return false;
        if (!load(dat))
            return false;
        if (facts)
            hook();
        return true;
    }
}
