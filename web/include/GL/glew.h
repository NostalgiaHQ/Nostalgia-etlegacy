/**
 * @file web/include/GL/glew.h
 * @brief Takes GLEW's place in the browser build. The classic renderer draws with desktop OpenGL's fixed functions,
 * which WebGL does not have: web/gl_fixed.c supplies the ones it uses, under the names below.
 */

#ifndef WEB_GLEW_H
#define WEB_GLEW_H

#include <GL/gl.h>
#include <GL/glext.h>

#define GLEW_OK 0
#define GLEW_ERROR_NO_GLX_DISPLAY 4
#define GLEW_VERSION 1

#define GLEW_ARB_multitexture 1
#define GLEW_EXT_texture_env_add 1
#define GLEW_ARB_texture_non_power_of_two 1
#define GLEW_ARB_framebuffer_object 1
#define GLEW_EXT_framebuffer_multisample 1
#define GLEW_ARB_fragment_program 1
#define GLEW_ARB_texture_compression 0
#define GLEW_EXT_texture_compression_s3tc 0
#define GLEW_S3_s3tc 0
#define GLEW_EXT_texture_filter_anisotropic WebGL_HasAnisotropy()

extern GLboolean glewExperimental;
GLenum glewInit(void);
const GLubyte *glewGetString(GLenum name);
const GLubyte *glewGetErrorString(GLenum error);
GLboolean WebGL_HasAnisotropy(void);

void FF_MatrixMode(GLenum mode);
void FF_LoadIdentity(void);
void FF_LoadMatrixf(const GLfloat *m);
void FF_PushMatrix(void);
void FF_PopMatrix(void);
void FF_Ortho(double l, double r, double b, double t, double n, double f);
void FF_Translatef(GLfloat x, GLfloat y, GLfloat z);
void FF_Enable(GLenum cap);
void FF_Disable(GLenum cap);
void FF_ActiveTexture(GLenum unit);
void FF_ClientActiveTexture(GLenum unit);
void FF_TexEnvf(GLenum target, GLenum name, GLfloat value);
void FF_AlphaFunc(GLenum func, GLfloat ref);
void FF_ClipPlane(GLenum plane, const double *equation);
void FF_Fogi(GLenum name, GLint value);
void FF_Fogf(GLenum name, GLfloat value);
void FF_Fogfv(GLenum name, const GLfloat *value);
void FF_EnableClientState(GLenum array);
void FF_DisableClientState(GLenum array);
void FF_VertexPointer(GLint size, GLenum type, GLsizei stride, const void *pointer);
void FF_ColorPointer(GLint size, GLenum type, GLsizei stride, const void *pointer);
void FF_TexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *pointer);
void FF_LockArrays(GLint first, GLsizei count);
void FF_UnlockArrays(void);
void FF_DrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices);
void FF_Begin(GLenum mode);
void FF_End(void);
void FF_Vertex3f(GLfloat x, GLfloat y, GLfloat z);
void FF_TexCoord2f(GLfloat s, GLfloat t);
void FF_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
void FF_TexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height, GLint border,
                   GLenum format, GLenum type, const void *pixels);
void FF_CopyTexImage2D(GLenum target, GLint level, GLenum internalFormat, GLint x, GLint y, GLsizei width,
                       GLsizei height, GLint border);
void FF_TexParameterf(GLenum target, GLenum name, GLfloat value);
void FF_GetIntegerv(GLenum name, GLint *value);
void FF_ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels);

/* Shader objects as they were before OpenGL 2: the renderer's brightness and copying programs. */
void FF_ShaderSource(GLuint shader, GLsizei count, const char **text, const GLint *length);
void FF_GetObjectParameteriv(GLuint object, GLenum name, GLint *value);
void FF_GetInfoLog(GLuint object, GLsizei max, GLsizei *length, char *log);
void FF_DeleteObject(GLuint object);
void FF_UseProgramObject(GLuint program);
void FF_RenderbufferStorage(GLenum target, GLsizei samples, GLenum format, GLsizei width, GLsizei height);

#ifndef WEB_GL_FIXED_C

#define glMatrixMode              FF_MatrixMode
#define glLoadIdentity            FF_LoadIdentity
#define glLoadMatrixf             FF_LoadMatrixf
#define glPushMatrix              FF_PushMatrix
#define glPopMatrix               FF_PopMatrix
#define glOrtho                   FF_Ortho
#define glTranslatef              FF_Translatef
#define glEnable                  FF_Enable
#define glDisable                 FF_Disable
#define glActiveTextureARB        FF_ActiveTexture
#define glClientActiveTextureARB  FF_ClientActiveTexture
#define glTexEnvf                 FF_TexEnvf
#define glAlphaFunc               FF_AlphaFunc
#define glClipPlane               FF_ClipPlane
#define glFogi                    FF_Fogi
#define glFogf                    FF_Fogf
#define glFogfv                   FF_Fogfv
#define glEnableClientState       FF_EnableClientState
#define glDisableClientState      FF_DisableClientState
#define glVertexPointer           FF_VertexPointer
#define glColorPointer            FF_ColorPointer
#define glTexCoordPointer         FF_TexCoordPointer
#define glLockArraysEXT           FF_LockArrays
#define glUnlockArraysEXT         FF_UnlockArrays
#define glDrawElements            FF_DrawElements
#define glBegin                   FF_Begin
#define glEnd                     FF_End
#define glVertex2f(x, y)          FF_Vertex3f(x, y, 0.f)
#define glVertex3f                FF_Vertex3f
#define glVertex3fv(v)            FF_Vertex3f((v)[0], (v)[1], (v)[2])
#define glTexCoord2f              FF_TexCoord2f
#define glTexCoord2fv(v)          FF_TexCoord2f((v)[0], (v)[1])
#define glColor3f(r, g, b)        FF_Color4f(r, g, b, 1.f)
#define glColor3fv(v)             FF_Color4f((v)[0], (v)[1], (v)[2], 1.f)
#define glColor4f                 FF_Color4f
#define glColor4fv(v)             FF_Color4f((v)[0], (v)[1], (v)[2], (v)[3])
#define glTexImage2D              FF_TexImage2D
#define glCopyTexImage2D          FF_CopyTexImage2D
#define glTexParameterf           FF_TexParameterf
#define glTexParameteri(t, n, v)  FF_TexParameterf(t, n, (GLfloat)(v))
#define glGetIntegerv             FF_GetIntegerv
#define glReadPixels              FF_ReadPixels
#define glDepthRange(n, f)        glDepthRangef((GLfloat)(n), (GLfloat)(f))
#define glClearDepth(d)           glClearDepthf((GLfloat)(d))

/* WebGL has none of these and nothing in the game's picture depends on them. */
#define glShadeModel(mode)            ((void)0)
#define glPolygonMode(face, mode)     ((void)0)
#define glPointSize(size)             ((void)0)
#define glDrawBuffer(buffer)          ((void)0)
#define glCallList(list)              ((void)0)
#define glTexParameterfv(t, n, v)     ((void)(v))
/* The browser shows a frame when the page's callback returns, so waiting for the graphics chip only costs time. */
#define glFinish()                    ((void)0)

/* Drawing into a texture is part of WebGL 2, without the ending. */
#define glBindFramebufferEXT                glBindFramebuffer
#define glBindRenderbufferEXT               glBindRenderbuffer
#define glGenFramebuffersEXT                glGenFramebuffers
#define glGenRenderbuffersEXT               glGenRenderbuffers
#define glDeleteFramebuffersEXT             glDeleteFramebuffers
#define glDeleteRenderbuffersEXT            glDeleteRenderbuffers
#define glFramebufferRenderbufferEXT        glFramebufferRenderbuffer
#define glRenderbufferStorageMultisampleEXT FF_RenderbufferStorage
#define glRenderbufferStorageEXT(target, format, width, height) FF_RenderbufferStorage(target, 0, format, width, height)
#define glCheckFramebufferStatusEXT         glCheckFramebufferStatus

#define glCreateShaderObjectARB      glCreateShader
#define glCreateProgramObjectARB     glCreateProgram
#define glShaderSourceARB            FF_ShaderSource
#define glCompileShaderARB           glCompileShader
#define glGetObjectParameterivARB    FF_GetObjectParameteriv
#define glGetInfoLogARB              FF_GetInfoLog
#define glAttachObjectARB            glAttachShader
#define glDetachObjectARB            glDetachShader
#define glDeleteObjectARB            FF_DeleteObject
#define glLinkProgramARB             glLinkProgram
#define glUseProgramObjectARB        FF_UseProgramObject

#endif /* WEB_GL_FIXED_C */

#endif /* WEB_GLEW_H */
