// GPU frame -> NV12 (compute shader) -> async readback -> ffmpeg hardware encoder -> MP4
#pragma once
#include "gl.h"
#include "platform.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

struct Encoder {
    std::string id, label;
    bool hevc, gpu;
};

class EncoderList { // finds out which encoders really work on this PC
public:
    ~EncoderList() {
        if (th_.joinable()) {
            th_.join();
        }
    }

    void probe();

    bool ready() const { return ready_; }

    std::vector<Encoder> list;
    std::string ffmpeg;

private:
    std::thread th_;
    std::atomic<bool> ready_{ false };
};

enum RecordingKind { kVideoFile, kProResFile, kPngFiles };

class Recorder {
public:
    ~Recorder() {
        if (active_) {
            finish();
        }
    }

    bool
    start(const std::string& ffmpeg, const Encoder& e, const std::string& path, int w, int h, int fps,
          int quality, std::string& err, int kind = 0,
          bool clear = false); // kind: 0 video, 1 ProRes 4444, 2 PNG pictures; clear: see-through background
    // Queue the texture as `repeat` consecutive video frames. false = all buffers busy (only when !block).
    bool submit(GLuint tex, int repeat, bool block);
    void poll();
    void requestFinish(); // stop accepting frames; ffmpeg finalises in the background

    bool finalizing() const { return end_; }

    bool done() const { return done_; }

    bool finish(); // blocks until closed; true when the MP4 is good

    bool active() const { return active_; }

    bool failed() const { return fail_; }

    long long frames() const { return frames_; }

    int fps() const { return fps_; }

    const std::string& path() const { return path_; }

    int kind() const { return kind_; }

    std::string log() const;

private:
    void writer();

    // 0 free 1 on GPU 2 writing
    struct Slot {
        GLuint buf = 0;
        void* map = nullptr;
        GLsync fence = nullptr;
        int repeat = 1;
        int state = 0;
    };

    static constexpr int N = 8;
    Slot s_[N];
    int head_ = 0, tail_ = 0;
    GLuint prog_ = 0, progA_ = 0, ssbo_ = 0;
    int kind_ = 0;
    bool clear_ = false;
    size_t bytes_ = 0;
    int w_ = 0, h_ = 0, fps_ = 30;
    plat::Process p_;
    std::thread th_;
    std::mutex mx_;
    std::condition_variable cv_;
    std::deque<int> q_;
    std::atomic<bool> end_{ false }, done_{ false };
    int code_ = 0;
    std::atomic<bool> fail_{ false };
    bool active_ = false;
    long long frames_ = 0;
    std::string path_;
};
