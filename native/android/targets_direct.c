// Render target layer for the gl4es backend.
//
// targets.c exists because ES 2.0 has no fixed-function pipeline: the shim
// draws into an offscreen buffer whose texture the resolve pass stretches onto
// the drawable, which is also where the software brightness ramp is applied.
// gl4es owns that pipeline itself and draws straight into the window, so the
// four entry points the renderer routes here through qglDrawBuffer, qglViewport,
// qglScissor and qglReadPixels only have to pass straight through. The render
// scale and the gamma ramp are reported as inactive by configure() staying out
// of the picture, and quality_engine.c keeps its geometry knobs.
//
// Keeping the same four names means the generated renderer bindings do not
// depend on which backend is selected.
#include "tr_local.h"
#include "host.h"
#include "targets.h"

void Targets_Init(void) {}

void Targets_Shutdown(void) {}

void Targets_DrawBuffer(GLenum buffer) {
    // A single-buffered ES 2.0 window has no front/back selection to make.
    (void)buffer;
}

void Targets_Viewport(GLint x, GLint y, GLsizei width, GLsizei height) {
    glViewport(x, y, width, height);
}

void Targets_Scissor(GLint x, GLint y, GLsizei width, GLsizei height) {
    glScissor(x, y, width, height);
}

void Targets_Present(void) {
    // SDL_GL_SwapWindow in GLimp_EndFrame is the whole presentation.
}

void Targets_ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height,
                        GLenum format, GLenum type, void *pixels) {
    // gl4es converts the desktop RGB readback to the RGBA the driver offers,
    // which is the job AliceGL_ReadPixels does for the shim.
    glReadPixels(x, y, width, height, format, type, pixels);
}
