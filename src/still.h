// Models that have not changed since the last picture: walls, houses, trees, parked vehicles. The game walks through every
// part of each one and sets the same settings again. Here the pieces that this gave last time go straight to batch.h.
#pragma once
#include <vector>
#include "batch.h"

namespace still
{
    using bat::Item;
    using draw::U;

    enum
    {
        NTHING = 1 << 15,
        NPIECE = 1 << 17,
        DEEP = 8, // levels of parts
        RESTLESS = 4, // changes in a row that make a model a moving one
        PAUSE = 16, // pictures until we look at a moving one again
        LIFE = 50 // pictures, and up to 63 more. Must stay below the 120 after which batch.h forgets a place
    };

    // the game's. A model is a tree of these
    struct Model
    {
        void* functions;
        BYTE a[0xc];
        BYTE* skeleton;
        BYTE* part;
        BYTE placed, b[3];
        float place[12];
        BYTE* levels; // of detail, 24 bytes each
        BYTE c[8];
        Model*** extras;
        BYTE child, d[3];
        Model **first, **last;
        BYTE e[0x34];
        BYTE skip, skipchildren, skipnext, state;
        float shift[2]; // of the texture
        U level;
    };

    static_assert(offsetof(Model, place) == 0x1c && offsetof(Model, levels) == 0x4c && offsetof(Model, first) == 0x60 &&
                      offsetof(Model, skip) == 0x9c && offsetof(Model, level) == 0xa8,
                  "layout");

    struct Thing
    {
        __m128i h;
        const Model* model; // null: free
        const float* place; // belongs to the thing itself. All trees of a kind share one model
        U pass; // which settings it is drawn with. Some models are drawn several times a picture
        U epoch, touched;
        U first, n, room; // its pieces. The see-through ones come last
        U soft;
        U made, again; // pictures: when the pieces were made, when to look again
        U changes; // in a row
    };

    static bool on;
    static Thing* things;
    static Item* pieces;
    static U nthings, npieces;
    static U checked[bat::NSTATE], checkedfor[bat::NSTATE]; // the last time a state was found to fit, see fits()

    using Draw = void(__thiscall*)(Model*, const float*, float);
    static Draw original;

    static struct
    {
        U hits, walks, learnt;
    } cn;

    template <class T>
    static T field(const void* object, U offset)
    {
        return *reinterpret_cast<const T*>(static_cast<const BYTE*>(object) + offset);
    }

    static void clear()
    {
        memset(things, 0, NTHING * sizeof(Thing));
        nthings = npieces = 0;
    }

    static __m128i load(const void* p)
    {
        return _mm_loadu_si128(static_cast<const __m128i*>(p));
    }

    // Everything the game's walk depends on, added to h. False: this one has to be drawn by the game.
    // skips: a part is left out this time
    static bool add(const Model* m, __m128i& h, bool& skips, int depth)
    {
        if (depth == DEEP || m->shift[0] != 0 || m->shift[1] != 0 || m->extras && m->extras[0] != m->extras[1])
            return false;
        const U skip = m->skip | m->skipchildren << 8 | m->skipnext << 16 | m->state << 24;
        h = draw::step(h, load(&m->skeleton));
        h = draw::step(h, load(m->place + 1));
        h = draw::step(h, load(m->place + 5));
        h = draw::step(h, _mm_set_epi32(skip, m->level, m->child, reinterpret_cast<const U&>(m->place[9])));
        h = draw::step(h, _mm_set_epi32(reinterpret_cast<const U&>(m->place[10]), reinterpret_cast<const U&>(m->place[11]),
                                        reinterpret_cast<U>(m->levels), reinterpret_cast<U>(m->first)));
        skips |= m->skip || m->skipchildren;
        if (m->skip && m->skipchildren)
            return true;
        if (m->part)
        {
            const BYTE* level = m->levels + m->level * 24;
            const U list = field<U>(m->part, 0x3ac);
            if (field<unsigned short>(m->part, 0x37c) || list >= bat::MAXLIST)
                return false;
            h = draw::step(h, load(level));
            h = draw::step(h, _mm_set_epi32(field<U>(level, 16), field<U>(level, 20), list, bat::shape[list].ver));
        }
        for (Model** c = m->first; c != m->last; c++)
            if (!add(*c, h, skips, depth + 1))
                return false;
        return true;
    }

    // "left out this time" is used up by drawing
    static void used(Model* m)
    {
        const bool all = m->skip && m->skipchildren;
        if (m->skip)
            m->skip = m->skipnext;
        if (m->skipchildren)
            m->skipchildren = m->skipnext;
        else if (!all)
            for (Model** c = m->first; c != m->last; c++)
                used(*c);
    }

    // the game's settings that change what a walk draws. False: walks cannot be kept now
    static bool settings(__m128i& h)
    {
        const BYTE* exe = draw::exe;
        const BYTE* camera = field<const BYTE*>(exe, 0xa73e24);
        const BYTE* shader = field<const BYTE*>(exe, 0xa74070);
        const U view = field<U>(camera, 0x14c);
        if (view == 2 || !bat::active() || draw::mode != GL_MODELVIEW || !bat::busy || !bat::mat[bat::level].identity || !bat::kind() ||
            !bat::onetex())
            return false;
        const U flags =
            field<BYTE>(field<const BYTE*>(exe, 0xa78104), 0x4e) | exe[0xa78117] << 8 | exe[0xa78115] << 16 | exe[0xa78114] << 24;
        const U more = camera[0x4d9] | camera[0x11a] << 8 | exe[0xa73f1e] << 16 | bat::masked << 24 | (shader && shader[0x14]) << 25;
        h = _mm_set_epi32(view, flags, more, field<U>(camera, 0x4dc));
        h = draw::step(h, _mm_set_epi32(shader ? field<U>(shader, 4) : 0, draw::curp ? draw::curp->id : 0, bat::dfunc, 0x51ed270b));
        return true;
    }

    // does a state still say what it would say now? touched: the settings that the walk makes itself
    static bool fits(U s, U touched)
    {
        if (checked[s] == bat::changes && checkedfor[s] == touched)
            return true;
        const bat::State& state = bat::states[s];
        const U care = ~touched & ((1u << bat::NKEY) - 1) & state.care;
        if ((bat::wantknown & care) != (state.known & care))
            return false;
        for (int f = 0; f < bat::NKEY; f++)
            if (care & state.known & 1u << f && state.v[f] != bat::want[f])
                return false;
        checked[s] = bat::changes;
        checkedfor[s] = touched;
        return true;
    }

    static Thing& find(const Model* m, const float* place, U pass)
    {
        if (nthings > NTHING * 3 / 4)
            clear();
        U i = ((reinterpret_cast<U>(m) >> 4) * 0x85EBCA77u ^ reinterpret_cast<U>(place) >> 2 ^ pass) * 0x9E3779B1u >> 17;
        while (things[i].model && (things[i].model != m || things[i].place != place || things[i].pass != pass))
            i = (i + 1) & (NTHING - 1);
        Thing& t = things[i];
        if (!t.model)
        {
            nthings++;
            t.model = m;
            t.place = place;
            t.pass = pass;
        }
        return t;
    }

    static bool ready(const Thing& t)
    {
        if (!t.made || t.epoch != bat::epoch || bat::frame - t.made > LIFE + (reinterpret_cast<U>(t.place) >> 6 & 63) ||
            bat::nitem + t.n >= bat::NITEM || bat::nsoft + t.n >= bat::NITEM)
            return false;
        for (U i = 0; i < t.n; i++)
            if (!fits(pieces[t.first + i].s, t.touched))
                return false;
        return true;
    }

    static void repeat(const Thing& t)
    {
        const U solid = t.n - t.soft;
        bat::others();
        if (!bat::baseknown)
            bat::readbase();
        memcpy(bat::item + bat::nitem, pieces + t.first, solid * sizeof(Item));
        memcpy(bat::soft + bat::nsoft, pieces + t.first + solid, t.soft * sizeof(Item));
        bat::nitem += solid;
        bat::nsoft += t.soft;
        bat::held();
    }

    // lets the game draw and keeps the pieces, if there was nothing else
    static void learn(Thing& t, Model* m, const float* place, float shown)
    {
        const U items = bat::nitem, softs = bat::nsoft, epoch = bat::epoch;
        const U others = bat::cn.through + bat::cn.flushes + bat::cn.walls + bat::cn.breaks;
        bat::touched = 0;
        original(m, place, shown);
        t.made = 0;
        t.again = bat::frame + 2;
        if (epoch != bat::epoch || others != bat::cn.through + bat::cn.flushes + bat::cn.walls + bat::cn.breaks)
            return;
        const U solid = bat::nitem - items, n = solid + bat::nsoft - softs;
        if (n > t.room)
        {
            if (npieces + n > NPIECE)
            {
                clear();
                return;
            }
            t.first = npieces;
            t.room = n;
            npieces += n;
        }
        t.n = n;
        t.soft = n - solid;
        t.epoch = epoch;
        t.touched = bat::touched;
        t.made = bat::frame;
        memcpy(pieces + t.first, bat::item + items, solid * sizeof(Item));
        memcpy(pieces + t.first + solid, bat::soft + softs, t.soft * sizeof(Item));
        cn.learnt++;
    }

    // The game only notes a model that has no parts below it, and draws it later with the others of its kind
    static bool queued(const Model* m)
    {
        return !m->child && m->first == m->last && !draw::exe[0xa78115] && !draw::exe[0xa78114];
    }

    static void __fastcall h_draw(Model* m, void*, const float* place, float shown)
    {
        static bool inside; // parts are drawn through the same function
        __m128i h;
        if (!on || inside || queued(m) || !settings(h))
        {
            original(m, place, shown);
            return;
        }
        inside = true;
        h = draw::step(h, _mm_set_epi32(0, 0, 0, reinterpret_cast<const U&>(shown)));
        h = draw::step(draw::step(h, _mm_setzero_si128()), _mm_setzero_si128());
        Thing& t = find(m, place, _mm_cvtsi128_si32(h));
        bool skips = false, same = false;
        if (static_cast<int>(bat::frame - t.again) >= 0 || t.made)
        {
            if (!add(m, h, skips, 0))
                t.again = bat::frame + PAUSE;
            else
            {
                h = draw::step(draw::step(h, _mm_setzero_si128()), _mm_setzero_si128());
                same = _mm_movemask_epi8(_mm_cmpeq_epi32(h, t.h)) == 0xffff;
                t.changes = same ? 0 : t.changes + 1;
                if (!same)
                {
                    t.h = h;
                    t.made = 0;
                    t.again = bat::frame + (t.changes > RESTLESS ? PAUSE : 1);
                }
            }
        }
        if (same && ready(t))
        {
            repeat(t);
            if (skips)
                used(m);
            cn.hits++;
        }
        else
        {
            cn.walks++;
            if (same)
                learn(t, m, place, shown);
            else
                original(m, place, shown);
        }
        inside = false;
    }

    static bool install()
    {
        const U at = 0x8211b0; // the model's function table
        BYTE* exe = draw::exe;
        if (*reinterpret_cast<BYTE**>(exe + at) != exe + 0x2413b0)
            return false;
        things = draw::room<Thing>(NTHING);
        pieces = draw::room<Item>(NPIECE);
        if (!things || !pieces)
            return false;
        original = reinterpret_cast<Draw>(exe + 0x2413b0);
        const void* mine = reinterpret_cast<const void*>(&h_draw);
        return draw::put(at, &mine, 4);
    }
}
