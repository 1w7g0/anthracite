"""Generates the OpenGL wrappers. build.bat runs it as:
python src/gen.py <gl.h> <glext.h> <opengl32.dll of the system> <folder>/wrappers.inc

wrappers.inc: one timed wrapper per OpenGL function, plus jump stubs for the other exports.
recorders.inc, in the same folder: one recorder per OpenGL function, for src/rthread.h.
"""
import os
import re
import struct
import sys

GL_H, GLEXT_H, SYSTEM_DLL, WRAPPERS_INC = sys.argv[1:5]
RECORDERS_INC = os.path.join(os.path.dirname(WRAPPERS_INC), 'recorders.inc')


# ---- what there is to wrap

def exports(path):
    """The names a 32-bit DLL exports."""
    with open(path, 'rb') as file:
        data = file.read()

    def u16(at):
        return struct.unpack_from('<H', data, at)[0]

    def u32(at):
        return struct.unpack_from('<I', data, at)[0]

    pe = u32(0x3c)
    section_count = u16(pe + 6)
    optional_size = u16(pe + 20)
    sections = []
    for i in range(section_count):
        header = pe + 24 + optional_size + i * 40 + 8
        virtual_size, address, raw_size, raw_offset = struct.unpack_from('<4I', data, header)
        sections.append((address, max(virtual_size, raw_size), raw_offset))

    def file_offset(rva):
        return next(rva - address + raw for address, size, raw in sections if address <= rva < address + size)

    export_table = file_offset(u32(pe + 24 + 96))
    count = u32(export_table + 24)
    name_table = file_offset(u32(export_table + 32))
    result = []
    for i in range(count):
        start = file_offset(u32(name_table + 4 * i))
        result.append(data[start:data.index(b'\0', start)].decode())
    return result


def prototypes(path, prefix):
    """{name: (return type, arguments)} of the functions declared in a header."""
    with open(path, encoding='latin1') as file:
        text = re.sub(r'/\*.*?\*/', '', file.read(), flags=re.S)
    pattern = prefix + r'\s+([\w\s\*]+?)\s*APIENTRY\s+(gl\w+)\s*\(([^;]*?)\)\s*;'
    return {name: (ret.strip(), ' '.join(args.split())) for ret, name, args in re.findall(pattern, text, re.S)}


BASE = prototypes(GL_H, 'WINGDIAPI')
EXT = {name: proto for name, proto in prototypes(GLEXT_H, 'GLAPI').items() if name not in BASE}
NAMES = list(BASE) + list(EXT)
EXPORTS = exports(SYSTEM_DLL)

# written by hand in anthracite.cpp
CUSTOM = {'wglSwapBuffers', 'wglGetProcAddress', 'wglMakeCurrent'}
# these need the context back from the render thread
CONTEXT_STUBS = ('wglCopyContext', 'wglCreateContext', 'wglCreateLayerContext', 'wglDeleteContext', 'wglShareLists')

FLOATS = {'GLfloat', 'GLclampf'}
DOUBLES = {'GLdouble', 'GLclampd'}
INT64S = {'GLint64', 'GLuint64', 'GLint64EXT', 'GLuint64EXT', 'GLintptr64'}
POINTER_TYPES = ('GLsync', 'GLDEBUGPROC', 'GLDEBUGPROCARB', 'GLDEBUGPROCAMD', 'GLVULKANPROCNV', 'GLeglImageOES',
                 'GLeglClientBufferEXT')


def split_args(args):
    """The type of each argument."""
    if args in ('void', ''):
        return []
    types = []
    for arg in args.split(','):
        match = re.match(r'(.*?)(\w+)\s*(\[\d*\])?$', arg.strip())
        is_array = match.group(3)
        types.append(match.group(1).strip() + (' *' if is_array else ''))
    return types


def words(type_):
    """How many 4-byte units an argument takes."""
    return 2 if type_ in DOUBLES | INT64S else 1


class Function:
    """An OpenGL function. Its arguments are called a0, a1 ... in the generated code."""

    def __init__(self, index, name):
        self.index = index
        self.name = name
        self.ret, self.declared_args = BASE.get(name) or EXT[name]
        self.types = split_args(self.declared_args)
        self.args = [f'a{i}' for i in range(len(self.types))]
        self.params = ','.join(f'{type_} {arg}' for type_, arg in zip(self.types, self.args)) or 'void'
        self.is_void = self.ret == 'void'
        self.words = sum(map(words, self.types))

    def call(self, table):
        return f'((R){table}[{self.index}])({",".join(self.args)})'


FUNCTIONS = [Function(i, name) for i, name in enumerate(NAMES)]


# ---- code that single wrappers get. {0} is the first argument, and so on; braces of the C++ code are doubled.
# Where a table is used without format(), the comment says so and its code names the arguments a0, a1 ...

NOW = '!t_compiling&&mine()'  # carried out at once instead of going into a display list, and on the game's thread
IF_NOW = f'if({NOW}) '
DRAW = NOW + '&&draw::'
BATCH = NOW + '&&bat::'

DRAW_CALLS = ('glDrawArrays', 'glDrawElements', 'glDrawRangeElements', 'glDrawRangeElementsEXT')

# on every call, on any thread
ALWAYS = {
    'glNewList': 'if(mine()){{ draw::c_new({0},{1}); bat::c_new({0},{1}); }} h_newlist({0},CALLER);',
    'glDeleteLists': 'if(mine()){{ draw::lose({0},{1}); bat::lose({0},{1}); }}',
    'glRenderMode': 'h_rendermode({0});',
    'glShaderSourceARB': 'h_source((unsigned){0},{1},(const char*const*){2},{3});',
    'glShaderSource': 'h_source({0},{1},{2},{3});',
    'glGetUniformLocationARB': 'h_uniform((unsigned){0},{1});',
    'glGetUniformLocation': 'h_uniform({0},{1});',
    'glAttachObjectARB': 'h_attach((unsigned){0},(unsigned){1});',
    'glAttachShader': 'h_attach({0},{1});',
    'glMatrixMode': IF_NOW + 'draw::s_mode({0});',
}
for name in ('glLinkProgramARB', 'glLinkProgram'):
    ALWAYS[name] = 'if(mine()) draw::u_reset();'
for name in ('glUseProgramObjectARB', 'glUseProgram'):
    ALWAYS[name] = 'if(mine()) draw::u_use((unsigned){0});'
for name in ('glBindBuffer', 'glBindBufferARB'):
    ALWAYS[name] = 'if({0}==0x8892&&mine()) draw::arraybuf={1};'
for name in ('glLoadMatrixf', 'glLoadMatrixd', 'glMultMatrixf', 'glMultMatrixd', 'glRotatef', 'glRotated', 'glScaled',
             'glTranslated', 'glOrtho', 'glFrustum', 'glPopMatrix'):
    ALWAYS[name] = IF_NOW + 'draw::s_mat();'

# only while recording
WHILE_RECORDING = {
    'glBegin': 'h_draw(K_IMM,0);',
    'glDrawArrays': 'h_draw(K_ARR,{2});',
    'glDrawElements': 'h_draw(K_ARR,{1});',
    'glDrawRangeElements': 'h_draw(K_ARR,{3});',
    'glDrawRangeElementsEXT': 'h_draw(K_ARR,{3});',
    'glCallList': 'h_call({0});',
    'glDrawPixels': 'h_draw(K_PIX,0);',
    'glBitmap': 'h_draw(K_PIX,0);',
}
VERTEX_CALL = re.compile(r'glVertex[234](s|i|f|d)v?$')

# the call is skipped if this is true: nothing would change (src/draw.h), or it is held back until needed (src/batch.h)
SKIP_IF = {
    'glUniform1iARB': 'mine()&&draw::u_same({0},{1})',
    'glUniform1i': 'mine()&&draw::u_same({0},{1})',
    'glDrawArrays': 'draw::recording&&mine()&&draw::arrays({0},{1},{2})',
    'glDrawRangeElements': 'mine()&&decals::group()',
    'glActiveTexture': DRAW + 's_unit({0})',
    'glActiveTextureARB': DRAW + 's_unit({0})',
    'glEnable': DRAW + 's_en({0},1)',
    'glDisable': DRAW + 's_en({0},0)',
    'glBindTexture': DRAW + 's_bind({0},{1})',
    'glTexEnvi': DRAW + 's_env({0},{1},{2})',
    'glLoadIdentity': DRAW + "s_mul('I',0,0,0)",
    'glTranslatef': DRAW + "s_mul('T',{0},{1},{2})",
    'glScalef': DRAW + "s_mul('S',{0},{1},{2})",
    'glCullFace': BATCH + 'set1(bat::FACE,{0})',
    'glPolygonOffset': BATCH + 'offset({0},{1})',
    'glColor4f': BATCH + 'colour({0},{1},{2},{3})',
    'glNormal3f': BATCH + 'normal({0},{1},{2})',
    'glMaterialf': BATCH + 'material({0},{1},{2})',
    'glPushMatrix': BATCH + 'push()',
    'glMultMatrixf': BATCH + 'mult({0})',
    'glGetFloatv': BATCH + 'ask({0},{1})',
}

# src/draw.h: what a list being built may contain to count as one far-ground square
CAPTURE = {
    'glBegin': 'c_begin({0})',
    'glEnd': '',
    'glNewList': '',
    'glEndList': 'c_end()',
    'glVertex3f': 'c_vertex({0},{1},{2})',
    'glTexCoord2f': 'c_tex({0},{1})',
    'glNormal3bv': 'c_normal({0})',
    'glMultiTexCoord2f': 'c_multi({0},{1},{2})',
    'glMultiTexCoord2fARB': 'c_multi({0},{1},{2})',
}

# src/batch.h: 1 = done or held back, 2 = OpenGL has to do it, but nothing held back need be drawn first
HOLD = {
    'glDrawArrays': 'bat::quads({0},{1},{2})',
    'glDrawRangeElements': 'bat::elements({0},{4})',
    'glPopMatrix': 'bat::pop()',
}
# only noted
CLIENT_STATE = {
    'glVertexPointer': 'bat::c_v({0},{1},{2},{3})',
    'glNormalPointer': 'bat::c_n({0},{1},{2})',
    'glTexCoordPointer': 'bat::c_t({0},{1},{2},{3})',
    'glEnableClientState': 'bat::c_on({0})',
    'glDisableClientState': 'bat::c_off({0})',
    'glClientActiveTexture': 'bat::c_unit({0})',
    'glClientActiveTextureARB': 'bat::c_unit({0})',
}
BATCH_STATE = {
    'glDepthMask': 'bat::dmask={0}!=0;',
    'glDepthFunc': 'bat::dfunc={0};',
    'glColorMask': 'bat::masked=!({0}|{1}|{2}|{3});',
    'glPushAttrib': 'bat::pushed({0});',
    'glPopAttrib': 'bat::popped();',
    'glUseProgram': 'bat::program();',
    'glUseProgramObjectARB': 'bat::program();',
}
MATRIX_CALLS = {'glPushMatrix', 'glPopMatrix', 'glLoadIdentity', 'glTranslatef', 'glTranslated', 'glScalef', 'glScaled',
                'glRotatef', 'glRotated', 'glOrtho', 'glFrustum'}
MATRIX_CALLS |= {f'gl{action}{order}Matrix{type_}{suffix}'
                 for action in ('Load', 'Mult')
                 for order in ('', 'Transpose')
                 for type_ in 'fd'
                 for suffix in ('', 'ARB')}

# src/look.h: before the call, after anything held back has been drawn
IF_NOW_AND_WATCHED = (f'if({NOW}&&({{0}}==GL_ALPHA_TEST||{{0}}==GL_COLOR_MATERIAL||{{0}}==GL_TEXTURE_2D'
                      '||{0}==GL_LIGHTING)) ')
BEFORE = {
    'glEnable': IF_NOW_AND_WATCHED + 'lk_run(look::r_enable,{0}|0x80000000u);',
    'glDisable': IF_NOW_AND_WATCHED + 'lk_run(look::r_enable,{0});',
    'glDepthMask': IF_NOW + 'lk_run(look::r_mask,{0}!=0);',
    'glUseProgram': IF_NOW + 'lk_run(look::leaving,{0});',
    'glUseProgramObjectARB': IF_NOW + 'lk_run(look::leaving,(GLuint){0});',
    'glShaderSource':
        'const char* rs=lk_source({0},{1},{2},{3}); if(rs){{ {1}=1; {2}=&rs; {3}=0; }}',
    'glShaderSourceARB':
        'const GLcharARB* rs=lk_source((GLuint){0},{1},(const char*const*){2},{3}); '
        'if(rs){{ {1}=1; {2}=&rs; {3}=0; }}',
    'glGetIntegerv': 'if({0}==GL_VIEWPORT&&look::super&&!t_compiling&&mine()) lk_run(look::r_peek,1);',
    'glReadPixels': 'if(look::super&&!t_compiling&&mine()) lk_run(look::r_done,0);',
}
for name in DRAW_CALLS + ('glCallList',):
    BEFORE[name] = ('if((look::models||look::ground||look::view)&&!t_compiling&&g_mode==GL_RENDER&&mine()) '
                    f'lk_run(look::r_before,{int(name == "glCallList")});')

# src/look.h: right after the call. look::super is supersampling: it has to know the game's viewport and target.
AFTER = {
    'glViewport':
        'if({2}==2048&&{3}==2048&&!t_compiling&&mine()) lk_run(look::r_shadow,0); '
        'if(look::super&&!t_compiling&&mine()) lk_run(look::r_view,0);',
    'glTexParameteri':
        'if({0}==GL_TEXTURE_2D&&{1}==GL_TEXTURE_MIN_FILTER&&!t_compiling&&mine()) lk_run(look::r_shrink,{2});',
    'glUseProgram': IF_NOW + 'lk_run(look::used,{0});',
    'glUseProgramObjectARB': IF_NOW + 'lk_run(look::used,(GLuint){0});',
    'glLinkProgram': 'lk_run(look::linked,{0});',
    'glLinkProgramARB': 'lk_run(look::linked,(GLuint){0});',
    'glGetIntegerv': 'if({0}==GL_VIEWPORT&&look::super&&!t_compiling&&mine()) lk_run(look::r_peek,0);',
    'glLineWidth': 'if(look::super&&!t_compiling&&mine()) lk_run(look::r_line,*(unsigned*)&{0});',
    'glPointSize': 'if(look::super&&!t_compiling&&mine()) lk_run(look::r_point,*(unsigned*)&{0});',
}
for name in ('glBindFramebuffer', 'glBindFramebufferEXT'):
    AFTER[name] = 'if({0}!=0x8CA8&&!t_compiling&&mine()) lk_run(look::r_bind,{1});'

# src/app6.h: our texture for the game's icons, put in before anything looks at the number; the game's own one again
# before it is changed or read. Used without format().
ICONS = {
    'glBindTexture': 'if(app6::on&&!t_compiling&&a0==GL_TEXTURE_2D&&mine()) a1=app6::swap(a1);',
    'glDeleteTextures': 'if(app6::pics) app6::lost(a0,a1);',
}
for name in ('glTexImage2D', 'glTexSubImage2D', 'glCopyTexImage2D', 'glCopyTexSubImage2D', 'glCompressedTexImage2D',
             'glCompressedTexSubImage2D', 'glCompressedTexImage2DARB', 'glCompressedTexSubImage2DARB',
             'glTexParameteri', 'glTexParameterf', 'glTexParameteriv', 'glTexParameterfv', 'glGenerateMipmap',
             'glGenerateMipmapEXT', 'glGetTexImage', 'glGetTexLevelParameteriv', 'glGetTexParameteriv'):
    ICONS[name] = 'if(app6::used&&!t_compiling&&a0==GL_TEXTURE_2D&&mine()&&app6::real()) draw::stale=1;'

# g_null: these are left out to see what drawing costs. The condition says when that is safe.
SKIP_IN_NULL_RUN = {name: '1' for name in DRAW_CALLS}
SKIP_IN_NULL_RUN['glCallList'] = 'h_plain({0})'

# for the trace: calls that are preceded by the current state, and how many floats a pointer leads to
TRACE_STATE = DRAW_CALLS + ('glBegin', 'glCallList', 'glDrawPixels', 'glClear')
TRACE_FLOATS = {
    'glLoadMatrixf': '16',
    'glMultMatrixf': '16',
    'glLightfv': '({1}<=GL_POSITION?4:{1}==GL_SPOT_DIRECTION?3:1)',
    'glMaterialfv': '({1}==GL_SHININESS?1:4)',
    'glLightModelfv': '({0}==GL_LIGHT_MODEL_AMBIENT?4:1)',
    'glFogfv': '({0}==GL_FOG_COLOR?4:1)',
    'glUniformMatrix4fv': '16',
    'glUniformMatrix4fvARB': '16',
    'glUniform4fvARB': '4',
    'glUniform3fvARB': '3',
}

UNTRACKED_STATE = re.compile(
    r'gl(Enable|Disable)(i|Indexed)|glBind(Texture|MultiTexture)|glDeleteTextures|glTexEnv'
    r'|gl(Named|Multi|Matrix\w+EXT)\w*(Tex|Matrix)|glActiveTexture|glLoadTranspose|glMultTranspose|glExtended')


def resets_state(name):
    """Whether a call may change the state that src/draw.h keeps track of."""
    if name in ('glPopAttrib', 'glCallLists'):
        return True
    return name not in SKIP_IF and UNTRACKED_STATE.match(name) is not None


def is_wait(name):
    """Whether a call waits for the driver's answer."""
    return name in ('glFinish', 'glReadPixels') or re.match(r'gl(Get|Is)[A-Z]', name) is not None


def list_flag(name):
    """What a call leaves in a display list: 0 geometry or not compiled, 1 texture, 2 matrix, 4 enable, 8 colour,
    16 raster, 32 other, 64 nested list."""
    if name in WHILE_RECORDING and name not in ('glDrawPixels', 'glBitmap', 'glCallList'):
        return 0
    if name in ('glEnd', 'glEndList', 'glNewList') or re.match(r'gl(Vertex|Normal|TexCoord|MultiTexCoord)\d', name):
        return 0
    if is_wait(name):
        return 0
    if re.match(r'gl(Gen|Delete|.*Pointer|\w+ClientState|PixelStore|RenderMode|Flush|SelectBuffer|ClientActive)', name):
        return 0
    if name in ('glCallList', 'glCallLists'):
        return 64
    if name.startswith(('glBindTexture', 'glActiveTexture', 'glTex')):
        return 1
    if re.match(r'gl(Push|Pop|Load|Mult)(Matrix|Identity)|gl(Translate|Rotate|Scale|MatrixMode|Ortho|Frustum)', name):
        return 2
    if name in ('glEnable', 'glDisable', 'glBlendFunc', 'glDepthMask', 'glDepthFunc', 'glAlphaFunc'):
        return 4
    if re.match(r'gl(Color\d|Material)', name):
        return 8
    if re.match(r'gl(RasterPos|Bitmap|DrawPixels|WindowPos|PixelTransfer)', name):
        return 16
    return 32


# ---- wrappers.inc

def trace_format(type_, arg):
    """printf's format for an argument, and what to pass for it."""
    if '*' in type_ or type_ in POINTER_TYPES:
        return '%p', f'(const void*){arg}'
    if type_ in FLOATS | DOUBLES:
        return '%.9g', f'(double){arg}'
    if type_ in ('GLenum', 'GLbitfield'):
        return '0x%x', f'(unsigned){arg}'
    if type_ in INT64S:
        return '%lld', f'(long long){arg}'
    return '%d', f'(int){arg}'


def batching_code(func):
    """What src/batch.h has to be told: matrices, drawing, colours and normals it doesn't follow itself."""
    name = func.name
    lines = []
    # b_: nothing held back need be drawn before this call
    if_not_held = 'if(!b_&&' if name in HOLD or name == 'glCallList' else 'if('
    if name in MATRIX_CALLS:
        lines.append(if_not_held + 'bat::on&&!t_compiling&&draw::mode!=GL_TEXTURE&&draw::mode!=GL_PROJECTION&&mine()) '
                                   'bat::lost();')
    if name == 'glCallList':
        lines.append(if_not_held + 'bat::on&&!t_compiling&&mine()) bat::spoil_list(a0);')
    elif name in DRAW_CALLS:
        lines.append(if_not_held + 'bat::on&&!t_compiling&&mine()) bat::spoil();')
    elif re.match(r'glColor\d', name) and name != 'glColor4f':
        lines.append('if(bat::on&&!t_compiling&&mine()) bat::unknown(15u<<bat::COL);')
    elif name in ('glMaterialfv', 'glMateriali', 'glMaterialiv'):
        lines.append('if(bat::on&&!t_compiling&&mine()) bat::unknown(1u<<bat::SHIN);')
    elif re.match(r'glNormal\d', name) and name != 'glNormal3f':
        lines.append('if(bat::on&&!t_compiling&&mine()) bat::unknown(7u<<bat::NRM);')
    elif name == 'glPushClientAttrib':
        lines.append('if(mine()) bat::c_push();')
    elif name == 'glPopClientAttrib':
        lines.append('if(mine()) bat::c_pop();')
    return lines


def list_building_code(func):
    """What goes into a display list that is being built, for src/draw.h and src/batch.h."""
    name = func.name
    lines = []
    if name in CAPTURE:
        capture = CAPTURE[name].format(*func.args)
        lines.append(f'if(t_compiling&&mine()) draw::{capture};' if capture else '')
    else:
        lines.append('if(t_compiling) draw::good=false;')
    if name == 'glDrawRangeElements':
        lines.append('if(t_compiling&&mine()) bat::c_draw(a0,a2,a3,a4,a5);')
    elif name == 'glEndList':
        lines.append('if(mine()) bat::c_end();')
    elif name not in CLIENT_STATE and name != 'glNewList' and not is_wait(name):
        lines.append('if(t_compiling) bat::good=false;')
    return lines


def trace_code(func):
    name = func.name
    formats = [trace_format(type_, arg) for type_, arg in zip(func.types, func.args)]
    state = 'h_state();' if name in TRACE_STATE else ''
    text = f'%x {name}({",".join(format_ for format_, _ in formats)})\\n'
    values = ''.join(',' + value for _, value in formats)
    floats = f'trf({func.args[-1]},{TRACE_FLOATS[name].format(*func.args)});' if name in TRACE_FLOATS else ''
    return f'if(g_trace&&mine()){{ {state} tr("{text}",CALLER{values}); {floats} }}'


def wrapper(func):
    """The lines of one wrapper. Their order matters: what is held back must be drawn before the state changes."""
    name, args = func.name, func.args
    call = func.call('g_real')
    after = AFTER[name].format(*args) if name in AFTER else ''

    lines = [f'extern "C" {func.ret} __stdcall x_{name}({func.params}){{ '
             f'typedef {func.ret} (__stdcall*R)({func.params});']
    if name in BASE:
        lines.append(f'__pragma(comment(linker,"/EXPORT:{name}=" __FUNCDNAME__))')
    if name == 'glCallList':
        lines.append('bool b_=false; if(bat::on&&!t_compiling&&mine()){ int k=bat::list(a0); '
                     'if(k==1){ if(g_active) h_call(a0); return; } b_=k==2; } '
                     'if(!b_&&!t_compiling&&g_mode==GL_RENDER&&!g_null&&mine()){ if(draw::call(a0)){ '
                     'if(g_active){ h_call(a0); if(g_trace) tr("%x glCallList(%d)\\n",CALLER,(int)a0); } '
                     'return; } } else')
    if name in ICONS:
        lines.append(ICONS[name])
    if name in HOLD:
        lines.append('bool b_=false; if(bat::on&&!t_compiling&&!draw::recording&&mine()){ '
                     f'int k=(int){HOLD[name].format(*args)}; if(k==1) return; b_=k==2; }}')
    if name in SKIP_IF:
        lines.append(f'if({SKIP_IF[name].format(*args)}) return;')
    if name in CLIENT_STATE:
        lines.append(f'if(mine()) {CLIENT_STATE[name].format(*args)};')
    else:
        not_held = '!b_&&' if name in HOLD or name == 'glCallList' else ''
        lines.append(f'if({not_held}draw::pend&&mine()){{ (bat::waiting()?bat::why:bat::idle)[{func.index}]++; '
                     'draw::flush(); }')
    lines += batching_code(func)

    if resets_state(name):
        condition = '!t_compiling&&a0==GL_TEXTURE_ENV' if name.startswith('glTexEnv') else '!t_compiling'
        lines.append(f'if({condition}) draw::stale=1;')
    if name == 'glCallList':
        lines.append('if(!t_compiling&&mine()){ auto p=L(a0); '
                     'if(!p||!p->builds||p->flags&(1|2|4|32|64)) draw::s_reset(); }')
    if re.match(r'gl(Program)?Uniform\d(i|ui)', name) and name not in SKIP_IF:
        lines.append('if(mine()) draw::u_reset();')
    lines += list_building_code(func)

    if name in ALWAYS:
        lines.append(ALWAYS[name].format(*args))
    if name in BATCH_STATE:
        lines.append(f'if(!t_compiling&&mine()){{ {BATCH_STATE[name].format(*args)} }}')
    if name in BEFORE:
        lines.append(BEFORE[name].format(*args))
    if name in SKIP_IN_NULL_RUN:
        lines.append('if(g_null&&!t_compiling&&g_mode==GL_RENDER&&mine()'
                     f'&&{SKIP_IN_NULL_RUN[name].format(*args)}) return;')

    # not recording: the plain call
    plain_call = f'{call}; {after} return;' if func.is_void else f'return {call}; '
    lines.append(f'if(!t_compiling&&!(g_active&&mine())){{ {plain_call} }}')

    flag = list_flag(name)
    if flag:
        lines.append(f'if(t_compiling) t_flags|={flag};')
    lines.append(trace_code(func))
    if name in WHILE_RECORDING:
        lines.append(WHILE_RECORDING[name].format(*args))
    elif VERTEX_CALL.match(name):
        lines.append('h_vert();')
    timed_call = f'{call};' if func.is_void else f'{func.ret} r_={call}; t_.done(); return r_;'
    end_list = 'h_endlist();' if name == 'glEndList' else ''
    lines.append(f'{{ Timed t_({func.index}); {timed_call} }} {end_list} {after} }}')
    return lines


def stub_code(stubs):
    """Exports that are passed on to the system's DLL as they are."""
    names = ','.join(f'"{name}"' for name in stubs)
    lines = [f'enum {{ NSTUB={len(stubs)} }}; static const char* const g_stubname[NSTUB]={{{names}}}; '
             'static void* g_stub[NSTUB];']
    for i, name in enumerate(stubs):
        jump = f'jmp dword ptr [g_stub+{i * 4}]'
        if name in CONTEXT_STUBS or name.startswith('wglUseFont'):
            body = f'__asm {{ pushad }} __asm {{ call rt_leave }} __asm {{ popad }} __asm {{ {jump} }}'
        else:
            body = f'__asm {jump}'
        lines.append(f'extern "C" __declspec(naked) void p_{name}(){{ {body} }}')
        lines.append(f'__pragma(comment(linker,"/EXPORT:{name}=_p_{name}"))')
    return lines


def write_wrappers(stubs):
    indices = ','.join(f'F_{name}={i}' for i, name in enumerate(NAMES))
    names = ','.join(f'"{name}"' for name in NAMES)
    waits = ','.join('1' if is_wait(name) else '0' for name in NAMES)
    lines = [
        f'enum {{ NFUNC={len(NAMES)}, NBASE={len(BASE)} }};',
        f'enum {{{indices}}};',
        f'static const char* const g_name[NFUNC]={{{names}}};',
        'static void __cdecl rt_leave(); static void* g_real[NFUNC]; static unsigned g_cnt[NFUNC]; '
        'static unsigned long long g_cyc[NFUNC];',
        f'static const unsigned char g_wait[NFUNC]={{{waits}}};',
    ]
    for func in FUNCTIONS:
        lines += wrapper(func)
    lines += stub_code(stubs)
    extensions = ','.join(f'{{"{name}",(void*)x_{name},{NAMES.index(name)}}}' for name in sorted(EXT))
    lines.append(f'static const struct WrapEnt{{const char*n;void*w;int id;}} g_wrap[]={{{extensions}}};')
    with open(WRAPPERS_INC, 'w') as file:
        file.write('\n'.join(lines))


# ---- recorders.inc. A recorder either writes the call into the ring, with a copy of what it points at,
# or writes it and waits for the answer. Inside, p is the place in the ring, U is unsigned.

VECTOR_CALL = re.compile(
    r'gl(Vertex|Normal|Color|SecondaryColor|TexCoord|MultiTexCoord|Index|EdgeFlag|RasterPos|FogCoord|WindowPos)'
    r'(\d?)(b|s|i|f|d|ub|us|ui)?v(ARB|EXT)?$')
TYPE_SIZE = {None: 1, 'b': 1, 'ub': 1, 's': 2, 'us': 2, 'd': 8}
PLAIN_MATRIX_CALL = re.compile(r'gl(Load|Mult)(Transpose)?Matrix[fd](ARB)?$')


def image_size(width, height, depth, format_, type_):
    return f'rt::image({width},{height},{depth},{format_},{type_})'


def data_size(func):
    """How many bytes are behind the one pointer of a call, as a C++ expression; None if that is not known."""
    name = func.name

    def arg(i):
        return f'(rt::U)a{i}' if i < len(func.args) else ''

    match = VECTOR_CALL.match(name)
    if match:
        return str(int(match[2] or 1) * TYPE_SIZE.get(match[3], 4))
    match = re.match(r'glUniform(\d)(f|i|ui)v(ARB)?$', name)
    if match:
        return f'{arg(1)}*{int(match[1]) * 4}'
    match = re.match(r'glUniformMatrix(\d)(x(\d))?fv(ARB)?$', name)
    if match:
        return f'{arg(1)}*{int(match[1]) * int(match[3] or match[1]) * 4}'
    match = re.match(r'gl(Light|Material|LightModel|Fog|TexEnv|TexGen|TexParameter)(f|i|d)v$', name)
    if match:
        count = {
            'Light': f'({arg(1)}<=GL_POSITION?4:{arg(1)}==GL_SPOT_DIRECTION?3:1)',
            'Material': f'({arg(1)}==GL_SHININESS?1:{arg(1)}==GL_COLOR_INDEXES?3:4)',
            'LightModel': f'({arg(0)}==GL_LIGHT_MODEL_AMBIENT?4:1)',
            'Fog': f'({arg(0)}==GL_FOG_COLOR?4:1)',
            'TexEnv': f'({arg(1)}==GL_TEXTURE_ENV_COLOR?4:1)',
            'TexGen': f'({arg(1)}==GL_TEXTURE_GEN_MODE?1:4)',
            # 0x8E46: GL_TEXTURE_SWIZZLE_RGBA
            'TexParameter': f'({arg(1)}==GL_TEXTURE_BORDER_COLOR||{arg(1)}==0x8E46?4:1)',
        }[match[1]]
        return f'{count}*{8 if match[2] == "d" else 4}'
    if re.match(r'glDelete(Textures|Buffers|Framebuffers|Renderbuffers|Queries)(ARB|EXT)?$|glDrawBuffers(ARB)?$', name):
        return f'{arg(0)}*4'
    if PLAIN_MATRIX_CALL.match(name):
        return '128' if 'xd' in name else '64'
    return {
        'glClipPlane': '32',
        'glCallLists': f'{arg(0)}*(a1==GL_2_BYTES?2:a1==GL_3_BYTES?3:rt::width(a1))',
        'glBufferData': arg(1),
        'glBufferDataARB': arg(1),
        'glBufferSubData': arg(2),
        'glBufferSubDataARB': arg(2),
        'glPolygonStipple': image_size(32, 32, 1, 'GL_COLOR_INDEX', 'GL_BITMAP'),
        'glTexImage1D': image_size('a3', 1, 1, 'a5', 'a6'),
        'glTexImage2D': image_size('a3', 'a4', 1, 'a6', 'a7'),
        'glTexSubImage1D': image_size('a3', 1, 1, 'a4', 'a5'),
        'glTexSubImage2D': image_size('a4', 'a5', 1, 'a6', 'a7'),
        'glDrawPixels': image_size('a0', 'a1', 1, 'a2', 'a3'),
        'glBitmap': image_size('a0', 'a1', 1, 'GL_COLOR_INDEX', 'GL_BITMAP'),
        # with a buffer bound, the pointer is an offset into it
        'glCompressedTexImage2D': '(rt::ubuf?0u:(rt::U)a6)',
        'glCompressedTexImage2DARB': '(rt::ubuf?0u:(rt::U)a6)',
        'glCompressedTexSubImage2D': '(rt::ubuf?0u:(rt::U)a7)',
        'glCompressedTexSubImage2DARB': '(rt::ubuf?0u:(rt::U)a7)',
    }.get(name)


# lists changed while the thread is off: what is known about the old list is void
THREAD_OFF = {
    'glNewList': 'ebegin(a0); ',
    'glEndList': 'if(early.tid) eend(); ',
    'glDeleteLists': 'if(!owner&&fx&&a1>0) freefx(a0,a1); ',
}

# their effect is noted too, so that rthread.h can answer questions about the state itself
NOTED = {'glListBase', 'glEnable', 'glDisable', 'glMatrixMode', 'glActiveTexture', 'glActiveTextureARB', 'glDepthMask',
         'glCullFace', 'glViewport', 'glUseProgram', 'glUseProgramObjectARB', 'glBindFramebuffer',
         'glBindFramebufferEXT', 'glPushAttrib', 'glPopAttrib', 'glCallLists', 'glPushMatrix', 'glPopMatrix',
         'glLoadIdentity', 'glTranslatef', 'glTranslated', 'glScalef', 'glScaled', 'glRotatef', 'glRotated', 'glOrtho',
         'glFrustum'}
NOTED |= {name for name in NAMES if PLAIN_MATRIX_CALL.match(name)}

# code before a call is recorded; some of it returns, so that nothing is. Used without format():
# ID stands for the function's number, RAW for the code that writes the call into the ring.
FIRST = {
    'glDrawArrays':
        'if(a2<=0||a1<0) return; { U v[3]={a0,(U)a1,(U)a2}; if(drawn(ID,v,a1,a1+a2-1,0,0,0)) return; }',
    'glDrawElements': '{ U v[4]={a0,(U)a1,a2,(U)a3}; if(elements(ID,v,a1,a2,a3,3,1,0)) return; }',
    'glMultiDrawElementsBaseVertex':
        'if(ebuf&&vbos()&&a4>0&&a4<=(int)MOST/3){ settle(); U n=a4,*p=put(ID,7+n*3),*d=p+6; '
        'p[0]=a0; p[1]=(U)d; p[2]=a2; p[3]=(U)(d+n); p[4]=n; p[5]=(U)(d+n*2); '
        'memcpy(d,a1,n*4); memcpy(d+n,a3,n*4); memcpy(d+n*2,a5,n*4); return; }',

    'glVertexPointer': 'C.a[0]={(U)a0,a1,(U)a2,(U)a3,abuf}; return;',
    'glNormalPointer': 'C.a[1]={3,a0,(U)a1,(U)a2,abuf}; return;',
    'glColorPointer': 'C.a[2]={(U)a0,a1,(U)a2,(U)a3,abuf}; return;',
    'glIndexPointer': 'C.a[3]={1,a0,(U)a1,(U)a2,abuf}; return;',
    'glEdgeFlagPointer': 'C.a[4]={1,GL_UNSIGNED_BYTE,(U)a0,(U)a1,abuf}; return;',
    'glTexCoordPointer': 'if(C.unit<8) C.a[8+C.unit]={(U)a0,a1,(U)a2,(U)a3,abuf}; return;',
    'glPushClientAttrib': 'pushc(a0); a0&=1;',
    'glPopClientAttrib': 'popc();',
    'glEnableClientState': '{ int s=slotof(a0); if(s>=0){ C.on|=1u<<s; return; } }',
    'glDisableClientState': '{ int s=slotof(a0); if(s>=0){ C.on&=~(1u<<s); return; } }',
    'glPixelStorei': '{ int s=store(a0); if(s>=0) C.px[s]=a1; }',
    'glPixelStoref': '{ int s=store(a0); if(s>=0) C.px[s]=(int)a1; }',

    'glGetFloatv': 'get(ID,a0,a1); return;',
    'glGetDoublev': 'get(ID,a0,a1); return;',
    'glGetIntegerv': 'get(ID,a0,a1); return;',
    'glGetBooleanv': 'get(ID,a0,a1); return;',
    'glIsEnabled': 'return enabled(a0);',
    'glGetPointerv': 'raw(true);',
    'glGetError': 'put(C_ERR,1); return (GLenum)_InterlockedExchange(&err,0);',
    'glReadPixels': 'if(late(a0,a1,a2,a3,a4,a5,a6)) return; if(pbuf){ RAW return; }',

    'glGenLists': 'return genlists(a0);',
    'glGenTextures': 'gentex(a0,a1); return;',
    'glGenTexturesEXT': 'gentex(a0,a1); return;',
    'glNewList': 'freefx(a0,1); lmode=a1; lcur=a0; nfx=0;',
    'glEndList': 'endlist();',
    'glDeleteLists': 'if(a1>0) freefx(a0,a1);',
}
for name in ('glDrawRangeElements', 'glDrawRangeElementsEXT'):
    FIRST[name] = '{ U v[6]={a0,a1,a2,(U)a3,a4,(U)a5}; if(elements(ID,v,a3,a4,a5,5,a1,a2)) return; }'
for name in ('glFogCoordPointer', 'glFogCoordPointerEXT'):
    FIRST[name] = 'C.a[5]={1,a0,(U)a1,(U)a2,abuf}; return;'
for name in ('glSecondaryColorPointer', 'glSecondaryColorPointerEXT'):
    FIRST[name] = 'C.a[6]={(U)a0,a1,(U)a2,(U)a3,abuf}; return;'
for name in ('glLinkProgram', 'glLinkProgramARB', 'glDeleteProgram', 'glDeleteObjectARB'):
    FIRST[name] = 'nuni=0;'
for name in ('glDeleteFramebuffers', 'glDeleteFramebuffersEXT'):
    FIRST[name] = 'S.fbo=-1;'
for suffix in ('', 'ARB'):
    FIRST['glClientActiveTexture' + suffix] = 'C.unit=a0-0x84C0; return;'
    FIRST['glBindBuffer' + suffix] = 'buffer(ID,a0,a1);'
    FIRST['glDeleteBuffers' + suffix] = 'if(a0>0) nobuffers(a0,a1);'
    FIRST['glGetUniformLocation' + suffix] = 'return location(ID,(U)a0,(const char*)a1);'
    FIRST['glEnableVertexAttribArray' + suffix] = 'if(a0<32) attribs|=1u<<a0;'
    FIRST['glDisableVertexAttribArray' + suffix] = 'if(a0<32) attribs&=~(1u<<a0);'

UNUSUAL_CALL = re.compile(
    r'gl(InterleavedArrays|ArrayElement|LockArrays|BindVertexArray|DebugMessageCallback|\w*VertexArray\w*'
    r'|\w*ClientState(i|Indexed)|\w*ClientAttribDefault|MultiTexCoordPointer|\w*Pointer(ListIBM|vINTEL)'
    r'|\w*CommandList|Matrix\w+EXT)')
OTHER_DRAW_CALL = re.compile(r'gl(MultiDraw|MultiModeDraw|Draw(Arrays|Elements|RangeElements|TransformFeedback))')


def hands_back(func):
    """Too unusual to follow: the context goes back to the game's thread until the next picture."""
    return func.ret in FLOATS | DOUBLES or UNUSUAL_CALL.match(func.name) is not None


def early_note(func, store_args, pointers):
    """Code that notes a call while a list is built without the thread; empty if there is nothing to note."""
    if not func.is_void or func.name in THREAD_OFF or not (func.name in NOTED or func.name == 'glCallList'):
        return ''
    index, count = func.index, func.words
    size = data_size(func)
    if len(pointers) == 1 and size:
        pointer = pointers[0][1]
        return (f'if(early.tid&&{pointer}&&({size})<=256){{ U p[{count}+64]; {store_args} '
                f'memcpy(p+{count},{pointer},{size}); enote({index},p,{1 + count}+({size}+3)/4); }} ')
    if not pointers:
        return f'if(early.tid){{ U p[{count}+1]; (void)p; {store_args} enote({index},p,{1 + count}); }} '
    return ''


def recorder(func):
    name, index, count = func.name, func.index, func.words
    direct_call = func.call('tru')

    stores = []
    pointers = []  # (place in the command, argument)
    at = 0
    for type_, arg in zip(func.types, func.args):
        if words(type_) == 2 or type_ in FLOATS:
            stores.append(f'*({type_.replace("const", "")}*)(p+{at})={arg};')
        else:
            stores.append(f'p[{at}]=(U){arg};')
        if '*' in type_:
            pointers.append((at, arg))
        at += words(type_)
    store_args = ''.join(stores)

    record = f'U*p=put({index},{1 + count}); (void)p; {store_args}'
    if func.is_void:
        record_and_wait = f'{{ {record} sync({index}); return; }}'
    else:
        cast = '' if func.ret in INT64S else '(U)'
        record_and_wait = f'{{ {record} return ({func.ret}){cast}sync({index});  }}'
    note = f'note({index},p,{1 + count});' if name in NOTED else ''

    if func.is_void:
        other_thread = (f'{{ {early_note(func, store_args, pointers)}{THREAD_OFF.get(name, "")}'
                        f'{direct_call}; return; }}')
    else:
        other_thread = f'return {direct_call};'
    code = (f'static {func.ret} __stdcall r_{name}({func.params}){{ '
            f'typedef {func.ret}(__stdcall*R)({func.params}); if(!here()) {other_thread} ')

    if hands_back(func):
        return code + f'end(); {"" if func.is_void else "return "}{direct_call}; }}'

    code += FIRST.get(name, '').replace('ID', str(index)).replace('RAW', record) + ' '
    size = data_size(func)
    if OTHER_DRAW_CALL.match(name):
        code += 'raw(false); ' + record_and_wait
    elif name == 'glCallList':
        code += record + f'if(lmode||a0>=MAXLIST||fx[a0]) note({index},p,2);'
    elif func.is_void and size and len(pointers) == 1:
        at, pointer = pointers[0]
        big = ''  # pictures too big for the ring get memory of their own
        if name in ('glTexImage2D', 'glTexSubImage2D'):
            big = (f'if({pointer}) if(void* c_=big({pointer},b_)) {{ {record} p[{at}]=(U)c_; '
                   'run(unbig,(U)c_); return; } ')
        code += (f'U b_={size}; if(b_>MOST*4u) {{ {big}{record_and_wait} }} '
                 f'U n_={pointer}?(b_+3)/4:0,*p=put({index},{1 + count}+n_); {store_args} '
                 f'if(n_) p[{at}]=(U)memcpy(p+{count},{pointer},b_); ')
        if name in NOTED:
            code += f'note({index},p,{1 + count}+n_);'
    elif (func.is_void and (not pointers or name in ('glSelectBuffer', 'glFeedbackBuffer'))
          and 'PROC' not in func.declared_args):
        code += record + note
    else:
        code += record_and_wait
    return code + ' }'


def write_recorders():
    # rthread.h's table holds bytes
    sizes = ','.join(str(min(255, func.words)) for func in FUNCTIONS)
    pointers = ','.join(f'(void*)r_{name}' for name in NAMES)
    lines = [f'extern const unsigned char na[NFUNC]={{{sizes}}};']
    lines += [recorder(func) for func in FUNCTIONS]
    lines.append(f'extern void* const rec[NFUNC]={{{pointers}}};')
    with open(RECORDERS_INC, 'w') as file:
        file.write('\n'.join(lines))


def main():
    stubs = [name for name in EXPORTS if name not in BASE and name not in CUSTOM]
    write_wrappers(stubs)
    write_recorders()
    missing = [name for name in BASE if name not in EXPORTS]
    print('base', len(BASE), 'ext', len(EXT), 'exports', len(EXPORTS), 'stubs', stubs,
          'base not exported by system dll', missing)


main()
