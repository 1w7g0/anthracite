// The look of the 3D picture
//   MODELS  our shader is appended to the game's own; lkA.w chooses between them
//   GROUND  the game draws it without a shader, ours is in place meanwhile
//   SCREEN  edge smoothing, sharpening, contact shadows and tone, before labels, icons and smoke
// Goes past Coke to Windows' OpenGL, so sizes are real pixels. Coke has its own copy of that DLL: the right one has to be found.
#pragma once
#include <windows.h>
#include <gl/gl.h>
#include <math.h>
#include <stdio.h>
#include <string>

namespace look
{
#include "look.glsl"
    // options, see opts[]
    static int models, ground, sky = 100, shine = 50, leaves = 60, relief = 100, contrast = 50, tint = 60, soft = 2, ao, aa, sharpen, tone,
                               colour = 100, bright = 100, fog = 1, haze, map, sharp, super, view, grid, doors = 1, trees = 1, woods = 1, steady = 1, reach = 1;
    static unsigned survey, kinds_made, share; // heights and kinds of ground of this map, see r_survey and r_kinds

    // words: one per value, or null for a number in per cent. group: heading above it on the graphics page
    struct Opt
    {
        const char *name, *label;
        int* v;
        int lo, hi, step, def;
        const char *words, *group;
    };

    static Opt opts[] = {
        {"models", "Object Lighting", &models, 0, 1, 1, 0, "Original|Improved", "LIGHT"},
        {"ground", "Ground Lighting", &ground, 0, 1, 1, 0, "Original|Improved"},
        {"sky", "Sky Light", &sky, 0, 100, 10, 100},
        {"contrast", "Sun Strength", &contrast, 0, 100, 10, 50},
        {"tint", "Warm Sunlight", &tint, 0, 100, 10, 60},
        {"leaves", "Leaf Translucency", &leaves, 0, 100, 10, 60},
        {"shine", "Surface Shine", &shine, 0, 100, 10, 50},
        {"relief", "Surface Relief", &relief, 0, 100, 10, 100},
        {"map", "Shadow Quality", &map, 0, 2, 1, 0, "Original|Better|Best", "SHADOWS"},
        {"shadows", "Shadow Edges", &soft, 1, 3, 1, 2, "Sharp|Soft|Very Soft"},
        {"reach", "Shadow Distance", &reach, 0, 2, 1, 1, "Original|1 km|2 km"},
        {"ao", "Contact Shadows", &ao, 0, 2, 1, 0, "Off|Normal|Strong"},
        {"sharp", "Distant Texture Detail", &sharp, 0, 1, 1, 0, "Original|High", "IMAGE"},
        {"woods", "Distant Trees", &woods, 0, 1, 1, 1, "Original|Whole Map"},
        {"steady", "Detail Distance", &steady, 0, 3, 1, 1, "Follows Frame Rate|Steady|Farther|Farthest"},
        {"super", "Supersampling", &super, 0, 2, 1, 0, "Off|1.5x|2x"},
        {"aa", "Edge Smoothing", &aa, 0, 1, 1, 0, "Off|On"},
        {"sharpen", "Sharpening", &sharpen, 0, 100, 10, 0},
        {"tone", "Tone Curve", &tone, 0, 100, 10, 0},
        {"colour", "Color Strength", &colour, 50, 150, 5, 100},
        {"bright", "Brightness", &bright, 70, 130, 5, 100},
        {"fog", "Fog Blending", &fog, 0, 1, 1, 1, "Original|Natural"},
        {"haze", "Distance Haze", &haze, 0, 100, 10, 0},
        {"view", "Map View", &view, 0, 2, 1, 0, "Off|Contour Lines|Topographic", "MAP"},
        {"grid", "Map Grid", &grid, 0, 1, 1, 0, "Off|On"},
        {"doors", "Doors and Windows", &doors, 0, 1, 1, 1, "Off|On"},
        {"trees", "Trees", &trees, 0, 1, 1, 1, "Off|On"},
    };
    static constexpr int SHARE_UNIT = 18; // 14 to 17: ground.h
    static char ini[MAX_PATH];

    static void load(const char* file)
    {
        strncpy(ini, file, MAX_PATH - 1);
        for (auto& o : opts)
        {
            int v = GetPrivateProfileIntA("look", o.name, o.def, ini);
            *o.v = v < o.lo ? o.lo : v > o.hi ? o.hi : v;
        }
    }

    static bool set(const char* name, int v)
    {
        for (auto& o : opts)
            if (!strcmp(o.name, name))
            {
                *o.v = v < o.lo ? o.lo : v > o.hi ? o.hi : v;
                return true;
            }
        return false;
    }

    static void save()
    {
        for (auto& o : opts)
        {
            char b[16];
            sprintf(b, "%d", *o.v);
            WritePrivateProfileStringA("look", o.name, b, ini);
        }
    }

#define LK1(G)                                                                                                                             \
    G(GLenum, glGetError, void) G(void, glGetTexEnvfv, GLenum, GLenum, float*)                                                             \
    G(void, glGetLightfv, GLenum, GLenum, float*)                                                                                          \
    G(void, glGetTexLevelParameteriv, GLenum, int, GLenum, int*)                                                                           \
    G(void, glClear, GLbitfield)                                                                                                           \
    G(void, glClearColor, float, float, float, float) G(void, glDepthFunc, GLenum) G(void, glLineWidth, float) G(void, glPointSize, float) \
        G(void, glTexParameterf, GLenum, GLenum, float) G(void, glGetTexEnviv, GLenum, GLenum, int*) G(void, glGetIntegerv, GLenum, int*)  \
            G(void, glGetFloatv, GLenum, float*) G(GLboolean, glIsEnabled, GLenum) G(void, glPushAttrib, GLbitfield)                       \
                G(void, glPopAttrib, void) G(void, glEnable, GLenum) G(void, glDisable, GLenum) G(void, glBegin, GLenum)                   \
                    G(void, glVertex2f, float, float) G(void, glEnd, void) G(void, glViewport, int, int, int, int)                         \
                        G(void, glColorMask, GLboolean, GLboolean, GLboolean, GLboolean) G(void, glDepthMask, GLboolean)                   \
                            G(void, glPolygonMode, GLenum, GLenum) G(void, glGenTextures, GLsizei, GLuint*)                                \
                                G(void, glDeleteTextures, GLsizei, const GLuint*) G(void, glBindTexture, GLenum, GLuint)                   \
                                    G(void, glTexParameteri, GLenum, GLenum, int)                                                          \
                                        G(void, glTexImage2D, GLenum, int, int, int, int, int, GLenum, GLenum, const void*)                \
                                            G(void, glPixelStorei, GLenum, int)                                                            \
                                                G(void, glTexSubImage2D, GLenum, int, int, int, int, int, GLenum, GLenum, const void*)     \
                                                    G(void, glCopyTexSubImage2D, GLenum, int, int, int, int, int, int, int)                \
                                                        G(HGLRC, wglGetCurrentContext, void) G(PROC, wglGetProcAddress, LPCSTR)
#define LK2(G)                                                                                                                             \
    G(void, glGetFramebufferAttachmentParameteriv, GLenum, GLenum, GLenum, int*)                                                           \
    G(void, glActiveTexture, GLenum)                                                                                                       \
    G(GLuint, glCreateShader, GLenum)                                                                                                      \
    G(void, glShaderSource, GLuint, int, const char* const*, const int*) G(void, glCompileShader, GLuint)                                  \
        G(void, glGetShaderiv, GLuint, GLenum, int*) G(void, glGetShaderInfoLog, GLuint, int, int*, char*) G(void, glDeleteShader, GLuint) \
            G(GLuint, glCreateProgram, void) G(void, glAttachShader, GLuint, GLuint) G(void, glLinkProgram, GLuint)                        \
                G(void, glGetProgramiv, GLuint, GLenum, int*) G(void, glGetProgramInfoLog, GLuint, int, int*, char*)                       \
                    G(void, glDeleteProgram, GLuint) G(void, glUseProgram, GLuint) G(int, glGetUniformLocation, GLuint, const char*)       \
                        G(void, glUniform1i, int, int) G(void, glUniform2f, int, float, float)                                             \
                            G(void, glUniform3f, int, float, float, float) G(void, glGetUniformiv, GLuint, int, int*)                      \
                                G(void, glUniform4f, int, float, float, float, float) G(GLenum, glCheckFramebufferStatus, GLenum)          \
                                    G(void, glGenFramebuffers, int, GLuint*) G(void, glDeleteFramebuffers, int, const GLuint*)             \
                                        G(void, glBindFramebuffer, GLenum, GLuint)                                                         \
                                            G(void, glFramebufferTexture2D, GLenum, GLenum, GLenum, GLuint, int)               \
                                                G(void, glFramebufferTextureLayer, GLenum, GLenum, GLuint, int, int)               \
                                                    G(void, glTexStorage3D, GLenum, int, GLenum, int, int, int)
#define G(r, n, ...) r(__stdcall* n)(__VA_ARGS__);

    static struct
    {
        LK1(G) LK2(G)
    } gl;

#undef G
    // Windows' DLL; Coke is between it and us
    static HMODULE lib;
    static bool behind;
    static volatile bool lost; // what was made for the map is gone
    static FILE* note;
    static char logfile[MAX_PATH];

    static void say(const char* f, ...)
    {
        if (!note && logfile[0])
            note = fopen(logfile, "w");
        if (!note)
            return;
        va_list a;
        va_start(a, f);
        vfprintf(note, f, a);
        va_end(a);
        fputc('\n', note);
        fflush(note);
    }

    // the OpenGL behind Coke; calls to another copy of the DLL are quietly ignored
    static HMODULE chained()
    {
        HMODULE m[400];
        DWORD n = 0;
        auto all = reinterpret_cast<BOOL(__stdcall*)(HANDLE, HMODULE*, DWORD, DWORD*)>(
            GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32EnumProcessModules"));
        if (!all || !all(GetCurrentProcess(), m, sizeof m, &n))
            return nullptr;
        // the same DLL has its functions at the same places
        for (DWORD i = 0; i < min(n / 4, 400u); i++)
        {
            if (m[i] == lib)
                continue;
            auto a = reinterpret_cast<DWORD>(GetProcAddress(m[i], "glGetIntegerv")),
                 b = reinterpret_cast<DWORD>(GetProcAddress(lib, "glGetIntegerv")),
                 c = reinterpret_cast<DWORD>(GetProcAddress(m[i], "wglGetProcAddress")),
                 d = reinterpret_cast<DWORD>(GetProcAddress(lib, "wglGetProcAddress"));
            if (a && c && a - reinterpret_cast<DWORD>(m[i]) == b - reinterpret_cast<DWORD>(lib) &&
                c - reinterpret_cast<DWORD>(m[i]) == d - reinterpret_cast<DWORD>(lib))
                return m[i];
        }
        return nullptr;
    }

    // needs a current context
    static bool ready()
    {
        static int st;
        if (st)
            return st > 0;
        if (!lib)
            return false;
        bool ok = true;
        if (behind)
        {
            HMODULE m = chained();
            if (!m)
            {
                st = -1;
                say("the OpenGL that Coke uses was not found: everything stays as in the game");
                return false;
            }
            lib = m;
            behind = false;
        }
#define G(r, n, ...) ok &= (*reinterpret_cast<void**>(&gl.n) = reinterpret_cast<void*>(GetProcAddress(lib, #n))) != nullptr;
        LK1(G)
#undef G
        if (!ok || !gl.wglGetCurrentContext())
            return false;
#define G(r, n, ...)                                                                                                                       \
    {                                                                                                                                      \
        void* p = reinterpret_cast<void*>(gl.wglGetProcAddress(#n));                                                                       \
        ok &= reinterpret_cast<DWORD>(p) > 3 && p != reinterpret_cast<void*>(-1);                                                          \
        *reinterpret_cast<void**>(&gl.n) = p;                                                                                              \
    }
        LK2(G)
#undef G
        // does it answer at all?
        int v[4] = {0, 0, -1, -1};
        if (ok)
            gl.glGetIntegerv(GL_VIEWPORT, v);
        ok = ok && v[2] >= 0;
        st = ok ? 1 : -1;
        if (!ok)
            say("OpenGL functions are missing or do not answer: everything stays as in the game");
        return ok;
    }

    static GLuint compile(GLenum type, const char* const* s, int n, const char* what)
    {
        GLuint h = gl.glCreateShader(type);
        int ok = 0;
        gl.glShaderSource(h, n, s, nullptr);
        gl.glCompileShader(h);
        gl.glGetShaderiv(h, 0x8B81, &ok);
        if (ok)
            return h;
        char b[8000] = "";
        gl.glGetShaderInfoLog(h, sizeof b, nullptr, b);
        say("%s does not compile: %s", what, b);
        gl.glDeleteShader(h);
        return 0;
    }

    static GLuint link(GLuint v, GLuint f, const char* what)
    {
        int ok = 0;
        GLuint p = v && f ? gl.glCreateProgram() : 0;
        if (p)
        {
            gl.glAttachShader(p, v);
            gl.glAttachShader(p, f);
            gl.glLinkProgram(p);
            gl.glGetProgramiv(p, 0x8B82, &ok);
        }
        if (p && !ok)
        {
            char b[8000] = "";
            gl.glGetProgramInfoLog(p, sizeof b, nullptr, b);
            say("%s does not link: %s", what, b);
            gl.glDeleteProgram(p);
            p = 0;
        }
        if (v)
            gl.glDeleteShader(v);
        if (f)
            gl.glDeleteShader(f);
        return p;
    }

    struct Inputs
    {
        int a, b, c, d, leaf;
    };

    static Inputs inputs(GLuint p)
    {
        auto u = [p](const char* n)
        {
            return gl.glGetUniformLocation(p, n);
        };
        return {u("lkA"), u("lkB"), u("lkC"), u("lkD"), u("lkLeaf")};
    }

    static void feed(const Inputs& u, bool on)
    {
        // only the camera is in there now, and the map's third axis is up
        float m[16];
        int v[4];
        gl.glGetFloatv(GL_MODELVIEW_MATRIX, m);
        gl.glGetIntegerv(GL_VIEWPORT, v);
        float n = sqrtf(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
        if (n < 1e-6f)
            n = 1;
        gl.glUniform4f(u.a, m[8] / n, m[9] / n, m[10] / n, on);
        gl.glUniform4f(u.b, static_cast<float>(v[0]), static_cast<float>(v[1]), 2.f / max(v[2], 1), 2.f / max(v[3], 1));
        gl.glUniform4f(u.c, sky / 100.f, shine / 100.f, leaves / 100.f, relief / 100.f);
        gl.glUniform4f(u.d, contrast / 100.f, tint / 100.f, static_cast<float>(soft), static_cast<float>(fog));
    }

    // MODELS
    // mixed: the game's shader, model: the program it is in, better: ours is in there too
    static std::string vert, mix_;
    static GLuint mixed, model;
    static Inputs mi;
    static bool inmodel, better, holes;
    static int leafnow;
    // prog: what the game has in use
    static GLuint prog;

    static bool has(const std::string& s, const char* t)
    {
        return s.find(t) != std::string::npos;
    }

    // the text to use instead, or 0
    static const char* source(GLuint sh, int n, const char* const* s, const int* len)
    {
        if (!s)
            return nullptr;
        std::string t;
        for (int i = 0; i < n; i++)
            if (s[i])
            {
                if (len && len[i] >= 0)
                    t.append(s[i], len[i]);
                else
                    t += s[i];
            }
        if (has(t, "gl_Position") && has(t, "varying vec4 shadowTexCoord"))
        {
            vert = t;
            return nullptr;
        }
        if (sh == mixed)
            mixed = 0;
        if (!has(t, "uniform sampler2DShadow shadowMap") || !ready())
            return nullptr;
        mixed = sh;
        better = false;
        if (vert.empty())
            return nullptr;
        for (const char* k : {"#version 120", "varying vec3 vN", "varying vec2 texCoord", "varying vec4 shadowTexCoord",
                              "uniform sampler2D colorMap", "uniform sampler2D normalMap", "uniform sampler2DShadow shadowMap",
                              "uniform int hasNormalMap", "uniform int currentlyShadowed", "uniform int shouldUseFog", "varying vec3 L["})
            if (!has(t, k))
                return nullptr;
        // a shader mod may differ from the game in how much fog hides: keep it
        size_t v = t.find("#version 120"), l = t.find("varying vec3 L["), m = t.rfind("void main"), c = t.find("clamp(fogFactor,");
        if (m == std::string::npos)
            return nullptr;
        // only the sun lights models so far, whatever number the game writes into its loop
        int lights = 0;
        char def[100];
        for (int i = 0; i < 8; i++)
        {
            sprintf(def, "i = %d;", i);
            if (has(t, def))
                lights = i + 1;
        }
        if (has(t, "for (int i") || has(t, "for(int i") || !lights)
            lights = atoi(&t[l + 15]);
        sprintf(def, "\n#define LK_LIGHTS %d\n#define LK_CLEAREST %f\n", lights, c == std::string::npos ? 0 : atof(&t[c + 16]));
        t.replace(m + 5, 4, "lkGame");
        t.replace(v, 12, "#version 400 compatibility");
        t += def;
        t += LK_COMMON;
        t += LK_MODEL;
        const char *a = vert.c_str(), *b = t.c_str();
        GLuint p = link(compile(0x8B31, &a, 1, "the game's vertex shader"), compile(0x8B30, &b, 1, "model lighting"), "model lighting");
        if (!p)
            return nullptr;
        gl.glDeleteProgram(p);
        mix_ = t;
        better = true;
        say("model lighting is in place");
        return mix_.c_str();
    }

    static void attach(GLuint p, GLuint sh)
    {
        if (mixed && sh == mixed)
            model = p;
    }

    static void linked(GLuint p)
    {
        if (p != model || !p)
            return;
        mi = inputs(p);
        if (mi.a < 0)
            better = false;
    }

    static void leaf(int v)
    {
        if (v == leafnow || !better)
            return;
        leafnow = v;
        gl.glUniform1i(mi.leaf, v);
    }

    // GROUND
    enum
    {
        NONE,
        FIRST,
        BETWEEN,
        SECOND,
        HOLD
    }; // HOLD: the game darkens shadows on some tiles in the middle of the first pass, which is left to it

    static int phase, gmode;
    static bool later; // the far trees and the grass are still to come
    static bool bound, tracked, stale, spare; // spare: this one is left to the game

    static struct
    {
        GLuint p;
        Inputs in;
    } gp[3];

    enum
    {
        LAYERS = 2 // the program for ground.h
    };

    static bool gbad;

    static bool gbuild()
    {
        if (gp[LAYERS].p)
            return true;
        if (gbad || !ready())
            return false;
        gbad = true;
        for (int i = 0; i < 3; i++)
        {
            const char *cut = strchr(strchr(LK_GROUND_V, '\n') + 1, '\n') + 1,
                       *def = i == LAYERS ? "#define GROUND_LAYERS\n" : i ? "#define GROUND_SHADOW\n" : "";
            std::string head(LK_GROUND_V, cut - LK_GROUND_V);
            const char *v[] = {head.c_str(), def, cut}, *f[] = {head.c_str(), def, LK_COMMON, LK_KIND, LK_GROUND_F};
            GLuint p = link(compile(0x8B31, v, 3, "ground"), compile(0x8B30, f, 5, "ground"), "ground");
            if (!p)
                return false;
            gp[i].in = inputs(p);
            gp[i].p = p;
        }
        say("ground lighting is in place");
        gbad = false;
        return true;
    }

    // how the game combines up to four textures, as bits for the shader. -1: not known
    static int recipe()
    {
        char s[5] = "";
        int n = 0, unit;
        gl.glGetIntegerv(0x84E0, &unit);
        auto E = [](GLenum k)
        {
            int v = 0;
            gl.glGetTexEnviv(GL_TEXTURE_ENV, k, &v);
            return v;
        };
        bool end = false, odd = false;
        for (int i = 0; i < 4; i++)
        {
            gl.glActiveTexture(0x84C0 + i);
            if (!gl.glIsEnabled(GL_TEXTURE_2D))
            {
                end = true;
                continue;
            }
            if (end || gl.glIsEnabled(GL_TEXTURE_GEN_S))
                odd = true;
            int m = E(GL_TEXTURE_ENV_MODE);
            char c = '?';
            if (m == GL_MODULATE)
                c = 'M';
            else if (m == GL_REPLACE)
                c = 'R';
            // combined; transparency from the texture
            else if (m == 0x8570 && E(0x8573) == 1 && E(0xD1C) == 1 && E(0x8572) == GL_REPLACE && E(0x8588) == GL_TEXTURE &&
                     E(0x8598) == GL_SRC_ALPHA && E(0x8590) == GL_SRC_COLOR)
            {
                int f = E(0x8571), a = E(0x8580), b = E(0x8581);
                // colours as before; times the light
                if (f == GL_REPLACE && a == 0x8578)
                    c = 'A';
                else if (f == GL_MODULATE && a == 0x8577 && b == 0x8578 && E(0x8591) == GL_SRC_COLOR)
                    c = 'P';
                else if (f == 0x8575 && a == GL_TEXTURE && b == 0x8578 && E(0x8582) == 0x84C2 && E(0x8591) == GL_SRC_COLOR &&
                         E(0x8592) == GL_SRC_COLOR)
                    c = 'L'; // laid over the one before, where the third texture says so
            }
            s[n++] = c;
        }
        gl.glActiveTexture(unit);
        s[n] = 0;
        if (odd)
            return -1;

        static const struct
        {
            const char* s;
            int bits;
        } known[] = {{"M", 0}, {"MM", 1}, {"MA", 8}, {"MMA", 1 | 16}, {"RLP", 2 | 16}, {"RLPM", 2 | 16 | 4}, {"RLPA", 2 | 32}};

        for (auto& k : known)
            if (!strcmp(s, k.s))
                return k.bits;
        static int told;
        if (told++ < 20)
            say("ground with textures %s is left to the game", s);
        return -1;
    }

    static float linewidth();

    // light, fog and view for the ground program in use
    static void dress(const Inputs& in)
    {
        feed(in, true);
        int fog_mode = 0;
        if (gl.glIsEnabled(GL_FOG))
        {
            gl.glGetIntegerv(GL_FOG_MODE, &fog_mode);
            fog_mode = fog_mode == GL_LINEAR ? 1 : fog_mode == GL_EXP ? 2 : 3;
        }
        gmode = fog_mode << 2;
        for (int i = 0; i < 8; i++)
            if (gl.glIsEnabled(GL_LIGHT0 + i))
                gmode |= 16 << i;
        gl.glUniform1i(48, gmode | static_cast<int>(tracked));
        gl.glUniform4f(54, view + grid * .25f, linewidth(), survey ? 1.f : 0.f, kinds_made ? 1.f : 0.f);
        gl.glUniform1i(55, 13);
        gl.glUniform1i(56, 12);
        gl.glUniform1i(68, SHARE_UNIT);
    }

    // just before something is drawn. The last state changes have been made by now
    static void bind()
    {
        int unit;
        gl.glGetIntegerv(0x84E0, &unit);
        gl.glActiveTexture(0x84C1);
        bool two = gl.glIsEnabled(GL_TEXTURE_2D) != 0, shadow = two && gl.glIsEnabled(GL_TEXTURE_GEN_S);
        gl.glActiveTexture(unit);
        if (!gl.glIsEnabled(GL_LIGHTING))
        {
            if (bound)
                gl.glUseProgram(prog);
            bound = stale = false;
            spare = true;
            return;
        } // a layer that is multiplied onto the ground, without light: left to the game
        if (!gbuild())
        {
            phase = phase == FIRST ? BETWEEN : NONE;
            return;
        }
        int r = shadow ? 0 : recipe();
        if (r < 0)
        {
            if (bound)
                gl.glUseProgram(prog);
            bound = stale = false;
            spare = true;
            return;
        }
        auto& p = gp[shadow];
        gl.glUseProgram(p.p);
        spare = false;
        dress(p.in);
        gl.glUniform1i(49, 0);
        gl.glUniform1i(50, 1);
        if (!shadow)
        {
            gl.glUniform1i(51, 2);
            gl.glUniform1i(52, 3);
            gl.glUniform1i(53, r);
        }
        bound = true;
        stale = false;
    }

    static void leave()
    {
        if (bound)
            gl.glUseProgram(prog);
        bound = spare = false;
        phase = NONE;
    }

    static __forceinline void before(bool list)
    {
        if (inmodel)
            leaf(list && holes);
        else if ((phase == FIRST || phase == SECOND) && !((bound || spare) && !stale))
            bind();
    }

    static bool shown; // this picture's solid things are done

    // called from the generated wrappers
    static void enable(GLenum c, bool on)
    {
        if (c == GL_ALPHA_TEST)
            holes = on;
        else if (c == GL_COLOR_MATERIAL)
        {
            if (on && !prog && (ground || view) && !shown)
            {
                leave();
                phase = FIRST;
                tracked = true;
            }
            else if (!on && phase == HOLD)
                tracked = false;
            else if (!on && phase == FIRST)
            {
                tracked = false;
                if (bound)
                    gl.glUniform1i(48, gmode);
            }
        }
        else if ((c == GL_TEXTURE_2D || c == GL_LIGHTING) && (phase == FIRST || phase == SECOND))
            stale = true; // perhaps the second texture
    }

    static void screen(bool rest);
    static void over_seen(), over_next(), over_lost();

    static bool effects()
    {
        return ao || aa || sharpen || tone || haze || colour != 100 || bright != 100;
    }

    static void mask(bool on)
    {
        if (later && !on && !inmodel)
        {
            later = false;
            if (effects())
                screen(true);
        }
        if (phase == NONE)
            return;
        if (on)
        {
            if (phase == SECOND)
                leave();
            else if (phase == HOLD)
                phase = tracked ? FIRST : BETWEEN;
        }
        else if (!prog && phase == FIRST && tracked)
        {
            leave();
            phase = HOLD;
        }
        else if (!prog && (phase == FIRST || phase == BETWEEN))
        {
            leave();
            phase = SECOND;
            tracked = false;
        }
    }

    static void leaving(GLuint p)
    {
        if (inmodel && !p && !shown)
        {
            shown = later = true;
            over_seen();
            if (effects())
                screen(false);
        }
        inmodel = false;
        if (phase == FIRST)
            phase = BETWEEN;
        else if (phase == SECOND)
            phase = NONE;
        bound = false;
    }

    static void used(GLuint p)
    {
        prog = p;
        if (!p || p != model || !ready())
            return;
        inmodel = true;
        leafnow = -1;
        if (better)
            feed(mi, models != 0);
    }

    // as src/rthread.h passes them on
    static void r_enable(unsigned v)
    {
        enable(v & 0x7fffffff, v >> 31);
    }

    static void r_mask(unsigned v)
    {
        mask(v != 0);
    }

    static void r_before(unsigned v)
    {
        before(v != 0);
    }

    static void r_attach(unsigned v)
    {
        attach(v >> 16, v & 0xffff);
    }

    static void resharp();

    static void next()
    {
        over_next();
        resharp();
        shown = later = false;
        if (phase)
            leave();
    }

    // SCREEN
    static struct
    {
        GLuint pic, depth, depth2, ao, fbo, pao, pscreen;
        int w, h;
        bool bad;
    } S;

    enum : BYTE
    {
        PLAIN = 1,
        LEAFY
    };

    // the shadow map and its size; textures with smaller sizes, and whether they are set to sharp
    static GLuint lastt;
    static int lasts;
    static BYTE many[1 << 18]; // 0 no smaller sizes, else its kind
    static int given;

    static void newcontext()
    {
        over_lost();
        memset(&S, 0, sizeof S);
        lastt = 0;
        lasts = 0;
        memset(many, 0, sizeof many);
        survey = kinds_made = share = 0;
        lost = true;
        gp[0].p = gp[1].p = gp[LAYERS].p = 0;
        gbad = false;
        model = mixed = prog = 0;
        phase = NONE;
        bound = inmodel = false;
    }

    static void picture(GLuint& t, int format, int w, int h, GLenum type, bool smooth)
    {
        if (!t)
            gl.glGenTextures(1, &t);
        gl.glBindTexture(GL_TEXTURE_2D, t);
        gl.glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, type, GL_FLOAT, nullptr);
        int f = smooth ? GL_LINEAR : GL_NEAREST;
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    }

    static void cover()
    {
        gl.glBegin(GL_TRIANGLES);
        gl.glVertex2f(-1, -1);
        gl.glVertex2f(3, -1);
        gl.glVertex2f(-1, 3);
        gl.glEnd();
    }

    // SUPERSAMPLING: the map is drawn into a larger picture, which is brought down to size before icons and panels.
    // The game sets its viewport, draws the shadow map, comes back, draws, and sets the viewport again for what is flat.
    // big: our viewport is set; v: the game's; rect: that of the map in the last picture; game: what the game draws into
    static struct
    {
        GLuint fbo, pic, depth, prog;
        int w, h, v[4], rect[4];
        float k, line, point;
        bool on, big, done, good, seen, bad;
        GLuint game;
    } O;

    // The heights of the ground in squares of 8 metres
    struct Survey
    {
        int w, h;
        float at[1];
    };

    static void clamped(int smaller, int larger)
    {
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smaller);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, larger);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    }

    // Texture units 12, 13 and 18 stay with the map: nobody else puts anything there
    static void r_survey(unsigned p)
    {
        Survey* s = reinterpret_cast<Survey*>(p);
        int unit;
        if (ready())
        {
            gl.glGetIntegerv(0x84E0, &unit);
            gl.glActiveTexture(0x84C0 + 13);
            if (!survey)
                gl.glGenTextures(1, &survey);
            gl.glBindTexture(GL_TEXTURE_2D, survey);
            clamped(GL_NEAREST, GL_NEAREST);
            gl.glTexImage2D(GL_TEXTURE_2D, 0, 0x822E, s->w, s->h, 0, GL_RED, GL_FLOAT, s->at);
            gl.glActiveTexture(unit);
        }
        free(s);
    }

    // Kinds of ground, some rows at a time: the whole map would be a big block of memory
    struct Kinds
    {
        int w, h, first, rows;
        BYTE at[1];
    };

    static GLuint raw;

    // makes the texture the shader reads
    static void bake(int w, int h)
    {
        static GLuint program;
        static HGLRC owner;
        if (owner != gl.wglGetCurrentContext())
        {
            owner = gl.wglGetCurrentContext();
            const char *v[] = {LK_SCREEN_V}, *f[] = {"#version 330 compatibility\n", LK_KIND, LK_BAKE};
            program = link(compile(0x8B31, v, 1, "map"), compile(0x8B30, f, 3, "map"), "map");
        }
        if (!program)
            return;
        int fbo, was;
        GLuint yards = 0, target;
        gl.glGetIntegerv(0x8CA6, &fbo);
        gl.glGetIntegerv(0x8B8D, &was);
        gl.glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_VIEWPORT_BIT | GL_POLYGON_BIT);
        for (GLenum e : {GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_ALPHA_TEST, GL_BLEND, GL_COLOR_LOGIC_OP, GL_POLYGON_STIPPLE,
                         GL_DEPTH_TEST})
            gl.glDisable(e);
        gl.glColorMask(1, 1, 1, 1);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glGenFramebuffers(1, &target);
        gl.glBindFramebuffer(0x8D40, target);
        gl.glUseProgram(program);
        gl.glUniform1i(gl.glGetUniformLocation(program, "raw"), 11);
        gl.glUniform1i(gl.glGetUniformLocation(program, "yards"), 12);
        int stage = gl.glGetUniformLocation(program, "stage"), level = gl.glGetUniformLocation(program, "level");

        gl.glActiveTexture(0x84C0 + 12);
        gl.glGenTextures(1, &yards);
        gl.glBindTexture(GL_TEXTURE_2D, yards);
        clamped(GL_NEAREST, GL_NEAREST);
        gl.glTexImage2D(GL_TEXTURE_2D, 0, 0x8229, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        gl.glFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, yards, 0);
        gl.glViewport(0, 0, w, h);
        gl.glUniform1i(stage, 0);
        cover();

        int sizes = 1;
        while (max(w, h) >> sizes)
            sizes++;
        gl.glActiveTexture(0x84C0 + 10);
        if (!kinds_made)
            gl.glGenTextures(1, &kinds_made);
        gl.glBindTexture(GL_TEXTURE_2D, kinds_made);
        clamped(GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
        for (int i = 0; i < sizes; i++)
            gl.glTexImage2D(GL_TEXTURE_2D, i, 0x8229, max(w >> i, 1), max(h >> i, 1), 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        gl.glTexParameteri(GL_TEXTURE_2D, 0x813D, sizes - 1);
        gl.glFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, kinds_made, 0);
        gl.glUniform1i(stage, 1);
        cover();

        // only the level before may be read meanwhile
        gl.glUniform1i(stage, 2);
        gl.glUniform1i(gl.glGetUniformLocation(program, "raw"), 10);
        for (int i = 1; i < sizes; i++)
        {
            gl.glTexParameteri(GL_TEXTURE_2D, 0x813C, i - 1);
            gl.glTexParameteri(GL_TEXTURE_2D, 0x813D, i - 1);
            gl.glFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, kinds_made, i);
            gl.glViewport(0, 0, max(w >> i, 1), max(h >> i, 1));
            gl.glUniform1i(level, 0);
            cover();
        }
        gl.glTexParameteri(GL_TEXTURE_2D, 0x813C, 0);
        gl.glTexParameteri(GL_TEXTURE_2D, 0x813D, sizes - 1);

        gl.glActiveTexture(0x84C0 + SHARE_UNIT);
        gl.glDeleteTextures(1, &share);
        gl.glGenTextures(1, &share);
        gl.glBindTexture(0x8C1A, share);
        gl.glTexStorage3D(0x8C1A, 1, GL_RGBA16, max(w / 2, 1), max(h / 2, 1), 3);
        for (GLenum e : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
            gl.glTexParameteri(0x8C1A, e, GL_LINEAR);
        for (GLenum e : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T})
            gl.glTexParameteri(0x8C1A, e, 0x812F);
        gl.glViewport(0, 0, max(w / 2, 1), max(h / 2, 1));
        for (int i = 0; i < 3; i++)
        {
            gl.glFramebufferTextureLayer(0x8D40, 0x8CE0, share, 0, i);
            gl.glUniform1i(stage, 3 + i);
            cover();
        }

        gl.glActiveTexture(0x84C0 + 10);
        gl.glBindTexture(GL_TEXTURE_2D, 0);
        gl.glActiveTexture(0x84C0 + 12);
        gl.glBindTexture(GL_TEXTURE_2D, kinds_made);
        gl.glDeleteTextures(1, &yards);
        gl.glBindFramebuffer(0x8D40, fbo);
        gl.glDeleteFramebuffers(1, &target);
        gl.glUseProgram(was);
        gl.glPopAttrib();
        say("map: %d x %d m", w, h);
    }

    static void r_kinds(unsigned p)
    {
        Kinds* s = reinterpret_cast<Kinds*>(p);
        int unit, line[4];
        if (ready())
        {
            static const GLenum STORE[] = {GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS};
            for (int i = 0; i < 4; i++)
            {
                gl.glGetIntegerv(STORE[i], line + i);
                gl.glPixelStorei(STORE[i], !i);
            }
            gl.glGetIntegerv(0x84E0, &unit);
            gl.glActiveTexture(0x84C0 + 11);
            if (!s->first)
            {
                gl.glGenTextures(1, &raw);
                gl.glBindTexture(GL_TEXTURE_2D, raw);
                clamped(GL_NEAREST, GL_NEAREST);
                gl.glTexImage2D(GL_TEXTURE_2D, 0, 0x8229, s->w, s->h, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            }
            gl.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, s->first, s->w, s->rows, GL_RED, GL_UNSIGNED_BYTE, s->at);
            if (s->first + s->rows == s->h)
            {
                bake(s->w, s->h);
                gl.glActiveTexture(0x84C0 + 11);
                gl.glDeleteTextures(1, &raw);
                raw = 0;
            }
            gl.glActiveTexture(unit);
            for (int i = 0; i < 4; i++)
                gl.glPixelStorei(STORE[i], line[i]);
        }
        free(s);
    }

    static float linewidth()
    {
        return O.k > 1 ? static_cast<float>(O.k) : 1.f;
    }

    static void over_begin(const int* v)
    {
        if (O.bad)
            return;
        float k = super == 1 ? 1.5f : 2.f;
        int w = static_cast<int>(v[2] * k + .5f), h = static_cast<int>(v[3] * k + .5f), most = 0, unit, tex;
        gl.glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
        if (w > most || h > most)
            return;
        if (!O.prog)
        {
            const char *a = LK_SCREEN_V, *b = LK_OVER;
            O.prog = link(compile(0x8B31, &a, 1, "supersampling"), compile(0x8B30, &b, 1, "supersampling"), "supersampling");
            gl.glGenFramebuffers(1, &O.fbo);
            if (!O.prog)
            {
                O.bad = true;
                return;
            }
        }
        gl.glBindFramebuffer(0x8D40, O.fbo);
        if (O.w != w || O.h != h)
        {
            gl.glGetIntegerv(0x84E0, &unit);
            gl.glActiveTexture(0x84C0);
            gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
            picture(O.pic, GL_RGBA8, w, h, GL_RGBA, true);
            picture(O.depth, 0x81A6, w, h, GL_DEPTH_COMPONENT, false);
            gl.glBindTexture(GL_TEXTURE_2D, tex);
            gl.glActiveTexture(unit);
            gl.glFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, O.pic, 0);
            gl.glFramebufferTexture2D(0x8D40, 0x8D00, GL_TEXTURE_2D, O.depth, 0);
            O.w = w;
            O.h = h;
            if (gl.glCheckFramebufferStatus(0x8D40) != 0x8CD5)
            {
                O.bad = true;
                gl.glBindFramebuffer(0x8D40, 0);
                say("supersampling: this size is not possible");
                return;
            }
            say("supersampling: %d x %d for %d x %d", w, h, v[2], v[3]);
        }
        gl.glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        gl.glDisable(GL_SCISSOR_TEST);
        gl.glColorMask(1, 1, 1, 1);
        gl.glDepthMask(1);
        gl.glClearColor(0, 0, 0, 1);
        gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        gl.glPopAttrib();
        memcpy(O.v, v, 16);
        O.k = k;
        O.on = O.big = true;
        gl.glGetFloatv(GL_LINE_WIDTH, &O.line);
        gl.glGetFloatv(GL_POINT_SIZE, &O.point);
        gl.glLineWidth(O.line * k);
        gl.glPointSize(O.point * k);
        gl.glViewport(0, 0, w, h);
    }

    // colours and depth, which the game reads for the sun's glare. back: set the game's viewport again
    static void over_end(bool back)
    {
        int p0, unit, tex[2];
        O.on = O.big = false;
        O.done = true;
        gl.glBindFramebuffer(0x8D40, 0);
        gl.glGetIntegerv(0x8B8D, &p0);
        gl.glGetIntegerv(0x84E0, &unit);
        for (int i = 1; i >= 0; i--)
        {
            gl.glActiveTexture(0x84C0 + i);
            gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, tex + i);
        }
        gl.glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_VIEWPORT_BIT | GL_POLYGON_BIT);
        for (GLenum e : {GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_ALPHA_TEST, GL_BLEND, GL_COLOR_LOGIC_OP, GL_POLYGON_STIPPLE,
                         0x8037, 0x3000, 0x3001, 0x3002, 0x3003, 0x3004, 0x3005})
            gl.glDisable(e);
        gl.glEnable(GL_DEPTH_TEST);
        gl.glDepthFunc(GL_ALWAYS);
        gl.glColorMask(1, 1, 1, 1);
        gl.glDepthMask(1);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glViewport(O.v[0], O.v[1], O.v[2], O.v[3]);
        gl.glActiveTexture(0x84C1);
        gl.glBindTexture(GL_TEXTURE_2D, O.depth);
        gl.glActiveTexture(0x84C0);
        gl.glBindTexture(GL_TEXTURE_2D, O.pic);
        gl.glUseProgram(O.prog);
        gl.glUniform1i(gl.glGetUniformLocation(O.prog, "pic"), 0);
        gl.glUniform1i(gl.glGetUniformLocation(O.prog, "depth"), 1);
        gl.glUniform4f(gl.glGetUniformLocation(O.prog, "size"), 1.f / O.v[2], 1.f / O.v[3], static_cast<float>(O.v[0]),
                       static_cast<float>(O.v[1]));
        cover();
        for (int i = 1; i >= 0; i--)
        {
            gl.glActiveTexture(0x84C0 + i);
            gl.glBindTexture(GL_TEXTURE_2D, tex[i]);
        }
        gl.glActiveTexture(unit);
        gl.glUseProgram(p0);
        gl.glPopAttrib();
        gl.glLineWidth(O.line);
        gl.glPointSize(O.point);
        if (back)
            gl.glViewport(O.v[0], O.v[1], O.v[2], O.v[3]);
    }

    // the first models of this picture are done: this is the view of the map
    static void over_seen()
    {
        float m[16];
        int v[4];
        if (O.game)
            return;
        gl.glGetFloatv(GL_PROJECTION_MATRIX, m);
        if (O.on)
            memcpy(v, O.v, 16);
        else
            gl.glGetIntegerv(GL_VIEWPORT, v);
        if (m[11] == -1 && v[2] >= 320 && v[3] >= 200)
        {
            memcpy(O.rect, v, 16);
            O.seen = true;
        }
    }

    // the game has set a viewport
    static void r_view(unsigned)
    {
        // as Coke has passed it on
        O.big = false;
        if (O.game || !(super || O.on) || !ready())
            return;
        int v[4];
        gl.glGetIntegerv(GL_VIEWPORT, v);
        if (O.on)
        {
            if (!shown && !memcmp(v, O.v, 16))
            {
                gl.glViewport(0, 0, O.w, O.h);
                O.big = true;
            }
            else
                over_end(false);
        }
        else if (O.good && !O.done && !shown && !memcmp(v, O.rect, 16))
            over_begin(v);
    }

    static void r_bind(unsigned f)
    {
        O.game = f;
        if (!f && O.on)
            gl.glBindFramebuffer(0x8D40, O.fbo);
    }

    // the game asks for its viewport and sets the answer again later
    static void r_peek(unsigned in)
    {
        if (!O.big)
            return;
        if (in)
            gl.glViewport(O.v[0], O.v[1], O.v[2], O.v[3]);
        else
            gl.glViewport(0, 0, O.w, O.h);
    }

    static void r_line(unsigned f)
    {
        if (O.on)
        {
            O.line = *reinterpret_cast<float*>(&f);
            gl.glLineWidth(O.line * O.k);
        }
    }

    static void r_point(unsigned f)
    {
        if (O.on)
        {
            O.point = *reinterpret_cast<float*>(&f);
            gl.glPointSize(O.point * O.k);
        }
    }

    static void over_lost()
    {
        memset(&O, 0, sizeof O);
    }

    static void over_next()
    {
        O.good = O.seen;
        O.seen = O.done = false;
    }

    // the picture is finished, or the game wants to read it
    static void r_done(unsigned)
    {
        if (O.on)
            over_end(true);
    }

    // rest: once more for far trees and grass, drawn after the first labels, where the depth has changed
    static void screen(bool rest)
    {
        static bool went;
        if (!rest)
            went = false;
        else if (!went)
            return;
        int v[4], fd, fr, unit, tex[4], p0;
        float m[16];
        if (S.bad || !ready())
            return;
        gl.glGetIntegerv(0x8CA6, &fd);
        gl.glGetIntegerv(0x8CAA, &fr);
        gl.glGetIntegerv(GL_VIEWPORT, v);
        gl.glGetFloatv(GL_PROJECTION_MATRIX, m);
        // only the full view of the map, with perspective
        if (fd && !(O.on && fd == static_cast<int>(O.fbo)) || v[2] < 320 || v[3] < 200 || m[11] != -1)
            return;
        int w = v[2], h = v[3];
        gl.glGetIntegerv(0x8B8D, &p0);
        gl.glGetIntegerv(0x84E0, &unit);
        static float density, lit[4];
        if (!rest)
        {
            density = 0;
            float d[4], a[16];
            gl.glGetLightfv(GL_LIGHT0, GL_DIFFUSE, d);
            gl.glGetFloatv(GL_LIGHT_MODEL_AMBIENT, a);
            for (int i = 0; i < 3; i++)
            {
                lit[i] = d[i] * .55f + a[i];
                if (lit[i] > 1)
                    lit[i] = 1;
            }
        }
        int fl = rest ? -1 : p0 ? gl.glGetUniformLocation(p0, "shouldUseFog") : -1, fv = 0;
        if (fl >= 0)
            gl.glGetUniformiv(p0, fl, &fv);
        if (fv)
            gl.glGetFloatv(GL_FOG_DENSITY, &density);
        gl.glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_VIEWPORT_BIT | GL_POLYGON_BIT);
        for (int i = 3; i >= 0; i--)
        {
            gl.glActiveTexture(0x84C0 + i);
            gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, tex + i);
        }
        if (!S.pscreen)
        {
            const char *sv = LK_SCREEN_V, *a = LK_AO, *b = LK_SCREEN;
            S.pao = link(compile(0x8B31, &sv, 1, "screen"), compile(0x8B30, &a, 1, "contact shadows"), "contact shadows");
            S.pscreen = link(compile(0x8B31, &sv, 1, "screen"), compile(0x8B30, &b, 1, "screen"), "screen");
            gl.glGenFramebuffers(1, &S.fbo);
            if (!S.pao || !S.pscreen)
                S.bad = true;
            else
                say("screen effects are in place");
        }
        if (!S.bad && (S.w != w || S.h != h))
        {
            S.w = w;
            S.h = h;
            picture(S.pic, GL_RGBA8, w, h, GL_RGBA, true);
            picture(S.depth, 0x81A6, w, h, GL_DEPTH_COMPONENT, false);
            picture(S.depth2, 0x81A6, w, h, GL_DEPTH_COMPONENT, false);
            picture(S.ao, 0x822F /*RG16F*/, (w + 1) / 2, (h + 1) / 2, GL_RGBA, true);
        }
        if (!S.bad)
        {
            for (GLenum e : {GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_ALPHA_TEST, GL_BLEND, GL_COLOR_LOGIC_OP,
                             GL_POLYGON_STIPPLE, 0x8037, 0x3000, 0x3001, 0x3002, 0x3003, 0x3004, 0x3005})
                gl.glDisable(e);
            gl.glColorMask(1, 1, 1, 1);
            gl.glDepthMask(0);
            gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            if (fr != fd)
                gl.glBindFramebuffer(0x8CA8, fd);
            auto U = [](GLuint p, const char* n)
            {
                return gl.glGetUniformLocation(p, n);
            };
            gl.glBindTexture(GL_TEXTURE_2D, S.pic);
            gl.glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, v[0], v[1], w, h);
            if (rest)
            {
                gl.glActiveTexture(0x84C3);
                gl.glBindTexture(GL_TEXTURE_2D, S.depth);
            }
            gl.glActiveTexture(0x84C2);
            gl.glBindTexture(GL_TEXTURE_2D, rest ? S.depth2 : S.depth);
            gl.glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, v[0], v[1], w, h);
            if (ao)
            {
                gl.glBindFramebuffer(0x8D40, S.fbo);
                gl.glFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, S.ao, 0);
                gl.glViewport(0, 0, (w + 1) / 2, (h + 1) / 2);
                gl.glUseProgram(S.pao);
                gl.glUniform1i(U(S.pao, "depth"), 2);
                gl.glUniform4f(U(S.pao, "proj"), m[0], m[5], m[10], m[14]);
                gl.glUniform4f(U(S.pao, "size"), 1.f / w, 1.f / h, static_cast<float>(h), 0);
                gl.glUniform3f(U(S.pao, "how"), 1.6f, ao == 1 ? .6f : 1.f, density);
                cover();
                gl.glBindFramebuffer(0x8D40, fd);
                gl.glViewport(v[0], v[1], w, h);
                gl.glActiveTexture(0x84C1);
                gl.glBindTexture(GL_TEXTURE_2D, S.ao);
            }
            GLuint p = S.pscreen;
            gl.glUseProgram(p);
            gl.glUniform1i(U(p, "pic"), 0);
            gl.glUniform1i(U(p, "ao"), 1);
            gl.glUniform1i(U(p, "depth"), 2);
            gl.glUniform1i(U(p, "old"), 3);
            gl.glUniform4f(U(p, "far"), .70f * lit[0], .78f * lit[1], .86f * lit[2], density > 0 ? 0 : haze / 100.f);
            gl.glUniform4f(U(p, "size"), 1.f / w, 1.f / h, static_cast<float>(w), static_cast<float>(h));
            gl.glUniform2f(U(p, "corner"), static_cast<float>(v[0]), static_cast<float>(v[1]));
            gl.glUniform4f(U(p, "on"), static_cast<float>(aa), sharpen / 100.f, static_cast<float>(ao != 0), static_cast<float>(rest));
            gl.glUniform4f(U(p, "tone"), tone / 100.f, colour / 100.f, bright / 100.f, 0);
            gl.glUniform4f(U(p, "proj"), m[0], m[5], m[10], m[14]);
            cover();
            went = true;
            if (fr != fd)
                gl.glBindFramebuffer(0x8CA8, fr);
        }
        for (int i = 0; i < 4; i++)
        {
            gl.glActiveTexture(0x84C0 + i);
            gl.glBindTexture(GL_TEXTURE_2D, tex[i]);
        }
        gl.glActiveTexture(unit);
        gl.glUseProgram(p0);
        gl.glPopAttrib();
    }

    // SHADOW DETAIL: makes the shadow map larger when the game sets its size (2048)
    static void r_shadow(unsigned)
    {
        if (!ready())
            return;
        int fd, t = 0, kind = 0, was = 0, form = 0, size = map == 2 ? 8192 : map == 1 ? 4096 : 2048, most = 0;
        if (!lastt && size == 2048)
            return;
        gl.glGetIntegerv(0x8CA6, &fd);
        if (!fd)
            return;
        gl.glGetFramebufferAttachmentParameteriv(0x8D40, 0x8D00, 0x8CD0, &kind);
        if (kind != GL_TEXTURE)
            return;
        gl.glGetFramebufferAttachmentParameteriv(0x8D40, 0x8D00, 0x8CD1, &t);
        gl.glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
        if (size > most)
            size = 2048;
        if (static_cast<GLuint>(t) != lastt || size != lasts)
        {
            int unit;
            gl.glGetIntegerv(0x84E0, &unit);
            gl.glActiveTexture(0x84C0);
            gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
            gl.glBindTexture(GL_TEXTURE_2D, t);
            int w;
            gl.glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
            gl.glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, 0x1003, &form);
            if (w != size)
            {
                gl.glTexImage2D(GL_TEXTURE_2D, 0, form, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
                gl.glClear(GL_DEPTH_BUFFER_BIT);
                say("shadow map %d", size);
            }
            gl.glBindTexture(GL_TEXTURE_2D, was);
            gl.glActiveTexture(unit);
            lastt = t;
            lasts = size;
        }
        gl.glViewport(0, 0, size, size);
    }

    // SHARP TEXTURES: anisotropic filtering for every texture with mip levels. Leaves get little of it: there are
    // many layers of them, the full 16 steps took a third of the picture's time in a wood and look the same.
    static void slope(GLuint t)
    {
        gl.glBindTexture(GL_TEXTURE_2D, t);
        gl.glTexParameterf(GL_TEXTURE_2D, 0x84FE, !sharp ? 1.f : many[t] == LEAFY ? 2.f : 16.f);
    }

    // something with holes is drawn with it
    static void r_leafy(unsigned t)
    {
        if (!ready())
            return;
        many[t] = LEAFY;
        int was;
        gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
        slope(t);
        gl.glBindTexture(GL_TEXTURE_2D, was);
    }

    static void r_shrink(unsigned f)
    {
        if (f < 0x2700 || f > 0x2703 || !ready())
            return;
        int t = 0;
        gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &t);
        if (t <= 0 || t >= 1 << 18)
            return;
        many[t] = PLAIN;
        if (sharp)
            gl.glTexParameterf(GL_TEXTURE_2D, 0x84FE, 16);
    }

    // switched: all of them, between two pictures
    static void resharp()
    {
        if (sharp == given || !ready())
            return;
        given = sharp;
        int was;
        gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
        for (int i = 1; i < 1 << 18; i++)
            if (many[i])
                slope(i);
        gl.glBindTexture(GL_TEXTURE_2D, was);
    }

    // The map view leaves out grass and crops: the two calls at 0x726d40 that draw one tuft each (0x7e59f0)
    static BYTE* r_tuft;

    static __declspec(naked) void h_tuft()
    {
        __asm
        {
            cmp view, 2
            je skip
            jmp r_tuft
        skip:
            ret
        }
    }

    static bool installgrass(HMODULE h)
    {
        if (!fix::known(h))
            return false;
        BYTE* exe = reinterpret_cast<BYTE*>(h);
        BYTE* calls[] = {exe + 0x3279d1, exe + 0x327a7b};
        static const BYTE before[] = {0x8d, 0x41, 0x48, 0x50, 0x8d, 0x41, 0x30, 0x50, 0x8d, 0x51, 0x18, 0xe8};
        r_tuft = exe + 0x3e59f0;
        for (BYTE* call : calls)
            if (memcmp(call - 11, before, sizeof before) || call + 5 + *reinterpret_cast<int*>(call + 1) != r_tuft)
                return false;
        for (BYTE* call : calls)
        {
            DWORD o;
            if (!VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &o))
                return false;
            *reinterpret_cast<int*>(call + 1) = reinterpret_cast<BYTE*>(&h_tuft) - (call + 5);
            VirtualProtect(call, 5, o, &o);
            FlushInstructionCache(GetCurrentProcess(), call, 5);
        }
        return true;
    }

    // The game draws no trees while its own setting (Alt-T) is 0. With trees off the map view shows it a 0 instead.
    static void* const* game;
    static BYTE no_trees[0x8d8]; // the setting is at 0x8d4

    static __declspec(naked) void h_trees()
    {
        __asm
        {
            mov eax, game
            mov eax, [eax]
            cmp view, 2
            jne done
            cmp trees, 0
            jne done
            lea eax, no_trees
        done:
            ret
        }
    }

    static bool installtrees(HMODULE h)
    {
        if (!fix::known(h))
            return false;
        BYTE* load = reinterpret_cast<BYTE*>(h) + 0xf28fa; // mov eax, [the game], followed by the comparison
        static const BYTE after[] = {0x83, 0xb8, 0xd4, 0x08, 0x00, 0x00, 0x00};
        DWORD o;
        if (*load != 0xa1 || memcmp(load + 5, after, sizeof after) || !VirtualProtect(load, 5, PAGE_EXECUTE_READWRITE, &o))
            return false;
        game = *reinterpret_cast<void***>(load + 1);
        *load = 0xe8;
        *reinterpret_cast<int*>(load + 1) = reinterpret_cast<BYTE*>(&h_trees) - (load + 5);
        VirtualProtect(load, 5, o, &o);
        FlushInstructionCache(GetCurrentProcess(), load, 5);
        return true;
    }

    // The map view shows place names dark with a light edge: the call at 0x63decf is repeated for each pass
    static BYTE* r_label;
    static void *labelfont, *labelback, *label1, *label2, *label3;
    static float labelx, labely, labelz;
    static void(__stdcall* g_colour)(float, float, float, float);
    static void(__stdcall* g_view)(int, int, int, int);
    static void(__stdcall* g_ask)(GLenum, int*);

    static bool __cdecl labelpass()
    {
        static int n, v[4];
        static const signed char off[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
        if (!n)
            g_ask(GL_VIEWPORT, v);
        if (n < 8)
            g_view(v[0] + off[n][0], v[1] + off[n][1], v[2], v[3]);
        else if (n == 8)
        {
            g_view(v[0], v[1], v[2], v[3]);
            g_colour(.1f, .1f, .12f, 1);
        }
        else
        {
            g_colour(1, 1, 1, 1);
            n = 0;
            return false;
        }
        n++;
        return true;
    }

    static __declspec(naked) void h_label()
    {
        __asm
        {
            cmp view, 2
            je onmap
            jmp r_label
        onmap:
            pop labelback
            pop label1
            pop label2
            pop label3
            mov labelfont, ecx
            movss labelx, xmm1
            movss labely, xmm2
            movss labelz, xmm3
        again:
            call labelpass
            test al, al
            je done
            push label3
            push label2
            push label1
            mov ecx, labelfont
            movss xmm1, labelx
            movss xmm2, labely
            movss xmm3, labelz
            call r_label
            jmp again
        done:
            push labelback
            ret
        }
    }

    static bool installlabels(HMODULE h)
    {
        BYTE *exe = reinterpret_cast<BYTE*>(h), *call = exe + 0x23decf;
        r_label = exe + 0x210eb0;
        if (!fix::known(h) || *call != 0xe8 || call + 5 + *reinterpret_cast<int*>(call + 1) != r_label)
            return false;
        HMODULE own = GetModuleHandleA("opengl32.dll");
        g_colour = reinterpret_cast<decltype(g_colour)>(GetProcAddress(own, "glColor4f"));
        g_view = reinterpret_cast<decltype(g_view)>(GetProcAddress(own, "glViewport"));
        g_ask = reinterpret_cast<decltype(g_ask)>(GetProcAddress(own, "glGetIntegerv"));
        DWORD o;
        if (!g_colour || !g_view || !g_ask || !VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &o))
            return false;
        *reinterpret_cast<int*>(call + 1) = reinterpret_cast<BYTE*>(&h_label) - (call + 5);
        VirtualProtect(call, 5, o, &o);
        FlushInstructionCache(GetCurrentProcess(), call, 5);
        return true;
    }
}
