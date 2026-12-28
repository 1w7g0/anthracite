// Grass and crops. The game goes over every possible tuft near the camera again for each picture and draws them one by
// one. Here every square of 16 m keeps a list of its tufts, and a picture only turns those in sight to the camera.
#pragma once
#include <memory>
#include <vector>
#include <intrin.h>
#include "camera.h"
#include "draw.h"
#include "look.h"
#include "units.h"

namespace grass
{
    using draw::U;

    enum : U
    {
        SQUARE = 16, // metres
        PER_METRE = 2, // possible tufts, each way
        PATTERN = 239, // the random numbers repeat after this many tufts
        BLADES = 42,
        SHADE = 3, // metres that are in the shade together
        SHADES = SQUARE / SHADE + 2, // of those along a square
        GUSTS = 101, // the wind repeats after this many metres
        FILLS = 40, // new squares per picture, not counting those close by
        RAYS = 8, // shades per picture that are looked up again after the sun has moved. One takes 0.2 ms
        CHECKS = 8, // squares per picture that are compared with the ground
        AWAY = 1000, // ms without a picture after which this may be another battle
        HELD = 700000, // tufts in all lists, 16 MB. Above this the squares out of sight are dropped
        MOST = 20000 // tufts per draw. rthread.h takes 2 MB
    };

    static const float JITTER = .25f; // metres a tuft may stand off its place
    static const float FARTHEST = 400; // metres
    static const float NEARBY = 80; // a square farther away than this only lists tufts that are seen from there
    static const float CLOSE = 60; // metres within which a square has to be there at once
    static const float WIDEST = 2.2f, HIGHEST = 3; // metres from its foot that a tuft may reach

    // the game's
    struct Ground // a square metre
    {
        BYTE kind, a[11];
    };

    struct Kind
    {
        BYTE water, a[15];
        U plant;
        BYTE b[0x94];
    };

    struct Plant
    {
        U id;

        struct
        {
            U blade;
            float upto;
        } shares[10];

        U other;
        float total;
        BYTE a[12];
    };

    struct Blade
    {
        char name[32];
        BYTE thin, a[3]; // most of these are left out from a quarter of the range on
        float range, low, high, width, bend;
        BYTE b[8];
    };

    struct Random
    {
        float which, size, x, y;
        BYTE turned, keep, a[2];
    };

    struct Wind
    {
        float strength, base, time, turn;
        BYTE a[8];
        float x, y;

        struct
        {
            float height, speed, start;
        } waves[9];

        float starts[GUSTS * GUSTS];
    };

    struct Vector
    {
        const void* functions;
        float v[3];
    };

    struct Ray
    {
        const void* functions;
        Vector from, along;
    };

    static_assert(sizeof(Ground) == 12 && sizeof(Kind) == 0xa8 && sizeof(Plant) == 0x68 && sizeof(Blade) == 64 && sizeof(Random) == 20 &&
                      offsetof(Wind, waves) == 0x20 && offsetof(Wind, starts) == 0x8c,
                  "layout");

    struct Tuft
    {
        float x, y, z, height, reach;
        BYTE blade, turned, shade;
    };

    enum : BYTE
    {
        UNKNOWN,
        LIT,
        SHADED,
        OLD // added to the last two
    };

    struct Square
    {
        std::vector<Tuft> tufts; // the ones seen from farthest away come first
        float low, high;
        bool whole; // not only what is seen from afar
        U sum; // of the ground it was made from
        U sun; // the shades belong to this
        U picture; // the last one it was in
        BYTE shades[SHADES * SHADES];
    };

    struct Corner
    {
        float x, y, z, s, t;
    };

    static bool on;
    static std::vector<std::unique_ptr<Square>> squares;
    static const void* owner[3]; // the map, its heights and its ground
    static std::vector<Corner> corners[2][BLADES]; // in the light, in the shade
    static std::vector<U> seen;
    static U sun, picture, held;
    static int fills, rays; // left for this picture
    static ULONGLONG last;

    template <class T>
    static T field(const void* object, U offset)
    {
        return *reinterpret_cast<const T*>(static_cast<const BYTE*>(object) + offset);
    }

    template <class T>
    static const T* table(U rva)
    {
        return reinterpret_cast<const T*>(draw::exe + rva);
    }

    // a function of the game that OpenGL gave it
    template <class T>
    static T* gl(T*, U rva)
    {
        return *table<T*>(rva);
    }

    static float height_at(const BYTE* map, float x, float y)
    {
        return reinterpret_cast<float(__vectorcall*)(const void*, float, float, float)>(draw::exe + 0xf6bc0)(map, 0, x, y);
    }

    static U sum(const BYTE* map, U left, U top)
    {
        const Ground* ground = field<const Ground*>(map, 0x117000);
        const float* heights = field<const float*>(map, 0x9c);
        const U across = field<U>(map, 0x11700c), down = field<U>(map, 0x117010);
        const U wide = field<U>(map, 0xa0), deep = field<U>(map, 0xa4);
        U s = 1;
        for (U y = top; y <= top + SQUARE; y++)
            for (U x = left; x <= left + SQUARE; x++)
            {
                const U kind = x < across && y < down ? ground[y * across + x].kind : 0;
                const U height = x < wide && y < deep ? reinterpret_cast<const U*>(heights)[y * wide + x] : 0;
                s = (_rotl(s, 5) ^ kind ^ height) * 0x9E3779B1u;
            }
        return s;
    }

    static float reach_of(const Blade& blade, bool keep)
    {
        return blade.range * (blade.thin && !keep ? .25f : 1);
    }

    static void fill(const BYTE* map, Square& square, U left, U top, bool whole)
    {
        const Ground* ground = field<const Ground*>(map, 0x117000);
        const int across = field<int>(map, 0x11700c), down = field<int>(map, 0x117010);
        const Random* random = reinterpret_cast<const Random*>(map + 0xac);
        const Kind* kinds = table<Kind>(0x6839b8);
        const Plant* plants = table<Plant>(0x87e3f0);
        const Blade* blades = table<Blade>(0x682ad4);
        const int shade_x = (max(left, 1u) - 1) / SHADE, shade_y = (max(top, 1u) - 1) / SHADE; // a tuft may stand off the square

        square.tufts.clear();
        square.low = 1e9f;
        square.high = -1e9f;
        square.whole = whole;
        square.sum = sum(map, left, top);
        square.sun = sun;
        memset(square.shades, UNKNOWN, sizeof square.shades);
        for (U i = 0; i < SQUARE * PER_METRE; i++)
            for (U j = 0; j < SQUARE * PER_METRE; j++)
            {
                const Random& r = random[(left * PER_METRE + i) % PATTERN * PATTERN + (top * PER_METRE + j) % PATTERN];
                const float x = left + i * (1.f / PER_METRE) + r.x, y = top + j * (1.f / PER_METRE) + r.y;
                const int column = static_cast<int>(x + .5), row = static_cast<int>(y + .5);
                if (column < 0 || row < 0 || column >= across || row >= down)
                    continue;
                const Kind& kind = kinds[ground[row * across + column].kind];
                const Plant& plant = plants[kind.plant];
                if (!kind.plant || plant.total <= r.which)
                    continue;
                U k = 0;
                while (k < 10 && plant.shares[k].upto <= r.which)
                    k++;
                const U id = k < 10 ? plant.shares[k].blade : plant.other;
                if (id >= BLADES)
                    continue;
                const Blade& blade = blades[id];
                const float reach = reach_of(blade, r.keep != 0);
                if (!whole && reach <= NEARBY)
                    continue;
                const float z = kind.water ? *table<float>(0xa74064) - .02f : height_at(map, x, y);
                const int shade = (static_cast<int>(y) / static_cast<int>(SHADE) - shade_y) * static_cast<int>(SHADES) +
                                  static_cast<int>(x) / static_cast<int>(SHADE) - shade_x;
                square.tufts.push_back({x, y, z, blade.low + (blade.high - blade.low) * r.size, reach, static_cast<BYTE>(id), r.turned,
                                        static_cast<BYTE>(max(shade, 0))});
                square.low = min(square.low, z);
                square.high = max(square.high, z);
            }
        std::stable_sort(square.tufts.begin(), square.tufts.end(), [](const Tuft& a, const Tuft& b) { return a.reach > b.reach; });
        square.tufts.shrink_to_fit();
        held += square.tufts.size();
        square.low -= WIDEST;
        square.high += HIGHEST;
    }

    // the game's own calls take two arguments in registers and leave the rest to the caller to clear away
    static bool ask(const void* code, const void* first, const void* second, const U* rest, U count)
    {
        bool answer;
        __asm
        {
            mov esi, esp
            mov eax, count
            mov edx, rest
        more:
            push dword ptr [edx + eax * 4 - 4]
            dec eax
            jnz more
            mov ecx, first
            mov edx, second
            call code
            mov esp, esi
            mov answer, al
        }
        return answer;
    }

    // does anything stand between the middle of these 3 by 3 metres and the sun
    static bool blocked(const BYTE* map, const Tuft& t, const float* to_sun)
    {
        const void *vector = table<BYTE>(0x82127c), *ray = table<BYTE>(0x8211e4);
        const float edge = 1.2f, right = field<float>(map, 4) - edge, bottom = field<float>(map, 8) - edge;
        auto middle = [](float v)
        {
            return (static_cast<int>(v) / static_cast<int>(SHADE) + .5f) * SHADE;
        };
        Vector from = {vector, {max(edge, min(middle(t.x), right)), max(edge, min(middle(t.y), bottom))}}, to = {vector};
        from.v[2] = height_at(map, from.v[0], from.v[1]);
        Ray up = {ray, {vector}, {vector}};
        for (int i = 0; i < 3; i++)
        {
            up.from.v[i] = from.v[i] + to_sun[i];
            up.along.v[i] = from.v[i] - up.from.v[i];
        }
        U box[8] = {reinterpret_cast<U>(&up), reinterpret_cast<U>(&to)};
        memcpy(box + 2, map + 0x1174bc, 24);
        if (!ask(draw::exe + 0x223f20, reinterpret_cast<void*>(1), nullptr, box, 8))
            return false;
        to.v[0] = max(edge, min(to.v[0], right));
        to.v[1] = max(edge, min(to.v[1], bottom));
        const U things[] = {0, 0, 1, field<U>(*table<void*>(0xa7810c), 0x428)};
        return !ask(draw::exe + 0x214ff0, &from, &to, things, 4);
    }

    static bool shaded(const BYTE* map, Square& square, const Tuft& t, const float* to_sun)
    {
        if (square.sun != sun)
        {
            square.sun = sun;
            for (BYTE& shade : square.shades)
                if (shade == LIT || shade == SHADED)
                    shade += OLD;
        }
        BYTE& shade = square.shades[t.shade];
        if (shade == UNKNOWN || shade > OLD && rays-- > 0)
            shade = blocked(map, t, to_sun) ? SHADED : LIT;
        return shade == SHADED || shade == SHADED + OLD;
    }

    struct View
    {
        const float* planes; // six numbers each, the first four are the plane
        int count;
        float eye[3]; // distances are measured from here
        float facing[3]; // and tufts turned to here
        float level; // of detail
        const Wind* wind;
        __m128 starts[3], speeds[3], heights[3]; // of its waves
        const Blade* blades;
    };

    static void set_wind(View& view, const Wind& wind)
    {
        view.wind = &wind;
        for (int i = 0; i < 3; i++)
        {
            const auto* w = wind.waves + i * 3;
            view.starts[i] = _mm_setr_ps(w[0].start + wind.time, w[1].start + wind.time, w[2].start + wind.time, 0);
            view.speeds[i] = _mm_setr_ps(w[0].speed, w[1].speed, w[2].speed, 0);
            view.heights[i] = _mm_setr_ps(w[0].height, w[1].height, w[2].height, 0);
        }
    }

    // how far a tuft with height and bend 1 leans over
    static float gust(const View& view, float x, float y)
    {
        static float known[GUSTS * GUSTS];
        static U when[GUSTS * GUSTS];
        const U at = abs(static_cast<int>(x)) % GUSTS * GUSTS + abs(static_cast<int>(y)) % GUSTS;
        if (when[at] != picture)
        {
            when[at] = picture;
            const __m128 start = _mm_set1_ps(view.wind->starts[at]);
            __m128 total = _mm_setzero_ps();
            for (int i = 0; i < 3; i++)
            {
                const __m128 wave = _mm_sin_ps(_mm_mul_ps(_mm_add_ps(start, view.starts[i]), view.speeds[i]));
                total = _mm_add_ps(total, _mm_mul_ps(wave, view.heights[i]));
            }
            alignas(16) float sums[4];
            _mm_store_ps(sums, total);
            known[at] = (view.wind->base + sums[0] + sums[1] + sums[2]) * view.wind->strength * view.wind->turn / 45;
        }
        return known[at];
    }

    // 0 out of sight, 1 partly, 2 all of it in sight
    static int sight(const View& view, const float* low, const float* high)
    {
        int answer = 2;
        for (int i = 0; i < view.count; i++)
        {
            const float* p = view.planes + i * 6;
            float most = p[3], least = p[3];
            for (int a = 0; a < 3; a++)
            {
                most += p[a] * (p[a] > 0 ? high[a] : low[a]);
                least += p[a] * (p[a] > 0 ? low[a] : high[a]);
            }
            if (most < 0)
                return 0;
            if (least < 0)
                answer = 1;
        }
        return answer;
    }

    static bool in_sight(const View& view, const Tuft& t, float height, float width)
    {
        const float radius = max(height, width) * .5f, z = t.z + height * .5f;
        for (int i = 0; i < view.count; i++)
        {
            const float* p = view.planes + i * 6;
            if (p[0] * t.x + p[1] * t.y + p[2] * z + p[3] < -radius)
                return false;
        }
        return true;
    }

    static void turn(const View& view, const Tuft& t, const Blade& blade, float height, std::vector<Corner>& out)
    {
        const float side = t.turned ? -1.f : 1.f;
        const float x = (t.x - view.facing[0]) * side, y = (t.y - view.facing[1]) * side, z = (t.z - view.facing[2]) * side;
        const float level = x * x + y * y, flat = 1 / sqrtf(level), away = 1 / sqrtf(level + z * z);
        const float right_x = y * flat, right_y = -x * flat;
        float up_x = z * right_y * away * height, up_y = -z * right_x * away * height;
        float up_z = (y * right_x - x * right_y) * away * height;
        if (blade.bend != 0)
        {
            const float lean = gust(view, t.x, t.y) * blade.bend * height;
            const float left = 1 - lean * lean / (4 * height * height), shorter = left > 0 ? sqrtf(left) : 0;
            up_x += view.wind->x * lean * shorter;
            up_y += view.wind->y * lean * shorter;
            up_z -= lean * lean * .5f / height;
        }
        const float half_x = right_x * blade.width * .5f, half_y = right_y * blade.width * .5f;
        const Corner quad[] = {{t.x - half_x, t.y - half_y, t.z, 0, 0},
                               {t.x + half_x, t.y + half_y, t.z, 1, 0},
                               {t.x + half_x + up_x, t.y + half_y + up_y, t.z + up_z, 1, 1},
                               {t.x - half_x + up_x, t.y - half_y + up_y, t.z + up_z, 0, 1}};
        out.insert(out.end(), quad, quad + 4);
    }

    static void collect(const View& view, const BYTE* map, Square& square, float near_by, bool all_in_sight, const float* to_sun)
    {
        for (const Tuft& t : square.tufts)
        {
            const float reach = min(t.reach / view.level, FARTHEST);
            if (reach <= near_by)
                break;
            const float x = t.x - view.eye[0], y = t.y - view.eye[1], z = t.z - view.eye[2];
            const float far_away = sqrtf(x * x + y * y + z * z) / reach;
            if (far_away >= 1)
                continue;
            const Blade& blade = view.blades[t.blade];
            const float height = far_away > .85f ? t.height * (1 - far_away) / .15f : t.height;
            if (!all_in_sight && !in_sight(view, t, height, blade.width))
                continue;
            turn(view, t, blade, height, corners[to_sun && shaded(map, square, t, to_sun)][t.blade]);
        }
    }

    // forgets the squares if this is another map or may be one
    static void watch(const BYTE* map)
    {
        const void* now[] = {map, field<void*>(map, 0x9c), field<void*>(map, 0x117000)};
        const ULONGLONG time = GetTickCount64();
        if (memcmp(now, owner, sizeof now) || time - last > AWAY)
        {
            memcpy(owner, now, sizeof now);
            squares.clear();
            squares.resize(field<U>(map, 0x14) * field<U>(map, 0x18));
            held = 0;
            seen.clear();
        }
        last = time;
    }

    static void prune()
    {
        held = 0;
        for (std::unique_ptr<Square>& square : squares)
            if (square && square->picture != picture)
                square.reset();
            else if (square)
                held += square->tufts.size();
    }

    // the ground may change during a battle
    static void check(const BYTE* map)
    {
        static U next;
        const U across = field<U>(map, 0x14);
        for (U n = min(static_cast<U>(CHECKS), static_cast<U>(seen.size())); n; n--)
        {
            const U at = seen[++next % seen.size()];
            if (squares[at] && squares[at]->sum != sum(map, at % across * SQUARE, at / across * SQUARE))
                squares[at].reset();
        }
    }

    static void collect(const View& view, const BYTE* map, const float* to_sun)
    {
        float range = 0;
        for (U i = 0; i < BLADES; i++)
            range = max(range, view.blades[i].range);
        range = min(range / view.level, FARTHEST);

        const int across = field<int>(map, 0x14), down = field<int>(map, 0x18), size = SQUARE;
        auto place = [&](float v, int count)
        {
            return max(0, min(static_cast<int>(v) / size, count - 1));
        };
        const float* eye = view.eye;
        seen.clear();
        // in the game's order, the last square first
        for (int row = place(eye[1] + range, down); row >= place(eye[1] - range, down); row--)
            for (int column = place(eye[0] + range, across); column >= place(eye[0] - range, across); column--)
            {
                const float left = static_cast<float>(column * size), top = static_cast<float>(row * size);
                const float dx = max(max(left - JITTER - eye[0], eye[0] - left - size - JITTER), 0.f);
                const float dy = max(max(top - JITTER - eye[1], eye[1] - top - size - JITTER), 0.f);
                const float near_by = sqrtf(dx * dx + dy * dy);
                if (near_by >= range)
                    continue;
                std::unique_ptr<Square>& square = squares[row * across + column];
                float low[] = {left - WIDEST, top - WIDEST, 0}, high[] = {left + size + WIDEST, top + size + WIDEST, 0};
                if (square)
                {
                    low[2] = square->low;
                    high[2] = square->high;
                }
                else
                {
                    const float ground = height_at(map, left + size / 2, top + size / 2);
                    low[2] = ground - size * 2;
                    high[2] = ground + size * 2;
                }
                const int visible = sight(view, low, high);
                if (!visible)
                    continue;
                const bool whole = near_by * view.level < NEARBY;
                bool all_in_sight = visible == 2;
                if ((!square || whole && !square->whole) && (near_by < CLOSE || fills-- > 0))
                {
                    if (!square)
                        square = std::make_unique<Square>();
                    fill(map, *square, column * size, row * size, whole);
                    all_in_sight = false; // its height was a guess
                }
                if (!square)
                    continue;
                square->picture = picture;
                seen.push_back(row * across + column);
                collect(view, map, *square, near_by, all_in_sight, to_sun);
            }
    }

    static bool textures_loaded(const BYTE* map)
    {
        for (U i = 0; i < BLADES; i++)
            if (!(corners[0][i].empty() && corners[1][i].empty()) && !field<U>(map, (i * 3 + 0x22e18) * 8 + 4))
                return false;
        return true;
    }

    static void draw_all(const BYTE* map, const BYTE* settings)
    {
        const auto points = gl(glVertexPointer, 0x5d423c);
        const auto texcoords = gl(glTexCoordPointer, 0x5d4278);
        const auto alpha = gl(glAlphaFunc, 0x5d4334);
        const auto bind = reinterpret_cast<void(__vectorcall*)(const void*, U, float, float)>(draw::exe + 0x3e5990);
        alpha(GL_GREATER, .7f);
        for (int shade = 0; shade < 2; shade++)
        {
            if (shade)
                gl(glLightModelfv, 0x5d42c0)(GL_LIGHT_MODEL_AMBIENT, reinterpret_cast<const float*>(settings + 0x4e0));
            for (U i = 0; i < BLADES; i++)
            {
                std::vector<Corner>& c = corners[shade][i];
                if (c.empty())
                    continue;
                bind(map + (i * 3 + 0x22e18) * 8, 1, 0, 1);
                points(3, GL_FLOAT, sizeof(Corner), &c[0].x);
                texcoords(2, GL_FLOAT, sizeof(Corner), &c[0].s);
                for (U at = 0; at < c.size(); at += MOST * 4)
                    gl(glDrawArrays, 0x5d4280)(GL_QUADS, at, min(static_cast<U>(c.size()) - at, MOST * 4));
            }
        }
        points(3, GL_FLOAT, 0, table<float>(0x8bca74));
        texcoords(2, GL_FLOAT, 0, table<float>(0x8bcaa4));
        alpha(GL_GREATER, 0);
    }

    // false: the game has to do it
    static bool __cdecl draw_grass(const BYTE* map, const Vector* to_sun)
    {
        const BYTE* settings = *table<BYTE*>(0xa73e24);
        const BYTE* world = *table<BYTE*>(0xa78104);
        if (!on || field<int>(settings, 0x14c))
            return false;
        if (look::view == 2) // the map view has no grass
            return true;
        const BYTE *camera = field<BYTE*>(settings, 0x2c), *viewer = field<BYTE*>(world, 0x10);
        View view = {reinterpret_cast<const float*>(camera + 0x14c), field<int>(camera, 0x140)};
        memcpy(view.eye, camera + 8, sizeof view.eye);
        memcpy(view.facing, viewer + 8, sizeof view.facing);
        view.level = field<float>(world, 0xb2c0);
        set_wind(view, *reinterpret_cast<const Wind*>(world + 0xb4));
        view.blades = table<Blade>(0x682ad4);
        picture++;
        fills = FILLS;
        rays = RAYS;
        watch(map);
        check(map);
        for (auto& shade : corners)
            for (std::vector<Corner>& c : shade)
                c.clear();
        collect(view, map, to_sun && field<bool>(world, 0x4e) ? to_sun->v : nullptr);
        if (held > HELD)
            prune();
        if (!textures_loaded(map)) // the game's way loads them
            return false;
        draw_all(map, settings);
        return true;
    }

    // in place of mov ecx, [ebx + 24h] and sub ecx, 1: the number of squares to go through
    static __declspec(naked) void h_grass()
    {
        __asm
        {
            push dword ptr [ebp - 0d4h]
            push ebx
            call draw_grass
            add esp, 8
            xor ecx, ecx
            test al, al
            jnz done
            mov ecx, [ebx + 24h]
        done:
            sub ecx, 1
            ret
        }
    }

    // the sun has moved or something has fallen down: the game forgets which places are in the shade
    static void __fastcall h_forget(void* places)
    {
        sun++;
        reinterpret_cast<void(__thiscall*)(void*)>(draw::exe + 0xfc320)(places);
    }

    static bool install()
    {
        static const BYTE before[] = {0x8b, 0x4b, 0x24, 0x83, 0xe9, 0x01, 0x89, 0x8d};
        const U at = 0x326ffe;
        if (!units::ok() || memcmp(draw::exe + at, before, sizeof before))
            return false;
        for (const U call : {0xf15f9u, 0x3ac620u, 0x3cbf6fu})
            if (!camera::recall(call, 0xfc320, static_cast<void*>(h_forget)))
                return false;
        BYTE code[] = {0xe8, 0, 0, 0, 0, 0x90};
        *reinterpret_cast<U*>(code + 1) = reinterpret_cast<U>(h_grass) - reinterpret_cast<U>(draw::exe + at + 5);
        sun = 1;
        return draw::put(at, code, sizeof code);
    }
}
