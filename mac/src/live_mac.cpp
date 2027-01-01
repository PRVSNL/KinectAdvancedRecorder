// The live Kinect v2 on a Mac, through the open source libfreenect2 driver.
#ifdef KAR_MAC
#include "live.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <libfreenect2/frame_listener.hpp>
#include <libfreenect2/libfreenect2.hpp>
#include <libfreenect2/logger.h>
#include <libfreenect2/packet_pipeline.h>

using libfreenect2::Freenect2Device;

// Where each depth pixel looks, and which color pixel belongs to it. The formulas are the ones libfreenect2
// uses, worked out once so the graphics card only needs A + B / distance per point.
static Calib calibrationOf(const Freenect2Device::IrCameraParams& d,
                           const Freenect2Device::ColorCameraParams& c) {
    Calib out = Calib::typical();
    out.name = "your Kinect";
    const float depthQ = .01f, colorQ = .002199f; // fixed scales from Microsoft's driver
    for (int v = 0; v < DH; v++) {
        for (int u = 0; u < DW; u++) {
            // Undo the lens distortion by closing in on the point that distorts to this pixel.
            const float dx = (u - d.cx) / d.fx, dy = (v - d.cy) / d.fy;
            float x = dx, y = dy;
            for (int i = 0; i < 15; i++) {
                float r2 = x * x + y * y, k = 1 + ((d.k3 * r2 + d.k2) * r2 + d.k1) * r2;
                float tx = d.p2 * (r2 + 2 * x * x) + 2 * d.p1 * x * y;
                float ty = d.p1 * (r2 + 2 * y * y) + 2 * d.p2 * x * y;
                x = (dx - tx) / k;
                y = (dy - ty) / k;
            }
            const float mx = x * d.fx * depthQ, my = y * d.fy * depthQ;
            const float wx = mx * mx * mx * c.mx_x3y0 + my * my * my * c.mx_x0y3 + mx * mx * my * c.mx_x2y1 +
                my * my * mx * c.mx_x1y2 + mx * mx * c.mx_x2y0 + my * my * c.mx_x0y2 + mx * my * c.mx_x1y1 +
                mx * c.mx_x1y0 + my * c.mx_x0y1 + c.mx_x0y0;
            const float wy = mx * mx * mx * c.my_x3y0 + my * my * my * c.my_x0y3 + mx * mx * my * c.my_x2y1 +
                my * my * mx * c.my_x1y2 + mx * mx * c.my_x2y0 + my * my * c.my_x0y2 + mx * my * c.my_x1y1 +
                mx * c.my_x1y0 + my * c.my_x0y1 + c.my_x0y0;
            const int i = v * DW + u;
            out.ray[i * 2] = x;
            out.ray[i * 2 + 1] = -y; // up is positive in 3D, down is positive in pictures
            out.col[i * 4] = (wx / (c.fx * colorQ) - c.shift_m / c.shift_d) * c.fx + c.cx;
            out.col[i * 4 + 1] = wy / colorQ + c.cy;
            out.col[i * 4 + 2] = c.shift_m * c.fx * .001f; // the driver counts in millimetres
            out.col[i * 4 + 3] = 0;
        }
    }
    // The same numbers the way Microsoft stores them in a recording.
    const float depthLens[6] = { d.fx, d.cx, d.cy, d.k1, d.k2, d.k3 };
    const float colorLens[27] = { c.fx,      c.cx,      c.cy,      c.shift_d, c.shift_m, depthQ,    colorQ,
                                  c.mx_x3y0, c.mx_x0y3, c.mx_x2y1, c.mx_x1y2, c.mx_x2y0, c.mx_x0y2, c.mx_x1y1,
                                  c.mx_x1y0, c.mx_x0y1, c.mx_x0y0, c.my_x3y0, c.my_x0y3, c.my_x2y1, c.my_x1y2,
                                  c.my_x2y0, c.my_x0y2, c.my_x1y1, c.my_x1y0, c.my_x0y1, c.my_x0y0 };
    const size_t table = out.ray.size() * 4;
    out.original.resize(24 + table + 108);
    memcpy(out.original.data(), depthLens, 24);
    memcpy(out.original.data() + 24, out.ray.data(), table);
    memcpy(out.original.data() + 24 + table, colorLens, 108);
    return out;
}

// The driver gives 4 bytes per pixel. Kinect recordings store color as YUY2, 2 bytes per pixel.
static void toYuy2(const uint8_t* in, bool rgb, uint8_t* out) {
    const int R = rgb ? 0 : 2, B = rgb ? 2 : 0;
    auto byte = [](float v) {
        return (uint8_t)std::min(255.f, std::max(0.f, v + .5f));
    };
    for (int i = 0; i < CW * CH; i += 2, in += 8, out += 4) {
        float r0 = in[R], g0 = in[1], b0 = in[B], r1 = in[4 + R], g1 = in[5], b1 = in[4 + B];
        float y0 = .2126f * r0 + .7152f * g0 + .0722f * b0, y1 = .2126f * r1 + .7152f * g1 + .0722f * b1;
        out[0] = byte(y0);
        out[1] = byte(((b0 + b1) - (y0 + y1)) * .5f / 1.848352f + 128);
        out[2] = byte(y1);
        out[3] = byte(((r0 + r1) - (y0 + y1)) * .5f / 1.568648f + 128);
    }
}

// The driver calls this from its own threads, once for every picture.
struct MacListener : libfreenect2::FrameListener {
    LiveKinect& live;
    std::mutex lock;
    std::shared_ptr<Frame> infrared; // comes just before the depth of the same moment
    std::shared_ptr<Frame> color;    // the newest color picture that no depth frame has taken yet
    double lastDepth = 0;
    float averageGap = 0;
    std::atomic<int> depthFrames{ 0 }, colorFrames{ 0 };

    explicit MacListener(LiveKinect& k) : live(k) {}

    // Returning false tells the driver that it can reuse its picture: everything needed is copied here.
    bool onNewFrame(libfreenect2::Frame::Type type, libfreenect2::Frame* f) override {
        if (!f || !f->data || f->status || f->bytes_per_pixel != 4) {
            return false;
        }
        const unsigned want = live.kinds;
        if (type == libfreenect2::Frame::Color) {
            colorFrames++;
            if (f->width != (size_t)CW || f->height != (size_t)CH || !(want >> kColor & 1)) {
                return false;
            }
            auto c = std::make_shared<Frame>();
            uint8_t* p = c->alloc(kColor);
            toYuy2(f->data, f->format == libfreenect2::Frame::RGBX, p);
            std::lock_guard<std::mutex> l(lock);
            color = c;
            return false;
        }
        if (f->width != (size_t)DW || f->height != (size_t)DH) {
            return false;
        }
        const bool isDepth = type == libfreenect2::Frame::Depth;
        if (!isDepth && !(want >> kIR & 1)) {
            return false;
        }
        const Kind kind = isDepth ? kDepth : kIR;
        const float* in = (const float*)f->data;
        std::lock_guard<std::mutex> l(lock);
        auto frame = isDepth && infrared ? infrared : std::make_shared<Frame>();
        infrared.reset();
        uint16_t* out = (uint16_t*)frame->alloc(kind);
        for (int i = 0; i < DW * DH; i++) {
            const float v = in[i];
            out[i] = v > 0 && v < 65535 ? (uint16_t)v : v >= 65535 && !isDepth ? 65535 : 0;
        }
        frame->data[kind] = (uint8_t*)out;
        if (!isDepth) {
            infrared = frame;
            return false;
        }
        if (color) { // hand the memory over instead of copying 4 MB
            std::swap(frame->mem[kColor], color->mem[kColor]);
            frame->data[kColor] = frame->mem[kColor];
            color.reset();
        }
        frame->at = plat::now();
        frame->time = (int64_t)(frame->at * 1e7); // .xef counts in 100 nanoseconds
        if (lastDepth > 0) {
            const float gap = (float)(frame->at - lastDepth);
            averageGap = averageGap > 0 ? averageGap + (gap - averageGap) * .05f : gap;
            live.fps_ = 1 / std::max(.001f, averageGap);
        }
        lastDepth = frame->at;
        live.writer.push(frame);
        {
            std::lock_guard<std::mutex> l2(live.mx_);
            live.last_ = frame;
            live.status_ = "Live";
        }
        depthFrames++;
        return false;
    }
};

// Keeps the driver's last error, so the window can show it.
struct ErrorLog : libfreenect2::Logger {
    std::mutex lock;
    std::string error;

    ErrorLog() { level_ = Info; }

    void log(Level level, const std::string& message) override {
        fprintf(stderr, "%s\n", message.c_str());
        if (level == Error) {
            std::lock_guard<std::mutex> l(lock);
            error = message;
        }
    }
};

// Looks for a Kinect until there is one, so it can be plugged in at any time.
void LiveKinect::loopMac() {
    is360 = false;
    bool useCpu = plat::env("KINECT_DECODER") == "cpu";
    while (run_) {
        if (!sessionMac(useCpu)) {
            useCpu = true;
        }
        fps_ = 0;
        {
            std::lock_guard<std::mutex> l(mx_);
            last_.reset(); // the last picture must not look like a live one
        }
        for (int i = 0; i < 20 && run_; i++) {
            plat::sleepMs(100);
        }
    }
}

bool LiveKinect::sessionMac(bool useCpu) {
    static ErrorLog* log = [] { // the driver deletes it at the end of the program
        auto l = new ErrorLog;
        libfreenect2::setGlobalLogger(l);
        return l;
    }();
    {
        std::lock_guard<std::mutex> l(log->lock);
        log->error.clear();
    }
    libfreenect2::Freenect2 driver;
    if (driver.enumerateDevices() < 1) {
        say("No Kinect found. Plug in its power first, then its USB cable.");
        return true;
    }
    say("Starting the Kinect. The first time can take a minute.");
    libfreenect2::PacketPipeline* decoder = nullptr;
#ifdef LIBFREENECT2_WITH_OPENCL_SUPPORT
    if (!useCpu) {
        decoder = new libfreenect2::OpenCLPacketPipeline;
    }
#endif
    if (!decoder) {
        useCpu = true;
        decoder = new libfreenect2::CpuPacketPipeline;
    }
    Freenect2Device* device = driver.openDevice(driver.getDefaultDeviceSerialNumber(), decoder);
    if (!device) {
        say("The Kinect is connected but did not open. Unplug its power for 10 seconds and plug it back in.");
        return true;
    }
    Freenect2Device::Config config;
    config.MinDepth = .5f;
    config.MaxDepth = 8;
    device->setConfiguration(config);
    MacListener listener(*this);
    device->setColorFrameListener(&listener);
    device->setIrAndDepthFrameListener(&listener);
    bool keepDecoder = true;
    if (!device->start()) {
        std::string why;
        {
            std::lock_guard<std::mutex> l(log->lock);
            why = log->error;
        }
        say("The Kinect did not start. Unplug its power for 10 seconds and plug it back in. " + why);
    } else {
        {
            std::lock_guard<std::mutex> l(mx_);
            cal_ = calibrationOf(device->getIrCameraParams(), device->getColorCameraParams());
            newCal_ = true;
        }
        writer.serial = device->getSerialNumber();
        int seen = 0;
        double lastNew = plat::now();
        while (run_) {
            plat::sleepMs(50);
            int n = listener.depthFrames;
            if (n != seen) {
                seen = n;
                lastNew = plat::now();
            } else if (plat::now() - lastNew > (seen ? 4 : 15)) {
                if (!seen && !useCpu && listener.colorFrames > 10) {
                    keepDecoder = false; // color arrives, so USB works and only the depth decoder is stuck
                    say("Switching to the CPU decoder");
                } else {
                    say("The Kinect stopped sending pictures. Trying again.");
                }
                break;
            }
        }
        device->stop();
    }
    device->close();
    delete device;
    return keepDecoder;
}
#endif
