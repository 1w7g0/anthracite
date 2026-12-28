// The trees the game leaves out because they are far away, drawn over the whole map.
// Far trees are flat pictures: one shape per kind, moved and turned. They stay in a buffer, the graphics card skips those
// the game draws itself, and the game stops at the distance where all trees have become flat.
#pragma once
#include <algorithm>
#include <vector>
#include "batch.h"
#include "look.h"

namespace woods
{
    using bat::Vert;
    using draw::U;

    enum : U
    {
        CELL = 128, // metres
        CELLS = 64, // per side
        RANKS = 27, // a tree's place among those nearby decides how far away the game drops it
        GONE = 255, // rank of a felled tree, never drawn
        CHECKS = 300, // trees looked at per picture, for changes
        SLOTS = 16, // pictures the drawing thread can be behind
        FLAT = 4 // detail level
    };

    // the game's
    struct Tree
    {
        BYTE a[0x30];
        float position[3];
        BYTE b[0x10];
        float turn[4]; // w, x, y, z; only w and z are used
        BYTE c[0x94];
        float felled; // 0 to 1
        BYTE d[4];
        U kind;
        BYTE rank;
        BYTE e[0x1b];
        U texture;
        int see_through; // 1: alpha test, 2: blending too
        BYTE f[0xc];
        float ambient[3];
        BYTE g[0x24];
        U list;
        BYTE h[0x24];
        float limit; // distance, squared
    };

    static_assert(offsetof(Tree, turn) == 0x4c && offsetof(Tree, felled) == 0xf0 && offsetof(Tree, texture) == 0x118 &&
                      offsetof(Tree, ambient) == 0x12c && offsetof(Tree, list) == 0x15c && offsetof(Tree, limit) == 0x184,
                  "layout");

    struct Instance
    {
        float position[3];
        short cosine, sine;
        U rank;
    };

    struct Shape
    {
        U kind;
        std::vector<Vert> points;
        std::vector<unsigned short> indices;
    };

    struct Kind
    {
        U id, texture;
        int see_through;
        float ambient[3], limit;
        U first_index, index_count, first_point, first_cell, cell_count;
    };

    struct Cell
    {
        float low[3], high[3];
        U first, count;
    };

    // as glMultiDrawElementsIndirect takes it
    struct Command
    {
        U index_count, count, first_index, first_point, first;
    };

    struct Picture
    {
        float reach[RANKS], eye[3];
    };

    // main thread
    static std::vector<Shape> shapes;
    static std::vector<U> place; // of the game's n-th tree among the instances
    static Tree **begin, **end; // the game's trees these were made from
    static float reach[RANKS]; // squared distances up to which the game draws
    static U next_check;
    static bool usable;

    // written by the main thread while the drawing thread waits
    static std::vector<Vert> points;
    static std::vector<unsigned short> indices;
    static std::vector<Instance> instances;
    static std::vector<Kind> kinds;
    static std::vector<Cell> cells;

    static Picture pictures[SLOTS];
    static U picture;

    // drawing thread
#define WOODSGL                                                                                                                            \
    G(void, glBindBuffer, GLenum, GLuint)                                                                                                  \
    G(void, glBindVertexArray, GLuint)                                                                                                     \
    G(void, glBufferData, GLenum, GLsizeiptr, const void*, GLenum)                                                                         \
    G(void, glBufferSubData, GLenum, GLintptr, GLsizeiptr, const void*)                                                                    \
    G(void, glEnableVertexAttribArray, GLuint)                                                                                             \
    G(void, glGenBuffers, GLsizei, GLuint*)                                                                                                \
    G(void, glGenVertexArrays, GLsizei, GLuint*)                                                                                           \
    G(void, glMultiDrawElementsIndirect, GLenum, GLenum, const void*, GLsizei, GLsizei)                                                    \
    G(void, glUniform1fv, int, GLsizei, const float*)                                                                                      \
    G(void, glVertexAttribDivisor, GLuint, GLuint)                                                                                         \
    G(void, glVertexAttribIPointer, GLuint, int, GLenum, GLsizei, const void*)                                                             \
    G(void, glVertexAttribPointer, GLuint, int, GLenum, GLboolean, GLsizei, const void*)
#define G(r, n, ...) r(__stdcall* n)(__VA_ARGS__);

    static struct
    {
        WOODSGL
    } gl;

#undef G
    static GLuint program, vertex_array, point_buffer, index_buffer, instance_buffer;
    static bool failed;

    static bool load_functions()
    {
        bool ok = look::ready();
#define G(r, n, ...)                                                                                                                       \
    {                                                                                                                                      \
        void* p = ok ? reinterpret_cast<void*>(look::gl.wglGetProcAddress(#n)) : nullptr;                                                  \
        ok = ok && reinterpret_cast<DWORD>(p) > 3 && p != reinterpret_cast<void*>(-1);                                                     \
        *reinterpret_cast<void**>(&gl.n) = p;                                                                                              \
    }
        WOODSGL
#undef G
        return ok;
    }

    template <class T>
    static void fill(GLenum target, GLuint buffer, const std::vector<T>& data)
    {
        gl.glBindBuffer(target, buffer);
        gl.glBufferData(target, data.size() * sizeof(T), data.data(), 0x88E4);
    }

    static void attribute(GLuint index, int size, GLenum type, bool normalized, GLsizei stride, U offset, U divisor)
    {
        gl.glEnableVertexAttribArray(index);
        gl.glVertexAttribPointer(index, size, type, normalized, stride, reinterpret_cast<const void*>(offset));
        gl.glVertexAttribDivisor(index, divisor);
    }

    static void r_upload(U)
    {
        if (!program && !failed)
        {
            const char *v = look::LK_WOODS_V, *f = look::LK_WOODS_F;
            if (load_functions())
                program = look::link(look::compile(0x8B31, &v, 1, "woods"), look::compile(0x8B30, &f, 1, "woods"), "woods");
            failed = !program;
            if (failed)
                return;
            gl.glGenVertexArrays(1, &vertex_array);
            GLuint* buffers[] = {&point_buffer, &index_buffer, &instance_buffer};
            for (GLuint* b : buffers)
                gl.glGenBuffers(1, b);
        }
        if (failed)
            return;
        int before;
        look::gl.glGetIntegerv(0x8894, &before);
        gl.glBindVertexArray(vertex_array);
        fill(0x8893, index_buffer, indices);
        fill(0x8892, point_buffer, points);
        attribute(0, 3, GL_FLOAT, false, sizeof(Vert), offsetof(Vert, p), 0);
        attribute(1, 2, GL_FLOAT, false, sizeof(Vert), offsetof(Vert, t), 0);
        fill(0x8892, instance_buffer, instances);
        attribute(2, 3, GL_FLOAT, false, sizeof(Instance), offsetof(Instance, position), 1);
        attribute(3, 2, GL_SHORT, true, sizeof(Instance), offsetof(Instance, cosine), 1);
        gl.glEnableVertexAttribArray(4);
        gl.glVertexAttribIPointer(4, 1, GL_UNSIGNED_INT, sizeof(Instance), reinterpret_cast<const void*>(offsetof(Instance, rank)));
        gl.glVertexAttribDivisor(4, 1);
        gl.glBindVertexArray(0);
        gl.glBindBuffer(0x8892, before);
    }

    // change: the new rank in the upper 8 bits, the instance below
    static void r_rank(U change)
    {
        if (!program)
            return;
        const U rank = change >> 24, instance = change & 0xffffff;
        int before;
        look::gl.glGetIntegerv(0x8894, &before);
        gl.glBindBuffer(0x8892, instance_buffer);
        gl.glBufferSubData(0x8892, instance * sizeof(Instance) + offsetof(Instance, rank), sizeof rank, &rank);
        gl.glBindBuffer(0x8892, before);
    }

    // the six sides of what the camera sees, from the matrices
    static void sides(float out[6][4])
    {
        float view[16], proj[16], m[16];
        look::gl.glGetFloatv(GL_MODELVIEW_MATRIX, view);
        look::gl.glGetFloatv(GL_PROJECTION_MATRIX, proj);
        for (int c = 0; c < 4; c++)
            for (int r = 0; r < 4; r++)
            {
                m[c * 4 + r] = 0;
                for (int k = 0; k < 4; k++)
                    m[c * 4 + r] += proj[k * 4 + r] * view[c * 4 + k];
            }
        for (int s = 0; s < 6; s++)
            for (int c = 0; c < 4; c++)
                out[s][c] = m[c * 4 + 3] + (s & 1 ? -m[c * 4 + s / 2] : m[c * 4 + s / 2]);
    }

    static bool seen(const Cell& cell, const float side[6][4])
    {
        for (int s = 0; s < 6; s++)
        {
            float d = side[s][3];
            for (int i = 0; i < 3; i++)
                d += side[s][i] * (side[s][i] > 0 ? cell.high[i] : cell.low[i]);
            if (d < 0)
                return false;
        }
        return true;
    }

    static void r_draw(U slot)
    {
        static std::vector<Command> commands;
        if (!program || kinds.empty())
            return;
        const Picture& p = pictures[slot];
        float side[6][4];
        sides(side);
        int program_before, unit, texture;
        look::gl.glGetIntegerv(0x8B8D, &program_before);
        look::gl.glGetIntegerv(0x84E0, &unit);
        look::gl.glActiveTexture(0x84C0);
        look::gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        look::gl.glPushAttrib(GL_ENABLE_BIT);
        look::gl.glUseProgram(program);
        gl.glBindVertexArray(vertex_array);
        int fog = 0;
        if (look::gl.glIsEnabled(GL_FOG))
        {
            look::gl.glGetIntegerv(GL_FOG_MODE, &fog);
            fog = fog == GL_LINEAR ? 1 : fog == GL_EXP ? 2 : 3;
        }
        look::gl.glUniform1i(0, 0);
        look::gl.glUniform1i(1, fog);
        look::gl.glUniform3f(2, p.eye[0], p.eye[1], p.eye[2]);
        gl.glUniform1fv(5, RANKS, p.reach);
        for (const Kind& k : kinds)
        {
            commands.clear();
            for (U c = k.first_cell; c < k.first_cell + k.cell_count; c++)
                if (seen(cells[c], side))
                    commands.push_back({k.index_count, cells[c].count, k.first_index, k.first_point, cells[c].first});
            if (commands.empty())
                continue;
            if (k.see_through)
                look::gl.glEnable(GL_ALPHA_TEST);
            else
                look::gl.glDisable(GL_ALPHA_TEST);
            if (k.see_through == 2)
                look::gl.glEnable(GL_BLEND);
            else
                look::gl.glDisable(GL_BLEND);
            look::gl.glBindTexture(GL_TEXTURE_2D, k.texture);
            look::gl.glUniform3f(3, k.ambient[0], k.ambient[1], k.ambient[2]);
            gl.glUniform1fv(4, 1, &k.limit);
            gl.glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, commands.data(), commands.size(), 0);
        }
        gl.glBindVertexArray(0);
        look::gl.glUseProgram(program_before);
        look::gl.glPopAttrib();
        look::gl.glBindTexture(GL_TEXTURE_2D, texture);
        look::gl.glActiveTexture(unit);
    }

    // the tree's list with position and turn taken out again
    static bool learn(const Tree& t)
    {
        if (!bat::shape || t.list >= bat::MAXLIST)
            return false;
        const bat::Shape& s = bat::shape[t.list];
        if (!s.v || !s.i)
            return false;
        auto old = std::find_if(shapes.begin(), shapes.end(), [&](const Shape& o) { return o.kind == t.kind; });
        if (old != shapes.end())
            shapes.erase(old);
        Shape shape{t.kind, {s.v, s.v + s.nverts}, {s.i, s.i + s.nidx}};
        const float c = 1 - 2 * t.turn[3] * t.turn[3], n = 2 * t.turn[0] * t.turn[3];
        for (Vert& v : shape.points)
        {
            float x = v.p[0] - t.position[0], y = v.p[1] - t.position[1];
            v.p[0] = x * c - y * n;
            v.p[1] = x * n + y * c;
            v.p[2] -= t.position[2];
        }
        shapes.push_back(shape);
        return true;
    }

    // false: the shape of one kind is not known
    static bool add_kinds()
    {
        points.clear();
        indices.clear();
        kinds.clear();
        std::vector<U> learnt;
        for (Tree** p = begin; p != end; p++)
        {
            const Tree& t = **p;
            if (std::find(learnt.begin(), learnt.end(), t.kind) == learnt.end() && learn(t))
                learnt.push_back(t.kind);
            if (std::any_of(kinds.begin(), kinds.end(), [&](const Kind& k) { return k.id == t.kind; }))
                continue;
            kinds.push_back({t.kind, t.texture, t.see_through, {t.ambient[0], t.ambient[1], t.ambient[2]}, t.limit});
        }
        for (Kind& k : kinds)
        {
            auto s = std::find_if(shapes.begin(), shapes.end(), [&](const Shape& o) { return o.kind == k.id; });
            if (s == shapes.end())
                return false;
            k.first_index = indices.size();
            k.index_count = s->indices.size();
            k.first_point = points.size();
            points.insert(points.end(), s->points.begin(), s->points.end());
            indices.insert(indices.end(), s->indices.begin(), s->indices.end());
        }
        return true;
    }

    static U rank_of(const Tree& t)
    {
        return t.felled >= 0.4355f ? GONE : t.rank; // from here on the game hides a flat tree
    }

    static U cell_of(const Tree& t)
    {
        auto along = [](float v)
        {
            return static_cast<U>(max(0, min(static_cast<int>(v) / static_cast<int>(CELL), static_cast<int>(CELLS) - 1)));
        };
        return along(t.position[1]) * CELLS + along(t.position[0]);
    }

    // sorted by kind and cell
    static void add_trees()
    {
        struct Entry
        {
            U key, tree;
        };

        const U count = end - begin;
        std::vector<Entry> order(count);
        for (U i = 0; i < count; i++)
        {
            U kind = 0;
            while (kinds[kind].id != begin[i]->kind)
                kind++;
            order[i] = {kind * CELLS * CELLS + cell_of(*begin[i]), i};
        }
        std::sort(order.begin(), order.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
        cells.clear();
        instances.resize(count);
        place.resize(count);
        for (U i = 0; i < count; i++)
        {
            const Tree& t = *begin[order[i].tree];
            Kind& k = kinds[order[i].key / (CELLS * CELLS)];
            const float c = 1 - 2 * t.turn[3] * t.turn[3], n = 2 * t.turn[0] * t.turn[3];
            place[order[i].tree] = i;
            instances[i] = {{t.position[0], t.position[1], t.position[2]},
                            static_cast<short>(lroundf(c * 32767)),
                            static_cast<short>(lroundf(n * 32767)),
                            rank_of(t)};
            if (!i || order[i].key != order[i - 1].key)
            {
                if (!k.cell_count++)
                    k.first_cell = cells.size();
                cells.push_back({{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}, i, 0});
            }
            Cell& cell = cells.back();
            cell.count++;
            for (int a = 0; a < 3; a++)
            {
                cell.low[a] = min(cell.low[a], t.position[a]);
                cell.high[a] = max(cell.high[a], t.position[a]);
            }
        }
        for (const Kind& k : kinds)
        {
            float wide = 0, high = 0;
            const U last = &k == &kinds.back() ? points.size() : (&k + 1)->first_point;
            for (U i = k.first_point; i < last; i++)
            {
                wide = max(wide, hypotf(points[i].p[0], points[i].p[1]));
                high = max(high, points[i].p[2]);
            }
            for (U c = k.first_cell; c < k.first_cell + k.cell_count; c++)
            {
                for (int a = 0; a < 2; a++)
                {
                    cells[c].low[a] -= wide;
                    cells[c].high[a] += wide;
                }
                cells[c].low[2] -= 1;
                cells[c].high[2] += high;
            }
        }
    }

    static void forget()
    {
        begin = end = nullptr;
        usable = false;
    }

    static void newcontext()
    {
        program = vertex_array = point_buffer = index_buffer = instance_buffer = 0;
        failed = false;
        forget();
    }

    // follows the game's trees: all of them when a battle begins, a few per picture after that
    static void update()
    {
        const BYTE* map = *reinterpret_cast<BYTE**>(*reinterpret_cast<BYTE**>(draw::exe + 0xa78104) + 0x14);
        Tree** b = *reinterpret_cast<Tree** const*>(map + 0x117044);
        Tree** e = *reinterpret_cast<Tree** const*>(map + 0x117048);
        if (b == begin && e == end)
        {
            const U count = usable ? end - begin : 0;
            for (U n = min(static_cast<U>(CHECKS), count); n; n--)
            {
                next_check = (next_check + 1) % count;
                _mm_prefetch(reinterpret_cast<const char*>(&begin[(next_check + 8) % count]->felled), _MM_HINT_T0);
                const Tree& t = *begin[next_check];
                Instance& i = instances[place[next_check]];
                if (i.position[0] != t.position[0] || i.position[1] != t.position[1] || i.position[2] != t.position[2])
                {
                    forget();
                    break;
                }
                const U rank = rank_of(t); // felled, or standing again because the replay was wound back
                if (i.rank != rank)
                {
                    i.rank = rank;
                    lk_run(r_rank, rank << 24 | place[next_check]);
                }
            }
            if (begin == b)
                return;
        }
        begin = b;
        end = e;
        next_check = 0;
        lk_wait([](U) {}, 0); // the drawing thread may still use the old ones
        usable = b != e && add_kinds();
        if (!usable)
            return;
        add_trees();
        lk_wait(r_upload, 0);
        usable = !failed;
        if (usable) // the lists of single far trees are not needed any more: 70 MB with 66,000 trees
            for (Tree** p = begin; p != end; p++)
                bat::lose((*p)->list, 1);
    }

    static bool drawing()
    {
        return look::woods && bat::on && !t_compiling && g_mode == GL_RENDER && mine() && !draw::exe[0xa78114] && !draw::exe[0xa78115] &&
               *reinterpret_cast<int*>(*reinterpret_cast<BYTE**>(draw::exe + 0xa73e24) + 0x14c) != 1; // 1: the shadow map
    }

    // the game has worked out how far away it draws trees of each rank
    static void __cdecl shorten()
    {
        float* r = reinterpret_cast<float*>(draw::exe + 0xa78090);
        if (!drawing())
            return;
        update();
        if (usable)
        {
            // 200: size from which on a tree is flat. The game waits for 1.4 times that before it changes one
            const float scale = *reinterpret_cast<float*>(draw::exe + 0x901a7c), flat = 200 * 1.4f / scale;
            for (U i = 0; i < RANKS; i++)
                r[i] = min(r[i], flat * flat);
        }
        memcpy(reach, r, sizeof reach);
    }

    // after the game's trees
    static void __cdecl draw_far()
    {
        if (!drawing())
            return;
        update();
        if (!usable)
            return;
        if (draw::pend)
            draw::flush();
        Picture& p = pictures[++picture % SLOTS];
        memcpy(p.reach, reach, sizeof reach);
        const BYTE* camera = *reinterpret_cast<BYTE**>(*reinterpret_cast<BYTE**>(draw::exe + 0xa73e24) + 0x2c);
        memcpy(p.eye, camera + 8, sizeof p.eye);
        lk_run(r_draw, picture % SLOTS);
    }

    static void* const* input;

    // in place of cmp [ebp - 14h], 1 and mov eax, [edi + 48h]
    static __declspec(naked) void h_reach()
    {
        __asm
        {
            pushad
            call shorten
            popad
            mov eax, [edi + 48h]
            cmp dword ptr [ebp - 14h], 1
            ret
        }
    }

    // in place of mov eax, [input]
    static __declspec(naked) void h_after()
    {
        __asm
        {
            pushad
            call draw_far
            popad
            mov eax, input
            mov eax, [eax]
            ret
        }
    }

    static bool install()
    {
        static const BYTE at_reach[] = {0x83, 0x7d, 0xec, 0x01, 0x8b, 0x47, 0x48, 0x89, 0x47, 0x4c};
        static const BYTE at_after[] = {0x8b, 0x3d};
        const U reach_at = 0xf2b1d, after_at = 0xf2e98;
        BYTE* exe = draw::exe;
        if (memcmp(exe + reach_at, at_reach, sizeof at_reach) || exe[after_at] != 0xa1 ||
            memcmp(exe + after_at + 5, at_after, sizeof at_after))
            return false;
        input = *reinterpret_cast<void***>(exe + after_at + 1);
        BYTE call[] = {0xe8, 0, 0, 0, 0, 0x66, 0x90};
        *reinterpret_cast<U*>(call + 1) = reinterpret_cast<U>(h_reach) - reinterpret_cast<U>(exe + reach_at + 5);
        if (!draw::put(reach_at, call, 7))
            return false;
        *reinterpret_cast<U*>(call + 1) = reinterpret_cast<U>(h_after) - reinterpret_cast<U>(exe + after_at + 5);
        return draw::put(after_at, call, 5);
    }
}
