#pragma once
// Desktop OpenGL 1.x entry points the recovered renderer references, for the
// gl4es backend.
//
// The shim in gl.c declares these itself because it implements them. gl4es
// implements them too, but the port still compiles against the OpenGL ES 2.0
// header SDL provides, and ES 2.0 has none of the fixed-function API at all, so
// the declarations have to come from somewhere. They are copied from gl4es'
// own include/GL/gl.h with the desktop-only typedefs folded in: GLclampd and
// GLdouble are plain double, GLclampf is float, GLvoid is void. Every other
// type (GLenum, GLint, GLuint, GLsizei, GLfloat, GLubyte, GLboolean) is the
// same typedef in both headers, so the prototypes match gl4es exactly and only
// one set of them is visible in a translation unit.
//
// Only the names the renderer actually references are here, which keeps the
// list short enough to check: tests/test_android.py recomputes it from the
// pinned reconstruction, so a call the renderer starts making cannot quietly
// leave the gl4es build with "use of undeclared identifier".

extern void glActiveTextureARB(GLenum texture);
extern void glAlphaFunc(GLenum func, float ref);
extern void glArrayElement(GLint i);
extern void glBegin(GLenum mode);
extern void glCallList(GLuint list);
extern void glClearDepth(double depth);
extern void glClientActiveTextureARB(GLenum texture);
extern void glClipPlane(GLenum plane, const double *equation);
extern void glColor3f(GLfloat red, GLfloat green, GLfloat blue);
extern void glColor3fv(const GLfloat *v);
extern void glColor4f(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
extern void glColor4ubv(const GLubyte *v);
extern void glColorPointer(GLint size, GLenum type, GLsizei stride, const void *ptr);
extern void glDepthRange(double near_val, double far_val);
extern void glDisableClientState(GLenum cap);
extern void glEnableClientState(GLenum cap);
extern void glEnd(void);
extern void glFogf(GLenum pname, GLfloat param);
extern void glFogfv(GLenum pname, const GLfloat *params);
extern void glLineStipple(GLint factor, GLushort pattern);
extern void glLoadIdentity(void);
extern void glLoadMatrixf(const GLfloat *m);
extern void glMatrixMode(GLenum mode);
extern void glMultiTexCoord2fARB(GLenum target, GLfloat s, GLfloat t);
extern void glOrtho(double left, double right, double bottom, double top, double near_val, double far_val);
extern void glPolygonMode(GLenum face, GLenum mode);
extern void glPopMatrix(void);
extern void glPushMatrix(void);
extern void glShadeModel(GLenum mode);
extern void glTexCoord2f(GLfloat s, GLfloat t);
extern void glTexCoord2fv(const GLfloat *v);
extern void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *ptr);
extern void glTexEnvf(GLenum target, GLenum pname, GLfloat param);
extern void glTranslatef(GLfloat x, GLfloat y, GLfloat z);
extern void glVertex2f(GLfloat x, GLfloat y);
extern void glVertex2i(GLint x, GLint y);
extern void glVertex3f(GLfloat x, GLfloat y, GLfloat z);
extern void glVertex3fv(const GLfloat *v);
extern void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void *ptr);
