// The screens outside a battle are a fixed 1024 x 768 box. The finished picture is copied, shown enlarged and
// put back right after the swap, as the game only redraws what changed. The mouse is translated to match.
// If Coke stretches the picture itself, nothing is done here.
#pragma once
#include "unitlist.h"
#include "display.h"

namespace menu
{
    static bool on, lit, saved, sync, busy; // sync: the driver itself waits for the screen
    static float scale = 1;
    static int sw, sh, center_x, center_y;
    static GLuint tex, prog;
    static HGLRC context;
    static int tex_w, tex_h;
#define GL_FUNC(r, n, ...) static r(__stdcall* n)(__VA_ARGS__)
#define GL_FUNCS                                                                                                                           \
    GL_FUNC(GLuint, glCreateShader, GLenum);                                                                                               \
    GL_FUNC(void, glShaderSource, GLuint, int, const char**, const int*);                                                                  \
    GL_FUNC(void, glCompileShader, GLuint);                                                                                                \
    GL_FUNC(GLuint, glCreateProgram);                                                                                                      \
    GL_FUNC(void, glAttachShader, GLuint, GLuint);                                                                                         \
    GL_FUNC(void, glLinkProgram, GLuint);                                                                                                  \
    GL_FUNC(void, glGetProgramiv, GLuint, GLenum, int*);                                                                                   \
    GL_FUNC(int, glGetUniformLocation, GLuint, const char*);                                                                               \
    GL_FUNC(void, glUniform2f, int, float, float);                                                                                         \
    GL_FUNC(void, glUniform1i, int, int)
    GL_FUNCS;
#undef GL_FUNC
    static void(__stdcall* copy_tex_sub)(GLenum, int, int, int, int, int, int, int);

    // Catmull-Rom, clamped to the four nearest pixels so that text gets no halos
    static const char* FRAG =
        "uniform sampler2D t; uniform vec2 s; void main() { vec2 p = gl_TexCoord[0].xy * s, c = floor(p - 0.5) + 0.5, f = p - c;"
        "vec2 a = f * (-0.5 + f * (1.0 - 0.5 * f)), b = 1.0 + f * f * (-2.5 + 1.5 * f), "
        "d = f * (0.5 + f * (2.0 - 1.5 * f)), e = f * f * (-0.5 + 0.5 * f), g = b + d;"
        "vec2 u0 = (c - 1.0) / s, u1 = (c + d / g) / s, u2 = (c + 2.0) / s;"
        "vec3 q = texture2D(t, vec2(u1.x, u0.y)).rgb * g.x * a.y + "
        "texture2D(t, vec2(u0.x, u1.y)).rgb * a.x * g.y + texture2D(t, u1).rgb * g.x * g.y + "
        "texture2D(t, vec2(u2.x, u1.y)).rgb * e.x * g.y + texture2D(t, vec2(u1.x, u2.y)).rgb * g.x * e.y;"
        "q /= g.x * a.y + a.x * g.y + g.x * g.y + e.x * g.y + g.x * e.y;"
        "vec3 k = texture2D(t, c / s).rgb, l = texture2D(t, (c + vec2(1.0, 0.0)) / s).rgb, "
        "m = texture2D(t, (c + vec2(0.0, 1.0)) / s).rgb, n = texture2D(t, (c + 1.0) / s).rgb;"
        "gl_FragColor = vec4(clamp(q, min(min(k, l), min(m, n)), max(max(k, l), max(m, n))), 1.0); }";

    // A widget: +4 parent, +0x10 x,y,w,h (y from the bottom), +0x1e visible, +0x1f enabled,
    // +0x3c children (begin, end), +0x4c what a button does
    static BYTE* root()
    {
        BYTE* in = units::input();
        return in ? *reinterpret_cast<BYTE**>(in + 0x34) : nullptr;
    }

    static short* rect(BYTE* w)
    {
        return reinterpret_cast<short*>(w + 0x10);
    }

    static bool is(BYTE* w, unsigned vt)
    {
        return *reinterpret_cast<BYTE**>(w) == units::exe + vt;
    }

    enum
    {
        BUTTON = 0x822d10,
        DROPDOWN = 0x831ff8,
        POPUP = 0x83202c,
        LIST = 0x8208e0
    };

    // offset of a class's virtual table, found by the type name the compiler left in the exe
    static unsigned classof(const char* name)
    {
        static BYTE *data_begin, *data_end;
        if (!data_begin)
        {
            auto e = units::exe;
            auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(e + reinterpret_cast<IMAGE_DOS_HEADER*>(e)->e_lfanew);
            auto section = IMAGE_FIRST_SECTION(nt);
            data_begin = e + section[1].VirtualAddress;
            data_end = data_begin;
            for (int i = 1; i < nt->FileHeader.NumberOfSections && !memcmp(section[i].Name, i == 1 ? ".rdata" : ".data", 5); i++)
                data_end = e + section[i].VirtualAddress + section[i].Misc.VirtualSize;
        }
        size_t length = strlen(name) + 1;
        BYTE* type = nullptr;
        for (BYTE* p = data_begin; p + length < data_end; p += 4)
            if (!memcmp(p, name, length))
            {
                type = p - 8;
                break;
            }
        if (!type)
            return 0;
        for (BYTE* p = data_begin; p + 20 < data_end; p += 4)
            if (*reinterpret_cast<BYTE**>(p + 12) == type && !*reinterpret_cast<unsigned*>(p) && !*reinterpret_cast<unsigned*>(p + 4))
                for (BYTE* q = data_begin; q + 4 < data_end; q += 4)
                    if (*reinterpret_cast<BYTE**>(q) == p)
                        return static_cast<unsigned>(q + 4 - units::exe);
        return 0;
    }

    // the first thing f returns for a visible child, front to back
    template <class F>
    static BYTE* child(BYTE* w, F f)
    {
        BYTE **b = *reinterpret_cast<BYTE***>(w + 0x3c), **p = *reinterpret_cast<BYTE***>(w + 0x40);
        if (b)
            while (p-- > b)
                if ((*p)[0x1e])
                    if (BYTE* r = f(*p))
                        return r;
        return nullptr;
    }

    // -1: nothing there, 0: something is outside the box, 1: all inside it, 2: and covering all of it
    static int fits(BYTE* w, int depth)
    {
        short* r = rect(w);
        int x0 = (sw - 1024) / 2, y0 = (sh - 768) / 2;
        if (r[2] <= 0 || r[3] <= 0)
            return -1;
        if (r[2] <= 1024 && r[3] <= 768)
            return r[0] >= x0 - 1 && r[1] >= y0 - 1 && r[0] + r[2] <= x0 + 1025 && r[1] + r[3] <= y0 + 769
                       ? (r[2] == 1024 && r[3] == 768 ? 2 : 1)
                       : 0;
        if (r[2] < sw || r[3] < sh || !depth)
            return 0;
        int all = -1;
        child(w,
              [&](BYTE* c) -> BYTE*
              {
                  int f = fits(c, depth - 1);
                  if (f >= 0)
                      all = !f ? 0 : max(all, f);
                  return f ? nullptr : c;
              });
        return all;
    }

    static bool wanted(HDC dc)
    {
        BYTE *in = units::input(), *top = root();
        if (!top)
            return false;
        sw = *reinterpret_cast<int*>(in);
        sh = *reinterpret_cast<int*>(in + 4);
        if (sw < 1024 || sh < 768)
            return false;
        scale = min(sw / 1024.f, sh / 768.f);
        // Coke stretches the picture itself
        HWND h = WindowFromDC(dc);
        RECT c;
        if (!h || !GetClientRect(h, &c) || c.right != sw || c.bottom != sh)
            return false;
        // in a battle
        BYTE *w = units::world(), *view = w ? *reinterpret_cast<BYTE**>(w + 0x20) : nullptr;
        if (view && ulist::seen(view))
        {
            BYTE* t = view;
            for (int i = 0; i < 12 && t && t != top; i++)
                t = *reinterpret_cast<BYTE**>(t + 4);
            if (t == top)
                return false;
        }
        // from the front to the first that covers the rest
        int all = -1;
        child(top,
              [&](BYTE* t) -> BYTE*
              {
                  int f = fits(t, 3);
                  if (f >= 0)
                      all = f;
                  return f == 0 || f == 2 ? t : nullptr;
              });
        center_x = sw / 2;
        center_y = sh / 2;
        return all > 0;
    }

    static BYTE* front()
    {
        BYTE* r = root();
        return r ? child(r, [](BYTE* w) { return w; }) : nullptr;
    }

    static BYTE* const BLOCKED = reinterpret_cast<BYTE*>(1); // a page with nothing to click there hides the one behind it

    static BYTE* find_under(BYTE* w, int x, int y)
    {
        short* r = rect(w);
        if (x < r[0] || y < r[1] || x >= r[0] + r[2] || y >= r[1] + r[3])
            return nullptr;
        if (is(w, BUTTON) || is(w, DROPDOWN))
            return w[0x1f] ? w : BLOCKED;
        BYTE* c = child(w, [&](BYTE* k) { return find_under(k, x, y); });
        return c ? c : is(w, LIST) ? w : *reinterpret_cast<int*>(w + 0x3c) != *reinterpret_cast<int*>(w + 0x40) ? BLOCKED : nullptr;
    }

    static BYTE* under(BYTE* w, int x, int y)
    {
        BYTE* r = find_under(w, x, y);
        return r == BLOCKED ? nullptr : r;
    }

    static BYTE* find_button(BYTE* w, int what)
    {
        return is(w, BUTTON) ? w[0x1f] && *reinterpret_cast<int*>(w + 0x4c) == what ? w : nullptr
                             : child(w, [&](BYTE* k) { return find_button(k, what); });
    }

    // the rectangle a click there would hit
    static bool click_area(int x, int y, short* out)
    {
        BYTE *f = front(), *w = f ? under(f, x, y) : nullptr;
        if (!w)
            return false;
        memcpy(out, rect(w), 8);
        if (!is(w, LIST))
            return true;
        // the row under the mouse, as in 0x4d02b0
        int lx = x - out[0] - 167, ly = y - out[1] - 242, row = 19 - ly / 15,
            n = static_cast<int>(*reinterpret_cast<int**>(w + 0x78) - *reinterpret_cast<int**>(w + 0x74)) -
                *reinterpret_cast<int*>(w + 0x210) * 20;
        if (lx < 0 || lx > 330 || ly < 0 || ly >= 300 || row >= n)
            return false;
        out[0] += 167;
        out[1] += 242 + (19 - row) * 15;
        out[2] = 278;
        out[3] = 15;
        return true;
    }

    static void step();

    static bool prepare(HMODULE m, PROC(__stdcall* gpa)(LPCSTR))
    {
        static int state;
        if (state)
            return state > 0;
        state = -1;
        if (!ulist::ready(m, gpa) ||
            !(*reinterpret_cast<void**>(&copy_tex_sub) = reinterpret_cast<void*>(GetProcAddress(m, "glCopyTexSubImage2D"))))
            return false;
        bool ok = true;
#define GL_FUNC(r, n, ...) ok &= (*reinterpret_cast<void**>(&n) = reinterpret_cast<void*>(gpa(#n))) != nullptr
        GL_FUNCS;
#undef GL_FUNC
        // without shaders: plain smoothing
        if (!ok)
            glCreateProgram = nullptr;
        state = 1;
        return true;
    }

    // turns off everything the game may have left on that would change a plain textured square
    static void set_plain_state(int& prog0, int& array_buf)
    {
        auto& gl = ulist::gl;
        prog0 = array_buf = 0;
        gl.glGetIntegerv(0x8B8D, &prog0);
        gl.glGetIntegerv(0x8894, &array_buf);
        gl.glPushAttrib(GL_ALL_ATTRIB_BITS);
        gl.glPushClientAttrib(0xffffffff);
        if (prog0)
            gl.glUseProgram(0);
        if (array_buf)
            gl.glBindBuffer(0x8892, 0);
        for (int i = 7; i >= 0; i--)
        {
            gl.glActiveTexture(0x84C0 + i);
            gl.glDisable(GL_TEXTURE_2D);
            gl.glDisable(0x806F);
            gl.glDisable(0x8513);
            for (GLenum g = GL_TEXTURE_GEN_S; g <= GL_TEXTURE_GEN_Q; g++)
                gl.glDisable(g);
            gl.glClientActiveTexture(0x84C0 + i);
            gl.glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        }
        for (int i = 0; i < 16; i++)
            gl.glDisableVertexAttribArray(i);
        for (GLenum e : {GL_LIGHTING, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_ALPHA_TEST, GL_FOG,
                         GL_COLOR_LOGIC_OP, GL_POLYGON_STIPPLE, GL_BLEND, 0x809D})
            gl.glDisable(e);
        for (GLenum e : {GL_NORMAL_ARRAY, GL_COLOR_ARRAY, GL_INDEX_ARRAY, GL_EDGE_FLAG_ARRAY, 0x8457, 0x845E})
            gl.glDisableClientState(e);
        gl.glColorMask(1, 1, 1, 1);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glEnable(GL_TEXTURE_2D);
        gl.glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
        gl.glViewport(0, 0, sw, sh);
        for (GLenum e : {GL_TEXTURE, GL_MODELVIEW, GL_PROJECTION})
        {
            gl.glMatrixMode(e);
            gl.glPushMatrix();
            gl.glLoadIdentity();
        }
    }

    static void restore_state(int prog0, int array_buf)
    {
        auto& gl = ulist::gl;
        for (GLenum e : {GL_PROJECTION, GL_MODELVIEW, GL_TEXTURE})
        {
            gl.glMatrixMode(e);
            gl.glPopMatrix();
        }
        gl.glPopClientAttrib();
        gl.glPopAttrib();
        if (array_buf)
            gl.glBindBuffer(0x8892, array_buf);
        gl.glUseProgram(prog0);
    }

    static void draw_square(float u0, float v0, float u1, float v1)
    {
        auto& gl = ulist::gl;
        const float p[8] = {-1, -1, 1, -1, 1, 1, -1, 1}, t[8] = {u0, v0, u1, v0, u1, v1, u0, v1};
        gl.glEnableClientState(GL_VERTEX_ARRAY);
        gl.glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        gl.glVertexPointer(2, GL_FLOAT, 0, p);
        gl.glTexCoordPointer(2, GL_FLOAT, 0, t);
        gl.glDrawArrays(GL_QUADS, 0, 4);
    }

    // the mouse in the unenlarged picture, y from the bottom
    static int mouse_x, mouse_y;
    static bool pressed;

    // brightens or darkens a rectangle of the enlarged picture
    static void shade(const short* r, GLenum src, GLenum dst, BYTE v)
    {
        auto& gl = ulist::gl;
        auto X = [](float x)
        {
            return (x - center_x) * scale * 2 / sw;
        };
        auto Y = [](float y)
        {
            return (y - center_y) * scale * 2 / sh;
        };
        const float x0 = X(r[0]), y0 = Y(r[1]), x1 = X(static_cast<float>(r[0]) + r[2]), y1 = Y(static_cast<float>(r[1]) + r[3]),
                    p[8] = {x0, y0, x1, y0, x1, y1, x0, y1};
        unsigned colors[4];
        for (unsigned& k : colors)
            k = 0xff000000 | v * 0x10101u;
        gl.glEnable(GL_BLEND);
        gl.glBlendEquation(0x8006);
        gl.glBlendFunc(src, dst);
        gl.glDisable(GL_TEXTURE_2D);
        gl.glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        gl.glEnableClientState(GL_COLOR_ARRAY);
        gl.glColorPointer(4, GL_UNSIGNED_BYTE, 0, colors);
        gl.glVertexPointer(2, GL_FLOAT, 0, p);
        gl.glDrawArrays(GL_QUADS, 0, 4);
    }

    // just before the swap
    static void show(HDC dc, HMODULE m, PROC(__stdcall* gpa)(LPCSTR))
    {
        lit = saved = false;
        if (!on || !wanted(dc) || !prepare(m, gpa))
            return;
        auto& gl = ulist::gl;
        HGLRC context_now = gl.wglGetCurrentContext();
        if (context_now != context)
        {
            context = context_now;
            tex = prog = 0;
            tex_w = 0;
        }
        int fbo = 0;
        gl.glGetIntegerv(0x8CA6, &fbo);
        if (fbo)
            return;
        int prog0, array_buf;
        set_plain_state(prog0, array_buf);
        if (!tex)
            gl.glGenTextures(1, &tex);
        gl.glBindTexture(GL_TEXTURE_2D, tex);
        if (tex_w != sw || tex_h != sh)
        {
            tex_w = sw;
            tex_h = sh;
            gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, sw, sh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
        }
        if (!prog && glCreateProgram)
        {
            GLuint s = glCreateShader(0x8B30);
            glShaderSource(s, 1, &FRAG, nullptr);
            glCompileShader(s);
            prog = glCreateProgram();
            glAttachShader(prog, s);
            glLinkProgram(prog);
            int ok = 0;
            glGetProgramiv(prog, 0x8B82, &ok);
            if (!ok)
            {
                prog = 0;
                glCreateProgram = nullptr;
            }
        }
        copy_tex_sub(GL_TEXTURE_2D, 0, 0, 0, 0, 0, sw, sh);
        if (prog)
        {
            gl.glUseProgram(prog);
            glUniform1i(glGetUniformLocation(prog, "t"), 0);
            glUniform2f(glGetUniformLocation(prog, "s"), static_cast<float>(sw), static_cast<float>(sh));
        }
        float hw = sw / scale / 2, hh = sh / scale / 2;
        draw_square((center_x - hw) / sw, (center_y - hh) / sh, (center_x + hw) / sw, (center_y + hh) / sh);
        if (prog)
            gl.glUseProgram(0);
        // black at the sides: old pixels may be left there after a change of size
        const short side[4][4] = {{0, 0, static_cast<short>(center_x - 512), static_cast<short>(sh)},
                                  {static_cast<short>(center_x + 512), 0, static_cast<short>(sw - center_x - 512), static_cast<short>(sh)},
                                  {0, 0, static_cast<short>(sw), static_cast<short>(center_y - 384)},
                                  {0, static_cast<short>(center_y + 384), static_cast<short>(sw), static_cast<short>(sh - center_y - 384)}};
        for (auto& e : side)
            if (e[2] > 0 && e[3] > 0)
                shade(e, GL_ONE, GL_ZERO, 0);
        short r[4];
        if (!busy && click_area(mouse_x, mouse_y, r))
        {
            if (pressed)
                shade(r, GL_ZERO, GL_SRC_COLOR, 170);
            else
            {
                shade(r, GL_DST_COLOR, GL_ONE, 110);
                shade(r, GL_ONE, GL_ONE, 14);
            }
        }
        restore_state(prog0, array_buf);
        lit = saved = true;
    }

    // right after the swap: puts the game's own picture back
    static void shown()
    {
        if (saved)
        {
            saved = false;
            int prog0, array_buf;
            set_plain_state(prog0, array_buf);
            ulist::gl.glBindTexture(GL_TEXTURE_2D, tex);
            draw_square(0, 0, 1, 1);
            restore_state(prog0, array_buf);
        }
        display::pace(sync, lit);
        step();
    }

    static void(__fastcall* r_mouse)(BYTE*, int, int, int, int);
    // buttons that go back: Cancel in the lists, battle set-up and network game; OK in the options
    static const int BACK_BUTTONS[] = {0x14b, 0x155, 0x177, 0x16f, 0x16a, 0x168};
    // the display lists see the mouse and keys first
    static bool (*grab)(int, int, int);
    static bool (*typed)(const MSG*);
    // a click of our own. 1: press next, 2: let go next
    static int click_step, click_x, click_y;
    static bool double_click;

    static void click(int x, int y)
    {
        if (!click_step)
        {
            click_step = 1;
            click_x = x;
            click_y = y;
        }
    }

    static bool click(int what)
    {
        BYTE *f = front(), *b = f ? find_button(f, what) : nullptr;
        if (!b)
            return false;
        short* r = rect(b);
        click(r[0] + r[2] / 2, r[1] + r[3] / 2);
        return true;
    }

    // y from the bottom
    static void __fastcall h_mouse(BYTE* in, int edx, int m, int x, int y)
    {
        if (!lit)
        {
            click_step = 0;
            pressed = false;
            r_mouse(in, edx, m, x, y);
            return;
        }
        x = static_cast<int>(floorf(center_x + (x + .5f - sw / 2.f) / scale));
        y = static_cast<int>(floorf(center_y + (y + .5f - sh / 2.f) / scale));
        mouse_x = x;
        mouse_y = y;
        if (click_step || grab && grab(m, x, y))
            return;
        if (m == 2 || m == 3)
            pressed = true;
        if (m == 4)
            pressed = false;
        r_mouse(in, edx, m, x, y);
        // a double click on a battle presses Fight!
        if (m == 3)
        {
            short r[4];
            BYTE *f = front(), *w = f ? under(f, x, y) : nullptr;
            double_click = w && is(w, LIST) && click_area(x, y, r);
        }
        else if (m == 4 && double_click)
        {
            double_click = false;
            click(0x14d);
        }
    }

    // our own click, one step per picture
    static void step()
    {
        if (!click_step)
            return;
        BYTE* in = units::input();
        if (!lit || !in)
        {
            click_step = 0;
            return;
        }
        r_mouse(in, 0, 0, click_x, click_y);
        if (click_step == 1)
        {
            r_mouse(in, 0, 2, click_x, click_y);
            click_step = 2;
        }
        else
        {
            r_mouse(in, 0, 4, click_x, click_y);
            click_step = 0;
            r_mouse(in, 0, 0, mouse_x, mouse_y);
        }
    }

    // Esc: closes an open drop-down, or else goes back as the screen's own button does
    static bool back()
    {
        BYTE* f = front();
        if (!f)
            return false;
        if (is(f, POPUP))
        {
            short* r = rect(f);
            click(r[0] + r[2] + 5 < sw ? r[0] + r[2] + 5 : r[0] - 5, r[1] + r[3] + 5);
            return true;
        }
        for (int k : BACK_BUTTONS)
            if (click(k))
                return true;
        return false;
    }

    static LRESULT __stdcall h_dispatch(const MSG* m)
    {
        if (lit && typed && typed(m))
            return 0;
        if (lit && m->message == WM_KEYDOWN && m->wParam == VK_ESCAPE && !(m->lParam >> 30 & 1) && back())
            return 0;
        return ulist::h_dispatch(m);
    }

    // the unit list may have hooked the same place before
    static bool install()
    {
        if (on)
            return true;
        BYTE* p = units::exe + 0x3017f0;
        if (!units::ok())
            return false;
        if (*p == 0xE9)
            *reinterpret_cast<BYTE**>(&r_mouse) = p + 5 + *reinterpret_cast<int*>(p + 1);
        else
        {
            if (memcmp(p, "\x51\x53\x8b\xd9\x56", 5))
                return false;
            BYTE* t = static_cast<BYTE*>(VirtualAlloc(nullptr, 64, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
            if (!t)
                return false;
            memcpy(t, p, 5);
            t[5] = 0xE9;
            *reinterpret_cast<unsigned*>(t + 6) = reinterpret_cast<unsigned>(p + 5) - reinterpret_cast<unsigned>(t + 10);
            *reinterpret_cast<BYTE**>(&r_mouse) = t;
        }
        DWORD o;
        if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &o))
            return false;
        *p = 0xE9;
        *reinterpret_cast<unsigned*>(p + 1) = reinterpret_cast<unsigned>(h_mouse) - reinterpret_cast<unsigned>(p) - 5;
        VirtualProtect(p, 5, o, &o);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
        return on = true;
    }
}
