// Android render target: one EGL window with an OpenGL ES 2.0 context, plus
// the host-side swap and lifecycle bookkeeping. Resolution changes come from
// the launcher's render scale and from surface size changes (rotation, split
// screen, display cutouts), never from a window manager request, so the
// desktop mode selector is inert here.
#include "tr_local.h"
#include "host.h"
#include "window_gamma.h"
#include "targets.h"
#include "aspect.h"
#include "gles.h"
#include "quality.h"

#ifdef ALICE_GL4ES
// gl4es drives the driver itself and needs two things this file already owns:
// the ES 2.0 entry points (SDL has them, so no dlopen and no namespace trouble)
// and the drawable size. Both are handed over before the first GL call.
#include <gl4esinit.h>

static void gl4es_drawable_size(int *width, int *height) {
    *width = glConfig.vidWidth;
    *height = glConfig.vidHeight;
}
#endif

SDL_Window *window;
static SDL_GLContext context;
static int swap_interval = -2;

static void dimensions(void) {
    int width = 0, height = 0;
    if (!SDL_GetWindowSizeInPixels(window, &width, &height) || width < 1 || height < 1)
        Sys_Error("Cannot read drawable size: %s", SDL_GetError());
    glConfig.vidWidth = width;
    glConfig.vidHeight = height;
    glConfig.windowAspect = (float)width / height;
    glConfig.wideScreen = width > AliceUIWidth(width, height);
    // Android apps own the whole window. Keep the archived flag truthful so
    // the retail video page shows the current state.
    glConfig.isFullscreen = qtrue;
}

qboolean GLimp_ChangeMode(int mode) {
    (void)mode;
    if (!window) return qfalse;
    dimensions();
    return qtrue;
}

qboolean GLimp_ChangeFullscreen(qboolean fullscreen) {
    (void)fullscreen;
    if (!window) return qfalse;
    dimensions();
    return qtrue;
}

static void show_window(void) {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!SDL_GL_SwapWindow(window) || !SDL_ShowWindow(window))
        Sys_Error("Showing SDL window: %s", SDL_GetError());
}

static void set_swap_interval(int interval) {
    if (interval == swap_interval) return;
    // Adaptive vsync is not a thing in EGL; an unsynced swap is the closest
    // behaviour and still lets the frame limiter below hold 60 Hz.
    if (!SDL_GL_SetSwapInterval(interval > 0 ? 1 : 0)) {
        Com_Printf("Cannot set swap interval: %s\n", SDL_GetError());
        return;
    }
    swap_interval = interval;
}

void GLimp_Init(void) {
    // ES 2.0 is the floor: every Android device the port supports reports it,
    // and the shim in gl.c needs nothing newer.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    int index = DisplayModes();
    resolution_t mode = g_ValidResolutions[index];
    (void)mode;
    // These two lines bound the part of startup that runs before the engine has
    // anything to say: a crash with no console output at all is either the
    // window or the context, and the log now shows which.
    Com_Printf("Creating the window\n");
    window = SDL_CreateWindow("American McGee's Alice", 1280, 720,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN | SDL_WINDOW_FULLSCREEN);
    if (!window) Sys_Error("Creating SDL window: %s", SDL_GetError());
    Com_Printf("Creating the OpenGL ES context\n");
    context = SDL_GL_CreateContext(window);
    if (!context) Sys_Error("Creating OpenGL ES context: %s", SDL_GetError());
    Com_Printf("Context ready\n");
#ifdef ALICE_GL4ES
    // gl4es is linked without its constructor and without its own loader: it
    // has to be told where the ES 2.0 entry points are and how big the drawable
    // is before the first GL call, which is the clear in show_window below.
    dimensions();
    Com_Printf("Initialising gl4es on %dx%d\n", glConfig.vidWidth, glConfig.vidHeight);
    set_getprocaddress((void *(APIENTRY_GL4ES *)(const char *))SDL_GL_GetProcAddress);
    set_getmainfbsize(gl4es_drawable_size);
    initialize_gl4es();
    Com_Printf("gl4es ready: %s\n",
               (const char *)glGetString(GL_VERSION));
#endif
    show_window();
    Cvar_Set("r_fullscreen", "1");
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    InitFiltering(SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic"));
    swap_interval = -2;
    set_swap_interval(r_swapInterval->integer);
    dimensions();

    glConfig.driverType = GLDRV_ICD;
    glConfig.hardwareType = GLHW_GENERIC;
    glConfig.colorBits = 24;
    glConfig.depthBits = 16;
    glConfig.stencilBits = 8;
#define GL_STRING(member, what) Q_strncpyz(glConfig.member, (const char *)glGetString(what), sizeof(glConfig.member))
    GL_STRING(renderer_string, GL_RENDERER);
    GL_STRING(version_string, GL_VERSION);
    GL_STRING(vendor_string, GL_VENDOR);
    GL_STRING(extensions_string, GL_EXTENSIONS);
#undef GL_STRING

    // Multitexture is the renderer's own path either way; only the entry
    // points behind the qgl pointers differ per backend.
    glConfig.maxActiveTextures = 1;
#ifdef ALICE_GL4ES
    GLint units = 1;
    glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
    if (units > 2) units = 2;
    if (r_allowExtensions->integer && r_ext_multitexture->integer && units > 1) {
        qglActiveTextureARB = glActiveTextureARB;
        qglClientActiveTextureARB = glClientActiveTextureARB;
        qglMultiTexCoord2fARB = glMultiTexCoord2fARB;
        glConfig.maxActiveTextures = (int)units;
    }
    Com_Printf("Renderer backend: gl4es on top of ES 2.0, %d texture unit(s)\n",
               (int)units);
#else
    if (r_allowExtensions->integer && r_ext_multitexture->integer) {
        qglActiveTextureARB = AliceGL_ActiveTexture;
        qglClientActiveTextureARB = AliceGL_ClientActiveTexture;
        qglMultiTexCoord2fARB = AliceGL_MultiTexCoord2f;
        glConfig.maxActiveTextures = 2;
    }
#endif
    glConfig.textureEnvAddAvailable = r_ext_texture_env_add->integer != 0;
    qglTextureEnvCombineExists = qglActiveTextureARB && r_ext_texture_env_combine->integer;

#ifndef ALICE_GL4ES
    AliceGL_Init();
#endif
    Targets_Init();
    // There is no hardware gamma table on a phone, but the engine asks the
    // window layer for the ramp - and gamma-corrects captures - only when
    // this flag is set. targets.c applies the same 256-entry table in its
    // present pass, so report software gamma as available.
    WindowGamma_Init();
    glConfig.deviceSupportsGamma = qtrue;
    // The launcher's Copy log reads the engine console, not stdout, so the
    // one line that identifies the driver has to go there.
    Com_Printf("NATIVE GL %s | %s | %dx%d\n", glConfig.renderer_string,
               glConfig.version_string, glConfig.vidWidth, glConfig.vidHeight);
}

// Device-side presentation probe. A phone reports "black screen" and nothing
// else, so once per frame the port counts what the renderer submitted, drains
// the driver error state into the log, and paints a marker with the plainest
// path there is (a scissored clear on the default framebuffer). A magenta
// corner proves the window, the context and the swap reach the display, and a
// blue field means the renderer submitted no draw calls at all.
static struct {
    unsigned frames;
    bool warned;
    unsigned last_error;
} probe;

static unsigned probe_gl_error(void) {
#ifdef ALICE_GL4ES
    return (unsigned)glGetError();
#else
    return (unsigned)AliceGL_LastError();
#endif
}

static void frame_probe(void) {
#ifdef ALICE_GL4ES
    // gl4es owns the drawing path, so the shim has no counters to report and
    // the blue "nothing submitted" fill would always fire. The magenta marker
    // still proves the window, the context and the swap reach the display.
    unsigned long long draws = 1, vertices = 0;
#else
    unsigned long long draws = 0, vertices = 0;
    AliceGL_Stats(&draws, &vertices);
#endif
    ++probe.frames;
    if (probe.frames == 1 || probe.frames % 120 == 0) probe.last_error = probe_gl_error();
    if (probe.frames == 1)
        Com_Printf("Frame loop running on %dx%d, GL error 0x%04x\n", glConfig.vidWidth,
                   glConfig.vidHeight, probe.last_error);
    if (probe.frames % 120 == 0)
        Com_Printf("Frame %u: %u draws, %u vertices, GL error 0x%04x\n", probe.frames,
                   (unsigned)draws, (unsigned)vertices, probe.last_error);
    if (!draws && !probe.warned) {
        probe.warned = true;
        Com_Printf("The renderer has not submitted a draw call\n");
    }
    if (probe.frames > 300) return;
    // The engine owns the scissor box, the clear colour and the framebuffer
    // binding, so put all three back before it draws again.
    GLboolean scissored = glIsEnabled(GL_SCISSOR_TEST);
    GLint box[4] = {0, 0, 0, 0};
    GLfloat clear[4] = {0, 0, 0, 1};
    glGetIntegerv(GL_SCISSOR_BOX, box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    if (!draws) {
        glClearColor(0.05f, 0.15f, 0.55f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 96, 96);
    glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(box[0], box[1], box[2], box[3]);
    if (!scissored) glDisable(GL_SCISSOR_TEST);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
}

// One line for the overlay: the counters, the resolve pass state and the size
// the engine is drawing into. Static buffer because the overlay asks once per
// frame and this runs on the render thread.
const char *AliceAndroidRenderStats(void) {
    static char text[160];
#ifdef ALICE_GL4ES
    unsigned long long draws = 0, vertices = 0;
#else
    unsigned long long draws = 0, vertices = 0;
    AliceGL_Stats(&draws, &vertices);
#endif
    // Nothing here may call into the driver: this runs on the overlay's thread
    // and neither gl4es nor the shim is thread safe. The error code is the one
    // the render thread drained on its last sample.
    SDL_snprintf(text, sizeof(text),
                 "draw %u  vert %u  frames %u  gl 0x%04x  %dx%d  %s",
                 (unsigned)draws, (unsigned)vertices, probe.frames, probe.last_error,
                 glConfig.vidWidth, glConfig.vidHeight,
#ifdef ALICE_GL4ES
                 "gl4es"
#else
                 "shim"
#endif
    );
    return text;
}

void GLimp_EndFrame(void) {
    AliceQualityFrame(SDL_GetTicksNS());
    Targets_Present();
    WindowGamma_Present();
    CaptureFrame();
    frame_probe();
    if (r_swapInterval->modified) {
        set_swap_interval(r_swapInterval->integer);
        r_swapInterval->modified = qfalse;
    }
    if (!SDL_GL_SwapWindow(window)) Sys_Error("Swap: %s", SDL_GetError());
}

void GLimp_Shutdown(void) {
    WindowGamma_Shutdown();
    Targets_Shutdown();
#ifndef ALICE_GL4ES
    AliceGL_Shutdown();
#endif
    qglActiveTextureARB = NULL;
    qglClientActiveTextureARB = NULL;
    qglMultiTexCoord2fARB = NULL;
    if (context) SDL_GL_DestroyContext(context);
    if (window) SDL_DestroyWindow(window);
    context = NULL;
    window = NULL;
    memset(&glConfig, 0, sizeof(glConfig));
}
