// Near ground in a few draws. The game sets up some forty things for every square of 16 m and every layer on it. Here all
// squares wait in a list and our ground shader looks up by position which layers a square has.
// The blending masks are caught while the game makes its textures from them, once per battle. They never change after that.
#pragma once
#include <algorithm>
#include <vector>
#include "draw.h"
#include "look.h"

namespace ground
{
    using draw::Map;
    using draw::Tile;
    using draw::U;

    enum : U
    {
        MASK = 16, // points per side
        ACROSS = 256, // masks per row and column in one layer of the texture that holds them
        PAGE = MASK * ACROSS,
        GROUPS = 4, // sizes and formats the textures of a map may have
        SLOTS = 256, // draws the drawing thread can be behind
        NOWHERE = ~0u
    };

    // the game's
    struct Kind
    {
        U size, texture;
        BYTE a[16];
    };

    struct Cloud
    {
        BYTE a[0xc];
        float x, y;
        BYTE b[0x10];
        U texture;
        float scale;
    };

    static_assert(sizeof(Kind) == 24 && offsetof(Cloud, texture) == 0x24, "layout");

    template <class T>
    static T field(const void* object, U offset)
    {
        return *reinterpret_cast<const T*>(static_cast<const BYTE*>(object) + offset);
    }

    // main thread
    static bool on;
    static Map* owner; // the masks belong to this map
    static std::vector<U> first_mask; // of every square
    static bool usable, tried;

    // written by the main thread while the drawing thread waits
    static std::vector<BYTE> masks;
    static std::vector<U> squares; // for the shader: two numbers per square, then two per layer
    static std::vector<U> textures; // the kinds of ground of this map
    static int across, down;

    struct Settings
    {
        U whole, cloud;
        float whole_x, whole_y, cloud_scale, cloud_x, cloud_y;
    };

    static Settings settings[SLOTS];
    static U slot;

    // drawing thread
#define GROUNDGL                                                                                                                           \
    G(void, glBindBuffer, GLenum, GLuint)                                                                                                  \
    G(void, glBufferData, GLenum, GLsizeiptr, const void*, GLenum)                                                                         \
    G(void, glCopyImageSubData, GLuint, GLenum, int, int, int, int, GLuint, GLenum, int, int, int, int, GLsizei, GLsizei, GLsizei)         \
    G(void, glGenBuffers, GLsizei, GLuint*)                                                                                                \
    G(void, glGetTextureParameterfv, GLuint, GLenum, float*)                                                                               \
    G(void, glTexBuffer, GLenum, GLenum, GLuint)                                                                                           \
    G(void, glTexStorage3D, GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei)                                                            \
    G(void, glTexSubImage3D, GLenum, int, int, int, int, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*)
#define G(r, n, ...) r(__stdcall* n)(__VA_ARGS__);

    static struct
    {
        GROUNDGL
    } gl;

#undef G

    struct Group
    {
        int width, height, format, levels;
        std::vector<U> textures;
        GLuint array;
    };

    static std::vector<Group> groups;
    static GLuint square_buffer, square_texture, mask_texture;
    static bool uploaded;

    enum
    {
        SQUARE_UNIT = 8, // below are the game's, 12 and 13 belong to look.h
        MASK_UNIT,
        WHOLE_UNIT,
        CLOUD_UNIT,
        KIND_UNIT = 14
    };

    static bool load_functions()
    {
        bool ok = look::ready();
#define G(r, n, ...)                                                                                                                       \
    {                                                                                                                                      \
        void* p = ok ? reinterpret_cast<void*>(look::gl.wglGetProcAddress(#n)) : nullptr;                                                  \
        ok = ok && reinterpret_cast<DWORD>(p) > 3 && p != reinterpret_cast<void*>(-1);                                                     \
        *reinterpret_cast<void**>(&gl.n) = p;                                                                                              \
    }
        GROUNDGL
#undef G
        return ok;
    }

    static void discard_textures()
    {
        for (Group& g : groups)
            look::gl.glDeleteTextures(1, &g.array);
        groups.clear();
        look::gl.glDeleteTextures(1, &mask_texture);
        mask_texture = 0;
    }

    static int sized(int format)
    {
        return format == GL_RGBA || format == 4 ? GL_RGBA8 : format == GL_RGB || format == 3 ? GL_RGB8 : format;
    }

    // Textures of one size and format go into one array, all their smaller sizes included.
    // Afterwards squares holds group and layer instead of the index of the texture
    static bool copy_textures()
    {
        std::vector<U> place;
        for (U texture : textures)
        {
            Group g{};
            look::gl.glBindTexture(GL_TEXTURE_2D, texture);
            look::gl.glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &g.width);
            look::gl.glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &g.height);
            look::gl.glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &g.format);
            for (int width = g.width; width && g.levels < 16;)
                look::gl.glGetTexLevelParameteriv(GL_TEXTURE_2D, ++g.levels, GL_TEXTURE_WIDTH, &width);
            auto same =
                std::find_if(groups.begin(), groups.end(), [&](const Group& o)
                             { return o.width == g.width && o.height == g.height && o.format == g.format && o.levels == g.levels; });
            if (same == groups.end())
                same = groups.insert(groups.end(), g);
            place.push_back((same - groups.begin()) << 8 | same->textures.size());
            same->textures.push_back(texture);
        }
        if (groups.size() > GROUPS)
            return false;
        for (Group& g : groups)
        {
            look::gl.glGenTextures(1, &g.array);
            look::gl.glBindTexture(0x8C1A, g.array);
            gl.glTexStorage3D(0x8C1A, g.levels, sized(g.format), g.width, g.height, g.textures.size());
            for (U layer = 0; layer < g.textures.size(); layer++)
                for (int l = 0; l < g.levels; l++)
                    gl.glCopyImageSubData(g.textures[layer], GL_TEXTURE_2D, l, 0, 0, 0, g.array, 0x8C1A, l, 0, 0, layer,
                                          max(g.width >> l, 1), max(g.height >> l, 1), 1);
            look::say("ground textures: %u of %d x %d, format %x, %d sizes", g.textures.size(), g.width, g.height, g.format, g.levels);
        }
        for (U i = 2 * across * down; i < squares.size(); i += 2)
            squares[i] = place[squares[i]];
        return true;
    }

    static void copy_masks()
    {
        const U count = masks.size() / (MASK * MASK), pages = (count + ACROSS * ACROSS - 1) / (ACROSS * ACROSS);
        std::vector<BYTE> row(PAGE * MASK);
        look::gl.glGenTextures(1, &mask_texture);
        look::gl.glBindTexture(0x8C1A, mask_texture);
        gl.glTexStorage3D(0x8C1A, 1, 0x8229, PAGE, PAGE, max(pages, 1u));
        look::gl.glTexParameteri(0x8C1A, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        look::gl.glTexParameteri(0x8C1A, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (U first = 0; first < count; first += ACROSS)
        {
            for (U m = first; m < min(first + ACROSS, count); m++)
                for (U y = 0; y < MASK; y++)
                    memcpy(&row[y * PAGE + (m - first) * MASK], &masks[(m * MASK + y) * MASK], MASK);
            const U line = first / ACROSS;
            gl.glTexSubImage3D(0x8C1A, 0, 0, line % ACROSS * MASK, line / ACROSS, PAGE, MASK, 1, GL_RED, GL_UNSIGNED_BYTE, row.data());
        }
    }

    static void r_upload(U)
    {
        uploaded = false;
        if (!load_functions() || !look::gbuild())
            return;
        int unit, texture, alignment, row_length, buffer;
        look::gl.glGetIntegerv(0x84E0, &unit);
        look::gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        look::gl.glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        look::gl.glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row_length);
        look::gl.glGetIntegerv(0x88EF, &buffer);
        look::gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        look::gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        gl.glBindBuffer(0x88EC, 0);
        while (look::gl.glGetError())
        {
        }
        discard_textures();
        if (copy_textures())
        {
            copy_masks();
            if (!square_buffer)
            {
                gl.glGenBuffers(1, &square_buffer);
                look::gl.glGenTextures(1, &square_texture);
            }
            gl.glBindBuffer(0x8C2A, square_buffer);
            gl.glBufferData(0x8C2A, squares.size() * sizeof(U), squares.data(), 0x88E4);
            look::gl.glBindTexture(0x8C2A, square_texture);
            gl.glTexBuffer(0x8C2A, 0x8236, square_buffer);
            const GLenum error = look::gl.glGetError();
            uploaded = !error;
            if (error)
                look::say("ground in one go: OpenGL error %x, the game draws it", error);
        }
        look::gl.glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        look::gl.glPixelStorei(GL_UNPACK_ROW_LENGTH, row_length);
        gl.glBindBuffer(0x88EC, buffer);
        look::gl.glBindTexture(GL_TEXTURE_2D, texture);
        look::gl.glActiveTexture(unit);
    }

    static void bind(U unit, GLenum target, GLuint texture)
    {
        look::gl.glActiveTexture(0x84C0 + unit);
        look::gl.glBindTexture(target, texture);
    }

    // which: slot, and in bit 16 whether the squares show the picture of the whole map
    static void r_begin(U which)
    {
        const Settings& s = settings[which & 0xffff];
        const bool whole = which >> 16 != 0;
        const auto& program = look::gp[look::LAYERS];
        int unit;
        float bias; // the game's choice of smaller sizes goes with its own units
        look::gl.glGetIntegerv(0x84E0, &unit);
        look::gl.glActiveTexture(0x84C0);
        look::gl.glGetTexEnvfv(0x8500, 0x8501, &bias);
        look::gl.glUseProgram(program.p);
        look::dress(program.in);
        bind(SQUARE_UNIT, 0x8C2A, square_texture);
        bind(MASK_UNIT, 0x8C1A, mask_texture);
        bind(WHOLE_UNIT, GL_TEXTURE_2D, s.whole);
        bind(CLOUD_UNIT, GL_TEXTURE_2D, s.cloud);
        for (U i = 0; i < groups.size(); i++)
        {
            bind(KIND_UNIT + i, 0x8C1A, groups[i].array);
            // the player can change these
            const GLenum names[] = {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, 0x84FE, 0x8501};
            for (GLenum name : names)
            {
                float value;
                gl.glGetTextureParameterfv(groups[i].textures[0], name, &value);
                look::gl.glTexParameterf(0x8C1A, name, value);
            }
        }
        look::gl.glActiveTexture(unit);
        look::gl.glUniform1i(57, SQUARE_UNIT);
        look::gl.glUniform1i(58, MASK_UNIT);
        look::gl.glUniform1i(59, WHOLE_UNIT);
        look::gl.glUniform1i(60, CLOUD_UNIT);
        for (U i = 0; i < GROUPS; i++)
            look::gl.glUniform1i(61 + i, KIND_UNIT + i);
        look::gl.glUniform2f(65, whole ? s.whole_x : 0, s.whole_y);
        look::gl.glUniform4f(66, s.cloud_scale, s.cloud_x, s.cloud_y, exp2f(bias));
        look::gl.glUniform2f(67, static_cast<float>(across), static_cast<float>(down));
    }

    static void r_end(U)
    {
        look::gl.glUseProgram(look::prog);
        look::bound = false;
        look::stale = true;
    }

    static void forget()
    {
        owner = nullptr;
        usable = tried = false;
    }

    static void newcontext()
    {
        groups.clear();
        square_buffer = square_texture = mask_texture = 0;
        forget();
    }

    // the game is about to make a texture of a mask
    static void __cdecl note_mask(Tile* t, U layer, const BYTE* data)
    {
        if (!on)
            return;
        const U count = t->map->nx * t->map->ny, index = t->iy * t->map->nx + t->ix;
        if (owner != t->map || tried || first_mask.size() != count)
        {
            owner = t->map;
            usable = tried = false;
            first_mask.assign(count, NOWHERE);
            masks.clear();
        }
        if (layer == 1)
            first_mask[index] = masks.size() / (MASK * MASK);
        try
        {
            masks.insert(masks.end(), data, data + MASK * MASK);
        }
        catch (const std::bad_alloc&)
        {
            std::vector<BYTE>().swap(masks);
            on = usable = false; // the game draws the ground from now on
        }
    }

    static bool list_squares(Map* map)
    {
        const Kind* kinds = field<const Kind*>(map, 0x116f50);
        const float* scales = field<const float*>(map, 0x116f4c);
        const U count = map->nx * map->ny;
        std::vector<U> index(field<U>(map, 0x2c), NOWHERE); // of a kind's texture
        across = map->nx;
        down = map->ny;
        textures.clear();
        squares.assign(count * 2, 0);
        for (U i = 0; i < count; i++)
        {
            const Tile* t = map->tile_list[i];
            const U *kind = field<const U*>(t, 0x94), *end = field<const U*>(t, 0x98);
            const U at = (t->iy * across + t->ix) * 2;
            if (end - kind > 1 && first_mask[at / 2] == NOWHERE)
                return false;
            squares[at] = squares.size() / 2 << 8 | end - kind;
            squares[at + 1] = first_mask[at / 2];
            for (; kind != end; kind++)
            {
                if (*kind >= index.size())
                    return false;
                if (index[*kind] == NOWHERE)
                {
                    index[*kind] = textures.size();
                    textures.push_back(kinds[*kind].texture);
                }
                squares.push_back(index[*kind]);
                squares.push_back(reinterpret_cast<const U&>(scales[*kind]));
            }
        }
        return true;
    }

    static bool prepare(Map* map)
    {
        if (map != owner)
            return false;
        if (!tried)
        {
            tried = true;
            usable = list_squares(map);
            if (usable)
            {
                lk_wait(r_upload, 0);
                usable = uploaded;
            }
            std::vector<BYTE>().swap(masks);
            std::vector<U>().swap(squares);
        }
        return usable;
    }

    // runs[1] shows layers, runs[2] the picture of the whole map
    static void begin(bool whole)
    {
        const Map* map = draw::seen;
        Settings& s = settings[++slot % SLOTS];
        const Cloud* cloud = field<const Cloud*>(map, 0x116f68);
        s.whole = field<U>(map, 0x116fa0);
        s.whole_x = 16.f / (field<int>(map, 0x116fa4) * field<int>(map, 0x116fac));
        s.whole_y = 16.f / (field<int>(map, 0x116fa8) * field<int>(map, 0x116fb0));
        s.cloud = cloud ? cloud->texture : 0;
        s.cloud_scale = cloud ? cloud->scale : 0;
        s.cloud_x = cloud ? cloud->x : 0;
        s.cloud_y = cloud ? cloud->y : 0;
        lk_run(r_begin, slot % SLOTS | whole << 16);
    }

    static void end()
    {
        lk_run(r_end, 0);
    }

    using Square = void(__thiscall*)(Tile*);
    using Triangles = void(__thiscall*)(Tile*, U blend, U units);

    static void __fastcall h_square(Tile* t)
    {
        BYTE* exe = draw::exe;
        if (on && (look::ground || look::view) && draw::tiles_wait() && prepare(t->map))
        {
            draw::into = field<bool>(t, 0x3a) ? 2 : 1;
            draw::refused = false;
            reinterpret_cast<Triangles>(exe + 0x322180)(t, 0, 4);
            draw::into = 0;
            if (!draw::refused)
                return;
        }
        reinterpret_cast<Square>(exe + 0x321390)(t);
    }

    static void* make_texture;

    static __declspec(naked) void h_mask()
    {
        __asm
        {
            push ecx
            push edx
            push dword ptr [esp + 2ch]
            push dword ptr [ebp - 14h]
            push dword ptr [ebp - 30h]
            call note_mask
            add esp, 12
            pop edx
            pop ecx
            jmp [make_texture]
        }
    }

    // needed before a battle is loaded
    static bool install()
    {
        struct
        {
            U at, to;
            void* mine;
        } sites[] = {{0x31e6d6, 0x3e4af0, static_cast<void*>(h_mask)}, {0x31f712, 0x321390, static_cast<void*>(h_square)}};

        BYTE* exe = draw::exe;
        for (const auto& s : sites)
            if (exe[s.at] != 0xe8 || *reinterpret_cast<U*>(exe + s.at + 1) != s.to - s.at - 5)
                return false;
        make_texture = exe + sites[0].to;
        for (const auto& s : sites)
        {
            const U offset = reinterpret_cast<U>(s.mine) - reinterpret_cast<U>(exe + s.at + 5);
            if (!draw::put(s.at + 1, &offset, 4))
                return false;
        }
        return true;
    }
}
