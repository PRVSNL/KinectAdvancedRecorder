// NDI output: shares the rendered view on the local network (TouchDesigner, OBS, phone viewers).
// The NDI library is not shipped. It is loaded from the NDI runtime, NDI Tools or TouchDesigner if one is
// installed.
#pragma once
#include "gl.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

class NdiOut {
public:
    ~NdiOut() { join(); }

    bool start(const std::string& name, std::string& err);
    void stop();

    bool on() const { return inst_ != nullptr; }

    int viewers() const { return viewers_; }

    long long sent() const { return sent_; }

    // Call once per drawn frame. Shrinks the picture to at most maxH lines, reads it back without stalling
    // and sends it from a thread.
    bool due(double now) const { return inst_ && now >= due_ - .002; }

    void frame(GLuint tex, int w, int h, int maxH, int fps, double now);

private:
    void join();
    void size(int w, int h, int sw, int sh);
    void worker();

    // 0 free, 1 on the GPU, 2 being sent
    struct Slot {
        GLuint buf = 0;
        uint8_t* map = nullptr;
        GLsync fence = nullptr;
        std::atomic<int> state{ 0 };
    };

    static constexpr int N = 4;
    Slot s_[N];
    int next_ = 0, oldest_ = 0, w_ = 0, h_ = 0, srcW_ = 0, srcH_ = 0, fps_ = 30;
    double due_ = 0;
    GLuint fbSrc_ = 0, fb_[4] = {}, tx_[4] = {};
    void* inst_ = nullptr;
    std::thread th_;
    std::mutex mx_;
    std::condition_variable cv_;
    std::deque<int> q_;
    bool quit_ = false;
    std::atomic<int> viewers_{ 0 };
    std::atomic<long long> sent_{ 0 };
};
