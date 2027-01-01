#pragma once
#include <functional>
#include "gl.h"
#include "live.h"
#include <cmath>

struct V3 {
    float x = 0, y = 0, z = 0;
};

inline V3 operator+(V3 a, V3 b) {
    return { a.x + b.x, a.y + b.y, a.z + b.z };
}

inline V3 operator-(V3 a, V3 b) {
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}

inline V3 operator*(V3 a, float s) {
    return { a.x * s, a.y * s, a.z * s };
}

inline float dot(V3 a, V3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline V3 cross(V3 a, V3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

inline V3 norm(V3 a) {
    float l = std::sqrt(dot(a, a));
    return l > 0 ? a * (1 / l) : a;
}

struct Camera { // orbit camera, metres / degrees
    V3 target{ 0, 0, 2 };
    float yaw = 0, pitch = 0, dist = 2, fov = 57.2958f, roll = 0;

    V3 forward() const {
        float y = yaw * .0174533f, p = pitch * .0174533f;
        return { std::sin(y) * std::cos(p), -std::sin(p), std::cos(y) * std::cos(p) };
    }

    V3 eye() const { return target - forward() * dist; }

    void axes(V3& r, V3& u) const;
    void matrix(float aspect, float* m) const;
};

struct Look {
    int color = 0; // 0 camera, 1 depth gradient, 2 infrared, 3 solid, 4 body index, 5 grey ramp, 6 color
                   // ramp, 7 surface normal, 8 distance fade
    bool surface = false, crisp = false,
         flat = false; // triangle mesh; hard unfiltered pixels; 2D sensor image
    int sizeMode = 0;
    float size = 1.2f, sizeMm = 4, sizePx = 2;
    int points = 1;
    float density = 1, scatter = 0,
          soft = 0; /* points per sensor pixel; share kept; grid jitter; see-through soft dots */
    bool round = true;
    float opacity = 1;
    float solid[3] = { 1, 1, 1 }, bg[3] = { 0, 0, 0 };
    float gradNear[3] = { 1, .62f, .25f }, gradFar[3] = { .1f, .35f, 1 };
    bool turbo = false;
    float exposure = 1, contrast = 1, saturation = 1, irAmp = 1, irGamma = .32f;
    float edge = 60, smooth = 0, shade = 0, lightX = .35f, gap = .2f, edl = .35f;
    float fade = .5f, fadeStart = 1;
    bool fadeAuto = true;                        // light that falls off behind the nearest thing
    float fringe = 0, trail = 0, trailMix = .6f; // color fringe in px, afterimage in seconds and strength
    float zmin = .5f, zmax = 4.5f, xmin = -4, xmax = 4, ymin = -3, ymax = 3;
    float offX = 0, offY = 0;
    bool mirror = true, people = false, hideUncolored = true, noGhost = true;
};

class Renderer {
public:
    const char* init(); // null on success
    void setCalib(const Calib& c);
    void
    upload(const Frame& f,
           const uint8_t* depth = nullptr); // depth: used instead of the frame's own (background removed)
    // A second Kinect, drawn into the same scene.
    void setCalib2(const Calib& c);
    void upload2(const Frame& f, const uint8_t* depth = nullptr);

    void clear2() { b_.hd = b_.hc = b_.hi = b_.hb = false; }

    bool has2() const { return b_.hd; }
    const struct Pose* pose2 = nullptr;
    bool show1 = true, show2 = false;
    float nearZ2 = 1;
    // Motion between two depth frames: `mix` 0 shows the uploaded frame, towards 1 its points move to where
    // they are in the next one.
    void setNext(const Frame& f, const uint8_t* depth = nullptr);
    float mix = 0;

    void clearFrame() {
        mix = 0;
        hasDepth_ = hasColor_ = hasIR_ = hasBody_ = false;
    }

    bool loadCloud(const std::string& path, std::string& err, V3& center, float& radius);

    void dropCloud() { cloudN_ = 0; }

    // Renders at W x H into texture(); the preview and the video use this same image.
    void draw(int w, int h, const Camera& cam, const Look& look, int msaa);
    bool alpha = false; // see-through background; the picture is then premultiplied

    struct CloudPoint {
        float x, y, z;
        uint8_t r, g, b;
    };

    void capture(const Camera& cam, const Look& look, std::vector<CloudPoint>& out);

    GLuint texture() const { return out_; }

    GLuint overlayFbo() const { return fbOv_; }

    // Separate pictures for the preview (0), the video (1), NDI (2) and a second display (3), each at its own
    // size.
    void useSet(int k);
    const struct Pose* pose = nullptr; // moves the points: sensor -> scene (gimbal, scanning)
    std::function<void(const float*, V3)> under;
    bool points_on = true; // drawn before the points

    GLuint depthTex() const { return tDepth_; }

    GLuint colorTex() const { return tColor_; }

    GLuint mapTex() const { return tCol_; }

    float colW = 1920, colH = 1080;
    float nearZ = 1, dt = 0, fine = 1; // fine < 1: points keep their pixel size in frames taller than 1080
    GLuint small(int w);               // the frame shrunk cleanly for a view w pixels wide

    //                // nearest subject (metres), video time since the last draw
    void resetTrail() {
        trailOk_ = false;
        for (auto& s : sets_) {
            s.trailOk = false;
        }
    }

    float pan[2] = { 0, 0 }, zoom = 1; // 2D view

    int w() const { return w_; }

    int h() const { return h_; }

    long long points() const { return points_; }

    float gpuMs() const { return ms_; }

    bool hasBody() const { return hasBody_; }

    bool hasColor() const { return hasColor_; }

    bool hasIR() const { return hasIR_; }

private:
    struct In {
        GLuint depth = 0, ray = 0, col = 0, color = 0, ir = 0, body = 0;
        bool hd = false, hc = false, hi = false, hb = false;
        float cw = 1920, ch = 1080;
    } b_;

    GLuint tf_ = 0;
    size_t tfSize_ = 0;
    void drawPoints(const float* m, int w, int h, const Camera& cam, const Look& L,
                    const std::function<void(int)>* cap);

    struct Set {
        GLuint t[5] = {}, fb[4] = {}, trail[2] = {}, fbt[2] = {}, sm[3] = {}, fbs[3] = {};
        int w = 0, h = 0, ms = 0, ti = 0;
        bool trailOk = false;
    } sets_[4];

    int set_ = 0;
    void target(int w, int h, int msaa);
    GLuint pts_ = 0, cloudP_ = 0, post_ = 0, img_ = 0, trailP_ = 0, tTrail_[2] = {}, fbTrail_[2] = {},
           vao_ = 0, cvao_ = 0, cvbo_ = 0;
    void findMotion();
    GLuint tNext_ = 0, tFlow_ = 0, tFlow2_ = 0, flowP_ = 0, calmP_ = 0, fieldP_ = 0, tField_ = 0, tNextC_ = 0,
           tNextI_ = 0, tNextB_ = 0;
    bool nextC_ = false, nextI_ = false, nextB_ = false;
    bool flowDirty_ = false;
    GLuint tDepth_ = 0, tColor_ = 0, tIR_ = 0, tBody_ = 0, tRay_ = 0, tCol_ = 0;
    GLuint msC_ = 0, msD_ = 0, rsC_ = 0, rsD_ = 0, out_ = 0, fbMs_ = 0, fbRs_ = 0, fbOut_ = 0, fbOv_ = 0;
    GLuint sm_[3] = {}, fbSm_[3] = {};
    int w_ = 0, h_ = 0, ms__ = 0, cloudN_ = 0;
    long long points_ = 0;
    float ms_ = 0, cloudSpacing_ = .01f;
    bool hasDepth_ = false, hasColor_ = false, hasIR_ = false, hasBody_ = false;
    GLuint q_[4] = {};
    unsigned qi_ = 0;
    int ti_ = 0;
    bool trailOk_ = false;
};

GLuint buildProgram(const char* a, const char* b, const char* compute, std::string& err,
                    bool capture = false);
