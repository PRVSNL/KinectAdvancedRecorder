#include "gl.h"
#ifdef KAR_MAC
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <regex>
#include <vector>

GLFns G;

namespace {
struct Texture {
    GLenum target = GL_TEXTURE_2D;
};

struct VertexLayout {
    GLuint buffer = 0;
    GLintptr from = 0;
    GLsizei stride = 0;
};

struct Mapped {
    void* memory = nullptr;
    GLsizeiptr size = 0;
};

std::map<GLuint, Texture> textures;
std::map<GLuint, VertexLayout> layouts;
std::map<GLuint, Mapped> mapped;
constexpr GLenum kEditUnit =
    GL_TEXTURE0 + 15; // never used for drawing, so changing a texture disturbs nothing

GLenum edit(GLuint t) {
    const GLenum target = textures[t].target;
    glActiveTexture(kEditUnit);
    glBindTexture(target, t);
    return target;
}

void editDone(GLenum target) {
    glBindTexture(target, 0);
    glActiveTexture(GL_TEXTURE0);
}

// glTexImage wants to know what kind of data could be uploaded, even when there is none yet.
void dataKind(GLenum format, GLenum& channels, GLenum& type) {
    switch (format) {
    case GL_R16UI:
        channels = GL_RED_INTEGER;
        type = GL_UNSIGNED_SHORT;
        break;
    case GL_R8UI:
        channels = GL_RED_INTEGER;
        type = GL_UNSIGNED_BYTE;
        break;
    case GL_RG32F:
    case GL_RG16F:
        channels = GL_RG;
        type = GL_FLOAT;
        break;
    case GL_RGBA32F:
    case GL_RGBA16F:
        channels = GL_RGBA;
        type = GL_FLOAT;
        break;
    case GL_DEPTH_COMPONENT32F:
        channels = GL_DEPTH_COMPONENT;
        type = GL_FLOAT;
        break;
    default: channels = GL_RGBA; type = GL_UNSIGNED_BYTE;
    }
}

struct KeepFramebuffers {
    GLint draw = 0, read = 0;

    KeepFramebuffers() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    }

    ~KeepFramebuffers() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    }
};

const std::regex& bindingRule() {
    static const std::regex r(R"(layout\s*\(\s*binding\s*=\s*(\d+)\s*\)\s*(uniform\s+\w+\s+(\w+)\s*;))");
    return r;
}
} // namespace

const char* GLFns::load(void* (*)(const char*)) {
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    return major * 10 + minor >= 41 ? nullptr : "OpenGL 4.1";
}

void GLFns::CreateTextures(GLenum target, GLsizei n, GLuint* t) {
    glGenTextures(n, t);
    for (int i = 0; i < n; i++) {
        textures[t[i]].target = target;
        editDone(edit(t[i])); // the first use decides what kind of texture it is
    }
}

void GLFns::TextureStorage2D(GLuint t, GLsizei, GLenum format, GLsizei w, GLsizei h) {
    GLenum channels, type, target = edit(t);
    dataKind(format, channels, type);
    glTexImage2D(target, 0, format, w, h, 0, channels, type, nullptr);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 0);
    editDone(target);
}

void GLFns::TextureStorage3D(GLuint t, GLsizei, GLenum format, GLsizei w, GLsizei h, GLsizei d) {
    GLenum channels, type, target = edit(t);
    dataKind(format, channels, type);
    glTexImage3D(target, 0, format, w, h, d, 0, channels, type, nullptr);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 0);
    editDone(target);
}

void GLFns::TextureStorage2DMultisample(GLuint t, GLsizei samples, GLenum format, GLsizei w, GLsizei h,
                                        GLboolean fixed) {
    GLenum target = edit(t);
    glTexImage2DMultisample(target, samples, format, w, h, fixed);
    editDone(target);
}

void GLFns::TextureSubImage2D(GLuint t, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format,
                              GLenum type, const void* p) {
    GLenum target = edit(t);
    glTexSubImage2D(target, level, x, y, w, h, format, type, p);
    editDone(target);
}

void GLFns::TextureParameteri(GLuint t, GLenum name, GLint v) {
    GLenum target = edit(t);
    glTexParameteri(target, name, v);
    editDone(target);
}

void GLFns::BindTextureUnit(GLuint unit, GLuint t) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(t ? textures[t].target : GL_TEXTURE_2D, t);
    glActiveTexture(GL_TEXTURE0);
}

void GLFns::GetTextureImage(GLuint t, GLint level, GLenum format, GLenum type, GLsizei, void* p) {
    GLenum target = edit(t);
    glGetTexImage(target, level, format, type, p);
    editDone(target);
}

void GLFns::CreateFramebuffers(GLsizei n, GLuint* f) {
    glGenFramebuffers(n, f);
}

void GLFns::NamedFramebufferTexture(GLuint f, GLenum where, GLuint t, GLint level) {
    KeepFramebuffers keep;
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture(GL_FRAMEBUFFER, where, t, level);
}

void GLFns::BlitNamedFramebuffer(GLuint from, GLuint to, GLint x0, GLint y0, GLint x1, GLint y1, GLint X0,
                                 GLint Y0, GLint X1, GLint Y1, GLbitfield mask, GLenum filter) {
    KeepFramebuffers keep;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to);
    glBlitFramebuffer(x0, y0, x1, y1, X0, Y0, X1, Y1, mask, filter);
}

void GLFns::ClearNamedFramebufferfv(GLuint f, GLenum what, GLint i, const GLfloat* v) {
    KeepFramebuffers keep;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f);
    glClearBufferfv(what, i, v);
}

void GLFns::NamedBufferStorage(GLuint b, GLsizeiptr size, const void* p, GLbitfield) {
    NamedBufferData(b, size, p, p ? GL_STATIC_DRAW : GL_STREAM_READ);
}

void GLFns::NamedBufferData(GLuint b, GLsizeiptr size, const void* p, GLenum usage) {
    glBindBuffer(GL_COPY_WRITE_BUFFER, b);
    glBufferData(GL_COPY_WRITE_BUFFER, size, p, usage);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
}

void GLFns::GetNamedBufferSubData(GLuint b, GLintptr from, GLsizeiptr size, void* p) {
    glBindBuffer(GL_COPY_READ_BUFFER, b);
    glGetBufferSubData(GL_COPY_READ_BUFFER, from, size, p);
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
}

void* GLFns::MapNamedBufferRange(GLuint b, GLintptr, GLsizeiptr size, GLbitfield) {
    Mapped& m = mapped[b];
    free(m.memory);
    m.memory = malloc((size_t)size);
    m.size = size;
    return m.memory;
}

GLboolean GLFns::UnmapNamedBuffer(GLuint b) {
    auto i = mapped.find(b);
    if (i != mapped.end()) {
        free(i->second.memory);
        mapped.erase(i);
    }
    return GL_TRUE;
}

void GLFns::fetch(GLuint b) {
    auto i = mapped.find(b);
    if (i == mapped.end()) {
        return;
    }
    glBindBuffer(GL_COPY_READ_BUFFER, b);
    if (const void* p = glMapBufferRange(GL_COPY_READ_BUFFER, 0, i->second.size, GL_MAP_READ_BIT)) {
        memcpy(i->second.memory, p, (size_t)i->second.size);
        glUnmapBuffer(GL_COPY_READ_BUFFER);
    }
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
}

void GLFns::VertexArrayVertexBuffer(GLuint a, GLuint, GLuint b, GLintptr from, GLsizei stride) {
    layouts[a] = { b, from, stride };
}

void GLFns::EnableVertexArrayAttrib(GLuint a, GLuint i) {
    glBindVertexArray(a);
    glEnableVertexAttribArray(i);
    glBindVertexArray(0);
}

void GLFns::VertexArrayAttribFormat(GLuint a, GLuint i, GLint n, GLenum type, GLboolean norm, GLuint from) {
    const VertexLayout& l = layouts[a];
    glBindVertexArray(a);
    glBindBuffer(GL_ARRAY_BUFFER, l.buffer);
    glVertexAttribPointer(i, n, type, norm, l.stride, (const void*)(l.from + (GLintptr)from));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

void GLFns::ShaderSource(GLuint s, GLsizei n, const char* const* src, const GLint*) {
    std::string all;
    for (int i = 0; i < n; i++) {
        all += src[i];
    }
    all = shaderFor41(all);
    const char* p = all.c_str();
    glShaderSource(s, 1, &p, nullptr);
}

std::string shaderFor41(const std::string& text) {
    std::string s = std::regex_replace(text, bindingRule(), "$2");
    auto swap = [&](const char* a, const char* b) {
        for (size_t i; (i = s.find(a)) != std::string::npos;) {
            s.replace(i, strlen(a), b);
        }
    };
    swap("#version 450 core", "#version 410 core");
    swap("layout(depth_any) out float gl_FragDepth;", ""); // only a speed hint, and newer than 4.1
    return s;
}

void setTextureUnits(GLuint program, const std::string& text) {
    glUseProgram(program);
    for (std::sregex_iterator i(text.begin(), text.end(), bindingRule()), end; i != end; ++i) {
        const GLint at = glGetUniformLocation(program, (*i)[3].str().c_str());
        if (at >= 0) {
            glUniform1i(at, std::stoi((*i)[1].str()));
        }
    }
    glUseProgram(0);
}

static const GLenum kStates[7] = { GL_BLEND,
                                   GL_DEPTH_TEST,
                                   GL_MULTISAMPLE,
                                   GL_SAMPLE_ALPHA_TO_COVERAGE,
                                   GL_SAMPLE_ALPHA_TO_ONE,
                                   GL_RASTERIZER_DISCARD,
                                   GL_SCISSOR_TEST };

PixelPass::PixelPass(int w, int h) {
    glGetIntegerv(GL_VIEWPORT, view_);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_);
    for (int i = 0; i < 7; i++) {
        was_[i] = glIsEnabled(kStates[i]);
        glDisable(kStates[i]);
    }
    static GLuint frame = 0, nothing = 0;
    if (!frame) {
        glGenFramebuffers(1, &frame);
        glGenVertexArrays(1, &nothing);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, frame);
    glBindVertexArray(nothing);
    glViewport(0, 0, w, h);
}

void PixelPass::into(std::initializer_list<GLuint> list, int layer) {
    GLenum on[4] = { GL_NONE, GL_NONE, GL_NONE, GL_NONE };
    int n = 0;
    for (GLuint t : list) {
        on[n] = GL_COLOR_ATTACHMENT0 + n;
        if (layer < 0) {
            glFramebufferTexture(GL_FRAMEBUFFER, on[n], t, 0);
        } else {
            glFramebufferTextureLayer(GL_FRAMEBUFFER, on[n], t, 0, layer);
        }
        n++;
    }
    for (int i = n; i < 2; i++) {
        glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, 0, 0);
    }
    glDrawBuffers(std::max(n, 1), on);
}

void PixelPass::run() {
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

PixelPass::~PixelPass() {
    for (int i = 0; i < 2; i++) {
        glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, 0, 0);
    }
    for (int i = 0; i < 7; i++) {
        if (was_[i]) {
            glEnable(kStates[i]);
        }
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_);
    glBindVertexArray(vao_);
    glViewport(view_[0], view_[1], view_[2], view_[3]);
}
#endif
