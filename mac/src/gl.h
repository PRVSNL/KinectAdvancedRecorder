#pragma once
#ifdef KAR_MAC
#include "gl_mac.h"
#else
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
// OpenGL 4.5 entry points, loaded at start-up.
#define GL_FUNCS(X)                                                                                          \
    X(CreateShader)                                                                                          \
    X(ShaderSource)                                                                                          \
    X(CompileShader)                                                                                         \
    X(GetShaderiv)                                                                                           \
    X(GetShaderInfoLog)                                                                                      \
    X(DeleteShader) X(CreateProgram) X(AttachShader) X(LinkProgram) X(GetProgramiv) X(GetProgramInfoLog)     \
        X(UseProgram) X(GetUniformLocation) X(Uniform1i) X(Uniform1f) X(Uniform2f) X(Uniform2i) X(Uniform3f) \
            X(Uniform4f) X(UniformMatrix4fv) X(CreateTextures) X(TextureStorage2D) X(TextureStorage3D)       \
                X(ClearTexImage) X(GetTextureImage) X(UniformMatrix3fv) X(TextureStorage2DMultisample)       \
                    X(TextureSubImage2D) X(TextureParameteri) X(BindTextureUnit) X(BindImageTexture)         \
                        X(CreateFramebuffers) X(NamedFramebufferTexture) X(CheckNamedFramebufferStatus) X(   \
                            BindFramebuffer) X(BlitNamedFramebuffer) X(DeleteFramebuffers) X(CreateBuffers)  \
                            X(NamedBufferStorage) X(NamedBufferData) X(BlendFuncSeparate)                    \
                                X(MapNamedBufferRange) X(UnmapNamedBuffer) X(CopyNamedBufferSubData)         \
                                    X(DeleteBuffers) X(BindBufferBase) X(CreateVertexArrays)                 \
                                        X(BindVertexArray) X(DeleteVertexArrays) X(VertexArrayVertexBuffer)  \
                                            X(VertexArrayAttribFormat) X(VertexArrayAttribBinding)           \
                                                X(EnableVertexArrayAttrib) X(BindBuffer) X(DispatchCompute)  \
                                                    X(MemoryBarrier) X(FenceSync) X(ClientWaitSync)          \
                                                        X(DeleteSync) X(ClearNamedFramebufferfv)             \
                                                            X(CreateQueries) X(BeginQuery) X(EndQuery)       \
                                                                X(GetQueryObjectui64v) X(GetQueryObjectiv)   \
                                                                    X(TransformFeedbackVaryings)             \
                                                                        X(BeginTransformFeedback)            \
                                                                            X(EndTransformFeedback)          \
                                                                                X(GetNamedBufferSubData)
#undef MemoryBarrier

struct GLFns {
#define X(n) decltype(&::gl##n) n = nullptr;
    GL_FUNCS(X)
#undef X
    const char* load(void* (*get)(const char*));
};

extern GLFns G;
#endif
