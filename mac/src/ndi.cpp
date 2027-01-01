#include "ndi.h"
#include "platform.h"
#include <algorithm>
#include <cmath>
#include <vector>
#ifndef _WIN32
#include <dlfcn.h>
#endif
// The few parts of the public NDI interface that are used here (layouts from Processing.NDI.Send.h /
// structs.h).
struct SendCreate {
    const char* name;
    const char* groups;
    bool clockVideo, clockAudio;
};

struct VideoFrame {
    int xres, yres;
    uint32_t fourcc;
    int rateN, rateD;
    float aspect;
    int format;
    int64_t timecode;
    uint8_t* data;
    int stride;
    const char* metadata;
    int64_t timestamp;
};

static struct {
    bool (*initialize)();
    void* (*create)(const SendCreate*);
    void (*destroy)(void*);
    void (*send)(void*, const VideoFrame*);
    int (*count)(void*, uint32_t);
    bool ok = false;
} L;

static bool load() {
    if (L.ok) {
        return true;
    }
    std::vector<std::string> p;
#ifdef _WIN32
    const std::string dll = "Processing.NDI.Lib.x64.dll";
    p.push_back(plat::exeDir() + "\\" + dll);
    for (const char* e : { "NDI_RUNTIME_DIR_V6", "NDI_RUNTIME_DIR_V5", "NDI_RUNTIME_DIR_V4" }) {
        std::string d = plat::env(e);
        if (!d.empty()) {
            p.push_back(d + (d.back() == '\\' ? "" : "\\") + dll);
        }
    }
    std::string pf = plat::env("ProgramFiles");
    if (!pf.empty()) {
        for (const char* d : { "\\NDI", "\\Derivative" }) {
            std::string f = plat::findFile(pf + d, dll, 4);
            if (!f.empty()) {
                p.push_back(f);
            }
        }
    }
    HMODULE h = nullptr;
    for (auto& f : p) {
        if (!plat::exists(f)) {
            continue;
        }
        int n = MultiByteToWideChar(CP_UTF8, 0, f.c_str(), -1, 0, 0);
        std::wstring w(n, 0);
        MultiByteToWideChar(CP_UTF8, 0, f.c_str(), -1, &w[0], n);
        if ((h = LoadLibraryExW(w.c_str(), 0, LOAD_WITH_ALTERED_SEARCH_PATH))) {
            break;
        }
    }
    auto get = [&](const char* n) {
        return (void*)GetProcAddress(h, n);
    };
#else
    std::string e = plat::env("NDI_LIB");
    void* h = e.empty() ? nullptr : dlopen(e.c_str(), RTLD_NOW);
#ifdef __APPLE__
    // The NDI runtime, the SDK, and apps that bring their own copy.
    for (const char* f :
         { "/usr/local/lib/libndi.dylib", "/usr/local/lib/libndi.6.dylib", "/usr/local/lib/libndi.5.dylib",
           "/opt/homebrew/lib/libndi.dylib", "/Library/NDI SDK for Apple/lib/macOS/libndi.dylib",
           "/Applications/NDI Video Monitor.app/Contents/Frameworks/libndi_advanced.dylib",
           "/Applications/TouchDesigner.app/Contents/Frameworks/libndi.dylib" }) {
        if (!h && plat::exists(f)) {
            h = dlopen(f, RTLD_NOW);
        }
    }
#endif
    if (!h) {
        h = dlopen("libndi.so.6", RTLD_NOW);
    }
    if (!h) {
        h = dlopen("libndi.so.5", RTLD_NOW);
    }
    auto get = [&](const char* n) {
        return dlsym(h, n);
    };
#endif
    if (!h) {
        return false;
    }
    *(void**)&L.initialize = get("NDIlib_initialize");
    *(void**)&L.create = get("NDIlib_send_create");
    *(void**)&L.destroy = get("NDIlib_send_destroy");
    *(void**)&L.send = get("NDIlib_send_send_video_v2");
    *(void**)&L.count = get("NDIlib_send_get_no_connections");
    return L.ok = L.initialize && L.create && L.destroy && L.send && L.count && L.initialize();
}

bool NdiOut::start(const std::string& name, std::string& err) {
    if (inst_) {
        return true;
    }
    if (!load()) {
        err = "NDI is not installed on this computer.";
        return false;
    }
    SendCreate c{ name.c_str(), nullptr, false, false };
    inst_ = L.create(&c);
    if (!inst_) {
        err = "NDI could not start. Is another copy of the app already sending?";
        return false;
    }
    quit_ = false;
    viewers_ = 0;
    sent_ = 0;
    due_ = 0;
    th_ = std::thread([this] { worker(); });
    return true;
}

void NdiOut::join() {
    if (!inst_) {
        return;
    }
    {
        std::lock_guard<std::mutex> l(mx_);
        quit_ = true;
    }
    cv_.notify_all();
    th_.join();
    L.destroy(inst_);
    inst_ = nullptr;
    q_.clear();
    viewers_ = 0;
}

void NdiOut::stop() {
    join();
    size(0, 0, 0, 0);
}

void NdiOut::worker() {
    for (;;) {
        int i;
        {
            std::unique_lock<std::mutex> l(mx_);
            cv_.wait_for(l, std::chrono::milliseconds(500), [&] { return quit_ || !q_.empty(); });
            if (quit_) {
                return;
            }
            if (q_.empty()) {
                l.unlock();
                viewers_ = L.count(inst_, 0);
                continue;
            }
            i = q_.front();
            q_.pop_front();
        }
        VideoFrame v{};
        v.xres = w_;
        v.yres = h_;
        v.fourcc = 'B' | 'G' << 8 | 'R' << 16 | 'X' << 24;
        v.rateN = fps_ * 1000;
        v.rateD = 1000;
        v.format = 1;
        v.timecode = INT64_MAX;
        v.data = s_[i].map;
        v.stride = w_ * 4;
        L.send(inst_, &v);
        sent_++;
        viewers_ = L.count(inst_, 0);
        s_[i].state = 0;
    }
}

// (Re)builds the shrink chain and read-back buffers. The sender thread must be idle, so wait for frames in
// flight.
void NdiOut::size(int w, int h, int sw, int sh) {
    if (w == w_ && h == h_ && sw == srcW_ && sh == srcH_) {
        return;
    }
    if (inst_) {
        {
            std::lock_guard<std::mutex> l(mx_);
            for (int i : q_) {
                s_[i].state = 0;
            }
            q_.clear();
        }
        for (auto& s : s_) {
            while (s.state == 2) {
                plat::sleepMs(1);
            }
        }
    }
    for (auto& s : s_) {
        if (s.fence) {
            G.DeleteSync(s.fence);
            s.fence = nullptr;
        }
        if (s.buf) {
            G.UnmapNamedBuffer(s.buf);
            G.DeleteBuffers(1, &s.buf);
            s.buf = 0;
            s.map = nullptr;
        }
        s.state = 0;
    }
    for (auto& t : tx_) {
        if (t) {
            glDeleteTextures(1, &t);
            t = 0;
        }
    }
    next_ = oldest_ = 0;
    w_ = w;
    h_ = h;
    srcW_ = sw;
    srcH_ = sh;
    if (!w) {
        return;
    }
#ifdef KAR_MAC
    const GLbitfield f = GL_MAP_READ_BIT, keep = 0;
#else
    const GLbitfield f = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT,
                     keep = f | GL_CLIENT_STORAGE_BIT;
#endif
    for (auto& s : s_) {
        G.CreateBuffers(1, &s.buf);
        G.NamedBufferStorage(s.buf, (GLsizeiptr)w * h * 4, nullptr, keep);
        s.map = (uint8_t*)G.MapNamedBufferRange(s.buf, 0, (GLsizeiptr)w * h * 4, f);
    }
}

void NdiOut::frame(GLuint tex, int w, int h, int maxH, int fps, double now) {
    if (!inst_ || !tex || w < 16 || h < 16) {
        return;
    }
    // Hand finished read-backs to the sender, oldest first.
    while (s_[oldest_].state == 1 && s_[oldest_].fence) {
        GLenum r = G.ClientWaitSync(s_[oldest_].fence, 0, 0);
        if (r != GL_ALREADY_SIGNALED && r != GL_CONDITION_SATISFIED) {
            break;
        }
        G.DeleteSync(s_[oldest_].fence);
        s_[oldest_].fence = nullptr;
#ifdef KAR_MAC
        G.fetch(s_[oldest_].buf);
#endif
        s_[oldest_].state = 2;
        {
            std::lock_guard<std::mutex> l(mx_);
            q_.push_back(oldest_);
        }
        cv_.notify_one();
        oldest_ = (oldest_ + 1) % N;
    }
    if (now < due_ - .002) {
        return;
    }
    due_ = std::max(due_ + 1. / fps, now - 1. / fps);
    fps_ = fps;
    int lim = maxH > 0 ? maxH : 100000,
        sh = std::min(w, h) > lim ? (int)std::lround((double)h * lim / std::min(w, h)) : h,
        sw = std::min(w, h) > lim ? (int)std::lround((double)w * lim / std::min(w, h)) : w;
    sw &= ~1;
    sh &= ~1;
    size(sw, sh, w, h);
    Slot& s = s_[next_];
    if (s.state != 0) {
        return; // the network is behind: skip this one
    }
    auto fb = [](GLuint& f, GLuint t) {
        if (!f) {
            G.CreateFramebuffers(1, &f);
        }
        G.NamedFramebufferTexture(f, GL_COLOR_ATTACHMENT0, t, 0);
    };
    auto mk = [](int a, int b) {
        GLuint t;
        G.CreateTextures(GL_TEXTURE_2D, 1, &t);
        G.TextureStorage2D(t, 1, GL_RGBA8, a, b);
        return t;
    };
    fb(fbSrc_, tex);
    GLuint src = fbSrc_;
    int a = w, b = h, k = 1;
    for (; k < 4 && a / 2 >= sw && b / 2 >= sh && (a / 2 > sw || b / 2 > sh); k++) {
        if (!tx_[k]) {
            tx_[k] = mk(a / 2, b / 2);
            fb(fb_[k], tx_[k]);
        }
        G.BlitNamedFramebuffer(src, fb_[k], 0, 0, a, b, 0, 0, a / 2, b / 2, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        src = fb_[k];
        a /= 2;
        b /= 2;
    }
    if (!tx_[0]) {
        tx_[0] = mk(sw, sh);
        fb(fb_[0], tx_[0]);
    }
    G.BlitNamedFramebuffer(src, fb_[0], 0, 0, a, b, 0, sh, sw, 0, GL_COLOR_BUFFER_BIT,
                           a == sw && b == sh ? GL_NEAREST : GL_LINEAR); // NDI counts lines from the top
    G.BindFramebuffer(GL_READ_FRAMEBUFFER, fb_[0]);
    G.BindBuffer(GL_PIXEL_PACK_BUFFER, s.buf);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, sw, sh, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    G.BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    G.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    s.fence = G.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    s.state = 1;
    next_ = (next_ + 1) % N;
}
