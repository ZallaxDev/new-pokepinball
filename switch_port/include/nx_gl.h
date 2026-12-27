#ifndef NX_GL_H
#define NX_GL_H

/*
 * OpenGL 4.3 core on Linux (nx_gfx_gl.c, the renderer's PC backend), or
 * OpenGL ES 3.2 with NX_GLES (Android), or 4.1 core with NX_GL41 (macOS): the
 * entry points it uses, loaded through SDL at start-up (NxGl_Load). Names are
 * the GL ones, so the code reads as plain GL. Entry points only desktop GL has
 * are listed apart (NX_GL_DESKTOP_FUNCTIONS), and ES's own ones
 * (NX_GL_ES_FUNCTIONS).
 */
/* What Apple's ES 3.0 (NX_ES30) and desktop 4.1 lack alike: a vertex format
 * apart from its buffer, and layout(binding). nx_gfx_gl.c points each
 * attribute itself then, and NxGl_Program sets what the shaders cannot say. */
#if defined(NX_ES30) || defined(NX_GL41)
#define NX_GL_BY_NAME
#endif

#if defined(NX_IOS)
/* Apple's own headers (ES 3.0, linked directly: no pointers, no aliases). */
#include "nx_gl_ios.h"
#elif defined(NX_GLES)
#define GL_GLES_PROTOTYPES 0 /* only the pointers below */
#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>
#else
#include <GL/glcorearb.h>
#endif
#include <stdbool.h>

#ifndef NX_IOS
#define NX_GL_FUNCTIONS(X)                                                                 \
    X(PFNGLGETERRORPROC, glGetError)                                                       \
    X(PFNGLGETSTRINGPROC, glGetString)                                                     \
    X(PFNGLVIEWPORTPROC, glViewport)                                                       \
    X(PFNGLCLEARPROC, glClear)                                                             \
    X(PFNGLCLEARCOLORPROC, glClearColor)                                                   \
    X(PFNGLENABLEPROC, glEnable)                                                           \
    X(PFNGLDISABLEPROC, glDisable)                                                         \
    X(PFNGLBLENDFUNCPROC, glBlendFunc)                                                     \
    X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate)                                     \
    X(PFNGLDEPTHFUNCPROC, glDepthFunc)                                                     \
    X(PFNGLDEPTHMASKPROC, glDepthMask)                                                     \
    X(PFNGLPOLYGONOFFSETPROC, glPolygonOffset)                                             \
    X(PFNGLCULLFACEPROC, glCullFace)                                                       \
    X(PFNGLPIXELSTOREIPROC, glPixelStorei)                                                 \
    X(PFNGLREADPIXELSPROC, glReadPixels)                                                   \
    X(PFNGLGENTEXTURESPROC, glGenTextures)                                                 \
    X(PFNGLDELETETEXTURESPROC, glDeleteTextures)                                           \
    X(PFNGLBINDTEXTUREPROC, glBindTexture)                                                 \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture)                                             \
    X(PFNGLTEXIMAGE2DPROC, glTexImage2D)                                                   \
    X(PFNGLTEXSUBIMAGE2DPROC, glTexSubImage2D)                                             \
    X(PFNGLTEXPARAMETERIPROC, glTexParameteri)                                             \
    X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap)                                           \
    X(PFNGLGENBUFFERSPROC, glGenBuffers)                                                   \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                                             \
    X(PFNGLBINDBUFFERPROC, glBindBuffer)                                                   \
    X(PFNGLBUFFERDATAPROC, glBufferData)                                                   \
    X(PFNGLBUFFERSUBDATAPROC, glBufferSubData)                                             \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                                         \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays)                                   \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)                                         \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray)                         \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)                                 \
    X(PFNGLDRAWARRAYSPROC, glDrawArrays)                                                   \
    X(PFNGLDRAWELEMENTSPROC, glDrawElements)                                               \
    X(PFNGLCREATESHADERPROC, glCreateShader)                                               \
    X(PFNGLSHADERSOURCEPROC, glShaderSource)                                               \
    X(PFNGLCOMPILESHADERPROC, glCompileShader)                                             \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv)                                                 \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)                                       \
    X(PFNGLDELETESHADERPROC, glDeleteShader)                                               \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                                             \
    X(PFNGLATTACHSHADERPROC, glAttachShader)                                               \
    X(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation)                                   \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram)                                                 \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                                               \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                                     \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                                             \
    X(PFNGLUSEPROGRAMPROC, glUseProgram)                                                   \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                                   \
    X(PFNGLUNIFORM1IPROC, glUniform1i)                                                     \
    X(PFNGLUNIFORM1FPROC, glUniform1f)                                                     \
    X(PFNGLUNIFORM2FPROC, glUniform2f)                                                     \
    X(PFNGLUNIFORM3FPROC, glUniform3f)                                                     \
    X(PFNGLUNIFORM4FPROC, glUniform4f)                                                     \
    X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv)                                       \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers)                                         \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers)                                   \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                                         \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D)                               \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus)                           \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers)                                       \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers)                                 \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer)                                       \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample)           \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer)                         \
    X(PFNGLGETINTEGERVPROC, glGetIntegerv)                                                 \
    X(PFNGLGETFLOATVPROC, glGetFloatv)                                                     \
    X(PFNGLTEXPARAMETERFPROC, glTexParameterf)                                             \
    X(PFNGLCOLORMASKPROC, glColorMask)                                                     \
    X(PFNGLSCISSORPROC, glScissor)                                                         \
    X(PFNGLBLENDEQUATIONPROC, glBlendEquation)                                             \
    X(PFNGLUNIFORM2IPROC, glUniform2i)                                                     \
    X(PFNGLUNIFORM1FVPROC, glUniform1fv)                                                   \
    X(PFNGLUNIFORM2FVPROC, glUniform2fv)                                                   \
    X(PFNGLUNIFORM3FVPROC, glUniform3fv)                                                   \
    X(PFNGLUNIFORM4FVPROC, glUniform4fv)                                                   \
    X(PFNGLUNIFORMMATRIX3FVPROC, glUniformMatrix3fv)                                       \
    X(PFNGLVERTEXATTRIBIPOINTERPROC, glVertexAttribIPointer)                               \
    X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor)                                 \
    X(PFNGLDRAWARRAYSINSTANCEDPROC, glDrawArraysInstanced)                                 \
    X(PFNGLGENQUERIESPROC, glGenQueries)                                                   \
    X(PFNGLDELETEQUERIESPROC, glDeleteQueries)                                             \
    X(PFNGLBEGINQUERYPROC, glBeginQuery)                                                   \
    X(PFNGLENDQUERYPROC, glEndQuery)                                                       \
    X(PFNGLDRAWBUFFERSPROC, glDrawBuffers)                                                 \
    X(PFNGLREADBUFFERPROC, glReadBuffer)                                                   \
    X(PFNGLFLUSHPROC, glFlush)                                                             \
    X(PFNGLUNIFORM1IVPROC, glUniform1iv)                                                   \
    X(PFNGLUNIFORM2IVPROC, glUniform2iv)                                                   \
    X(PFNGLUNIFORM4IVPROC, glUniform4iv)                                                   \
    X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer)                                         \
    NX_GL_LATER_FUNCTIONS(X)                                                               \
    X(PFNGLBINDSAMPLERPROC, glBindSampler)                                                 \
    X(PFNGLBINDBUFFERRANGEPROC, glBindBufferRange)                                         \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray)                       \
    X(PFNGLGENSAMPLERSPROC, glGenSamplers)                                                 \
    X(PFNGLSAMPLERPARAMETERIPROC, glSamplerParameteri)                                     \
    X(PFNGLSAMPLERPARAMETERFPROC, glSamplerParameterf)                                     \
    X(PFNGLDELETESAMPLERSPROC, glDeleteSamplers)                                           \
    X(PFNGLMAPBUFFERRANGEPROC, glMapBufferRange)                                           \
    X(PFNGLUNMAPBUFFERPROC, glUnmapBuffer)                                                 \
    X(PFNGLFENCESYNCPROC, glFenceSync)                                                     \
    X(PFNGLCLIENTWAITSYNCPROC, glClientWaitSync)                                           \
    X(PFNGLDELETESYNCPROC, glDeleteSync)                                                   \
    X(PFNGLGETSTRINGIPROC, glGetStringi)                                                   \
    X(PFNGLGETQUERYOBJECTUIVPROC, glGetQueryObjectuiv)                                     \
    NX_GL_ATTRIB_BINDING(X)                                                                \
    X(PFNGLGETUNIFORMBLOCKINDEXPROC, glGetUniformBlockIndex)                               \
    X(PFNGLUNIFORMBLOCKBINDINGPROC, glUniformBlockBinding)                                 \
    X(PFNGLCOPYBUFFERSUBDATAPROC, glCopyBufferSubData)

/* Immutable storage (GL 4.2, ES 3.0) and discard hints (GL 4.3, ES 3.0):
 * nx_gfx_gl.c does without them on 4.1. */
#ifdef NX_GL41
#define NX_GL_LATER_FUNCTIONS(X)
#else
#define NX_GL_LATER_FUNCTIONS(X)                                                           \
    X(PFNGLTEXSTORAGE2DPROC, glTexStorage2D)                                               \
    X(PFNGLINVALIDATEFRAMEBUFFERPROC, glInvalidateFramebuffer)
#endif

/* Separate vertex formats are ES 3.1's and GL 4.3's: with NX_GL_BY_NAME
 * nx_gfx_gl.c points each attribute itself. */
#ifdef NX_GL_BY_NAME
#define NX_GL_ATTRIB_BINDING(X)
#else
#define NX_GL_ATTRIB_BINDING(X)                                                            \
    X(PFNGLVERTEXATTRIBFORMATPROC, glVertexAttribFormat)                                   \
    X(PFNGLVERTEXATTRIBIFORMATPROC, glVertexAttribIFormat)                                 \
    X(PFNGLVERTEXATTRIBBINDINGPROC, glVertexAttribBinding)                                 \
    X(PFNGLBINDVERTEXBUFFERPROC, glBindVertexBuffer)                                       \
    X(PFNGLVERTEXBINDINGDIVISORPROC, glVertexBindingDivisor)
#endif

/* NX_GL_OPTIONAL_FUNCTIONS: extensions' entry points, NULL where the driver
 * has none (nx_gfx_gl.c checks the extension's name before using them). */
#ifdef NX_GLES
#define NX_GL_DESKTOP_FUNCTIONS(X)
#define NX_GL_ES_FUNCTIONS(X) X(PFNGLCLEARDEPTHFPROC, glClearDepthf)
#define NX_GL_OPTIONAL_FUNCTIONS(X)                                                        \
    X(PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC, glFramebufferTexture2DMultisampleEXT)   \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC, glRenderbufferStorageMultisampleEXT)     \
    X(PFNGLQUERYCOUNTEREXTPROC, glQueryCounterEXT)                                         \
    X(PFNGLGETQUERYOBJECTUI64VEXTPROC, glGetQueryObjectui64vEXT)                           \
    X(PFNGLGETQUERYIVEXTPROC, glGetQueryivEXT)                                             \
    X(PFNGLBUFFERSTORAGEEXTPROC, glBufferStorageEXT)
#else
#define NX_GL_OPTIONAL_FUNCTIONS(X) X(PFNGLBUFFERSTORAGEPROC, glBufferStorage)
#define NX_GL_DESKTOP_FUNCTIONS(X)                                                         \
    X(PFNGLCLEARDEPTHPROC, glClearDepth)                                                   \
    X(PFNGLQUERYCOUNTERPROC, glQueryCounter)                                               \
    X(PFNGLGETQUERYOBJECTIVPROC, glGetQueryObjectiv)                                       \
    X(PFNGLGETQUERYOBJECTUI64VPROC, glGetQueryObjectui64v)                                 \
    X(PFNGLTEXIMAGE2DMULTISAMPLEPROC, glTexImage2DMultisample)                             \
    X(PFNGLDRAWBUFFERPROC, glDrawBuffer)
#define NX_GL_ES_FUNCTIONS(X)
#endif

#define NX_GL_DECLARE(type, name) extern type nx_##name;
NX_GL_FUNCTIONS(NX_GL_DECLARE)
NX_GL_DESKTOP_FUNCTIONS(NX_GL_DECLARE)
NX_GL_ES_FUNCTIONS(NX_GL_DECLARE)
NX_GL_OPTIONAL_FUNCTIONS(NX_GL_DECLARE)
#undef NX_GL_DECLARE

#ifndef NX_GL_NO_ALIASES
#include "nx_gl_aliases.h" /* generated from the list above (Makefile) */
#endif
#endif /* NX_IOS */

/* Loads the entry points from the current context; false if one is missing. */
bool NxGl_Load(void);
/* A program from GLSL 330 sources, attributes bound in order (NULL ends). */
GLuint NxGl_Program(const char *vertex, const char *fragment, const char *const *attributes);

/* GPU timestamp difference (GL_TIMESTAMP, nanoseconds as the driver gives
 * them) in microseconds. Mesa's nouveau on the Switch counts the Tegra X1's
 * 19.2 MHz timer as if it ran at 31.25 MHz: its times come out 0.6144 of the
 * real ones (a 30 fps frame measured 20.48 ms apart). */
#ifdef __SWITCH__
#define NX_GPU_MICROS(ns) ((ns) * 625 / 384 / 1000)
#else
#define NX_GPU_MICROS(ns) ((ns) / 1000)
#endif

#endif
