#ifndef NX_GL_IOS_H
#define NX_GL_IOS_H
/* OpenGL ES 3.0 as Apple has it, and the extensions' entry points that
 * nx_gfx_gl.c asks for before using them: none of them is here. */
#include <OpenGLES/ES3/gl.h>
#include <OpenGLES/ES3/glext.h>
#include <stdint.h>
#include <stddef.h>

#ifndef GL_TIMESTAMP_EXT
#define GL_TIMESTAMP_EXT 0x8E28
#endif
#ifndef GL_QUERY_COUNTER_BITS_EXT
#define GL_QUERY_COUNTER_BITS_EXT 0x8864
#endif
static void (*const glFramebufferTexture2DMultisampleEXT)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei) = NULL;
static void (*const glRenderbufferStorageMultisampleEXT)(GLenum, GLsizei, GLenum, GLsizei, GLsizei) = NULL;
static void (*const glBufferStorageEXT)(GLenum, GLsizeiptr, const void *, GLbitfield) = NULL;
static void (*const glQueryCounterEXT)(GLuint, GLenum) = NULL;
static void (*const glGetQueryObjectui64vEXT)(GLuint, GLenum, GLuint64 *) = NULL;
static void (*const glGetQueryivEXT)(GLenum, GLenum, GLint *) = NULL;
#endif
