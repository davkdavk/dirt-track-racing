// OpenGL's functions, asked for by name: a program that is linked with them would not start everywhere.
// Included by gx_gl.cpp and system_pc.cpp after SDL_opengl.h with GL_GLEXT_PROTOTYPES.
#pragma once
#define PC_GL(X) X(glActiveTexture) X(glAttachShader) X(glBindBuffer) X(glBindFramebuffer) X(glBindRenderbuffer) X(glBindTexture) \
    X(glBindVertexArray) X(glBlendFuncSeparate) X(glBlitFramebuffer) X(glBufferData) X(glCheckFramebufferStatus) X(glClear) X(glClearColor) \
    X(glCompileShader) X(glCreateProgram) X(glCreateShader) X(glDeleteBuffers) X(glDeleteShader) X(glDeleteTextures) X(glDeleteVertexArrays) \
    X(glDepthFunc) X(glDepthMask) X(glDisable) X(glDrawArrays) X(glDrawElementsBaseVertex) X(glEnable) X(glEnableVertexAttribArray) \
    X(glFramebufferRenderbuffer) X(glFramebufferTexture2D) X(glGenBuffers) X(glGenFramebuffers) X(glGenRenderbuffers) X(glGenTextures) \
    X(glGenVertexArrays) X(glGetFloatv) X(glGetIntegerv) X(glGetProgramInfoLog) X(glGetProgramiv) X(glGetShaderInfoLog) X(glGetShaderiv) \
    X(glGetString) X(glGetUniformLocation) X(glLinkProgram) X(glPixelStorei) X(glReadPixels) X(glRenderbufferStorage) \
    X(glRenderbufferStorageMultisample) X(glScissor) X(glShaderSource) X(glTexImage2D) X(glTexParameterf) X(glTexParameteri) \
    X(glUniform1i) X(glUniform4fv) X(glUseProgram) X(glVertexAttribPointer) X(glViewport)

namespace gl
{
#define X(name) extern decltype(&::name) name;
    PC_GL(X)
#undef X
    bool load();// false if one is missing
}
