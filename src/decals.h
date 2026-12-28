// Roads, field edges and painted ground. Their points never change, but the game hands them to OpenGL again in every
// picture, thousands of pieces one by one. Here they stay in a buffer, and pieces with the same settings go out together.
// No piece reaches beyond its ground tile, so only the order within a tile has to be kept.
#pragma once
#include <algorithm>
#include <map>
#include <tuple>
#include <vector>
#include "draw.h"

namespace decals
{
    using draw::Map;
    using draw::Tile;
    using draw::U;

    struct Decal
    {
        void* vtable;
        void* texture_vtable;
        U texture, blend;
        BYTE a[0xc];
        int index_count;
        const unsigned short* indices;
        int point_count;
        const float *position, *normal, *texcoord;
        U from; // time at which it appears
        BYTE b[0x18];
        U offset; // polygon offset
        BYTE c[4];
        U until; // time at which it is replaced, 0 never
    };

    static_assert(offsetof(Decal, index_count) == 0x1c && offsetof(Decal, from) == 0x34 && offsetof(Decal, offset) == 0x50 &&
                      sizeof(Decal) == 0x5c,
                  "layout");

    // Tile::decals points to one of these per detail level
    struct Range
    {
        Decal **begin, **end, **cap;
    };

    struct Point
    {
        float position[3], normal[3], texcoord[2];
    };

    struct Piece
    {
        Decal* decal;
        U from, until, first;
        int count, base;
        U group;
    };

    // groups are drawn in the order of their keys: layer, polygon offset, texture, blending
    using Key = std::tuple<U, U, U, U>;

    struct List
    {
        U first, count;
    };

    enum : U
    {
        LEVELS = 5,
        UNKNOWN = ~0u,
        LEAST_POINTS = 1 << 18,
        MOST_POINTS = 1 << 20,
        INDICES_PER_POINT = 5,
        MANY = 64, // changed tiles
        PAUSE = 100 // pictures
    };

    static bool on;
    static GLuint points, indices;
    static U capacity, points_used, indices_used;
    static U pause; // more is seen than fits: the game draws for a while
    static std::vector<Piece> pieces;
    static std::vector<List> lists; // LEVELS for each tile
    static std::vector<U> with_decals; // numbers of the tiles that have any
    static std::map<Key, U> groups;
    static std::vector<const Piece*> waiting;
    static std::vector<U> group_start;
    static std::vector<GLsizei> counts;
    static std::vector<const void*> offsets;
    static std::vector<GLint> bases;

    // the group being drawn; its settings are made by the game's own code for one piece
    static U drawing_first, drawing_count;
    static bool drawing;
    static bool group();

    // tiles whose decals were changed by the game, maybe on another thread
    static std::vector<const Tile*> changed;
    static SRWLOCK changed_lock = SRWLOCK_INIT;

    static void __cdecl note_change(const Tile* t)
    {
        AcquireSRWLockExclusive(&changed_lock);
        if (changed.empty() || changed.back() != t)
            changed.push_back(t);
        ReleaseSRWLockExclusive(&changed_lock);
    }

    static void empty()
    {
        pieces.clear();
        groups.clear();
        std::fill(lists.begin(), lists.end(), List{0, UNKNOWN});
        points_used = indices_used = 0;
    }

    static void newcontext()
    {
        points = indices = capacity = 0;
        empty();
    }

    static void apply_changes(const Map* map)
    {
        U tile_count = map->tile_count;
        bool all = lists.size() != tile_count * LEVELS;
        std::vector<const Tile*> now;
        AcquireSRWLockExclusive(&changed_lock);
        now.swap(changed);
        ReleaseSRWLockExclusive(&changed_lock);
        if (!all && now.empty())
            return;
        if (all || now.size() > MANY)
        {
            lists.resize(tile_count * LEVELS);
            empty();
        }
        with_decals.clear();
        for (U i = 0; i < tile_count; i++)
        {
            const Tile* t = map->tile_list[i];
            if (t->decals)
                with_decals.push_back(i);
            if (now.size() <= MANY && std::find(now.begin(), now.end(), t) != now.end())
                std::fill_n(lists.begin() + i * LEVELS, LEVELS, List{0, UNKNOWN});
        }
    }

    static void bind()
    {
        draw::p_Bind(0x8892, points);
        draw::p_Bind(0x8893, indices);
    }

    static void unbind()
    {
        draw::p_Bind(0x8892, draw::arraybuf);
        draw::p_Bind(0x8893, 0);
    }

    // starts again with an empty buffer, larger if it can be
    static void renew()
    {
        U wanted = capacity ? min(capacity * 2, static_cast<U>(MOST_POINTS)) : LEAST_POINTS;
        if (!points)
        {
            draw::p_Gen(1, &points);
            draw::p_Gen(1, &indices);
        }
        if (wanted != capacity)
        {
            capacity = wanted;
            bind();
            draw::p_Data(0x8892, capacity * sizeof(Point), nullptr, 0x88E4);
            draw::p_Data(0x8893, capacity * INDICES_PER_POINT * 2, nullptr, 0x88E4);
            unbind();
        }
        empty();
    }

    static U group_of(const Decal& d, U layer)
    {
        return groups.emplace(Key{layer, d.offset, d.texture, d.blend}, static_cast<U>(groups.size())).first->second;
    }

    // copies the pieces of a tile at one detail level. false: no room
    static bool build(List& list, const Range& range)
    {
        static std::vector<Point> new_points;
        static std::vector<unsigned short> new_indices;
        new_points.clear();
        new_indices.clear();
        U first = pieces.size(), layer = 0;
        Key last{};
        for (Decal** p = range.begin; p != range.end; p++)
        {
            Decal& d = **p;
            bool never = d.until && d.until <= d.from;
            if (never || d.index_count <= 0 || d.point_count <= 0)
                continue;
            Key key{0, d.offset, d.texture, d.blend};
            if (key < last)
                layer++;
            last = key;
            pieces.push_back({&d, d.from, d.until, indices_used + static_cast<U>(new_indices.size()), d.index_count,
                              static_cast<int>(points_used + new_points.size()), group_of(d, layer)});
            for (int i = 0; i < d.point_count; i++)
            {
                Point point;
                memcpy(point.position, d.position + i * 3, sizeof point.position);
                memcpy(point.normal, d.normal + i * 3, sizeof point.normal);
                memcpy(point.texcoord, d.texcoord + i * 2, sizeof point.texcoord);
                new_points.push_back(point);
            }
            new_indices.insert(new_indices.end(), d.indices, d.indices + d.index_count);
        }
        if (points_used + new_points.size() > capacity || indices_used + new_indices.size() > capacity * INDICES_PER_POINT)
            return false;
        list = {first, static_cast<U>(pieces.size()) - first};
        if (new_points.empty())
            return true;
        bind();
        draw::p_Sub(0x8892, points_used * sizeof(Point), new_points.size() * sizeof(Point), new_points.data());
        draw::p_Sub(0x8893, indices_used * 2, new_indices.size() * 2, new_indices.data());
        unbind();
        points_used += new_points.size();
        indices_used += new_indices.size();
        return true;
    }

    // copies what is seen for the first time
    static bool build_visible(const Map* map)
    {
        for (U i : with_decals)
        {
            const Tile* t = map->tile_list[i];
            if (!t->visible || !t->decals || static_cast<U>(t->lod) >= LEVELS)
                continue;
            List& list = lists[i * LEVELS + t->lod];
            if (list.count == UNKNOWN && !build(list, t->decals[t->lod]))
                return false;
        }
        return true;
    }

    static void gather(const Map* map, U now)
    {
        enum
        {
            AHEAD = 8
        };

        waiting.clear();
        group_start.assign(groups.size() + 1, 0);
        const U n = with_decals.size();
        for (U k = 0; k < n; k++)
        {
            if (k + AHEAD < n)
                _mm_prefetch(reinterpret_cast<const char*>(&map->tile_list[with_decals[k + AHEAD]]->decals), _MM_HINT_T0);
            const Tile* t = map->tile_list[with_decals[k]];
            if (!t->visible || !t->decals || static_cast<U>(t->lod) >= LEVELS)
                continue;
            const List& list = lists[with_decals[k] * LEVELS + t->lod];
            for (U i = list.first; i < list.first + list.count; i++)
            {
                const Piece& p = pieces[i];
                if (now < p.from || p.until && now >= p.until)
                    continue;
                waiting.push_back(&p);
                group_start[p.group + 1]++;
            }
        }
    }

    // sorts by group: fills counts, offsets and bases
    static void sort()
    {
        for (U g = 1; g < group_start.size(); g++)
            group_start[g] += group_start[g - 1];
        static std::vector<U> next;
        next = group_start;
        counts.resize(waiting.size());
        offsets.resize(waiting.size());
        bases.resize(waiting.size());
        for (const Piece* p : waiting)
        {
            U at = next[p->group]++;
            counts[at] = p->count;
            offsets[at] = reinterpret_cast<const void*>(p->first * 2);
            bases[at] = p->base;
        }
    }

    static bool __cdecl draw_all(const Map* map)
    {
        if (!on || t_compiling || g_mode != GL_RENDER || !mine() || !draw::pointers())
            return false;
        if (pause)
        {
            pause--;
            return false;
        }
        apply_changes(map);
        if (!capacity)
            renew();
        bool largest = false;
        while (!build_visible(map))
        {
            if (largest)
            {
                pause = PAUSE;
                return false;
            }
            largest = capacity == MOST_POINTS;
            renew();
        }
        gather(map, *reinterpret_cast<U*>(*reinterpret_cast<BYTE**>(draw::exe + 0xa73e24) + 0x10));
        sort();
        static std::vector<Decal*> example;
        example.assign(groups.size(), nullptr);
        for (const Piece* p : waiting)
            example[p->group] = p->decal;
        const auto draw_one = reinterpret_cast<void(__thiscall*)(Decal*)>(draw::exe + 0x1749c0);
        for (const auto& group : groups)
        {
            U g = group.second;
            drawing_first = group_start[g];
            drawing_count = group_start[g + 1] - drawing_first;
            if (!drawing_count)
                continue;
            drawing = true;
            draw_one(example[g]);
            drawing = false;
        }
        return true;
    }

    static void *game_loop, *after_loop;

    static __declspec(naked) void replace_loop()
    {
        __asm
        {
            push edi
            call draw_all
            add esp, 4
            test al, al
            jne done
            mov ecx, [edi + 24h]
            sub ecx, 1
            jmp [game_loop]
        done: jmp [after_loop]
        }
    }

    static void *add_decals, *replace_decals;

    static __declspec(naked) void before_add()
    {
        __asm
        {
            push ecx
            push ecx
            call note_change
            add esp, 4
            pop ecx
            jmp [add_decals]
        }
    }

    static __declspec(naked) void before_replace()
    {
        __asm
        {
            push ecx
            push ecx
            call note_change
            add esp, 4
            pop ecx
            jmp [replace_decals]
        }
    }

    static bool installed;

    // once, before a battle is loaded: later changes have to be noticed
    static bool install()
    {
        static const BYTE loop_code[] = {0x8b, 0x4f, 0x24, 0x83, 0xe9, 0x01, 0x89, 0x4d, 0xc0};

        struct Call
        {
            U at, to;
            void* mine;
        };

        const Call calls[] = {{0x323726, 0x3222e0, static_cast<void*>(before_add)},
                              {0x323a02, 0x3222e0, static_cast<void*>(before_add)},
                              {0x327f17, 0x3222e0, static_cast<void*>(before_add)},
                              {0x325a75, 0x3232b0, static_cast<void*>(before_replace)}};
        BYTE* exe = draw::exe;
        if (installed)
            return true;
        if (memcmp(exe + 0x326ac2, loop_code, sizeof loop_code))
            return false;
        for (const Call& c : calls)
            if (exe[c.at] != 0xe8 || *reinterpret_cast<U*>(exe + c.at + 1) != c.to - (c.at + 5))
                return false;
        game_loop = exe + 0x326ac8;
        after_loop = exe + 0x326bdb;
        add_decals = exe + 0x3222e0;
        replace_decals = exe + 0x3232b0;
        for (const Call& c : calls)
        {
            U distance = reinterpret_cast<U>(c.mine) - reinterpret_cast<U>(exe + c.at + 5);
            if (!draw::put(c.at + 1, &distance, 4))
                return false;
        }
        BYTE jump[] = {0xe9, 0, 0, 0, 0, 0x90};
        *reinterpret_cast<U*>(jump + 1) = reinterpret_cast<U>(replace_loop) - reinterpret_cast<U>(exe + 0x326ac7);
        installed = draw::put(0x326ac2, jump, sizeof jump);
        return installed;
    }

    static bool turn(bool want)
    {
        on = want && install();
        return on == want;
    }
}
