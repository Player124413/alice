// Fixed-function subset used by the recovered renderer, expressed in
// OpenGL ES 2.0. The backend assembles client arrays and immediate-mode
// vertices; this file turns both into one interleaved stream and reproduces
// the texture-stage, alpha-test, fog and clip-plane behaviour in a single
// shader pair. It mirrors native/web/gl.c, which does the same job on WebGL 2,
// but targets ES 2.0 and the GLSL ES 1.00 that every 32-bit Android driver
// still implements.
//
// The shim keeps driver work intact. Blending, depth, stencil, culling,
// texture objects and texel uploads for the common formats stay on the
// vendor path, so the extra cost on mobile GPUs is one CPU copy per draw
// call -- the same traversal the desktop renderer already does for
// glLockArraysEXT-style batching.
#include "tr_local.h"
#include <SDL3/SDL.h> // SDL_arraysize; the engine headers do not pull SDL in.
#include <stdbool.h>

// The renderer's header maps qgl* to gl*. Inside the shim we need the real
// ES 2.0 entry points, so undo the redirects the shim itself provides.
#undef glClearDepth
#undef glDepthRange
#undef glEnable
#undef glDisable
#undef glActiveTexture
#undef glTexImage2D
#undef glReadPixels
#undef glDrawElements
#undef glDeleteTextures
#undef glBindTexture
#undef glTexEnvf
#undef glTexEnvi
#undef glTexEnvfv
#undef glTexEnviv

typedef struct {
    float xyz[3], uv[2][2];
    byte color[4];
} Vertex;

typedef struct {
    const byte *data;
    int stride;
    bool enabled;
} Array;

typedef struct {
    float values[16];
} Matrix;

typedef struct {
    Matrix stack[16];
    int top;
} MatrixStack;

static struct {
    GLuint program, vbo, ibo;
    GLint mv, projection, stages, test, fog, clip;
    MatrixStack model, proj, *active;
    Array xyz, color, uv[2];
    int unit, client, capacity;
    bool textured[2], alpha, fogged, clipped, ready;
    GLenum env[2], alphaFunc;
    float alphaRef, fogColor[4], fogEnd, plane[4];
    Vertex current;
    GLenum primitive;
    int count;
    GLuint textures[1024 + MAX_DRAWIMAGES];
} state;

static Vertex vertices[SHADER_MAX_VERTEXES];
static GLushort indexes[SHADER_MAX_INDEXES];

// What the renderer actually submitted. A device with a black screen and zero
// draws has a renderer problem; one with draws and no picture has a platform
// problem, and the two need different fixes.
static struct {
    unsigned long long draws, vertices;
} submitted;

// Every Android GPU that reports ES 2.0 supports highp in vertex shaders.
// Fragment highp is optional on the oldest 32-bit parts, so guard it and let
// the compiler fall back to mediump there.
static const char vertex_shader[] =
    "attribute vec3 pos;\n"
    "attribute vec4 coords;\n"
    "attribute vec4 color;\n"
    "uniform mat4 mv, projection;\n"
    "uniform vec4 plane;\n"
    "varying vec4 uv, primary;\n"
    "varying vec2 distanceTo;\n"
    "void main() {\n"
    "  vec4 eye = mv * vec4(pos, 1.0);\n"
    "  gl_Position = projection * eye;\n"
    "  distanceTo = vec2(abs(eye.z), dot(plane, eye));\n"
    "  uv = coords; primary = color;\n"
    "}\n";

static const char fragment_shader[] =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "precision highp float;\n"
    "#else\n"
    "precision mediump float;\n"
    "#endif\n"
    "varying vec4 uv, primary;\n"
    "varying vec2 distanceTo;\n"
    "uniform sampler2D base, detail;\n"
    "uniform ivec2 stages;\n"
    "uniform vec2 test;\n"
    "uniform vec4 fog;\n"
    "vec4 applyStage(int op, vec4 prev, vec4 tex) {\n"
    "  if (op == 2) return tex;\n"
    "  if (op == 3) return vec4(min(prev.rgb + tex.rgb, vec3(1.0)), prev.a * tex.a);\n"
    "  if (op == 4) return vec4(mix(prev.rgb, tex.rgb, tex.a), prev.a);\n"
    "  if (op == 5) return vec4(mix(tex.rgb, primary.rgb, primary.a), prev.a * tex.a);\n"
    "  return prev * tex;\n"
    "}\n"
    "void main() {\n"
    "  if (distanceTo.y < 0.0) discard;\n"
    "  vec4 c = primary;\n"
    "  if (stages.x != 0) c = applyStage(stages.x, c, texture2D(base, uv.xy));\n"
    "  if (stages.y != 0) c = applyStage(stages.y, c, texture2D(detail, uv.zw));\n"
    // test.x carries GL_NEVER..GL_ALWAYS as 0..7, test.y the reference
    // value. ES 2.0 has no alpha test, so the comparison happens here with
    // the same meaning as the fixed-function state the renderer sets.
    "  int f = int(test.x + 0.5);\n"
    "  float ref = test.y;\n"
    "  bool pass = true;\n"
    "  if (f == 0) pass = false;\n"
    "  else if (f == 1) pass = c.a < ref;\n"
    "  else if (f == 2) pass = c.a == ref;\n"
    "  else if (f == 3) pass = c.a <= ref;\n"
    "  else if (f == 4) pass = c.a > ref;\n"
    "  else if (f == 5) pass = c.a != ref;\n"
    "  else if (f == 6) pass = c.a >= ref;\n"
    "  if (!pass) discard;\n"
    "  gl_FragColor = vec4(mix(c.rgb, fog.rgb, min(distanceTo.x * fog.a, 1.0)), c.a);\n"
    "}\n";

bool AliceGL_Ready(void) { return state.ready; }

void AliceGL_Stats(unsigned long long *draws, unsigned long long *vertices) {
    if (draws) *draws = submitted.draws;
    if (vertices) *vertices = submitted.vertices;
}

// The engine only queries the error state in its own diagnostics, so the frame
// code is free to drain it once per frame and report what the driver thinks.
GLenum AliceGL_LastError(void) { return glGetError(); }

static void attach(GLenum type, const char *source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char error[2048] = "";
        glGetShaderInfoLog(shader, sizeof(error), NULL, error);
        Sys_Error("GLES shader: %s", error);
    }
    glAttachShader(state.program, shader);
    glDeleteShader(shader);
}

void AliceGL_Init(void) {
    memset(&state, 0, sizeof(state));
    state.program = glCreateProgram();
    attach(GL_VERTEX_SHADER, vertex_shader);
    attach(GL_FRAGMENT_SHADER, fragment_shader);
    // ES 2.0 has no layout qualifiers. Bind before linking instead.
    glBindAttribLocation(state.program, 0, "pos");
    glBindAttribLocation(state.program, 1, "coords");
    glBindAttribLocation(state.program, 2, "color");
    glLinkProgram(state.program);
    GLint ok = 0;
    glGetProgramiv(state.program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char error[2048] = "";
        glGetProgramInfoLog(state.program, sizeof(error), NULL, error);
        Sys_Error("GLES program: %s", error);
    }
    glUseProgram(state.program);
    state.mv = glGetUniformLocation(state.program, "mv");
    state.projection = glGetUniformLocation(state.program, "projection");
    state.stages = glGetUniformLocation(state.program, "stages");
    state.test = glGetUniformLocation(state.program, "test");
    state.fog = glGetUniformLocation(state.program, "fog");
    state.clip = glGetUniformLocation(state.program, "plane");
    glUniform1i(glGetUniformLocation(state.program, "base"), 0);
    glUniform1i(glGetUniformLocation(state.program, "detail"), 1);
    glGenBuffers(1, &state.vbo);
    glGenBuffers(1, &state.ibo);
    state.capacity = 0;
    glBindBuffer(GL_ARRAY_BUFFER, state.vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, state.ibo);
    for (GLuint i = 0; i < 3; ++i) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), NULL);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          (void *)offsetof(Vertex, uv));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex),
                          (void *)offsetof(Vertex, color));
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glColor4f(1, 1, 1, 1);
    glActiveTexture(GL_TEXTURE0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CLIP_PLANE0);
    state.ready = true;
}

void AliceGL_RestoreState(void) {
    if (!state.ready) return;
    glUseProgram(state.program);
    glBindBuffer(GL_ARRAY_BUFFER, state.vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, state.ibo);
    for (GLuint i = 0; i < 3; ++i) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), NULL);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          (void *)offsetof(Vertex, uv));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex),
                          (void *)offsetof(Vertex, color));
}

void AliceGL_Shutdown(void) {
    if (!state.ready) return;
    glDeleteTextures((GLsizei)SDL_arraysize(state.textures), state.textures);
    glDeleteBuffers(1, &state.vbo);
    glDeleteBuffers(1, &state.ibo);
    glUseProgram(0);
    glDeleteProgram(state.program);
    memset(&state, 0, sizeof(state));
}

// Only the projection and model-view stacks are needed. The portal plane is
// set with the orthogonal s_flipMatrix as the current model-view, exactly as
// on the desktop renderer.
static float *top(MatrixStack *m) { return m->stack[m->top].values; }
void glMatrixMode(GLenum mode) {
    state.active = mode == GL_PROJECTION ? &state.proj : &state.model;
}
void glLoadMatrixf(const GLfloat *m) { memcpy(top(state.active), m, sizeof(Matrix)); }
void glLoadIdentity(void) {
    static const Matrix identity = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    glLoadMatrixf(identity.values);
}
void glPushMatrix(void) {
    MatrixStack *m = state.active;
    if (m->top >= (int)SDL_arraysize(m->stack) - 1) Sys_Error("GLES matrix stack overflow");
    m->stack[m->top + 1] = m->stack[m->top];
    ++m->top;
}
void glPopMatrix(void) {
    if (!state.active->top) Sys_Error("GLES matrix stack underflow");
    --state.active->top;
}
void glTranslatef(GLfloat x, GLfloat y, GLfloat z) {
    float *m = top(state.active);
    for (int i = 0; i < 4; ++i) m[12 + i] += x * m[i] + y * m[4 + i] + z * m[8 + i];
}
void glOrtho(double l, double r, double b, double t, double n, double f) {
    glTranslatef(-(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n));
    float *m = top(state.active);
    for (int i = 0; i < 4; ++i) {
        m[i] *= 2 / (r - l);
        m[4 + i] *= 2 / (t - b);
        m[8 + i] *= -2 / (f - n);
    }
}
void glClipPlane(GLenum plane, const double *p) {
    float *m = top(&state.model);
    for (int i = 0; i < 4; ++i)
        state.plane[i] = m[i] * p[0] + m[i + 4] * p[1] + m[i + 8] * p[2] + m[i + 12] * p[3];
}
void AliceGL_DepthRange(double n, double f) { glDepthRangef(n, f); }
void AliceGL_ClearDepth(double depth) { glClearDepthf(depth); }
void glAlphaFunc(GLenum func, GLclampf ref) { state.alphaFunc = func; state.alphaRef = ref; }
void glFogfv(GLenum name, const GLfloat *v) {
    if (name == GL_FOG_COLOR) memcpy(state.fogColor, v, sizeof(state.fogColor));
}
void glFogf(GLenum name, GLfloat v) { if (name == GL_FOG_END) state.fogEnd = v; }

static void set_cap(GLenum cap, bool enable) {
    switch (cap) {
    case GL_TEXTURE_2D: state.textured[state.unit] = enable; break;
    case GL_FOG: state.fogged = enable; break;
    case GL_ALPHA_TEST: state.alpha = enable; break;
    case GL_CLIP_PLANE0: state.clipped = enable; break;
    // Wireframe and stipple modes are desktop diagnostics.
    case GL_LINE_STIPPLE: case GL_POLYGON_STIPPLE: break;
    default: if (enable) glEnable(cap); else glDisable(cap); break;
    }
}
void AliceGL_Enable(GLenum cap) { set_cap(cap, true); }
void AliceGL_Disable(GLenum cap) { set_cap(cap, false); }

void AliceGL_ActiveTexture(GLenum texture) {
    state.unit = texture - GL_TEXTURE0;
    glActiveTexture(texture);
}
void AliceGL_ClientActiveTexture(GLenum texture) { state.client = texture - GL_TEXTURE0; }
void AliceGL_TexEnv(GLenum target, GLenum name, GLfloat value) {
    (void)target;
    if (name == GL_TEXTURE_ENV_MODE) state.env[state.unit] = (GLenum)value;
}
static int stage(int unit) {
    if (!state.textured[unit]) return 0;
    switch (state.env[unit]) {
    case GL_REPLACE: return 2;
    case GL_ADD: return 3;
    case GL_DECAL: return 4;
    case GL_COMBINE_ARB: case GL_COMBINE4_NV: return 5;
    default: return 1;
    }
}

// The renderer picks its own texture numbers. ES 2.0 requires names from
// glGenTextures, so translate them and keep the engine's numbering.
static GLuint bound[2];  // driver texture names per unit, as bound
void AliceGL_BindTexture(GLenum target, GLuint name) {
    if (name >= (GLuint)SDL_arraysize(state.textures)) Sys_Error("Bad texture number %u", name);
    if (name && !state.textures[name]) glGenTextures(1, &state.textures[name]);
    glBindTexture(target, state.textures[name]);
    if (state.unit >= 0 && state.unit < 2) bound[state.unit] = state.textures[name];
}

// The platform's own passes (the resolve in targets.c) bind their real texture
// names straight to the driver while the renderer skips a bind when it thinks
// the texture is already current. Put the driver back on the names the shim
// handed out, and on the unit the renderer last selected.
void AliceGL_RestoreTexture(void) {
    for (int unit = 0; unit < 2; ++unit) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D, bound[unit]);
    }
    glActiveTexture(GL_TEXTURE0 + (state.unit >= 0 && state.unit < 2 ? state.unit : 0));
}
void AliceGL_DeleteTextures(GLsizei count, const GLuint *names) {
    for (GLsizei i = 0; i < count; ++i) {
        GLuint name = names[i];
        if (name < (GLuint)SDL_arraysize(state.textures) && state.textures[name]) {
            glDeleteTextures(1, &state.textures[name]);
            state.textures[name] = 0;
        }
    }
}

// ES 2.0 requires the internal format to match the source format, and it
// discards nothing: uploading GL_RGBA data into RGB storage would read four
// bytes per texel on the desktop path. Repack the RGB cases instead.
static void upload(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                   GLenum format, GLenum type, const void *pixels) {
    bool rgb_storage = internal == GL_RGB || internal == GL_RGB8 || internal == GL_RGB5 ||
                       internal == 3 || internal == GL_RGB4_S3TC;
    if (rgb_storage && format == GL_RGBA) {
        size_t count = (size_t)w * h;
        byte *rgb = malloc(3 * count);
        if (!rgb) Sys_Error("Allocating GLES texture");
        for (size_t i = 0; i < count; ++i)
            memcpy(rgb + 3 * i, (const byte *)pixels + 4 * i, 3);
        glTexImage2D(target, level, GL_RGB, w, h, 0, GL_RGB, type, rgb);
        free(rgb);
        return;
    }
    if (rgb_storage && format == GL_RGB) {
        glTexImage2D(target, level, GL_RGB, w, h, 0, GL_RGB, type, pixels);
        return;
    }
    glTexImage2D(target, level, format, w, h, 0, format, type, pixels);
}
void AliceGL_TexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                        GLint border, GLenum format, GLenum type, const GLvoid *pixels) {
    (void)border;
    upload(target, level, internal, w, h, format, type, pixels);
}

// ES 2.0 reads back RGBA bytes only. Save thumbnails and captures ask for
// tightly packed RGB, and a few diagnostics ask for depth or stencil.
void AliceGL_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format,
                        GLenum type, GLvoid *pixels) {
    if (format == GL_RGB && type == GL_UNSIGNED_BYTE) {
        size_t count = (size_t)w * h;
        byte *rgba = malloc(count * 4);
        if (!rgba) Sys_Error("Allocating GLES readback");
        glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        for (size_t i = 0; i < count; ++i) memcpy((byte *)pixels + 3 * i, rgba + 4 * i, 3);
        free(rgba);
        return;
    }
    if (format == GL_DEPTH_COMPONENT) {
        memset(pixels, 0, (size_t)w * h * sizeof(float));
        return;
    }
    if (format == GL_STENCIL_INDEX) {
        memset(pixels, 0, (size_t)w * h);
        return;
    }
    glReadPixels(x, y, w, h, format, type, pixels);
}

static void prepare(int count) {
    glUniformMatrix4fv(state.mv, 1, GL_FALSE, top(&state.model));
    glUniformMatrix4fv(state.projection, 1, GL_FALSE, top(&state.proj));
    glUniform2i(state.stages, stage(0), stage(1));
    glUniform2f(state.test, state.alpha ? state.alphaFunc - GL_NEVER : 0, state.alphaRef);
    float scale = state.fogged && state.fogEnd > 0 ? 1 / state.fogEnd : 0;
    glUniform4f(state.fog, state.fogColor[0], state.fogColor[1], state.fogColor[2], scale);
    if (state.clipped) glUniform4fv(state.clip, 1, state.plane);
    else glUniform4f(state.clip, 0, 0, 0, 0);
    glBindBuffer(GL_ARRAY_BUFFER, state.vbo);
    if (count > state.capacity) {
        // Grow once, then orphan on later draws: the driver can hand us a new
        // allocation instead of waiting for the previous frame's vertices.
        glBufferData(GL_ARRAY_BUFFER, count * sizeof(Vertex), vertices, GL_DYNAMIC_DRAW);
        state.capacity = count;
    } else {
        glBufferData(GL_ARRAY_BUFFER, state.capacity * sizeof(Vertex), NULL, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, count * sizeof(Vertex), vertices);
    }
}

void glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *ptr) {
    (void)size; (void)type;
    state.xyz = (Array){ptr, stride ? stride : 3 * (GLsizei)sizeof(float), true};
}
void glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *ptr) {
    (void)size; (void)type;
    state.color.data = ptr;
    state.color.stride = stride ? stride : 4;
}
void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *ptr) {
    (void)size; (void)type;
    Array *a = &state.uv[state.client];
    a->data = ptr;
    a->stride = stride ? stride : 2 * (GLsizei)sizeof(float);
}
static void client_state(GLenum array, bool on) {
    if (array == GL_COLOR_ARRAY) state.color.enabled = on;
    if (array == GL_TEXTURE_COORD_ARRAY) state.uv[state.client].enabled = on;
}
void glEnableClientState(GLenum array) { client_state(array, true); }
void glDisableClientState(GLenum array) { client_state(array, false); }

static void read_vertex(Vertex *v, unsigned int i) {
    *v = state.current;
    memcpy(v->xyz, state.xyz.data + i * state.xyz.stride, sizeof(v->xyz));
    if (state.color.enabled) memcpy(v->color, state.color.data + i * state.color.stride, 4);
    for (int t = 0; t < 2; ++t) {
        const Array *a = &state.uv[t];
        if (state.textured[t] && a->enabled) memcpy(v->uv[t], a->data + i * a->stride, sizeof(v->uv[t]));
    }
}

// ES 2.0 lacks 32-bit indices unless GL_OES_element_index_uint is present.
// The renderer never batches more than SHADER_MAX_VERTEXES, so narrow the
// indices once into a reusable array.
void AliceGL_DrawElements(GLenum mode, GLsizei count, GLenum type, const GLvoid *data) {
    if (count <= 0 || !state.xyz.data) return;
    if (count > (GLsizei)SDL_arraysize(indexes)) Sys_Error("Too many GLES indices");
    const glIndex_t *source = data;
    if (type != GL_INDEX_TYPE) Sys_Error("Bad GLES index type");
    glIndex_t last = 0;
    for (GLsizei i = 0; i < count; ++i) {
        if (source[i] > last) last = source[i];
        indexes[i] = (GLushort)source[i];
    }
    if (last >= SHADER_MAX_VERTEXES) Sys_Error("Bad GLES index %d", (int)last);
    for (glIndex_t i = 0; i <= last; ++i) read_vertex(&vertices[i], i);
    prepare(last + 1);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, state.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, count * sizeof(GLushort), NULL, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, count * sizeof(GLushort), indexes);
    glDrawElements(mode, count, GL_UNSIGNED_SHORT, NULL);
    ++submitted.draws;
    submitted.vertices += (unsigned long long)count;
}

void AliceGL_MultiTexCoord2f(GLenum texture, GLfloat s, GLfloat t) {
    float *uv = state.current.uv[texture - GL_TEXTURE0];
    uv[0] = s;
    uv[1] = t;
}
void glTexCoord2f(GLfloat s, GLfloat t) { AliceGL_MultiTexCoord2f(GL_TEXTURE0, s, t); }
void glTexCoord2fv(const GLfloat *v) { glTexCoord2f(v[0], v[1]); }
static byte channel(float v) { return (byte)(fminf(fmaxf(v, 0), 1) * 255 + 0.5f); }
void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    GLubyte value[4] = {channel(r), channel(g), channel(b), channel(a)};
    glColor4ubv(value);
}
void glColor4ubv(const GLubyte *v) { memcpy(state.current.color, v, 4); }
void glColor3f(GLfloat r, GLfloat g, GLfloat b) { glColor4f(r, g, b, 1); }
void glColor3fv(const GLfloat *v) { glColor3f(v[0], v[1], v[2]); }
void glBegin(GLenum primitive) {
    state.primitive = primitive;
    state.count = 0;
}
static Vertex *append(void) {
    if (state.count >= SHADER_MAX_VERTEXES) Sys_Error("Too many immediate vertices");
    return &vertices[state.count++];
}
void glArrayElement(GLint i) { read_vertex(append(), (unsigned int)i); }
void glVertex3fv(const GLfloat *v) {
    Vertex *out = append();
    *out = state.current;
    memcpy(out->xyz, v, sizeof(out->xyz));
}
void glVertex3f(GLfloat x, GLfloat y, GLfloat z) {
    GLfloat v[3] = {x, y, z};
    glVertex3fv(v);
}
void glVertex2f(GLfloat x, GLfloat y) { glVertex3f(x, y, 0); }
void glVertex2i(GLint x, GLint y) { glVertex3f((GLfloat)x, (GLfloat)y, 0); }

void glEnd(void) {
    if (!state.count) return;
    prepare(state.count);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, state.ibo);
    if (state.primitive == GL_QUADS || state.primitive == GL_POLYGON) {
        // ES 2.0 has neither quads nor polygons.
        int n = 0, corner = 0;
        for (int i = 0; i < state.count; ++i) indexes[i] = (GLushort)i;
        if (state.primitive == GL_QUADS) {
            for (int i = 0; i + 3 < state.count; i += 4) {
                for (int t = 0; t < 6; ++t) {
                    static const int order[6] = {0, 1, 2, 0, 2, 3};
                    indexes[n++] = (GLushort)(i + order[t]);
                }
            }
            corner = GL_TRIANGLES;
        } else {
            for (int i = 1; i + 1 < state.count; ++i) {
                indexes[n++] = (GLushort)0;
                indexes[n++] = (GLushort)i;
                indexes[n++] = (GLushort)(i + 1);
            }
            corner = GL_TRIANGLES;
        }
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, n * sizeof(GLushort), NULL, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, n * sizeof(GLushort), indexes);
        glDrawElements(corner, n, GL_UNSIGNED_SHORT, NULL);
        ++submitted.draws;
        submitted.vertices += (unsigned long long)n;
    } else {
        glDrawArrays(state.primitive, 0, state.count);
        ++submitted.draws;
        submitted.vertices += (unsigned long long)state.count;
    }
    state.count = 0;
}

// Desktop-only modes used by diagnostics. Texture edges are already clamped
// by the renderer, so no border colour is needed.
void glLineStipple(GLint factor, GLushort pattern) { (void)factor; (void)pattern; }
void glPolygonMode(GLenum face, GLenum mode) { (void)face; (void)mode; }
void glShadeModel(GLenum mode) { (void)mode; }
void glCallList(GLuint list) { (void)list; }
