// Real-time 3D scanning: every depth frame is lined up with the model so far and averaged into it (a signed
// distance volume on the GPU).
#pragma once
#include "gl.h"
#include "pose.h"
#include <atomic>

// metres, sensor axes: x left, y up, z away
struct Mesh {
    std::vector<V3> v, n;
    std::vector<uint8_t> c;
    std::vector<uint32_t> i;
};

// detail: 128, 256, 384 cells a side
struct ScanSetup {
    float size = .6f, distance = .9f, side = 0, height = 0;
    int detail = 1;
    bool color = true;
    bool still = false; // neither the Kinect nor the object moves
};

class Scanner {
public:
    enum State { Off, Scanning, Paused, Done };

    ~Scanner() {
        if (th_.joinable()) {
            th_.join();
        }
    }

    const char* init();
    void setCalib(const Calib& c);
    bool start(const ScanSetup& s);
    void clear();

    void pause(bool p) {
        if (state_ == Scanning || state_ == Paused) {
            state_ = p ? Paused : Scanning;
        }
    }

    void finish() {
        if (state_ == Scanning || state_ == Paused) {
            state_ = Done;
        }
    }

    void resume() {
        if (state_ == Done) {
            state_ = Scanning;
        }
    }

    State state() const { return state_; }

    bool on() const { return state_ != Off; }

    bool lost() const { return lost_ > 2; }

    int frames() const { return used_; }

    const Pose& pose() const { return pose_; }

    float fit() const { return fit_; }

    V3 center() const { return c_; }

    float size() const { return size_; }

    float cell() const { return size_ / n_; }

    // tDepth, tColor (YUY2 pairs), tCol (color lookup) are the renderer's textures, already holding this
    // frame.
    void frame(const uint16_t* depth, GLuint tDepth, GLuint tColor, GLuint tCol, bool hasColor);
    void draw(const float* vp, V3 eye, bool mirror,
              int look); // into the bound framebuffer; look: 0 color, 1 clay, 2 normals
    // Export runs in the background: PLY, OBJ, STL or GLB by the file's ending.
    void save(const std::string& path, bool onlyBiggest, int smooth);

    bool saving() const { return saving_; }

    bool takeResult(std::string& msg, bool& ok);
    Mesh mesh(bool onlyBiggest, int smooth);
    static Mesh extract(const std::vector<float>& tw, const std::vector<uint8_t>& col, int n, V3 org,
                        float cell, bool onlyBiggest, int smooth);
    static bool write(const std::string& path, const Mesh& m, std::string& err);

private:
    void integrate(GLuint d, GLuint col, GLuint map, bool hasColor);
    void predict();
    bool read(std::vector<float>& tw, std::vector<uint8_t>& c);
    GLuint vol_ = 0, colV_ = 0, tInv_ = 0, tRay_ = 0, mapP_ = 0, mapN_ = 0, integ_ = 0, cast_ = 0, view_ = 0,
           vao_ = 0;
    GLuint nextVol_ = 0, nextColV_ = 0; // only on a Mac, see scan.cpp
    int n_ = 256;
    float size_ = .6f, trunc_ = .01f, fit_ = 0;
    V3 c_, org_;
    Calib cal_;
    Inverse inv_;
    Pose pose_, vel_;
    State state_ = Off;
    int used_ = 0, lost_ = 0;
    Surface cur_, model_;
    bool color_ = true, still_ = false;
    std::thread th_;
    std::atomic<bool> saving_{ false }, ready_{ false };
    std::string res_;
    bool resOk_ = false;
};
