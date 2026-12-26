#pragma once
#if defined(__ANDROID__)
// OpenGL ES 2.0 through the fixed-function shim in native/android/gl.c.
#include "gles.h"
#else
#include <SDL3/SDL_opengl.h>
#ifdef __EMSCRIPTEN__
#include "web_gl.h"
#endif
#endif

// Keep gameplay, UI, captures and the input cursor in drawable coordinates.
// Only the OpenGL backend knows when the scene is rendered at a larger size.
void Targets_Init(void);
void Targets_Shutdown(void);
void Targets_Present(void);
void Targets_DrawBuffer(GLenum buffer);
void Targets_Viewport(GLint x, GLint y, GLsizei width, GLsizei height);
void Targets_Scissor(GLint x, GLint y, GLsizei width, GLsizei height);
void Targets_ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height,
                        GLenum format, GLenum type, void *pixels);
