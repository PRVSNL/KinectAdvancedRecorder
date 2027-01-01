// Live Kinect v2 through the SDK/runtime's Kinect20.dll, loaded at run time.
#pragma once
#include "xef.h"

struct Calib {              // everything the GPU needs to turn a depth image into colored 3D
    std::vector<float> ray; // x/z, y/z per depth pixel
    std::vector<float> col; // Ax,Ay,Bx,By per depth pixel: colorPixel = A + B / z(m)
    std::string name;
    float cw = 1920, ch = 1080;        // cw, ch: used part of the color picture
    std::vector<uint8_t> original;     // the same in Microsoft's layout, when it came that way
    std::vector<uint8_t> pack() const; // for our own .xef recordings
    static Calib typical();
    bool fromXef(const uint8_t* d,
                 size_t n); // the "Nui Calibration Data" event Kinect Studio stores in every recording
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

class LiveKinect {
public:
    ~LiveKinect() { stop(); }

    void start();
    void stop();

    bool running() const { return run_; }

    FramePtr latest() {
        std::lock_guard<std::mutex> l(mx_);
        return last_;
    }

    bool takeCalib(Calib& c) {
        std::lock_guard<std::mutex> l(mx_);
        if (!newCal_) {
            return false;
        }
        c = cal_;
        newCal_ = false;
        return true;
    }

    std::string status() {
        std::lock_guard<std::mutex> l(mx_);
        return status_;
    }

    float fps() const { return fps_; }

    std::atomic<unsigned> kinds{ 0x1F };
    std::atomic<int> prefer{ 0 },
        tilt{ 99 }; // 0 whatever is connected, 1 Kinect v2, 2 Kinect 360; tilt in degrees, 99 = leave alone
    std::atomic<bool> is360{ false };
    XefWriter writer; // built-in .xef recorder, fed directly by the capture thread
private:
    void loop();
    bool loop360();
    // Mac: the open source driver, see live_mac.cpp. False: try again with the slower decoder.
    void loopMac();
    bool sessionMac(bool useCpu);
    friend struct MacListener;

    void say(const std::string& s) {
        std::lock_guard<std::mutex> l(mx_);
        status_ = s;
    }

    std::thread th_;
    std::atomic<bool> run_{ false };
    std::mutex mx_;
    FramePtr last_;
    Calib cal_;
    bool newCal_ = false;
    std::string status_;
    std::atomic<float> fps_{ 0 };
};
