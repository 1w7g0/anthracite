// Anthracite: an opengl32.dll between the game and OpenGL. Loads the parts, sets them up and can measure frame times.
// The measurements (only with logs switched on):
//   frames.csv   one row per frame          calls.csv    cost of each GL function (sampled frames only)
//   samples.csv  CPU sampling               system.csv   memory, GPU load and vsync, once a second
//   lists.csv    every display list         shaders/     shader sources, and programs.txt with uniform names
//   trace_N.txt  every call of one frame, prefixed with the caller's address in the exe; pick_N.txt the same for a click
// Ctrl+Shift+F9 starts a new scene, F11 skips drawing for a few seconds, F12 traces one frame.
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <psapi.h>
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <gl/gl.h>
#include "GL/glext.h"
#include "fixes.h"
#include "smooth.h"
#include "stream.h"
#include "models.h"
#include "trees.h"
#include "box.h"
static FARPROC gl_function(HMODULE, LPCSTR);
#define GetProcAddress gl_function // their drawing must pass through rthread.h as well
#include "camera.h"
#include "input.h"
#include "tint.h"
#include "menu.h"
#include "options.h"
#undef GetProcAddress
#include "look.h" // runs where the drawing is done
#define GetProcAddress gl_function
#include "app6.h"
#include "graphics.h"
#include "mapmarks.h"
#include "patches.h"
#undef GetProcAddress
#include "turn.h"
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "psapi.lib")
#include <tlhelp32.h>
#define CALLER ((unsigned)_ReturnAddress() - g_exe)

extern "C" __declspec(dllexport) const char anthracite_marker[] = "ANTHRACITE-MARKER";

using u64 = unsigned long long;

static volatile bool g_active, g_sampled, g_trace, g_null;
static GLenum g_mode = GL_RENDER;
static DWORD g_exe, g_text, g_textend;
static __declspec(thread) bool t_compiling;
static __declspec(thread) unsigned t_curlist, t_flags;
static DWORD g_tid;
static FILE *g_tracef, *g_frames, *g_calls, *g_samples, *g_info;

static __forceinline bool mine()
{
    return __readfsdword(0x24) == g_tid;
}

static void tr(const char* f, ...)
{
    if (!g_tracef)
        return;
    va_list a;
    va_start(a, f);
    vfprintf(g_tracef, f, a);
    va_end(a);
}

static void trf(const GLfloat* v, int n)
{
    if (g_tracef && v)
    {
        fprintf(g_tracef, "#v");
        for (int i = 0; i < n; i++)
            fprintf(g_tracef, " %.9g", v[i]);
        fprintf(g_tracef, "\n");
    }
}

// geometry accounting (display lists replay geometry the per-call counters cannot see)
enum
{
    MAXLIST = 1 << 20,
    K_LIST = 0,
    K_ARR,
    K_IMM,
    K_PIX,
    K_N
};

struct ListInfo
{
    unsigned verts, draws, calls, builds, caller;
    unsigned char flags;
};

static ListInfo* g_list;
static unsigned g_maxlist;
static unsigned g_verts[K_N], g_draws[K_N], g_seldraws, g_flistcalls;
static volatile long g_fnewlists;

static __forceinline ListInfo* L(GLuint l)
{
    return g_list && l < MAXLIST ? g_list + l : nullptr;
}

static __forceinline void addgeo(int k, unsigned v, unsigned d)
{
    if (t_compiling)
    {
        if (auto p = L(t_curlist))
        {
            p->verts += v;
            p->draws += d;
        }
    }
    else if (g_mode != GL_RENDER)
        g_seldraws += d;
    else
    {
        g_verts[k] += v;
        g_draws[k] += d;
    }
}

static void h_draw(int k, GLsizei n)
{
    addgeo(k, n > 0 ? n : 0, 1);
}

static void h_vert()
{
    addgeo(K_IMM, 1, 0);
}

static void h_call(GLuint l)
{
    if (!t_compiling)
        g_flistcalls++;
    if (auto p = L(l))
    {
        addgeo(K_LIST, p->verts, p->draws);
        p->calls++;
    }
}

static bool h_plain(GLuint l)
{
    auto p = L(l);
    return p && p->draws && !p->flags;
} // geometry only: safe to skip

static void h_newlist(GLuint l, unsigned caller)
{
    InterlockedIncrement(&g_fnewlists);
    t_curlist = l;
    t_flags = 0;
    t_compiling = true;
    if (auto p = L(l))
    {
        p->verts = p->draws = 0;
        p->builds++;
        p->caller = caller;
        if (l > g_maxlist)
            g_maxlist = l;
    }
}

static void h_endlist()
{
    t_compiling = false;
    if (auto p = L(t_curlist))
        p->flags = static_cast<unsigned char>(t_flags);
}

static void trace_pick();

static void h_rendermode(GLenum m)
{
    if (mine())
    {
        if (m == GL_SELECT && g_mode == GL_RENDER)
            trace_pick();
        g_mode = m;
    }
}

static void ensure_logs();
static void h_source(unsigned sh, GLsizei n, const char* const* s, const GLint* len);
static void h_uniform(unsigned prog, const char* name);
static void h_attach(unsigned prog, unsigned sh);
static void h_state();

struct Timed;
extern unsigned* const g_pcnt;
extern u64* const g_pcyc;

struct Timed
{
    int id;
    u64 t;

    __forceinline Timed(int i) : id(i)
    {
        t = __rdtsc();
    }

    __forceinline void done()
    {
        if (id >= 0)
        {
            u64 e = __rdtsc() - t;
            if (g_sampled && mine())
            {
                g_pcnt[id]++;
                g_pcyc[id] += e;
            }
            id = -1;
        }
    }

    __forceinline ~Timed()
    {
        done();
    }
};

#pragma warning(disable : 4102 4414)
static FILE* g_drawcsv;
#include "draw.h"
#include "batch.h"
#include "still.h"
#include "decals.h"
#include "detail.h"
#include "moving.h"

static void draw::b_all()
{
    bat::flush();
}

static void draw::b_waiting()
{
    bat::drawall();
}

static void draw::b_forget()
{
    bat::forget();
}

static bool draw::b_on()
{
    return bat::on;
}

static bool draw::b_tex(unsigned unit, unsigned id)
{
    return bat::set1(unit ? bat::RELIEF : bat::TEX, id);
}

static bool draw::b_cap(unsigned c, unsigned v)
{
    return bat::cap(c, v);
}

static bool draw::b_uni(int loc, int v)
{
    return bat::on && loc < bat::NU && bat::set1(bat::UNI + loc, static_cast<unsigned>(v));
}

static PROC(__stdcall* r_GPA)(LPCSTR);

static void g_unit(GLenum u)
{
    static void(__stdcall * f)(GLenum);
    if (!f)
        f = reinterpret_cast<void(__stdcall*)(GLenum)>(r_GPA("glActiveTexture"));
    f(u);
}

static void lk_run(void (*f)(unsigned), unsigned a);
static void lk_wait(void (*f)(unsigned), unsigned a); // returns when it is done
#include "woods.h"
#include "ground.h"
#include "grass.h"
static const char* lk_source(unsigned sh, int n, const char* const* s, const int* len); // src/look.h, on the thread that draws
#include "wrappers.inc"
#define R(f) reinterpret_cast<decltype(&::f)>(g_real[F_##f])

static bool draw::pointers()
{ // the OpenGL functions the merged draws need
    static int ok;
    if (ok)
        return ok > 0;
    auto g = [](const char* a)
    {
        PROC p = r_GPA(a);
        return reinterpret_cast<DWORD>(p) > 3 && p != reinterpret_cast<PROC>(-1) ? static_cast<void*>(p) : nullptr;
    };
    *reinterpret_cast<void**>(&p_Bind) = g("glBindBuffer");
    *reinterpret_cast<void**>(&p_Gen) = g("glGenBuffers");
    *reinterpret_cast<void**>(&p_Data) = g("glBufferData");
    *reinterpret_cast<void**>(&p_Sub) = g("glBufferSubData");
    *reinterpret_cast<void**>(&p_Client) = g("glClientActiveTexture");
    *reinterpret_cast<void**>(&p_Multi) = g("glMultiTexCoord2f");
    *reinterpret_cast<void**>(&p_MDE) = g("glMultiDrawElementsBaseVertex");
    ok = p_Bind && p_Gen && p_Data && p_Sub && p_Client && p_Multi && p_MDE ? 1 : -1;
    return ok > 0;
}

static void draw_tiles();
static void draw_quads();

static void draw_run()
{
    if (draw::nrt)
        draw_tiles();
    if (draw::nrun)
        draw_quads();
}

static void draw::askunit()
{
    GLint v = 0;
    R(glGetIntegerv)(0x84E0, &v);
    v -= 0x84c0 - 1;
    if (v > 0 && v <= UN)
        unit = runit = v;
}

static void draw::settle()
{ // carry out the held-back texture matrix; a waiting run is drawn first, with the old one
    if (mpend)
    {
        mpend = false;
        if (!m_same())
        {
            draw_run();
            if (runit != unit)
            {
                runit = unit;
                g_unit(0x84c0 - 1 + unit);
            }
            R(glLoadIdentity)();
            for (U i = 0; i < want.n; i++)
            {
                auto& o = want.o[i];
                if (o.op == 'T')
                    R(glTranslatef)(o.x, o.y, o.z);
                else
                    R(glScalef)(o.x, o.y, o.z);
            }
        }
    }
}

static void draw::flush()
{ // before every OpenGL call that is not recognised as a repeat
    if (!pend)
        return;
    bat::flush();
    settle();
    draw_run();
    if (runit != unit)
    {
        runit = unit;
        g_unit(0x84c0 - 1 + unit);
    }
    pend = false;
}

static void arrays_off()
{
    R(glDisableClientState)(GL_INDEX_ARRAY);
    R(glDisableClientState)(GL_EDGE_FLAG_ARRAY);
    R(glDisableClientState)(0x8457);
    R(glDisableClientState)(0x845E);
}

static void draw_tiles()
{
    using namespace draw;
    if (runs[0].count && (look::models || look::ground || look::view))
        lk_run(look::r_before, 0);
    nrt = 0;
    cn.truns++;
    R(glPushClientAttrib)(GL_CLIENT_VERTEX_ARRAY_BIT);
    if (!tibo)
        p_Gen(1, &tibo);
    p_Bind(0x8892, tvbo);
    p_Bind(0x8893, tibo);
    if (sent != ntri)
    {
        p_Data(0x8893, ntri * 2, tri, 0x88E4);
        sent = ntri;
    }
    arrays_off();
    const U z = sizeof(Point);
    for (int u = 7; u >= 0; u--)
    {
        p_Client(0x84c0 + u);
        if (u > 3)
        {
            R(glDisableClientState)(GL_TEXTURE_COORD_ARRAY);
            continue;
        }
        R(glEnableClientState)(GL_TEXTURE_COORD_ARRAY);
        R(glTexCoordPointer)(2, GL_FLOAT, z, reinterpret_cast<void*>(offsetof(Point, t)));
    }
    R(glEnableClientState)(GL_VERTEX_ARRAY);
    R(glVertexPointer)(3, GL_FLOAT, z, nullptr);
    R(glEnableClientState)(GL_COLOR_ARRAY);
    R(glColorPointer)(3, GL_FLOAT, z, reinterpret_cast<void*>(offsetof(Point, c)));
    R(glEnableClientState)(GL_NORMAL_ARRAY);
    R(glNormalPointer)(GL_BYTE, z, reinterpret_cast<void*>(offsetof(Point, n)));
    for (Run& r : runs)
    {
        const U n = r.count;
        if (!n)
            continue;
        r.count = 0;
        const bool ours = &r != runs;
        if (ours)
            ground::begin(&r == runs + 2);
        p_MDE(GL_TRIANGLES, r.n, GL_UNSIGNED_SHORT, r.at, n, r.base);
        if (ours)
            ground::end();
    }
    R(glPopClientAttrib)();
}

// glDrawRangeElements: true if the game draws the example of a group of decals. The whole group takes its place
static bool decals::group()
{
    if (!drawing)
        return false;
    if (!drawing_count)
        return true;
    if (draw::pend)
        draw::flush();
    if (look::models || look::ground || look::view)
        lk_run(look::r_before, 0);
    R(glPushClientAttrib)(GL_CLIENT_VERTEX_ARRAY_BIT);
    bind();
    arrays_off();
    for (int u = 7; u >= 0; u--)
    {
        draw::p_Client(0x84c0 + u);
        if (u)
            R(glDisableClientState)(GL_TEXTURE_COORD_ARRAY);
    }
    const U stride = sizeof(Point);
    R(glVertexPointer)(3, GL_FLOAT, stride, nullptr);
    R(glNormalPointer)(GL_FLOAT, stride, reinterpret_cast<void*>(offsetof(Point, normal)));
    R(glTexCoordPointer)(2, GL_FLOAT, stride, reinterpret_cast<void*>(offsetof(Point, texcoord)));
    draw::p_MDE(GL_TRIANGLES, counts.data() + drawing_first, GL_UNSIGNED_SHORT, offsets.data() + drawing_first, drawing_count,
                bases.data() + drawing_first);
    R(glPopClientAttrib)();
    draw::p_Bind(0x8892, draw::arraybuf);
    if (bat::on)
        bat::spoil();
    drawing_count = 0;
    return true;
}

static void draw_quads()
{
    if (look::models || look::ground || look::view)
        lk_run(look::r_before, 1);
    using namespace draw;
    U n = nrun;
    nrun = 0;
    if (n < FEW)
    {
        cn.single += n;
        for (U i = 0; i < n; i++)
            R(glCallList)(run[i]);
        return;
    }
    cn.runs++;
    cn.quads += n;
    R(glPushClientAttrib)(GL_CLIENT_VERTEX_ARRAY_BIT);
    if (!vbo)
    {
        p_Gen(1, &vbo);
        p_Gen(1, &ibo);
    }
    p_Bind(0x8892, vbo);
    const U z = sizeof(Vert);
    if (nq > cap)
    {
        cap = min(static_cast<U>(NQ), nq + nq / 2 + 1024);
        p_Data(0x8892, cap * 4 * z, pool, 0x88E4);
        dirtylo = ~0u;
        dirtyhi = 0;
    }
    else if (dirtylo < dirtyhi)
    {
        p_Sub(0x8892, dirtylo * 4 * z, (dirtyhi - dirtylo) * 4 * z, pool + dirtylo * 4);
        dirtylo = ~0u;
        dirtyhi = 0;
    }
    U* o = idx;
    for (U i = 0; i < n; i++, o += 6)
    {
        U v = (slot[run[i]] - 1) * 4;
        o[0] = v;
        o[1] = v + 1;
        o[2] = v + 2;
        o[3] = v;
        o[4] = v + 2;
        o[5] = v + 3;
    }
    p_Bind(0x8893, ibo);
    p_Data(0x8893, n * 24, idx, 0x88E0);
    arrays_off();
    R(glDisableClientState)(GL_COLOR_ARRAY);
    for (int u = 7; u >= 0; u--)
    {
        p_Client(0x84c0 + u);
        if (u > 1)
        {
            R(glDisableClientState)(GL_TEXTURE_COORD_ARRAY);
            continue;
        }
        R(glEnableClientState)(GL_TEXTURE_COORD_ARRAY);
        R(glTexCoordPointer)(2, GL_FLOAT, z, reinterpret_cast<void*>(u ? offsetof(Vert, t1) : offsetof(Vert, t0)));
    }
    R(glEnableClientState)(GL_VERTEX_ARRAY);
    R(glVertexPointer)(3, GL_FLOAT, z, nullptr);
    R(glEnableClientState)(GL_NORMAL_ARRAY);
    R(glNormalPointer)(GL_BYTE, z, reinterpret_cast<void*>(offsetof(Vert, n)));
    R(glDrawElements)(GL_TRIANGLES, n * 6, GL_UNSIGNED_INT, nullptr);
    R(glPopClientAttrib)();
    const Vert& v = pool[(slot[run[n - 1]] - 1) * 4 + 3];
    R(glNormal3bv)(static_cast<const GLbyte*>(v.n));
    R(glTexCoord2f)(v.t0[0], v.t0[1]);
    p_Multi(0x84c1, v.t1[0], v.t1[1]); // what the last list leaves behind
}

#include "batchdraw.h"
#undef R
unsigned* const g_pcnt = g_cnt;
u64* const g_pcyc = g_cyc;

static int fid(const char* n)
{
    for (int i = 0; i < NFUNC; i++)
        if (!strcmp(g_name[i], n))
            return i;
    return -1;
}

static int I_GetFloatv, I_GetIntegerv, I_GetMaterialfv;

static void h_state()
{
    float m[16];
    GLint tex = 0, prog = 0;
    using GF = void(__stdcall*)(GLenum, GLfloat*);
    using GI = void(__stdcall*)(GLenum, GLint*);
    if (t_compiling)
        return;
    (static_cast<GF>(g_real[I_GetFloatv]))(GL_MODELVIEW_MATRIX, m);
    fprintf(g_tracef, "#mv");
    for (float f : m)
        fprintf(g_tracef, " %.9g", f);
    (static_cast<GF>(g_real[I_GetFloatv]))(GL_PROJECTION_MATRIX, m);
    fprintf(g_tracef, "\n#pr");
    for (float f : m)
        fprintf(g_tracef, " %.9g", f);
    (static_cast<GI>(g_real[I_GetIntegerv]))(GL_TEXTURE_BINDING_2D, &tex);
    (static_cast<GI>(g_real[I_GetIntegerv]))(GL_CURRENT_PROGRAM, &prog);
    fprintf(g_tracef, "\n#tex %d prog %d\n", tex, prog);
    using GM = void(__stdcall*)(GLenum, GLenum, GLfloat*);
    fprintf(g_tracef, "#mat"); // ambient, diffuse, specular, shininess, then the scene's ambient light
    static const GLenum mats[] = {GL_AMBIENT, GL_DIFFUSE, GL_SPECULAR, GL_SHININESS};
    for (GLenum e : mats)
    {
        GLfloat v[4] = {};
        (static_cast<GM>(g_real[I_GetMaterialfv]))(GL_FRONT, e, v);
        fprintf(g_tracef, " %g %g %g %g ", v[0], v[1], v[2], v[3]);
    }
    (static_cast<GF>(g_real[I_GetFloatv]))(GL_LIGHT_MODEL_AMBIENT, m);
    fprintf(g_tracef, "| %g %g %g\n", m[0], m[1], m[2]);
}

// real library
static HMODULE g_self, g_sys; // g_sys: the next OpenGL in line, normally the Windows one
static int g_chain; // 1 = chained DLL in use, -1 = asked for but failed to load
static char g_dir[MAX_PATH];
static BOOL(__stdcall* r_Swap)(HDC);
static BOOL(__stdcall* r_MC)(HDC, HGLRC);
static BOOL(__stdcall* r_GdiSwap)(HDC);
static HGLRC(__stdcall* r_CurCtx)();
static double g_qpf, g_t0;

static double now()
{
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart * 1000.0 / g_qpf;
}

#include "rthread.h"

static void lk_run(void (*f)(unsigned), unsigned a)
{
    rt::run(f, a);
}

static void lk_wait(void (*f)(unsigned), unsigned a)
{
    rt::run(f, a);
    if (rt::here())
        rt::sync(rt::C_CALL);
}

static const char* lk_source(unsigned sh, int n, const char* const* s, const int* len)
{
    if (!rt::here())
        return look::source(sh, n, s, len);

    static struct
    {
        unsigned sh;
        int n;
        const char* const* s;
        const int* len;
        const char* r;
    } q;

    q = {sh, n, s, len, nullptr};
    rt::run([](unsigned) { q.r = look::source(q.sh, q.n, q.s, q.len); }, 0);
    rt::sync(rt::C_CALL);
    return q.r;
}

static FARPROC gl_function(HMODULE m, LPCSTR n)
{
    return rt::proc(m, n);
}

// GPU span: from the frame's first command to its last on the GPU's clock, gaps included: an upper limit.
// Only calls that don't block: reading the clock directly can stall.
enum
{
    RING = 16
};

static struct
{
    HGLRC ctx;
    bool ok;
    GLuint q[RING][2];
    bool busy[RING];
    int open;
} G;

static PFNGLGENQUERIESPROC qGen;
static PFNGLQUERYCOUNTERPROC qCtr;
static PFNGLGETQUERYOBJECTIVPROC qIv;
static PFNGLGETQUERYOBJECTUI64VPROC qU64;
static double g_span = -1;

static void gpu_begin(unsigned frame)
{
    HGLRC c = r_CurCtx();
    G.open = -1;
    if (!c)
        return;
    if (G.ctx != c)
    {
        memset(&G, 0, sizeof G);
        G.ctx = c;
        G.open = -1;
        g_span = -1;
        qGen = reinterpret_cast<PFNGLGENQUERIESPROC>(r_GPA("glGenQueries"));
        qCtr = reinterpret_cast<PFNGLQUERYCOUNTERPROC>(r_GPA("glQueryCounter"));
        qIv = reinterpret_cast<PFNGLGETQUERYOBJECTIVPROC>(r_GPA("glGetQueryObjectiv"));
        qU64 = reinterpret_cast<PFNGLGETQUERYOBJECTUI64VPROC>(r_GPA("glGetQueryObjectui64v"));
        G.ok = qGen && qCtr && qIv && qU64;
        if (G.ok)
            qGen(RING * 2, &G.q[0][0]);
    }
    if (!G.ok)
        return;
    int s = frame % RING;
    if (G.busy[s])
    { // queued 16 frames ago
        GLint a = 0;
        qIv(G.q[s][1], GL_QUERY_RESULT_AVAILABLE, &a);
        if (!a)
            return;
        GLuint64 t0, t1;
        qU64(G.q[s][0], GL_QUERY_RESULT, &t0);
        qU64(G.q[s][1], GL_QUERY_RESULT, &t1);
        G.busy[s] = false;
        g_span = static_cast<double>(t1 - t0) / 1e6;
    }
    qCtr(G.q[s][0], GL_TIMESTAMP);
    G.open = s;
}

static void gpu_end()
{
    if (G.open >= 0 && G.ctx == r_CurCtx())
    {
        qCtr(G.q[G.open][1], GL_TIMESTAMP);
        G.busy[G.open] = true;
    }
    G.open = -1;
}

// time the game spends deliberately waiting (hooked in the exe's import table)
static u64 g_waitcyc;
static int g_waitdepth;

struct Wait
{
    u64 t;
    bool on;

    Wait() : on(g_tid && mine())
    {
        if (on)
        {
            g_waitdepth++;
            t = __rdtsc();
        }
    }

    ~Wait()
    {
        if (on && --g_waitdepth == 0)
            g_waitcyc += __rdtsc() - t;
    }
};

static decltype(&Sleep) r_Sleep;
static decltype(&WaitForSingleObject) r_WSO;
static decltype(&WaitForSingleObjectEx) r_WSOE;
static decltype(&WaitForMultipleObjects) r_WMO;
static decltype(&WaitMessage) r_WM;
static decltype(&GetMessageA) r_GMA;
static decltype(&GetMessageW) r_GMW;
static decltype(&MsgWaitForMultipleObjects) r_MWMO;

static void WINAPI x_Sleep(DWORD a)
{
    Wait w;
    r_Sleep(a);
}

static DWORD WINAPI x_WSO(HANDLE a, DWORD b)
{
    Wait w;
    return r_WSO(a, b);
}

static DWORD WINAPI x_WSOE(HANDLE a, DWORD b, BOOL c)
{
    Wait w;
    return r_WSOE(a, b, c);
}

static DWORD WINAPI x_WMO(DWORD a, const HANDLE* b, BOOL c, DWORD d)
{
    Wait w;
    return r_WMO(a, b, c, d);
}

static BOOL WINAPI x_WM()
{
    Wait w;
    return r_WM();
}

static BOOL WINAPI x_GMA(LPMSG a, HWND b, UINT c, UINT d)
{
    Wait w;
    return r_GMA(a, b, c, d);
}

static BOOL WINAPI x_GMW(LPMSG a, HWND b, UINT c, UINT d)
{
    Wait w;
    return r_GMW(a, b, c, d);
}

static DWORD WINAPI x_MWMO(DWORD a, const HANDLE* b, BOOL c, DWORD d, DWORD e)
{
    Wait w;
    return r_MWMO(a, b, c, d, e);
}

// CPU sampler: interrupts the render thread every sample_ms and records the code address
static int g_sleep = 5, g_pickscene = 2, g_dosample = 1;
static HANDLE g_hmain;
static DWORD* g_teb;
static volatile bool g_pause;

enum
{
    SH = 4,
    NMOD = 256
};

static unsigned *g_self_h, *g_via_h;
static unsigned g_nh;
static unsigned g_own_h[1 << 17];
static DWORD g_own;

static struct
{
    DWORD lo, hi;
    char n[48];
    unsigned c;
} g_mod[NMOD];

static int g_nmod;
static unsigned g_unk, g_tot;
static CRITICAL_SECTION g_cs;

static void refresh_modules()
{
    HMODULE m[NMOD];
    DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), m, sizeof m, &need))
        return;
    int n = min(static_cast<int>((need / sizeof(HMODULE))), static_cast<int>(NMOD));
    g_nmod = 0;
    for (int i = 0; i < n; i++)
    {
        MODULEINFO mi;
        char p[MAX_PATH];
        if (!GetModuleInformation(GetCurrentProcess(), m[i], &mi, sizeof mi))
            continue;
        if (!GetModuleFileNameA(m[i], p, MAX_PATH))
            continue;
        auto& e = g_mod[g_nmod++];
        e.lo = reinterpret_cast<DWORD>(mi.lpBaseOfDll);
        e.hi = e.lo + mi.SizeOfImage;
        e.c = 0;
        const char* b = strrchr(p, '\\');
        b = b ? b + 1 : p;
        _snprintf(e.n, sizeof e.n - 1, "%s%s", b, m[i] == g_self ? " (Anthracite)" : "");
        e.n[sizeof e.n - 1] = 0;
    }
}

// is the instruction before a a call?
static bool is_ret(DWORD a)
{
    if (a < g_text + 8 || a >= g_textend)
        return false;
    const BYTE* p = reinterpret_cast<const BYTE*>(a);
    return p[-5] == 0xE8 || (p[-6] == 0xFF && p[-5] == 0x15) || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) ||
           (p[-3] == 0xFF && (p[-2] & 0xF8) == 0x50) || (p[-6] == 0xFF && (p[-5] & 0xF8) == 0x90);
}

// nearest thing on the stack that looks like a return address into the exe
static DWORD scan_stack(DWORD esp, DWORD* second = nullptr)
{
    DWORD base = g_teb[1], limit = g_teb[2];
    esp &= ~3u;
    if (esp < limit || esp >= base)
        return 0;
    __try
    {
        for (auto *s = reinterpret_cast<DWORD*>(esp), *e = reinterpret_cast<DWORD*>(min(base, esp + 16384)); s < e; s++)
            if (is_ret(*s))
            {
                if (!second)
                    return *s;
                DWORD f = *s;
                *second = 0;
                for (s++; s < e; s++)
                    if (is_ret(*s))
                    {
                        *second = *s;
                        break;
                    }
                return f;
            }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return 0;
}

// who called the code being sampled; for code outside the exe, who called its caller
static struct
{
    DWORD at, from;
    unsigned c;
} g_pair[16384];

static void add_pair(DWORD a, DWORD b)
{
    a = (a - g_text) >> SH;
    b = (b - g_text) >> SH;
    for (unsigned i = (a * 0x9E3779B1u ^ b * 0x85EBCA6Bu) >> 18, n = 0; n < 32; n++, i = (i + 1) & 16383)
    {
        auto& p = g_pair[i];
        if (p.c && (p.at != a || p.from != b))
            continue;
        p.at = a;
        p.from = b;
        p.c++;
        return;
    }
}

static DWORD g_mytids[2]; // our own threads

static DWORD WINAPI sampler(void*)
{
    g_mytids[1] = GetCurrentThreadId();
    HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, 2 /*high resolution, leaves the system timer rate alone*/, TIMER_ALL_ACCESS);
    for (;;)
    {
        LARGE_INTEGER due;
        due.QuadPart = -10000LL * g_sleep;
        if (!t || !SetWaitableTimer(t, &due, 0, nullptr, nullptr, FALSE) || WaitForSingleObject(t, INFINITE))
            Sleep(g_sleep);
        EnterCriticalSection(&g_cs);
        CONTEXT c;
        c.ContextFlags = CONTEXT_CONTROL;
        // nothing between suspend and resume may lock or allocate
        if (!g_pause && SuspendThread(g_hmain) != static_cast<DWORD>(-1))
        {
            DWORD ip = 0, via = 0, via2 = 0;
            if (GetThreadContext(g_hmain, &c))
            {
                ip = c.Eip;
                via = scan_stack(c.Esp, &via2);
            }
            ResumeThread(g_hmain);
            if (ip)
            {
                g_tot++;
                if (ip >= g_text && ip < g_textend)
                {
                    g_self_h[(ip - g_text) >> SH]++;
                    if (via)
                        add_pair(ip, via);
                }
                else
                {
                    if (via)
                        g_via_h[(via - g_text) >> SH]++;
                    if (via2)
                        add_pair(via, via2);
                    {
                        DWORD o = (ip - g_own) >> 4;
                        if (o < sizeof g_own_h / 4)
                            g_own_h[o]++;
                    }
                    int i = 0;
                    for (; i < g_nmod; i++)
                        if (ip >= g_mod[i].lo && ip < g_mod[i].hi)
                        {
                            g_mod[i].c++;
                            break;
                        }
                    if (i == g_nmod)
                        g_unk++;
                }
            }
        }
        LeaveCriticalSection(&g_cs);
    }
}

// Exiting while the sampler holds the main thread would leave it suspended for good.
// So the first RtlExitUserProcess waits for the sampler and locks it out.
static BYTE *g_exitfn, g_exitold[5];

static void __stdcall before_exit()
{
    rt::end(); // a render thread killed in the middle of a driver call could leave the driver locked
    // never released
    g_pause = true;
    for (int i = 0; g_dosample && i < 2000 && !TryEnterCriticalSection(&g_cs); i++)
        Sleep(1);
    DWORD o;
    VirtualProtect(g_exitfn, 5, PAGE_EXECUTE_READWRITE, &o);
    memcpy(g_exitfn, g_exitold, 5);
    VirtualProtect(g_exitfn, 5, o, &o);
    FlushInstructionCache(GetCurrentProcess(), g_exitfn, 5);
}

static __declspec(naked) void exit_hook()
{
    __asm { pushad }
    __asm
    {
        call before_exit
    }
    __asm { popad }
    __asm
    {
        jmp dword ptr[g_exitfn]
    }
}

static bool hook_exit()
{
    BYTE* f = reinterpret_cast<BYTE*>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlExitUserProcess"));
    DWORD o;
    if (!f || !VirtualProtect(f, 5, PAGE_EXECUTE_READWRITE, &o))
        return false;
    g_exitfn = f;
    memcpy(g_exitold, f, 5);
    BYTE j[5] = {0xE9};
    *reinterpret_cast<DWORD*>(j + 1) = reinterpret_cast<DWORD>(exit_hook) - reinterpret_cast<DWORD>(f) - 5;
    memcpy(f, j, 5);
    VirtualProtect(f, 5, o, &o);
    FlushInstructionCache(GetCurrentProcess(), f, 5);
    return true;
}

static char g_logdir[MAX_PATH], g_ini[MAX_PATH];
static int g_every = 7, g_ntrace, g_traceat, g_scene = 1, g_nullsecs = 10, g_nullat, g_flushms = 10000;
static double g_last, g_win, g_tscms;
static u64 g_tsc0;
static unsigned g_frame, g_winframes, g_winsampled;
static double g_nullend;
static int g_fixes;
static FILE *g_patchcsv, *g_turncsv, *g_fixcsv, *g_sys_csv, *g_progs;
static volatile int g_interval = -99;

enum
{
    F_FLUSH = 1,
    F_TRACE = 2,
    F_UNFOCUSED = 4,
    F_NULL = 8
};

static FILE* openlog(const char* n)
{
    char p[MAX_PATH];
    _snprintf(p, MAX_PATH - 1, "%s\\%s", g_logdir, n);
    p[MAX_PATH - 1] = 0;
    FILE* f = fopen(p, "w");
    if (f)
        setvbuf(f, nullptr, _IOFBF, 1 << 20);
    return f;
}

static FILE* g_piccsv;

static int cfg(const char* k, int d)
{
    return GetPrivateProfileIntA("anthracite", k, d, g_ini);
}

static BOOL CALLBACK make_logs(PINIT_ONCE, void*, void**)
{
    char base[MAX_PATH], p[MAX_PATH];
    _snprintf(g_ini, MAX_PATH - 1, "%s\\anthracite.ini", g_dir);
    g_ini[MAX_PATH - 1] = 0;
    GetPrivateProfileStringA("anthracite", "logdir", g_dir, base, MAX_PATH, g_ini);
    SYSTEMTIME s;
    GetLocalTime(&s);
    CreateDirectoryA(base, nullptr);
    _snprintf(g_logdir, MAX_PATH - 1, "%s\\%04d%02d%02d-%02d%02d%02d", base, s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond);
    CreateDirectoryA(g_logdir, nullptr);
    _snprintf(p, MAX_PATH - 1, "%s\\shaders", g_logdir);
    p[MAX_PATH - 1] = 0;
    CreateDirectoryA(p, nullptr);
    g_piccsv = openlog("pictures.csv");
    if (g_piccsv)
        fprintf(g_piccsv, "t_ms,kept,new,bad,ms\n");
    g_progs = openlog("shaders\\programs.txt");
    _snprintf(look::logfile, MAX_PATH - 1, "%s\\look.txt", g_logdir);
    return TRUE;
}

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

static void ensure_logs()
{
    InitOnceExecuteOnce(&g_once, make_logs, nullptr, nullptr);
}

static void h_source(unsigned sh, GLsizei n, const char* const* s, const GLint* len)
{
    ensure_logs();
    static volatile long c;
    long k = InterlockedIncrement(&c);
    if (k > 500 || !s)
        return;
    char nm[64];
    sprintf(nm, "shaders\\%03ld_shader%u.txt", k, sh);
    FILE* f = openlog(nm);
    if (!f)
        return;
    for (int i = 0; i < n; i++)
        if (s[i])
        {
            if (len && len[i] >= 0)
                fwrite(s[i], 1, len[i], f);
            else
                fputs(s[i], f);
        }
    fclose(f);
}

static void h_uniform(unsigned prog, const char* name)
{
    ensure_logs();
    static volatile long c;
    if (g_progs && name && InterlockedIncrement(&c) < 5000)
    {
        fprintf(g_progs, "program %u uniform %s\n", prog, name);
        fflush(g_progs);
    }
}

static void h_attach(unsigned prog, unsigned sh)
{
    rt::run(look::r_attach, prog << 16 | sh & 0xffff);
    ensure_logs();
    if (g_progs)
    {
        fprintf(g_progs, "program %u shader %u\n", prog, sh);
        fflush(g_progs);
    }
}

// GPU load from NVIDIA's driver: Windows' own counter reads near zero for OpenGL
static int nv_load()
{
    using QI = void*(__cdecl*)(unsigned);
    static int state;
    static void* gpu[64];
    static int(__cdecl * get)(void*, void*);
    if (!state)
    {
        state = -1;
        HMODULE m = LoadLibraryA("nvapi.dll");
        QI q = m ? reinterpret_cast<QI>(GetProcAddress(m, "nvapi_QueryInterface")) : nullptr;
        if (!q)
            return -1;
        auto init = static_cast<int(__cdecl*)()>(q(0x0150E828));
        auto en = static_cast<int(__cdecl*)(void**, unsigned*)>(q(0xE5AC921F));
        get = static_cast<int(__cdecl*)(void*, void*)>(q(0x60DED2ED));
        unsigned n = 0;
        if (init && en && get && !init() && !en(gpu, &n) && n)
            state = 1;
    }
    if (state != 1)
        return -1;

    struct
    {
        unsigned version, flags;

        struct
        {
            unsigned present, percent;
        } u[8];
    } d = {};

    d.version = sizeof d | 1 << 16;
    return get(gpu[0], &d) || !d.u[0].present ? -1 : static_cast<int>(d.u[0].percent);
}

// CPU use of the render thread and of the busiest other thread, in percent of one core
static void thread_load(double& mainp, double& other)
{
    static struct
    {
        DWORD id;
        u64 t;
    } old[256], cur[256];

    static int nold;
    static double last;
    int n = 0;
    double t = now();
    mainp = other = -1;
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (h == INVALID_HANDLE_VALUE)
        return;
    THREADENTRY32 e = {sizeof e};
    DWORD pid = GetCurrentProcessId();
    for (BOOL k = Thread32First(h, &e); k && n < 256; k = Thread32Next(h, &e))
        if (e.th32OwnerProcessID == pid && e.th32ThreadID != g_mytids[0] && e.th32ThreadID != g_mytids[1])
        {
            HANDLE x = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, e.th32ThreadID);
            if (!x)
                continue;
            FILETIME a, b, c, d;
            if (GetThreadTimes(x, &a, &b, &c, &d))
            {
                cur[n].id = e.th32ThreadID;
                cur[n++].t = (static_cast<u64>(c.dwHighDateTime) << 32 | c.dwLowDateTime) +
                             (static_cast<u64>(d.dwHighDateTime) << 32 | d.dwLowDateTime);
            }
            CloseHandle(x);
        }
    CloseHandle(h);
    if (last)
        for (int i = 0; i < n; i++)
            for (int j = 0; j < nold; j++)
                if (old[j].id == cur[i].id)
                {
                    double p = (cur[i].t - old[j].t) / 1e4 / (t - last) * 100;
                    if (cur[i].id == g_tid)
                        mainp = p;
                    else if (p > other)
                        other = p;
                }
    memcpy(old, cur, sizeof cur);
    nold = n;
    last = t;
}

// once a second: GPU load, thread load, memory, vsync setting
static DWORD WINAPI monitor(void*)
{
    g_mytids[0] = GetCurrentThreadId();
    for (;;)
    {
        Sleep(1000);
        int util = nv_load();
        double mp, op;
        thread_load(mp, op);
        PROCESS_MEMORY_COUNTERS pm = {sizeof pm};
        GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm);
        u64 fre = 0, big = 0;
        MEMORY_BASIC_INFORMATION mb;
        for (BYTE* a = nullptr; VirtualQuery(a, &mb, sizeof mb);)
        {
            if (mb.State == MEM_FREE)
            {
                fre += mb.RegionSize;
                if (mb.RegionSize > big)
                    big = mb.RegionSize;
            }
            BYTE* n = static_cast<BYTE*>(mb.BaseAddress) + mb.RegionSize;
            if (n <= a)
                break;
            a = n;
        }
        fprintf(g_sys_csv, "%.0f,%d,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%d\n", now() - g_t0, g_scene, util, mp, op, pm.PagefileUsage / 1048576.0,
                fre / 1048576.0, big / 1048576.0, g_interval, g_null ? 1 : 0);
        fflush(g_sys_csv);
    }
}

static void write_lists()
{
    FILE* f = g_list ? openlog("lists.csv") : nullptr;
    if (!f)
        return;
    fprintf(f, "list,verts,draws,builds,calls_seen,built_by,leaves_texture,matrix,enable,colour,raster,other,nested\n");
    for (unsigned i = 0; i <= g_maxlist; i++)
        if (g_list[i].builds)
        {
            auto& p = g_list[i];
            fprintf(f, "%u,%u,%u,%u,%u,%x", i, p.verts, p.draws, p.builds, p.calls, p.caller);
            for (int b = 0; b < 7; b++)
                fprintf(f, ",%d", p.flags >> b & 1);
            fprintf(f, "\n");
        }
    fclose(f);
}

static void start()
{
    ensure_logs();
    g_tid = GetCurrentThreadId();
    g_teb = reinterpret_cast<DWORD*>(__readfsdword(0x18));
    g_every = max(0, cfg("sample_every", 7));
    g_dosample = cfg("cpu_sampler", 1);
    g_sleep = max(1, cfg("sample_ms", 5));
    g_flushms = cfg("flush_ms", 10000);
    g_pickscene = cfg("pick_scene", 2);
    g_traceat = cfg("trace_frame", 0);
    g_nullat = cfg("skip_frame", 0);
    g_nullsecs = cfg("skip_seconds", 10);
    g_frames = openlog("frames.csv");
    g_calls = openlog("calls.csv");
    g_samples = openlog("samples.csv");
    g_info = openlog("info.txt");
    g_sys_csv = openlog("system.csv");
    g_fixcsv = openlog("fixes.csv");
    if (g_fixcsv)
        fprintf(g_fixcsv, "t_ms,scene,frames,alloc,freed_by_others,taken_mb,pow,squares,roots\n");
    if (g_info)
        fprintf(g_info, "chained dll: %s\nfixes %s%s render thread %s\n",
                g_chain > 0 ? "in use"
                : g_chain   ? "FAILED TO LOAD, using Windows OpenGL"
                            : "none",
                g_fixes & 1 ? "alloc " : "", g_fixes & 2 ? "pow" : "",
                g_tid == fix::tid ? "is the main thread" : "IS NOT the main thread: fixes idle");
    if (g_frames)
        fprintf(g_frames, "frame,scene,t_ms,dt_ms,flags,swap_ms,wait_ms,probe_ms,gpu_span_ms,lists_built,sampled,gl_ms,glsync_ms,"
                          "gl_calls,list_calls,list_draws,arr_draws,imm_draws,pix_draws,sel_draws,list_verts,arr_verts,imm_verts\n");
    if (g_calls)
        fprintf(g_calls, "t_ms,scene,skipping,sampled,func,calls,ms\n");
    if (g_samples)
        fprintf(g_samples, "t_ms,scene,skipping,kind,key,count\n");
    if (g_sys_csv)
        fprintf(g_sys_csv, "t_ms,scene,gpu_util,main_cpu,other_cpu,private_mb,free_mb,largest_free_mb,swap_interval,skipping\n");
    using GS = GLubyte*(__stdcall*)(GLenum);
    GS gs = static_cast<GS>(g_real[fid("glGetString")]);
    GLint vp[4] = {}, db = 0, ss = 0;
    using GI = void(__stdcall*)(GLenum, GLint*);
    GI gi = static_cast<GI>(g_real[I_GetIntegerv]);
    gi(GL_VIEWPORT, vp);
    gi(GL_DEPTH_BITS, &db);
    gi(0x80A9 /*GL_SAMPLES*/, &ss);
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    // cost of the wrapper itself, for the report
    g_t0 = now();
    g_tsc0 = __rdtsc();
    g_sampled = true;
    int id = fid("glVertex2sv");
    u64 c0 = g_cyc[id];

    enum
    {
        N = 200000
    };

    u64 a = __rdtsc();
    for (int i = 0; i < N; i++)
    {
        if (t_compiling || (g_active && mine()))
            _ReadWriteBarrier();
        Timed t(id);
    }
    u64 all = __rdtsc() - a, inner = g_cyc[id] - c0;
    g_cyc[id] = 0;
    g_cnt[id] = 0;
    g_sampled = false;
    Sleep(20);
    g_tscms = (__rdtsc() - g_tsc0) / (now() - g_t0);
    if (g_info)
    {
        fprintf(g_info,
                "exe %s\nbase 0x%x text 0x%x-0x%x\nrenderer %s\nversion %s\nviewport %dx%d depth %d samples "
                "%d\nsample_every %d cpu_sampler %d sample_ms %d\novh_inner_ns %.2f ovh_total_ns %.2f\n",
                exe, g_exe, g_text, g_textend, gs(GL_RENDERER), gs(GL_VERSION), vp[2], vp[3], db, ss, g_every, g_dosample, g_sleep,
                inner / g_tscms * 1e6 / N, all / g_tscms * 1e6 / N);
        fflush(g_info);
    }
    g_t0 = g_win = g_last = now();
    InitializeCriticalSection(&g_cs);
    if (g_dosample)
    {
        g_nh = ((g_textend - g_text) >> SH) + 1;
        g_self_h = static_cast<unsigned*>(calloc(g_nh, 4));
        g_via_h = static_cast<unsigned*>(calloc(g_nh, 4));
        refresh_modules();
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_hmain, 0, FALSE, DUPLICATE_SAME_ACCESS);
        GetModuleHandleExA(6, reinterpret_cast<LPCSTR>(&sampler), reinterpret_cast<HMODULE*>(&g_own));
        HANDLE h = g_self_h && g_via_h && hook_exit() ? CreateThread(nullptr, 0, sampler, nullptr, 0, nullptr) : nullptr;
        if (h)
        {
            SetThreadPriority(h, THREAD_PRIORITY_TIME_CRITICAL);
            CloseHandle(h);
        }
        else
            g_dosample = 0;
    }
    if (g_sys_csv)
    {
        HANDLE h = CreateThread(nullptr, 0, monitor, nullptr, 0, nullptr);
        if (h)
            CloseHandle(h);
    }
}

static void rt_log(double ts);

static void window(double t)
{
    double ts = t - g_t0;
    rt_log(ts);
    if (g_drawcsv)
    {
        auto& c = draw::cn;
        auto& b = bat::cn;
        fprintf(g_drawcsv, "%.0f,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", ts, c.tiles, c.builds,
                c.hashes, c.plain, draw::held, c.truns, c.runs, c.quads, c.single, c.drop, c.sent, c.sdrop, c.ssent, b.items, b.walls,
                b.draws, b.soft, b.through, b.flushes, b.bakes, b.resets, bat::hold >> 20, still::cn.hits, still::cn.walks);
        for (unsigned* w : {bat::why, bat::idle})
        {
            fprintf(g_drawcsv, w == bat::why ? "# batches ended by" : "# nothing waiting");
            for (int k = 0; k < 14; k++)
            {
                int m = 0;
                for (int i = 1; i < NFUNC; i++)
                    if (w[i] > w[m])
                        m = i;
                if (!w[m])
                    break;
                fprintf(g_drawcsv, " %s:%u", g_name[m], w[m]);
                w[m] = 0;
            }
            memset(w, 0, NFUNC * 4);
            fputc('\n', g_drawcsv);
        }
        fprintf(g_drawcsv, "# not kept");
        for (unsigned& n : bat::no)
        {
            fprintf(g_drawcsv, " %u", n);
            n = 0;
        }
        fputc('\n', g_drawcsv);
        fflush(g_drawcsv);
    }
    if (g_patchcsv)
    {
        auto& c = patch::cn;
        fprintf(g_patchcsv, "%.0f,%u,%llu,%u,%u,%u,%u,%u,%u,%u,%u,%llu,%u,%u,%u,%u,%u,%u\n", ts, c.scan, c.scanned, c.scanlost, c.look,
                c.miss, c.hit, c.orig, c.builds, c.ev, c.evhit, c.evskip, c.cmp[0], c.cmp[1], c.cmp[2], c.bad[0], c.bad[1], c.bad[2]);
        fflush(g_patchcsv);
    }
    if (g_turncsv)
    {
        auto& c = turn::cn;
        fprintf(g_turncsv, "%.0f,%u,%u,%u,%u,%u,%llu,%llu,%.1f,%u,%llu,%llu,%u,%u,%u,%u,%u,%u,%u,%llu", ts, c.path, c.found, c.none,
                c.paused, c.handed, c.opened, c.tiles, c.cycles / g_tscms, c.house, c.houses, c.inside, c.los, c.loshit, c.losnew, c.pow1,
                c.powhit, c.powmiss, c.ray, c.raystep);
        fprintf(g_turncsv, ",%u,%u,%u,%u,%u,%llu,%.1f", c.link, c.linkhit, c.linkpairs, c.route, c.routeback, c.routeopened,
                c.routecycles / g_tscms);
        for (unsigned v : c.cmp)
            fprintf(g_turncsv, ",%u", v);
        for (unsigned v : c.bad)
            fprintf(g_turncsv, ",%u", v);
        fprintf(g_turncsv, "\n");
        fflush(g_turncsv);
    }
    if (g_piccsv)
    {
        fprintf(g_piccsv, "%.0f,%u,%u,%u,%.0f\n", ts, rt::tc.hit, rt::tc.miss, rt::tc.bad, rt::tc.cyc / g_tscms);
        fflush(g_piccsv);
    }
    if (g_fixcsv)
    {
        auto& s = fix::cn;
        fprintf(g_fixcsv, "%.0f,%d,%u,%u,%u,%u,%u,%u,%u\n", ts, g_scene, g_winframes, s.alloc, s.remote, s.pages / 64, s.pow, s.square,
                s.root);
        fflush(g_fixcsv);
        s.alloc = s.remote = s.pow = s.square = s.root = 0;
    }
    for (int i = 0; i < NFUNC; i++)
        if (g_cnt[i])
        {
            if (g_calls)
                fprintf(g_calls, "%.0f,%d,%d,%u,%s,%u,%.4f\n", ts, g_scene, g_null, g_winsampled, g_name[i], g_cnt[i], g_cyc[i] / g_tscms);
            g_cnt[i] = 0;
            g_cyc[i] = 0;
        }
    g_winframes = g_winsampled = 0;
    if (g_dosample && g_samples)
    {
        EnterCriticalSection(&g_cs);
        fprintf(g_samples, "%.0f,%d,%d,total,,%u\n", ts, g_scene, g_null, g_tot);
        for (unsigned i = 0; i < g_nh; i++)
        {
            if (g_self_h[i])
                fprintf(g_samples, "%.0f,%d,%d,exe,%x,%u\n", ts, g_scene, g_null, (g_text - g_exe) + (i << SH), g_self_h[i]);
            if (g_via_h[i])
                fprintf(g_samples, "%.0f,%d,%d,via,%x,%u\n", ts, g_scene, g_null, (g_text - g_exe) + (i << SH), g_via_h[i]);
        }
        for (auto& p : g_pair)
            if (p.c)
                fprintf(g_samples, "%.0f,%d,%d,pair,%x:%x,%u\n", ts, g_scene, g_null, (g_text - g_exe) + (p.at << SH),
                        (g_text - g_exe) + (p.from << SH), p.c);
        for (int i = 0; i < g_nmod; i++)
            if (g_mod[i].c)
                fprintf(g_samples, "%.0f,%d,%d,mod,%s,%u\n", ts, g_scene, g_null, g_mod[i].n, g_mod[i].c);
        if (g_unk)
            fprintf(g_samples, "%.0f,%d,%d,mod,unknown,%u\n", ts, g_scene, g_null, g_unk);
        for (unsigned i = 0; i < sizeof g_own_h / 4; i++)
            if (g_own_h[i])
            {
                fprintf(g_samples, "%.0f,%d,%d,own,%x,%u\n", ts, g_scene, g_null, i << 4, g_own_h[i]);
                g_own_h[i] = 0;
            }
        memset(g_self_h, 0, g_nh * 4);
        memset(g_via_h, 0, g_nh * 4);
        memset(g_pair, 0, sizeof g_pair);
        g_tot = g_unk = 0;
        refresh_modules();
        LeaveCriticalSection(&g_cs);
    }
    if (g_frames)
        fflush(g_frames);
    if (g_calls)
        fflush(g_calls);
    if (g_samples)
        fflush(g_samples);
    g_win = now();
}

static const void* g_survey; // the map look::survey belongs to

// the game's kinds of ground, as the map view shows them: LK_KIND in look.glsl
static BYTE kind_of(BYTE ground)
{
    switch (ground)
    {
    case 0x3b:
    case 0x3c:
    case 0x3d:
    case 0x3e:
    case 0x20:
    case 0x22:
        return 1; // undergrowth
    case 0x4b:
    case 0x4c:
    case 0x61:
        return 2; // forest floor
    case 0x03:
    case 0x63:
    case 0x64:
        return 3; // marsh
    case 0x18:
    case 0x2c:
    case 0x2d:
    case 0x62:
        return 4; // cliffs and rocks
    case 0x14:
    case 0x15:
        return 6; // hedges
    case 0x36:
    case 0x42:
    case 0x4d:
    case 0x65:
    case 0x69:
        return 7; // water
    case 0x05:
        return 8; // dirt
    case 0x04:
        return 9; // gravel
    case 0x1e:
    case 0x1f:
    case 0x2e:
    case 0x3a:
    case 0x41:
    case 0x60:
        return 10; // paved
    case 0x4e:
        return 11; // railway
    case 0x11:
        return 12; // building
    }
    return 0;
}

// heights for the contour lines, kinds of ground for the map view
static bool survey()
{
    int w = draw::shown->nx * 2, h = draw::shown->ny * 2;
    auto* s = static_cast<look::Survey*>(malloc(sizeof(look::Survey) + w * h * sizeof(float)));
    if (!s)
        return false;
    s->w = w;
    s->h = h;
    for (int k = 0; k < h; k++)
        for (int i = 0; i < w; i++)
            s->at[k * w + i] = draw::height(i, k);
    mapmarks::survey(s->at, w, h);
    rt::run(look::r_survey, reinterpret_cast<unsigned>(s));

    static BYTE kinds[256];
    for (int i = 0; i < 256; i++)
        kinds[i] = kind_of(static_cast<BYTE>(i));
    BYTE* map = *reinterpret_cast<BYTE**>(units::world() + 0x14);
    int wide = *reinterpret_cast<int*>(map + 0xc), high = *reinterpret_cast<int*>(map + 0x10);
    int row = *reinterpret_cast<int*>(map + 0x11700c);
    BYTE* ground = *reinterpret_cast<BYTE**>(map + 0x117000);
    if (!ground || wide < 16 || high < 16 || wide > 16384 || high > 16384 || row < wide)
        return true;
    for (int first = 0; first < high; first += 256)
    {
        int rows = min(256, high - first);
        auto* p = static_cast<look::Kinds*>(malloc(sizeof(look::Kinds) + wide * rows));
        if (!p)
            return false;
        p->w = wide;
        p->h = high;
        p->first = first;
        p->rows = rows;
        for (int k = 0; k < rows; k++)
            for (int i = 0; i < wide; i++)
                p->at[k * wide + i] = kinds[ground[(static_cast<size_t>(first + k) * row + i) * 12]];
        rt::run(look::r_kinds, reinterpret_cast<unsigned>(p));
    }
    return true;
}

static bool hotkey(int vk, bool& was)
{
    bool k = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState(vk) & 0x8000),
         hit = k && !was;
    was = k;
    return hit;
}

// logs the first two frames in which the game picks a unit under the cursor
static void trace_pick()
{
    static int n;
    if (!g_frames || g_trace || n >= 2 || g_scene < g_pickscene)
        return;
    char f[32];
    sprintf(f, "pick_%d.txt", ++n);
    g_tracef = openlog(f);
    g_trace = g_tracef != nullptr;
    if (g_trace)
        g_active = true;
}

static int g_depth;
// Patches go in at frame 120: Coke has checked the game by then, and none of the patched functions is running.
// The faster turns are only for games against the computer (0x7734f1): game type 0 real time, 1 turn-based.
static unsigned g_turnmask;

static void turn_mode()
{
    if (!g_turnmask)
        return;
    static int was = -1;
    int type = -1;
    __try
    {
        BYTE* g = *reinterpret_cast<BYTE**>(reinterpret_cast<BYTE*>(GetModuleHandleA(nullptr)) + 0xa7810c);
        if (g)
            type = *reinterpret_cast<int*>(g + 0x8c4);
    }
    __except (1)
    {
        type = -1;
    }
    if (type == was || type == -1)
        return;
    was = type;
    bool alone = type == 0 || type == 1;
    bool ok = turn::install(GetModuleHandleA(nullptr), alone ? g_turnmask : g_turnmask & turn::SHADOW);
    if (g_turncsv)
        fprintf(g_turncsv, "# game type %d: faster turns %s%s\n", type, alone ? "on" : "off", ok ? "" : ", NOT ALL CHANGED"),
            fflush(g_turncsv);
}

static void install_patches()
{
    auto on = [](const char* k, int d)
    {
        return GetPrivateProfileIntA("fixes", k, d, g_ini) != 0;
    };
    unsigned m = (on("scan", 0) ? 1 : 0) | (on("look", 0) ? 2 : 0) | (on("events", 0) ? 4 : 0), sh = on("shadow", 0) ? 8 : 0;
    unsigned t = (on("path", 0) ? turn::PATH : 0) | (on("houses", 0) ? turn::HOUSE : 0) | (on("sight", 0) ? turn::LOS : 0) |
                 (on("powers", 0) ? turn::POW : 0) | (on("rays", 0) ? turn::RAY : 0) | (on("boxes", 0) ? turn::BOX : 0) |
                 (on("links", 0) ? turn::LINKS : 0) | (on("routes", 0) ? turn::ROUTE : 0);
    if (t)
    {
        g_turnmask = t | sh;
        bool ok = turn::install(GetModuleHandleA(nullptr), t | sh);
        g_turncsv = openlog("turn.csv");
        if (g_turncsv)
            fprintf(g_turncsv,
                    "# wanted %u installed %u shadow %u %s\nt_ms,searches,found,none,paused,given_back,opened,tiles,"
                    "search_ms,house_queries,houses,houses_tested,sight,sight_found,sight_rebuilt,pow_1,pow_seen,pow_new,"
                    "rays,ray_points,links,links_ready,links_ahead,routes,routes_given_back,squares_opened,route_ms,"
                    "compared_path,compared_house,compared_sight,compared_pow,compared_ray,compared_link,compared_route,"
                    "WRONG_path,WRONG_house,WRONG_sight,WRONG_pow,WRONG_ray,WRONG_link,WRONG_route\n",
                    t, turn::live, turn::shadow, ok ? "ok" : "NOT ALL INSTALLED"),
                fflush(g_turncsv);
    }
    if (!m)
        return;
    bool ok = patch::install(GetModuleHandleA(nullptr), m | sh);
    g_patchcsv = openlog("patches.csv");
    if (!g_patchcsv)
        return;
    fprintf(g_patchcsv,
            "# wanted %u installed %u shadow %u %s\nt_ms,scans,nodes_skipped,scan_lost,look,no,yes,orig,built,event_loops,"
            "event_hits,events_skipped,compared_scan,compared_look,compared_event,WRONG_scan,WRONG_look,WRONG_event\n",
            m, patch::live, patch::shadow, ok ? "ok" : "NOT ALL INSTALLED");
    fflush(g_patchcsv);
}

// [fixes] tiles, quads, uniforms, state. The far-ground copies must start before a battle is loaded.
static void install_draw(int mask)
{
    if (mask < 0)
    {
        auto on = [](const char* k, int d)
        {
            return GetPrivateProfileIntA("fixes", k, d, g_ini) != 0 ? 1 : 0;
        };
        mask = on("tiles", 0) | on("quads", 0) << 1 | on("uniforms", 0) << 2 | on("state", 0) << 4 | on("batch", 0) << 5 |
               on("decals", 1) << 6 | on("ground", 1) << 8 | on("still", 1) << 9 | on("grass", 1) << 10;
    }
    bool ok = draw::set(GetModuleHandleA(nullptr), mask & 23);
    ground::on = (mask & 256) != 0;
    ok &= bat::turn(mask & 32 && draw::live & draw::STATE);
    still::on = bat::on && mask & 512;
    grass::on = (mask & 1024) != 0;
    ok &= decals::turn(mask & 64 && draw::live & draw::TILES);
    FILE*& f = g_drawcsv;
    if (!f)
    {
        f = openlog("drawing.csv");
        if (f)
            fprintf(f, "t_ms,tiles,builds,hashes,plain,held_verts,tile_runs,runs,quads,single,uniform_skipped,uniform_sent,"
                       "state_skipped,state_sent,batched,walls,batch_draws,batch_soft,drawn_through,batch_flushes,copied,"
                       "copy_resets,held_mb,models_kept,models_walked\n");
    }
    if (f)
        fprintf(f, "# frame %u wanted %d on %u %s\n", g_frame, mask, draw::live, ok ? "ok" : "NOT ALL"), fflush(f);
}

// [ui] unitlist=1, side=right|left, size=100 (per cent)
static void install_list()
{
    if (!GetPrivateProfileIntA("ui", "unitlist", 0, g_ini))
        return;
    char p[MAX_PATH], s[16];
    _snprintf(p, MAX_PATH - 1, "%s\\anthracite_ui.dat", g_dir);
    p[MAX_PATH - 1] = 0;
    GetPrivateProfileStringA("ui", "side", "right", s, 16, g_ini);
    bool ok = ulist::install(p, !_stricmp(s, "left"), GetPrivateProfileIntA("ui", "size", 100, g_ini) / 100.f);
    if (g_frames)
        fprintf(g_frames, "# unit list %s\n", ok ? "on" : "NOT INSTALLED");
}

// [ui] camera=80: ms a jump of the camera glides, 0 = as the game does it. turn=100: percent of turning by mouse, 0 = as the game does it
static void install_camera()
{
    int t = GetPrivateProfileIntA("ui", "camera", 0, g_ini);
    bool ok = camera::install(t, GetPrivateProfileIntA("ui", "turn", 100, g_ini));
    if (g_frames)
        fprintf(g_frames, "# quick camera %d %s\n", t, ok ? "ok" : "NOT INSTALLED");
}

// [fixes] thread=1: the render thread. Coke's add-ons draw or read during the swap, so with one of those
// everything stays on the main thread (2 ignores that). thread_from: first picture to use it, after Coke is installed.
static int g_threadat;
static FILE* g_threadcsv;

static void rt_begin()
{
    static int state;
    if (state < 0)
        return;
    if (!state)
    {
        state = 1;
        char p[MAX_PATH], q[MAX_PATH];
        GetModuleFileNameA(nullptr, q, MAX_PATH);
        *strrchr(q, '\\') = 0;
        strcat(q, "\\coke\\");
        HMODULE m[NMOD];
        DWORD need = 0;
        const char* addon = nullptr;
        EnumProcessModules(GetCurrentProcess(), m, sizeof m, &need);
        for (unsigned i = 0; i < min(need / 4, static_cast<DWORD>(NMOD)); i++)
            if (GetModuleFileNameA(m[i], p, MAX_PATH) && !_strnicmp(p, q, strlen(q)))
            {
                addon = p;
                break;
            }
        // Coke may load them later: every DLL there with its consent file
        if (!addon)
        {
            WIN32_FIND_DATAA d;
            sprintf(p, "%s*.dll", q);
            HANDLE h = FindFirstFileA(p, &d);
            if (h != INVALID_HANDLE_VALUE)
            {
                do
                {
                    char* e = strrchr(d.cFileName, '.');
                    _snprintf(p, MAX_PATH - 1, "%suser_consent_%.*s.txt", q, static_cast<int>(e - d.cFileName), d.cFileName);
                    p[MAX_PATH - 1] = 0;
                    if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES)
                    {
                        strcpy(p, d.cFileName);
                        addon = p;
                    }
                } while (!addon && FindNextFileA(h, &d));
                FindClose(h);
            }
        }
        if (addon && GetPrivateProfileIntA("fixes", "thread", 0, g_ini) < 2)
            state = -1;
        g_threadcsv = openlog("rthread.csv");
        FILE* f = g_threadcsv;
        if (f)
        {
            fprintf(f, addon ? "# Coke add-on %s: drawing %s\n" : "%s", addon ? addon : "",
                    state < 0 ? "stays on the main thread" : "on its own thread all the same");
            fprintf(f, "t_ms,pictures,handovers,calls,mb,stops,stop_ms,swap_wait_ms,render_busy_ms,render_idle_ms,stopped_by\n");
            fflush(f);
        }
        if (state < 0)
            return;
        if (!g_dosample)
            hook_exit();
    }
    rt::begin();
    if (!rt::want && g_threadcsv)
    {
        fprintf(g_threadcsv, "# could not start: drawing stays on the main thread\n");
        fflush(g_threadcsv);
    }
}

static void rt_log(double ts)
{
    FILE* f = g_threadcsv;
    if (!f)
        return;
    using namespace rt;
    static u64 idle0, t0;
    static unsigned cmd0, w0;
    u64 t = __rdtsc(), i = idle;
    unsigned w = W;
    double n = cn.pics ? cn.pics : 1, id = (i - idle0) / g_tscms, all = t0 ? (t - t0) / g_tscms : 0;
    fprintf(f, "%.0f,%u,%u,%.0f,%.2f,%.2f,%.3f,%.3f,%.2f,%.2f,", ts, cn.pics, cn.starts, (ncmd - cmd0) / n, (w - w0) / n / 262144,
            cn.stops / n, cn.tstop / g_tscms / n, cn.tswap / g_tscms / n, (all - id) / n, id / n); // per picture
    for (int k = 0; k < NFUNC; k++)
        if (nstop[k])
        {
            fprintf(f, " %s:%u", g_name[k], nstop[k]);
            nstop[k] = 0;
        }
    for (auto& q : asks)
        if (q.n)
        {
            fprintf(f, " %x:%u", q.pname, q.n);
            q.n = 0;
        }
    fprintf(f, "\n");
    fflush(f);
    t0 = t;
    idle0 = i;
    cmd0 = ncmd;
    w0 = w;
    memset(&cn, 0, sizeof cn);
}

// [ui] app6=1: APP-6E symbols. The pictures are read either way, so that it can be switched while playing
static void install_app6()
{
    char p[MAX_PATH];
    _snprintf(p, MAX_PATH - 1, "%s\\anthracite_app6.dat", g_dir);
    p[MAX_PATH - 1] = 0;
    app6::facts = ulist::facts;
    bool ok = app6::install(p, g_ini);
    if (ok)
        app6::set(GetPrivateProfileIntA("ui", "app6", 0, g_ini) != 0);
    if (g_frames)
        fprintf(g_frames, "# APP-6E icons %s\n", !ok ? "NOT AVAILABLE" : app6::on ? "on" : "off");
}

static BOOL do_swap(HDC dc, BOOL(__stdcall* real)(HDC))
{
    if (g_depth || (g_tid && !mine()))
        return real(dc); // nested gdi32 -> wgl call, or another thread
    if (!g_tid)
    {
        start();
        draw::watch();
        bat::watch();
    }
    if (draw::pend)
        draw::flush();
    static int flags;
    bool sampled = g_sampled;
    g_active = g_sampled = false;
    double p0 = now();
    if (g_trace)
    {
        g_trace = false;
        flags |= F_TRACE;
        if (g_tracef)
        {
            fprintf(g_tracef, "#swap\n");
            fclose(g_tracef);
            g_tracef = nullptr;
        }
        write_lists();
        MessageBeep(MB_OK);
    }
    rt::run(look::r_done, 0);
    rt::run([](unsigned) { gpu_end(); }, 0);
    ulist::show(g_sys, r_GPA);
    if (!display::win)
        display::win = WindowFromDC(dc);
    menu::show(dc, g_sys, r_GPA);
    options::show();
    graphics::show(g_sys, r_GPA);
    double a = now();
    g_depth++;
    BOOL r = rt::here() ? rt::swap(dc, real) : real(dc);
    g_depth--;
    menu::shown();
    input::shown();
    double b = now(), gl = 0, sync = 0;
    unsigned calls = 0;
    // totals for this frame = change since the previous sampled frame
    if (sampled)
    {
        static u64 pc, ps;
        static unsigned pn;
        u64 c = 0, s = 0;
        unsigned n = 0;
        if (!g_winsampled)
            pc = ps = 0, pn = 0;
        for (int i = 0; i < NFUNC; i++)
        {
            (g_wait[i] ? s : c) += g_cyc[i];
            n += g_cnt[i];
        }
        gl = (c - pc) / g_tscms;
        sync = (s - ps) / g_tscms;
        calls = n - pn;
        pc = c;
        ps = s;
        pn = n;
        g_winsampled++;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (pid != GetCurrentProcessId())
        flags |= F_UNFOCUSED;
    if (g_null)
        flags |= F_NULL;
    static double probe; // time spent outside the real swap belongs to the next frame
    if (g_frames)
    {
        fprintf(g_frames, "%u,%d,%.2f,%.3f,%d,%.3f,%.3f,%.3f,%.3f,%ld,%d,", g_frame, g_scene, b - g_t0, b - g_last, flags, b - a,
                g_waitcyc / g_tscms, probe + (a - p0), g_span, g_fnewlists, sampled);
        if (sampled)
            fprintf(g_frames, "%.4f,%.4f,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", gl, sync, calls, g_flistcalls, g_draws[K_LIST], g_draws[K_ARR],
                    g_draws[K_IMM], g_draws[K_PIX], g_seldraws, g_verts[K_LIST], g_verts[K_ARR], g_verts[K_IMM]);
        else
            fprintf(g_frames, ",,,,,,,,,,,\n");
    }
    memset(g_verts, 0, sizeof g_verts);
    memset(g_draws, 0, sizeof g_draws);
    g_seldraws = g_flistcalls = 0;
    InterlockedExchange(&g_fnewlists, 0);
    g_waitcyc = 0;
    flags = 0;
    g_frame++;
    g_winframes++;
    g_last = b;
    draw::next();
    bat::next();
    turn::hleft = 0;
    turn_mode();
    rt::run([](unsigned) { look::next(); }, 0);
    app6::frame(g_sys);
    if (g_frame == 120)
    {
        install_patches();
        if (GetPrivateProfileIntA("fixes", "smooth", 1, g_ini))
            smooth::install(GetModuleHandleA(nullptr));
        if (GetPrivateProfileIntA("ui", "input", 0, g_ini))
        {
            bool ok = box::install();
            if (g_frames)
                fprintf(g_frames, "# box selection %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        if (g_fixes & 1 && GetPrivateProfileIntA("fixes", "trees", 1, g_ini))
        {
            bool ok = trees::install(GetModuleHandleA(nullptr));
            if (g_frames)
                fprintf(g_frames, "# shared branch lists %s\n", ok ? "ok" : "NOT INSTALLED");
            ok = trees::keep(GetModuleHandleA(nullptr));
            if (g_frames)
                fprintf(g_frames, "# far trees stay %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        if (GetPrivateProfileIntA("fixes", "moving", 1, g_ini))
        {
            moving::on = moving::install();
            if (g_frames)
                fprintf(g_frames, "# moving camera %s\n", moving::on ? "ok" : "NOT INSTALLED");
        }
        {
            bool ok = detail::install();
            if (g_frames)
                fprintf(g_frames, "# steady detail %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        {
            bool ok = camera::fixsight();
            if (g_frames)
                fprintf(g_frames, "# view at the start of a battle %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        {
            bool ok = look::installgrass(GetModuleHandleA(nullptr)) && look::installlabels(GetModuleHandleA(nullptr));
            if (g_frames)
                fprintf(g_frames, "# map view without grass %s\n", ok ? "ok" : "NOT INSTALLED");
            ok = look::installtrees(GetModuleHandleA(nullptr));
            if (g_frames)
                fprintf(g_frames, "# map view without trees %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        if (GetPrivateProfileIntA("fixes", "models", 1, g_ini))
        {
            bool ok = models::install(GetModuleHandleA(nullptr));
            if (g_frames)
                fprintf(g_frames, "# giving back old models %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        if (GetPrivateProfileIntA("fixes", "stream", 1, g_ini))
        {
            bool ok = stream::install(GetModuleHandleA(nullptr));
            if (g_frames)
                fprintf(g_frames, "# unpacking of saves %s\n", ok ? "ok" : "NOT INSTALLED");
        } // not earlier: Coke first compares the game's code with the version it knows
        install_draw(-1);
        bool far_trees = draw::exe && woods::install();
        if (g_frames)
            fprintf(g_frames, "# distant trees %s\n", far_trees ? "ok" : "NOT INSTALLED");
        bool squares = draw::exe && ground::install();
        if (g_frames)
            fprintf(g_frames, "# ground in one go %s\n", squares ? "ok" : "NOT INSTALLED");
        bool models = draw::exe && units::ok() && still::install();
        if (g_frames)
            fprintf(g_frames, "# unchanged models %s\n", models ? "ok" : "NOT INSTALLED");
        bool tufts = draw::exe && grass::install();
        if (g_frames)
            fprintf(g_frames, "# grass from lists %s\n", tufts ? "ok" : "NOT INSTALLED");
        install_list();
        install_app6();
        ulist::over_all = graphics::battle;
        ulist::beneath = mapmarks::draw;
        ulist::wheel = graphics::wheel;
        graphics::thread_get = []
        {
            return rt::ready ? static_cast<bool>(rt::want) : GetPrivateProfileIntA("fixes", "thread", 0, g_ini) > 0;
        };
        graphics::thread_live = []
        {
            return rt::ready && rt::want;
        };
        graphics::thread_set = [](bool v)
        {
            if (rt::ready)
                rt::want = v;
            WritePrivateProfileStringA("fixes", "thread", v ? "1" : "0", g_ini);
        };
        if (GetPrivateProfileIntA("ui", "menus", 0, g_ini))
        {
            char p[MAX_PATH];
            _snprintf(p, MAX_PATH - 1, "%s\\anthracite_ui.dat", g_dir);
            p[MAX_PATH - 1] = 0;
            bool ok = menu::install();
            if (ok && (ulist::file || ulist::load(p)))
            {
                menu::grab = graphics::menus;
                menu::typed = graphics::keys;
            }
            else
                options::on = false;
            if (g_frames)
                fprintf(g_frames, "# large menus %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        install_camera();
        if (GetPrivateProfileIntA("fixes", "marks", 0, g_ini))
        {
            bool ok = tint::install(1);
            if (g_frames)
                fprintf(g_frames, "# ground marks %s\n", ok ? "ok" : "NOT INSTALLED");
        }
        if (GetPrivateProfileIntA("ui", "input", 0, g_ini))
        {
            bool ok = input::install();
            if (g_frames)
                fprintf(g_frames, "# quicker input %s\n", ok ? "ok" : "NOT INSTALLED");
        }
    }
    static bool k7;
    if (hotkey(VK_F7, k7) && ulist::file)
        graphics::toggle();
    static bool k8;
    if (hotkey(VK_F8, k8))
    {
        look::view = (look::view + 1) % 3;
        look::save();
    }
    if (!draw::shown)
    {
        g_survey = nullptr;
        woods::forget();
    }
    else
    {
        if (look::lost)
        {
            look::lost = false;
            g_survey = nullptr;
        }
        if (look::view && g_survey != draw::shown && units::world() && survey())
            g_survey = draw::shown;
    }
    static bool k9, k11, k12;
    bool mark = hotkey(VK_F5, k9), skip = hotkey(VK_F6, k11) || (g_nullat && g_frame == static_cast<unsigned>(g_nullat)),
         trace = hotkey(VK_F12, k12) || (g_traceat && g_frame == static_cast<unsigned>(g_traceat));
    bool stop = g_null && b > g_nullend;
    if ((b - g_win > g_flushms && g_winsampled) || mark || (skip && !g_null) || stop)
    {
        window(b);
        flags |= F_FLUSH;
    }
    if (mark)
    {
        g_scene++;
        write_lists();
        MessageBeep(MB_ICONASTERISK);
    }
    if (stop)
    {
        g_null = false;
        MessageBeep(MB_OK);
    }
    else if (skip && !g_null)
    {
        g_null = true;
        g_nullend = b + g_nullsecs * 1000.0;
        MessageBeep(MB_ICONASTERISK);
    }
    if (trace)
    {
        char n[32];
        sprintf(n, "trace_%d.txt", ++g_ntrace);
        g_tracef = openlog(n);
        g_trace = g_tracef != nullptr;
    }
    if (rt::ready && !rt::want)
        rt::end();
    else if (rt::ready && !rt::owner && g_frame > static_cast<unsigned>(g_threadat) && !g_trace)
        rt_begin();
    camera::freshlist();
    if (g_frame % 256 == 2 && fix::nparts)
        fix::idle();
    if (g_frame % 64 == 1)
        rt::run(
            [](unsigned)
            {
                static int(__stdcall * gi)();
                static bool tried;
                if (!tried)
                {
                    tried = true;
                    gi = static_cast<int(__stdcall*)()>(r_GPA("wglGetSwapIntervalEXT"));
                }
                if (gi)
                    g_interval = gi();
                menu::sync = g_interval > 0;
            },
            0);
    rt::run(gpu_begin, g_frame);
    g_sampled = !g_trace && g_every && g_frame % g_every == 0;
    g_active = g_sampled || g_trace;
    probe = now() - b;
    return r;
}

extern "C" BOOL __stdcall x_wglSwapBuffers(HDC dc)
{
    __pragma(comment(linker, "/EXPORT:wglSwapBuffers=" __FUNCDNAME__)) return do_swap(dc, r_Swap);
}

// gdi32 would skip the chained DLL
static BOOL __stdcall x_GdiSwap(HDC dc)
{
    return do_swap(dc, g_chain > 0 ? r_Swap : r_GdiSwap);
}

extern "C" BOOL __stdcall x_wglMakeCurrent(HDC dc, HGLRC c)
{
    __pragma(comment(linker, "/EXPORT:wglMakeCurrent=" __FUNCDNAME__)) static HGLRC last;
    if (g_tid && mine())
    {
        if (draw::pend)
            draw::flush();
        if (c && c != last)
        {
            if (last)
            {
                rt::end();
                draw::newcontext();
                bat::newcontext();
                decals::newcontext();
                woods::newcontext();
                ground::newcontext();
                look::newcontext();
                app6::newcontext();
            }
            last = c;
        }
    }
    if (rt::here())
    {
        if (c == rt::rc && dc == rt::dc)
            return TRUE;
        rt::end();
    }
    // no sampling while the game shuts down
    if (g_dosample && g_tid && mine())
    {
        EnterCriticalSection(&g_cs);
        g_pause = !c;
        LeaveCriticalSection(&g_cs);
    }
    return r_MC(dc, c);
}

extern "C" PROC __stdcall x_wglGetProcAddress(LPCSTR n)
{
    __pragma(comment(linker, "/EXPORT:wglGetProcAddress=" __FUNCDNAME__)) PROC p = r_GPA(n);
    if (!p || reinterpret_cast<DWORD>(p) <= 3 || reinterpret_cast<DWORD>(p) == ~0u)
        return p;
    int lo = 0, hi = static_cast<int>(sizeof g_wrap / sizeof *g_wrap) - 1;
    while (lo <= hi)
    {
        int m = (lo + hi) / 2, c = strcmp(n, g_wrap[m].n);
        if (!c)
        {
            g_real[g_wrap[m].id] = static_cast<void*>(p);
            return static_cast<PROC>(g_wrap[m].w);
        }
        if (c < 0)
            hi = m - 1;
        else
            lo = m + 1;
    }
    return p;
}

static void patch_iat(HMODULE m, const char* dll, const char* fn, void* to, void** old)
{
    BYTE* b = reinterpret_cast<BYTE*>(m);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(b + reinterpret_cast<IMAGE_DOS_HEADER*>(b)->e_lfanew);
    auto dd = nt->OptionalHeader.DataDirectory[1];
    if (!dd.VirtualAddress)
        return;
    for (auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(b + dd.VirtualAddress); d->Name; d++)
        if (!_stricmp(reinterpret_cast<char*>(b) + d->Name, dll) && d->OriginalFirstThunk)
        {
            auto n = reinterpret_cast<IMAGE_THUNK_DATA*>(b + d->OriginalFirstThunk),
                 f = reinterpret_cast<IMAGE_THUNK_DATA*>(b + d->FirstThunk);
            for (; n->u1.AddressOfData; n++, f++)
                if (!(n->u1.Ordinal >> 31) &&
                    !strcmp(static_cast<char*>(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(b + n->u1.AddressOfData)->Name), fn))
                {
                    DWORD o;
                    VirtualProtect(f, 4, PAGE_READWRITE, &o);
                    if (old)
                        *old = reinterpret_cast<void*>(f->u1.Function);
                    f->u1.Function = reinterpret_cast<DWORD>(to);
                    VirtualProtect(f, 4, o, &o);
                }
        }
}

static void patch_ordinal(HMODULE m, const char* dll, WORD ord, void* to, void** old)
{
    BYTE* b = reinterpret_cast<BYTE*>(m);
    auto dd = reinterpret_cast<IMAGE_NT_HEADERS*>(b + reinterpret_cast<IMAGE_DOS_HEADER*>(b)->e_lfanew)->OptionalHeader.DataDirectory[1];
    if (!dd.VirtualAddress)
        return;
    for (auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(b + dd.VirtualAddress); d->Name; d++)
        if (!_stricmp(reinterpret_cast<char*>(b) + d->Name, dll) && d->OriginalFirstThunk)
            for (auto n = reinterpret_cast<IMAGE_THUNK_DATA*>(b + d->OriginalFirstThunk),
                      f = reinterpret_cast<IMAGE_THUNK_DATA*>(b + d->FirstThunk);
                 n->u1.AddressOfData; n++, f++)
                if (n->u1.Ordinal == (0x80000000u | ord))
                {
                    DWORD o;
                    VirtualProtect(f, 4, PAGE_READWRITE, &o);
                    *old = reinterpret_cast<void*>(f->u1.Function);
                    f->u1.Function = reinterpret_cast<DWORD>(to);
                    VirtualProtect(f, 4, o, &o);
                }
}

static void install_fixes(HMODULE e)
{
    auto on = [](const char* k)
    {
        return GetPrivateProfileIntA("fixes", k, 0, g_ini) != 0;
    };
    const char *heap = "api-ms-win-crt-heap-l1-1-0.dll", *math = "api-ms-win-crt-math-l1-1-0.dll";
    fix::tid = GetCurrentThreadId();
    // the originals must all be known before any replacement is in place
    if (on("alloc"))
    {
        HMODULE u = GetModuleHandleA("ucrtbase.dll");
        auto g = [u](const char* n)
        {
            return u ? static_cast<void*>(GetProcAddress(u, n)) : nullptr;
        };
        *reinterpret_cast<void**>(&fix::r_malloc) = g("malloc");
        *reinterpret_cast<void**>(&fix::r_free) = g("free");
        *reinterpret_cast<void**>(&fix::r_calloc) = g("calloc");
        *reinterpret_cast<void**>(&fix::r_realloc) = g("realloc");
        if (fix::r_malloc && fix::r_free && fix::r_calloc && fix::r_realloc)
        {
            patch_iat(e, heap, "malloc", static_cast<void*>(fix::f_malloc), nullptr);
            patch_iat(e, heap, "free", static_cast<void*>(fix::f_free), nullptr);
            patch_iat(e, heap, "calloc", static_cast<void*>(fix::f_calloc), nullptr);
            patch_iat(e, heap, "realloc", static_cast<void*>(fix::f_realloc), nullptr);
            g_fixes |= 1;
        }
    }
    if (on("pow"))
    {
        HMODULE u = GetModuleHandleA("ucrtbase.dll");
        fix::r_pow = u ? static_cast<void*>(GetProcAddress(u, "_libm_sse2_pow_precise")) : nullptr;
        if (fix::r_pow)
        {
            patch_iat(e, math, "_libm_sse2_pow_precise", static_cast<void*>(fix::f_pow), nullptr);
            g_fixes |= 2;
        }
    }
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void*)
{
    if (why != DLL_PROCESS_ATTACH)
        return TRUE;
    g_self = h;
    GetModuleFileNameA(h, g_dir, MAX_PATH);
    *strrchr(g_dir, '\\') = 0;
    _snprintf(g_ini, MAX_PATH - 1, "%s\\anthracite.ini", g_dir);
    g_ini[MAX_PATH - 1] = 0;
    char p[MAX_PATH], c[MAX_PATH];
    GetSystemDirectoryA(p, MAX_PATH);
    strcat(p, "\\opengl32.dll");
    HMODULE win = LoadLibraryA(p);
    if (!win || win == static_cast<HMODULE>(h))
        return FALSE;
    g_sys = look::lib = win;
    look::load(g_ini);
    display::start(g_ini, false, GetPrivateProfileStringA("anthracite", "chain", "", c, MAX_PATH, g_ini) != 0);
    // chain=name.dll: another OpenGL proxy (Coke) between us and Windows. What it lacks comes from Windows
    if (GetPrivateProfileStringA("anthracite", "chain", "", c, MAX_PATH, g_ini) && strlen(g_dir) + strlen(c) + 2 < MAX_PATH)
    {
        sprintf(p, "%s\\%s", g_dir, c);
        HMODULE m = LoadLibraryExA(p, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (m && m != static_cast<HMODULE>(h) && GetProcAddress(m, "wglSwapBuffers"))
        {
            g_sys = m;
            g_chain = 1;
            look::behind = true;
        }
        else
            g_chain = -1;
    }
    auto get = [&](const char* n)
    {
        void* f = static_cast<void*>(GetProcAddress(g_sys, n));
        return f ? f : static_cast<void*>(GetProcAddress(win, n));
    };
    for (int i = 0; i < NBASE; i++)
        g_real[i] = get(g_name[i]);
    for (int i = 0; i < NSTUB; i++)
        g_stub[i] = get(g_stubname[i]);
    r_Swap = reinterpret_cast<BOOL(__stdcall*)(HDC)>(GetProcAddress(g_sys, "wglSwapBuffers"));
    r_GPA = reinterpret_cast<PROC(__stdcall*)(LPCSTR)>(GetProcAddress(g_sys, "wglGetProcAddress"));
    r_MC = reinterpret_cast<BOOL(__stdcall*)(HDC, HGLRC)>(GetProcAddress(g_sys, "wglMakeCurrent"));
    r_CurCtx = reinterpret_cast<HGLRC(__stdcall*)()>(GetProcAddress(g_sys, "wglGetCurrentContext"));
    LARGE_INTEGER q;
    QueryPerformanceFrequency(&q);
    g_qpf = static_cast<double>(q.QuadPart);
    if (GetPrivateProfileIntA("fixes", "thread", 0, g_ini) > 0)
    {
        rt::install(win);
        if (GetPrivateProfileIntA("fixes", "textures", 1, g_ini))
            rt::texcache(g_dir);
    }
    g_threadat = GetPrivateProfileIntA("fixes", "thread_from", 120, g_ini);
    I_GetFloatv = fid("glGetFloatv");
    I_GetIntegerv = fid("glGetIntegerv");
    I_GetMaterialfv = fid("glGetMaterialfv");
    HMODULE e = GetModuleHandleA(nullptr);
    g_exe = reinterpret_cast<DWORD>(e);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<BYTE*>(e) + reinterpret_cast<IMAGE_DOS_HEADER*>(e)->e_lfanew);
    auto s = IMAGE_FIRST_SECTION(nt);
    g_text = g_exe + s->VirtualAddress;
    g_textend = g_text + s->Misc.VirtualSize;
    g_list = static_cast<ListInfo*>(VirtualAlloc(nullptr, MAXLIST * sizeof(ListInfo), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#define HK(d, n, x, r)                                                                                                                     \
    r = &n;                                                                                                                                \
    patch_iat(e, d, #n, reinterpret_cast<void*>(x), reinterpret_cast<void**>(&r))
    HK("kernel32.dll", Sleep, x_Sleep, r_Sleep);
    HK("kernel32.dll", WaitForSingleObject, x_WSO, r_WSO);
    HK("kernel32.dll", WaitForSingleObjectEx, x_WSOE, r_WSOE);
    HK("kernel32.dll", WaitForMultipleObjects, x_WMO, r_WMO);
    HK("user32.dll", WaitMessage, x_WM, r_WM);
    HK("user32.dll", GetMessageA, x_GMA, r_GMA);
    HK("user32.dll", GetMessageW, x_GMW, r_GMW);
    HK("user32.dll", MsgWaitForMultipleObjects, x_MWMO, r_MWMO);
    HK("user32.dll", DispatchMessageA, input::dispatch, ulist::r_dispatch);
    input::next = menu::h_dispatch;
    HK("user32.dll", EnumDisplaySettingsA, display::first, display::r_enum);
    if (!g_chain)
    {
        static LONG(__stdcall * r)(DEVMODEA*, DWORD);
        HK("user32.dll", ChangeDisplaySettingsA, display::never, r);
    }
    install_fixes(e);
    patch_iat(e, "gdi32.dll", "SwapBuffers", static_cast<void*>(x_GdiSwap), reinterpret_cast<void**>(&r_GdiSwap));
    return TRUE;
}
