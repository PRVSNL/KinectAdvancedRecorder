// "Gimbal": follows a picked spot (or a head) through the recording so the camera can stay on it.
#pragma once
#include "live.h"
#include "render.h"
#include <functional>

// Follows a small patch from frame to frame using its infrared texture and its relief.
class PatchTracker {
public:
    bool start(const uint16_t* depth, const uint16_t* ir, const Calib& c, V3 p, float radius);
    bool step(const uint16_t* depth, const uint16_t* ir,
              const Calib& c); // false = lost this frame (position is held)

    V3 pos() const { return pos_; }

    float score() const { return score_; }

private:
    static constexpr int G = 19, N = G * G;

    struct Patch {
        float ir[N], dz[N];
        bool ok[N];
    };

    bool sample(const uint16_t* d, const uint16_t* ir, float u, float v, float z, Patch& p) const;
    float compare(const Patch& a, const Patch& b) const;
    float u_ = 0, v_ = 0, z_ = 1, r_ = .15f, du_ = 0, dv_ = 0, score_ = 0;
    int miss_ = 0;
    bool useIr_ = false;
    Patch ref_{}, cur_{};
    V3 pos_;
};

// Runs over the whole file in the background, forwards and backwards from the picked frame.
class TrackJob {
public:
    ~TrackJob() { stop(); }

    void start(XefFile* f, const Calib& c, int frame, V3 p, float radius, bool head);
    void stop();
    bool
    at(XefFile& f, double t, float smooth, V3& out,
       const std::function<V3(int, V3)>* turn = nullptr); // smoothed with no lag, because the future is known

    bool active() const { return on_; }

    float progress() const { return n_ ? (float)done_ / n_ : 0; }

    bool finished() const { return fin_; }

    bool sureAt(int i);

private:
    void run();
    XefFile* f_ = nullptr;
    Calib c_;
    int i0_ = 0, n_ = 0;
    V3 p0_;
    float r_ = .15f;
    bool head_ = false, on_ = false;
    std::atomic<int> done_{ 0 };
    std::atomic<bool> stop_{ false }, fin_{ false };
    std::thread th_;
    std::mutex mx_;
    std::vector<V3> pos_;
    std::vector<uint8_t> st_;
    std::vector<double> time_; // st: 0 unknown, 1 held, 2 found
};

int nearestBody(const BodyFrameRec& b, V3 p); // -1 if nobody is tracked
