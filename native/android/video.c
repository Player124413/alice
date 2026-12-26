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
    // The surface is ours alone; keep the buffer we are about to draw into
    // when the system hands it back after a pause.
    SDL_SetHint(SDL_HINT_VIDEO_WINDOW_SHARE_PIXEL_FORMAT, "1");

    int index = DisplayModes();
    resolution_t mode = g_ValidResolutions[index];
    (void)mode;
    window = SDL_CreateWindow("American McGee's Alice", 1280, 720,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN | SDL_WINDOW_FULLSCREEN);
    if (!window) Sys_Error("Creating SDL window: %s", SDL_GetError());
    context = SDL_GL_CreateContext(window);
    if (!context) Sys_Error("Creating OpenGL ES context: %s", SDL_GetError());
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

    // Two units are emulated in one pass by the shim. The engine keeps its
    // own multitexture bookkeeping, including the texture_env combine state.
    glConfig.maxActiveTextures = 1;
    if (r_allowExtensions->integer && r_ext_multitexture->integer) {
        qglActiveTextureARB = AliceGL_ActiveTexture;
        qglClientActiveTextureARB = AliceGL_ClientActiveTexture;
        qglMultiTexCoord2fARB = AliceGL_MultiTexCoord2f;
        glConfig.maxActiveTextures = 2;
    }
    glConfig.textureEnvAddAvailable = r_ext_texture_env_add->integer != 0;
    qglTextureEnvCombineExists = qglActiveTextureARB && r_ext_texture_env_combine->integer;

    AliceGL_Init();
    Targets_Init();
    // There is no hardware gamma table on a phone, but the engine asks the
    // window layer for the ramp - and gamma-corrects captures - only when
    // this flag is set. targets.c applies the same 256-entry table in its
    // present pass, so report software gamma as available.
    WindowGamma_Init();
    glConfig.deviceSupportsGamma = qtrue;
    printf("NATIVE GL %s | %s | %dx%d\n", glConfig.renderer_string, glConfig.version_string,
           glConfig.vidWidth, glConfig.vidHeight);
}

void GLimp_EndFrame(void) {
    AliceQualityFrame(SDL_GetTicksNS());
    Targets_Present();
    WindowGamma_Present();
    CaptureFrame();
    if (r_swapInterval->modified) {
        set_swap_interval(r_swapInterval->integer);
        r_swapInterval->modified = qfalse;
    }
    if (!SDL_GL_SwapWindow(window)) Sys_Error("Swap: %s", SDL_GetError());
}

void GLimp_Shutdown(void) {
    WindowGamma_Shutdown();
    Targets_Shutdown();
    AliceGL_Shutdown();
    qglActiveTextureARB = NULL;
    qglClientActiveTextureARB = NULL;
    qglMultiTexCoord2fARB = NULL;
    if (context) SDL_GL_DestroyContext(context);
    if (window) SDL_DestroyWindow(window);
    context = NULL;
    window = NULL;
    memset(&glConfig, 0, sizeof(glConfig));
}
