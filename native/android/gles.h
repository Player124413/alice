#pragma once
// OpenGL ES 2.0 view of the fixed-function subset the recovered renderer
// uses. The renderer was written against desktop OpenGL 1.1 with the ARB
// multitexture and texture_env_combine extensions. GLES 2.0 keeps the
// hardware state calls (blending, depth, stencil, culling, texture objects)
// and drops everything that needs a matrix stack, lighting pipeline or
// immediate mode. Those live in gl.c, which feeds one vertex stream to a
// single shader pair and reproduces the stage operations the renderer asks
// for.
//
// Vendors implement the surviving calls directly, so the shim never touches
// geometry the driver can already handle. That keeps the per-vertex cost on
// mobile GPUs close to a hand-written ES 2.0 renderer while the recovered
// backend and both game modules stay unmodified.

#include <SDL3/SDL_opengles2.h>
#include <stdbool.h>

// Constants the renderer reads that ES 2.0 does not name. Guard every one:
// some drivers ship headers that already define a few of them.
#ifndef GL_POINT
#define GL_POINT 0x1B00
#endif
#ifndef GL_LINE
#define GL_LINE 0x1B01
#endif
#ifndef GL_FILL
#define GL_FILL 0x1B02
#endif
#ifndef GL_FRONT_LEFT
#define GL_FRONT_LEFT 0x0400
#endif
#ifndef GL_FRONT_RIGHT
#define GL_FRONT_RIGHT 0x0401
#endif
#ifndef GL_BACK_LEFT
#define GL_BACK_LEFT 0x0402
#endif
#ifndef GL_BACK_RIGHT
#define GL_BACK_RIGHT 0x0403
#endif
#ifndef GL_QUADS
#define GL_QUADS 0x0007
#endif
#ifndef GL_POLYGON
#define GL_POLYGON 0x0009
#endif
#ifndef GL_LINE_STIPPLE
#define GL_LINE_STIPPLE 0x0B24
#endif
#ifndef GL_POLYGON_STIPPLE
#define GL_POLYGON_STIPPLE 0x0B42
#endif
#ifndef GL_ALPHA_TEST
#define GL_ALPHA_TEST 0x0BC0
#endif
#ifndef GL_CLIP_PLANE0
#define GL_CLIP_PLANE0 0x3000
#endif
#ifndef GL_FOG
#define GL_FOG 0x0B60
#endif
#ifndef GL_FOG_MODE
#define GL_FOG_MODE 0x0B65
#endif
#ifndef GL_FOG_COLOR
#define GL_FOG_COLOR 0x0B66
#endif
#ifndef GL_FOG_START
#define GL_FOG_START 0x0B63
#endif
#ifndef GL_FOG_END
#define GL_FOG_END 0x0B64
#endif
#ifndef GL_SMOOTH
#define GL_SMOOTH 0x1D01
#endif
#ifndef GL_FLAT
#define GL_FLAT 0x1D00
#endif
#ifndef GL_MODELVIEW
#define GL_MODELVIEW 0x1700
#endif
#ifndef GL_PROJECTION
#define GL_PROJECTION 0x1701
#endif
#ifndef GL_TEXTURE_ENV
#define GL_TEXTURE_ENV 0x2300
#endif
#ifndef GL_TEXTURE_ENV_MODE
#define GL_TEXTURE_ENV_MODE 0x2200
#endif
#ifndef GL_MODULATE
#define GL_MODULATE 0x2100
#endif
#ifndef GL_REPLACE
#define GL_REPLACE 0x1E01
#endif
#ifndef GL_DECAL
#define GL_DECAL 0x2101
#endif
#ifndef GL_ADD
#define GL_ADD 0x0104
#endif
#ifndef GL_COMBINE_ARB
#define GL_COMBINE_ARB 0x8570
#endif
#ifndef GL_COMBINE4_NV
#define GL_COMBINE4_NV 0x8503
#endif
#ifndef GL_COMBINE_RGB_ARB
#define GL_COMBINE_RGB_ARB 0x8571
#endif
#ifndef GL_COMBINE_ALPHA_ARB
#define GL_COMBINE_ALPHA_ARB 0x8572
#endif
#ifndef GL_INTERPOLATE_ARB
#define GL_INTERPOLATE_ARB 0x8575
#endif
#ifndef GL_PRIMARY_COLOR_ARB
#define GL_PRIMARY_COLOR_ARB 0x8577
#endif
#ifndef GL_PREVIOUS_ARB
#define GL_PREVIOUS_ARB 0x8578
#endif
#ifndef GL_SOURCE0_RGB_ARB
#define GL_SOURCE0_RGB_ARB 0x8580
#endif
#ifndef GL_SOURCE1_RGB_ARB
#define GL_SOURCE1_RGB_ARB 0x8581
#endif
#ifndef GL_SOURCE2_RGB_ARB
#define GL_SOURCE2_RGB_ARB 0x8582
#endif
#ifndef GL_SOURCE3_RGB_NV
#define GL_SOURCE3_RGB_NV 0x8583
#endif
#ifndef GL_OPERAND0_RGB_ARB
#define GL_OPERAND0_RGB_ARB 0x8590
#endif
#ifndef GL_OPERAND1_RGB_ARB
#define GL_OPERAND1_RGB_ARB 0x8591
#endif
#ifndef GL_OPERAND2_RGB_ARB
#define GL_OPERAND2_RGB_ARB 0x8592
#endif
#ifndef GL_OPERAND3_RGB_NV
#define GL_OPERAND3_RGB_NV 0x8593
#endif
#ifndef GL_TEXTURE0_ARB
#define GL_TEXTURE0_ARB 0x84C0
#endif
#ifndef GL_TEXTURE1_ARB
#define GL_TEXTURE1_ARB 0x84C1
#endif
#ifndef GL_MAX_ACTIVE_TEXTURES_ARB
#define GL_MAX_ACTIVE_TEXTURES_ARB 0x84E2
#endif
#ifndef GL_MAX_TEXTURE_UNITS
#define GL_MAX_TEXTURE_UNITS 0x84E2
#endif
#ifndef GL_VERTEX_ARRAY
#define GL_VERTEX_ARRAY 0x8074
#endif
#ifndef GL_COLOR_ARRAY
#define GL_COLOR_ARRAY 0x8076
#endif
#ifndef GL_TEXTURE_COORD_ARRAY
#define GL_TEXTURE_COORD_ARRAY 0x8078
#endif
#ifndef GL_S
#define GL_S 0x2000
#endif
#ifndef GL_T
#define GL_T 0x2001
#endif
#ifndef GL_CLAMP
#define GL_CLAMP 0x2900
#endif
#ifndef GL_RGB5
#define GL_RGB5 0x8050
#endif
#ifndef GL_RGB8
#define GL_RGB8 0x8051
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_RGB4_S3TC
#define GL_RGB4_S3TC 0x83A1
#endif
#ifndef GL_TEXTURE_BORDER_COLOR
#define GL_TEXTURE_BORDER_COLOR 0x1004
#endif
#ifndef GL_STACK_OVERFLOW
#define GL_STACK_OVERFLOW 0x0503
#endif
#ifndef GL_STACK_UNDERFLOW
#define GL_STACK_UNDERFLOW 0x0504
#endif
#ifndef GL_STENCIL_INDEX
#define GL_STENCIL_INDEX 0x1901
#endif
#ifndef GL_INDEX_TYPE
#define GL_INDEX_TYPE GL_UNSIGNED_INT
#endif

// Two backends implement the fixed-function GL the renderer was written
// against. The default is the port's own shim in gl.c: a few hundred lines
// that map the calls the renderer uses onto ES 2.0. The alternative is gl4es
// (native/cmake/Gl4es.cmake), which implements the whole of OpenGL 1.5 on top
// of the driver; ALICE_GL4ES switches every file below to it and leaves the
// redirects and the shim out of the build entirely.
#ifndef ALICE_GL4ES

// Redirect the calls ES 2.0 does not provide, or provides with different
// arguments, to the shim. Everything else (glBlendFunc, glDepthFunc,
// glCullFace, glColorMask, glStencilOp, glTexParameterf, glPolygonOffset,
// glFinish, glFlush, glGetString, glGetIntegerv) goes straight to the driver.
//
// Note that the redirected names below take GL names the shim generated and
// keep an eye on texture stages: a file that owns real driver names has to
// #undef them and talk to the driver (targets.c does, for the present pass).
#define glClearDepth AliceGL_ClearDepth
#define glDepthRange AliceGL_DepthRange
#define glEnable AliceGL_Enable
#define glDisable AliceGL_Disable
#define glActiveTexture AliceGL_ActiveTexture
#define glTexImage2D AliceGL_TexImage2D
#define glReadPixels AliceGL_ReadPixels
#define glDrawElements AliceGL_DrawElements
#define glDeleteTextures AliceGL_DeleteTextures
#define glBindTexture AliceGL_BindTexture
#define glTexEnvf AliceGL_TexEnv
#define glTexEnvi AliceGL_TexEnv
#define glTexEnvfv AliceGL_TexEnv
#define glTexEnviv AliceGL_TexEnv

typedef void (APIENTRY *alice_gl_proc)(void);

void AliceGL_Init(void);
void AliceGL_Shutdown(void);
void AliceGL_PresentTexture(GLuint texture, int width, int height);
bool AliceGL_Ready(void);

// Draw calls and vertices the renderer has submitted so far, and one drain of
// the driver's error state, for the frame diagnostics in video.c.
void AliceGL_Stats(unsigned long long *draws, unsigned long long *vertices);
GLenum AliceGL_LastError(void);

// Hand the driver back the textures and active unit the shim last bound, for
// platform passes that reach the driver directly (targets.c).
void AliceGL_RestoreTexture(void);

// Restore the shim's program, buffers and attribute layout after another
// pass (the present shader) has used the context.
void AliceGL_RestoreState(void);

// Multitexture entry points handed to the renderer through the qgl pointers.
void APIENTRY AliceGL_ActiveTexture(GLenum texture);
void APIENTRY AliceGL_ClientActiveTexture(GLenum texture);
void APIENTRY AliceGL_MultiTexCoord2f(GLenum texture, GLfloat s, GLfloat t);

void APIENTRY AliceGL_ClearDepth(double depth);
void APIENTRY AliceGL_DepthRange(double near_value, double far_value);
void APIENTRY AliceGL_Enable(GLenum cap);
void APIENTRY AliceGL_Disable(GLenum cap);
void APIENTRY AliceGL_TexEnv(GLenum target, GLenum name, GLfloat value);
void APIENTRY AliceGL_BindTexture(GLenum target, GLuint texture);
void APIENTRY AliceGL_DeleteTextures(GLsizei count, const GLuint *textures);
void APIENTRY AliceGL_TexImage2D(GLenum target, GLint level, GLint internal,
                                 GLsizei width, GLsizei height, GLint border,
                                 GLenum format, GLenum type, const GLvoid *pixels);
void APIENTRY AliceGL_ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height,
                                 GLenum format, GLenum type, GLvoid *pixels);
void APIENTRY AliceGL_DrawElements(GLenum mode, GLsizei count, GLenum type,
                                   const GLvoid *indexes);

// Geometry and transform calls. These are absent from ES 2.0 entirely, so
// their desktop names and signatures stay untouched.
void APIENTRY glBegin(GLenum mode);
void APIENTRY glEnd(void);
void APIENTRY glVertex2f(GLfloat x, GLfloat y);
void APIENTRY glVertex2i(GLint x, GLint y);
void APIENTRY glVertex3f(GLfloat x, GLfloat y, GLfloat z);
void APIENTRY glVertex3fv(const GLfloat *v);
void APIENTRY glColor3f(GLfloat r, GLfloat g, GLfloat b);
void APIENTRY glColor3fv(const GLfloat *v);
void APIENTRY glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
void APIENTRY glColor4ubv(const GLubyte *v);
void APIENTRY glTexCoord2f(GLfloat s, GLfloat t);
void APIENTRY glTexCoord2fv(const GLfloat *v);
void APIENTRY glArrayElement(GLint i);
void APIENTRY glMatrixMode(GLenum mode);
void APIENTRY glLoadIdentity(void);
void APIENTRY glLoadMatrixf(const GLfloat *m);
void APIENTRY glPushMatrix(void);
void APIENTRY glPopMatrix(void);
void APIENTRY glTranslatef(GLfloat x, GLfloat y, GLfloat z);
void APIENTRY glOrtho(double left, double right, double bottom,
                      double top, double near_value, double far_value);
void APIENTRY glClipPlane(GLenum plane, const double *equation);
void APIENTRY glAlphaFunc(GLenum func, GLclampf ref);
void APIENTRY glFogf(GLenum name, GLfloat value);
void APIENTRY glFogfv(GLenum name, const GLfloat *value);
void APIENTRY glShadeModel(GLenum mode);
void APIENTRY glLineStipple(GLint factor, GLushort pattern);
void APIENTRY glPolygonMode(GLenum face, GLenum mode);
void APIENTRY glCallList(GLuint list);
void APIENTRY glEnableClientState(GLenum array);
void APIENTRY glDisableClientState(GLenum array);
void APIENTRY glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer);
void APIENTRY glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer);
void APIENTRY glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer);

#else  // ALICE_GL4ES

#include "gl4es_api.h"

#endif  // ALICE_GL4ES
