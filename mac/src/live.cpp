#include "live.h"
#include <cmath>
#include <cstring>

Calib Calib::typical() {
    // Typical factory values of a Kinect v2 (each unit differs by a few pixels).
    Calib c;
    c.name = "typical Kinect v2";
    c.ray.resize(DW * DH * 2);
    c.col.resize(DW * DH * 4);
    const double f = 365.5, cx = 257.0, cy = 207.0, k1 = 0.0925, k2 = -0.2705, k3 = 0.0925, cf = 1081.37;
    for (int v = 0; v < DH; v++) {
        for (int u = 0; u < DW; u++) {
            double xd = (u - cx) / f, yd = (v - cy) / f, x = xd, y = yd;
            for (int i = 0; i < 12; i++) {
                double r = x * x + y * y, k = 1 + r * (k1 + r * (k2 + r * k3));
                x = xd / k;
                y = yd / k;
            }
            int i = v * DW + u;
            c.ray[i * 2] = (float)x;
            c.ray[i * 2 + 1] = (float)-y;
            c.col[i * 4] = (float)(959.5 + cf * x);
            c.col[i * 4 + 1] = (float)(539.5 + cf * y);
            c.col[i * 4 + 2] = (float)(cf * 0.052);
            c.col[i * 4 + 3] = 0;
        }
    }
    return c;
}

// Layout: depth f,cx,cy,k1,k2,k3 | 512x424 ray table (x/z, y/z) | color f,cx,cy | shift distance, shift,
// depth scale, color scale | 2 x 10 cubic terms. Same registration maths as Kinect Studio (and libfreenect2):
// color x = poly/scale + f * shift * (1/z - 1/distance) + cx.
static const char PACK[8] = { 'K', 'C', 'C', 'A', 'L', '1', 0, 0 };

std::vector<uint8_t> Calib::pack() const {
    if (!original.empty()) {
        return original;
    }
    // Only the finished tables are known here, so describe them with the simplest lens that gives the same:
    // Kinect Studio then shows the right shape, with the color a few pixels off.
    std::vector<uint8_t> b((size_t)DW * DH * 8 + 132);
    const float scale = .01f, colorScale = .002199f, f = 365.5f, colorF = 1081.37f;
    const float depthLens[6] = { f, 257, 207, .0925f, -.2705f, .0925f };
    float colorLens[27] = { colorF, 959.5f, 539.5f, 1e9f, 52, scale, colorScale };
    colorLens[7 + 7] = colorLens[17 + 8] = colorF * colorScale / (f * scale); // straight, no bending
    memcpy(b.data(), depthLens, 24);
    memcpy(b.data() + 24, ray.data(), (size_t)DW * DH * 8);
    memcpy(b.data() + 24 + (size_t)DW * DH * 8, colorLens, 108);
    return b;
}

bool Calib::fromXef(const uint8_t* d, size_t n) {
    if (n == 16 + (size_t)DW * DH * 24 && !memcmp(d, PACK, 8)) {
        ray.resize(DW * DH * 2);
        col.resize(DW * DH * 4);
        memcpy(&cw, d + 8, 4);
        memcpy(&ch, d + 12, 4);
        memcpy(ray.data(), d + 16, ray.size() * 4);
        memcpy(col.data(), d + 16 + ray.size() * 4, col.size() * 4);
        name = "this recording";
        return true;
    }
    const size_t T = (size_t)DW * DH * 8;
    if (n != T + 24 + 108 && n != T + 24) {
        return false;
    }
    float h[6];
    memcpy(h, d, 24);
    if (!(h[0] > 250 && h[0] < 500 && h[1] > 180 && h[1] < 330 && h[2] > 140 && h[2] < 290)) {
        return false;
    }
    Calib c = typical();
    std::vector<float> r(DW * DH * 2);
    memcpy(r.data(), d + 24, T);
    for (int k : { 100 * DW + 100, 212 * DW + 256, 320 * DW + 400 }) {
        float x = (k % DW - h[1]) / h[0], y = -(k / DW - h[2]) / h[0];
        if (!(std::fabs(r[k * 2] - x) < .08f && std::fabs(r[k * 2 + 1] - y) < .08f)) {
            return false;
        }
    }
    for (auto& v : r) {
        if (!std::isfinite(v)) {
            v = 0;
        }
    }
    c.ray = r;
    c.name = "this recording";
    if (n == T + 24 + 108) {
        float q[27];
        memcpy(q, d + 24 + T, 108);
        const float cf = q[0], ccx = q[1], ccy = q[2], sd = q[3], sm = q[4], ds = q[5], cs = q[6], *X = q + 7,
                    *Y = q + 17;
        if (cf > 800 && cf < 1400 && std::fabs(ccx - 960) < 120 && std::fabs(ccy - 540) < 120 && sd > 1 &&
            cs > 1e-5f) {
            for (int i = 0; i < DW * DH; i++) {
                float x = r[i * 2] * h[0] * ds, y = -r[i * 2 + 1] * h[0] * ds;
                auto P = [&](const float* a) {
                    return a[0] * x * x * x + a[1] * y * y * y + a[2] * x * x * y + a[3] * y * y * x +
                        a[4] * x * x + a[5] * y * y + a[6] * x * y + a[7] * x + a[8] * y + a[9];
                };
                c.col[i * 4] = P(X) / cs - cf * sm / sd + ccx;
                c.col[i * 4 + 1] = P(Y) / cs + ccy;
                c.col[i * 4 + 2] = cf * sm * .001f;
                c.col[i * 4 + 3] = 0;
            }
        }
    }
    c.original.assign(d, d + n);
    *this = c;
    return true;
}

bool Calib::save(const std::string& p) const {
    std::vector<uint8_t> b(ray.size() * 4 + col.size() * 4);
    memcpy(b.data(), ray.data(), ray.size() * 4);
    memcpy(b.data() + ray.size() * 4, col.data(), col.size() * 4);
    return plat::writeFile(p, b.data(), b.size());
}

bool Calib::load(const std::string& p) {
    std::vector<uint8_t> b;
    size_t a = DW * DH * 8, c = DW * DH * 16;
    if (!plat::readFile(p, b) || b.size() != a + c) {
        return false;
    }
    ray.resize(DW * DH * 2);
    col.resize(DW * DH * 4);
    memcpy(ray.data(), b.data(), a);
    memcpy(col.data(), b.data() + a, c);
    name = "your Kinect";
    return true;
}

void LiveKinect::start() {
    stop();
    run_ = true;
    {
        std::lock_guard<std::mutex> l(mx_);
        last_.reset();
    }
    th_ = std::thread([this] { loop(); });
}

void LiveKinect::stop() {
    run_ = false;
    if (th_.joinable()) {
        th_.join();
    }
    fps_ = 0;
}

#ifndef _WIN32
// Test stand-in: replays a recording as if it were a sensor.
void LiveKinect::loop() {
#ifdef KAR_MAC
    if (plat::env("KINECTCLOUD_REPLAY").empty()) {
        return loopMac();
    }
#endif
    XefFile x;
    std::string e, p = plat::env(prefer == 2 ? "KINECTCLOUD_REPLAY2" : "KINECTCLOUD_REPLAY");
    is360 = prefer == 2;
    if (p.empty() || !x.open(p, e)) {
        return say("Live Kinect needs Windows.");
    }
    while (x.indexing()) {
        plat::sleepMs(10);
    }
    {
        Calib c;
        auto b = x.calibration();
        if (c.fromXef(b.data(), b.size())) {
            std::lock_guard<std::mutex> l(mx_);
            cal_ = c;
            newCal_ = true;
        }
    }
    for (int i = 0; run_; i++) {
        auto f = x.load(i % x.count(), 0x1F);
        f->time = i * 333333ll + 7000000;
        f->at = plat::now();
        writer.push(f);
        {
            std::lock_guard<std::mutex> l(mx_);
            last_ = f;
            status_ = "Live";
        }
        plat::sleepMs(33);
    }
}
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include "kinect_abi.h"

namespace k1 {
#include "kinect1_abi.h"
}

template <class T>
struct Com {
    T* p = nullptr;

    ~Com() {
        if (p) {
            p->Release();
        }
    }

    T** operator&() { return &p; }

    T* operator->() { return p; }

    operator bool() { return p; }
};

static bool readCalibration(ICoordinateMapper* m, Calib& c) {
    UINT32 n = 0;
    PointF* t = nullptr;
    if (FAILED(m->GetDepthFrameToCameraSpaceTable(&n, &t)) || !t) {
        return false;
    }
    bool ok = n == DW * DH;
    int good = 0;
    if (ok) {
        c.ray.resize(n * 2);
        c.col.resize(n * 4);
        for (UINT32 i = 0; i < n; i++) {
            float x = t[i].X, y = t[i].Y;
            bool f = std::isfinite(x) && std::isfinite(y);
            c.ray[i * 2] = f ? x : 0;
            c.ray[i * 2 + 1] = f ? y : 0;
            good += f && (x || y);
        }
        ok = good > (int)n / 2; // all zeros until the sensor has really started
    }
    CoTaskMemFree(t);
    if (!ok) {
        return false;
    }
    // For any fixed pixel the color position is exactly A + B/z, so two probes replace a
    // per-frame CPU MapDepthFrameToColorSpace call.
    std::vector<UINT16> d(n);
    std::vector<ColorSpacePoint> a(n), b(n);
    std::fill(d.begin(), d.end(), (UINT16)1000);
    if (FAILED(m->MapDepthFrameToColorSpace(n, d.data(), n, a.data()))) {
        return false;
    }
    std::fill(d.begin(), d.end(), (UINT16)4000);
    if (FAILED(m->MapDepthFrameToColorSpace(n, d.data(), n, b.data()))) {
        return false;
    }
    for (UINT32 i = 0; i < n; i++) {
        float* o = &c.col[i * 4];
        bool f =
            std::isfinite(a[i].X) && std::isfinite(a[i].Y) && std::isfinite(b[i].X) && std::isfinite(b[i].Y);
        if (!f) {
            o[0] = o[1] = -1e4f;
            o[2] = o[3] = 0;
            continue;
        }
        o[2] = (a[i].X - b[i].X) / 0.75f;
        o[3] = (a[i].Y - b[i].Y) / 0.75f;
        o[0] = a[i].X - o[2];
        o[1] = a[i].Y - o[3];
    }
    c.name = "your Kinect";
    return true;
}

// Kinect for Xbox 360 (and Kinect for Windows v1). Its 640 x 480 pictures are placed on the grid the rest of
// the app uses, and the matching lookup tables make every point land in the right place. Returns false if
// there is none.
bool LiveKinect::loop360() {
    using namespace k1;
    HMODULE dll = LoadLibraryW(L"Kinect10.dll");
    if (!dll) {
        if (prefer == 2) {
            say("Kinect10.dll not found. For a Kinect 360, install the Kinect for Windows SDK 1.8 (not only "
                "the runtime).");
        }
        return prefer == 2;
    }
    auto count = (HRESULT(WINAPI*)(int*))(void*)GetProcAddress(dll, "NuiGetSensorCount");
    auto make = (HRESULT(WINAPI*)(int, INuiSensor**))(void*)GetProcAddress(dll, "NuiCreateSensorByIndex");
    int n = 0;
    if (count) {
        count(&n);
    }
    Com<INuiSensor> s;
    if (!count || !make || n < 1 || FAILED(make(0, &s)) || !s) {
        if (prefer == 2) {
            say("No Kinect 360 found. Check its power adapter and USB cable.");
        }
        return prefer == 2;
    }
    is360 = true;
    say("Starting the Kinect 360");
    HRESULT h = s->NuiInitialize(0x1 | 0x2 | 0x8);
    bool skel = SUCCEEDED(h);
    if (!skel) {
        h = s->NuiInitialize(0x1 | 0x2);
    }
    if (FAILED(h)) {
        say(h == (HRESULT)0x83010008 ? "This PC only has the Kinect runtime. A Kinect 360 needs the full "
                                       "Kinect for Windows SDK 1.8."
                : h == (HRESULT)0x83010009
                ? "Another program is using the Kinect 360. Close it and try again."
                : h == (HRESULT)0x8301027F
                ? "The Kinect 360 has no power. Plug in its power adapter."
                : "The Kinect 360 could not start. Unplug it, plug it in again and retry.");
        return true;
    }
    HANDLE ev = CreateEventW(0, TRUE, FALSE, 0), evc = CreateEventW(0, TRUE, FALSE, 0), sd = 0, sc = 0;
    int w = 640, res = 2;
    h = s->NuiImageStreamOpen(0, 2, 0, 2, ev, &sd);
    if (FAILED(h)) {
        w = 320;
        res = 1;
        h = s->NuiImageStreamOpen(0, 1, 0, 2, ev, &sd);
    }
    bool color = SUCCEEDED(s->NuiImageStreamOpen(1, 2, 0, 2, evc, &sc));
    if (skel) {
        skel = SUCCEEDED(s->NuiSkeletonTrackingEnable(0, 0));
    }
    if (FAILED(h)) {
        s->NuiShutdown();
        CloseHandle(ev);
        CloseHandle(evc);
        say("The Kinect 360 did not open its depth picture. Try another USB port: it needs a USB controller "
            "to itself.");
        return true;
    }
    // Which source pixel feeds each of our 512 x 424 pixels: 640 x 480 shrunk to 512 x 384 and centred.
    const int H = w * 3 / 4;
    std::vector<int> from(DW * DH, -1);
    Calib c;
    c.name = "your Kinect 360";
    c.cw = 640;
    c.ch = 480;
    c.ray.assign(DW * DH * 2, 0);
    c.col.assign(DW * DH * 4, 0);
    const float f = 285.63f * w / 320, k = w / 512.f;
    for (int y = 0; y < DH; y++) {
        for (int x = 0; x < DW; x++) {
            int i = y * DW + x, u = (int)((x + .5f) * k), v = (int)std::floor((y - 20 + .5f) * k);
            if (v >= 0 && v < H) {
                from[i] = v * w + u;
            }
            c.ray[i * 2] = (u - w / 2) / f;
            c.ray[i * 2 + 1] = -(v - H / 2) / f;
            c.col[i * 4] = c.col[i * 4 + 1] = -1e4f;
        }
    }
    Com<INuiCoordinateMapper> map;
    if (color && SUCCEEDED(s->NuiGetCoordinateMapper(&map)) &&
        map) { // whole-pixel answers at two distances, smoothed by a curved fit
        double fit[2][2][6];
        bool ok = true;
        for (int q = 0; q < 2 && ok; q++) {
            std::vector<NuiDepthPixel> d(w * H, NuiDepthPixel{ 0, (USHORT)(q ? 3600 : 900) });
            std::vector<NuiColorPoint> p(w * H);
            ok = SUCCEEDED(map->MapDepthFrameToColorFrame(res, w * H, d.data(), 1, 2, w * H, p.data()));
            if (!ok) {
                break;
            }
            double A[6][8] = {};
            int used = 0;
            for (int y = 4; y < H; y += 6) {
                for (int x = 4; x < w; x += 6) {
                    auto& r = p[y * w + x];
                    if (r.x < 0 || r.y < 0 || r.x >= 640 || r.y >= 480) {
                        continue;
                    }
                    double a = x / (double)w - .5, b = y / (double)H - .5,
                           B[6] = { 1, a, b, a * b, a * a, b * b };
                    for (int i = 0; i < 6; i++) {
                        for (int j = 0; j < 6; j++) {
                            A[i][j] += B[i] * B[j];
                        }
                        A[i][6] += B[i] * r.x;
                        A[i][7] += B[i] * r.y;
                    }
                    used++;
                }
            }
            if (used < 500) {
                ok = false;
                break;
            }
            for (int i = 0; i < 6; i++) {
                for (int r = 0; r < 6; r++) {
                    if (r != i) {
                        double g = A[r][i] / A[i][i];
                        for (int j = 0; j < 8; j++) {
                            A[r][j] -= g * A[i][j];
                        }
                    }
                }
            }
            for (int i = 0; i < 6; i++) {
                fit[q][0][i] = A[i][6] / A[i][i];
                fit[q][1][i] = A[i][7] / A[i][i];
            }
        }
        if (ok) {
            for (int i = 0; i < DW * DH; i++) {
                if (from[i] >= 0) {
                    double a = (from[i] % w) / (double)w - .5, b = (from[i] / w) / (double)H - .5,
                           B[6] = { 1, a, b, a * b, a * a, b * b }, p[2][2] = {};
                    for (int q = 0; q < 2; q++) {
                        for (int j = 0; j < 2; j++) {
                            for (int e = 0; e < 6; e++) {
                                p[q][j] += fit[q][j][e] * B[e];
                            }
                        }
                    }
                    for (int j = 0; j < 2; j++) {
                        double z = (p[0][j] - p[1][j]) / (1 / .9 - 1 / 3.6);
                        c.col[i * 4 + 2 + j] = (float)z;
                        c.col[i * 4 + j] = (float)(p[1][j] - z / 3.6);
                    }
                }
            }
        }
    }
    {
        std::lock_guard<std::mutex> l(mx_);
        cal_ = c;
        newCal_ = true;
    }
    static const int J[20] = { 0, 1, 20, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19 };
    int cnt = 0;
    double t0 = plat::now(), last = t0, tilted = 0;
    int angle = 99;
    std::vector<uint8_t> yuy;
    bool fresh = false;
    BodyFrameRec bodies{};
    bool haveB = false;
    while (run_) {
        // the motor must not be hurried
        if (tilt != angle && plat::now() - tilted > 1.2) {
            angle = tilt;
            tilted = plat::now();
            if (angle >= -27 && angle <= 27) {
                s->NuiCameraElevationSetAngle(angle);
            }
        }
        unsigned want = kinds;
        if (color && WaitForSingleObject(evc, 0) == WAIT_OBJECT_0) {
            NuiFrame fr{};
            if (s->NuiImageStreamGetNextFrame(sc, 0, &fr) == S_OK) {
                NuiLocked r{};
                if ((want >> kColor & 1) && SUCCEEDED(fr.tex->LockRect(0, &r, 0, 0)) && r.Pitch >= 640 * 4) {
                    yuy.assign(kFrameBytes[kColor], 0);
                    for (size_t i = 1; i < yuy.size(); i += 2) {
                        yuy[i] = 128;
                    }
                    for (int y = 0; y < 480; y++) {
                        const uint8_t* p = (const uint8_t*)r.bits + y * r.Pitch;
                        uint8_t* o = &yuy[(size_t)y * 1920 * 2];
                        for (int x = 0; x < 640; x += 2, p += 8, o += 4) {
                            auto Y = [](const uint8_t* q) {
                                return .2126f * q[2] + .7152f * q[1] + .0722f * q[0];
                            };
                            auto C = [](float v) {
                                return (uint8_t)std::max(0.f, std::min(255.f, v + .5f));
                            };
                            float a = Y(p), b = Y(p + 4), m = (a + b) / 2;
                            o[0] = C(a);
                            o[2] = C(b);
                            o[1] = C(128 + ((p[0] + p[4]) / 2.f - m) / 1.848352f);
                            o[3] = C(128 + ((p[2] + p[6]) / 2.f - m) / 1.568648f);
                        }
                    }
                    fresh = true;
                }
                if (r.bits) {
                    fr.tex->UnlockRect(0);
                }
                ResetEvent(evc);
                s->NuiImageStreamReleaseFrame(sc, &fr);
            }
        }
        if (skel) {
            NuiSkelFrame sf{};
            if (s->NuiSkeletonGetNextFrame(0, &sf) == S_OK) {
                memset(&bodies, 0, sizeof bodies);
                memcpy(&bodies.floor, &sf.floor, 16);
                haveB = true;
                for (int i = 0; i < 6; i++) {
                    if (sf.s[i].state == 2) {
                        BodyRec& b = bodies.body[i];
                        b.id = sf.s[i].id;
                        b.tracked = 1;
                        b.handL[0] = b.handR[0] = 3;
                        for (int q = 0; q < 20; q++) {
                            b.pos[J[q]] = { sf.s[i].joint[q].x, sf.s[i].joint[q].y, sf.s[i].joint[q].z, 1 };
                            b.state[J[q]] = sf.s[i].jointState[q];
                        }
                        for (auto& r : b.rot) {
                            r = { 0, 0, 0, 1 };
                        }
                        const BodyVec &a = b.pos[20], &e = b.pos[3];
                        b.pos[2] = { (a.x * 2 + e.x) / 3, (a.y * 2 + e.y) / 3, (a.z * 2 + e.z) / 3, 1 };
                        b.state[2] = std::min(b.state[20], b.state[3]);
                    }
                }
            }
        }
        if (WaitForSingleObject(ev, 100) != WAIT_OBJECT_0) {
            if (plat::now() - last > 3) {
                say("No frames from the Kinect 360. Check its power adapter, or try another USB port.");
            }
            continue;
        }
        NuiFrame fr{};
        if (s->NuiImageStreamGetNextFrame(sd, 0, &fr) != S_OK) {
            ResetEvent(ev);
            plat::sleepMs(2);
            continue;
        }
        auto o = std::make_shared<Frame>();
        o->time = fr.time.QuadPart * 10000;
        o->at = plat::now();
        NuiLocked r{};
        bool good = SUCCEEDED(fr.tex->LockRect(0, &r, 0, 0)) && r.Pitch >= w * 2;
        if (good) {
            uint16_t* d = (uint16_t*)o->alloc(kDepth);
            uint8_t* b = want >> kBody & 1 ? o->alloc(kBody) : nullptr;
            for (int i = 0; i < DW * DH; i++) {
                if (from[i] < 0) {
                    d[i] = 0;
                    if (b) {
                        b[i] = 255;
                    }
                    continue;
                }
                uint16_t v = ((const uint16_t*)((const uint8_t*)r.bits + from[i] / w * r.Pitch))[from[i] % w];
                int z = v >> 3, p = v & 7;
                d[i] = z == 0x1FFF || z == 0xFFF ? 0 : (uint16_t)z;
                if (b) {
                    b[i] = p ? p - 1 : 255;
                }
            }
        }
        if (r.bits) {
            fr.tex->UnlockRect(0);
        }
        ResetEvent(ev);
        s->NuiImageStreamReleaseFrame(sd, &fr);
        if (!good) {
            continue;
        }
        if (fresh && (want >> kColor & 1)) {
            memcpy(o->alloc(kColor), yuy.data(), yuy.size());
            fresh = false;
        }
        if (haveB && (want >> kSkel & 1)) {
            memcpy(o->alloc(kSkel), &bodies, sizeof bodies);
        }
        writer.push(o);
        double t = plat::now();
        last = t;
        cnt++;
        if (t - t0 > 1) {
            fps_ = (float)(cnt / (t - t0));
            cnt = 0;
            t0 = t;
        }
        {
            std::lock_guard<std::mutex> l(mx_);
            last_ = o;
            status_ = "Live";
        }
    }
    s->NuiShutdown();
    CloseHandle(ev);
    CloseHandle(evc);
    return true;
}

void LiveKinect::loop() {
    CoInitializeEx(0, COINIT_MULTITHREADED);
    is360 = false;
    if (prefer != 1 && loop360()) {
        CoUninitialize();
        return;
    }
    [&] {
        if (prefer == 2) {
            return;
        }
        HMODULE dll = LoadLibraryW(L"Kinect20.dll");
        if (!dll) {
            return say("Kinect20.dll not found. Install the Kinect for Windows SDK 2.0 or Runtime 2.0, then "
                       "try again.");
        }
        auto get = (HRESULT(WINAPI*)(IKinectSensor**))(void*)GetProcAddress(dll, "GetDefaultKinectSensor");
        Com<IKinectSensor> s;
        if (!get || FAILED(get(&s)) || !s) {
            return say("Could not reach the Kinect service.");
        }
        if (FAILED(s->Open())) {
            return say("Could not open the Kinect sensor.");
        }
        Com<IMultiSourceFrameReader> r, rc;
        Com<ICoordinateMapper> m;
        s->get_CoordinateMapper(&m);
        // Color has its own reader. In dim light the color camera slows to 15 fps, and a shared reader would
        // hold depth back to the same rate.
        if (FAILED(s->OpenMultiSourceFrameReader(0x2 | 0x8 | 0x10 | 0x20, &r)) || !r) {
            s->Close();
            return say("Could not start the Kinect streams.");
        }
        IBody* bodies[6] = {};
        bool cal = false;
        int n = 0;
        double t0 = plat::now(), lastFrame = t0, tryCal = 0, lastColor = 0, colorGap = 1;
        say("Waiting for the Kinect\xE2\x80\xA6");
        while (run_) {
            Com<IMultiSourceFrame> mf;
            if (FAILED(r->AcquireLatestFrame(&mf)) || !mf) {
                if (plat::now() - lastFrame > 2) {
                    say("No frames yet. Check the Kinect's power and USB 3 cable, or press Play in Kinect "
                        "Studio.");
                }
                plat::sleepMs(2);
                continue;
            }
            auto f = std::make_shared<Frame>();
            f->at = plat::now();
            unsigned want = kinds;
            {
                Com<IDepthFrameReference> fr;
                Com<IDepthFrame> x;
                if (SUCCEEDED(mf->get_DepthFrameReference(&fr)) && fr && SUCCEEDED(fr->AcquireFrame(&x)) &&
                    x) {
                    if (FAILED(x->CopyFrameDataToArray(DW * DH, (UINT16*)f->alloc(kDepth)))) {
                        f->data[kDepth] = nullptr;
                    }
                    x->get_RelativeTime(&f->time);
                }
            }
            if (!f->data[kDepth]) {
                continue;
            }
            if (want >> kColor & 1) {
                if (!rc && FAILED(s->OpenMultiSourceFrameReader(0x1, &rc))) {
                    rc.p = nullptr;
                }
                // At full speed the matching picture is at most a few milliseconds away; at 15 fps carry on
                // without one and keep the previous picture.
                Com<IMultiSourceFrame> cf;
                double until = plat::now() + (colorGap < .045 ? .008 : 0);
                while (rc && (FAILED(rc->AcquireLatestFrame(&cf)) || !cf) && plat::now() < until) {
                    plat::sleepMs(1);
                }
                Com<IColorFrameReference> fr;
                Com<IColorFrame> x;
                if (cf && SUCCEEDED(cf->get_ColorFrameReference(&fr)) && fr &&
                    SUCCEEDED(fr->AcquireFrame(&x)) && x) {
                    double now = plat::now();
                    colorGap = now - lastColor;
                    lastColor = now;
                    int fmt = 0;
                    x->get_RawColorImageFormat(&fmt);
                    uint8_t* d = f->alloc(kColor);
                    UINT sz = (UINT)kFrameBytes[kColor];
                    if (FAILED(fmt == 5 ? x->CopyRawFrameDataToArray(sz, d)
                                        : x->CopyConvertedFrameDataToArray(sz, d, 5))) {
                        f->data[kColor] = nullptr;
                    }
                }
            }
            if (want >> kIR & 1) {
                Com<IInfraredFrameReference> fr;
                Com<IInfraredFrame> x;
                if (SUCCEEDED(mf->get_InfraredFrameReference(&fr)) && fr && SUCCEEDED(fr->AcquireFrame(&x)) &&
                    x) {
                    if (FAILED(x->CopyFrameDataToArray(DW * DH, (UINT16*)f->alloc(kIR)))) {
                        f->data[kIR] = nullptr;
                    }
                }
            }
            if (want >> kBody & 1) {
                Com<IBodyIndexFrameReference> fr;
                Com<IBodyIndexFrame> x;
                if (SUCCEEDED(mf->get_BodyIndexFrameReference(&fr)) && fr &&
                    SUCCEEDED(fr->AcquireFrame(&x)) && x) {
                    if (FAILED(x->CopyFrameDataToArray(DW * DH, f->alloc(kBody)))) {
                        f->data[kBody] = nullptr;
                    }
                }
            }
            if (want >> kSkel & 1) {
                Com<IBodyFrameReference> fr;
                Com<IBodyFrame> x;
                if (SUCCEEDED(mf->get_BodyFrameReference(&fr)) && fr && SUCCEEDED(fr->AcquireFrame(&x)) &&
                    x) {
                    auto* o = (BodyFrameRec*)f->alloc(kSkel);
                    memset(o, 0, sizeof *o);
                    x->get_FloorClipPlane((SdkVec4*)&o->floor);
                    if (SUCCEEDED(x->GetAndRefreshBodyData(6, bodies))) {
                        for (int i = 0; i < 6; i++) {
                            if (bodies[i]) {
                                BOOLEAN on = 0;
                                bodies[i]->get_IsTracked(&on);
                                if (!on) {
                                    continue;
                                }
                                BodyRec& b = o->body[i];
                                SdkJoint j[25] = {};
                                SdkRot q[25] = {};
                                UINT64 id = 0;
                                bodies[i]->GetJoints(25, j);
                                bodies[i]->GetJointOrientations(25, q);
                                bodies[i]->get_TrackingId(&id);
                                b.id = id;
                                b.tracked = 1;
                                for (int k = 0; k < 25; k++) {
                                    b.pos[k] = { j[k].x, j[k].y, j[k].z, 1 };
                                    b.rot[k] = { q[k].x, q[k].y, q[k].z, q[k].w };
                                    b.state[k] = j[k].state;
                                }
                                int h = 0;
                                auto m2 = [](int s) {
                                    return s == 2 ? 0 : s == 3 ? 1 : s == 4 ? 2 : 3;
                                };
                                bodies[i]->get_HandLeftState(&h);
                                b.handL[0] = m2(h);
                                h = 0;
                                bodies[i]->get_HandRightState(&h);
                                b.handR[0] = m2(h);
                            }
                        }
                    }
                }
            }
            writer.push(f);
            double t = plat::now();
            lastFrame = t;
            n++;
            if (!cal && m && t > tryCal) {
                Calib c;
                tryCal = t + 0.25;
                if (readCalibration(m.p, c)) {
                    cal = true;
                    std::lock_guard<std::mutex> l(mx_);
                    cal_ = c;
                    newCal_ = true;
                }
            }
            if (t - t0 > 1) {
                fps_ = (float)(n / (t - t0));
                n = 0;
                t0 = t;
            }
            {
                std::lock_guard<std::mutex> l(mx_);
                last_ = f;
                status_ = "Live";
            }
        }
        for (auto b : bodies) {
            if (b) {
                b->Release();
            }
        }
        s->Close();
    }();
    CoUninitialize();
}
#endif
