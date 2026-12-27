/* OpenGL entry points (nx_gl.h), loaded through SDL. */
#define NX_GL_NO_ALIASES
#include "nx_gl.h"

#include <SDL.h>
#include <stdio.h>
#include <string.h>

#include "nx_platform.h"

#ifndef NX_IOS
#define NX_GL_DEFINE(type, name) type nx_##name;
NX_GL_FUNCTIONS(NX_GL_DEFINE)
NX_GL_DESKTOP_FUNCTIONS(NX_GL_DEFINE)
NX_GL_ES_FUNCTIONS(NX_GL_DEFINE)
NX_GL_OPTIONAL_FUNCTIONS(NX_GL_DEFINE)
#undef NX_GL_DEFINE

bool NxGl_Load(void)
{
#define NX_GL_LOAD(type, name)                                    \
    nx_##name = (type)SDL_GL_GetProcAddress(#name);               \
    if (nx_##name == NULL)                                        \
    {                                                             \
        NxLog_Write(NX_LOG_ERROR, "GL: no %s", #name);            \
        return false;                                             \
    }
    NX_GL_FUNCTIONS(NX_GL_LOAD)
    NX_GL_DESKTOP_FUNCTIONS(NX_GL_LOAD)
    NX_GL_ES_FUNCTIONS(NX_GL_LOAD)
#undef NX_GL_LOAD
#define NX_GL_LOAD_OPTIONAL(type, name) nx_##name = (type)SDL_GL_GetProcAddress(#name);
    NX_GL_OPTIONAL_FUNCTIONS(NX_GL_LOAD_OPTIONAL)
#undef NX_GL_LOAD_OPTIONAL
    return true;
}
#else
/* Linked with the framework: nothing to load. */
bool NxGl_Load(void)
{
    return true;
}
#endif

#ifdef NX_IOS
#define GLF(name) name
#else
#define GLF(name) nx_##name
#endif

static GLuint Shader(GLenum type, const char *source)
{
    GLuint shader = GLF(glCreateShader)(type);
    GLint ok = 0;
    char log[1024];

    GLF(glShaderSource)(shader, 1, &source, NULL);
    GLF(glCompileShader)(shader);
    GLF(glGetShaderiv)(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        GLF(glGetShaderInfoLog)(shader, sizeof(log), NULL, log);
        NxLog_Write(NX_LOG_ERROR, "GL shader: %s", log);
        GLF(glDeleteShader)(shader);
        return 0;
    }
    return shader;
}

GLuint NxGl_Program(const char *vertex, const char *fragment, const char *const *attributes)
{
    GLuint vs = Shader(GL_VERTEX_SHADER, vertex), fs = Shader(GL_FRAGMENT_SHADER, fragment), program;
    GLint ok = 0;
    char log[1024];

    if (vs == 0 || fs == 0)
        return 0;
    program = GLF(glCreateProgram)();
    GLF(glAttachShader)(program, vs);
    GLF(glAttachShader)(program, fs);
    for (GLuint i = 0; attributes != NULL && attributes[i] != NULL; i++)
        GLF(glBindAttribLocation)(program, i, attributes[i]);
    GLF(glLinkProgram)(program);
    GLF(glDeleteShader)(vs);
    GLF(glDeleteShader)(fs);
    GLF(glGetProgramiv)(program, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        GLF(glGetProgramInfoLog)(program, sizeof(log), NULL, log);
        NxLog_Write(NX_LOG_ERROR, "GL program: %s", log);
        GLF(glDeleteProgram)(program);
        return 0;
    }
#ifdef NX_GL_BY_NAME
    /* ES 3.0 and GL 4.1 have no layout(binding = n): what scripts/shaders.py
     * took out of the sources is said here. The block is 0; a sampler's slot is in a
     * comment of its own line ("//@ uName n"), in either stage. */
    {
        const char *const stages[2] = {vertex, fragment};
        GLuint block = GLF(glGetUniformBlockIndex)(program, "Block");
        GLint before = 0;

        if (block != GL_INVALID_INDEX)
            GLF(glUniformBlockBinding)(program, block, 0);
        GLF(glGetIntegerv)(GL_CURRENT_PROGRAM, &before);
        GLF(glUseProgram)(program);
        for (int s = 0; s < 2; s++)
            for (const char *at = strstr(stages[s], "//@ "); at != NULL; at = strstr(at + 4, "//@ "))
            {
                char name[64];
                int slot;

                if (sscanf(at + 4, "%63s %d", name, &slot) == 2)
                {
                    GLint where = GLF(glGetUniformLocation)(program, name);
                    if (where >= 0)
                        GLF(glUniform1i)(where, slot);
                }
            }
        GLF(glUseProgram)((GLuint)before);
    }
#endif
    return program;
}
