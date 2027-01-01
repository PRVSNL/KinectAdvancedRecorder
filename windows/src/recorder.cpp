#include "recorder.h"
#include "render.h"

static std::string logPath() {
    return plat::configDir() + "/ffmpeg.log";
}

void EncoderList::probe() {
#ifdef _WIN32
    const char* exe = "\\ffmpeg.exe";
#else
    const char* exe = "/ffmpeg";
#endif
    ffmpeg = plat::exeDir() + exe;
    if (!plat::exists(ffmpeg)) {
        ffmpeg = "ffmpeg";
    }
    th_ = std::thread([this] {
        const Encoder all[] = { { "h264_nvenc", "NVIDIA GPU, H.264", false, true },
                                { "hevc_nvenc", "NVIDIA GPU, HEVC", true, true },
                                { "h264_amf", "AMD GPU, H.264", false, true },
                                { "hevc_amf", "AMD GPU, HEVC", true, true },
                                { "h264_qsv", "Intel GPU, H.264", false, true },
                                { "hevc_qsv", "Intel GPU, HEVC", true, true },
                                { "libx264", "CPU, H.264 (slower)", false, false } };
        std::vector<Encoder> ok;
        for (auto& e : all) {
            plat::Process p;
            if (p.start({ ffmpeg, "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                          "color=size=1920x1080:rate=30", "-frames:v", "3", "-pix_fmt", "nv12", "-c:v", e.id,
                          "-f", "null", "-" },
                        plat::configDir() + "/probe.log") &&
                p.wait() == 0) {
                ok.push_back(e);
            }
        }
        list = ok;
        ready_ = true;
    });
}

static const char* CS = R"(#version 450 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D t;

layout(std430, binding = 0) writeonly buffer B {
    uint o[];
};

uniform ivec2 S;

vec3 px(int x, int y) {
    return texelFetch(t, ivec2(x, S.y - 1 - y), 0).rgb;
}

uint Y(vec3 c) {
    return uint(16. + 219. * dot(c, vec3(.2126, .7152, .0722)) + .5);
}

void main() {
    ivec2 g = ivec2(gl_GlobalInvocationID.xy) * ivec2(4, 2);
    if (g.x >= S.x || g.y >= S.y) {
        return;
    }
    int w = S.x / 4;
    uint a = 0u, b = 0u, uv = 0u;
    vec3 s = vec3(0);
    for (int i = 0; i < 4; i++) {
        vec3 p = px(g.x + i, g.y), q = px(g.x + i, g.y + 1);
        a |= Y(p) << (8 * i);
        b |= Y(q) << (8 * i);
        s += p + q;
        if ((i & 1) == 1) {
            s *= .25;
            float l = dot(s, vec3(.2126, .7152, .0722));
            uint u = uint(128. + 224. * (s.b - l) / 1.8556 + .5),
                 v = uint(128. + 224. * (s.r - l) / 1.5748 + .5);
            uv |= (u | (v << 8)) << (8 * (i - 1));
            s = vec3(0);
        }
    }
    o[g.y * w + g.x / 4] = a;
    o[(g.y + 1) * w + g.x / 4] = b;
    o[S.y * w + (g.y / 2) * w + g.x / 4] = uv;
}
)";
// Full color with transparency, for ProRes 4444 and PNG. The view is premultiplied; files want plain color.
static const char* CSA = R"(#version 450 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D t;

layout(std430, binding = 0) writeonly buffer B {
    uint o[];
};

uniform ivec2 S;
uniform int uClear;

void main() {
    ivec2 g = ivec2(gl_GlobalInvocationID.xy);
    if (g.x >= S.x || g.y >= S.y) {
        return;
    }
    vec4 c = texelFetch(t, ivec2(g.x, S.y - 1 - g.y), 0);
    if (uClear == 0) {
        c.a = 1;
    } else {
        c = c.a > 0 ? vec4(c.rgb / c.a, c.a) : vec4(0);
    }
    o[g.y * S.x + g.x] = packUnorm4x8(clamp(c, 0, 1));
}
)";

bool Recorder::start(const std::string& ff, const Encoder& e, const std::string& path, int w, int h, int fps,
                     int q, std::string& err, int kind, bool clear) {
    if (active_) {
        return false;
    }
    if (!prog_) {
        prog_ = buildProgram(0, 0, CS, err);
        if (!err.empty()) {
            return false;
        }
        progA_ = buildProgram(0, 0, CSA, err);
        if (!err.empty()) {
            return false;
        }
    }
    std::vector<std::string> a = { ff,
                                   "-hide_banner",
                                   "-loglevel",
                                   "warning",
                                   "-y",
                                   "-f",
                                   "rawvideo",
                                   "-pix_fmt",
                                   "nv12",
                                   "-s",
                                   std::to_string(w) + "x" + std::to_string(h),
                                   "-r",
                                   std::to_string(fps),
                                   "-color_range",
                                   "tv",
                                   "-colorspace",
                                   "bt709",
                                   "-color_primaries",
                                   "bt709",
                                   "-color_trc",
                                   "bt709",
                                   "-i",
                                   "pipe:0",
                                   "-an",
                                   "-c:v",
                                   e.id };
    auto add = [&](std::initializer_list<std::string> l) {
        a.insert(a.end(), l);
    };
    std::string Q = std::to_string(q);
    if (e.id.find("nvenc") != std::string::npos) {
        add({ "-preset", "p5", "-tune", "hq", "-rc", "vbr", "-cq", Q, "-b:v", "0" });
    } else if (e.id.find("amf") != std::string::npos) {
        add({ "-quality", "quality", "-rc", "cqp", "-qp_i", Q, "-qp_p", Q });
    } else if (e.id.find("qsv") != std::string::npos) {
        add({ "-preset", "medium", "-global_quality", Q });
    } else {
        add({ "-preset", "veryfast", "-crf", Q, "-pix_fmt", "yuv420p" });
    }
    if (e.hevc) {
        add({ "-tag:v", "hvc1" });
    }
    add({ "-g", std::to_string(fps * 2), "-color_range", "tv", "-colorspace", "bt709", "-color_primaries",
          "bt709", "-color_trc", "bt709", "-movflags", "+faststart", path });
    if (kind) {
        a = { ff,
              "-hide_banner",
              "-loglevel",
              "warning",
              "-y",
              "-f",
              "rawvideo",
              "-pix_fmt",
              "rgba",
              "-s",
              std::to_string(w) + "x" + std::to_string(h),
              "-r",
              std::to_string(fps),
              "-i",
              "pipe:0",
              "-an" };
        if (kind == 1) {
            add({ "-vf",
                  "scale=out_color_matrix=bt709:out_range=tv",
                  "-c:v",
                  "prores_ks",
                  "-profile:v",
                  "4444",
                  "-pix_fmt",
                  clear ? "yuva444p10le" : "yuv444p10le",
                  "-alpha_bits",
                  clear ? "16" : "0",
                  "-vendor",
                  "apl0",
                  "-q:v",
                  q < 18       ? "4"
                      : q < 23 ? "8"
                               : "13",
                  "-color_range",
                  "tv",
                  "-colorspace",
                  "bt709",
                  "-color_primaries",
                  "bt709",
                  "-color_trc",
                  "bt709",
                  path });
        } else {
            std::string f = path.substr(0, path.size() - 4), e_;
            for (char c : f) {
                e_ += c;
                if (c == '%') {
                    e_ += c;
                }
            }
            add({ "-c:v", "png", "-pix_fmt", clear ? "rgba" : "rgb24", "-compression_level", "3", "-pred",
                  "up", "-start_number", "1", "-f", "image2", e_ + "_%05d.png" });
        }
    }
    if (!p_.start(a, logPath())) {
        err =
            "ffmpeg could not be started. Keep ffmpeg.exe in the same folder as KinectAdvancedRecorder.exe.";
        return false;
    }
    w_ = w;
    h_ = h;
    fps_ = fps;
    kind_ = kind;
    clear_ = clear;
    bytes_ = kind ? (size_t)w * h * 4 : (size_t)w * h * 3 / 2;
    path_ = path;
    frames_ = 0;
    fail_ = false;
    end_ = false;
    done_ = false;
    head_ = tail_ = 0;
    G.CreateBuffers(1, &ssbo_);
    G.NamedBufferStorage(ssbo_, bytes_, nullptr, 0);
    GLbitfield f = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    for (auto& s : s_) {
        s = Slot();
        G.CreateBuffers(1, &s.buf);
        G.NamedBufferStorage(s.buf, bytes_, nullptr, f | GL_CLIENT_STORAGE_BIT);
        s.map = G.MapNamedBufferRange(s.buf, 0, bytes_, f);
    }
    active_ = true;
    th_ = std::thread([this] { writer(); });
    return true;
}

void Recorder::writer() {
    std::unique_lock<std::mutex> l(mx_);
    for (;;) {
        cv_.wait(l, [&] { return end_ || !q_.empty(); });
        if (q_.empty()) {
            l.unlock();
            code_ = p_.wait();
            done_ = true;
            return;
        }
        int i = q_.front();
        q_.pop_front();
        l.unlock();
        for (int r = 0; r < s_[i].repeat && !fail_; r++) {
            if (!p_.write(s_[i].map, bytes_)) {
                fail_ = true;
            }
        }
        l.lock();
        s_[i].state = 0;
        cv_.notify_all();
    }
}

void Recorder::poll() {
    std::lock_guard<std::mutex> l(mx_);
    while (s_[tail_].state == 1) {
        GLenum r = G.ClientWaitSync(s_[tail_].fence, 0, 0);
        if (r != GL_ALREADY_SIGNALED && r != GL_CONDITION_SATISFIED) {
            break;
        }
        G.DeleteSync(s_[tail_].fence);
        s_[tail_].fence = nullptr;
        s_[tail_].state = 2;
        q_.push_back(tail_);
        tail_ = (tail_ + 1) % N;
        cv_.notify_all();
    }
}

bool Recorder::submit(GLuint tex, int repeat, bool block) {
    if (!active_ || fail_ || end_) {
        return false;
    }
    for (;;) {
        poll();
        {
            std::lock_guard<std::mutex> l(mx_);
            if (s_[head_].state == 0) {
                break;
            }
        }
        if (!block || fail_) {
            return false;
        }
        GLsync f = nullptr;
        {
            std::lock_guard<std::mutex> l(mx_);
            if (s_[tail_].state == 1) {
                f = s_[tail_].fence;
            }
        }
        if (f) {
            G.ClientWaitSync(f, GL_SYNC_FLUSH_COMMANDS_BIT, 5000000);
        } else {
            std::unique_lock<std::mutex> l(mx_);
            cv_.wait_for(l, std::chrono::milliseconds(5));
        }
    }
    Slot& s = s_[head_];
    const GLuint pg = kind_ ? progA_ : prog_;
    G.UseProgram(pg);
    G.Uniform2i(G.GetUniformLocation(pg, "S"), w_, h_);
    if (kind_) {
        G.Uniform1i(G.GetUniformLocation(pg, "uClear"), clear_);
    }
    G.BindTextureUnit(0, tex);
    G.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, ssbo_);
    G.MemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT |
                    GL_BUFFER_UPDATE_BARRIER_BIT);
    if (kind_) {
        G.DispatchCompute((w_ + 7) / 8, (h_ + 7) / 8, 1);
    } else {
        G.DispatchCompute((w_ / 4 + 7) / 8, (h_ / 2 + 7) / 8, 1);
    }
    G.MemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    G.CopyNamedBufferSubData(ssbo_, s.buf, 0, 0, bytes_);
    G.MemoryBarrier(GL_CLIENT_MAPPED_BUFFER_BARRIER_BIT);
    s.fence = G.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    s.repeat = repeat;
    glFlush();
    {
        std::lock_guard<std::mutex> l(mx_);
        s.state = 1;
    }
    head_ = (head_ + 1) % N;
    frames_ += repeat;
    return true;
}

void Recorder::requestFinish() {
    if (!active_ || end_) {
        return;
    }
    glFinish();
    poll();
    {
        std::lock_guard<std::mutex> l(mx_);
        end_ = true;
    }
    cv_.notify_all();
}

bool Recorder::finish() {
    if (!active_) {
        return false;
    }
    requestFinish();
    th_.join();
    for (auto& s : s_) {
        if (s.fence) {
            G.DeleteSync(s.fence);
        }
        G.UnmapNamedBuffer(s.buf);
        G.DeleteBuffers(1, &s.buf);
        s = Slot();
    }
    G.DeleteBuffers(1, &ssbo_);
    active_ = false;
    end_ = false;
    q_.clear();
    if (code_) {
        fail_ = true;
    }
    return !fail_;
}

std::string Recorder::log() const {
    std::string s = plat::readText(logPath());
    return s.size() > 600 ? s.substr(s.size() - 600) : s;
}
