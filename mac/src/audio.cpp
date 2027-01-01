#include "audio.h"
#include "platform.h"
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_NO_MP3
#define MA_NO_FLAC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#include "../third_party/miniaudio/miniaudio.h"
#pragma GCC diagnostic pop

static void header(uint8_t* h, uint32_t bytes) {
    memcpy(h, "RIFF", 4);
    uint32_t v = bytes + 36;
    memcpy(h + 4, &v, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    v = 16;
    memcpy(h + 16, &v, 4);
    uint16_t s = 1;
    memcpy(h + 20, &s, 2);
    s = 2;
    memcpy(h + 22, &s, 2);
    v = Audio::RATE;
    memcpy(h + 24, &v, 4);
    v = Audio::RATE * 4;
    memcpy(h + 28, &v, 4);
    s = 4;
    memcpy(h + 32, &s, 2);
    s = 16;
    memcpy(h + 34, &s, 2);
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &bytes, 4);
}

struct Audio::Take {
    bool heard = false, end = false, ok = true;
    double first = 0;
    uint64_t frames = 0;
    std::string path;
    plat::OutFile f;
    std::vector<int16_t> q;
    std::mutex mx;
    std::condition_variable cv;
    std::thread th;

    void push(const float* s, uint32_t n, double now) {
        {
            std::lock_guard<std::mutex> l(mx);
            if (end) {
                return;
            }
            if (first == 0) {
                first = now - (double)n / RATE;
            }
            size_t o = q.size();
            q.resize(o + n * 2);
            for (uint32_t i = 0; i < n * 2; i++) {
                q[o + i] = (int16_t)std::lround(std::max(-1.f, std::min(1.f, s[i])) * 32767);
            }
            frames += n;
        }
        cv.notify_one();
    }

    void run() {
        std::vector<int16_t> b;
        for (;;) {
            bool e;
            {
                std::unique_lock<std::mutex> l(mx);
                cv.wait_for(l, std::chrono::milliseconds(200), [&] { return end || q.size() > 9600; });
                b.swap(q);
                e = end;
            }
            if (!b.empty() && !f.write(b.data(), b.size() * 2)) {
                ok = false;
            }
            b.clear();
            if (e) {
                return;
            }
        }
    }
};

struct Audio::Impl {
    ma_context ctx{};
    bool have = false;
    ma_device in{}, out{};
    ma_pcm_rb ring{};
    bool ringOk = false, primed = false;
    std::mutex mx;
    std::vector<std::weak_ptr<Take>> takes;
    std::atomic<float> peak{ 0 };
    std::atomic<bool> gone{ false };
    Audio* a = nullptr;
    std::atomic<bool> closing{ false };
    std::mutex tm;
    std::shared_ptr<std::vector<int16_t>> track;
    int64_t pos = 0;
    bool playing = false;
    float fade = 0;

    void give(const float* s, uint32_t n, bool heard) {
        double now = plat::now();
        std::lock_guard<std::mutex> l(mx);
        for (auto& w : takes) {
            if (auto t = w.lock()) {
                if (t->heard == heard) {
                    t->push(s, n, now);
                }
            }
        }
    }

    static void onIn(ma_device* d, void*, const void* src, ma_uint32 n) {
        Impl* p = (Impl*)d->pUserData;
        const float* s = (const float*)src;
        if (!s) {
            return;
        }
        static thread_local std::vector<float> b;
        b.resize(n * 2);
        float g = p->a->gain, m = 0;
        // rounds off peaks instead of cracking
        for (uint32_t i = 0; i < n * 2; i++) {
            float x = s[i] * g;
            float y = std::fabs(x);
            m = std::max(m, y);
            b[i] = y > .9f ? std::copysign(.9f + .1f * std::tanh((y - .9f) * 6), x) : x;
        }
        float o = p->peak;
        if (m > o) {
            p->peak = m;
        }
        p->give(b.data(), n, false);
        if (p->a->listen && p->ringOk) {
            uint32_t left = n, off = 0;
            while (left) {
                ma_uint32 k = left;
                void* w;
                if (ma_pcm_rb_acquire_write(&p->ring, &k, &w) != MA_SUCCESS || !k) {
                    break;
                }
                memcpy(w, &b[off * 2], k * 8);
                ma_pcm_rb_commit_write(&p->ring, k);
                left -= k;
                off += k;
            }
        }
    }

    static void onOut(ma_device* d, void* dst, const void*, ma_uint32 n) {
        Impl* p = (Impl*)d->pUserData;
        float* o = (float*)dst;
        memset(o, 0, n * 8);
        float v = p->a->volume;
        {
            std::lock_guard<std::mutex> l(p->tm);
            if (p->track && (p->playing || p->fade > 0)) {
                const auto& t = *p->track;
                static thread_local std::vector<float> h;
                h.assign(n * 2, 0.f);
                int64_t N = (int64_t)t.size() / 2;
                for (uint32_t i = 0; i < n; i++, p->pos++) {
                    p->fade = std::max(0.f, std::min(1.f, p->fade + (p->playing ? .004f : -.004f)));
                    if (p->pos >= 0 && p->pos < N) {
                        for (int c = 0; c < 2; c++) {
                            h[i * 2 + c] = t[p->pos * 2 + c] / 32768.f * p->fade;
                        }
                    }
                }
                for (uint32_t i = 0; i < n * 2; i++) {
                    o[i] += h[i] * v;
                }
                p->give(h.data(), n, true);
            }
        }
        if (p->a->listen && p->ringOk) {
            ma_uint32 have = ma_pcm_rb_available_read(&p->ring),
                      want = std::max<ma_uint32>(n, 480) + 720; // about 25 ms in reserve
            if (!p->primed && have >= want) {
                p->primed = true;
            }
            if (have > want + 3600) {
                ma_pcm_rb_seek_read(&p->ring, have - want); // fell behind: jump back to live
            }
            if (p->primed) {
                uint32_t left = n, off = 0;
                while (left) {
                    ma_uint32 k = left;
                    void* r;
                    if (ma_pcm_rb_acquire_read(&p->ring, &k, &r) != MA_SUCCESS || !k) {
                        p->primed = false;
                        break;
                    }
                    const float* s = (const float*)r;
                    for (uint32_t i = 0; i < k * 2; i++) {
                        o[off * 2 + i] += s[i] * v;
                    }
                    ma_pcm_rb_commit_read(&p->ring, k);
                    left -= k;
                    off += k;
                }
            }
        } else {
            p->primed = false;
        }
        for (uint32_t i = 0; i < n * 2; i++) {
            o[i] = std::max(-1.f, std::min(1.f, o[i]));
        }
    }

    static void onNote(const ma_device_notification* n) {
        Impl* p = (Impl*)n->pDevice->pUserData;
        if (n->type == ma_device_notification_type_stopped && !p->closing) {
            p->gone = true;
        }
    }

    bool find(bool capture, const std::string& name, ma_device_id& id, std::string& got) {
        ma_device_info *o, *i;
        ma_uint32 no, ni;
        if (ma_context_get_devices(&ctx, &o, &no, &i, &ni) != MA_SUCCESS) {
            return false;
        }
        ma_device_info* l = capture ? i : o;
        ma_uint32 n = capture ? ni : no;
        int best = -1;
        for (ma_uint32 k = 0; k < n; k++) {
            if (!name.empty() ? name == l[k].name : capture && isKinect(l[k].name)) {
                best = (int)k;
                break;
            }
        }
        if (best < 0 && name.empty()) {
            for (ma_uint32 k = 0; k < n; k++) {
                if (l[k].isDefault) {
                    best = (int)k;
                }
            }
        }
        if (best < 0 && name.empty() && n) {
            best = 0;
        }
        if (best < 0) {
            return false;
        }
        id = l[best].id;
        got = l[best].name;
        return true;
    }

    static bool isKinect(const char* s) { return strstr(s, "Xbox NUI") || strstr(s, "Kinect"); }
};

Audio::Audio() : p_(new Impl) {
    p_->a = this;
}

void Audio::init() {
    if (p_->have) {
        return;
    }
    ma_context_config c = ma_context_config_init();
    c.threadPriority = ma_thread_priority_realtime;
    p_->have = ma_context_init(nullptr, 0, &c, &p_->ctx) == MA_SUCCESS;
    p_->ringOk = ma_pcm_rb_init(ma_format_f32, 2, RATE / 2, nullptr, nullptr, &p_->ring) == MA_SUCCESS;
}

Audio::~Audio() {
    closeMic();
    closeOut();
    if (p_->ringOk) {
        ma_pcm_rb_uninit(&p_->ring);
    }
    if (p_->have) {
        ma_context_uninit(&p_->ctx);
    }
}

void Audio::refresh() {
    ins.clear();
    outs.clear();
    if (!p_->have) {
        return;
    }
    ma_device_info *o, *i;
    ma_uint32 no, ni;
    if (ma_context_get_devices(&p_->ctx, &o, &no, &i, &ni) != MA_SUCCESS) {
        return;
    }
    for (ma_uint32 k = 0; k < ni; k++) {
        ins.push_back({ i[k].name, Impl::isKinect(i[k].name), !!i[k].isDefault });
    }
    for (ma_uint32 k = 0; k < no; k++) {
        outs.push_back({ o[k].name, false, !!o[k].isDefault });
    }
}

bool Audio::openMic(const std::string& name, std::string& err) {
    closeMic();
    ma_device_id id;
    if (!p_->have || !p_->find(true, name, id, micName_)) {
        err = name.empty() ? "No microphone was found." : "The microphone \"" + name + "\" is not connected.";
        return false;
    }
    ma_device_config c = ma_device_config_init(ma_device_type_capture);
    c.capture.pDeviceID = &id;
    c.capture.format = ma_format_f32;
    c.capture.channels = 2;
    c.sampleRate = RATE;
    c.periodSizeInMilliseconds = 10;
    c.dataCallback = Impl::onIn;
    c.notificationCallback = Impl::onNote;
    c.pUserData = p_.get();
    ma_result r = ma_device_init(&p_->ctx, &c, &p_->in);
    if (r == MA_SUCCESS && (r = ma_device_start(&p_->in)) != MA_SUCCESS) {
        ma_device_uninit(&p_->in);
    }
    if (r != MA_SUCCESS) {
        err = r == MA_ACCESS_DENIED
#ifdef KAR_MAC
            ? "macOS does not let this app use the microphone. Turn it on in System Settings > Privacy & "
              "Security > "
              "Microphone."
#else
            ? "Windows does not let apps use the microphone. Turn on Settings > Privacy & security > "
              "Microphone > Let desktop apps access your microphone."
#endif
            : "The microphone \"" + micName_ + "\" could not start. Another program may be holding it.";
        return false;
    }
    p_->gone = false;
    return micOn_ = true;
}

void Audio::closeMic() {
    if (!micOn_) {
        return;
    }
    p_->closing = true;
    ma_device_uninit(&p_->in);
    p_->closing = false;
    micOn_ = false;
    p_->peak = 0;
}

bool Audio::openOut(const std::string& name, std::string& err) {
    closeOut();
    ma_device_id id;
    std::string got;
    if (!p_->have || !p_->find(false, name, id, got)) {
        err = name.empty() ? "No headphones or speakers were found." : "\"" + name + "\" is not connected.";
        return false;
    }
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.pDeviceID = &id;
    c.playback.format = ma_format_f32;
    c.playback.channels = 2;
    c.sampleRate = RATE;
    c.periodSizeInMilliseconds = 10;
    c.dataCallback = Impl::onOut;
    c.notificationCallback = Impl::onNote;
    c.pUserData = p_.get();
    ma_result r = ma_device_init(&p_->ctx, &c, &p_->out);
    if (r == MA_SUCCESS && (r = ma_device_start(&p_->out)) != MA_SUCCESS) {
        ma_device_uninit(&p_->out);
    }
    if (r != MA_SUCCESS) {
        err = "\"" + got + "\" could not start playing.";
        return false;
    }
    p_->gone = false;
    return outOn_ = true;
}

void Audio::closeOut() {
    if (!outOn_) {
        return;
    }
    p_->closing = true;
    ma_device_uninit(&p_->out);
    p_->closing = false;
    outOn_ = false;
    p_->primed = false;
}

bool Audio::dropped() {
    return p_->gone.exchange(false);
}

float Audio::level() {
    float v = p_->peak;
    p_->peak = v * .85f;
    return v;
}

std::shared_ptr<Audio::Take> Audio::begin(const std::string& wav, bool heard, std::string& err) {
    auto t = std::make_shared<Take>();
    t->path = wav;
    t->heard = heard;
    if (!t->f.open(wav)) {
        err = "The sound file could not be created.";
        return nullptr;
    }
    uint8_t h[44];
    header(h, 0);
    t->ok = t->f.write(h, 44);
    Take* q = t.get();
    t->th = std::thread([q] { q->run(); });
    std::lock_guard<std::mutex> l(p_->mx);
    auto& v = p_->takes;
    v.erase(std::remove_if(v.begin(), v.end(), [](auto& w) { return w.expired(); }), v.end());
    v.push_back(t);
    return t;
}

bool Audio::end(std::shared_ptr<Take>& t, double& start, double& seconds) {
    if (!t) {
        return false;
    }
    {
        std::lock_guard<std::mutex> l(t->mx);
        t->end = true;
    }
    t->cv.notify_all();
    t->th.join();
    start = t->first;
    seconds = (double)t->frames / RATE;
    uint32_t n = (uint32_t)std::min<uint64_t>(t->frames * 4, 0xFFFFFF00u), v = n + 36;
    bool ok = t->ok && t->f.writeAt(4, &v, 4) && t->f.writeAt(40, &n, 4);
    ok = t->f.close() && ok && t->frames > 0;
    t.reset();
    return ok;
}

bool Audio::loadTrack(const std::string& wav) {
    dropTrack();
    std::vector<uint8_t> b;
    if (!plat::exists(wav) || !plat::readFile(wav, b) || b.size() < 48) {
        return false;
    }
    ma_decoder_config c = ma_decoder_config_init(ma_format_s16, 2, RATE);
    ma_decoder d;
    if (ma_decoder_init_memory(b.data(), b.size(), &c, &d) != MA_SUCCESS) {
        return false;
    }
    auto t = std::make_shared<std::vector<int16_t>>();
    std::vector<int16_t> x(48000 * 2);
    for (;;) {
        ma_uint64 n = 0;
        ma_decoder_read_pcm_frames(&d, x.data(), 48000, &n);
        if (!n) {
            break;
        }
        t->insert(t->end(), x.begin(), x.begin() + (size_t)n * 2);
    }
    ma_decoder_uninit(&d);
    if (t->empty()) {
        return false;
    }
    track_ = t;
    std::lock_guard<std::mutex> l(p_->tm);
    p_->track = t;
    p_->pos = 0;
    p_->playing = false;
    p_->fade = 0;
    return true;
}

void Audio::dropTrack() {
    track_.reset();
    std::lock_guard<std::mutex> l(p_->tm);
    p_->track.reset();
    p_->playing = false;
}

double Audio::trackSeconds() const {
    return track_ ? track_->size() / 2 / (double)RATE : 0;
}

void Audio::play(double t, bool on) {
    std::lock_guard<std::mutex> l(p_->tm);
    if (!p_->track) {
        return;
    }
    int64_t w = (int64_t)(t * RATE);
    if (on && (!p_->playing || std::llabs(p_->pos - w) > RATE / 8)) {
        if (std::llabs(p_->pos - w) > RATE / 50) {
            p_->pos = w;
        }
    }
    p_->playing = on;
}

bool Audio::shift(const std::string& wav, double s) {
    std::vector<uint8_t> b;
    if (!plat::readFile(wav, b) || b.size() < 44) {
        return false;
    }
    int64_t n = (int64_t)std::lround(s * RATE) * 4;
    std::vector<uint8_t> o(44);
    if (n > 0) {
        o.resize(44 + (size_t)n, 0);
    }
    size_t from = 44 + (size_t)std::min<int64_t>(std::max<int64_t>(-n, 0), (int64_t)b.size() - 44);
    o.insert(o.end(), b.begin() + from, b.end());
    header(o.data(), (uint32_t)(o.size() - 44));
    return plat::writeFile(wav, o.data(), o.size());
}
