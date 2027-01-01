// OpenGL on a Mac stops at version 4.1. The rest of the app is written for 4.5, where textures and buffers
// are changed directly by name. This offers the same calls, made from what 4.1 has. Compute shaders do not
// exist in 4.1 at all: PixelPass draws a full picture instead, one pixel per result.
#pragma once
#define GL_GLEXT_PROTOTYPES
#include <GL/glcorearb.h>
#include <cstddef>
#include <initializer_list>
#include <string>

struct GLFns {
    const char* load(void* (*get)(const char*));

    // ---- textures ----
    void CreateTextures(GLenum target, GLsizei n, GLuint* t);
    void TextureStorage2D(GLuint t, GLsizei levels, GLenum format, GLsizei w, GLsizei h);
    void TextureStorage3D(GLuint t, GLsizei levels, GLenum format, GLsizei w, GLsizei h, GLsizei d);
    void TextureStorage2DMultisample(GLuint t, GLsizei samples, GLenum format, GLsizei w, GLsizei h,
                                     GLboolean fixed);
    void TextureSubImage2D(GLuint t, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format,
                           GLenum type, const void* p);
    void TextureParameteri(GLuint t, GLenum name, GLint v);
    void BindTextureUnit(GLuint unit, GLuint t);
    void GetTextureImage(GLuint t, GLint level, GLenum format, GLenum type, GLsizei size, void* p);

    // ---- framebuffers ----
    void CreateFramebuffers(GLsizei n, GLuint* f);
    void NamedFramebufferTexture(GLuint f, GLenum where, GLuint t, GLint level);
    void BlitNamedFramebuffer(GLuint from, GLuint to, GLint x0, GLint y0, GLint x1, GLint y1, GLint X0,
                              GLint Y0, GLint X1, GLint Y1, GLbitfield mask, GLenum filter);
    void ClearNamedFramebufferfv(GLuint f, GLenum what, GLint i, const GLfloat* v);

    // ---- buffers ----
    void CreateBuffers(GLsizei n, GLuint* b) { glGenBuffers(n, b); }

    void NamedBufferStorage(GLuint b, GLsizeiptr size, const void* p, GLbitfield);
    void NamedBufferData(GLuint b, GLsizeiptr size, const void* p, GLenum usage);
    void GetNamedBufferSubData(GLuint b, GLintptr from, GLsizeiptr size, void* p);
    // 4.1 cannot keep a buffer open while the graphics card uses it. The app gets ordinary memory instead,
    // and `fetch` copies a finished buffer into it.
    void* MapNamedBufferRange(GLuint b, GLintptr from, GLsizeiptr size, GLbitfield);
    GLboolean UnmapNamedBuffer(GLuint b);
    void fetch(GLuint b);

    // ---- vertex layouts ----
    void CreateVertexArrays(GLsizei n, GLuint* a) { glGenVertexArrays(n, a); }

    void VertexArrayVertexBuffer(GLuint a, GLuint, GLuint b, GLintptr from, GLsizei stride);
    void EnableVertexArrayAttrib(GLuint a, GLuint i);
    void VertexArrayAttribFormat(GLuint a, GLuint i, GLint n, GLenum type, GLboolean norm, GLuint from);

    void VertexArrayAttribBinding(GLuint, GLuint, GLuint) {}

    void CreateQueries(GLenum, GLsizei n, GLuint* q) { glGenQueries(n, q); }

    void MemoryBarrier(GLbitfield) {} // only compute shaders need one

    // ---- the same in both versions ----
#define SAME(n)             \
    template <class... A>   \
    auto n(A... a) {        \
        return gl##n(a...); \
    }
    SAME(CreateShader)
    SAME(CompileShader)
    SAME(GetShaderiv)
    SAME(DeleteShader)
    SAME(CreateProgram)
    SAME(AttachShader)
    SAME(LinkProgram)
    SAME(GetProgramiv)
    SAME(UseProgram)
    SAME(GetUniformLocation)
    SAME(Uniform1i)
    SAME(Uniform1f)
    SAME(Uniform2f)
    SAME(Uniform2i)
    SAME(Uniform3f)
    SAME(Uniform4f)
    SAME(UniformMatrix4fv)
    SAME(UniformMatrix3fv)
    SAME(BindFramebuffer)
    SAME(DeleteFramebuffers)
    SAME(BlendFuncSeparate)
    SAME(DeleteBuffers)
    SAME(BindBufferBase)
    SAME(BindVertexArray)
    SAME(DeleteVertexArrays)
    SAME(BindBuffer)
    SAME(ClientWaitSync)
    SAME(DeleteSync)
    SAME(BeginQuery)
    SAME(EndQuery)
    SAME(GetQueryObjectui64v)
    SAME(GetQueryObjectiv)
    SAME(BeginTransformFeedback)
#undef SAME

    void EndTransformFeedback() { glEndTransformFeedback(); }

    void ShaderSource(GLuint s, GLsizei n, const char* const* src, const GLint*);

    void GetShaderInfoLog(GLuint s, GLsizei n, GLsizei*, char* log) {
        glGetShaderInfoLog(s, n, nullptr, log);
    }

    void GetProgramInfoLog(GLuint p, GLsizei n, GLsizei*, char* log) {
        glGetProgramInfoLog(p, n, nullptr, log);
    }

    void TransformFeedbackVaryings(GLuint p, GLsizei n, const char* const* v, GLenum mode) {
        glTransformFeedbackVaryings(p, n, v, mode);
    }

    GLsync FenceSync(GLenum c, GLbitfield f) { return glFenceSync(c, f); }
};

extern GLFns G;

// Shaders in the app say which texture unit each input uses with layout(binding = n). That is newer than 4.1,
// so it is taken out of the text here and set by hand once the program is linked.
std::string shaderFor41(const std::string& text);
void setTextureUnits(GLuint program, const std::string& text);

// Runs a shader once for every pixel of the given textures (or one layer of 3D textures), leaving the rest of
// the drawing state as it was.
class PixelPass {
public:
    PixelPass(int w, int h);
    ~PixelPass();
    void into(std::initializer_list<GLuint> textures, int layer = -1);
    void run(); // the program and its inputs are already in place

private:
    GLint view_[4], draw_ = 0, read_ = 0, vao_ = 0;
    GLboolean was_[7];
};
