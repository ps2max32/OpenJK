/* rp_gl.c: the OpenGL that rd-vanilla calls and the PS2 renderer (REN=ps2)
   does not need: nothing. rp_ja.cpp keeps what a draw needs (the arrays, the
   colour); the rest of the state is GL_State's bits, read from glState. */

#include <GL/gl.h>
#include <mx/frame.h>
#include <mx/gs.h>
#include <mx/hires.h>
#include <mx/mx.h>

/* the picture's width in the system's mode (rp_ja.cpp sets it; rp_world.c,
   rp_list.c read it) */
unsigned rp_full_w = 1920;

/* the last frame's picture as a TGA file (ps2_sys.cpp's PS2_SHOT): when it
   is the one shown, and a field more */
int rp_screenshot(const char *path) {
	unsigned f = mx_frame_number() - 1;
	while (mx_frame_done() < f)
		mx_sleep_us(2000);
	for (unsigned v = mx_gs.vsync; mx_gs.vsync - v < 6;)
		mx_sleep_us(2000);
	return mx_hires_save_tga(path);
}

void glAlphaFunc(GLenum func, GLclampf ref) { }
void glBegin(GLenum mode) { }
void glBindTexture(GLenum target, GLuint texture) { }
void glBlendFunc(GLenum sfactor, GLenum dfactor) { }
void glCallList(GLuint list) { }
void glClear(GLbitfield mask) { }
void glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha) { }
void glClearDepth(GLclampd depth) { }
void glClearStencil(GLint s) { }
void glClipPlane(GLenum plane, const GLdouble *equation) { }
void glColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha) { }
void glCopyTexImage2D(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei width, GLsizei height, GLint border) { }
void glCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height) { }
void glCullFace(GLenum mode) { }
void glDeleteLists(GLuint list, GLsizei range) { }
void glDeleteTextures(GLsizei n, const GLuint *textures) { }
void glDepthFunc(GLenum func) { }
void glDepthMask(GLboolean flag) { }
void glDepthRange(GLclampd near_val, GLclampd far_val) { }
void glDisable(GLenum cap) { }
void glDrawArrays(GLenum mode, GLint first, GLsizei count) { }
void glDrawBuffer(GLenum mode) { }
void glEnable(GLenum cap) { }
void glEnd(void) { }
void glEndList(void) { }
void glFinish(void) { }
void glFogf(GLenum pname, GLfloat param) { }
void glFogfv(GLenum pname, const GLfloat *params) { }
void glFogi(GLenum pname, GLint param) { }
GLuint glGenLists(GLsizei range) { return 1; }
GLenum glGetError(void) { return 0; }
void glGetIntegerv(GLenum pname, GLint *params) { *params = 0; }
GLboolean glIsEnabled(GLenum cap) { return 0; }
void glLineWidth(GLfloat width) { }
void glLoadIdentity(void) { }
void glLoadMatrixf(const GLfloat *m) { }
void glMatrixMode(GLenum mode) { }
void glNewList(GLuint list, GLenum mode) { }
void glOrtho(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble near_val, GLdouble far_val) { }
void glPolygonMode(GLenum face, GLenum mode) { }
void glPolygonOffset(GLfloat factor, GLfloat units) { }
void glPopMatrix(void) { }
void glPushMatrix(void) { }
void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, GLvoid *pixels) { }
void glScissor(GLint x, GLint y, GLsizei width, GLsizei height) { }
void glShadeModel(GLenum mode) { }
void glStencilFunc(GLenum func, GLint ref, GLuint mask) { }
void glStencilMask(GLuint mask) { }
void glStencilOp(GLenum fail, GLenum zfail, GLenum zpass) { }
void glTexCoord2f(GLfloat s, GLfloat t) { }
void glTexCoord2fv(const GLfloat *v) { }
void glTexEnvf(GLenum target, GLenum pname, GLfloat param) { }
void glTexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const GLvoid *pixels) { }
void glTexParameterf(GLenum target, GLenum pname, GLfloat param) { }
void glTexParameterfv(GLenum target, GLenum pname, const GLfloat *params) { }
void glTexParameteri(GLenum target, GLenum pname, GLint param) { }
void glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const GLvoid *pixels) { }
void glTranslatef(GLfloat x, GLfloat y, GLfloat z) { }
void glVertex2f(GLfloat x, GLfloat y) { }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z) { }
void glVertex3fv(const GLfloat *v) { }
void glViewport(GLint x, GLint y, GLsizei width, GLsizei height) { }
