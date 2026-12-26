// Offscreen rendering for the Android backend: one colour texture at a
// scale of the drawable size, one packed depth/stencil renderbuffer, a
// filtered resolve and a single-quad present path.
//
// This replaces the desktop target code, which relies on GL_EXT_framebuffer_blit
// and push/pop attribute stacks. ES 2.0 has neither, and the drawable can be
// far larger than a mid-range mobile GPU can fill at 60 Hz, so the scale is
// allowed to go below 1. The adaptive governor in quality.c moves it while
// the frame budget is measured, and the launcher can pin it.
#include "tr_local.h"
#include "host.h"
#include "targets.h"
#include "window_gamma.h"
#include "gles.h"

// gles.h redirects the calls the engine makes to the ES 2.0 shim: it hands out
// driver texture names, keeps its own texture-stage bookkeeping and repacks
// uploads. None of that applies to this file, which owns real GL names
// (aa.color, aa.depth, aa.ramp) and its own program. Going through the shim
// here meant glBindTexture(GL_TEXTURE_2D, aa.color) looked up aa.color in the
// engine's name table, generated a fresh empty texture and sampled that as the
// scene: every frame presented black. Reach the driver directly instead.
#undef glActiveTexture
#undef glBindTexture
#undef glDeleteTextures
#undef glDisable
#undef glEnable
#undef glTexImage2D

static struct {
    cvar_t *scale_cvar, *ssaa_cvar;
    GLuint framebuffer, color, depth;
    GLuint present_program, present_vbo, ramp;
    GLint present_texture, present_ramp, present_gamma;
    unsigned gamma_version;
    int width, height, scene_width, scene_height;
    float scale;
    bool active, ready, packed, force, reported;
} aa;

static const char *present_vertex =
    "attribute vec2 pos;\n"
    "varying vec2 uv;\n"
    "void main() {\n"
    "  uv = pos * 0.5 + 0.5;\n"
    "  gl_Position = vec4(pos, 0.0, 1.0);\n"
    "}\n";

static const char *present_fragment =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "precision highp float;\n"
    "#else\n"
    "precision mediump float;\n"
    "#endif\n"
    "varying vec2 uv;\n"
    "uniform sampler2D scene, ramp;\n"
    "uniform float gamma;\n"
    "void main() {\n"
    "  vec4 c = texture2D(scene, uv);\n"
    "  if (gamma > 0.5) {\n"
    "    vec3 u = (c.rgb * 255.0 + 0.5) / 256.0;\n"
    "    c.rgb = vec3(texture2D(ramp, vec2(u.r, 0.5)).r,\n"
    "                 texture2D(ramp, vec2(u.g, 0.5)).g,\n"
    "                 texture2D(ramp, vec2(u.b, 0.5)).b);\n"
    "  }\n"
    "  gl_FragColor = c;\n"
    "}\n";

static GLuint compile(GLenum type, const char *source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        Sys_Error("Present shader: %s", log);
    }
    return shader;
}

static void present_init(void) {
    GLuint vertex = compile(GL_VERTEX_SHADER, present_vertex);
    GLuint fragment = compile(GL_FRAGMENT_SHADER, present_fragment);
    aa.present_program = glCreateProgram();
    glAttachShader(aa.present_program, vertex);
    glAttachShader(aa.present_program, fragment);
    glBindAttribLocation(aa.present_program, 0, "pos");
    glLinkProgram(aa.present_program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint ok = 0;
    glGetProgramiv(aa.present_program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetProgramInfoLog(aa.present_program, sizeof(log), NULL, log);
        Sys_Error("Present program: %s", log);
    }
    aa.present_texture = glGetUniformLocation(aa.present_program, "scene");
    aa.present_ramp = glGetUniformLocation(aa.present_program, "ramp");
    aa.present_gamma = glGetUniformLocation(aa.present_program, "gamma");
    static const float quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
    glGenBuffers(1, &aa.present_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, aa.present_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
}

void Targets_Init(void) {
    memset(&aa, 0, sizeof(aa));
    aa.scale_cvar = ri.Cvar_Get("r_renderScale", "1", CVAR_ARCHIVE);
    aa.ssaa_cvar = ri.Cvar_Get("r_ssaa", "1", CVAR_ARCHIVE);
    present_init();
    aa.ready = true;
}

static void release(void) {
    if (aa.color) glDeleteTextures(1, &aa.color);
    if (aa.depth) glDeleteRenderbuffers(1, &aa.depth);
    if (aa.framebuffer) glDeleteFramebuffers(1, &aa.framebuffer);
    aa.color = aa.depth = aa.framebuffer = 0;
    aa.active = false;
}

void Targets_Shutdown(void) {
    release();
    if (aa.ramp) glDeleteTextures(1, &aa.ramp);
    if (aa.present_program) glDeleteProgram(aa.present_program);
    if (aa.present_vbo) glDeleteBuffers(1, &aa.present_vbo);
    memset(&aa, 0, sizeof(aa));
}

// A 32-bit process shares 4 GiB of address space with the engine's hunk,
// both game modules and every texture. Keep the scene buffers well below
// what a 64-bit desktop build can afford.
static int budget_bytes(void) { return sizeof(void *) == 4 ? 96 << 20 : 384 << 20; }

static bool allocate(int width, int height) {
    release();
    aa.scene_width = width;
    aa.scene_height = height;
    glGenTextures(1, &aa.color);
    glBindTexture(GL_TEXTURE_2D, aa.color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, NULL);
    glGenRenderbuffers(1, &aa.depth);
    glBindRenderbuffer(GL_RENDERBUFFER, aa.depth);
    // Packed depth/stencil is an extension on ES 2.0 and is present on every
    // driver that ships a stencil buffer. Fall back to depth only.
    aa.packed = true;
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, width, height);
    glGenFramebuffers(1, &aa.framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, aa.framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, aa.color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, aa.depth);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, aa.depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        aa.packed = false;
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
        glDeleteRenderbuffers(1, &aa.depth);
        glGenRenderbuffers(1, &aa.depth);
        glBindRenderbuffer(GL_RENDERBUFFER, aa.depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, aa.depth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            release();
            return false;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    aa.active = true;
    return true;
}

// r_renderScale is the adaptive knob (0.5 to 1.0). r_ssaa keeps its desktop
// meaning above 1.0 for players who prefer a sharper picture over a higher
// refresh rate.
static float chosen_scale(void) {
    float scale = aa.scale_cvar ? SDL_clamp(aa.scale_cvar->value, 0.4f, 1.0f) : 1.0f;
    if (aa.ssaa_cvar && aa.ssaa_cvar->value > 1) scale *= SDL_clamp(aa.ssaa_cvar->value, 1.0f, 2.0f);
    return SDL_clamp(scale, 0.4f, 2.0f);
}

static bool configure(void) {
    float scale = chosen_scale();
    // A non-identity brightness ramp is applied by the present pass. When
    // the player changes brightness the scene goes through the offscreen
    // buffer even at native resolution, which costs one textured quad.
    bool force = !AliceGammaIdentity();
    bool unchanged = aa.width == glConfig.vidWidth && aa.height == glConfig.vidHeight &&
                     fabsf(scale - aa.scale) < 0.001f && force == aa.force;
    if (unchanged) return false;
    aa.width = glConfig.vidWidth;
    aa.height = glConfig.vidHeight;
    aa.scale = scale;
    aa.force = force;
    release();
    if (force || scale > 1.001f || scale < 0.999f) {
        int width = (int)lround(aa.width * (double)scale);
        int height = (int)lround(aa.height * (double)scale);
        if (width < 320) width = 320;
        if (height < 240) height = 240;
        while (width > 0 && height > 0 &&
               (uint64_t)width * height * 8u > (uint64_t)budget_bytes()) {
            width = width * 3 / 4;
            height = height * 3 / 4;
        }
        if (!allocate(width, height))
            Com_Printf("Cannot allocate %dx%d scene buffer, drawing directly\n", width, height);
    }
    Com_Printf("Render scale %.2f: %dx%d%s%s\n", aa.scale, aa.scene_width, aa.scene_height,
               aa.active ? "" : " (direct)", force ? " brightness pass" : "");
    return true;
}

void Targets_DrawBuffer(GLenum buffer) {
    if (buffer != GL_BACK) {
        // The engine selects the front buffer only once it stops drawing.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        aa.active = false;
        return;
    }
    configure();
    if (aa.color && aa.framebuffer) {
        glBindFramebuffer(GL_FRAMEBUFFER, aa.framebuffer);
        aa.active = true;
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    aa.active = false;
}

static void scale_rect(GLint *x, GLint *y, GLsizei *w, GLsizei *h) {
    if (!aa.active) return;
    double sx = (double)aa.scene_width / aa.width, sy = (double)aa.scene_height / aa.height;
    GLint x0 = (GLint)lround(*x * sx), y0 = (GLint)lround(*y * sy);
    *w = (GLsizei)lround((*x + (double)*w) * sx) - x0;
    *h = (GLsizei)lround((*y + (double)*h) * sy) - y0;
    *x = x0;
    *y = y0;
}

void Targets_Viewport(GLint x, GLint y, GLsizei w, GLsizei h) {
    scale_rect(&x, &y, &w, &h);
    glViewport(x, y, w, h);
}

void Targets_Scissor(GLint x, GLint y, GLsizei w, GLsizei h) {
    scale_rect(&x, &y, &w, &h);
    glScissor(x, y, w, h);
}

// Draw the scene texture across the whole drawable, optionally through the
// recovered gamma ramp. The engine re-establishes its tracked state at the
// start of the next batch, so restore the defaults it expects instead of
// paying for a state query round trip.
static void upload_ramp(void) {
    if (!aa.present_program) return;
    if (!aa.ramp) glGenTextures(1, &aa.ramp);
    glBindTexture(GL_TEXTURE_2D, aa.ramp);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 256, 1, 0, GL_RGB, GL_UNSIGNED_BYTE,
                 AliceGammaTable());
    aa.gamma_version = AliceGammaVersion();
}

void Targets_Present(void) {
    if (!aa.active || !aa.framebuffer) return;
    bool gamma = !AliceGammaIdentity();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, aa.width, aa.height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(aa.present_program);
    glUniform1i(aa.present_texture, 0);
    if (gamma) {
        glActiveTexture(GL_TEXTURE1);
        if (!aa.ramp || aa.gamma_version != AliceGammaVersion()) upload_ramp();
        glBindTexture(GL_TEXTURE_2D, aa.ramp);
        glUniform1i(aa.present_ramp, 1);
    }
    // Uploading the ramp rebinds its own texture, and unit 0 is the unit the
    // scene sampler reads, so bind the scene last.
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, aa.color);
    glUniform1f(aa.present_gamma, gamma ? 1.0f : 0.0f);
    glBindBuffer(GL_ARRAY_BUFFER, aa.present_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    if (!aa.reported) {
        // One line in the log says the scene reached the drawable at all: a
        // black screen with this line present means the renderer drew nothing,
        // not that the resolve pass dropped it.
        GLenum error = glGetError();
        Com_Printf("Present pass %dx%d to %dx%d drawable%s\n", aa.scene_width,
                   aa.scene_height, aa.width, aa.height,
                   error ? " (GL error)" : "");
        aa.reported = true;
    }
    aa.active = false;
    // The pass above bound its own textures on units 0 and 1 behind the
    // shim's back, and the renderer skips a bind when it believes the texture
    // is already current. Hand the shim's bindings back before it draws again.
    AliceGL_RestoreTexture();
    AliceGL_RestoreState();
    GL_SetDefaultState();
}

void Targets_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h,
                        GLenum format, GLenum type, void *pixels) {
    // Saves read the resolved image before the frame has finished, so resolve
    // into the back buffer, read it, then keep drawing into the scene buffer.
    bool resume = aa.active;
    if (resume) Targets_Present();
    glReadPixels(x, y, w, h, format, type, pixels);
    if (resume && aa.framebuffer) {
        glBindFramebuffer(GL_FRAMEBUFFER, aa.framebuffer);
        glViewport(0, 0, aa.scene_width, aa.scene_height);
        aa.active = true;
    }
}
