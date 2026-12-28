// Draws solid things that stand still (walls, furniture, trees) together, sorted by their settings.
// State changes are noted until something needs them. A list called at the same place in two pictures is copied,
// already transformed, into one big buffer. See-through things (half faded trees) come last, in the game's order.
#pragma once

namespace bat
{
    using draw::U;
    using draw::U8;

    // the settings we keep track of
    enum
    {
        TEX,
        ALPHA,
        CULL,
        FACE,
        POFF, // polygon offset on or off
        BLEND,
        SHIN,
        PF, // polygon offset: factor, units
        PU,
        RELIEF, // the bump map, texture unit draw::RELIEFUNIT
        COL, // colour, 4 floats
        UNI = COL + 4, // shader inputs
        NU = 12,
        NKEY = UNI + NU, // those before it are part of a State
        NRM = NKEY, // normal, 3 floats
        NF = NRM + 3
    };

    static bool on;
    static U want[NF], real[NF]; // what the game wants, what OpenGL has
    static U wantknown, realknown, late; // one bit each: known in want, known in real, not passed on yet
    // for still.h: settings the game made since it was cleared, changes to them, times that states or places were thrown away
    static U touched, changes = 1, epoch = 1;
    static_assert(NF <= 32, "one bit each");

    static struct
    {
        U items, draws, walls, lists, soft, through, flushes, bakes, resets, holds, breaks;
    } cn;

    // matrix calls not passed on yet
    struct Op
    {
        bool push;
        float m[16];
    };

    static Op ops[64];
    static int nops;
    static int level, pushes; // depth of the matrix stack: the game's, OpenGL's
    static float base[16]; // the matrix that was set when we started to hold back
    static bool baseknown, moved[33]; // moved[depth]: OpenGL's matrix is not the base
    static bool busy;

    struct Matrix
    {
        float m[16];
        bool identity;
    };

    static Matrix mat[33]; // relative to the base
    static int dmask = -1, dfunc = -1; // depth mask and function, -1 unknown
    static bool masked, forlist; // masked: only depth is written, no colours

    // a vertex array as the game has set it
    struct Ptr
    {
        int n;
        U type;
        int stride;
        const BYTE* p;
        U buf;
    };

    struct Client
    {
        Ptr v, t, n;
        U on, unit;
    };

    static Client client, clients[8];
    static int nclients;

    enum
    {
        AV = 1,
        AN = 2,
        AT = 4,
        AOTHER = 8 | 1 << 12,
        AUNITS = 0xff0 // texture coordinates of units 1 to 7. The game leaves some on
    };

    static U armed(U a)
    {
        return a == GL_VERTEX_ARRAY          ? AV
               : a == GL_NORMAL_ARRAY        ? AN
               : a == GL_TEXTURE_COORD_ARRAY ? client.unit ? 8 << client.unit : AT
               : a == GL_COLOR_ARRAY         ? 8
                                             : 1 << 12;
    }

    static void c_on(U a)
    {
        client.on |= armed(a);
    }

    static void c_off(U a)
    {
        client.on &= ~armed(a);
    }

    static void c_unit(U u)
    {
        client.unit = u - 0x84c0 & 7;
    }

    static void c_v(int n, U t, int s, const void* p)
    {
        client.v = {n, t, s, static_cast<const BYTE*>(p), draw::arraybuf};
    }

    static void c_n(U t, int s, const void* p)
    {
        client.n = {3, t, s, static_cast<const BYTE*>(p), draw::arraybuf};
    }

    static void c_t(int n, U t, int s, const void* p)
    {
        if (!client.unit)
            client.t = {n, t, s, static_cast<const BYTE*>(p), draw::arraybuf};
    }

    static void c_push()
    {
        if (nclients < 8)
            clients[nclients] = client;
        nclients++;
    }

    static void c_pop()
    {
        if (nclients > 0 && --nclients < 8)
            client = clients[nclients];
    }

    struct Vert
    {
        float p[3], n[3], t[2];
    };

    struct Shape
    {
        Vert* v;
        unsigned short* i;
        U nverts, nidx, ver;
        bool more; // it also has coordinates for other textures
        U base, first, n; // the copy for where no matrix is set, n 0: none
    };

    enum
    {
        MAXLIST = 1 << 20,
        BIG = 6000,
        HOLD = 96 << 20
    };

    static Shape* shape;
    static U hold; // bytes in the shapes

    // a list at one place, or a wall
    struct Entry
    {
        __m128i h;
        U seen, base, first;
        unsigned short n; // 0 free, NOTYET seen but not copied
        unsigned short then; // the entry that came next in the last picture
    };

    enum
    {
        NENTRY = 1 << 16,
        NOTYET = 0xffff
    };

    static Entry* entries;
    static U nentries, frame = 1, budget, lastfound; // budget: vertices we may still copy in this picture
    static GLuint vbo, ibo, wvbo;
    static U vcap, icap, nverts, nidx, nnewverts, nnewidx;
    // copied, but not in the buffers yet
    static Vert* newverts;
    static unsigned short* newidx;

    enum
    {
        MOSTVERTS = 1 << 22,
        NSTATE = 2048,
        NITEM = 1 << 15
    };

    struct State
    {
        U v[NKEY], known, care, prog; // care: the settings that make a difference
        bool list;
    };

    static State states[NSTATE];
    static U nstates, hash[NSTATE * 2], statehash[NSTATE];
    static U follows[NSTATE], prev; // the state that came next last time
    static int curstate = -1; // state of the last thing, -1 if something has changed since

    // something that waits to be drawn. s: its state
    struct Item
    {
        U s, base, first, n;
    };

    static Item *item, *soft;
    static U nitem, nsoft;
    // for drawing.csv: which calls ended a batch, or found nothing waiting; why something was not kept
    static U why[4000], idle[4000], no[16];
    static Vert* wall;
    static U *walls, nwall; // state of each wall

    static void flush(), sync(), readbase(), drawall(), learn(), askblend(), askunits();
    static bool bake(Entry& e, const Shape& s, const float* m, bool identity);

    static __forceinline bool active()
    {
        return on && !t_compiling && g_mode == GL_RENDER && !g_trace && !g_null && mine() && (!draw::stale || draw::ready());
    }

    static __forceinline void held()
    {
        draw::pend = busy = true;
    }

    static __forceinline void others()
    {
        if (draw::nrt || draw::nrun)
            draw::flush();
    }

    static __forceinline bool waiting()
    {
        return nitem || nsoft || nwall;
    }

    // true: noted, the call need not be passed on
    static bool set(int field, const U* value, int count)
    {
        U bits = ((1u << count) - 1) << field;
        touched |= bits;
        if (!active())
        {
            if (on && late & bits)
                flush();
            memcpy(want + field, value, count * 4);
            memcpy(real + field, value, count * 4);
            wantknown |= bits;
            realknown |= bits;
            late &= ~bits;
            curstate = -1;
            changes++;
            return false;
        }
        if ((wantknown & bits) == bits && !memcmp(want + field, value, count * 4))
            return true;
        others();
        if ((wantknown & bits) != bits && waiting() && field < NKEY)
        {
            drawall();
        }
        memcpy(want + field, value, count * 4);
        wantknown |= bits;
        if ((realknown & bits) == bits && !memcmp(real + field, value, count * 4))
            late &= ~bits;
        else
        {
            late |= bits;
            cn.holds++;
            held();
        }
        if (field < NKEY)
        {
            curstate = -1;
            changes++;
        }
        return true;
    }

    static __forceinline bool set1(int f, U v)
    {
        return set(f, &v, 1);
    }

    static bool cap(U c, U v)
    {
        int f = c == GL_ALPHA_TEST ? ALPHA : c == GL_CULL_FACE ? CULL : c == GL_POLYGON_OFFSET_FILL ? POFF : c == GL_BLEND ? BLEND : -1;
        return f >= 0 && set1(f, v);
    }

    static __forceinline bool iscap(U c)
    {
        return on && (c == GL_ALPHA_TEST || c == GL_CULL_FACE || c == GL_POLYGON_OFFSET_FILL || c == GL_BLEND);
    }

    static bool offset(float a, float b)
    {
        U v[2] = {*reinterpret_cast<U*>(&a), *reinterpret_cast<U*>(&b)};
        return set(PF, v, 2);
    }

    static bool colour(float a, float b, float c, float d)
    {
        U v[4] = {*reinterpret_cast<U*>(&a), *reinterpret_cast<U*>(&b), *reinterpret_cast<U*>(&c), *reinterpret_cast<U*>(&d)};
        return set(COL, v, 4);
    }

    static bool normal(float a, float b, float c)
    {
        U v[3] = {*reinterpret_cast<U*>(&a), *reinterpret_cast<U*>(&b), *reinterpret_cast<U*>(&c)};
        return set(NRM, v, 3);
    }

    static bool material(U face, U name, float v)
    {
        return face == GL_FRONT && name == GL_SHININESS && set1(SHIN, *reinterpret_cast<U*>(&v));
    }

    // call only while nothing is held back
    static void unknown(U bits)
    {
        wantknown &= ~bits;
        realknown &= ~bits;
        late &= ~bits;
        if (bits & (1u << NKEY) - 1)
        {
            curstate = -1;
            changes++;
        }
    }

    // the matrix was changed by a call we do not follow
    static void lost()
    {
        nops = level = pushes = 0;
        mat[0].identity = true;
        moved[0] = baseknown = false;
    }

    static void forget()
    {
        unknown(~0u);
        lost();
    }

    static void program()
    {
        unknown(((1u << NU) - 1) << UNI);
        if (draw::curp)
            for (int i = 0; i < NU; i++)
                if (draw::curp->set >> i & 1)
                {
                    want[UNI + i] = real[UNI + i] = draw::curp->v[i];
                    wantknown |= 1u << (UNI + i);
                    realknown |= 1u << (UNI + i);
                }
    }

    static bool push()
    {
        if (!active() || draw::mode != GL_MODELVIEW || level > 30 || nops > 62)
            return false;
        others();
        ops[nops++].push = true;
        mat[level + 1] = mat[level];
        level++;
        held();
        return true;
    }

    static bool mult(const float* m)
    {
        if (!active() || draw::mode != GL_MODELVIEW || !level || nops > 62)
            return false;
        others();
        ops[nops].push = false;
        memcpy(ops[nops++].m, m, 64);
        Matrix& cur = mat[level];
        held();
        if (cur.identity)
            memcpy(cur.m, m, 64);
        else
        {
            float product[16];
            for (int c = 0; c < 4; c++)
                for (int i = 0; i < 4; i++)
                {
                    double sum = 0;
                    for (int k = 0; k < 4; k++)
                        sum += static_cast<double>(cur.m[k * 4 + i]) * m[c * 4 + k];
                    product[c * 4 + i] = static_cast<float>(sum);
                }
            memcpy(cur.m, product, 64);
        }
        cur.identity = false;
        return true;
    }

    // 1: done. 2: OpenGL has to do it, but nothing must be drawn first
    static int pop()
    {
        if (!active() || draw::mode != GL_MODELVIEW || !level)
            return 0;
        while (nops && !ops[nops - 1].push)
            nops--;
        level--;
        if (nops)
        {
            nops--;
            return 1;
        }
        pushes--;
        return 2;
    }

    // glGetFloatv: answers for the matrix when it is the base
    static bool ask(U what, float* v)
    {
        if (what != GL_MODELVIEW_MATRIX || !active() || draw::mode != GL_MODELVIEW || !mat[level].identity)
            return false;
        if (!baseknown)
            readbase();
        memcpy(v, base, 64);
        return true;
    }

    // the list being built
    static Shape building;
    static bool good;
    static U buildlist;

    static void lose(U l, U n)
    {
        if (shape)
            for (; n && l < MAXLIST; l++, n--)
            {
                Shape& s = shape[l];
                s.n = 0;
                if (s.v)
                {
                    hold -= s.nverts * sizeof(Vert) + s.nidx * 2;
                    free(s.v);
                    free(s.i);
                    s.v = nullptr;
                    s.i = nullptr;
                    s.nidx = 0;
                }
                s.ver++;
            }
    }

    static void c_new(U l, U m)
    {
        lose(l, 1);
        free(building.v);
        free(building.i);
        memset(&building, 0, sizeof building);
        buildlist = l;
        good = shape && m == GL_COMPILE && l < MAXLIST;
    }

    // reads vertex k from the game's arrays
    static bool vertex(U k, Vert& o)
    {
        memcpy(o.p, client.v.p + k * (client.v.stride ? client.v.stride : 12), 12);
        memcpy(o.t, client.t.p + k * (client.t.stride ? client.t.stride : 8), 8);
        if (client.n.type == GL_FLOAT)
            memcpy(o.n, client.n.p + k * (client.n.stride ? client.n.stride : 12), 12);
        else
        {
            const auto* s = reinterpret_cast<const short*>(client.n.p + k * (client.n.stride ? client.n.stride : 6));
            for (int i = 0; i < 3; i++)
                o.n[i] = max(s[i] / 32767.f, -1.f);
        }
        return true;
    }

    // is only the first texture used? The game's shaders use no other, and depth alone needs none
    static bool onetex()
    {
        if (draw::curp || masked && wantknown >> ALPHA & 1 && !want[ALPHA])
            return true;
        for (int u = 1; u < 4; u++)
        {
            auto& known = draw::unitenabled[u][1];
            if (known.gen != draw::gen)
                askunits();
            if (known.gen != draw::gen || known.v)
                return false;
        }
        return true;
    }

    static bool plain()
    {
        return (client.on & ~AUNITS) == (AV | AN | AT) && client.v.n == 3 && client.v.type == GL_FLOAT && client.t.n == 2 &&
               client.t.type == GL_FLOAT && (client.n.type == GL_FLOAT || client.n.type == GL_SHORT) && !client.v.buf && !client.t.buf &&
               !client.n.buf;
    }

    static void c_draw(U mode, int hi, int n, U type, const void* p)
    {
        if (!good)
            return;
        if (reinterpret_cast<U>(p) < 0x10000 || building.v || mode != GL_TRIANGLES || type != GL_UNSIGNED_SHORT || n <= 0 || n > BIG ||
            !plain() || hold > HOLD)
        {
            good = false;
            return;
        }
        const auto* s = static_cast<const unsigned short*>(p);
        U most = 0;
        for (int i = 0; i < n; i++)
            most = max(most, static_cast<U>(s[i]));
        if (most > static_cast<U>(hi))
        {
            good = false;
            return;
        }
        building.more = (client.on & AUNITS) != 0;
        building.nverts = most + 1;
        building.nidx = n;
        building.v = static_cast<Vert*>(malloc(building.nverts * sizeof(Vert)));
        building.i = static_cast<unsigned short*>(malloc(n * 2));
        if (!building.v || !building.i)
        {
            good = false;
            return;
        }
        memcpy(building.i, p, n * 2);
        for (U k = 0; k <= most; k++)
            vertex(k, building.v[k]);
    }

    static void c_end()
    {
        if (good && building.v)
        {
            U ver = shape[buildlist].ver;
            shape[buildlist] = building;
            shape[buildlist].ver = ver;
            hold += building.nverts * sizeof(Vert) + building.nidx * 2;
        }
        else
        {
            free(building.v);
            free(building.i);
        }
        memset(&building, 0, sizeof building);
        good = false;
    }

    static __forceinline bool agree(const State& s, const State& o)
    {
        for (int i = 0; i < NKEY; i++)
            if (s.v[i] != o.v[i] && s.known >> i & 1)
                return false;
        return true;
    }

    // number of the state with the current settings, -1 if there is no room
    static int state(bool list)
    {
        if (curstate >= 0 && forlist == list)
            return curstate;
        forlist = list;
        State s;
        memcpy(s.v, want, sizeof s.v);
        s.known = wantknown & ((1u << NKEY) - 1);
        s.care = ~0u;
        s.prog = draw::curp ? draw::curp->id : 0;
        s.list = list && s.prog && want[ALPHA];
        if (masked && !s.prog && wantknown >> ALPHA & 1 && !want[ALPHA])
            s.care = ~(1u << TEX | 1u << SHIN | 15u << COL);
        if (!s.prog)
            s.care &= ~(((1u << NU) - 1) << UNI | 1u << RELIEF);
        if (wantknown >> POFF & 1 && !want[POFF])
            s.care &= ~(3u << PF);
        if (wantknown >> CULL & 1 && !want[CULL])
            s.care &= ~(1u << FACE);
        s.known &= s.care;
        U next = follows[prev];
        if (next < nstates)
        {
            State& o = states[next];
            if (o.known == s.known && o.care == s.care && o.prog == s.prog && o.list == s.list && agree(s, o))
                return curstate = prev = next;
        }
        U h = s.known * 0x9E3779B1u ^ s.prog << 1 ^ static_cast<U>(s.list);
        for (int i = 0; i < NKEY; i++)
        {
            if (!(s.known >> i & 1))
                s.v[i] = 0;
            h = (h ^ s.v[i]) * 0x85EBCA77u;
            h ^= h >> 15;
        }
        for (U i = h % (NSTATE * 2);; i = (i + 1) % (NSTATE * 2))
        {
            if (!hash[i])
            {
                if (nstates == NSTATE)
                    return -1;
                hash[i] = nstates + 1;
                statehash[nstates] = h;
                states[nstates] = s;
                follows[prev] = nstates;
                prev = nstates;
                return curstate = nstates++;
            }
            State& o = states[hash[i] - 1];
            if (statehash[hash[i] - 1] == h && o.known == s.known && o.care == s.care && o.prog == s.prog && o.list == s.list &&
                !memcmp(o.v, s.v, sizeof s.v))
            {
                follows[prev] = hash[i] - 1;
                return curstate = prev = hash[i] - 1;
            }
        }
    }

    // 0 unknown: everything waiting has to be drawn first. 1 solid. 2 see-through, but writes depth
    static int kind()
    {
        if (!(wantknown >> BLEND & 1) || dmask < 0)
            askblend();
        if (dmask != 1 || dfunc != GL_LEQUAL && dfunc != GL_LESS && dfunc != -1 ||
            draw::enabled[GL_DEPTH_TEST].gen == draw::gen && !draw::enabled[GL_DEPTH_TEST].v)
            return 0;
        return want[BLEND] ? 2 : 1;
    }

    // the caller draws this now; what waits goes on waiting
    static int through()
    {
        cn.through++;
        sync();
        return 2;
    }

    // the same for a list, which leaves its own normal behind
    static int drawnow()
    {
        unknown(7u << NRM);
        return through();
    }

    static bool makeroom()
    {
        if (nstates >= NSTATE - 1 || nitem >= NITEM || nsoft >= NITEM || nwall >= NITEM)
        {
            flush();
            nstates = 0;
            memset(hash, 0, sizeof hash);
            epoch++;
            curstate = -1;
        }
        return true;
    }

    static __m128i key(U l, const Shape& s, const Matrix& m)
    {
        __m128i h = _mm_set_epi32(l, s.ver, m.identity, 0x51ed270b);
        if (!m.identity)
            for (int i = 0; i < 4; i++)
                h = draw::step(h, _mm_castps_si128(_mm_loadu_ps(m.m + i * 4)));
        return draw::step(draw::step(h, _mm_setzero_si128()), _mm_setzero_si128());
    }

    // makes one if there is none. null: full
    static Entry* findentry(__m128i h)
    {
        alignas(16) U q[4];
        _mm_store_si128(reinterpret_cast<__m128i*>(q), h);
        U i = (q[0] ^ q[1] * 0x9E3779B1u ^ q[2] * 0x85EBCA77u ^ q[3]) >> 7 & (NENTRY - 1);
        while (entries[i].n && _mm_movemask_epi8(_mm_cmpeq_epi32(entries[i].h, h)) != 0xffff)
            i = (i + 1) & (NENTRY - 1);
        Entry& e = entries[i];
        _mm_prefetch(reinterpret_cast<char*>(entries + e.then), _MM_HINT_T0);
        if (entries[lastfound].then != i)
            entries[lastfound].then = i;
        lastfound = i;
        if (!e.n)
        {
            if (nentries > NENTRY * 3 / 4)
                return nullptr;
            nentries++;
            e.h = h;
            e.n = NOTYET;
            e.seen = 0;
        }
        return &e;
    }

    // glCallList. 0 as usual, 1 it waits, 2 draw it now, but nothing else has to go first
    static int list(U l)
    {
        if (draw::slot && l < draw::NL && draw::slot[l] || !active() || draw::mode != GL_MODELVIEW)
            return 0;
        Shape* s = l < MAXLIST ? shape + l : nullptr;
        bool known = s && s->v;
        if (!known)
        {
            auto* p = L(l);
            if (!p || !p->builds || p->flags || !p->draws)
                return 0;
        }
        int how = kind();
        if (!how)
            return 0;
        others();
        if (!known || s->more && !onetex())
        {
            no[known ? 7 : 8]++;
            return how == 1 ? drawnow() : 0;
        }
        makeroom();
        const Matrix& m = mat[level];
        U base, first, n;
        if (m.identity)
        {
            if (!s->n)
            {
                Entry e;
                if (!budget || !bake(e, *s, nullptr, true))
                {
                    no[9]++;
                    return how == 1 ? drawnow() : 0;
                }
                s->base = e.base;
                s->first = e.first;
                s->n = e.n;
            }
            base = s->base;
            first = s->first;
            n = s->n;
        }
        else
        {
            Entry* f = findentry(key(l, *s, m));
            if (!f)
                return how == 1 ? drawnow() : 0;
            Entry& e = *f;
            if (e.n == NOTYET && !(e.seen == frame - 1 && budget && bake(e, *s, m.m, false)))
            {
                no[e.seen != frame - 1 ? 10 : 11]++;
                e.seen = frame;
                return how == 1 ? drawnow() : 0;
            }
            e.seen = frame;
            base = e.base;
            first = e.first;
            n = e.n;
        }
        if (!baseknown)
            readbase();
        int stateno = state(true);
        if (stateno < 0)
            return 0;
        Item a = {static_cast<U>(stateno), base, first, n};
        if (how == 2)
            soft[nsoft++] = a;
        else
            item[nitem++] = a;
        cn.items++;
        held();
        return 1;
    }

    // glDrawArrays, which draws walls. Results as in list()
    static int quads(U mode, int first, int n)
    {
        if (!active() || draw::mode != GL_MODELVIEW)
            return 0;
        int how = kind();
        if (how != 1)
            return 0;
        others();
        if (client.on & AOTHER)
            return 0;
        bool normals = (client.on & AN) != 0, normalknown = (wantknown >> NRM & 7) == 7;
        if (mode != GL_QUADS || n < 4 || n > 64 || n & 3 || nwall + n / 4 > NITEM || nitem + n / 4 > NITEM || !mat[level].identity ||
            (client.on & ~(AN | AUNITS)) != (AV | AT) || client.on & AUNITS && !onetex() || client.v.n != 3 || client.v.type != GL_FLOAT ||
            client.v.buf || client.t.n != 2 || client.t.type != GL_FLOAT || client.t.buf ||
            normals && (client.n.type != GL_FLOAT || client.n.buf) || !normals && !normalknown && !masked)
        {
            no[mode != GL_QUADS                            ? 0
               : n < 4 || n > 64 || n & 3                  ? 1
               : nwall + n / 4 > NITEM                     ? 2
               : !mat[level].identity                      ? 3
               : (client.on & ~(AN | AUNITS)) != (AV | AT) ? 4
               : client.on & AUNITS && !onetex()           ? 12
               : !normals && !normalknown && !masked       ? 5
                                                           : 6]++;
            if (normals)
                unknown(7u << NRM);
            return through();
        }
        makeroom();
        if (!baseknown)
            readbase();
        int stateno = state(false);
        if (stateno < 0)
            return 0;
        for (int q = 0; q < n; q += 4)
        {
            Vert* o = wall + nwall * 4;
            for (int j = 0; j < 4; j++)
            {
                U a = first + q + j;
                memcpy(o[j].p, client.v.p + a * (client.v.stride ? client.v.stride : 12), 12);
                memcpy(o[j].t, client.t.p + a * (client.t.stride ? client.t.stride : 8), 8);
                if (normals)
                    memcpy(o[j].n, client.n.p + a * (client.n.stride ? client.n.stride : 12), 12);
                else if (normalknown)
                    memcpy(o[j].n, want + NRM, 12);
                else
                    memset(o[j].n, 0, 12);
            }
            // the same wall as in the last picture: keep it in the big buffer from now on
            __m128i h = _mm_set_epi32(0x3c6ef372, n, 4, 0x51ed270b);
            for (int j = 0; j < 8; j++)
                h = draw::step(h, _mm_loadu_si128(reinterpret_cast<__m128i*>(o) + j));
            Entry* e = findentry(draw::step(draw::step(h, _mm_setzero_si128()), _mm_setzero_si128()));
            static const unsigned short two[] = {0, 1, 2, 0, 2, 3};
            if (e && e->n == NOTYET && e->seen == frame - 1 && budget)
            {
                Shape s = {o, const_cast<unsigned short*>(two), 4, 6};
                bake(*e, s, nullptr, true);
            }
            if (e)
                e->seen = frame;
            if (!e || e->n == NOTYET || !e->n)
            {
                if (wall + nwall * 4 != o)
                    memmove(wall + nwall * 4, o, 4 * sizeof(Vert)); // bake() drew everything to make room
                walls[nwall++] = stateno;
                continue;
            }
            Item a = {static_cast<U>(stateno), e->base, e->first, e->n};
            item[nitem++] = a;
        }
        cn.walls += n / 4;
        held();
        return 1;
    }

    // glDrawRangeElements: moving things. Not kept, but nothing has to be drawn first
    static int elements(U mode, U type)
    {
        if (!active() || draw::mode != GL_MODELVIEW || kind() != 1 || client.on & AOTHER)
            return 0;
        others();
        if (client.on & AN)
            unknown(7u << NRM);
        return through();
    }

    // after a normal draw OpenGL's current normal and colour may be anything
    static void spoil()
    {
        unknown(7u << NRM | (client.on & AOTHER ? 15u << COL : 0));
    }

    static void spoil_list(U l)
    {
        auto* p = L(l);
        if (!p || !p->builds || p->flags)
            forget();
        else
            unknown(7u << NRM);
    }

    static struct
    {
        signed char mask, func;
        bool all;
        U bits;
    } attribs[32];

    static int nattribs;

    static void pushed(U b)
    {
        if (nattribs < 32)
            attribs[nattribs] = {static_cast<signed char>(dmask), static_cast<signed char>(dfunc < 0 ? -1 : dfunc & 7), masked, b};
        nattribs++;
    }

    static void popped()
    {
        if (nattribs > 0 && --nattribs < 32)
        {
            auto& a = attribs[nattribs];
            if (a.bits & GL_DEPTH_BUFFER_BIT)
            {
                dmask = a.mask;
                dfunc = a.func < 0 ? -1 : GL_NEVER + a.func;
            }
            if (a.bits & GL_COLOR_BUFFER_BIT)
                masked = a.all;
        }
        else
        {
            dmask = dfunc = -1;
            masked = false;
        }
    }

    static void empty()
    {
        for (U l = 0; l <= g_maxlist && l < MAXLIST; l++)
            shape[l].n = 0;
        memset(entries, 0, NENTRY * sizeof(Entry));
        nentries = nverts = nidx = 0;
        cn.resets++;
        epoch++;
    }

    // forgets what is not drawn any more, mostly places where moving things were
    static void prune()
    {
        static Entry* keep;
        if (!keep && !(keep = draw::room<Entry>(NENTRY)))
            return;
        U n = 0;
        for (U i = 0; i < NENTRY; i++)
            if (entries[i].n && frame - entries[i].seen < (entries[i].n == NOTYET ? 3u : 120u))
                keep[n++] = entries[i];
        memset(entries, 0, NENTRY * sizeof(Entry));
        nentries = lastfound = 0;
        for (U i = 0; i < n; i++)
        {
            Entry* e = findentry(keep[i].h);
            if (!e)
                break;
            *e = keep[i];
            e->then = 0;
        }
    }

    // a new picture; nothing waits
    static void next()
    {
        frame++;
        budget = 40000;
        if (!on)
            return;
        static U lastprune;
        if (frame - lastprune > 600 || nentries > NENTRY / 2 && frame - lastprune > 20)
        {
            lastprune = frame;
            prune();
        }
        lost();
        if (nstates > NSTATE / 2)
        {
            nstates = 0;
            memset(hash, 0, sizeof hash);
            epoch++;
        }
        curstate = -1;
    }

    static void newcontext()
    {
        if (entries)
            empty();
        vbo = ibo = wvbo = vcap = icap = 0;
        nitem = nsoft = nwall = 0;
        nops = level = pushes = nattribs = 0;
        mat[0].identity = true;
        busy = baseknown = moved[0] = false;
        nnewverts = nnewidx = 0;
        dmask = dfunc = -1;
        masked = false;
        forget();
        memset(&client, 0, sizeof client);
        nclients = 0;
    }

    // call before the game builds its lists
    static void watch()
    {
        shape = draw::room<Shape>(MAXLIST);
        entries = reinterpret_cast<Entry*>(draw::room<BYTE>(NENTRY * sizeof(Entry)));
        item = draw::room<Item>(NITEM + 16);
        soft = draw::room<Item>(NITEM + 16);
        wall = draw::room<Vert>((NITEM + 16) * 4);
        walls = draw::room<U>(NITEM + 16);
        newverts = draw::room<Vert>(50000);
        newidx = draw::room<unsigned short>(400000);
        if (!newverts || !newidx || !entries || !item || !soft || !wall || !walls)
            shape = nullptr;
    }

    // on or off, between pictures
    static bool turn(bool want)
    {
        if (on != want)
        {
            on = want && shape;
            mat[0].identity = true;
            forget();
            if (on)
                learn();
        }
        return on == want;
    }
}
