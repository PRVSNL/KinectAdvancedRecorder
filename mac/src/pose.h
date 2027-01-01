// Works out how the sensor itself moves, by lining up each depth frame with an earlier one (ICP).
// Used by the gimbal (hold the scene still while the Kinect turns) and by the 3D scanner.
#pragma once
#include "live.h"
#include "render.h"
#include <functional>

struct Pose { // sensor -> world:  w = R p + t
    float R[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    V3 t;

    V3 rot(V3 p) const {
        return { R[0] * p.x + R[1] * p.y + R[2] * p.z, R[3] * p.x + R[4] * p.y + R[5] * p.z,
                 R[6] * p.x + R[7] * p.y + R[8] * p.z };
    }

    V3 unrot(V3 p) const {
        return { R[0] * p.x + R[3] * p.y + R[6] * p.z, R[1] * p.x + R[4] * p.y + R[7] * p.z,
                 R[2] * p.x + R[5] * p.y + R[8] * p.z };
    }

    V3 operator*(V3 p) const { return rot(p) + t; }

    Pose operator*(const Pose& b) const;
    Pose inverse() const;
    float angle() const; // angle in degrees
    void euler(float& yaw, float& pitch, float& roll) const;
    static Pose fromEuler(float yaw, float pitch, float roll);
    static Pose mix(const Pose& a, const Pose& b, float f);
};

// Pixel lookup for any viewing direction, including lens distortion: the reverse of Calib::ray.
struct Inverse {
    static constexpr int N = 256;
    float span = 1.1f;
    std::vector<float> px;
    void build(const Calib& c);
    bool at(float x, float y, float& u, float& v) const;
};

// Points and normals on a half-size grid (256 x 212), in the sensor's own frame.
struct Surface {
    static constexpr int W = DW / 2, H = DH / 2;
    std::vector<V3> p, n;
    void fromDepth(const uint16_t* d, const Calib& c, float zmin, float zmax);
    int count() const;
};

// share of points that fit, their rms distance (m)
struct IcpResult {
    bool ok = false;
    float inliers = 0, error = 0;
};

// Refines `pose` (sensor -> world) so that `cur` lies on `ref`, a surface seen from `refPose`; ref is given
// in world coordinates.
IcpResult align(const Surface& cur, const Surface& ref, const Pose& refPose, const Inverse& inv, Pose& pose,
                float reach, const std::function<bool(V3)>* keep = nullptr);

class MotionTracker { // whole-room motion against a few remembered views, so it does not drift when you turn
                      // back
public:
    void reset() {
        keys_.clear();
        last_ = Pose();
        vel_ = Pose();
        lost_ = 0;
    }

    void setCalib(const Calib& c) {
        calib_ = &c;
        inv_.build(c);
        reset();
    }

    bool step(const uint16_t* depth); // false = could not follow this frame (the last pose is kept)

    const Pose& pose() const { return last_; }

    bool lost() const { return lost_ > 3; }

private:
    struct Key {
        Pose pose;
        Surface s;
    };

    std::vector<Key> keys_;
    const Calib* calib_ = nullptr;
    Inverse inv_;
    Pose last_, vel_;
    int lost_ = 0, use_ = 0;
    Surface cur_;
};

class MotionJob { // the same over a whole recording, in the background
public:
    ~MotionJob() { stop(); }

    void start(XefFile* f, const Calib& c);
    void stop();

    bool active() const { return on_; }

    bool finished() const { return fin_; }

    float progress() const { return n_ ? (float)done_ / n_ : 0; }

    bool at(XefFile& f, double t, Pose& p);
    bool frame(int i, Pose& p);

private:
    XefFile* f_ = nullptr;
    Calib c_;
    int n_ = 0;
    bool on_ = false;
    std::atomic<bool> stop_{ false }, fin_{ false };
    std::atomic<int> done_{ 0 };
    std::thread th_;
    std::mutex mx_;
    std::vector<Pose> p_;
};
