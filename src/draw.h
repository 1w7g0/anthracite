// Draws the ground with fewer OpenGL calls and skips calls that change nothing. Main thread only.
#pragma once
#include <emmintrin.h>
#include <stddef.h>

namespace decals
{
    struct Range;
}

namespace draw
{
    using U = unsigned;
    using U8 = unsigned long long;

    enum
    {
        TILES = 1, // near ground: tiles kept in a buffer instead of being rebuilt for every layer. Needs STATE
        QUADS = 2, // far ground: runs of display lists with one square each become one indexed draw
        UNIF = 4, // skip shader inputs that already have the value
        STATE = 16 // skip texture and on/off settings that are set already
    };

    // the bat:: side (batch.h): flush everything, draw what waits, forget the known state
    static void b_all(), b_waiting(), b_forget();
    static bool b_on();
    static bool b_cap(unsigned c, unsigned v), b_tex(unsigned unit, unsigned id), b_uni(int loc, int v);

    struct Stats
    {
        U tiles, builds, hashes, plain, truns, runs, quads, single, drop, sent, sdrop, ssent;
    };

    static Stats cn;
    static U live, frame = 1; // live: the parts that are on
    static BYTE* exe;
    static bool pend; // something is held back

    template <class T>
    static T* room(U n)
    {
        return static_cast<T*>(VirtualAlloc(nullptr, n * sizeof(T), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    }

    // TILES. A tile is a square grid of ground points, kept in one big buffer. Its triangles depend only on the
    // detail levels of it and its neighbours and are learnt once, by running the game's own tile code.
    struct Tile;

    struct Map
    {
        BYTE a[0xc];
        int stride;
        BYTE b[4];
        int nx, ny, border;
        BYTE c[4];
        U tile_count;
        BYTE d[0x68];
        Tile **tiles, **tile_list; // with a border around the map, and without
        BYTE f[4];
        float* height;
        int hstride;
        BYTE e[0x116e9c];
        signed char* normal;
        float* colour;
    };

    struct Tile
    {
        BYTE a[0x3c];
        int ix, iy, x, y, lod;
        Map* map;
        BYTE b[0x10];
        decals::Range* decals;
        bool visible;
    };

    static_assert(offsetof(Map, nx) == 0x14 && offsetof(Map, tiles) == 0x90 && offsetof(Map, height) == 0x9c &&
                      offsetof(Map, normal) == 0x116f40 && offsetof(Tile, lod) == 0x4c && offsetof(Tile, map) == 0x50 &&
                      offsetof(Map, tile_count) == 0x24 && offsetof(Tile, decals) == 0x64,
                  "layout");

    struct Entry
    {
        Tile* t;
        U key, frame, base;
        int cls;
        U checked; // ground_version when h was taken, 0: the ground has changed since
        __m128i h;
    };

    struct Point
    {
        float p[3], c[3], t[2];
        signed char n[4];
    };

    // the triangles of one kind of tile. n: ~0 not learnt, 0 cannot be used
    struct Shape
    {
        U off, n;
    };

    enum
    {
        NENTRY = 1 << 17, // squares of a map
        RECHECK = 64, // pictures after which a square is looked at again anyway
        NSHAPE = 1 << 16,
        NTILERUN = 1 << 16,
        MOSTPOINTS = 1 << 22,
        MOSTINDEX = 1 << 21
    };

    static Entry* entries;
    static Shape* shape;
    static U ground_version = 1, held, pointcap, *spare[5], nspare[5], lastempty; // spare: free places in the buffer, per detail level
    static GLuint tvbo, tibo, arraybuf;
    static unsigned short* tri;
    static U ntri, sent;
    static bool offgrid; // the game drew something that is not on the grid
    static bool recording; // the game's tile code runs to show us the triangles of learntile
    static Tile* learntile;
    static Point points[17 * 17];

    // the waiting tiles, as glMultiDrawElementsBaseVertex takes them
    struct Run
    {
        GLsizei* n;
        void** at;
        GLint* base;
        U count;
    };

    static Run runs[3]; // 0: as the game set it up, 1 and 2: see ground.h
    static U nrt, into; // into: the run that the next tile joins
    static bool refused; // a tile for runs 1 and 2 cannot be drawn from the buffer
    static void(__stdcall* p_MDE)(GLenum, const GLsizei*, GLenum, const void* const*, GLsizei, const GLint*);
    static void(__stdcall* p_Bind)(GLenum, GLuint);
    static void(__stdcall* p_Gen)(GLsizei, GLuint*);
    static void(__stdcall* p_Data)(GLenum, ptrdiff_t, const void*, GLenum);
    static void(__stdcall* p_Sub)(GLenum, ptrdiff_t, ptrdiff_t, const void*);
    static void(__stdcall* p_Client)(GLenum);
    static void(__stdcall* p_Multi)(GLenum, GLfloat, GLfloat);
    using TileCode = void(__thiscall*)(Tile*);
    using TileCode1 = void(__thiscall*)(Tile*, int);
    static void flush(), settle();
    static bool pointers();

    static __forceinline __m128i step(__m128i s, __m128i v)
    {
        s = _mm_xor_si128(s, v);
        return _mm_add_epi64(_mm_mul_epu32(s, _mm_set_epi32(0, 0x9E3779B1, 0, 0x85EBCA77)), _mm_shuffle_epi32(s, _MM_SHUFFLE(0, 3, 2, 1)));
    }

    // of every ground point this tile uses at its detail level
    static __m128i hash(const Tile* t)
    {
        const Map* map = t->map;
        int stride = 16 >> t->lod;
        __m128i h = _mm_set_epi32(t->x, t->y, t->lod, 0x51ed270b);
        cn.hashes++;
        for (int y = t->y; y <= t->y + 16; y += stride)
        {
            const float* heights = map->height + y * map->hstride + t->x;
            int i = (y * map->stride + t->x) * 3;
            const float* colours = map->colour + i;
            const BYTE* normals = reinterpret_cast<const BYTE*>(map->normal) + i;
            for (int x = 0; x <= 16; x += stride)
            {
                const float* colour = colours + x * 3;
                const BYTE* normal = normals + x * 3;
                __m128 a = _mm_loadl_pi(_mm_setzero_ps(), reinterpret_cast<const __m64*>(colour)),
                       b = _mm_unpacklo_ps(_mm_load_ss(colour + 2), _mm_load_ss(heights + x));
                h = step(step(h, _mm_castps_si128(_mm_movelh_ps(a, b))), _mm_cvtsi32_si128(normal[0] | normal[1] << 8 | normal[2] << 16));
            }
        }
        return step(step(h, _mm_setzero_si128()), _mm_setzero_si128());
    }

    // same sums as the game's code, or the ground would not match
    static void fillpoints(const Tile* t)
    {
        const Map* map = t->map;
        int stride = 16 >> t->lod;
        float texscale = *reinterpret_cast<float*>(exe + 0x837ad0);
        Point* out = points;
        for (int y = t->y; y <= t->y + 16; y += stride)
            for (int x = t->x; x <= t->x + 16; x += stride, out++)
            {
                int i = (y * map->stride + x) * 3;
                out->p[0] = static_cast<float>(x);
                out->p[1] = static_cast<float>(y);
                memcpy(&out->p[2], map->height + y * map->hstride + x, 4);
                memcpy(out->c, map->colour + i, 12);
                out->t[0] = static_cast<float>(x) * texscale;
                out->t[1] = static_cast<float>(y) * texscale;
                memcpy(out->n, map->normal + i, 3);
                out->n[3] = 0;
            }
    }

    // called instead of glDrawArrays while recording: notes the triangles
    static bool arrays(GLenum mode, GLint first, GLsizei n)
    {
        const float* pos = reinterpret_cast<float*>(exe + 0xa833a8);
        int stride = 16 >> learntile->lod, width = (1 << learntile->lod) + 1;
        unsigned short id[64];
        if (first || n > 64 || (mode != GL_TRIANGLE_STRIP && mode != GL_TRIANGLE_FAN))
        {
            offgrid = true;
            return true;
        }
        for (int i = 0; i < n; i++)
        {
            int x = static_cast<int>(pos[i * 3]) - learntile->x, y = static_cast<int>(pos[i * 3 + 1]) - learntile->y;
            if (x < 0 || y < 0 || x > 16 || y > 16 || x % stride || y % stride)
            {
                offgrid = true;
                return true;
            }
            id[i] = static_cast<unsigned short>(y / stride * width + x / stride);
        }
        for (int i = 0; i + 2 < n; i++)
        {
            int a = mode == GL_TRIANGLE_FAN ? 0 : i + (i & 1), b = mode == GL_TRIANGLE_FAN ? i + 1 : i + !(i & 1);
            if (ntri + 3 > MOSTINDEX)
            {
                offgrid = true;
                return true;
            }
            tri[ntri] = id[a];
            tri[ntri + 1] = id[b];
            tri[ntri + 2] = id[i + 2];
            ntri += 3;
        }
        return true;
    }

    static Map *seen, *shown; // the map drawn in this picture, and in the one before

    // average height of an 8 m square of the map last shown
    static float height(int i, int k)
    {
        float sum = 0;
        for (int y = k * 8; y <= k * 8 + 8; y++)
            for (int x = i * 8; x <= i * 8 + 8; x++)
                sum += shown->height[y * shown->hstride + x];
        return sum / 81;
    }

    static Entry* findentry(const Tile* t)
    {
        U i = t->iy * t->map->nx + t->ix;
        return i < NENTRY ? entries + i : nullptr;
    }

    // called when the game has reshaped the ground of a square, or made the square
    static void __cdecl ground_changed(const Tile* t)
    {
        Entry* e = entries && t->map ? findentry(t) : nullptr;
        if (e)
            e->checked = 0;
    }

    static void empty()
    {
        memset(entries, 0, NENTRY * sizeof(Entry));
        held = 0;
        memset(nspare, 0, sizeof nspare);
        lastempty = frame;
    }

    // finds room for the points of a tile with detail level l
    static bool place(Entry* e, int l)
    {
        if (e->cls == l + 1)
            return true;
        if (e->cls)
        {
            int old = e->cls - 1;
            if (nspare[old] < NENTRY)
                spare[old][nspare[old]++] = e->base;
            e->cls = 0;
        }
        U need = ((1 << l) + 1) * ((1 << l) + 1);
        if (nspare[l])
            e->base = spare[l][--nspare[l]];
        else
        {
            if (held + need > pointcap)
                return false;
            e->base = held;
            held += need;
        }
        e->cls = l + 1;
        return true;
    }

    template <class F>
    static void plain(F leaf)
    {
        cn.plain++;
        refused = into != 0;
        if (!refused)
            leaf();
    }

    static bool tiles_wait()
    {
        return live & TILES && !t_compiling && g_mode == GL_RENDER && mine();
    }

    // edges: called for the game's routine that fits the edges to the neighbours. leaf: runs that routine
    template <class F>
    static void tile(Tile* t, U edges, F leaf)
    {
        Map* map = seen = t->map;
        int lod = t->lod;
        U key = lod | edges << 15;
        cn.tiles++;
        if (lod < 0 || lod > 4 || !tiles_wait() || !pointers())
        {
            plain(leaf);
            return;
        }
        static const int dx[] = {-1, 1, 0, 0}, dy[] = {0, 0, -1, 1};
        const int skip[] = {t->ix == 0, t->ix == map->nx - 1, t->iy == 0, t->iy == map->ny - 1};
        // a neighbour with less detail changes the edge; the game's two routines treat the map border differently
        if (lod == 1 || edges)
            for (int s = 0; s < 4; s++)
            {
                int x = t->ix + dx[s], y = t->iy + dy[s];
                if (lod == 1 ? skip[s] : x < 0 || y < 0 || x >= map->nx || y >= map->ny)
                    continue;
                int other = map->tiles[(y + map->border) * (map->nx + 2 * map->border) + map->border + x]->lod;
                if (other < lod)
                    key |= (other + 1) << (3 + 3 * s);
            }
        Shape& sh = shape[key];
        if (sh.n == ~0u)
        {
            U was = ntri;
            offgrid = false;
            learntile = t;
            recording = true;
            leaf();
            recording = false;
            sh.off = was;
            sh.n = ntri - was;
            if (offgrid)
            {
                ntri = was;
                sh.n = 0;
            }
        }
        if (!sh.n)
        {
            plain(leaf);
            return;
        }
        Entry* e = findentry(t);
        if (!e)
        {
            plain(leaf);
            return;
        }
        if (e->t != t || e->key != key || e->frame != frame)
        {
            bool sure = e->t == t && e->key == key && e->cls == lod + 1 && e->checked == ground_version &&
                        (static_cast<U>(e - entries) ^ frame) % RECHECK;
            __m128i h = sure ? e->h : hash(t);
            if (e->t != t || e->cls != lod + 1 || _mm_movemask_epi8(_mm_cmpeq_epi32(h, e->h)) != 0xffff)
            {
                if (nrt)
                    flush(); // the waiting run may still use the old points
                e->t = t;
                // full: get a bigger buffer, or start again
                if (!place(e, lod))
                {
                    if (pointcap == MOSTPOINTS && frame - lastempty < 100)
                    {
                        e->key = ~0u;
                        e->frame = 0;
                        plain(leaf);
                        return;
                    }
                    if (pointcap < MOSTPOINTS)
                    {
                        pointcap = pointcap ? pointcap * 2 : MOSTPOINTS / 8;
                        if (!tvbo)
                            p_Gen(1, &tvbo);
                        p_Bind(0x8892, tvbo);
                        p_Data(0x8892, pointcap * sizeof(Point), nullptr, 0x88E4);
                        p_Bind(0x8892, arraybuf);
                    }
                    empty();
                    e->t = t;
                    place(e, lod);
                }
                fillpoints(t);
                p_Bind(0x8892, tvbo);
                p_Sub(0x8892, e->base * sizeof(Point), ((1 << lod) + 1) * ((1 << lod) + 1) * sizeof(Point), points);
                p_Bind(0x8892, arraybuf);
                e->h = h;
                cn.builds++;
            }
            e->key = key;
            e->frame = frame;
            if (!sure)
                e->checked = ground_version;
        }
        b_all();
        if (nrun || nrt == NTILERUN)
            flush();
        settle();
        Run& r = runs[into];
        r.n[r.count] = sh.n;
        r.at[r.count] = reinterpret_cast<void*>(sh.off * 2);
        r.base[r.count++] = e->base;
        nrt++;
        pend = true;
    }

    static TileCode r_tile0, r_tile1, r_tileedge;
    static TileCode1 r_tilen;

    static void __fastcall h_tile0(Tile* t)
    {
        tile(t, 0, [=] { r_tile0(t); });
    }

    static void __fastcall h_tile1(Tile* t)
    {
        tile(t, 0, [=] { r_tile1(t); });
    }

    static void __fastcall h_tileedge(Tile* t)
    {
        tile(t, 1, [=] { r_tileedge(t); });
    }

    static void __fastcall h_tilen(Tile* t, int, int a)
    {
        tile(t, 0, [=] { r_tilen(t, a); });
    }

    // QUADS. A list that holds just one four-cornered fan is also kept in a buffer.
    struct Vert
    {
        float p[3];
        signed char n[4];
        float t0[2], t1[2];
    };

    enum
    {
        NQ = 1 << 17,
        NL = 1 << 20,
        FEW = 8
    };

    static Vert* pool;
    static U* slot; // slot[list] = quad + 1
    static U nq, nfree, *freeq, dirtylo = ~0u, dirtyhi, cap;
    static Vert corner;
    static int have, ncorners; // have: 1 normal, 2 first texture coordinate, 4 second
    static bool good;
    static U newlist;
    static U *run, *idx, nrun;
    static GLuint vbo, ibo;

    static void lose(U l, U n)
    {
        if (slot)
            for (; n && l < NL; l++, n--)
                if (slot[l])
                {
                    freeq[nfree++] = slot[l] - 1;
                    slot[l] = 0;
                }
    }

    static void c_begin(GLenum m)
    {
        if (m != GL_TRIANGLE_FAN || ncorners)
            good = false;
    }

    static void c_normal(const GLbyte* n)
    {
        memcpy(corner.n, n, 3);
        have |= 1;
    }

    static void c_tex(float s, float t)
    {
        corner.t0[0] = s;
        corner.t0[1] = t;
        have |= 2;
    }

    static void c_multi(GLenum u, float s, float t)
    {
        if (u != 0x84c1)
        {
            good = false;
            return;
        }
        corner.t1[0] = s;
        corner.t1[1] = t;
        have |= 4;
    }

    static Vert made[4];

    static void c_vertex(float x, float y, float z)
    {
        if (have != 7 || ncorners > 3)
        {
            good = false;
            return;
        }
        corner.p[0] = x;
        corner.p[1] = y;
        corner.p[2] = z;
        made[ncorners++] = corner;
    }

    static GLenum listmode;
    static void s_reset();

    static void c_new(U l, GLenum m)
    {
        lose(l, 1);
        listmode = m;
        newlist = l;
        good = m == GL_COMPILE && slot && l < NL;
        have = ncorners = 0;
    }

    static void c_end()
    {
        if (listmode != GL_COMPILE)
            s_reset(); // GL_COMPILE_AND_EXECUTE: the list also ran
        if (!good || ncorners != 4)
            return;
        good = false;
        U q;
        if (nfree)
            q = freeq[--nfree];
        else if (nq < NQ)
            q = nq++;
        else
            return;
        memcpy(pool + q * 4, made, sizeof made);
        slot[newlist] = q + 1;
        if (q < dirtylo)
            dirtylo = q;
        if (q >= dirtyhi)
            dirtyhi = q + 1;
    }

    // glCallList: true if the list will be drawn as part of a run
    static bool call(U l)
    {
        if (l < NL && slot && slot[l] && live & QUADS && nrun < NQ && pointers())
        {
            b_all();
            if (nrt)
                flush();
            settle();
            run[nrun++] = l;
            pend = true;
            return true;
        }
        if (pend)
            flush();
        return false;
    }

    // UNIF
    struct Prog
    {
        U id;
        int v[64];
        U8 set;
    };

    static Prog prog[64];
    static U nprog;
    static Prog* curp;
    static bool noprog; // surely no shader in use

    static void u_use(U id)
    {
        curp = nullptr;
        noprog = !id;
        if (!id)
            return;
        for (U i = 0; i < nprog; i++)
            if (prog[i].id == id)
            {
                curp = prog + i;
                return;
            }
        if (nprog < 64)
        {
            curp = prog + nprog++;
            curp->id = id;
            curp->set = 0;
        }
    }

    static void u_reset()
    {
        for (U i = 0; i < nprog; i++)
            prog[i].set = 0;
    }

    // true: already has this value
    static bool u_same(int loc, int v)
    {
        // would only raise a GL error
        if (live & UNIF && (loc == -1 || noprog && b_on()))
        {
            cn.drop++;
            return true;
        }
        if (!curp || static_cast<U>(loc) >= 64)
            return false;
        if (b_uni(loc, v))
            return true;
        if (curp->set >> loc & 1 && curp->v[loc] == v)
        {
            cn.drop++;
            return (live & UNIF) != 0;
        }
        curp->set |= 1ull << loc;
        curp->v[loc] = v;
        cn.sent++;
        return false;
    }

    // STATE. A value is known only if set in this generation; what may change state behind our back starts a new one.
    // Texture unit and texture matrix are held back until needed: the game sets the same ones for every tile.
    // unit: the texture unit the game has chosen + 1; runit: the one OpenGL has; mode: matrix mode. 0: unknown
    static U gen = 1, unit, runit, mode;
    static volatile LONG stale;

    struct Known
    {
        U gen, v;
    };

    struct Mat
    {
        U n;

        struct
        {
            char op;
            float x, y, z;
        } o[4];
    };

    enum
    {
        UN = 16,
        RELIEFUNIT = 14 // the game's bump maps
    };

    static Known enabled[65536], unitenabled[UN][16], bound[UN], env[UN][64];
    static Mat curmat[UN], want;
    static U matgen[UN];
    static bool mpend;

    // only while nothing is held back
    static void s_reset()
    {
        b_forget();
        gen++;
        unit = runit = mode = 0;
    }

    static __forceinline bool same(Known& k, U v)
    {
        if (k.gen == gen && k.v == v)
        {
            cn.sdrop++;
            return true;
        }
        flush();
        k.gen = gen;
        k.v = v;
        cn.ssent++;
        return false;
    }

    static __forceinline bool ready()
    {
        if (!(live & STATE))
            return false;
        if (stale)
        {
            flush();
            stale = 0;
            s_reset();
        }
        return true;
    }

    static bool s_unit(U u)
    {
        if (!ready())
            return false;
        u -= 0x84c0 - 1;
        if (u - 1 >= UN || !unit)
        {
            flush();
            unit = runit = u - 1 < UN ? u : 0;
            return false;
        }
        if (unit != u)
        {
            settle();
            unit = u;
            pend = true;
        }
        cn.sdrop++;
        return true;
    }

    static bool s_en(GLenum cap, U on)
    {
        if (!ready() || cap > 0xffff)
            return false;
        if (b_on() && b_cap(cap, on))
            return true;
        int i = cap == 0xde0                   ? 0
                : cap == 0xde1                 ? 1
                : cap == 0x806f                ? 2
                : cap == 0x8513                ? 3
                : cap == 0x84f5                ? 4
                : cap >= 0xc60 && cap <= 0xc63 ? 5 + cap - 0xc60
                                               : -1;
        if (i < 0)
            return same(enabled[cap], on);
        return unit && same(unitenabled[unit - 1][i], on);
    }

    static void askunit(); // asks OpenGL which texture unit is active

    static bool s_bind(GLenum t, U id)
    {
        if (!ready() || t != GL_TEXTURE_2D)
            return false;
        if (!unit)
        {
            if (!b_on())
                return false;
            flush();
            askunit();
            if (!unit)
                return false;
        }
        if (b_on() && (unit == 1 || unit == RELIEFUNIT + 1))
            return b_tex(unit - 1, id);
        return same(bound[unit - 1], id);
    }

    static bool s_env(GLenum t, GLenum n, int v)
    {
        if (!ready() || t != GL_TEXTURE_ENV)
            return false;
        int i = n == GL_TEXTURE_ENV_MODE ? 0 : n >= 0x8570 && n < 0x8570 + 63 ? 1 + n - 0x8570 : -1;
        if (i < 0)
            return false;
        if (!unit)
        {
            flush();
            s_reset();
            return false;
        }
        return same(env[unit - 1][i], static_cast<U>(v));
    }

    static void s_mode(GLenum m)
    {
        mode = m;
    }

    // a texture matrix is about to change some other way
    static void s_mat()
    {
        if (mode == GL_TEXTURE && unit)
            matgen[unit - 1] = 0;
        else if (mode == GL_TEXTURE || !mode)
            for (U& g : matgen)
                g = 0;
    }

    // 'I' LoadIdentity, 'T' Translatef, 'S' Scalef. true: held back until the matrix is needed
    static bool s_mul(char op, float x, float y, float z)
    {
        if (!ready() || mode != GL_TEXTURE || !unit)
        {
            flush();
            s_mat();
            return false;
        }
        b_waiting();
        if (op == 'I')
        {
            want.n = 0;
            mpend = pend = true;
            return true;
        }
        if (!mpend || want.n == 4)
        {
            flush();
            s_mat();
            return false;
        }
        auto& o = want.o[want.n++];
        o.op = op;
        o.x = x;
        o.y = y;
        o.z = z;
        return true;
    }

    // is the wanted matrix already there, made by the very same steps
    static bool m_same()
    {
        Mat& cur = curmat[unit - 1];
        bool equal = matgen[unit - 1] == gen && cur.n == want.n;
        for (U i = 0; equal && i < cur.n; i++)
            equal = cur.o[i].op == want.o[i].op && !memcmp(&cur.o[i].x, &want.o[i].x, 12);
        if (equal)
        {
            cn.sdrop += 1 + cur.n;
            return true;
        }
        cur = want;
        matgen[unit - 1] = gen;
        cn.ssent += 1 + cur.n;
        return false;
    }

    // overwrites n bytes of the game's code
    static bool put(U rva, const void* bytes, U n)
    {
        DWORD old, dummy;
        if (!VirtualProtect(exe + rva, n, PAGE_EXECUTE_READWRITE, &old))
            return false;
        memcpy(exe + rva, bytes, n);
        VirtualProtect(exe + rva, n, old, &dummy);
        FlushInstructionCache(GetCurrentProcess(), exe + rva, n);
        return true;
    }

    static void *r_measure, *r_shade;

    static __declspec(naked) void h_measure()
    {
        __asm
        {
            // ecx: the square, xmm1: another argument
            push ecx
            sub esp, 4
            movss [esp], xmm1
            push ecx
            call ground_changed
            add esp, 4
            movss xmm1, [esp]
            add esp, 4
            pop ecx
            jmp [r_measure]
        }
    }

    static __declspec(naked) void h_shade()
    {
        __asm
        {
            inc dword ptr [ground_version]
            jmp [r_shade]
        }
    }

    // the four calls in the game's tile drawer, and those that change the ground: 0x31e750 measures a square
    // after its heights were changed, 0x325810 begins to shade all of it anew
    static struct
    {
        U at, to;
        void* mine;
    } site[] = {{0x3221e4, 0x31f940, static_cast<void*>(h_tile0)},    {0x3221f5, 0x31fc90, static_cast<void*>(h_tile1)},
                {0x3222b0, 0x3207f0, static_cast<void*>(h_tileedge)}, {0x3222bb, 0x320580, static_cast<void*>(h_tilen)},
                {0x31dd8a, 0x31e750, static_cast<void*>(h_measure)},  {0x325a55, 0x31e750, static_cast<void*>(h_measure)},
                {0x325ae3, 0x31e750, static_cast<void*>(h_measure)},  {0x3cf8b3, 0x325810, static_cast<void*>(h_shade)}};

    // the game visits every map square several times a picture, scattered in memory: prefetch them
    struct Walk
    {
        U at, n;
        BYTE old[18];
        void* mine;
    };

    static void* walk_next;

    static __declspec(naked) void prefetch_clear()
    {
        __asm
        {
            // edi: the map, ecx: the last square. for (; ecx >= 0; ecx--) squares[ecx]->0x68 = 0
            push edx
            mov edx, [edi + 94h]
        again: cmp ecx, 16
            jl near_end
            mov eax, [edx + ecx * 4 - 64]
            prefetchw [eax + 68h]
        near_end: mov eax, [edx + ecx * 4]
            mov byte ptr [eax + 68h], 0
            sub ecx, 1
            jns again
            pop edx
            ret
        }
    }

    static __declspec(naked) void prefetch_next()
    {
        __asm
        {
            // on the way to the function that was called; ebx: the map
            mov eax, [ebp - 0d8h]
            sub eax, 12
            js near_end
            push edx
            mov edx, [ebx + 94h]
            mov eax, [edx + eax * 4]
            prefetcht0 [eax + 68h]
            pop edx
        near_end: jmp [walk_next]
        }
    }

    // With good shadows the game draws a square of ground, then its shadow, switching some forty settings each time.
    // Here all shadows are drawn after the last square; squares never overlap, so the result is the same.
    enum
    {
        MOSTS = 4096
    };

    static BYTE* sh_tile[MOSTS];
    static U sh_n;
    static bool sh_go;
    static void *sh_caller1, *sh_caller2, *sh_game, *sh_cont, *sh_done, *sh_draw;

    static __declspec(naked) void sh_note()
    {
        __asm
        {
            // esi: the square. Only for calls from where all the ground is drawn
            mov eax, [esp + 8]
            cmp eax, [sh_caller1]
            je ours
            cmp eax, [sh_caller2]
            jne as_usual
        ours: mov eax, [sh_n]
            cmp eax, MOSTS
            jae as_usual
            mov eax, [sh_game]
            mov eax, [eax]
            cmp dword ptr [eax + 14ch], 2
            jne no_shadow
            mov eax, [sh_n]
            mov sh_tile[eax * 4], esi
            inc dword ptr [sh_n]
        no_shadow: jmp [sh_done]
        as_usual: mov eax, [sh_game]
            mov eax, [eax]
            jmp [sh_cont]
        }
    }

    // draws the shadows of all noted squares in place of one
    static void __cdecl sh_rest()
    {
        using Cap = void(__stdcall*)(U);
        (*reinterpret_cast<Cap*>(exe + 0x5d42f4))(GL_BLEND);
        for (U i = 0; i < sh_n; i++)
            (static_cast<void(__thiscall*)(BYTE*, U, U)>(sh_draw))(sh_tile[i], 0, 1);
        (*reinterpret_cast<Cap*>(exe + 0x5d42fc))(GL_BLEND);
    }

    static __declspec(naked) void sh_square()
    {
        __asm
            {
            cmp byte ptr [sh_go], 0
            jne all_of_them
            jmp [sh_draw]
        all_of_them: call sh_rest
            ret 8
            }
    }

    static __declspec(naked) void __fastcall sh_first(BYTE*)
    {
        __asm
        {
            // the second half of the game's function
            push ecx
            push esi
            mov esi, ecx
            mov eax, [sh_game]
            mov eax, [eax]
            jmp [sh_cont]
        }
    }

    static void __cdecl sh_all()
    {
        if (!sh_n)
            return;
        sh_go = true;
        sh_first(sh_tile[0]);
        sh_go = false;
        sh_n = 0;
    }

    static __declspec(naked) void sh_end()
    {
        __asm
        {
            // after the last square
            call sh_all
            mov ecx, [edi + 116f9ch]
            ret
        }
    }

    // bullet marks: the game sets up all lights again after each one; skipped while another mark follows
    static void *mk_loop, *r_mklight;

    // from: the return address of the call. True if the next item in the list is a mark that will be drawn
    static bool __cdecl mk_more(BYTE** item, void* from)
    {
        if (from != mk_loop)
            return false;
        item += 3;
        if (item == *reinterpret_cast<BYTE***>(exe + 0xa79bb4))
            return false;
        BYTE* o = *item;
        if ((*reinterpret_cast<void***>(o))[14] != exe + 0x2a20c0)
            return false;
        U kind = *reinterpret_cast<U*>(o + 0x140), curmat = *reinterpret_cast<U*>(*reinterpret_cast<BYTE**>(exe + 0xa73e24) + 0x10);
        return (kind == 2 || kind == *reinterpret_cast<U*>(*reinterpret_cast<BYTE**>(exe + 0xa7810c) + 0x428)) &&
               curmat >= *reinterpret_cast<U*>(o + 0x118) && curmat < *reinterpret_cast<U*>(o + 0x11c);
    }

    static __declspec(naked) void mk_light_on()
    {
        __asm
            {
            push ecx
            push dword ptr [esp + 1ch]
            push dword ptr [esp + 18h]
            call mk_more
            add esp, 8
            pop ecx
            test al, al
            jne not_yet
            jmp [r_mklight]
            not_yet: ret 12
            }
    }

    static Walk walk[] = {{0x325f73,
                           18,
                           {0x8b, 0x87, 0x94, 0, 0, 0, 0x8b, 0x04, 0x88, 0x83, 0xe9, 0x01, 0xc6, 0x40, 0x68, 0, 0x79, 0xee},
                           static_cast<void*>(prefetch_clear)},
                          {0x327051, 5, {0xe8, 0x6a, 0x86, 0xff, 0xff}, static_cast<void*>(prefetch_next)},
                          {0x31f728, 5, {0xa1}, static_cast<void*>(sh_note)},
                          {0x31f89a, 5, {0xe8, 0xe1, 0x28, 0, 0}, static_cast<void*>(sh_square)},
                          {0x326155, 6, {0x8b, 0x8f, 0x9c, 0x6f, 0x11, 0}, static_cast<void*>(sh_end)},
                          {0x2a2207, 5, {0xe8, 0x74, 0x0a, 0xf7, 0xff}, static_cast<void*>(mk_light_on)}};

    static void walks(bool on)
    {
        static bool installed;
        if (installed == on)
            return;
        walk_next = exe + 0x31f6c0;
        mk_loop = exe + 0x39a582;
        r_mklight = exe + 0x212c80;
        sh_caller1 = exe + 0x31d2f3;
        sh_caller2 = exe + 0x32614a;
        sh_game = exe + 0xa73e24;
        sh_cont = exe + 0x31f72d;
        sh_done = exe + 0x31f91d;
        sh_draw = exe + 0x322180;
        *reinterpret_cast<void**>(walk[2].old + 1) = sh_game;
        if (on)
            for (auto& w : walk)
                if (memcmp(exe + w.at, w.old, w.n))
                    return;
        for (auto& w : walk)
        {
            BYTE b[18];
            memset(b, 0x90, sizeof b);
            b[0] = w.mine == static_cast<void*>(sh_note) ? 0xe9 : 0xe8;
            *reinterpret_cast<U*>(b + 1) = reinterpret_cast<U>(w.mine) - reinterpret_cast<U>(exe + w.at + 5);
            put(w.at, on ? b : w.old, w.n);
        }
        installed = on;
    }

    static bool hooked;

    static bool hooks(bool on)
    {
        if (on == hooked)
            return true;
        for (auto& s : site)
        {
            BYTE* p = exe + s.at;
            U want = on ? reinterpret_cast<U>(exe + s.to) : reinterpret_cast<U>(s.mine);
            if (*p != 0xe8 || *reinterpret_cast<U*>(p + 1) + reinterpret_cast<U>(p) + 5 != want)
                return false;
        }
        for (auto& s : site)
        {
            U offset = (on ? reinterpret_cast<U>(s.mine) : reinterpret_cast<U>(exe + s.to)) - reinterpret_cast<U>(exe + s.at + 5);
            if (!put(s.at + 1, &offset, 4))
                return false;
        }
        walks(on);
        ground_version++; // changes may have been missed
        hooked = on;
        return true;
    }

    // true if exactly the parts in mask are now on
    static bool set(HMODULE h, U mask)
    {
        exe = reinterpret_cast<BYTE*>(h);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(exe + reinterpret_cast<IMAGE_DOS_HEADER*>(exe)->e_lfanew);
        if (mask & TILES)
            mask |= STATE;
        live = mask & (UNIF | STATE);
        s_reset();
        bool ok = nt->OptionalHeader.SizeOfImage == 0xb2b000;
        if (mask & TILES && ok)
        {
            if (!entries && (entries = reinterpret_cast<Entry*>(room<BYTE>(NENTRY * sizeof(Entry)))))
            {
                shape = room<Shape>(NSHAPE);
                tri = room<unsigned short>(MOSTINDEX);
                for (Run& r : runs)
                    r = {room<GLsizei>(NTILERUN), room<void*>(NTILERUN), room<GLint>(NTILERUN), 0};
                for (auto& p : spare)
                    p = room<U>(NENTRY);
                if (!shape || !tri || !runs[2].base || !spare[4])
                    return false;
                memset(shape, 0xff, NSHAPE * sizeof(Shape));
            }
            r_tile0 = reinterpret_cast<TileCode>(exe + 0x31f940);
            r_tile1 = reinterpret_cast<TileCode>(exe + 0x31fc90);
            r_tileedge = reinterpret_cast<TileCode>(exe + 0x3207f0);
            r_tilen = reinterpret_cast<TileCode1>(exe + 0x320580);
            r_measure = exe + 0x31e750;
            r_shade = exe + 0x325810;
            if (entries && runs[2].base && spare[4] && hooks(true))
                live |= TILES;
        }
        else if (hooked)
            hooks(false);
        if (mask & QUADS && slot)
            live |= QUADS;
        return live == mask;
    }

    // start keeping copies of one-square lists; needed before the game builds them
    static void watch()
    {
        pool = room<Vert>(NQ * 4);
        slot = room<U>(NL);
        freeq = room<U>(NQ);
        run = room<U>(NQ);
        idx = room<U>(NQ * 6);
        if (!pool || !freeq || !run || !idx)
            slot = nullptr;
    }

    static void next()
    {
        shown = seen;
        seen = nullptr;
        frame++;
        s_reset();
    }

    // our buffers went with the old one
    static void newcontext()
    {
        if (entries)
            empty();
        pointcap = tvbo = tibo = sent = nrt = arraybuf = 0;
        for (Run& r : runs)
            r.count = 0;
        u_reset();
        s_reset();
        mpend = false;
        curp = nullptr;
        vbo = ibo = cap = nrun = 0;
        pend = false;
    }
}
