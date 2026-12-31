// Kinect Advanced Recorder: GPU point-cloud viewer and 1080p/4K MP4 recorder for Kinect v2.
#include "gl.h"
#include "render.h"
#include "ndi.h"
#include "version.h"
#include "scan.h"
#include "audio.h"
#include <zlib.h>
#include <chrono>
#include "recorder.h"
#include "overlay.h"
#include "track.h"
#include "room.h"
#include "pair.h"
#include "sequence.h"
#include <GLFW/glfw3.h>
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
// Laptops with two GPUs: ask for the fast one.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <algorithm>
#include <cstring>
#include <sstream>

enum class Mode { None, File, Cloud, Live };

struct Key {
    double t;
    Camera c;
};

struct Output {
    int res = 0, fps = 30, quality = 1, enc = 0;
};

static const struct {
    const char* n;
    int w, h;
} RES[] = { { "1080p  1920 x 1080", 1920, 1080 },       { "4K  3840 x 2160", 3840, 2160 },
            { "2K  2560 x 1440", 2560, 1440 },          { "Vertical 1080 x 1920", 1080, 1920 },
            { "Vertical 4K  2160 x 3840", 2160, 3840 }, { "Square  2160 x 2160", 2160, 2160 },
            { "720p  1280 x 720", 1280, 720 } };

static const char* RSHORT[] = { "1080p", "4K", "2K", "Tall", "Tall 4K", "Square", "720p" };
static const int RORDER[] = { 6, 0, 2, 1, 3, 4, 5 };
static const int FPS[] = { 24, 25, 30, 60, 90, 120, 150 };
static const int CQ[] = { 26, 20, 15 };

static const char TYPES[] = "MP4, works everywhere\0MOV, for editing on a Mac\0MKV, survives a crash\0ProRes "
                            "4444, transparent\0PNG pictures, transparent\0";

struct App {
    GLFWwindow* win = nullptr;
    Renderer ren;
    Recorder rec;
    EncoderList enc;
    XefFile xef;
    FrameCache cache;
    LiveKinect live;
    Mode mode = Mode::None;
    std::string path, msg, saved;
    bool msgBad = false;
    Look look, lookBefore;
    bool canUndo = false;
    int lookSel = -1;
    int tab = 0;
    bool showBars = true, askName = true, lockView = false;
    std::string videoDir, sdkPath;
    std::vector<std::string> pend;
    bool pendFresh = true;
    char pendName[200] = "";
    std::string pendDir, moveFrom, moveTo;
    bool moving = false, moveOk = false;
    std::atomic<bool> moveDone{ false };
    std::thread moveTh;
    bool follow = false, picking = false, followHead = false, followLost = false, headMsg = false;
    float followArea = .15f, followSmooth = .8f, followBlend = 0, vpX = 0, vpY = 0, vpW = 16, vpH = 9;
    V3 followPan, followFrom, followP, lf1, lf2, liveP;
    TrackJob job;
    PatchTracker lt;
    Extras exBefore;

    struct Mine {
        std::string name, body;
    };

    std::vector<Mine> mine;
    char mineName[48] = "";
    bool mineCam = false;
    int mineDel = -1;
    float footH = 120;
    Extras ex;
    Overlay ov;
    FramePtr held;
    Output out;
    Camera cam, shown;
    float camSmooth = .12f, spin = 0;
    bool showPanel = true, showTime = true, full = false;
    double t = 0, in = 0, outT = -1;
    bool play = true, loop = true;
    float speed = 1;
    int shownIdx = -1;
    unsigned shownKinds = 0;
    bool buffering = false;
    std::vector<Key> keys;
    bool usePath = false;
    std::vector<Camera> views;
    Audio audio;
    bool recAudio = false, listenOn = false;
    float micGain = 0, listenVol = 80, soundSync = 60;
    std::string micPick, outPick;
    std::shared_ptr<Audio::Take> takeV, takeX;
    double takeXzero = 0;
    bool takeHeard = false;
    plat::Process mux;
    std::string muxVideo, muxTmp, muxWav, muxDone;
    bool muxOwn = false;
    double micRetry = 0, outRetry = 0;
    bool micWant = false;
    float uiScale = 100;
    int videoType = 0;
    GLFWwindow* win2 = nullptr;
    int dispTo = -1, dispMode = 0;
    bool dispOn = false, dispFill = true, dispAcc = false;
    std::string dispName;
    float wheel2 = 0;
    bool close2 = false, full2 = false;
    NdiOut ndi;
    int ndiOut = 2;
    bool textures = false;
    MotionTracker motionLive;
    MotionJob motion;
    Pose stab, sensorPose, gimbalRef;
    bool holdPos = false, gimbalLost = false, gimbalWas = false;
    Scanner scan;
    ScanSetup scanSet;
    int scanLook = 0, scanNext = -1, scanFmt = 0, scanSmooth = 3, sensorPick = 0, tiltDeg = 0;
    bool scanBig = true, scanPoints = true;
    float boxf[4] = {};
    int ndiSize = 1;
    bool ndiMissing = false;
    int gen = 1, nextIdx = -1, liveSeq = 0, step = 0;
    double liveAt = 0;
    FramePtr liveNext, liveCur, nextHold;
    float sensorFps = 0;
    float panelW = 23, timeH = 5.6f;
    bool rotX = false, rotY = false, rotZ = false, posX = false, posY = false, posZ = false;
    V3 lockAt;
    bool followOpen = false, accInVideo = false, menuAsk = false, menuHit = false;
    V3 menuP;
    bool fine = false, bigView = false;
    int resBefore = 0;
    int msaa = 4, cacheGB = 2, threads = 8;
    bool haveOwn = false, haveFile = false, calTried = false;
    Calib typical, own, fileCal;
    const Frame* liveShown = nullptr;
    FramePtr liveHold;
    // .xef recording
    std::string recDir, xefPath, xefMsg;
    plat::Process sdk, conv;
    bool sdkOn = false, sdkStopping = false, noSdk = false, wantRaw = false, recColor = true, recIR = true,
         recBody = true;
    double xefT0 = 0, xefSecs = 0, xefBytes = 0, logAt = 0;
    std::string lastXef, convOut;
    // export
    bool exporting = false;
    long long exK = 0, exN = 0;
    double recStart = 0;
    long long recSent = 0;
    bool recLate = false;
    // background removal (one per Kinect)
    Room room, room2;
    int roomStep = 0;
    double roomAt = 0;
    const Frame *roomSeen = nullptr, *roomSeen2 = nullptr;
    bool roomFile = false; // roomStep: 1 counting down, 2 looking
    // two Kinects
    LiveKinect live2;
    XefFile xef2;
    FrameCache cache2;
    Calib cal2;
    bool pair = false, pairDirty = false, haveCal2 = false;
    int pairShow = 0, pairFront = 0, pairPlace = 0;
    float pairDist = 3, pairTurn = 180, pairTilt = 0, pairRoll = 0, pairX = 0, pairY = 0, pairZ = 3,
          pairNudge = 0;
    double pairOff = 0;
    int shown2 = -1;
    unsigned kinds2 = 0;
    const Frame* live2Shown = nullptr;
    FramePtr held2;
    Pose stabRaw, poseB;
    BodyMatch match;
    int matchOn = 0;
    double matchAt = 0;
    std::string matchMsg;
    std::string xefPath2, pairPath;
    // point cloud sequence
    CloudWriter seq;
    bool seqOn = false;
    long long seqK = 0, seqN = 0;
    int seqAxis = 0;
    std::string seqDir;
    bool clearBg = true, clearImg = false;
    float mbps = 0;
    uint64_t lastBytes = 0;
    double lastRate = 0;

    bool liveOwn = false;

    std::string calibPath() { return plat::configDir() + "/kinect_calibration.bin"; }

    std::string keyPath() {
        size_t h = std::hash<std::string>()(path);
        return plat::configDir() + "/camera_" + std::to_string(h) + ".txt";
    }

    void say(const std::string& s, bool bad = false) {
        msg = s;
        msgBad = bad;
    }

    double end() { return outT < 0 ? xef.duration() : std::min(outT, xef.duration()); }

    bool busy() { return rec.active() || !muxVideo.empty() || seqOn; }

    const Calib& calib() { return mode == Mode::File && haveFile ? fileCal : haveOwn ? own : typical; }

    void applyCalib() {
        ren.setCalib(calib());
        if (textures) {
            scan.setCalib(calib());
            motionLive.setCalib(calib());
            gimbalRef = Pose();
            motion.stop();
        }
    }

    // Kinect Studio recordings carry the calibration of the sensor that made them: always prefer that.
    void findCalib() {
        if (haveFile || calTried) {
            return;
        }
        auto c = xef.calibration();
        if (c.empty()) {
            return;
        }
        calTried = true;
        if (fileCal.fromXef(c.data(), c.size())) {
            haveFile = true;
            applyCalib();
            shownIdx = -1;
        }
    }

    unsigned kinds() {
        unsigned k = 1u << kDepth;
        if (look.color == 0 || (scan.on() && scanSet.color)) {
            k |= 1u << kColor;
        }
        if (look.color == 2) {
            k |= 1u << kIR;
        }
        if (look.people || look.color == 4) {
            k |= 1u << kBody;
        }
        if (ex.needBody() || (follow && followHead) || (mode == Mode::Live && tab == 2)) {
            k |= 1u << kSkel;
        }
        if (mode == Mode::Live && (follow || picking)) {
            k |= 1u << kIR;
        }
        if (matchOn) {
            k |= 1u << kSkel;
        }
        if (mode == Mode::Live && live.writer.active()) {
            k = xefKinds();
        }
        return k;
    }

    unsigned xefKinds() {
        unsigned k = 1u << kDepth;
        if (recColor) {
            k |= 1u << kColor;
        }
        if (recIR) {
            k |= 1u << kIR;
        }
        if (recBody) {
            k |= 1u << kBody | 1u << kSkel;
        }
        return k;
    }

    void closeSource() {
        stopFollow();
        scan.clear();
        scanNext = -1;
        motion.stop();
        motionLive.reset();
        gimbalRef = stab = sensorPose = Pose();
        stopXef(true);
        saveKeys();
        live.stop();
        closePair();
        room.clear();
        roomStep = 0;
        roomFile = false;
        if (liveOwn) {
            liveOwn = false;
            haveOwn = own.load(calibPath());
        }
        held.reset();
        ov.clear();
        liveHold.reset();
        liveNext.reset();
        liveCur.reset();
        nextHold.reset();
        nextIdx = -1;
        step = 0;
        ren.mix = 0;
        liveShown = nullptr;
        cache.stop();
        audio.dropTrack();
        xef.close();
        ren.dropCloud();
        ren.clearFrame();
        mode = Mode::None;
        haveFile = calTried = false;
        applyCalib();
        path.clear();
        shownIdx = -1;
        keys.clear();
        usePath = false;
        lastBytes = 0;
    }

    void open(const std::string& p) {
        if (p.empty() || busy() || conv.running()) {
            return;
        }
        closeSource();
        std::string e = p.size() > 4 ? p.substr(p.size() - 4) : "", err;
        for (auto& c : e) {
            c = (char)tolower(c);
        }
        if (e == ".ply" || e == ".obj") {
            V3 c;
            float r;
            if (ren.loadCloud(p, err, c, r)) {
                mode = Mode::Cloud;
                path = p;
                cam = shown = Camera();
                say("");
            } else {
                say(err, true);
            }
            return;
        }
        if (e == ".xrf") {
            convert(p, false);
            return;
        }
        if (!xef.open(p, err)) {
            say(err, true);
            return;
        }
        cache.start(&xef, threads);
        mode = Mode::File;
        path = p;
        t = in = 0;
        outT = -1;
        play = true;
        say("");
        loadKeys();
        audio.loadTrack(sidecar(p));
        if (room.load(side(p, ".room"))) {
            room.on = roomFile = true;
        }
        openPair(p);
    }

    // ---- Kinect SDK helpers ----
    std::string sdkDir() {
        std::string d = !sdkPath.empty() ? sdkPath : plat::env("KINECTSDK20_DIR");
        while (!d.empty() && (d.back() == '\\' || d.back() == '/')) {
            d.pop_back();
        }
        if (d.empty()) {
            d = plat::env("ProgramFiles") + "\\Microsoft SDKs\\Kinect\\v2.0_1409";
        }
        return d;
    }

    // Raw .xrf files and compressed color need Microsoft's own decoder, KSConvert, which ships with the SDK.
    void convert(const std::string& p, bool color) {
        std::string o = p.substr(0, p.size() - 4) + (color ? "_color.xef" : "_processed.xef");
        if (plat::exists(o)) {
            open(o);
            return;
        }
        std::string t = plat::findFile(sdkDir(), "KSConvert.exe", 4);
        if (t.empty()) {
            say("This file needs KSConvert.exe from the Kinect for Windows SDK 2.0, which was not found on "
                "this PC.",
                true);
            return;
        }
        std::vector<std::string> a = { t, "/nologo" };
        if (color) {
            a.push_back("/DecodeColor");
        }
        a.push_back(p);
        a.push_back(o);
        if (!conv.start(a, plat::configDir() + "/ksconvert.log")) {
            say("KSConvert.exe could not be started.", true);
            return;
        }
        conv.closeStdin();
        convOut = o;
        say("");
    }

    void convPoll() {
        int c;
        if (!conv.running() || !conv.exited(c)) {
            return;
        }
        if (c == 0 && plat::exists(convOut)) {
            open(convOut);
        } else {
            std::string l = plat::readText(plat::configDir() + "/ksconvert.log");
            say("The Kinect SDK could not convert this file. " + l.substr(0, 400), true);
        }
    }

    bool xefOn() { return sdkOn || live.writer.active(); }

    std::string sdkLog() { return plat::configDir() + "/xefrecorder.log"; }

    void startXef() {
        if (mode != Mode::Live || xefOn()) {
            return;
        }
        if (recDir.empty()) {
            recDir = plat::videosDir();
        }
        xefPath = recDir + "/Kinect_" + plat::timestamp() + (wantRaw && !pair ? ".xrf" : ".xef");
        for (auto& c : xefPath) {
            if (c == '/' && recDir.find('\\') != std::string::npos) {
                c = '\\';
            }
        }
        xefT0 = plat::now();
        xefSecs = xefBytes = 0;
        xefMsg.clear();
        say("");
        if (pair) {
            startOwn();
            if (xefOn()) {
                soundForXef();
            }
            return;
        }
        std::string h = plat::exeDir() + "/XefRecorder.exe", st = wantRaw ? "rawir" : "depth";
        if (!wantRaw) {
            if (recColor) {
                st += ",color";
            }
            if (recIR) {
                st += ",ir";
            }
            if (recBody) {
                st += ",body,bodyindex";
            }
        }
        sdkStopping = false;
        std::vector<std::string> a = { h, xefPath, st, sdkPath.empty() ? "-" : sdkPath };
#ifndef _WIN32
        a.insert(a.begin(), "mono");
#endif
        plat::writeFile(sdkLog(), "", 0);
        if (!noSdk && plat::exists(h) && sdk.start(a, sdkLog())) {
            sdkOn = true;
            xefMsg = "Starting the Kinect recorder";
        } else {
            startOwn();
        }
        if (xefOn()) {
            soundForXef();
        }
    }

    void startOwn() {
        if (wantRaw && !pair) {
            say("Raw .xrf recording needs the full Kinect for Windows SDK 2.0 on this PC.", true);
            return;
        }
        live.kinds = xefKinds();
        if (live.writer.start(xefPath, xefKinds(), haveOwn ? own.pack() : std::vector<uint8_t>())) {
            xefT0 = plat::now();
        } else {
            say("Could not create the recording in " + recDir + ". Choose another folder.", true);
        }
        if (pair && live.writer.active()) {
            xefPath2 = side(xefPath, "_Kinect360.xef");
            live2.kinds = xefKinds();
            if (!haveCal2 || !live2.latest() || !live2.writer.start(xefPath2, xefKinds(), cal2.pack())) {
                xefPath2.clear();
                say("The Kinect 360 is not sending pictures, so only the Kinect v2 is recorded.", true);
            }
        }
    }

    void stopXef(bool wait = false) {
        if (live.writer.active()) {
            int d = live.writer.dropped();
            bool ok = live.writer.stop();
            if (live2.writer.active()) {
                d += live2.writer.dropped();
                ok &= live2.writer.stop();
                pairOff = live.writer.zero() - live2.writer.zero();
                pairNudge = 0;
                savePair(side(xefPath, ".pair"));
                pairOff = 0;
                if (room2.on) {
                    room2.save(side(xefPath2, ".room"));
                }
            }
            if (room.on) {
                room.save(side(xefPath, ".room"));
            }
            soundXefDone(ok);
            lastXef = xefPath;
            if (ok && askName) {
                pend.push_back(xefPath);
                pendFresh = true;
            }
            if (ok) {
                say(d ? "Recording saved, but the disk was too slow for " + std::to_string(d) + " frames."
                      : "Recording saved.");
            } else {
                say("The disk ran out of space or could not keep the recording.", true);
            }
        }
        if (sdkOn) {
            sdk.closeStdin();
            sdkStopping = true;
            if (wait) {
                int c = sdk.wait();
                sdkEnd(c);
            }
        }
    }

    void sdkEnd(int code) {
        sdkOn = sdkStopping = false;
        std::string l = plat::readText(sdkLog());
        size_t e = l.find("ERROR ");
        if (l.find("NOSDK") != std::string::npos ||
            (!wantRaw &&
             l.find("STREAMS") == std::string::npos)) { /* SDK tools missing or refusing: record anyway */
            noSdk = true;
            if (mode == Mode::Live) {
                startOwn();
            }
            return;
        }
        if (code || e != std::string::npos) {
            soundXefDone(false);
            std::string m = e == std::string::npos ? l.substr(0, 300) : l.substr(e + 6, 300);
            say("The Kinect SDK could not record: " + m, true);
            return;
        }
        soundXefDone(true);
        if (room.on) {
            room.save(side(xefPath, ".room"));
        }
        lastXef = xefPath;
        if (askName) {
            pend.push_back(xefPath);
            pendFresh = true;
        }
        say("Recording saved.");
        if (l.find("CompressedColor") != std::string::npos) {
            say("Recording saved. Color is compressed, so it needs decoding when you open it.");
        }
    }

    void xefPoll() {
        if (live.writer.active()) {
            xefSecs = live.writer.seconds();
            xefBytes =
                (double)live.writer.bytes() + (live2.writer.active() ? (double)live2.writer.bytes() : 0);
        }
        if (!sdkOn) {
            return;
        }
        int c;
        if (sdk.exited(c)) {
            sdkEnd(c);
            return;
        }
        if (plat::now() < logAt) {
            return;
        }
        logAt = plat::now() + .25;
        std::string l = plat::readText(sdkLog());
        size_t r = l.rfind("REC ");
        if (r != std::string::npos) {
            std::istringstream i(l.substr(r + 4));
            double b = 0;
            i >> xefSecs >> b;
            xefBytes = b;
        }
        xefMsg = l.find("FLUSH") != std::string::npos || sdkStopping ? "Finishing the file"
            : r == std::string::npos                                 ? "Starting the Kinect recorder"
                                                                     : "";
    }

    // ---- background removal ----
    std::string roomPath(int k) { return plat::configDir() + (k ? "/room_360.bin" : "/room.bin"); }

    // redraw the current frame with new settings
    void again() {
        shownIdx = shown2 = -1;
        liveShown = live2Shown = nullptr;
    }

    void learnRoom() {
        if (mode != Mode::Live) {
            return;
        }
        roomStep = 1;
        roomAt = plat::now() + 5;
    }

    void roomPoll() {
        if (!roomStep || mode != Mode::Live) {
            return;
        }
        if (roomStep == 1) {
            if (plat::now() < roomAt) {
                return;
            }
            roomStep = 2;
            roomAt = plat::now();
            room.begin();
            room2.begin();
            roomSeen = roomSeen2 = nullptr;
        }
        auto f = live.latest();
        if (f && f.get() != roomSeen) {
            roomSeen = f.get();
            room.add(f->data[kDepth]);
        }
        if (pair) {
            auto g = live2.latest();
            if (g && g.get() != roomSeen2) {
                roomSeen2 = g.get();
                room2.add(g->data[kDepth]);
            }
        }
        if (room.samples() < 45 && plat::now() - roomAt < 4) {
            return;
        }
        roomStep = 0;
        if (!room.finish(false)) {
            say("The Kinect sent no pictures, so the room could not be learned.", true);
            return;
        }
        room.on = true;
        room.save(roomPath(0));
        if (pair && room2.finish(false)) {
            room2.on = true;
            room2.save(roomPath(1));
        }
        again();
        say("Learned the empty room. Only new things are shown now.");
    }

    // From a recording: the whole range (people move around in it), or a moment when the room is empty.
    void learnFromFile(bool whole) {
        if (mode != Mode::File || xef.count() < 3) {
            return;
        }
        auto go = [&](XefFile& x, Room& r, double a, double b, const std::string& p) {
            int i0 = x.frameAt(std::max(0., a)), i1 = x.frameAt(std::max(0., b));
            if (!whole) {
                i1 = std::min(x.count() - 1, i0 + 20);
            }
            int n = std::min(48, i1 - i0 + 1);
            r.begin();
            for (int k = 0; k < n; k++) {
                if (auto f = x.load(i0 + (int)((int64_t)k * (i1 - i0) / std::max(1, n - 1)),
                                    1u << kDepth | (whole && x.has(kBody) ? 1u << kBody : 0))) {
                    r.add(f->data[kDepth], whole ? f->data[kBody] : nullptr);
                }
            }
            if (!r.finish(whole)) {
                return false;
            }
            r.on = true;
            r.save(side(p, ".room"));
            return true;
        };
        bool ok = go(xef, room, whole ? in : t, end(), path);
        if (ok && pair) {
            go(xef2, room2, (whole ? in : t) + pairOff, end() + pairOff, pairPath);
        }
        roomFile = true;
        again();
        if (ok) {
            say(whole ? "Worked out the room from the whole clip." : "This moment is now the empty room.");
        } else {
            say("There are too few frames here.", true);
        }
    }

    void forgetRoom() {
        if (mode == Mode::File) {
            plat::removeFile(side(path, ".room"));
            if (pair) {
                plat::removeFile(side(pairPath, ".room"));
            }
        } else {
            plat::removeFile(roomPath(0));
            plat::removeFile(roomPath(1));
        }
        room.clear();
        room2.clear();
        again();
    }

    // ---- two Kinects: a Kinect v2 with a Kinect 360 ----
    bool pairNow = true; // the second recording covers this moment

    // Kinect 360 -> Kinect v2
    Pose pairPose() const {
        Pose p = Pose::fromEuler(pairTurn * .0174533f, pairTilt * .0174533f, pairRoll * .0174533f);
        p.t = { pairX, pairY, pairZ };
        return p;
    }

    void setPairPose(const Pose& p) {
        float y, x, z;
        p.euler(y, x, z);
        pairTurn = y * 57.29578f;
        pairTilt = x * 57.29578f;
        pairRoll = z * 57.29578f;
        pairX = p.t.x;
        pairY = p.t.y;
        pairZ = p.t.z;
        pairDirty = true;
    }

    void placePair() {
        float r = pairDist / 2;
        pairTilt = pairRoll = pairY = 0;
        if (pairPlace == 0) {
            pairTurn = 180;
            pairX = 0;
            pairZ = pairDist;
        } else if (pairPlace == 1) {
            pairTurn = -90;
            pairX = r;
            pairZ = r;
        } else if (pairPlace == 2) {
            pairTurn = 90;
            pairX = -r;
            pairZ = r;
        } else {
            pairTurn = 0;
            pairX = .3f;
            pairZ = 0;
        }
        pairDirty = true;
    }

    void goPair() {
        if (busy()) {
            return;
        }
        closeSource();
        live.prefer = 1;
        live.tilt = 99;
        live.start();
        live2.prefer = 2;
        live2.tilt = 99;
        live2.start();
        mode = Mode::Live;
        pair = true;
        pairNow = true;
        pairOff = 0;
        loadRooms();
        applyCalib();
        say("");
    }

    // kept, but switched off: the Kinect may have moved since
    void loadRooms() {
        room.load(roomPath(0));
        if (pair) {
            room2.load(roomPath(1));
        }
    }

    void closePair() {
        if (live2.writer.active()) {
            live2.writer.stop();
        }
        live2.stop();
        if (pair && mode == Mode::File && pairDirty) {
            savePair(side(path, ".pair"));
        }
        cache2.stop();
        xef2.close();
        held2.reset();
        ren.clear2();
        pair = pairDirty = haveCal2 = false;
        shown2 = -1;
        live2Shown = nullptr;
        matchOn = 0;
        matchMsg.clear();
        stabRaw = poseB = Pose();
        room2.clear();
        pairPath.clear();
    }

    void savePair(const std::string& p) {
        std::ostringstream o;
        o << "KinectPair 1\noffset " << pairOff + pairNudge * .001 << "\nfront " << pairFront << "\npose "
          << pairTurn << ' ' << pairTilt << ' ' << pairRoll << ' ' << pairX << ' ' << pairY << ' ' << pairZ
          << '\n';
        std::string t = o.str();
        plat::writeFile(p, t.data(), t.size());
    }

    // X.xef and X_Kinect360.xef belong together when X.pair is there too.
    void openPair(const std::string& p) {
        std::string f = side(p, ".pair"), q = side(p, "_Kinect360.xef"), e, w;
        if (!plat::exists(f) || !plat::exists(q)) {
            return;
        }
        if (!xef2.open(q, e)) {
            say("The Kinect 360's half of this recording could not be opened: " + e, true);
            return;
        }
        std::istringstream i(plat::readText(f));
        pairNudge = 0;
        pairOff = 0;
        while (i >> w) {
            if (w == "offset") {
                i >> pairOff;
            } else if (w == "front") {
                i >> pairFront;
            } else if (w == "pose") {
                i >> pairTurn >> pairTilt >> pairRoll >> pairX >> pairY >> pairZ;
            }
        }
        pairPath = q;
        cache2.start(&xef2, std::max(2, threads / 2));
        pair = true;
        pairDirty = false;
        if (room2.load(side(q, ".room"))) {
            room2.on = room.on;
        }
    }

    void pairShowFrame(const FramePtr& f, bool jump) {
        room2.margin = room.margin;
        room2.clean = room.clean;
        const uint8_t* d = room2.apply(f->data[kDepth], true);
        findNear(d, jump, ren.nearZ2);
        ren.upload2(*f, d);
        held2 = f;
    }

    void pairFile(bool wait) {
        if (!pair || mode != Mode::File) {
            return;
        }
        if (!haveCal2) {
            auto c = xef2.calibration();
            if (!c.empty() && cal2.fromXef(c.data(), c.size())) {
                ren.setCalib2(cal2);
                haveCal2 = true;
            } else if (xef2.indexing()) {
                return;
            } else {
                cal2 = typical;
                ren.setCalib2(cal2);
                haveCal2 = true;
            }
        }
        int n = xef2.count();
        if (!n) {
            return;
        }
        double at = t + pairOff + pairNudge * .001;
        pairNow = at > -.05 && at < xef2.duration() + .05;
        int i = xef2.frameAt(std::max(0., at));
        unsigned k = kinds() & ~(1u << kSkel);
        cache2.aim(i, 0, n - 1, false, k, budget() / 2);
        if (i == shown2 && k == kinds2) {
            return;
        }
        FramePtr f = cache2.get(i);
        if (!f && wait) {
            f = cache2.wait(i, 2);
            if (!f) {
                f = xef2.load(i, k);
            }
        }
        if (f) {
            pairShowFrame(f, shown2 < 0);
            shown2 = i;
            kinds2 = k;
        }
    }

    void pairLive() {
        if (!pair || mode != Mode::Live) {
            return;
        }
        live2.kinds = kinds();
        Calib c;
        if (live2.takeCalib(c)) {
            cal2 = c;
            ren.setCalib2(c);
            haveCal2 = true;
        }
        auto f = live2.latest();
        if (f && haveCal2 && f.get() != live2Shown) {
            pairShowFrame(f, !live2Shown);
            live2Shown = f.get();
            if (matchOn == 2) {
                matchStep(*f);
            }
        }
        if (matchOn == 1 && plat::now() > matchAt) {
            matchOn = 2;
            matchAt = plat::now();
            match.clear();
        }
    }

    // Lining up: one person moves in front of both Kinects, and their joints are matched.
    void matchStep(const Frame& b) {
        FramePtr h = live.latest();
        if (h && h->data[kSkel] && b.data[kSkel] && std::fabs(h->at - b.at) < .06) {
            BodyFrameRec p, q;
            memcpy(&p, h->data[kSkel], sizeof p);
            memcpy(&q, b.data[kSkel], sizeof q);
            match.add(p, q);
        }
        double el = plat::now() - matchAt;
        static const double most = std::max(20., atof(("0" + plat::env("KC_MATCH")).c_str()));
        if (match.count() < 150 && el < most) {
            return;
        }
        matchOn = 0;
        Pose r;
        float e = 0;
        bool opp = false;
        char m[200];
        if (match.count() < 40 || !match.solve(r, e, opp)) {
            matchMsg =
                "Not enough was seen. Both Kinects must see the whole body of one person, and nobody else.";
            return;
        }
        if (e > .14f) {
            snprintf(
                m, 200,
                "The two views do not agree (%.0f cm apart). Stand facing one of the Kinects and try again.",
                e * 100);
            matchMsg = m;
            return;
        }
        setPairPose(r);
        float y, x, z;
        r.euler(y, x, z);
        snprintf(m, 200, "Lined up to about %.0f cm. The Kinects are %.1f m apart and turned %.0f degrees.%s",
                 e * 100, std::sqrt(dot(r.t, r.t)), std::fabs(y) * 57.3f,
                 opp ? " They see opposite sides." : "");
        matchMsg = m;
    }

    // ---- looks, named after Kinect Studio's plugins ----
    void remember() {
        lookBefore = look;
        exBefore = ex;
        canUndo = true;
    }

    // The user's own presets: every look and accessory setting, optionally the camera too. Stored as text in
    // presets.txt.
    std::string minePath() { return plat::configDir() + "/presets.txt"; }

    void loadMine() {
        mine.clear();
        std::istringstream i(plat::readText(minePath()));
        std::string l;
        while (std::getline(i, l)) {
            if (!l.empty() && l.back() == '\r') {
                l.pop_back();
            }
            if (l.size() > 2 && l[0] == '[') {
                mine.push_back({ l.substr(1, l.size() - 2), "" });
            } else if (!mine.empty() && l.find('=') != std::string::npos) {
                mine.back().body += l + "\n";
            }
        }
    }

    void storeMine() {
        std::string o;
        for (auto& m : mine) {
            o += "[" + m.name + "]\n" + m.body;
        }
        if (!plat::writeFile(minePath(), o.data(), o.size())) {
            say("The preset could not be saved.", true);
        }
    }

    int saveMine(std::string n, bool withCam) {
        for (auto& c : n) {
            if (c == '[' || c == ']' || (unsigned char)c < 32) {
                c = ' ';
            }
        }
        while (!n.empty() && n.back() == ' ') {
            n.pop_back();
        }
        while (!n.empty() && n[0] == ' ') {
            n.erase(0, 1);
        }
        if (n.empty()) {
            return -1;
        }
        std::ostringstream o;
        each([&](const char* k, auto& x) {
            std::string s = k;
            if (s.rfind("look.", 0) == 0 || s.rfind("ex.", 0) == 0 || s == "msaa" ||
                (withCam && s.rfind("cam.", 0) == 0)) {
                o << s << '=' << x << '\n';
            }
        });
        int i = 0;
        while (i < (int)mine.size() && mine[i].name != n) {
            i++;
        }
        if (i == (int)mine.size()) {
            mine.push_back({ n, "" });
        }
        mine[i].body = o.str();
        storeMine();
        return i;
    }

    // Afterimage is an ordinary preset that comes with the app: it can be updated or deleted like any other.
    bool hadAfterimage = false;

    void addAfterimage() {
        if (hadAfterimage) {
            return;
        }
        hadAfterimage = true;
        for (auto& m : mine) {
            if (m.name == "Afterimage") {
                return;
            }
        }
        Look a = look;
        Extras e = ex;
        ex = Extras();
        preset(9);
        saveMine("Afterimage", false);
        look = a;
        ex = e;
        canUndo = false;
    }

    void applyMine(int i) {
        remember();
        std::istringstream in(mine[i].body);
        std::string l;
        while (std::getline(in, l)) {
            size_t e = l.find('=');
            if (e != std::string::npos) {
                set(l.substr(0, e), l.substr(e + 1));
            }
        }
        clampAll();
        if (mine[i].body.find("cam.") != std::string::npos) {
            usePath = false;
        }
    }

    void preset(int i) {
        remember();
        Look n;
        n.mirror = look.mirror;
        n.offX = look.offX;
        n.offY = look.offY;
        n.edge = n.smooth = n.shade = n.edl = 0;
        n.zmin = .5f;
        n.zmax = 8;
        n.xmin = -6;
        n.xmax = 6;
        n.ymin = -5;
        n.ymax = 5;
        n.noGhost = false;
        n.flat = look.flat;
        n.sizeMode = 2;
        n.sizePx = 1;
        n.crisp = true;
        n.round = false;
        // everything below follows Kinect Studio's own shaders
        auto surf = [&] {
            n.surface = true;
            n.crisp = false;
        };
        if (i == 0) {
            n.color = 5; // raw: its grey point cloud, one hard pixel per sensor point, nothing filtered
        }
        if (i == 1) {
            n.color = 2; // infrared points
        }
        // infrared on surface
        if (i == 2) {
            n.color = 2;
            surf();
        }
        // color on surface
        if (i == 3) {
            n.color = 0;
            surf();
            n.noGhost = true;
        }
        if (i == 4) {
            n.color = 3; // plain white points
        }
        if (i == 5) {
            n.color = 6; // color point cloud
        }
        // surface with normal
        if (i == 6) {
            n.color = 7;
            surf();
        }
        // body index
        if (i == 7) {
            n.color = 4;
            surf();
        }
        if (i == 8) {
            n = Look();
            n.mirror = look.mirror;
            n.flat = look.flat;
        }
        if (i == 9) { // Afterimage, which starts out under My presets: warm light on the nearest thing, dying
                      // into black
            n.color = 8;
            n.solid[0] = 1;
            n.solid[1] = .955f;
            n.solid[2] = .9f;
            n.crisp = false;
            n.round = true;
            n.sizeMode = 0;
            n.size = 1.35f;
            n.soft = .75f;
            n.smooth = .6f;
            n.zmin = .5f;
            n.fade = .65f;
            n.fadeAuto = true;
            n.shade = .85f;
            n.lightX = .9f;
            n.exposure = 1;
            n.fringe = 1.6f;
            n.trail = 0;
        }
        look = n;
    }

    void goLive() {
        if (busy()) {
            return;
        }
        closeSource();
        live.prefer = sensorPick;
        live.tilt = 99;
        live.start();
        mode = Mode::Live;
        loadRooms();
        applyCalib();
        say("");
    }

    // ---- camera path ----
    void saveKeys() {
        if (mode != Mode::File || path.empty()) {
            return;
        }
        std::ostringstream o;
        for (auto& k : keys) {
            o << k.t << ' ' << k.c.target.x << ' ' << k.c.target.y << ' ' << k.c.target.z << ' ' << k.c.yaw
              << ' ' << k.c.pitch << ' ' << k.c.dist << ' ' << k.c.fov << ' ' << k.c.roll << '\n';
        }
        std::string s = o.str();
        if (!s.empty() || plat::exists(keyPath())) {
            plat::writeFile(keyPath(), s.data(), s.size());
        }
    }

    void loadKeys() {
        keys.clear();
        std::istringstream i(plat::readText(keyPath()));
        Key k;
        while (i >> k.t >> k.c.target.x >> k.c.target.y >> k.c.target.z >> k.c.yaw >> k.c.pitch >> k.c.dist >>
               k.c.fov >> k.c.roll) {
            keys.push_back(k);
        }
        usePath = keys.size() > 1;
    }

    void addKey() {
        for (auto& k : keys) {
            if (std::abs(k.t - t) < .02) {
                k.c = cam;
                return;
            }
        }
        keys.push_back({ t, cam });
        std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.t < b.t; });
        if (keys.size() == 2) {
            usePath = true;
        }
    }

    Camera pathAt(double s) {
        if (keys.empty()) {
            return cam;
        }
        if (s <= keys.front().t) {
            return keys.front().c;
        }
        if (s >= keys.back().t) {
            return keys.back().c;
        }
        int i = 0;
        while (keys[i + 1].t < s) {
            i++;
        }
        int n = (int)keys.size();
        double dt = keys[i + 1].t - keys[i].t;
        float u = (float)((s - keys[i].t) / dt), u2 = u * u, u3 = u2 * u;
        auto val = [](const Camera& c, int j) {
            const float v[8] = { c.target.x, c.target.y, c.target.z, c.yaw, c.pitch, c.dist, c.fov, c.roll };
            return v[j];
        };
        float r[8];
        for (int j = 0; j < 8; j++) { // cubic Hermite, monotone-limited so it never overshoots a key
            float a = val(keys[i].c, j), b = val(keys[i + 1].c, j);
            auto slope = [&](int k) {
                if (k <= 0 || k >= n - 1) {
                    return 0.f;
                }
                float d0 = (float)((val(keys[k].c, j) - val(keys[k - 1].c, j)) / (keys[k].t - keys[k - 1].t)),
                      d1 = (float)((val(keys[k + 1].c, j) - val(keys[k].c, j)) / (keys[k + 1].t - keys[k].t));
                return d0 * d1 <= 0 ? 0.f : 2 * d0 * d1 / (d0 + d1);
            };
            r[j] = (2 * u3 - 3 * u2 + 1) * a + (u3 - 2 * u2 + u) * (float)dt * slope(i) +
                (3 * u2 - 2 * u3) * b + (u3 - u2) * (float)dt * slope(i + 1);
        }
        Camera c;
        c.target = { r[0], r[1], r[2] };
        c.yaw = r[3];
        c.pitch = r[4];
        c.dist = r[5];
        c.fov = r[6];
        c.roll = r[7];
        return c;
    }

    // Kinect Studio's views: 2 m from a point 2 m in front of the sensor, 57.3 degree lens. Front is
    // therefore exactly what the sensor saw.
    void view(float yaw, float pitch) {
        float b = std::round(cam.yaw / 360) * 360;
        cam = Camera();
        cam.yaw = b + yaw;
        cam.pitch = pitch;
        followPan = V3();
        usePath = false;
    }

    // ---- sound ----
    // an opened recording that has its own sound
    bool ownSound() const { return mode == Mode::File && audio.track(); }

    void soundPoll() {
        if (audio.dropped()) {
            audio.closeMic();
            audio.closeOut();
            say("An audio device was unplugged or changed.", true);
            micRetry = outRetry = plat::now() + 1;
        }
        audio.gain = std::pow(10.f, micGain / 20);
        audio.volume = std::pow(listenVol / 100, 2.f);
        audio.listen = listenOn && audio.mic();
        double now = plat::now();
        bool wantMic = (recAudio && !ownSound()) || (listenOn && recAudio),
             wantOut = (listenOn && recAudio) || ownSound();
        std::string e;
        if (wantMic && !audio.mic() && now > micRetry) {
            if (!audio.openMic(micPick, e)) {
                say(e, true);
                micRetry = now + 5;
            }
        }
        if (!wantMic && audio.mic() && !takeV && !takeX) {
            audio.closeMic();
        }
        if (wantOut && !audio.out() && now > outRetry) {
            if (!audio.openOut(outPick, e)) {
                say(e, true);
                outRetry = now + 5;
            }
        }
        if (!wantOut && audio.out()) {
            audio.closeOut();
        }
        if (ownSound()) {
            audio.play(t - soundSync * .001,
                       play && !buffering && !exporting && std::fabs(speed - 1) < .01f &&
                           scan.state() != Scanner::Scanning);
        }
        if (takeX && takeXzero == 0 && xefOn() && (sdkOn ? xefSecs > 0 : live.writer.seconds() > 0)) {
            takeXzero = now - xefSecs;
        }
    }

    static std::string side(const std::string& p, const char* e) {
        size_t d = p.find_last_of('.');
        return p.substr(0, d) + e;
    }

    static std::string sidecar(const std::string& p) {
        size_t d = p.find_last_of('.');
        return p.substr(0, d) + ".wav";
    }

    void soundForXef() {
        if (!recAudio || takeX) {
            return;
        }
        std::string e;
        if (!audio.mic() && !audio.openMic(micPick, e)) {
            say(e + " The recording has no sound.", true);
            return;
        }
        takeXzero = 0;
        takeX = audio.begin(sidecar(xefPath), false, e);
        if (!takeX) {
            say(e, true);
        }
    }

    void soundXefDone(bool keep) {
        if (!takeX) {
            return;
        }
        double a, n;
        std::string w = sidecar(xefPath);
        bool ok = Audio::end(takeX, a, n);
        if (!ok || !keep) {
            removeFile(w);
            return;
        }
        if (takeXzero > 0) {
            Audio::shift(w, a - takeXzero);
        }
    }

    static const char* videoExt(int i) {
        static const char* const X[] = { ".mp4", ".mov", ".mkv", ".mov", ".png" };
        return X[i];
    }

    // The picture is encoded first; the sound is added to the finished file without touching the picture
    // again.
    bool addSound(const std::string& video, const std::string& wav, double late, double secs, bool own) {
        // pictures keep their sound beside them
        if (rec.kind() == 2) {
            muxVideo = sidecar(video);
            muxTmp = side(video, "_sound.wav");
            muxWav.clear();
            muxOwn = false;
            std::vector<std::string> a = { enc.ffmpeg, "-hide_banner", "-loglevel", "error", "-y" };
            char b[64];
            if (late < 0) {
                snprintf(b, 64, "%.4f", -late);
                a.insert(a.end(), { "-ss", b });
            }
            snprintf(b, 64, "adelay=%d:all=1,apad", (int)std::lround(std::max(0., late) * 1000));
            a.insert(a.end(), { "-i", wav, "-af", b });
            snprintf(b, 64, "%.4f", secs);
            a.insert(a.end(), { "-t", b, "-c:a", "pcm_s16le", muxTmp });
            return mux.start(a, plat::configDir() + "/sound.log");
        }
        size_t d = video.find_last_of('.');
        muxVideo = video;
        muxTmp = video.substr(0, d) + "_sound" + video.substr(d);
        muxWav = wav;
        muxOwn = own;
        std::vector<std::string> a = { enc.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", video };
        char b[64];
        if (late < 0) {
            snprintf(b, 64, "%.4f", -late);
            a.insert(a.end(), { "-ss", b });
        }
        a.insert(a.end(),
                 { "-i", wav, "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy", "-c:a",
                   rec.kind() == 1 ? "pcm_s16le" : "aac", "-b:a", "256k" });
        if (late > .0005) {
            snprintf(b, 64, "adelay=%d:all=1,apad", (int)std::lround(late * 1000));
            a.insert(a.end(), { "-af", b });
        } else {
            a.insert(a.end(), { "-af", "apad" });
        }
        snprintf(b, 64, "%.4f", secs);
        a.insert(a.end(), { "-t", b });
        if (video.substr(d) != ".mkv") {
            a.insert(a.end(), { "-movflags", "+faststart" });
        }
        a.push_back(muxTmp);
        return mux.start(a, plat::configDir() + "/sound.log");
    }

    void muxPoll() {
        int c;
        if (muxVideo.empty() || !mux.exited(c)) {
            return;
        }
        bool ok = !c && plat::exists(muxTmp);
        if (ok) {
            ok = removeFile(muxVideo) && plat::moveFile(muxTmp, muxVideo);
        } else {
            removeFile(muxTmp);
        }
        if (ok) {
            if (muxOwn) {
                removeFile(muxWav);
            }
            say(muxDone);
        } else {
            muxOwn = false;
            say("The sound could not be added. The video has no sound; the sound is beside it as a .wav "
                "file.",
                true);
        }
        saved = muxVideo;
        if (muxAsk) {
            pend.push_back(muxVideo);
            pendFresh = true;
        }
        muxVideo.clear();
    }

    bool muxAsk = false;

    static bool removeFile(const std::string& p) {
        plat::removeFile(p);
        return !plat::exists(p);
    }

    // ---- a second display ----
    struct Screen {
        GLFWmonitor* m;
        std::string name, label;
        int x, y, w, h;
    };

    static std::vector<Screen> screens() {
        std::vector<Screen> r;
        int n = 0;
        GLFWmonitor** m = glfwGetMonitors(&n);
        for (int i = 0; i < n; i++) {
            const GLFWvidmode* v = glfwGetVideoMode(m[i]);
            if (!v) {
                continue;
            }
            Screen s;
            s.m = m[i];
            const char* a = glfwGetMonitorName(m[i]);
            s.name = a ? a : "Display";
            glfwGetMonitorPos(m[i], &s.x, &s.y);
            s.w = v->width;
            s.h = v->height;
            s.label = std::to_string(i + 1) + ": " + s.name + "  " + std::to_string(s.w) + " x " +
                std::to_string(s.h);
            r.push_back(s);
        }
        return r;
    }

    void closeSecond() {
        if (win2) {
            glfwDestroyWindow(win2);
            win2 = nullptr;
            glfwMakeContextCurrent(win);
        }
        dispOn = false;
    }

    void openSecond() {
        closeSecond();
        auto s = screens();
        int k = -1;
        if (dispTo >= 0) {
            if (dispTo < (int)s.size() && (dispName.empty() || s[dispTo].name == dispName)) {
                k = dispTo;
            } else {
                for (int i = 0; i < (int)s.size(); i++) {
                    if (s[i].name == dispName) {
                        k = i;
                    }
                }
            }
            if (k < 0) {
                say("That display is not connected.", true);
                return;
            }
        }
        glfwWindowHint(GLFW_DECORATED, k < 0);
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
        glfwWindowHint(GLFW_SCALE_TO_MONITOR, 0);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        win2 = glfwCreateWindow(k < 0 ? 960 : s[k].w, k < 0 ? 540 : s[k].h, APP_NAME " view", nullptr, win);
        glfwDefaultWindowHints();
        glfwMakeContextCurrent(win);
        if (!win2) {
            say("The second window could not be opened.", true);
            return;
        }
        if (k >= 0) {
            glfwSetWindowPos(win2, s[k].x, s[k].y);
            glfwSetWindowSize(win2, s[k].w, s[k].h);
            dispTo = k;
            dispName = s[k].name;
        }
        storeDevices();
        glfwSetWindowUserPointer(win2, this);
        glfwShowWindow(win2);
        glfwSetScrollCallback(win2, [](GLFWwindow* w, double, double y) {
            ((App*)glfwGetWindowUserPointer(w))->wheel2 += (float)y;
        });
        glfwSetKeyCallback(win2, [](GLFWwindow* w, int k, int, int a, int) {
            if (k == GLFW_KEY_ESCAPE && a == GLFW_PRESS) {
                ((App*)glfwGetWindowUserPointer(w))->close2 = true;
            }
            if (k == GLFW_KEY_F11 && a == GLFW_PRESS) {
                ((App*)glfwGetWindowUserPointer(w))->full2 = true;
            }
        });
        glfwMakeContextCurrent(win2);
        glfwSwapInterval(0);
        glfwMakeContextCurrent(win);
        dispOn = true;
    }

    // Orbit, pan and zoom work in the second window as well.
    void secondInput() {
        if (!win2) {
            return;
        }
        if (close2 || glfwWindowShouldClose(win2)) {
            close2 = false;
            closeSecond();
            return;
        }
        if (full2) {
            full2 = false;
            secondFull();
        }
        double x, y;
        glfwGetCursorPos(win2, &x, &y);
        static double px = 0, py = 0;
        static int held_ = 0;
        int w, h;
        glfwGetWindowSize(win2, &w, &h);
        int b = glfwGetMouseButton(win2, 0) || glfwGetMouseButton(win2, 2) ? 1
            : glfwGetMouseButton(win2, 1)                                  ? 2
                                                                           : 0;
        float dx = (float)(x - px), dy = (float)(y - py);
        px = x;
        py = y;
        bool first = b != held_;
        held_ = b;
        bool ok = !look.flat && !lockView && !exporting;
        if (ok && b && !first && (dx || dy)) {
            usePath = false;
            if (b == 1) {
                cam.yaw -= dx * .3f;
                cam.pitch = std::max(-89.f, std::min(89.f, cam.pitch + dy * .3f));
            } else {
                V3 r, u;
                cam.axes(r, u);
                float s = 2 * cam.dist * std::tan(cam.fov * .0087266f) / std::max(1, h);
                V3 d = u * (dy * s) - r * (dx * s);
                cam.target = cam.target + d;
                if (follow) {
                    followPan = followPan + d;
                }
            }
        }
        if (ok && wheel2) {
            usePath = false;
            cam.dist = std::max(.15f, std::min(20.f, cam.dist * std::pow(.88f, wheel2)));
        }
        wheel2 = 0;
    }

    void drawSecond() {
        if (!win2) {
            return;
        }
        if (dispTo >= 0 && dispTo >= (int)screens().size()) {
            closeSecond();
            say("The second display was disconnected.");
            return;
        }
        int W, H;
        glfwGetFramebufferSize(win2, &W, &H);
        if (W < 16 || H < 16) {
            return;
        }
        auto& r = RES[out.res];
        int w = W, h = H;
        if (!dispFill) {
            float a = (float)r.w / r.h;
            w = std::min(W, (int)std::lround(H * a));
            h = std::min(H, (int)std::lround(w / a));
        }
        ren.useSet(3);
        render(w, h);
        if (dispAcc) {
            accessories(w, h);
        }
        GLuint tx = ren.texture();
        ren.useSet(0);
        glFlush();
        glfwMakeContextCurrent(win2);
        GLuint fb;
        G.CreateFramebuffers(1, &fb);
        G.NamedFramebufferTexture(fb, GL_COLOR_ATTACHMENT0, tx, 0);
        G.BindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, W, H);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        int x = (W - w) / 2, y = (H - h) / 2;
        G.BlitNamedFramebuffer(fb, 0, 0, 0, w, h, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        G.DeleteFramebuffers(1, &fb);
        glfwSwapBuffers(win2);
        glfwMakeContextCurrent(win);
    }

    void popOut() {
        dispMode = 1;
        dispTo = -1;
        openSecond();
    }

    // Fills whichever display the popped-out window is on, and back.
    void secondFull() {
        static int x, y, w, h;
        static GLFWwindow* of = nullptr;
        static bool on = false;
        if (of != win2) {
            of = win2;
            on = !glfwGetWindowAttrib(win2, GLFW_DECORATED);
            if (on) {
                return;
            }
        }
        if (dispTo >= 0) {
            return;
        }
        on = !on;
        if (on) {
            glfwGetWindowPos(win2, &x, &y);
            glfwGetWindowSize(win2, &w, &h);
            int cx = x + w / 2, cy = y + h / 2;
            auto s = screens();
            if (s.empty()) {
                return;
            }
            Screen b = s[0];
            for (auto& q : s) {
                if (cx >= q.x && cx < q.x + q.w && cy >= q.y && cy < q.y + q.h) {
                    b = q;
                }
            }
            glfwSetWindowAttrib(win2, GLFW_DECORATED, GLFW_FALSE);
            glfwSetWindowPos(win2, b.x, b.y);
            glfwSetWindowSize(win2, b.w, b.h + 1);
        } else {
            glfwSetWindowAttrib(win2, GLFW_DECORATED, GLFW_TRUE);
            glfwSetWindowPos(win2, x, y);
            glfwSetWindowSize(win2, w, h);
        }
    }

    // A small pop-out button in the corner of the viewport, faint until the mouse is near.
    void popButton(float x, float y, float w) {
        using namespace ImGui;
        if (mode == Mode::None || !showBars) {
            return;
        }
        float b = GetFrameHeight() * 1.1f;
        ImVec2 m = GetIO().MousePos;
        bool near_ = m.x > x && m.x < x + b * 6 && m.y > y && m.y < y + b * 5;
        SetNextWindowPos({ x + 6, y + 6 });
        SetNextWindowSize({ b, b });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
        PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1, 1 });
        SetNextWindowBgAlpha(0);
        PushStyleVar(ImGuiStyleVar_Alpha, near_ || moved() ? 1.f : .35f);
        Begin("##pop", 0,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        if (Button("##p", { b, b })) {
            if (moved()) {
                closeSecond();
            } else {
                popOut();
            }
        }
        tip(moved() ? "Put the viewport back into this window"
                    : "Pop out the viewport, so you can move it to any monitor. F11 there fills that screen, "
                      "Esc puts it back.");
        ImVec2 a = GetItemRectMin();
        auto* d = GetWindowDrawList();
        ImU32 k = grey(230);
        float u = b / 10;
        (void)w;
        ImVec2 L[5] = { { a.x + 5 * u, a.y + 3 * u },
                        { a.x + 2.6f * u, a.y + 3 * u },
                        { a.x + 2.6f * u, a.y + 7.4f * u },
                        { a.x + 7 * u, a.y + 7.4f * u },
                        { a.x + 7 * u, a.y + 5 * u } };
        d->AddPolyline(L, 5, k, 0, 1.5f);
        ImVec2 p{ a.x + 4.8f * u, a.y + 5.2f * u }, q{ a.x + 7.8f * u, a.y + 2.2f * u };
        if (moved()) {
            std::swap(p, q);
        }
        float z = moved() ? -1.f : 1.f;
        d->AddLine(p, q, k, 1.5f);
        d->AddLine(q, { q.x - 2 * u * z, q.y }, k, 1.5f);
        d->AddLine(q, { q.x, q.y + 2 * u * z }, k, 1.5f);
        End();
        PopStyleVar(3);
    }

    bool moved() const { return win2 && dispMode == 1; }

    // ---- recording ----
    std::string nextVideo;

    std::string outName() {
        if (!nextVideo.empty()) {
            return nextVideo;
        }
        if (videoDir.empty()) {
            videoDir = plat::videosDir();
        }
        char c = videoDir.find('\\') != std::string::npos ? '\\' : '/';
        return videoDir + c + "Kinect_" + plat::timestamp() + videoExt(videoType);
    }

    bool begin(const std::string& path_) {
        std::string p = path_, x = p.size() > 4 ? p.substr(p.size() - 4) : "";
        for (auto& c : x) {
            c = (char)tolower(c);
        }
        const int kind = x == ".png" ? 2 : x == ".mov" && videoType == 3 ? 1 : 0;
        if (!enc.ready()) {
            say("Still checking which video encoders work. Try again in a moment.", true);
            return false;
        }
        if (!kind && enc.list.empty()) {
            say("No working video encoder. Keep ffmpeg.exe in the same folder as " APP_EXE ".", true);
            return false;
        }
        // pictures get a folder of their own
        if (kind == 2) {
            size_t c = p.find_last_of("\\/");
            std::string dir = p.substr(0, p.size() - 4), n = dir.substr(c == std::string::npos ? 0 : c + 1),
                        d = dir;
            for (int k = 2; plat::exists(d) && k < 1000; k++) {
                d = dir + " " + std::to_string(k);
            }
            if (!plat::makeDir(d)) {
                say("Could not create the folder " + d, true);
                return false;
            }
            p = d + (d.find('\\') != std::string::npos ? "\\" : "/") + n + ".png";
        }
        std::string err;
        auto& r = RES[out.res];
        if (!enc.list.empty()) {
            out.enc = std::max(0, std::min(out.enc, (int)enc.list.size() - 1));
        }
        Encoder e0{};
        const Encoder& en = kind ? e0 : enc.list[out.enc];
        if (!rec.start(enc.ffmpeg, en, p, r.w, r.h, out.fps, CQ[out.quality] + (en.hevc ? 2 : 0), err, kind,
                       clearBg)) {
            say(err, true);
            return false;
        }
        saved.clear();
        say("");
        return true;
    }

    void toggleRec() {
        if (rec.active()) {
            if (!exporting) {
                rec.requestFinish();
            }
            return;
        }
        if (mode == Mode::None) {
            return;
        }
        if (begin(outName())) {
            recStart = plat::now();
            recSent = 0;
            recLate = false;
            std::string e;
            takeHeard = ownSound();
            if (takeHeard || (recAudio && (audio.mic() || audio.openMic(micPick, e)))) {
                takeV = audio.begin(sidecar(rec.path()), takeHeard, e);
            }
            if (!plat::env("KC_TIMES").empty()) {
                fprintf(stderr, "video starts at %.4f\n",
                        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
                                .count() -
                            (plat::now() - recStart));
            }
            if (!e.empty()) {
                say(e + " The video has no sound.", true);
            }
        }
    }

    void beginExport(const std::string& p) {
        if (p.empty() || mode != Mode::File || xef.count() < 1) {
            return;
        }
        if (xef.indexing() || (pair && xef2.indexing())) {
            say("The recording is still being scanned. Try again when the scan is done.", true);
            return;
        }
        if (follow && !job.finished()) {
            say("Follow is still tracking through the clip. Try again when it is done.", true);
            return;
        }
        if (!begin(p)) {
            return;
        }
        exporting = true;
        exK = 0;
        exN = (long long)std::floor((end() - in) / speed * out.fps + 1e-3) + 1;
        glfwSwapInterval(0);
    }

    void endCheck() {
        muxPoll();
        if (rec.active() && rec.failed() && !rec.finalizing()) {
            rec.requestFinish();
        }
        if (rec.active() && rec.done()) {
            bool cancelled = exporting && exK < exN, wasExport = exporting;
            exporting = false;
            glfwSwapInterval(1);
            long long n = rec.frames();
            int fps = rec.fps();
            std::string p = rec.path();
            bool good = rec.finish();
            const bool pics = rec.kind() == 2;
            double secs = (double)n / fps;
            if (good) {
                double a = 0, len = 0;
                std::string wav = sidecar(p);
                bool sound = false;
                double late = 0, st = 0;
                bool own_ = true;
                if (takeV) {
                    sound = Audio::end(takeV, a, len);
                    late = a - recStart + (takeHeard ? 0 : soundSync * .001);
                    if (!sound) {
                        removeFile(wav);
                    }
                } else if (wasExport && ownSound() && std::fabs(speed - 1) < .01f) {
                    wav = sidecar(path);
                    st = in;
                    late = soundSync * .001 - st;
                    own_ = false;
                    sound = plat::exists(wav);
                }
                char b[64];
                snprintf(b, 64, "%.1f s", secs);
                muxDone =
                    std::string(cancelled ? "Stopped early, saved " : "Saved ") + b + " of video with sound.";
                if (pics) {
                    muxDone = std::string(cancelled ? "Stopped early, saved " : "Saved ") +
                        std::to_string(n) + " pictures, with the sound beside them.";
                }
                muxAsk = !wasExport && askName && !pics;
                if (sound) {
                    if (addSound(p, wav, late, secs, own_)) {
                        say("Adding the sound...");
                        return;
                    }
                    muxVideo.clear();
                    say("The sound could not be added.", true);
                }
            } else if (takeV) {
                double a, len;
                std::string wav = sidecar(p);
                Audio::end(takeV, a, len);
                removeFile(wav);
            }
            if (good && pics) {
                char b[16];
                snprintf(b, 16, "_%05d.png", 1);
                saved = side(p, b);
                say(std::string(cancelled ? "Stopped early, saved " : "Saved ") + std::to_string(n) +
                    (clearBg ? " see-through pictures." : " pictures."));
            } else if (good) {
                if (!wasExport && askName) {
                    pend.push_back(p);
                    pendFresh = true;
                }
                char b[64];
                snprintf(b, 64, "%.1f s", (double)n / fps);
                saved = p;
                say(std::string(cancelled ? "Stopped early, saved " : "Saved ") + b + " of video.");
            } else {
                say("The video could not be written. " + rec.log(), true);
            }
        }
    }

    // ---- per-frame work ----
    void extras(const FramePtr& f) {
        held = f;
        ov.setBody(f->data[kSkel] ? (const BodyFrameRec*)f->data[kSkel] : nullptr);
        if (ex.floor && !ov.hasFloor() || ov.estimated()) {
            if (f->data[kDepth]) {
                if ((uintptr_t)f->data[kDepth] & 1) {
                    std::vector<uint16_t> t(DW * DH);
                    memcpy(t.data(), f->data[kDepth], DW * DH * 2);
                    ov.estimateFloor(t.data(), calib());
                } else {
                    ov.estimateFloor((const uint16_t*)f->data[kDepth], calib());
                }
            }
        }
    }

    // Distance to the nearest real subject, eased from frame to frame so the light does not flicker.
    void findNear(const uint8_t* src, bool jump, float& nz) {
        if (!src) {
            return;
        }
        std::vector<uint16_t> z;
        z.reserve(6000);
        for (int i = 0; i < DW * DH; i += 37) {
            uint16_t d;
            memcpy(&d, src + i * 2, 2);
            if (d >= 500 && d < 8000 && d * .001f >= look.zmin && d * .001f <= look.zmax) {
                z.push_back(d);
            }
        }
        if (z.size() < 50) {
            return;
        }
        auto n = z.begin() + z.size() / 25;
        std::nth_element(z.begin(), n, z.end());
        float v = *n * .001f;
        nz = jump ? v : nz + (v - nz) * .15f;
    }

    const uint8_t* bare(const Frame& f) { return room.apply(f.data[kDepth], live.is360); }

    void show(const FramePtr& f, int i, unsigned k) {
        bool jump = shownIdx < 0 || i < shownIdx || i > shownIdx + 15;
        if (jump) {
            ren.resetTrail();
        }
        {
            const uint8_t* d = bare(*f);
            findNear(d, jump, ren.nearZ);
            ren.upload(*f, d);
        }
        extras(f);
        shownIdx = i;
        shownKinds = k;
        nextIdx = -1;
        nextHold.reset();
    }

    bool gimbal() const { return rotX || rotY || rotZ || holdPos; }

    // The part of the sensor's own movement that should be undone, axis by axis.
    Pose undo(const Pose& p) const {
        Pose q = gimbalRef.inverse() * p, r;
        if (rotX && rotY && rotZ) {
            r = q;
            r.t = V3();
        } else {
            float y, x, z;
            q.euler(y, x, z);
            r = Pose::fromEuler(rotY ? y : 0, rotX ? x : 0, rotZ ? z : 0);
        }
        if (holdPos) {
            r.t = q.t;
        }
        return r;
    }

    bool steady(bool wait = false) {
        stab = stabRaw;
        bool r = steady_(wait);
        stabRaw = stab;
        if (pair) {
            Pose m = pairPose();
            if (pairFront) {
                stab = m.inverse() * stab;
            }
            poseB = pairFront ? Pose() : m;
        }
        return r;
    }

    bool steady_(bool wait) { // false: the answer for this frame is still being worked out
        if (!gimbal() || mode == Mode::Cloud || scan.on()) {
            stab = Pose();
            if (gimbalWas) {
                motionLive.reset();
                gimbalWas = false;
            }
            return true;
        }
        gimbalWas = true;
        if (mode == Mode::File) {
            if (!motion.active() && !xef.indexing() && xef.count()) {
                motion.start(&xef, calib());
            }
            if (shownIdx < 0) {
                return true;
            }
            double a = xef.timeOf(shownIdx),
                   s = a + (ren.mix > 0 ? ren.mix * (xef.timeOf(shownIdx + 1) - a) : 0);
            Pose p;
            bool ok = motion.at(xef, s, p);
            if (ok) {
                sensorPose = p;
            } else if (wait) {
                return false;
            }
        } else if (mode == Mode::Live) {
            sensorPose = motionLive.pose();
            gimbalLost = motionLive.lost();
        }
        stab = undo(sensorPose);
        return true;
    }

    void scanFrame(const FramePtr& f) {
        if (scan.state() != Scanner::Scanning || !f || !f->data[kDepth]) {
            return;
        }
        static std::vector<uint16_t> d(DW * DH);
        memcpy(d.data(), f->data[kDepth], DW * DH * 2);
        scan.frame(d.data(), ren.depthTex(), ren.colorTex(), ren.mapTex(), ren.hasColor());
    }

    void startScan() {
        stopFollow();
        usePath = false;
        if (gen > 1) {
            setGen(1);
        }
        if (!scan.start(scanSet)) {
            say("The graphics card has no room for this level of detail. Choose a lower one.", true);
            return;
        }
        if (mode == Mode::File) {
            scanNext = std::max(0, xef.frameAt(in));
            play = false;
        }
        cam = Camera();
        cam.target = mir(scan.center());
        cam.dist = scanSet.size * 1.9f;
        cam.pitch = 12;
        cam.yaw = 0;
        look.flat = false;
    }

    void render(int w, int h) {
        ren.pose = scan.on() ? &scan.pose() : &stab;
        ov.pose = ren.pose;
        ov.box = nullptr;
        Look keepL = look;
        if (scan.on()) {
            V3 c = scan.center();
            boxf[0] = c.x;
            boxf[1] = c.y;
            boxf[2] = c.z;
            boxf[3] = scan.size();
            ov.box = boxf;
            bool mr = look.mirror;
            int lk = scanLook;
            ren.under = [this, mr, lk](const float* m, V3 e) {
                scan.draw(m, e, mr, lk);
            };
            ren.points_on = scanPoints && scan.state() != Scanner::Done;
            look.color = 3;
            look.solid[0] = .25f;
            look.solid[1] = .8f;
            look.solid[2] = 1;
            look.surface = look.crisp = false;
            look.soft = look.trail = look.fringe = look.shade = look.scatter = 0;
            look.points = 1;
            look.sizeMode = 2;
            look.sizePx = 1.6f;
            look.density = .35f;
            look.people = false;
            look.zmin = .3f;
            look.zmax = 6;
        } else {
            ren.under = nullptr;
            ren.points_on = true;
            if (scanSetupOpen && mode != Mode::None && mode != Mode::Cloud) {
                boxf[0] = scanSet.side;
                boxf[1] = scanSet.height;
                boxf[2] = scanSet.distance;
                boxf[3] = scanSet.size;
                ov.box = boxf;
            }
        }
        const bool two = pair && !scan.on();
        ren.pose2 = &poseB;
        ren.show1 = !two || pairShow != 2;
        ren.show2 = two && pairShow != 1 && pairNow;
        draw_(w, h);
        look = keepL;
    }

    bool scanSetupOpen = false, scanOpen = false;

    void draw_(int w, int h) {
        ren.fine = ov.fine = fine ? std::min(1.f, 1080.f / RES[out.res].h) : 1;
        ren.draw(w, h, shown, look, msaa);
    }

    void accessories(int w, int h) {
        if (!look.flat || mode == Mode::Cloud) {
            ov.draw(ren.overlayFbo(), w, h, shown, ex, look.mirror);
            if (pair && ex.frustum && !scan.on()) {
                Extras f;
                f.frustum = true;
                memcpy(f.frustumC, ex.rayC, 12);
                memcpy(f.rayC, ex.rayC, 12);
                auto* k = ov.pose;
                auto* bx = ov.box;
                ov.pose = &poseB;
                ov.box = nullptr;
                ov.draw(ren.overlayFbo(), w, h, shown, f, look.mirror);
                ov.pose = k;
                ov.box = bx;
            }
        }
    }

    size_t budget() { return (size_t)cacheGB << 30; }

    // Frame generation: between two sensor frames, show gen - 1 extra ones. step / gen says how far along we
    // are.
    void between(const FramePtr& a, const FramePtr& b, int id) {
        ren.mix = 0;
        if (!a || !b || !b->data[kDepth] || step <= 0) {
            return;
        }
        if (nextIdx != id) {
            ren.setNext(*b, bare(*b));
            nextIdx = id;
            nextHold = b;
        }
        ren.mix = (float)step / gen;
    }

    // Skeletons move with the points.
    void blendBodies() {
        static bool was = false;
        if (!ex.needBody() || !held || !held->data[kSkel]) {
            return;
        }
        bool on = ren.mix > 0 && nextHold && nextHold->data[kSkel];
        if (!on && !was) {
            return;
        }
        was = on;
        BodyFrameRec p, q;
        memcpy(&p, held->data[kSkel], sizeof p);
        if (on) {
            memcpy(&q, nextHold->data[kSkel], sizeof q);
            for (int i = 0; i < 6; i++) {
                if (p.body[i].tracked && q.body[i].tracked && p.body[i].id == q.body[i].id) {
                    for (int j = 0; j < 25; j++) {
                        auto& u = p.body[i].pos[j];
                        auto& v = q.body[i].pos[j];
                        u.x += (v.x - u.x) * ren.mix;
                        u.y += (v.y - u.y) * ren.mix;
                        u.z += (v.z - u.z) * ren.mix;
                    }
                }
            }
        }
        ov.setBody(&p);
    }

    // The sensor frame to start from at time s, and in `step` how many generated frames past it.
    int baseFrame(double s, int last) {
        int i = xef.frameAt(s);
        step = 0;
        if (gen < 2 || i < 0) {
            return i;
        }
        if (i > 0 && xef.timeOf(i) > s + 1e-4) {
            i--;
        }
        if (i >= last) {
            return i;
        }
        double a = xef.timeOf(i), d = xef.timeOf(i + 1) - a;
        if (d <= 0 || d > .25) {
            return xef.frameAt(s);
        }
        step = std::max(0, (int)std::floor((s - a) / d * gen + .5));
        if (step >= gen) {
            step = 0;
            i++;
        }
        return i;
    }

    void updateFile(double dt) {
        findCalib();
        int n = xef.count();
        if (!n) {
            return;
        }
        double e = end();
        if (scan.state() == Scanner::Scanning &&
            scanNext >= 0) { // a recording is scanned frame by frame, as fast as the PC manages
            if (xef.indexing() && scanNext >= n - 1) {
                return;
            }
            int b = xef.frameAt(e);
            if (scanNext > b) {
                scan.finish();
                scanNext = -1;
                say("Scanned to the end of the recording. Save the model in Tools.");
                return;
            }
            unsigned k = kinds();
            cache.aim(scanNext, xef.frameAt(in), b, false, k, budget());
            if (auto f = cache.get(scanNext)) {
                ren.mix = 0;
                step = 0;
                show(f, scanNext, k);
                scanFrame(f);
                t = xef.timeOf(scanNext);
                static const int hop = std::max(1, atoi(("0" + plat::env("KC_SCAN_HOP")).c_str()));
                scanNext += hop;
            }
            play = false;
            return;
        }
        if (play && !buffering) {
            t += dt * speed;
            if (t > e) {
                if (loop) {
                    t = in;
                } else {
                    t = e;
                    play = false;
                }
            }
        }
        t = std::max(0., std::min(t, xef.duration()));
        unsigned k = kinds();
        int a = xef.frameAt(in), b = xef.frameAt(e), i = baseFrame(t, b);
        if (i < a || i > b) {
            a = 0;
            b = n - 1;
        }
        cache.aim(i, a, b, loop, k, budget());
        buffering = false;
        if (i != shownIdx || k != shownKinds) {
            if (auto f = cache.get(i)) {
                show(f, i, k);
            } else {
                buffering = true;
            }
        }
        if (step && i == shownIdx) {
            between(held, nextIdx == i + 1 ? nextHold : cache.get(i + 1), i + 1);
        } else {
            ren.mix = 0;
        }
        blendBodies();
        pairFile(false);
    }

    void updateLive() {
        roomPoll();
        pairLive();
        live.kinds = kinds();
        auto f = live.latest();
        // one frame behind, so there is always a next one to move to
        if (gen > 1) {
            if (f && f != liveNext) {
                liveCur = liveNext ? liveNext : f;
                liveNext = f;
                liveAt = plat::now();
                liveSeq++;
            }
            f = liveCur;
        } else {
            liveNext.reset();
            liveCur.reset();
            ren.mix = 0;
        }
        if (f && f.get() != liveShown) {
            const uint8_t* bd = bare(*f);
            findNear(bd, !liveShown, ren.nearZ);
            liveHold = f;
            liveShown = f.get();
            ren.upload(*f, bd);
            extras(f);
            liveFollow(*f, 0);
            if (gimbal() && !scan.on()) {
                std::vector<uint16_t> d(DW * DH);
                memcpy(d.data(), f->data[kDepth], DW * DH * 2);
                motionLive.step(d.data());
            }
            scanFrame(f);
        }
        Calib c;
        if (live.takeCalib(c)) {
            own = c;
            haveOwn = true;
            if (live.is360) {
                liveOwn = true;
            } else {
                own.save(calibPath());
            }
            applyCalib();
        }
        if (gen > 1 && liveHold && liveNext && liveNext != liveHold &&
            std::llabs(liveNext->time - liveHold->time) < 2500000) {
            step = std::min(
                gen - 1,
                (int)std::floor((plat::now() - liveAt) /
                                    std::max(.02, std::llabs(liveNext->time - liveHold->time) * 1e-7) * gen +
                                .25));
            between(liveHold, liveNext, -2 - (liveSeq & 0xFFFFFF));
        } else {
            ren.mix = 0;
        }
        blendBodies();
    }

    // Brings everything to moment `at` of the recording for an offline render. false: not ready yet.
    bool seek(double at, bool first) {
        unsigned k = kinds();
        int b = xef.frameAt(end());
        t = at;
        int i = baseFrame(t, b);
        cache.aim(i, 0, b, false, k, budget());
        if (i != shownIdx || k != shownKinds) {
            FramePtr f = cache.wait(i, 2);
            if (!f) {
                f = xef.load(i, k);
            }
            if (f) {
                show(f, i, k);
            }
        }
        if (step) {
            FramePtr f = nextIdx == i + 1 ? nextHold : cache.wait(i + 1, 2);
            if (!f) {
                f = xef.load(i + 1, k);
            }
            between(held, f, i + 1);
        } else {
            ren.mix = 0;
        }
        blendBodies();
        pairFile(true);
        if (!steady(true)) {
            plat::sleepMs(3);
            return false;
        }
        shown = usePath && keys.size() > 1 ? pathAt(t) : cam;
        if (follow) {
            applyFollow(0, true);
        }
        ren.dt = 1.f / out.fps;
        if (first) {
            ren.resetTrail();
            if (held) {
                findNear(bare(*held), true, ren.nearZ);
            }
        }
        return true;
    }

    void exportStep() {
        ren.useSet(1);
        double stopAt = plat::now() + .03;
        auto& r = RES[out.res];
        ren.alpha = rec.kind() && clearBg;
        while (exK < exN && plat::now() < stopAt && !rec.failed()) {
            if (!seek(in + (double)exK / out.fps * speed, !exK)) {
                break;
            }
            render(r.w, r.h);
            if (accInVideo) {
                accessories(r.w, r.h);
            }
            if (!rec.submit(ren.texture(), 1, true)) {
                break;
            }
            exK++;
        }
        ren.alpha = false;
        if (exK >= exN) {
            rec.requestFinish();
        }
    }

    // ---- point clouds as files, one per video frame ----
    void beginSeq(const std::string& parent) {
        if (parent.empty() || mode != Mode::File || busy() || xef.count() < 1) {
            return;
        }
        if (xef.indexing() || (pair && xef2.indexing())) {
            say("The recording is still being scanned. Try again when the scan is done.", true);
            return;
        }
        if (follow && !job.finished()) {
            say("Follow is still tracking through the clip. Try again when it is done.", true);
            return;
        }
        char c = parent.find('\\') != std::string::npos ? '\\' : '/';
        std::string n = "Points_" + plat::timestamp();
        seqDir = parent + (parent.back() == '\\' || parent.back() == '/' ? "" : std::string(1, c)) + n;
        std::string e;
        seqN = (long long)std::floor((end() - in) / speed * out.fps + 1e-3) + 1;
        if (!seq.start(seqDir, "points", out.fps, (int)seqN, seqAxis, e)) {
            say(e, true);
            return;
        }
        seqK = 0;
        seqOn = true;
        say("");
        saved.clear();
    }

    void seqStep() {
        double stopAt = plat::now() + .03;
        while (seqK < seqN && plat::now() < stopAt && !seq.failed()) {
            if (!seek(in + (double)seqK / out.fps * speed, !seqK)) {
                return;
            }
            ren.pose = &stab;
            ren.under = nullptr;
            ren.points_on = true;
            ren.pose2 = &poseB;
            ren.show1 = !pair || pairShow != 2;
            ren.show2 = pair && pairShow != 1 && pairNow;
            ren.fine = 1;
            std::vector<Renderer::CloudPoint> v;
            ren.capture(shown, look, v);
            seq.add(std::move(v));
            seqK++;
        }
        if (seqK >= seqN || seq.failed()) {
            endSeq();
        }
    }

    void endSeq() {
        long long n = seqK;
        bool all = seqK >= seqN, ok = seq.finish((int)n);
        seqOn = false;
        if (!ok) {
            say("The point clouds could not be written. Is the disk full?", true);
            return;
        }
        saved = seq.script();
        say(std::string(all ? "Saved " : "Stopped early, saved ") + std::to_string(n) +
            " point clouds, with a script that loads them into Blender.");
    }

    void recordStep() {
        long long due = (long long)((plat::now() - recStart) * rec.fps()) + 1 - recSent;
        if (due <= 0) {
            return;
        }
        if (rec.submit(ren.texture(), (int)due, false)) {
            recSent += due;
            if (due > 2 && recSent > 10) {
                recLate = true;
            }
        }
    }

    // ---- settings ----
    template <class F>
    void each(F f) {
#define S(x) f(#x, x)
        S(look.color);
        S(look.sizeMode);
        S(look.size);
        S(look.sizeMm);
        S(look.sizePx);
        S(look.points);
        S(look.soft);
        S(look.density);
        S(look.scatter);
        S(look.round);
        S(look.opacity);
        S(look.solid[0]);
        S(look.solid[1]);
        S(look.solid[2]);
        S(look.bg[0]);
        S(look.bg[1]);
        S(look.bg[2]);
        S(look.gradNear[0]);
        S(look.gradNear[1]);
        S(look.gradNear[2]);
        S(look.gradFar[0]);
        S(look.gradFar[1]);
        S(look.gradFar[2]);
        S(look.turbo);
        S(look.exposure);
        S(look.contrast);
        S(look.saturation);
        S(look.irAmp);
        S(look.irGamma);
        S(look.surface);
        S(look.crisp);
        S(look.flat);
        S(ex.frustum);
        S(ex.floor);
        S(ex.cube);
        S(ex.bodies);
        S(ex.orient);
        S(ex.hands);
        S(ex.info);
        S(recColor);
        S(recIR);
        S(recBody);
        S(showPanel);
        S(showTime);
        S(tab);
        S(theme);
        S(thBase[0]);
        S(thBase[1]);
        S(thBase[2]);
        S(thText[0]);
        S(thText[1]);
        S(thText[2]);
        S(thAccent[0]);
        S(thAccent[1]);
        S(thAccent[2]);
        S(askName);
        S(followArea);
        S(followSmooth);
        S(ex.frustumC[0]);
        S(ex.frustumC[1]);
        S(ex.frustumC[2]);
        S(ex.rayC[0]);
        S(ex.rayC[1]);
        S(ex.rayC[2]);
        S(ex.floorA[0]);
        S(ex.floorA[1]);
        S(ex.floorA[2]);
        S(ex.floorB[0]);
        S(ex.floorB[1]);
        S(ex.floorB[2]);
        S(ex.floorAlpha);
        S(ex.bodyC[0]);
        S(ex.bodyC[1]);
        S(ex.bodyC[2]);
        S(ex.jointC[0]);
        S(ex.jointC[1]);
        S(ex.jointC[2]);
        S(ex.bodyOwn);
        S(ex.cubeMono);
        S(look.edge);
        S(look.smooth);
        S(look.shade);
        S(look.edl);
        S(look.lightX);
        S(look.gap);
        S(look.fade);
        S(look.fadeStart);
        S(look.fadeAuto);
        S(look.fringe);
        S(look.trail);
        S(look.trailMix);
        S(look.zmin);
        S(look.zmax);
        S(look.xmin);
        S(look.xmax);
        S(look.ymin);
        S(look.ymax);
        S(look.offX);
        S(look.offY);
        S(look.mirror);
        S(look.people);
        S(look.hideUncolored);
        S(look.noGhost);
        S(out.res);
        S(out.fps);
        S(out.quality);
        S(out.enc);
        S(camSmooth);
        S(msaa);
        S(fine);
        S(bigView);
        S(resBefore);
        S(cacheGB);
        S(threads);
        S(cam.yaw);
        S(cam.pitch);
        S(cam.dist);
        S(cam.fov);
        S(cam.roll);
        S(cam.target.x);
        S(cam.target.y);
        S(cam.target.z);
        S(speed);
        S(spin);
        S(gen);
        S(panelW);
        S(timeH);
        S(rotX);
        S(rotY);
        S(rotZ);
        S(posX);
        S(posY);
        S(posZ);
        S(accInVideo);
        S(ndiOut);
        S(recAudio);
        S(listenOn);
        S(micGain);
        S(listenVol);
        S(soundSync);
        S(videoType);
        S(hadAfterimage);
        S(clearBg);
        S(clearImg);
        S(seqAxis);
        S(room.margin);
        S(room.clean);
        S(pairShow);
        S(pairFront);
        S(pairPlace);
        S(pairDist);
        S(pairTurn);
        S(pairTilt);
        S(pairRoll);
        S(pairX);
        S(pairY);
        S(pairZ);
        S(uiScale);
        S(dispTo);
        S(dispMode);
        S(dispOn);
        S(dispFill);
        S(dispAcc);
        S(holdPos);
        S(imageJpg);
        S(sensorPick);
        S(scanSet.size);
        S(scanSet.distance);
        S(scanSet.side);
        S(scanSet.height);
        S(scanSet.detail);
        S(scanSet.color);
        S(scanLook);
        S(scanFmt);
        S(scanSmooth);
        S(scanBig);
        S(scanPoints);
#undef S
    }

    bool set(const std::string& k, const std::string& v) {
        bool hit = false;
        if (k == "mono") {
            if (v == "0") {
                setTheme(1);
            }
            return true;
        }
        // older presets counted per side
        if (k == "look.upsample") {
            int n = atoi(v.c_str());
            look.points = n * n;
            return true;
        }
        each([&](const char* n, auto& x) {
            if (k == n) {
                std::istringstream(v) >> x;
                hit = true;
            }
        });
        return hit;
    }

    void clampAll() {
        tab = std::max(0, std::min(tab, 8));
        if (tab == 3) {
            tab = 2;
            followOpen = true;
        }
        out.res = std::max(0, std::min(out.res, (int)(sizeof RES / sizeof *RES) - 1));
        out.quality = std::max(0, std::min(out.quality, 2));
        panelW = std::max(14.f, std::min(panelW, 60.f));
        timeH = std::max(4.4f, std::min(timeH, 20.f));
        gen = std::max(1, std::min(gen, 5));
        ndiOut = std::max(0, std::min(ndiOut, 3));
        uiScale = std::max(70.f, std::min(uiScale, 200.f));
        videoType = std::max(0, std::min(videoType, 4));
        seqAxis = std::max(0, std::min(seqAxis, 1));
        room.clean = std::max(0, std::min(room.clean, 3));
        room.margin = std::max(1.f, std::min(room.margin, 50.f));
        pairShow = std::max(0, std::min(pairShow, 2));
        pairFront = pairFront != 0;
        pairPlace = std::max(0, std::min(pairPlace, 3));
        dispMode = std::max(0, std::min(dispMode, 1));
        theme = std::max(0, std::min(theme, 7));
        micGain = std::max(0.f, std::min(micGain, 40.f));
        soundSync = std::max(-500.f, std::min(soundSync, 500.f));
        sensorPick = std::max(0, std::min(sensorPick, 2));
        scanSet.detail = std::max(0, std::min(scanSet.detail, 2));
        scanLook = std::max(0, std::min(scanLook, 2));
        scanFmt = std::max(0, std::min(scanFmt, 3));
        scanSmooth = std::max(0, std::min(scanSmooth, 10));
        ndiSize = std::max(0, std::min(ndiSize, 2));
        resBefore = std::max(0, std::min(resBefore, 6));
        {
            bool ok = false;
            for (int f : FPS) {
                ok |= f == out.fps;
            }
            if (!ok) {
                out.fps = 30;
            }
        }
        look.points = std::max(1, std::min(look.points, 16));
        msaa = msaa >= 8 ? 8 : msaa >= 4 ? 4 : msaa >= 2 ? 2 : 1;
        cacheGB = std::max(1, std::min(cacheGB, 32));
        threads = std::max(1, std::min(threads, 32));
        speed = std::max(.1f, std::min(speed, 4.f));
    }

    std::string factory;
    bool resetAsk = false;

    std::string dump() {
        std::ostringstream o;
        each([&](const char* n, auto& x) { o << n << '=' << x << '\n'; });
        return o.str();
    }

    // Everything back to how the app first opens. Saved presets, recordings and camera paths stay.
    void resetAll() {
        remember();
        stopFollow();
        int keep = tab;
        std::istringstream i(factory);
        std::string l;
        while (std::getline(i, l)) {
            size_t e = l.find('=');
            if (e != std::string::npos) {
                set(l.substr(0, e), l.substr(e + 1));
            }
        }
        tab = keep;
        cam = Camera();
        followPan = V3();
        usePath = false;
        loop = true;
        lockView = false;
        lookSel = -1;
        ren.zoom = 1;
        ren.pan[0] = ren.pan[1] = 0;
        ren.resetTrail();
        clampAll();
        recDir = videoDir = plat::videosDir();
        sdkPath.clear();
        micPick.clear();
        outPick.clear();
        dispName.clear();
        storeDevices();
        audio.closeMic();
        audio.closeOut();
        closeSecond();
        for (const char* f : { "/recdir.txt", "/videodir.txt", "/sdkdir.txt" }) {
            plat::writeFile(plat::configDir() + f, "", 0);
        }
        if (mode == Mode::File) {
            cache.start(&xef, threads);
        }
        shownIdx = -1;
        say("All settings are back to default. Your saved presets are still here.");
    }

    std::string devPath() { return plat::configDir() + "/devices.txt"; }

    void storeDevices() {
        std::string o = "mic=" + micPick + "\nout=" + outPick + "\ndisplay=" + dispName + "\n";
        plat::writeFile(devPath(), o.data(), o.size());
    }

    void loadDevices() {
        std::istringstream i(plat::readText(devPath()));
        std::string l;
        while (std::getline(i, l)) {
            if (!l.empty() && l.back() == '\r') {
                l.pop_back();
            }
            if (l.rfind("mic=", 0) == 0) {
                micPick = l.substr(4);
            }
            if (l.rfind("out=", 0) == 0) {
                outPick = l.substr(4);
            }
            if (l.rfind("display=", 0) == 0) {
                dispName = l.substr(8);
            }
        }
    }

    void loadSettings() {
        factory = dump();
        loadDevices();
        std::istringstream i(plat::readText(plat::configDir() + "/settings.txt"));
        std::string l;
        while (std::getline(i, l)) {
            size_t e = l.find('=');
            if (e != std::string::npos) {
                set(l.substr(0, e), l.substr(e + 1));
            }
        }
        cam = Camera();
        loadMine();
        addAfterimage();
        speed = 1;
        spin = 0;
        clampAll();
        recDir = plat::readText(plat::configDir() + "/recdir.txt");
        videoDir = plat::readText(plat::configDir() + "/videodir.txt");
        sdkPath = plat::readText(plat::configDir() + "/sdkdir.txt");
        if (recDir.empty()) {
            recDir = plat::videosDir();
        }
        if (videoDir.empty()) {
            videoDir = plat::videosDir();
        }
        // version 1.0 defaults had a blue cast
        auto was = [](const float* v, float a, float b, float c) {
            return std::abs(v[0] - a) + std::abs(v[1] - b) + std::abs(v[2] - c) < .01f;
        };
        if (was(look.bg, .02f, .02f, .03f)) {
            look.bg[0] = look.bg[1] = look.bg[2] = 0;
        }
        if (was(look.solid, .85f, .92f, 1)) {
            look.solid[0] = look.solid[1] = look.solid[2] = 1;
        }
    }

    void saveSettings() {
        std::ostringstream o;
        each([&](const char* n, auto& x) { o << n << '=' << x << '\n'; });
        std::string s = o.str();
        plat::writeFile(plat::configDir() + "/settings.txt", s.data(), s.size());
    }

    // ---- UI: laid out like Blender (top bar, viewport, timeline, properties with icon tabs, status bar)
    // ----
    void* hwnd() {
#ifdef _WIN32
        return glfwGetWin32Window(win);
#else
        return nullptr;
#endif
    }

    // Colors: every grey of the interface lies between the background and the text color, so three colors
    // make a theme.
    inline static float thBase[3] = { 0, 0, 0 }, thText[3] = { 1, 1, 1 }, thAccent[3] = { .9f, .9f, .9f };
    int theme = 0;

    struct Theme {
        const char* n;
        float base[3], text[3], accent[3];
    };

    static const Theme* themes(int& n) {
        static const Theme T[] = {
            { "Black", { 0, 0, 0 }, { 1, 1, 1 }, { .9f, .9f, .9f } },
            { "Black and blue", { 0, 0, 0 }, { 1, 1, 1 }, { .278f, .447f, .702f } },
            { "Sculpt, dark grey and orange",
              { .15f, .15f, .155f },
              { .96f, .94f, .9f },
              { .93f, .5f, .13f } },
            { "Graphite and blue", { .13f, .13f, .13f }, { .95f, .95f, .95f }, { .3f, .5f, .8f } },
            { "Midnight and teal", { .02f, .05f, .09f }, { .88f, .95f, 1 }, { .15f, .68f, .66f } },
            { "Warm dark and red", { .09f, .06f, .06f }, { 1, .94f, .9f }, { .82f, .24f, .22f } },
            { "Light", { .97f, .97f, .97f }, { .06f, .06f, .07f }, { .16f, .4f, .75f } }
        };
        n = 7;
        return T;
    }

    void setTheme(int i) {
        int n;
        auto* t = themes(n);
        theme = std::max(0, std::min(i, n));
        if (theme < n) {
            for (int k = 0; k < 3; k++) {
                thBase[k] = t[theme].base[k];
                thText[k] = t[theme].text[k];
                thAccent[k] = t[theme].accent[k];
            }
        }
    }

    static ImVec4 greyV(float v, float a = 1) {
        return { thBase[0] + (thText[0] - thBase[0]) * v / 255, thBase[1] + (thText[1] - thBase[1]) * v / 255,
                 thBase[2] + (thText[2] - thBase[2]) * v / 255, a };
    }

    static ImU32 grey(int v, int a = 255) {
        return ImGui::ColorConvertFloat4ToU32(greyV((float)v, a / 255.f));
    }

    static ImVec4 accent() { return { thAccent[0], thAccent[1], thAccent[2], 1 }; }

    static ImU32 onAccent() {
        return .299f * thAccent[0] + .587f * thAccent[1] + .114f * thAccent[2] > .55f ? IM_COL32(0, 0, 0, 255)
                                                                                      : IM_COL32_WHITE;
    }

    static bool plainAccent() {
        return std::max(thAccent[0], std::max(thAccent[1], thAccent[2])) -
            std::min(thAccent[0], std::min(thAccent[1], thAccent[2])) <
            .08f;
    }

    static void paint() {
        auto* c = ImGui::GetStyle().Colors;
        auto g = [](float v, float a = 1) {
            return greyV(v, a);
        };
        static ImVec4 orig[ImGuiCol_COUNT];
        static bool got = false;
        if (!got) {
            ImGuiStyle d;
            ImGui::StyleColorsDark(&d);
            for (int i = 0; i < ImGuiCol_COUNT; i++) {
                orig[i] = d.Colors[i];
            }
            got = true;
        }
        for (int i = 0; i < ImGuiCol_COUNT; i++) {
            c[i] = g((orig[i].x * .3f + orig[i].y * .59f + orig[i].z * .11f) * 255, orig[i].w);
        }
        c[ImGuiCol_Text] = g(230);
        c[ImGuiCol_TextDisabled] = g(150);
        c[ImGuiCol_WindowBg] = g(20);
        c[ImGuiCol_ChildBg] = g(0, 0);
        c[ImGuiCol_PopupBg] = g(24);
        c[ImGuiCol_Border] = g(74);
        c[ImGuiCol_Separator] = g(66);
        c[ImGuiCol_FrameBg] = g(36);
        c[ImGuiCol_FrameBgHovered] = g(46);
        c[ImGuiCol_FrameBgActive] = g(30);
        c[ImGuiCol_Button] = g(42);
        c[ImGuiCol_ButtonHovered] = g(62);
        c[ImGuiCol_ButtonActive] = g(34);
        c[ImGuiCol_SliderGrab] = g(130);
        c[ImGuiCol_SliderGrabActive] = g(190);
        c[ImGuiCol_CheckMark] = g(255);
        c[ImGuiCol_Header] = g(80);
        c[ImGuiCol_HeaderHovered] = g(74);
        c[ImGuiCol_HeaderActive] = g(84);
        c[ImGuiCol_PlotHistogram] = g(140);
        c[ImGuiCol_ScrollbarBg] = g(0, 0);
        c[ImGuiCol_ScrollbarGrab] = g(84);
    }

    ImU32 acc(float a = 1) const {
        ImVec4 c = accent();
        c.w = a;
        return ImGui::ColorConvertFloat4ToU32(c);
    }

    static void tip(const char* s) {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%s", s);
        }
    }

    // A heading with a thin line, not a box.
    static bool section(const char* n, bool open = true) {
        using namespace ImGui;
        Dummy({ 0, 1 });
        for (auto c : { ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive }) {
            PushStyleColor(c, IM_COL32(0, 0, 0, 0));
        }
        PushStyleVar(ImGuiStyleVar_FramePadding, { 3, 3 });
        bool o = CollapsingHeader(n, open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        PopStyleVar();
        PopStyleColor(3);
        ImVec2 a = GetItemRectMin(), z = GetItemRectMax();
        GetWindowDrawList()->AddLine({ a.x, z.y }, { z.x, z.y }, grey(48));
        Dummy({ 0, 1 });
        return o;
    }

    // Property rows: label on the left, right-aligned; the control fills the rest.
    static float labelW() { return ImGui::GetContentRegionAvail().x * .36f; }

    static void row(const char* label) {
        using namespace ImGui;
        float x = GetCursorPosX(), l = labelW(), t = CalcTextSize(label).x;
        AlignTextToFramePadding();
        (void)t;
        TextUnformatted(label);
        SameLine(x + l + GetStyle().ItemSpacing.x);
        SetNextItemWidth(-1);
    }

    // Drag to slide, click to type. Enter or clicking away keeps the typed number, Esc leaves the old one.
    ImGuiID typeId = 0;
    bool typeFocus = false;
    char typeBuf[32] = "";
    float typeOld = 0;

    bool slide(float* v, float lo, float hi, const char* fmt, bool lg, float w) {
        using namespace ImGui;
        ImGuiID id = GetID("##v");
        auto& io = GetIO();
        SetNextItemWidth(w);
        if (typeId == id) {
            if (typeFocus) {
                SetKeyboardFocusHere();
            }
            bool ok = InputText("##type", typeBuf, sizeof typeBuf,
                                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            bool first = typeFocus;
            typeFocus = false;
            bool esc = IsKeyPressed(ImGuiKey_Escape, false);
            if (!ok && !esc && (first || !IsItemDeactivated())) {
                return false;
            }
            typeId = 0;
            if (esc) {
                return false;
            }
            for (auto& c : typeBuf) {
                if (c == ',') {
                    c = '.';
                }
            }
            char* e;
            float f = strtof(typeBuf, &e);
            if (e == typeBuf || !std::isfinite(f)) {
                return false;
            }
            f = std::max(lo, std::min(hi, f));
            bool ch = f != *v;
            *v = f;
            return ch;
        }
        ImVec2 p = GetCursorScreenPos();
        float h = GetFrameHeight(), r = GetStyle().FrameRounding,
              f = lg ? std::log(std::max(*v, lo) / lo) / std::log(hi / lo) : (*v - lo) / (hi - lo);
        f = std::max(0.f, std::min(1.f, f));
        bool hv = IsMouseHoveringRect(p, { p.x + w, p.y + h });
        auto* dl = GetWindowDrawList();
        dl->AddRectFilled(p, { p.x + w, p.y + h }, grey(hv ? 48 : 36), r);
        if (f > .01f) {
            dl->PushClipRect(p, { p.x + w * f, p.y + h }, true);
            dl->AddRectFilled(p, { p.x + w, p.y + h }, plainAccent() ? grey(hv ? 112 : 96) : acc(), r);
            dl->PopClipRect();
        }
        for (auto c : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                        ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive }) {
            PushStyleColor(c, IM_COL32(0, 0, 0, 0));
        }
        float before = *v;
        bool c = SliderFloat("##v", v, lo, hi, fmt,
                             (lg ? ImGuiSliderFlags_Logarithmic : 0) | ImGuiSliderFlags_NoInput);
        PopStyleColor(5);
        if (IsItemActivated()) {
            typeOld = before;
        }
        float d = 4 * GetStyle().FontScaleDpi;
        bool still = io.MouseDragMaxDistanceSqr[0] < d * d;
        // a press that does not move is a click, not a slide
        if ((IsItemActive() || IsItemDeactivated()) && still && (io.MouseDown[0] || io.MouseReleased[0])) {
            *v = typeOld;
            c = false;
            if (IsItemDeactivated()) {
                typeId = id;
                typeFocus = true;
                snprintf(typeBuf, sizeof typeBuf, "%.5g", *v);
            }
        }
        return c;
    }

    bool num(const char* label, float* v, float lo, float hi, const char* fmt, bool lg = false) {
        ImGui::PushID(label);
        row(label);
        bool c = slide(v, lo, hi, fmt, lg, ImGui::GetContentRegionAvail().x);
        ImGui::PopID();
        return c;
    }

    bool numi(const char* label, int* v, int lo, int hi, const char* fmt) {
        float f = (float)*v;
        bool c = num(label, &f, (float)lo, (float)hi, fmt);
        if (c) {
            *v = (int)std::lround(f);
        }
        return c;
    }

    bool chk(const char* label, bool* v, bool indent = true) {
        using namespace ImGui;
        if (indent) {
            SetCursorPosX(GetCursorPosX() + labelW() + GetStyle().ItemSpacing.x);
        }
        PushStyleColor(ImGuiCol_CheckboxSelectedBg, accent());
        PushStyleColor(ImGuiCol_CheckMark, onAccent());
        bool c = Checkbox(label, v);
        PopStyleColor(2);
        return c;
    }

    static bool combo(const char* label, int* v, const char* items) {
        ImGui::PushID(label);
        row(label);
        bool c = ImGui::Combo("##v", v, items);
        ImGui::PopID();
        return c;
    }

    static bool color(const char* label, float* v) {
        ImGui::PushID(label);
        row(label);
        ImVec2 z{ ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() };
        if (ImGui::ColorButton("##b", { v[0], v[1], v[2], 1 }, ImGuiColorEditFlags_NoTooltip, z)) {
            ImGui::OpenPopup("pick");
        }
        bool c = false;
        if (ImGui::BeginPopup("pick")) {
            c = ImGui::ColorPicker3("##p", v, ImGuiColorEditFlags_NoSidePreview);
            ImGui::EndPopup();
        }
        ImGui::PopID();
        return c;
    }

    static bool range(const char* label, float* a, float* b, float lo, float hi) {
        ImGui::PushID(label);
        row(label);
        bool c = ImGui::DragFloatRange2("##v", a, b, .01f, lo, hi, "%.2f m", "%.2f m");
        ImGui::PopID();
        return c;
    }

    // A button that shows the accent color when it is the main action or the current choice.
    bool pushb(const char* n, ImVec2 z, bool on = true) {
        using namespace ImGui;
        if (on) {
            ImVec4 a = accent(), b = a;
            b.x *= 1.15f;
            b.y *= 1.15f;
            b.z *= 1.15f;
            PushStyleColor(ImGuiCol_Button, a);
            PushStyleColor(ImGuiCol_ButtonHovered, b);
            PushStyleColor(ImGuiCol_ButtonActive, a);
            PushStyleColor(ImGuiCol_Text, onAccent());
        }
        bool r = Button(n, z);
        if (on) {
            PopStyleColor(4);
        }
        return r;
    }

    // Folder field with a browse button, as in Blender's Output tab.
    bool folder(const char* label, std::string& dir, const char* file) {
        using namespace ImGui;
        PushID(label);
        row(label);
        float b = GetFrameHeight();
        char t[1024];
        snprintf(t, sizeof t, "%s", dir.c_str());
        SetNextItemWidth(GetContentRegionAvail().x - b - 2);
        bool c = InputText("##p", t, sizeof t);
        if (c) {
            dir = t;
        }
        bool done = IsItemDeactivatedAfterEdit();
        tip(dir.c_str());
        SameLine(0, 2);
        ImVec2 p = GetCursorScreenPos();
        if (Button("##b", { b, b })) {
            std::string d = plat::folderDialog(hwnd(), dir);
            if (!d.empty()) {
                dir = d;
                done = true;
            }
        }
        tip("Browse");
        auto* dl = GetWindowDrawList();
        float s = b * .22f;
        ImVec2 m{ p.x + b / 2, p.y + b / 2 };
        dl->AddRectFilled({ m.x - s * 1.3f, m.y - s }, { m.x - .1f * s, m.y }, grey(225), 1);
        dl->AddRectFilled({ m.x - s * 1.3f, m.y - s * .6f }, { m.x + s * 1.3f, m.y + s }, grey(225), 1);
        if (done && file) {
            plat::writeFile(plat::configDir() + "/" + file, dir.data(), dir.size());
        }
        PopID();
        return done;
    }

    static void icon(ImDrawList* d, int i, ImVec2 c, float s, ImU32 k) {
        auto P = [&](float x, float y) {
            return ImVec2(c.x + x * s, c.y + y * s);
        };
        float w = std::max(1.2f, s * .16f);
        switch (i) {
        case 0:
            d->AddCircle(c, s * .85f, k, 24, w);
            d->PathArcTo(c, s * .85f, -1.57f, 1.57f, 16);
            d->PathFillConvex(k);
            break; // look
        case 1:
            for (int j = -1; j <= 1; j++) {
                float y = j * .62f, x = j == 0 ? -.35f : .35f;
                d->AddLine(P(-.9f, y), P(.9f, y), k, w);
                d->AddCircleFilled(P(x, y), s * .22f, k);
            }
            break; // adjust
        case 2:
            d->AddRectFilled(P(-.95f, -.5f), P(.35f, .5f), k, s * .15f);
            {
                ImVec2 t[3] = { P(.4f, 0), P(.95f, -.45f), P(.95f, .45f) };
                d->AddConvexPolyFilled(t, 3, k);
            }
            break; // camera
        case 3:
            d->AddCircle(c, s * .55f, k, 24, w);
            d->AddLine(P(0, -1), P(0, -.35f), k, w);
            d->AddLine(P(0, .35f), P(0, 1), k, w);
            d->AddLine(P(-1, 0), P(-.35f, 0), k, w);
            d->AddLine(P(.35f, 0), P(1, 0), k, w);
            break; // follow
        case 4:
            d->AddRect(P(-.8f, -.35f), P(.35f, .8f), k, 0, w);
            d->AddLine(P(-.8f, -.35f), P(-.35f, -.8f), k, w);
            d->AddLine(P(.35f, -.35f), P(.8f, -.8f), k, w);
            d->AddLine(P(.35f, .8f), P(.8f, .35f), k, w);
            d->AddLine(P(-.35f, -.8f), P(.8f, -.8f), k, w);
            d->AddLine(P(.8f, -.8f), P(.8f, .35f), k, w);
            break; // overlays
        case 5:
            d->AddRect(P(-.9f, -.7f), P(.9f, .7f), k, s * .1f, w);
            {
                ImVec2 t[3] = { P(-.3f, -.38f), P(.42f, 0), P(-.3f, .38f) };
                d->AddConvexPolyFilled(t, 3, k);
            }
            break; // output
        case 6:
            d->AddCircle(c, s * .5f, k, 20, w * 1.4f);
            for (int j = 0; j < 8; j++) {
                float a = j * .7854f;
                d->AddLine(P(std::cos(a) * .6f, std::sin(a) * .6f), P(std::cos(a) * .95f, std::sin(a) * .95f),
                           k, w * 1.5f);
            }
            break;
        }
    }

    void properties(float x, float y, float w, float h) {
        scanSetupOpen = false;
        using namespace ImGui;
        float fh = GetFrameHeight();
        bool cloud = mode == Mode::Cloud, file = mode == Mode::File, ready = file && !xef.indexing();
        auto fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
        SetNextWindowPos({ x, y });
        SetNextWindowSize({ w, h });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 14, 10 });
        Begin("##props", 0, fl & ~ImGuiWindowFlags_NoScrollbar);
        PopStyleVar();
        static const char* TN[9] = { "Look",   "Adjust", "Camera", "Follow",  "Accessories",
                                     "Output", "System", "Tools",  "Settings" };
        static const int TO[8] = { 0, 1, 2, 4, 5, 7, 6, 8 };
        {
            float left = GetCursorPosX(), end = left + GetContentRegionAvail().x, cx = left,
                  cy = GetCursorPosY(), lh = GetFontSize() * 1.75f;
            auto* d = GetWindowDrawList(); // plain words, the open one underlined
            for (int i : TO) {
                ImVec2 z = CalcTextSize(TN[i]);
                if (cx > left && cx + z.x > end) {
                    cx = left;
                    cy += lh;
                }
                SetCursorPos({ cx, cy });
                ImVec2 p = GetCursorScreenPos();
                PushID(i);
                if (InvisibleButton("##t", { z.x, lh - 4 })) {
                    tab = i;
                }
                bool hv = IsItemHovered();
                PopID();
                d->AddText({ p.x, p.y + 2 }, grey(tab == i ? 255 : hv ? 210 : 135), TN[i]);
                if (tab == i) {
                    d->AddRectFilled({ p.x, p.y + z.y + 5 }, { p.x + z.x, p.y + z.y + 6.5f }, acc());
                }
                cx += z.x + GetFontSize() * 1.15f;
            }
            SetCursorPos({ left, cy + lh + 4 });
        }
        PushID(tab);
        float gap = GetStyle().ItemSpacing.x, full = GetContentRegionAvail().x;
        if (tab == 0) {
            if (cloud) {
                TextWrapped("Point cloud files keep their own colors. See Adjust.");
            } else {
                static const char* PN[9] = { "Raw",     "Infrared", "IR solid",   "Color",  "White",
                                             "Rainbow", "Shaded",   "Body index", "Default" };
                static const char* PT[9] = {
                    "Exactly Kinect Studio's grey point cloud: one hard pixel per sensor point, nothing "
                    "filtered.",
                    "Points lit by the infrared camera, with Kinect Studio's gamma.",
                    "The infrared picture on a solid surface.",
                    "The color picture on a solid surface.",
                    "Every sensor point in plain white.",
                    "Kinect Studio's color point cloud. The colors repeat every 4 metres.",
                    "Kinect Studio's surface with normals.",
                    "Each tracked person in their own color.",
                    "This app's own look."
                };
                float c3 = (full - 2 * gap) / 3;
                PushStyleVar(ImGuiStyleVar_FramePadding, { 3, GetStyle().FramePadding.y });
                PushID("built");
                for (int i = 0; i < 9; i++) {
                    if (i % 3) {
                        SameLine();
                    }
                    if (pushb(PN[i], { c3, 0 }, lookSel == i)) {
                        preset(i);
                        lookSel = i;
                    }
                    tip(PT[i]);
                }
                PopID();
                PopStyleVar();
                int v = look.flat;
                if (RadioButton("3D", &v, 0)) {
                    look.flat = false;
                }
                SameLine();
                if (RadioButton("Flat sensor image", &v, 1)) {
                    look.flat = true;
                }
                tip("The flat picture from the sensor. Scroll to zoom, drag to move. It records too.");
                if (look.color == 4 && ready && !xef.has(kBody)) {
                    TextWrapped("This recording has no body index stream.");
                }
                if (look.color == 2 && ready && !xef.has(kIR)) {
                    TextWrapped("This recording has no infrared stream, so grey depth is shown.");
                }
            }
            if (section("My presets")) {
                for (int i = 0; i < (int)mine.size(); i++) {
                    PushID(1000 + i);
                    float xw = mineDel == i ? CalcTextSize("Delete?").x + GetFontSize() : fh;
                    if (pushb(mine[i].name.c_str(), { GetContentRegionAvail().x - xw - gap, 0 },
                              lookSel == 100 + i)) {
                        applyMine(i);
                        lookSel = 100 + i;
                        mineDel = -1;
                        snprintf(mineName, sizeof mineName, "%s", mine[i].name.c_str());
                        mineCam = mine[i].body.find("cam.") != std::string::npos;
                    }
                    SameLine();
                    bool gone = false;
                    if (Button(mineDel == i ? "Delete?##d" : "x##d", { xw, 0 })) {
                        if (mineDel == i) {
                            mine.erase(mine.begin() + i);
                            storeMine();
                            mineDel = lookSel = -1;
                            gone = true;
                        } else {
                            mineDel = i;
                        }
                    }
                    PopID();
                    if (gone) {
                        break;
                    }
                }
                bool same = false;
                for (auto& m : mine) {
                    same |= m.name == mineName;
                }
                float sw = CalcTextSize("Update").x + GetFontSize() * 1.3f;
                SetNextItemWidth(GetContentRegionAvail().x - sw - gap);
                bool go = InputTextWithHint("##name", "Name this look", mineName, sizeof mineName,
                                            ImGuiInputTextFlags_EnterReturnsTrue);
                SameLine();
                BeginDisabled(!mineName[0]);
                go |= Button(same ? "Update###savelook" : "Save###savelook", { sw, 0 });
                EndDisabled();
                tip("Saves all look, color, crop and accessory settings under this name.");
                if (go && mineName[0]) {
                    int k = saveMine(mineName, mineCam);
                    if (k >= 0) {
                        lookSel = 100 + k;
                    }
                    mineDel = -1;
                }
                if (mineName[0]) {
                    chk("Include camera angle", &mineCam, false);
                    tip("The preset also moves the camera back to where it is now.");
                }
            }
            if (canUndo && Button("Undo look change", { -1, 0 })) {
                std::swap(look, lookBefore);
                std::swap(ex, exBefore);
                lookSel = -1;
            }
        } else if (tab == 1) {
            if (section("Points")) {
                PushID("pt");
                combo("Size by", &look.sizeMode, "Surface\0Millimetres\0Pixels\0");
                tip("Surface grows points with distance from the sensor, so 1.0 just closes the gaps.");
                if (look.sizeMode == 0) {
                    num("Size", &look.size, .1f, 5, "%.2f x", true);
                } else if (look.sizeMode == 1) {
                    num("Size", &look.sizeMm, .5f, 40, "%.1f mm", true);
                } else {
                    num("Size", &look.sizePx, 1, 20, "%.1f px");
                }
                if (!cloud) {
                    static const int DN[] = { 1, 2, 3, 4, 5, 8, 10, 16 };
                    auto nm = [](int n, char* b) {
                        float k = DW * DH * n / 1000.f;
                        if (k < 1000) {
                            snprintf(b, 32, "%dx  %.0fK points", n, k);
                        } else {
                            snprintf(b, 32, "%dx  %.1fM points", n, k / 1000);
                        }
                        return b;
                    };
                    char b[32];
                    PushID("dn");
                    row("Density");
                    if (BeginCombo("##v", nm(look.points, b))) {
                        for (int n : DN) {
                            if (Selectable(nm(n, b), n == look.points)) {
                                look.points = n;
                            }
                        }
                        EndCombo();
                    }
                    PopID();
                    tip("1x is what the sensor gives and what Kinect Studio shows. Higher adds points "
                        "between them, on the GPU.");
                }
                float pc = look.density * 100;
                if (num("Keep", &pc, 1, 100, "%.0f %%", true)) {
                    look.density = pc / 100;
                }
                tip("Randomly thins the cloud.");
                num("Scatter", &look.scatter, 0, 1, look.scatter <= 0 ? "off" : "%.2f");
                tip("Nudges each point off the sensor's regular grid. Removes the plus-shaped line and moire "
                    "patterns in straight-on views.");
                chk("Crisp pixels", &look.crisp);
                tip("Hard square pixels with no antialiasing, like Kinect Studio.");
                if (!look.crisp) {
                    if (!look.surface) {
                        num("Softness", &look.soft, 0, 1, look.soft <= 0 ? "off" : "%.2f");
                        tip("Soft, see-through dots that glow where they overlap.");
                    }
                    if (look.soft <= 0) {
                        chk("Round", &look.round);
                    }
                }
                if (!cloud) {
                    chk("Solid surface", &look.surface);
                    chk("People only", &look.people);
                    tip("Needs the body index stream: always available live; in a file only if it was "
                        "recorded.");
                    if (look.people && ready && !xef.has(kBody)) {
                        TextWrapped("This recording has no body index stream.");
                    }
                }
                PopID();
            }
            if (!cloud && section("Clean up", false)) {
                PushID("cl");
                num("Stray points", &look.edge, 0, 200, look.edge <= 0 ? "keep all" : "%.0f mm");
                tip("Removes points floating between a person and the background. Lower is stricter, 0 keeps "
                    "everything.");
                num("Smoothing", &look.smooth, 0, 1, "%.2f");
                num("Surface gap", &look.gap, .02f, .6f, "%.2f m");
                tip("A solid surface is cut where depth jumps by more than this. Kinect Studio uses 0.20 m.");
                PopID();
            }
            if (section("Color")) {
                PushID("co");
                combo("Color by", &look.color,
                      cloud ? "File colors\0Depth\0Depth \0One color\0Depth  \0Grey ramp\0Rainbow\0Depth   "
                              "\0Falloff\0"
                            : "Color camera\0Depth, my colors\0Infrared\0One color\0Body index\0Grey "
                              "ramp\0Rainbow\0Surface angle\0Falloff\0");
                if (look.color == 0 && ready && !xef.has(kColor)) {
                    TextWrapped("No usable color stream in this file, so depth colors are shown.");
                }
                if (look.color == 1) {
                    chk("Heat map", &look.turbo);
                    if (!look.turbo) {
                        color("Near", look.gradNear);
                        color("Far", look.gradFar);
                    }
                }
                if (look.color == 3 || look.color == 8) {
                    color("Points", look.solid);
                }
                if (look.color == 8) {
                    num("Falloff", &look.fade, .05f, 4, "%.2f m", true);
                    tip("How far behind the subject the light reaches.");
                    if (!cloud) {
                        chk("Follow nearest subject", &look.fadeAuto);
                        if (!look.fadeAuto) {
                            num("Start", &look.fadeStart, .5f, 6, "%.2f m");
                        }
                    }
                }
                color("Background", look.bg);
                if (look.color == 2) {
                    num("Amplify", &look.irAmp, .1f, 10, "%.2f", true);
                    num("Gamma", &look.irGamma, .1f, 2, "%.2f");
                    tip("Kinect Studio's defaults are 1.00 and 0.32.");
                }
                num("Exposure", &look.exposure, .2f, 4, "%.2f", true);
                num("Contrast", &look.contrast, .5f, 2, "%.2f");
                num("Saturation", &look.saturation, 0, 2, "%.2f");
                if (look.color == 0 && !cloud) {
                    chk("Remove color ghosts", &look.noGhost);
                    tip("Drops points the color camera could not see, which would otherwise wear the color "
                        "of whatever is in front.");
                    chk("Hide uncolored points", &look.hideUncolored);
                    num("Shift X", &look.offX, -60, 60, "%.0f px");
                    num("Shift Y", &look.offY, -60, 60, "%.0f px");
                }
                PopID();
            }
            if (section("Effects")) {
                PushID("fx");
                num("Edge depth", &look.edl, 0, 1.5f, "%.2f");
                tip("Darkens edges so shapes stand out.");
                if (!cloud) {
                    num("Side light", &look.shade, 0, 1, "%.2f");
                    num("Light angle", &look.lightX, -1.5f, 1.5f, "%.2f");
                    tip("Moves the light from one side to the other.");
                }
                num("Lens split", &look.fringe, 0, 8, "%.1f px");
                tip("Splits red and blue at the edges, like an old lens.");
                num("Light trail", &look.trail, 0, 3, look.trail <= 0 ? "off" : "%.2f s");
                tip("Movement leaves a fading trail. Best with a still camera.");
                if (look.trail > 0) {
                    num("Trail strength", &look.trailMix, 0, 1, "%.2f");
                }
                PopID();
            }
            if (section("Crop", false)) {
                PushID("cr");
                range("Depth", &look.zmin, &look.zmax, 0, 10);
                range("Width", &look.xmin, &look.xmax, -6, 6);
                range("Height", &look.ymin, &look.ymax, -5, 5);
                PopID();
            }
        } else if (tab == 2) {
            if (section("View")) {
                PushID("vw");
                float q = (GetContentRegionAvail().x - 3 * gap) / 4;
                if (Button("Front", { q, 0 })) {
                    view(0, 0);
                }
                SameLine();
                if (Button("Side", { q, 0 })) {
                    view(-90, 0);
                }
                SameLine();
                if (Button("Top", { q, 0 })) {
                    view(0, 89);
                }
                tip("The same views as Kinect Studio. Front looks out from the sensor itself.");
                SameLine();
                if (Button("Reset", { q, 0 })) {
                    resetCam();
                }
                num("Lens", &cam.fov, 10, 110, "%.0f\xC2\xB0");
                tip("Kinect Studio uses 57 degrees.");
                BeginDisabled(false);
                num("Roll", &cam.roll, -180, 180, "%.0f\xC2\xB0");
                EndDisabled();
                num("Glide", &camSmooth, 0, .6f, "%.2f s");
                tip("Softens mouse moves, which looks better on video.");
                num("Auto-orbit", &spin, -60, 60, "%.0f\xC2\xB0/s");
                chk("Mirror", &look.mirror);
                tip("On matches Kinect Studio. Off shows left and right as in the real room.");
                chk("Lock view (L)", &lockView);
                tip("Ignores the mouse, so nothing moves by accident.");
                PopID();
            }
            if (!cloud && section(gimbal() ? "Gimbal (on)###gimbal" : "Gimbal###gimbal", gimbal())) {
                PushID("gb");
                row("Lock rotation");
                float w3 = (GetContentRegionAvail().x - 2 * gap) / 3;
                bool* v[3] = { &rotX, &rotY, &rotZ };
                const char* L[3] = { "X", "Y", "Z" };
                static const char* const T[3] = { "Undo tilting the Kinect up and down",
                                                  "Undo turning the Kinect left and right",
                                                  "Undo rolling the Kinect sideways" };
                BeginDisabled(busy());
                for (int i = 0; i < 3; i++) {
                    if (i) {
                        SameLine();
                    }
                    if (pushb(L[i], { w3, 0 }, *v[i])) {
                        *v[i] = !*v[i];
                    }
                    tip(T[i]);
                }
                if (rotX && rotY && rotZ) {
                    if (Button("Release all", { -1, 0 })) {
                        rotX = rotY = rotZ = false;
                    }
                } else if (pushb("Lock all rotation", { -1, 0 })) {
                    rotX = rotY = rotZ = true;
                }
                chk("Hold position", &holdPos, false);
                tip("Also undo carrying the Kinect around.");
                if (gimbal() && Button("Make this the original angle", { -1, 0 })) {
                    gimbalRef = sensorPose;
                }
                EndDisabled();
                if (gimbal() && file && !motion.finished()) {
                    ProgressBar(motion.progress(), { -1, 0 }, "Measuring the Kinect's movement");
                } else if (gimbal() && mode == Mode::Live) {
                    TextDisabled(gimbalLost ? "Lost. Point the Kinect back at the room." : "Steady");
                }
                TextWrapped("When the Kinect itself turns, the scene is turned back so it stays in its "
                            "original position. Works live, in recordings and in exports.");
                PopID();
            }
            if (mode == Mode::Live && live.is360 && section("Kinect 360")) {
                PushID("k3");
                numi("Tilt", &tiltDeg, -27, 27, "%.0f\xC2\xB0");
                if (!IsMouseDown(0) && live.tilt != tiltDeg && (live.tilt != 99 || tiltDeg)) {
                    live.tilt = tiltDeg;
                }
                tip("Moves the Kinect's motor.");
                PopID();
            }
            if (section(follow ? "Follow (on)###followsec" : "Follow###followsec", followOpen || follow)) {
                PushID("fl");
                bool can = (file && xef.count() > 0) || (mode == Mode::Live && live.latest());
                BeginDisabled(!can);
                if (pushb(picking ? "Click the spot in the view" : "Pick a spot to follow",
                          { -1, fh * 1.25f }, picking || !follow)) {
                    picking = !picking;
                }
                tip("Then click a face, a hand or an object. The camera stays centred on it. Double-clicking "
                    "in the view does the same.");
                bool body = held && held->data[kSkel];
                if (Button("Follow the nearest head", { -1, 0 })) {
                    followNearestHead();
                }
                tip("Uses the Kinect's own body tracking. Needs a body stream.");
                if (headMsg) {
                    TextWrapped(body ? "Nobody is being tracked in this frame."
                                     : "This recording has no body stream. Pick the face as a spot instead.");
                }
                EndDisabled();
                if (follow) {
                    if (Button("Stop following", { -1, 0 })) {
                        stopFollow();
                    }
                    if (file && !job.finished()) {
                        ProgressBar(job.progress(), { -1, 0 }, "Tracking through the clip");
                    } else {
                        TextDisabled(followLost       ? "Lost here, holding the last position"
                                         : followHead ? "Following a head"
                                                      : "Following the spot");
                    }
                }
                PushID("fo");
                num("Area", &followArea, .05f, .6f, "%.2f m", true);
                tip("Size of the patch to follow. About 0.15 m suits a face. Applies to the next pick.");
                num("Steadiness", &followSmooth, 0, 4, "%.2f s");
                tip("0 sticks tightly to the subject. Higher glides like a gimbal. In a recording there is "
                    "no delay, because the path is worked out in advance.");
                PopID();
                {
                    PushID("lk");
                    auto axes = [&](const char* n, bool* x, bool* y, bool* z, const char* const* tips) {
                        bool ch = false;
                        PushID(n);
                        row(n);
                        float w3 = (GetContentRegionAvail().x - 2 * gap) / 3;
                        bool* v[3] = { x, y, z };
                        const char* L[3] = { "X", "Y", "Z" };
                        for (int i = 0; i < 3; i++) {
                            if (i) {
                                SameLine();
                            }
                            if (pushb(L[i], { w3, 0 }, *v[i])) {
                                *v[i] = !*v[i];
                                ch = true;
                            }
                            tip(tips[i]);
                        }
                        PopID();
                        return ch;
                    };
                    static const char* const RT[3] = { "Lock tilting up and down",
                                                       "Lock turning left and right", "Lock rolling" };
                    static const char* const PT3[3] = { "Do not follow left and right",
                                                        "Do not follow up and down",
                                                        "Do not follow nearer and farther" };
                    (void)RT;
                    if (axes("Ignore moves", &posX, &posY, &posZ, PT3) && follow) {
                        lockAt = shown.target - followPan;
                        followFrom = shown.target;
                        followBlend = 0;
                    }
                    PopID();
                }
                TextWrapped("You can still orbit, zoom and pan while following. Ctrl+double-click in the "
                            "view stops following.");
                PopID();
            }
            if (file && section("Camera path")) {
                PushID("pa");
                if (Button("Add key (K)", { -1, 0 })) {
                    addKey();
                }
                tip("Remembers this view at the current time. Two or more keys make a smooth move.");
                BeginDisabled(keys.size() < 2);
                chk("Follow path", &usePath, false);
                EndDisabled();
                int del = -1;
                for (int i = 0; i < (int)keys.size(); i++) {
                    PushID(i);
                    char b[48];
                    snprintf(b, 48, "%d.  %.2f s", i + 1, keys[i].t);
                    if (Selectable(b, std::abs(keys[i].t - t) < .02, 0,
                                   { GetContentRegionAvail().x - fh, 0 })) {
                        t = keys[i].t;
                        cam = keys[i].c;
                        play = false;
                    }
                    SameLine();
                    if (SmallButton("x")) {
                        del = i;
                    }
                    PopID();
                }
                if (del >= 0) {
                    keys.erase(keys.begin() + del);
                    if (keys.size() < 2) {
                        usePath = false;
                    }
                }
                PopID();
            }
        } else if (tab == 4) {
            chk("Show in recording", &accInVideo, false);
            tip("Off: accessories are only for you, and stay out of the video and NDI. On: they are filmed "
                "too. Menus and the fps counter are never filmed.");
            Separator();
            auto sub = [&](const char* n, bool* v) {
                Indent(fh + gap);
                bool c = chk(n, v, false);
                Unindent(fh + gap);
                return c;
            };
            chk("Frustum", &ex.frustum, false);
            if (ex.frustum) {
                PushID("f");
                color("Box", ex.frustumC);
                color("Rays", ex.rayC);
                PopID();
            }
            chk("Floor plane", &ex.floor, false);
            if (ex.floor) {
                PushID("g");
                color("Squares", ex.floorA);
                color("Other squares", ex.floorB);
                num("Opacity", &ex.floorAlpha, .02f, 1, "%.2f");
                PopID();
                if (!cloud && mode != Mode::None) {
                    if (!ov.hasFloor()) {
                        TextDisabled("No floor found");
                    } else {
                        TextDisabled(ov.estimated() ? "Estimated from depth, sensor at %.2f m"
                                                    : "From the Kinect, sensor at %.2f m",
                                     ov.sensorHeight());
                    }
                }
            }
            chk("Orientation cube", &ex.cube, false);
            if (ex.cube) {
                sub("Black and white", &ex.cubeMono);
            }
            chk("Bodies", &ex.bodies, false);
            if (ex.bodies) {
                PushID("b");
                sub("One color for all", &ex.bodyOwn);
                if (ex.bodyOwn) {
                    color("Bones", ex.bodyC);
                }
                color("Joints", ex.jointC);
                PopID();
            }
            chk("Hands", &ex.hands, false);
            chk("Joint directions", &ex.orient, false);
            chk("Body numbers", &ex.info, false);
            if ((ex.bodies || ex.hands || ex.orient || ex.info) && ready && !xef.has(kSkel)) {
                TextWrapped("This recording has no body stream, so there are no skeletons to show.");
            }
            Spacing();
            if (Button("Kinect Studio's colors", { -1, 0 })) {
                Extras d;
                d.frustum = ex.frustum;
                d.floor = ex.floor;
                d.cube = ex.cube;
                d.bodies = ex.bodies;
                d.orient = ex.orient;
                d.hands = ex.hands;
                d.info = ex.info;
                ex = d;
            }
        } else if (tab == 5) {
            if (section("Video")) {
                PushID("vi");
                BeginDisabled(busy());
                PushID("sz");
                row("Size");
                if (BeginCombo("##v", RES[out.res].n)) {
                    for (int i : RORDER) {
                        if (Selectable(RES[i].n, i == out.res)) {
                            out.res = i;
                        }
                    }
                    EndCombo();
                }
                PopID();
                chk("Finer points", &fine);
                tip("For 1440p and 4K. On: points stay the same number of pixels, so in 1440p and 4K they "
                    "are smaller and spread apart, with room for more of them. Off: the video looks like "
                    "1080p, only sharper.");
                chk("Full-size preview", &bigView);
                tip("Draws the preview at the video's full size and shrinks it to fit, so spacing and "
                    "brightness match the video.");
                combo("File type", &videoType, TYPES);
                if (videoType > 2) {
                    chk("Transparent", &clearBg);
                    tip("Only the points are kept, so you can lay them over other footage. Glowing dots, as "
                        "in Afterimage, become see-through light.");
                }
                if (videoType == 3) {
                    TextWrapped("ProRes 4444 for After Effects, Premiere, DaVinci Resolve and Final Cut. "
                                "Made by the processor, so use Export for a smooth 4K result. Large files.");
                }
                if (videoType == 4) {
                    TextWrapped("One PNG per frame, in a folder of their own.");
                }
                int fi = 2;
                for (int i = 0; i < 7; i++) {
                    if (FPS[i] == out.fps) {
                        fi = i;
                    }
                }
                if (combo("Frame rate", &fi,
                          "24 fps\00025 fps\00030 fps\00060 fps\00090 fps\000120 fps\000150 fps\0")) {
                    out.fps = FPS[fi];
                }
                if (videoType != 4) {
                    combo("Quality", &out.quality, "Smaller file\0High\0Very high\0");
                }
                if (videoType > 2) {
                } else if (enc.ready() && !enc.list.empty()) {
                    out.enc = std::min(out.enc, (int)enc.list.size() - 1);
                    PushID("en");
                    row("Encoder");
                    if (BeginCombo("##v", enc.list[out.enc].label.c_str())) {
                        for (int i = 0; i < (int)enc.list.size(); i++) {
                            if (Selectable(enc.list[i].label.c_str(), i == out.enc)) {
                                out.enc = i;
                            }
                        }
                        EndCombo();
                    }
                    PopID();
                } else {
                    TextDisabled(enc.ready() ? "No encoder found (ffmpeg.exe missing?)"
                                             : "Checking encoders");
                }
                folder("Save to", videoDir, "videodir.txt");
                chk("Ask for a name", &askName);
                tip("When you stop, choose the file's name and folder.");
                EndDisabled();
                PopID();
            }
            if (file) {
                BeginDisabled(busy());
                if (pushb("Export every frame", { -1, fh * 1.25f })) {
                    beginExport(plat::saveDialog(hwnd(), outName()));
                }
                EndDisabled();
                tip("Renders the start/end range offline. Never drops a frame, and uses the camera path and "
                    "Follow.");
            }
            if (section(recAudio || ownSound() ? "Audio (on)###sound" : "Audio###sound", true)) {
                soundPanel();
            }
            if (section("Image")) {
                PushID("im");
                int j = imageJpg;
                if (combo("Format", &j, "PNG, best quality\0JPG, smaller\0")) {
                    imageJpg = j;
                    if (j) {
                        clearImg = false;
                    }
                }
                if (!imageJpg) {
                    chk("Transparent##i", &clearImg);
                }
                BeginDisabled(mode == Mode::None || exporting);
                if (pushb("Save image", { -1, fh * 1.25f })) {
                    wantImage = true;
                }
                EndDisabled();
                tip("Saves the view as a picture at the video size, into the folder above (F12).");
                PopID();
            }
            if (section(".xef recording", mode == Mode::Live)) {
                PushID("xe");
                BeginDisabled(xefOn());
                folder("Save to", recDir, "recdir.txt");
                if (!wantRaw || noSdk) {
                    chk("Color", &recColor);
                    chk("Infrared", &recIR);
                    chk("Bodies", &recBody);
                    tip("Skeletons, floor plane and body index.");
                }
                if (!noSdk) {
                    chk("Raw sensor data (.xrf)", &wantRaw);
                    tip("Unprocessed infrared. The SDK's converter turns it into depth and infrared when you "
                        "open it.");
                }
                double rate =
                    13.1 + (recColor && !wantRaw ? 124.4 : 0) + (recIR ? 13.1 : 0) + (recBody ? 6.7 : 0);
                TextDisabled("Room for about %.0f minutes", plat::freeGB(recDir) * 1000 / rate / 60);
                if (noSdk) {
                    TextWrapped("The SDK's recording service is not available, so the built-in recorder is "
                                "used. Its files open here; Kinect Studio may refuse them.");
                }
                EndDisabled();
                PopID();
            }
        } else if (tab == 7) {
            tools();
        } else if (tab == 8) {
            settingsPanel();
        } else {
            if (section("Interface")) {
                TextDisabled("Hide: Tab all, N panel, T timeline");
                TextDisabled("Click any number to type it");
                BeginDisabled(busy() || xefOn());
                if (Button(resetAsk ? "Click again to reset###reset" : "Reset all settings###reset",
                           { -1, 0 })) {
                    if (resetAsk) {
                        resetAll();
                    }
                    resetAsk = !resetAsk;
                } else if (resetAsk && !IsItemHovered() && IsMouseClicked(0)) {
                    resetAsk = false;
                }
                EndDisabled();
                tip("Back to how the app looks the first time you open it. Keeps your saved presets, "
                    "recordings and camera paths.");
            }
            if (section("Speed")) {
                PushID("sp");
                int mi = msaa == 8 ? 3 : msaa == 4 ? 2 : msaa == 2 ? 1 : 0;
                BeginDisabled(busy());
                if (look.crisp && !look.surface) {
                    mi = 0;
                }
                if (combo("Antialiasing", &mi, "Off\0002 x\0004 x\0008 x\0")) {
                    setAA(1 << mi);
                }
                EndDisabled();
                numi("Read-ahead", &cacheGB, 1, 16, "%.0f GB");
                if (numi("SSD reads", &threads, 1, 16, "%.0f at once") && file && !busy()) {
                    cache.start(&xef, threads);
                    shownIdx = -1;
                }
                PopID();
                TextDisabled("%s", (const char*)glGetString(GL_RENDERER));
                TextDisabled("GPU %.2f ms   %.2f M points", ren.gpuMs(), ren.points() / 1e6);
                if (file) {
                    TextDisabled("Disk %.0f MB/s   %d frames ready", mbps, cache.readyAhead());
                }
                if (mode == Mode::Live) {
                    TextDisabled("Kinect %.0f fps", live.fps());
                }
            }
            if (section("Kinect SDK")) {
                PushID("sd");
                folder("SDK folder", sdkPath, "sdkdir.txt");
                tip("Only needed if the app does not find the SDK by itself.");
                if (mode != Mode::None && !cloud) {
                    TextWrapped("Calibration: %s", calib().name.c_str());
                }
                PopID();
            }
            Spacing();
            TextDisabled("%s", APP_NAME " " APP_VERSION);
        }
        PopID();
        End();
    }

    float sensorRate() {
        if (mode == Mode::Live) {
            return live.latest() ? live.fps() : 0;
        }
        if (mode != Mode::File || xef.count() < 3 || shownIdx < 0) {
            return 0;
        }
        int a = std::max(0, shownIdx - 15), b = std::min(xef.count() - 1, shownIdx + 15);
        double d = xef.timeOf(b) - xef.timeOf(a);
        return d > 0 ? (float)((b - a) / d) : 0;
    }

    void setGen(int g) {
        gen = g;
        out.fps = 30 * g;
    }

    void setAA(int n) {
        msaa = n;
        if (n > 1) {
            look.crisp = false;
        }
    }

    // One list of devices, with "Automatic" on top.
    void devicePick(const char* label, bool in, std::string& pick) {
        using namespace ImGui;
        PushID(label);
        row(label);
        std::string now = pick.empty() ? in ? "Automatic" : "Windows default" : pick;
        if (BeginCombo("##v", now.c_str())) {
            if (IsWindowAppearing()) {
                audio.refresh();
            }
            std::string was = pick;
            if (Selectable(in ? "Automatic" : "Windows default", pick.empty())) {
                pick.clear();
            }
            int k = 0;
            for (auto& d : in ? audio.ins : audio.outs) {
                PushID(k++);
                std::string n = d.name + (d.kinect ? "   (Kinect)" : "");
                if (Selectable(n.c_str(), d.name == pick)) {
                    pick = d.name;
                }
                PopID();
            }
            if ((in ? audio.ins : audio.outs).empty()) {
                TextDisabled(in ? "No microphones found" : "No speakers found");
            }
            EndCombo();
            if (pick != was) {
                storeDevices();
                if (in) {
                    audio.closeMic();
                    micRetry = 0;
                } else {
                    audio.closeOut();
                    outRetry = 0;
                }
            }
        }
        PopID();
    }

    void soundPanel() {
        using namespace ImGui;
        PushID("au");
        bool own = ownSound(), lock = busy() || xefOn();
        if (own) {
            TextWrapped("This recording has its own sound. You hear it while it plays, and videos made from "
                        "it include it.");
        }
        BeginDisabled(lock);
        chk("Record sound", &recAudio);
        tip("Adds sound to videos, and saves it next to Kinect recordings as a .wav file.");
        EndDisabled();
        if (recAudio) {
            BeginDisabled(lock);
            devicePick("Microphone", true, micPick);
            EndDisabled();
            if (audio.mic() && micPick.empty()) {
                PushStyleColor(ImGuiCol_Text, greyV(150));
                TextWrapped("Using %s", audio.micName().c_str());
                PopStyleColor();
            }
            row("Level");
            ImVec2 p = GetCursorScreenPos();
            float w = GetContentRegionAvail().x, h = GetFrameHeight(), r = GetStyle().FrameRounding;
            static float shown_ = 0;
            float v = audio.mic() ? audio.level() : 0;
            float db = v > 0 ? std::max(0.f, 1 + 20 * std::log10(v) / 60) : 0;
            shown_ = std::max(db, shown_ - GetIO().DeltaTime * .9f);
            auto* d = GetWindowDrawList();
            d->AddRectFilled(p, { p.x + w, p.y + h }, grey(36), r);
            if (shown_ > .01f) {
                d->PushClipRect(p, { p.x + w * std::min(1.f, shown_), p.y + h }, true);
                d->AddRectFilled(p, { p.x + w, p.y + h },
                                 shown_ > .97f       ? IM_COL32(225, 70, 70, 255)
                                     : plainAccent() ? grey(150)
                                                     : acc(),
                                 r);
                d->PopClipRect();
            }
            Dummy({ w, h });
            tip("Speak normally: the bar should reach about three quarters. Red means too loud.");
            num("Mic boost", &micGain, 0, 40, "%.0f dB");
            tip("The Kinect's microphones are quiet. Try 15 to 25 dB with them.");
            Spacing();
            chk("Listen live", &listenOn);
            tip("Hear the microphone right away. Use headphones: with speakers the microphone hears itself "
                "and starts to howl.");
            if (listenOn) {
                devicePick("Listen on", false, outPick);
                num("Volume", &listenVol, 0, 100, "%.0f %%");
            }
        } else if (own) {
            devicePick("Listen on", false, outPick);
            num("Volume", &listenVol, 0, 100, "%.0f %%");
        }
        if (recAudio || own) {
            num("Sound delay", &soundSync, -500, 500, "%.0f ms");
            tip("Lines the sound up with the picture. The Kinect's picture arrives a little late, so about "
                "60 ms is normal. Clap once on camera to check.");
        }
        PopID();
    }

    // ---- settings ----
    void settingsPanel() {
        using namespace ImGui;
        float fh = GetFrameHeight();
        if (section("Interface")) {
            PushID("ui");
            num("UI scale", &uiScale, 70, 200, "%.0f %%");
            uiScale = std::max(70.f, std::min(std::round(uiScale), 200.f));
            tip("Size of the text, buttons and panels. It changes when you let go. Ctrl and + or - work too, "
                "Ctrl + 0 goes back to 100 %.");
            PopID();
        }
        if (section("Displays")) {
            PushID("dp");
            auto s = screens();
            row("Show view on");
            std::string now = dispTo < 0 || dispTo >= (int)s.size() ? "Separate window" : s[dispTo].label;
            bool ch = false;
            if (BeginCombo("##v", now.c_str())) {
                if (Selectable("Separate window", dispTo < 0)) {
                    ch = dispTo != -1;
                    dispTo = -1;
                }
                for (int i = 0; i < (int)s.size(); i++) {
                    if (Selectable(s[i].label.c_str(), i == dispTo)) {
                        ch = i != dispTo;
                        dispTo = i;
                        dispName = s[i].name;
                    }
                }
                EndCombo();
            }
            combo("Mode", &dispMode, "Clone, show it in both places\0Move, only over there\0");
            chk("Fill the screen", &dispFill);
            tip("On: the picture uses the whole display. Off: exactly the framing of your video, with black "
                "bars if needed.");
            chk("Show accessories", &dispAcc);
            tip("Frustum, floor, cube and bodies on the other display too.");
            if (pushb(win2 ? "Close second view" : "Open second view", { -1, fh * 1.25f }, !win2)) {
                if (win2) {
                    closeSecond();
                } else {
                    openSecond();
                }
            } else if (ch && win2) {
                openSecond();
            }
            if (s.size() < 2) {
                TextWrapped("Only one display is connected right now.");
            }
            TextWrapped(
                "The second view has no menus on it. You can orbit, pan and zoom in it with the mouse, F11 "
                "fills the screen, and Esc closes it. It opens again by itself next time.");
            PopID();
        }
        if (section("Color theme")) {
            PushID("th");
            int n;
            auto* t = themes(n);
            row("Theme");
            if (BeginCombo("##v", theme < n ? t[theme].n : "My own")) {
                for (int i = 0; i < n; i++) {
                    ImVec2 p = GetCursorScreenPos();
                    float q = GetFontSize();
                    PushID(i);
                    if (Selectable("##t", theme == i, 0, { 0, q })) {
                        setTheme(i);
                    }
                    PopID();
                    auto* d = GetWindowDrawList();
                    auto C = [](const float* c) {
                        return ColorConvertFloat4ToU32({ c[0], c[1], c[2], 1 });
                    };
                    d->AddRectFilled(p, { p.x + q, p.y + q }, C(t[i].base), 3);
                    d->AddRect(p, { p.x + q, p.y + q }, grey(90), 3);
                    d->AddRectFilled({ p.x + q * 1.15f, p.y }, { p.x + q * 2.15f, p.y + q }, C(t[i].accent),
                                     3);
                    d->AddText({ p.x + q * 2.7f, p.y }, grey(230), t[i].n);
                }
                if (Selectable("My own", theme >= n)) {
                    theme = n;
                }
                EndCombo();
            }
            float a[9];
            memcpy(a, thBase, 12);
            memcpy(a + 3, thAccent, 12);
            memcpy(a + 6, thText, 12);
            color("Background", thBase);
            color("Highlights", thAccent);
            color("Text", thText);
            if (memcmp(a, thBase, 12) || memcmp(a + 3, thAccent, 12) || memcmp(a + 6, thText, 12)) {
                theme = n;
            }
            tip("Click a color to change it. The other shades follow.");
            PopID();
        }
        if (section("Default file types")) {
            PushID("ft");
            BeginDisabled(busy());
            combo("Video", &videoType, TYPES);
            int j = imageJpg;
            if (combo("Image", &j, "PNG, best quality\0JPG, smaller\0")) {
                imageJpg = j;
            }
            combo("3D model", &scanFmt,
                  "PLY, with color\0OBJ, with color\0STL, for 3D printing\0GLB, with color\0");
            int x = wantRaw;
            BeginDisabled(xefOn());
            if (combo("Kinect", &x, "XEF, ready to use\0XRF, raw sensor data\0")) {
                wantRaw = x;
            }
            EndDisabled();
            tip("XRF needs a Kinect v2 and Microsoft's full SDK 2.0.");
            EndDisabled();
            PopID();
        }
        if (section("Default devices")) {
            PushID("dd");
            BeginDisabled(mode == Mode::Live || busy());
            combo("Kinect", &sensorPick, "Automatic\0Kinect v2 (Xbox One)\0Kinect 360 (v1)\0");
            EndDisabled();
            tip("Automatic uses a Kinect 360 if one is plugged in, otherwise a Kinect v2. A Kinect 360 needs "
                "the Kinect for Windows SDK 1.8. Disconnect to change it.");
            BeginDisabled(busy() || xefOn());
            devicePick("Microphone", true, micPick);
            devicePick("Listen on", false, outPick);
            if (enc.ready() && !enc.list.empty()) {
                out.enc = std::min(out.enc, (int)enc.list.size() - 1);
                PushID("en");
                row("Video encoder");
                if (BeginCombo("##v", enc.list[out.enc].label.c_str())) {
                    for (int i = 0; i < (int)enc.list.size(); i++) {
                        if (Selectable(enc.list[i].label.c_str(), i == out.enc)) {
                            out.enc = i;
                        }
                    }
                    EndCombo();
                }
                PopID();
            }
            EndDisabled();
            PopID();
        }
    }

    // Tools: 3D scanning, network output and generated frames.
    void scanPanel() {
        using namespace ImGui;
        float fh = GetFrameHeight();
        PushID("sc");
        bool can = (mode == Mode::File && xef.count() > 0) || (mode == Mode::Live && live.latest());
        auto st = scan.state();
        if (!scan.on()) {
            num("Box size", &scanSet.size, .2f, 3, "%.2f m", true);
            tip("Only what is inside the blue box is scanned. Make it just big enough.");
            num("Distance", &scanSet.distance, .5f, 4, "%.2f m");
            tip("From the Kinect to the middle of the box.");
            num("Height", &scanSet.height, -1, 1, "%.2f m");
            num("Sideways", &scanSet.side, -1, 1, "%.2f m");
            combo("Detail", &scanSet.detail, "Low\000Medium\000High\0");
            {
                static const int N[] = { 128, 256, 384 };
                TextDisabled("One cell is %.1f mm", scanSet.size * 1000 / N[scanSet.detail]);
            }
            chk("Scan color", &scanSet.color);
            BeginDisabled(!can || busy());
            if (pushb("Start scanning", { -1, fh * 1.25f })) {
                startScan();
            }
            EndDisabled();
            TextWrapped(can ? "Walk slowly around the object with the Kinect, or turn the object on a table. "
                              "If you turn the object, raise the box so the table is outside it."
                            : "Connect a Kinect or open a recording first.");
            PopID();
            return;
        }
        float h2 = (GetContentRegionAvail().x - GetStyle().ItemSpacing.x) / 2;
        if (st == Scanner::Done) {
            if (Button("Continue", { h2, 0 })) {
                scan.resume();
                if (mode == Mode::File) {
                    scanNext = shownIdx + 1;
                }
            }
        } else if (Button(st == Scanner::Paused ? "Resume" : "Pause", { h2, 0 })) {
            scan.pause(st != Scanner::Paused);
        }
        SameLine();
        if (st == Scanner::Done) {
            if (Button("New scan", { h2, 0 })) {
                scan.clear();
                scanNext = -1;
            }
        } else if (pushb("Finish", { h2, 0 })) {
            scan.finish();
        }
        if (st == Scanner::Scanning) {
            if (scan.lost()) {
                PushStyleColor(ImGuiCol_Text, IM_COL32(255, 150, 130, 255));
                TextWrapped("Lost track. Go back to a view it has already seen, and move slower.");
                PopStyleColor();
            } else {
                TextDisabled("Scanning, %d frames", scan.frames());
            }
            if (mode == Mode::File) {
                ProgressBar((float)(scanNext - xef.frameAt(in)) /
                                std::max(1, xef.frameAt(end()) - xef.frameAt(in)),
                            { -1, 0 }, "");
            }
        } else {
            TextDisabled(st == Scanner::Paused ? "Paused, %d frames" : "Finished, %d frames", scan.frames());
        }
        combo("Show", &scanLook, "Color\000Clay\000Normals\0");
        chk("Live points", &scanPoints);
        tip("What the Kinect sees right now, in blue.");
        Spacing();
        combo("Format", &scanFmt,
              "PLY, with color\000OBJ, with color\000STL, for 3D printing\000GLB, with color\0");
        numi("Smoothing", &scanSmooth, 0, 10, "%.0f");
        chk("Main piece only", &scanBig);
        tip("Leaves out loose bits that are not connected to the object.");
        BeginDisabled(scan.saving() || scan.frames() < 1);
        if (pushb(scan.saving() ? "Saving..." : "Save 3D model", { -1, fh * 1.25f })) {
            static const char* X[] = { ".ply", ".obj", ".stl", ".glb" };
            std::string f = plat::modelDialog(hwnd(), "Scan_" + plat::timestamp() + X[scanFmt], scanFmt);
            if (!f.empty()) {
                scan.save(f, scanBig, scanSmooth);
            }
        }
        EndDisabled();
        TextWrapped("All four open in Blender with File > Import, at real size.");
        PopID();
    }

    void pairPanel() {
        using namespace ImGui;
        float fh = GetFrameHeight(), h2 = (GetContentRegionAvail().x - GetStyle().ItemSpacing.x) / 2;
        PushID("pr");
        PushStyleColor(ImGuiCol_Text,
                       thBase[0] > .5f ? IM_COL32(170, 95, 0, 255) : IM_COL32(255, 200, 110, 255));
        TextWrapped("Experimental. Only works with one Kinect v2 (Xbox One) and one Kinect 360 (v1) "
                    "together. Two of the same kind are not supported.");
        PopStyleColor();
        if (!pair) {
            BeginDisabled(busy() || xefOn());
            if (pushb("Connect both Kinects", { -1, fh * 1.25f })) {
                goPair();
            }
            EndDisabled();
            TextWrapped("Needs the Kinect SDK 2.0 and the Kinect SDK 1.8, both power adapters, and a "
                        "separate USB controller for each Kinect.");
            PopID();
            return;
        }
        const bool lv = mode == Mode::Live;
        if (lv) {
            TextWrapped("Kinect v2: %s", live.latest() ? "live" : live.status().c_str());
            TextWrapped("Kinect 360: %s", live2.latest() ? "live" : live2.status().c_str());
            if (Button("Disconnect both", { -1, 0 })) {
                closeSource();
                PopID();
                return;
            }
        }
        combo("Show", &pairShow, "Both, merged\0Only the Kinect v2\0Only the Kinect 360\0");
        tip("What you see is what videos, pictures, NDI and point cloud exports contain.");
        if (combo("Front", &pairFront, "Kinect v2\0Kinect 360\0")) {
            pairDirty = true;
            resetCam();
        }
        tip("Which Kinect stands in front of you. The Front view looks from there.");
        Spacing();
        TextDisabled("1. Where they stand");
        if (combo("Kinect 360 is", &pairPlace,
                  "Opposite the v2\0On the v2's left\0On the v2's right\0Beside the v2\0")) {
            placePair();
        }
        if (pairPlace < 3) {
            num("Apart", &pairDist, .5f, 8, "%.2f m");
            if (IsItemDeactivatedAfterEdit() || Button("Use this position", { -1, 0 })) {
                placePair();
            }
        }
        if (lv) {
            TextDisabled("2. Line them up exactly");
            if (matchOn) {
                TextWrapped(matchOn == 1 ? "Get ready, starting in %d s."
                                         : "Turn a little and move your arms slowly. %d of 150",
                            matchOn == 1 ? (int)std::ceil(matchAt - plat::now()) : match.count());
                ProgressBar(matchOn == 2 ? match.count() / 150.f : 0, { -1, 0 }, "");
                if (Button("Cancel", { -1, 0 })) {
                    matchOn = 0;
                }
            } else {
                BeginDisabled(!live.latest() || !live2.latest() || xefOn() || busy());
                if (pushb("Line up with my body", { -1, fh * 1.25f })) {
                    matchOn = 1;
                    matchAt = plat::now() + 5;
                    matchMsg.clear();
                }
                EndDisabled();
                tip("Stand where both Kinects see all of you, facing the front one, about 2 m from each. "
                    "Nobody else in the picture.");
            }
            if (!matchMsg.empty()) {
                TextWrapped("%s", matchMsg.c_str());
            }
        }
        if (TreeNodeEx("Fine-tune by hand", lv ? 0 : ImGuiTreeNodeFlags_DefaultOpen)) {
            bool c = num("Turn", &pairTurn, -180, 180, "%.1f\xC2\xB0");
            c |= num("Tilt", &pairTilt, -45, 45, "%.1f\xC2\xB0");
            c |= num("Roll", &pairRoll, -45, 45, "%.1f\xC2\xB0");
            c |= num("Sideways", &pairX, -5, 5, "%.2f m");
            c |= num("Height", &pairY, -2, 2, "%.2f m");
            c |= num("Depth", &pairZ, -6, 8, "%.2f m");
            if (!lv) {
                c |= num("Time shift", &pairNudge, -300, 300, "%.0f ms");
                tip("Moves the Kinect 360 earlier or later, if the two halves do not move together.");
            }
            if (c) {
                pairDirty = true;
            }
            TreePop();
        }
        (void)h2;
        TextWrapped(lv ? "Record .xef saves two separate recordings, one per Kinect. Open the first one "
                         "later and both appear, merged."
                       : "This recording was made with two Kinects. The second half is the file ending in "
                         "_Kinect360.");
        PopID();
    }

    void tools() {
        using namespace ImGui;
        float fh = GetFrameHeight();
        if (section("3D scan", scan.on() || scanOpen)) {
            scanSetupOpen = true;
            scanPanel();
        }
        if (section("NDI output")) {
            PushID("nd");
            if (pushb(ndi.on() ? "Stop sending" : "Start sending", { -1, fh * 1.25f }, !ndi.on())) {
                if (ndi.on()) {
                    ndi.stop();
                } else {
                    std::string e;
                    ndiMissing = !ndi.start(APP_NAME, e);
                    if (ndiMissing) {
                        say(e, true);
                    }
                }
            }
            tip("Shares the view on your network. In TouchDesigner add an NDI In TOP. On a phone, open an "
                "NDI viewer app on the same Wi-Fi. Pick \"" APP_NAME "\".");
            combo("Size", &ndiOut, "540p, for phones\000720p\0001080p\000Same as video\0");
            tip("Phones usually get a small version of the picture, which makes fine points almost black. "
                "540p keeps them bright and is easy on Wi-Fi.");
            if (ndi.on()) {
                int v = ndi.viewers();
                if (v) {
                    TextDisabled("Sending to %d viewer%s", v, v == 1 ? "" : "s");
                } else {
                    TextDisabled("Ready, waiting for a viewer");
                    TextWrapped(
                        "If your phone lists " APP_NAME
                        " but this still says waiting, Windows Firewall is blocking it. Allow " APP_NAME
                        " there, for private and public networks.");
                    if (Button("Open firewall settings", { -1, 0 })) {
                        plat::firewallPage();
                    }
                }
            } else if (ndiMissing) {
                TextWrapped("NDI was not found. It comes with TouchDesigner and NDI Tools, or install the "
                            "free runtime, then press Start again.");
                if (Button("Get the NDI runtime", { -1, 0 })) {
                    plat::openUrl("https://ndi.link/NDIRedistV6");
                }
            }
            PopID();
        }
        if (section(room.on ? "Background removal (on)###room" : "Background removal###room",
                    room.have() || roomStep)) {
            PushID("rm");
            const bool fl = mode == Mode::File && xef.count() > 2, lv = mode == Mode::Live && live.latest();
            BeginDisabled(busy());
            if (room.have()) {
                if (chk("Remove background", &room.on, false)) {
                    room2.on = room.on && room2.have();
                    again();
                }
                if (num("Margin", &room.margin, 1, 30, "%.0f cm")) {
                    room2.margin = room.margin;
                    again();
                }
                tip("How far in front of the background something must be to stay. Raise it if bits of wall "
                    "or floor remain, lower it if feet or hands vanish.");
                if (numi("Tidy up", &room.clean, 0, 3, "%.0f")) {
                    room2.clean = room.clean;
                    again();
                }
                tip("Drops loose specks. 0 keeps everything.");
            }
            if (roomStep) {
                TextWrapped(roomStep == 1 ? "Leave the picture now. Learning in %d s."
                                          : "Looking at the empty room.",
                            (int)std::ceil(roomAt - plat::now()));
                if (Button("Cancel", { -1, 0 })) {
                    roomStep = 0;
                }
            } else if (fl) {
                if (pushb("Learn from the whole clip", { -1, fh * 1.25f }, !room.have())) {
                    learnFromFile(true);
                }
                tip("Whatever stays put is background. People are left out if the recording has body data; "
                    "otherwise it works best when they move around. Uses the start/end range.");
                if (Button("The room is empty right now", { -1, 0 })) {
                    learnFromFile(false);
                }
                tip("Go to a moment with nobody in it first.");
            } else {
                BeginDisabled(!lv || xefOn());
                if (pushb(room.have() ? "Learn the room again" : "Learn the empty room", { -1, fh * 1.25f },
                          !room.have())) {
                    learnRoom();
                }
                EndDisabled();
                tip("You get 5 seconds to walk out of the picture.");
            }
            if (room.have() && !roomStep && Button("Forget the room", { -1, 0 })) {
                forgetRoom();
            }
            EndDisabled();
            TextWrapped(!fl && !lv ? "Connect a Kinect or open a recording first."
                            : room.have() && !room.on
                            ? "A room was learned earlier. If the Kinect has moved since, learn it again."
                            : "Keeps only what was not there before, people and objects. The Kinect must "
                              "stand still. The .xef recording itself keeps everything.");
            PopID();
        }
        if (section("Point cloud sequence", seqOn)) {
            PushID("sq");
            if (seqOn) {
                ProgressBar((float)seqK / std::max(1ll, seqN), { -1, 0 });
                if (Button("Stop", { -1, 0 })) {
                    endSeq();
                }
            } else {
                const bool can = mode == Mode::File && xef.count() > 0;
                combo("For", &seqAxis, "Blender, Unreal (Z up)\0TouchDesigner, Unity (Y up)\0");
                if (can) {
                    double q = (end() - in) / speed;
                    TextDisabled("%d files at %d fps, up to %.1f GB", (int)(q * out.fps) + 1, out.fps,
                                 (q * out.fps + 1) * DW * DH * 15. * look.points * (pair ? 2 : 1) / 1e9);
                }
                BeginDisabled(!can || busy());
                if (pushb("Export point clouds", { -1, fh * 1.25f })) {
                    std::string d = plat::folderDialog(hwnd(), videoDir);
                    if (!d.empty()) {
                        beginSeq(d);
                    }
                }
                EndDisabled();
                tip("Uses the start/end range, the video's frame rate, and the colors and points you see "
                    "now.");
                TextWrapped(can ? "Saves the moving points themselves, one .ply file per frame. In Blender's "
                                  "Scripting tab, open and run load_in_blender.py from the new folder, then "
                                  "press play."
                                : "Open an .xef recording first. The moving points are saved as one .ply "
                                  "file per frame, ready for Blender.");
            }
            PopID();
        }
        if (section(pair ? "Two Kinects, experimental (on)###pair" : "Two Kinects, experimental###pair",
                    pair)) {
            pairPanel();
        }
        if (section("Frame generation")) {
            PushID("fg");
            BeginDisabled(busy());
            float q = (GetContentRegionAvail().x - 4 * GetStyle().ItemSpacing.x) / 5;
            const char* N[] = { "Off", "2x", "3x", "4x", "5x" };
            for (int i = 0; i < 5; i++) {
                if (i) {
                    SameLine();
                }
                if (pushb(N[i], { q, 0 }, gen == i + 1)) {
                    setGen(i + 1);
                }
            }
            tip("Moves the points between sensor frames, so 30 fps becomes 60, 90, 120 or 150. Works on "
                "recordings, live view, video and NDI.");
            if (gen > 1) {
                TextWrapped("Video is set to %d fps. Export every frame gives the cleanest result. Also "
                            "makes slow motion smoother.",
                            out.fps);
            }
            EndDisabled();
            PopID();
        }
    }

    // Thin grab strips on the edges between view, settings panel and timeline.
    void edge(const char* id, float x, float y, float w, float h, bool across, float* v, float unit) {
        using namespace ImGui;
        SetNextWindowPos({ x, y });
        SetNextWindowSize({ w, h });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
        PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1, 1 });
        SetNextWindowBgAlpha(0);
        Begin(id, 0,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        InvisibleButton("##e", { w, h });
        bool a = IsItemActive();
        if (a || IsItemHovered()) {
            SetMouseCursor(across ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
            ImVec2 m{ x + w / 2, y + h / 2 };
            auto* d = GetWindowDrawList();
            if (across) {
                d->AddLine({ m.x, y }, { m.x, y + h }, grey(a ? 200 : 110), 2);
            } else {
                d->AddLine({ x, m.y }, { x + w, m.y }, grey(a ? 200 : 110), 2);
            }
        }
        static float from = 0;
        if (IsItemActivated()) {
            from = *v;
        }
        if (a) {
            ImVec2 g = GetMouseDragDelta(0, 0);
            *v = from - (across ? g.x : g.y) / unit;
            clampAll();
        }
        if (IsItemHovered() && IsMouseDoubleClicked(0)) {
            *v = across ? 23 : 5.6f;
        }
        End();
        PopStyleVar(2);
    }

    // ---- still pictures ----
    bool wantImage = false, imageJpg = false, snap = false;
    double snapAt = -1;
    std::string imagePath;

    static bool writePng(const std::string& path, const std::vector<uint8_t>& rgb, int w, int h, int ch = 3) {
        std::vector<uint8_t> raw((size_t)(w * ch + 1) * h), out;
        for (int y = 0; y < h; y++) {
            uint8_t* o = &raw[(size_t)y * (w * ch + 1)];
            const uint8_t* p = &rgb[(size_t)y * w * ch];
            o[0] = 1;
            for (int x = 0; x < w * ch; x++) {
                o[x + 1] = (uint8_t)(p[x] - (x >= ch ? p[x - ch] : 0));
            }
        }
        uLongf n = compressBound((uLong)raw.size());
        std::vector<uint8_t> z(n);
        if (compress2(z.data(), &n, raw.data(), (uLong)raw.size(), 6) != Z_OK) {
            return false;
        }
        auto u4 = [&](uint32_t v) {
            for (int i = 3; i >= 0; i--) {
                out.push_back((uint8_t)(v >> i * 8));
            }
        };
        auto chunk = [&](const char* t, const uint8_t* d, size_t k) {
            u4((uint32_t)k);
            size_t a = out.size();
            out.insert(out.end(), t, t + 4);
            if (k) {
                out.insert(out.end(), d, d + k);
            }
            u4((uint32_t)crc32(0, &out[a], (uInt)(out.size() - a)));
        };
        const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
        out.insert(out.end(), sig, sig + 8);
        uint8_t hd[13] = { (uint8_t)(w >> 24),
                           (uint8_t)(w >> 16),
                           (uint8_t)(w >> 8),
                           (uint8_t)w,
                           (uint8_t)(h >> 24),
                           (uint8_t)(h >> 16),
                           (uint8_t)(h >> 8),
                           (uint8_t)h,
                           8,
                           (uint8_t)(ch == 4 ? 6 : 2),
                           0,
                           0,
                           0 };
        chunk("IHDR", hd, 13);
        chunk("IDAT", z.data(), n);
        chunk("IEND", nullptr, 0);
        return plat::writeFile(path, out.data(), out.size());
    }

    // Draws the view once more at the video size and saves exactly that.
    void saveImage() {
        if (mode == Mode::File && shownIdx < 0) {
            return;
        }
        wantImage = false;
        if (mode == Mode::None) {
            return;
        }
        auto& r = RES[out.res];
        const int ch = clearImg ? 4 : 3;
        ren.alpha = clearImg;
        ren.useSet(1);
        render(r.w, r.h);
        if (accInVideo) {
            accessories(r.w, r.h);
        }
        ren.alpha = false;
        std::vector<uint8_t> a((size_t)r.w * r.h * ch), b(a.size());
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        G.GetTextureImage(ren.texture(), 0, ch == 4 ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, (GLsizei)a.size(),
                          a.data());
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        ren.useSet(0);
        for (int y = 0; y < r.h; y++) {
            memcpy(&b[(size_t)y * r.w * ch], &a[(size_t)(r.h - 1 - y) * r.w * ch], r.w * ch);
        }
        if (ch == 4) {
            for (size_t i = 0; i < b.size(); i += 4) {
                if (int o = b[i + 3]) {
                    for (int c = 0; c < 3; c++) {
                        b[i + c] = (uint8_t)std::min(255, (b[i + c] * 255 + o / 2) / o);
                    }
                }
            }
        }
        std::string base = videoDir +
            (videoDir.empty() || videoDir.back() == '/' || videoDir.back() == '\\' ? "" : "/") + "Kinect_" +
            plat::timestamp(),
                    png = base + ".png";
        bool given = !imagePath.empty();
        if (given) {
            png = imagePath;
        }
        bool ok = writePng(png, b, r.w, r.h, ch);
        std::string done = png;
        if (ok && imageJpg && !given && !clearImg) {
            std::string jpg = base + ".jpg";
            plat::Process p;
            if (p.start(
                    { enc.ffmpeg, "-y", "-v", "error", "-i", png, "-q:v", "2", "-pix_fmt", "yuvj444p", jpg },
                    plat::configDir() + "/image.log") &&
                p.wait() == 0 && plat::exists(jpg)) {
                std::remove(png.c_str());
                done = jpg;
            } else {
                say("The JPG could not be made, so the picture was kept as PNG.", true);
            }
        }
        if (!ok) {
            say("The picture could not be saved in " + videoDir, true);
            return;
        }
        saved = done;
        if (!msgBad || msg.rfind("The JPG", 0) != 0) {
            say("Saved " + done);
        }
        snapAt = plat::now();
        if (askName && !given && !snap) {
            pend.push_back(done);
            pendFresh = true;
        }
        snap = false;
    }

    // ---- right-click menu in the view ----
    std::string viewsPath() { return plat::configDir() + "/views.txt"; }

    void loadViews() {
        views.clear();
        std::istringstream i(plat::readText(viewsPath()));
        Camera c;
        while (views.size() < 20 &&
               i >> c.target.x >> c.target.y >> c.target.z >> c.yaw >> c.pitch >> c.dist >> c.fov >> c.roll) {
            views.push_back(c);
        }
    }

    void storeViews() {
        std::ostringstream o;
        for (auto& c : views) {
            o << c.target.x << ' ' << c.target.y << ' ' << c.target.z << ' ' << c.yaw << ' ' << c.pitch << ' '
              << c.dist << ' ' << c.fov << ' ' << c.roll << '\n';
        }
        std::string s = o.str();
        plat::writeFile(viewsPath(), s.data(), s.size());
    }

    void goTo(Camera c) {
        stopFollow();
        usePath = false;
        c.yaw += std::round((cam.yaw - c.yaw) / 360) * 360;
        cam = c;
    }

    void resMenu() {
        using namespace ImGui;
        for (int i : RORDER) {
            if (MenuItem(RES[i].n, 0, i == out.res)) {
                out.res = i;
            }
        }
    }

    void viewMenu() {
        using namespace ImGui;
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 10, 9 });
        PushStyleVar(ImGuiStyleVar_ItemSpacing, { 12, 8 });
        if (menuAsk) {
            menuAsk = false;
            OpenPopup("##view");
        }
        if (BeginPopup("##view")) {
            bool d3 = !look.flat || mode == Mode::Cloud;
            if (BeginMenu("Camera angle", d3)) {
                static const struct {
                    const char* n;
                    float y, p;
                } A[] = { { "Front", 0, 0 }, { "Back", 180, 0 },   { "Left", 90, 0 },    { "Right", -90, 0 },
                          { "Top", 0, 89 },  { "Bottom", 0, -89 }, { "Corner", -40, 25 } };

                for (auto& a : A) {
                    if (MenuItem(a.n)) {
                        stopFollow();
                        view(a.y, a.p);
                    }
                }
                ImGui::EndMenu();
            }
            if (BeginMenu("Camera position", d3)) {
                if (MenuItem("Look at this spot", 0, false, menuHit)) {
                    stopFollow();
                    usePath = false;
                    cam.target = disp(menuP);
                }
                if (MenuItem("Go close to this spot", 0, false, menuHit)) {
                    stopFollow();
                    usePath = false;
                    cam.target = disp(menuP);
                    cam.dist = .7f;
                }
                if (MenuItem("At the sensor")) {
                    stopFollow();
                    view(0, 0);
                }
                Separator();
                int del = -1;
                for (int i = 0; i < (int)views.size(); i++) {
                    char b[32];
                    snprintf(b, 32, "Saved view %d", i + 1);
                    if (BeginMenu(b)) {
                        if (MenuItem("Go there")) {
                            goTo(views[i]);
                        }
                        if (MenuItem("Replace with current")) {
                            views[i] = cam;
                            storeViews();
                        }
                        if (MenuItem("Delete")) {
                            del = i;
                        }
                        ImGui::EndMenu();
                    }
                }
                if (del >= 0) {
                    views.erase(views.begin() + del);
                    storeViews();
                }
                if (MenuItem("Save this view", 0, false, views.size() < 20)) {
                    views.push_back(cam);
                    storeViews();
                }
                ImGui::EndMenu();
            }
            if (follow) {
                if (MenuItem("Stop following", "Ctrl+double-click")) {
                    stopFollow();
                }
            } else if (MenuItem("Follow this spot", 0, false, menuHit && d3)) {
                beginFollow(menuP, false);
            }
            MenuItem("Lock view", "L", &lockView);
            Separator();
            if (BeginMenu("Look", mode != Mode::Cloud)) {
                static const char* PN[] = { "Raw",     "Infrared", "IR solid",   "Color",  "White",
                                            "Rainbow", "Shaded",   "Body index", "Default" };
                for (int i = 0; i < 9; i++) {
                    if (MenuItem(PN[i], 0, lookSel == i)) {
                        preset(i);
                        lookSel = i;
                    }
                }
                if (!mine.empty()) {
                    Separator();
                }
                for (int i = 0; i < (int)mine.size(); i++) {
                    PushID(i);
                    if (MenuItem(mine[i].name.c_str(), 0, lookSel == 100 + i)) {
                        applyMine(i);
                        lookSel = 100 + i;
                    }
                    PopID();
                }
                ImGui::EndMenu();
            }
            if (BeginMenu("Accessories")) {
                MenuItem("Frustum", 0, &ex.frustum);
                MenuItem("Floor plane", 0, &ex.floor);
                MenuItem("Orientation cube", 0, &ex.cube);
                MenuItem("Bodies", 0, &ex.bodies);
                Separator();
                MenuItem("Show in recording", 0, &accInVideo);
                ImGui::EndMenu();
            }
            if (BeginMenu("Antialiasing", !busy())) {
                int now = look.crisp && !look.surface ? 1 : msaa;
                for (int n : { 1, 2, 4, 8 }) {
                    char b[8];
                    snprintf(b, 8, "%d x", n);
                    if (MenuItem(n == 1 ? "Off" : b, 0, now == n)) {
                        setAA(n);
                    }
                }
                ImGui::EndMenu();
            }
            if (BeginMenu("Frame generation", !busy())) {
                for (int g = 1; g <= 5; g++) {
                    char b[8];
                    snprintf(b, 8, "%dx", g);
                    if (MenuItem(g == 1 ? "Off" : b, 0, gen == g)) {
                        setGen(g);
                    }
                }
                ImGui::EndMenu();
            }
            if (BeginMenu("Resolution", !busy())) {
                resMenu();
                ImGui::EndMenu();
            }
            if (BeginMenu("Duplicate to")) {
                if (MenuItem("Separate window", 0, win2 && !dispMode && dispTo < 0)) {
                    dispMode = 0;
                    dispTo = -1;
                    openSecond();
                }
                auto s = screens();
                for (int i = 0; i < (int)s.size(); i++) {
                    if (MenuItem(s[i].label.c_str(), 0, win2 && !dispMode && dispTo == i)) {
                        dispMode = 0;
                        dispTo = i;
                        dispName = s[i].name;
                        openSecond();
                    }
                }
                if (win2 && !dispMode) {
                    Separator();
                    if (MenuItem("Stop duplicating")) {
                        closeSecond();
                    }
                }
                ImGui::EndMenu();
            }
            if (moved()) {
                if (MenuItem("Put viewport back")) {
                    closeSecond();
                }
            } else if (MenuItem("Pop out viewport")) {
                popOut();
            }
            Separator();
            if (MenuItem("Fullscreen view", 0, full && !showBars)) {
                bool on = !(full && !showBars);
                if (full != on) {
                    fullscreen();
                }
                showBars = !on;
            }
            if (MenuItem("Hide interface", "Tab", !showBars)) {
                showBars = !showBars;
            }
            if (MenuItem("Save image", "F12", false, mode != Mode::None && !exporting)) {
                wantImage = true;
            }
            if (MenuItem(rec.active() ? "Stop recording" : "Record video", "F9", false,
                         mode != Mode::None && !exporting && !rec.finalizing())) {
                toggleRec();
            }
            EndPopup();
        }
        PopStyleVar(2);
    }

    void topbar(float W, float h) {
        using namespace ImGui;
        SetNextWindowPos({ 0, 0 });
        SetNextWindowSize({ W, h });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 8, (h - GetFrameHeight()) / 2 });
        PushStyleColor(ImGuiCol_WindowBg, App::grey(13));
        Begin("##top", 0,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        BeginDisabled(busy() || conv.running());
        if (Button("Open")) {
            open(plat::openDialog(hwnd()));
        }
        tip(".xef or raw .xrf from Kinect Studio, or a .ply / .obj point cloud");
        SameLine(0, 4);
        if (Button(mode == Mode::Live ? "Disconnect" : "Live Kinect")) {
            if (mode == Mode::Live) {
                closeSource();
            } else {
                goLive();
            }
        }
        EndDisabled();
        SameLine(0, 14);
        AlignTextToFramePadding();
        if (conv.running()) {
            TextUnformatted("Converting with the Kinect SDK...");
        } else if (mode == Mode::Live) {
            TextDisabled("%s", live.latest() ? "Live" : live.status().c_str());
        } else if (mode != Mode::None) {
            TextDisabled("%s", path.substr(path.find_last_of("\\/") + 1).c_str());
            if (mode == Mode::File && xef.indexing()) {
                SameLine();
                TextDisabled("scanning %.0f%%", xef.progress() * 100);
            }
            if (xef.compressedColor()) {
                SameLine();
                if (Button("Decode color")) {
                    convert(path, true);
                }
            }
        }
        float b = GetFrameHeight(), rw = GetFontSize() * 9.5f, xw = rw + 6, cw = GetFrameHeight() * 1.35f,
              qw = GetFontSize() * 5, ww = CalcTextSize(RSHORT[out.res]).x + GetFontSize() * 2;
        SameLine(W - rw - xw - 2 * b - 40 - qw - ww - cw);
        {
            bool q = fine && bigView && (RES[out.res].w == 3840 || RES[out.res].h == 3840);
            BeginDisabled(busy());
            if (pushb("Fine 4K", { qw, 0 }, q)) {
                if (q) {
                    out.res = resBefore;
                    fine = bigView = false;
                } else {
                    if (RES[out.res].w != 3840 && RES[out.res].h != 3840) {
                        resBefore = out.res;
                    }
                    out.res = RES[out.res].h > RES[out.res].w ? 4 : 1;
                    fine = bigView = true;
                }
            }
            EndDisabled();
            tip("Renders the frame in 4K with smaller points that spread apart, so you can add more without "
                "clumping. The preview shows the 4K frame shrunk to fit.");
            SameLine(0, 2);
            BeginDisabled(busy());
            if (Button("##res", { ww, 0 })) {
                OpenPopup("##resmenu");
            }
            EndDisabled();
            tip("Video size");
            ImVec2 a = GetItemRectMin(), z = GetItemRectMax();
            auto* d = GetWindowDrawList();
            float F = GetFontSize(), ax = z.x - F * .75f, ay = (a.y + z.y) / 2;
            d->AddText({ a.x + F * .45f, a.y + GetStyle().FramePadding.y }, grey(busy() ? 120 : 230),
                       RSHORT[out.res]);
            ImVec2 v[3] = { { ax - F * .2f, ay - F * .1f },
                            { ax, ay + F * .12f },
                            { ax + F * .2f, ay - F * .1f } };
            d->AddPolyline(v, 3, grey(170), 0, 1.6f);
            SetNextWindowPos({ a.x, z.y + 4 });
            PushStyleVar(ImGuiStyleVar_WindowPadding, { 10, 9 });
            PushStyleVar(ImGuiStyleVar_ItemSpacing, { 12, 8 });
            if (BeginPopup("##resmenu")) {
                resMenu();
                Separator();
                MenuItem("Finer points", 0, &fine);
                MenuItem("Full-size preview", 0, &bigView);
                EndPopup();
            }
            PopStyleVar(2);
            SameLine(0, 6);
        }
        auto dot = [&](bool live_) {
            ImVec2 a = GetItemRectMin(), z = GetItemRectMax();
            GetWindowDrawList()->AddCircleFilled(
                { a.x + (z.y - a.y) * .55f, (a.y + z.y) / 2 }, (z.y - a.y) * .17f,
                live_ && fmod(GetTime(), 1.) < .5 ? grey(255) : IM_COL32(225, 70, 70, 255));
        };
        {
            char s[64];
            const bool lv = mode == Mode::Live;
            if (xefOn()) {
                if (sdkStopping) {
                    snprintf(s, 64, "   Finishing###xr");
                } else {
                    snprintf(s, 64, "   %d:%02d  %.1f GB###xr", (int)xefSecs / 60, (int)xefSecs % 60,
                             xefBytes / 1e9);
                }
            } else {
                snprintf(s, 64, "   Record .xef###xr");
            }
            BeginDisabled(!lv || !live.latest() || sdkStopping);
            if (Button(s, { rw, 0 })) {
                if (xefOn()) {
                    stopXef();
                } else {
                    startXef();
                }
            }
            dot(xefOn());
            EndDisabled();
            tip("Saves the Kinect's own data, so you can film it later from any angle (F10)");
            if (!lv && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                SetTooltip("Click Live Kinect first. Then this saves the Kinect's own data as .xef.");
            }
            SameLine(0, 6);
        }
        char s[64];
        bool on = rec.active() && !exporting;
        if (rec.active() && rec.finalizing()) {
            snprintf(s, 64, "   Finishing###rv");
        } else if (exporting) {
            snprintf(s, 64, "   Stop  %d%%###rv", (int)(100 * exK / std::max(1ll, exN)));
        } else if (on) {
            double z = (double)rec.frames() / rec.fps();
            snprintf(s, 64, "   Stop  %d:%04.1f###rv", (int)z / 60, fmod(z, 60));
        } else {
            snprintf(s, 64, "   Record video###rv");
        }
        BeginDisabled(mode == Mode::None || (rec.active() && rec.finalizing()));
        if (Button(s, { rw, 0 })) {
            if (exporting) {
                rec.requestFinish();
            } else {
                toggleRec();
            }
        }
        dot(rec.active());
        EndDisabled();
        tip("Records what you see, including your camera moves (F9)");
        SameLine(0, 6);
        BeginDisabled(mode == Mode::None || exporting);
        if (Button("##snap", { cw, 0 })) {
            wantImage = snap = true;
        }
        EndDisabled();
        tip("Takes a picture of the view, without the interface (F12). Accessories are left out unless Show "
            "in recording is on.");
        {
            ImVec2 a = GetItemRectMin(), z = GetItemRectMax(), m{ (a.x + z.x) / 2, (a.y + z.y) / 2 + 1 };
            float u = (z.y - a.y) * .1f;
            auto* d = GetWindowDrawList();
            ImU32 k = grey(mode == Mode::None || exporting ? 120 : plat::now() - snapAt < .25 ? 90 : 230);
            d->AddRectFilled({ m.x - 3.4f * u, m.y - 2 * u }, { m.x + 3.4f * u, m.y + 2.6f * u }, k, u * .8f);
            d->AddRectFilled({ m.x - 1.4f * u, m.y - 3 * u }, { m.x + 1.4f * u, m.y - 1.5f * u }, k, u * .5f);
            d->AddCircleFilled({ m.x, m.y + .3f * u }, 1.65f * u, grey(42));
            d->AddCircleFilled({ m.x, m.y + .3f * u }, .85f * u, k);
        }
        SameLine(0, 10);
        if (ArrowButton("##tt", showTime ? ImGuiDir_Down : ImGuiDir_Up)) {
            showTime = !showTime;
        }
        tip("Timeline (T)");
        SameLine(0, 4);
        if (ArrowButton("##pp", showPanel ? ImGuiDir_Right : ImGuiDir_Left)) {
            showPanel = !showPanel;
        }
        tip("Settings panel (N)");
        End();
        PopStyleColor();
        PopStyleVar();
    }

    void statusbar(float W, float y, float h) {
        using namespace ImGui;
        SetNextWindowPos({ 0, y });
        SetNextWindowSize({ W, h });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 10, (h - GetFontSize()) / 2 });
        PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1, 1 });
        PushStyleColor(ImGuiCol_WindowBg, App::grey(13));
        Begin("##st", 0,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        std::string nt = mode == Mode::File ? xef.note() : "",
                    m = !msg.empty()     ? msg
            : !xefMsg.empty() && xefOn() ? xefMsg
            : recLate && rec.active()    ? "Some frames were repeated to keep up. Export renders every frame."
            : live.writer.dropped()
            ? "The disk is too slow and frames were lost. Turn off Color or use a faster drive."
            : nt;
        for (auto& c : m) {
            if (c == '\n' || c == '\r') {
                c = ' ';
            }
        }
        if (!m.empty()) {
            PushStyleColor(ImGuiCol_Text, msgBad && !msg.empty() ? IM_COL32(255, 150, 130, 255) : grey(225));
            TextUnformatted(m.c_str());
            PopStyleColor();
            if (IsItemHovered()) {
                SetTooltip("%s", m.c_str());
            }
            if (!saved.empty() && !msgBad) {
                SameLine();
                PushStyleVar(ImGuiStyleVar_FramePadding, { 4, 0 });
                if (SmallButton("Show in folder")) {
                    plat::reveal(saved);
                }
                PopStyleVar();
            }
            if (!lastXef.empty() && !xefOn() && mode == Mode::Live) {
                SameLine();
                if (SmallButton("Open recording")) {
                    std::string l = lastXef;
                    open(l);
                }
            }
        } else {
            TextDisabled("Left drag: orbit    Right drag: pan    Wheel: zoom    Right-click: menu");
        }
        char r[96];
        float sf = sensorRate();
        int n = snprintf(r, 96, "%.0f fps", GetIO().Framerate);
        if (sf > 0) {
            char g[24] = "";
            if (gen > 1) {
                snprintf(g, 24, " (%.0f)", sf * gen);
            }
            snprintf(r + n, 96 - n, "    sensor %.0f%s", sf, g);
        }
        SameLine(W - CalcTextSize(r).x - 12);
        TextDisabled("%s", r);
        if (IsItemHovered()) {
            SetTooltip("App frame rate, then the Kinect's own rate. In brackets: with generated frames.");
        }
        End();
        PopStyleColor();
        PopStyleVar(2);
    }

    void timeline(float x, float y, float w, float h) {
        using namespace ImGui;
        SetNextWindowPos({ x, y });
        SetNextWindowSize({ w, h });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 8, 5 });
        Begin("##time", 0,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        BeginDisabled(exporting);
        double d = std::max(xef.duration(), 1e-3);
        float b = GetFrameHeight(), F = GetFontSize();
        auto step = [&](int s) {
            play = false;
            int i = std::max(0, std::min(xef.count() - 1, xef.frameAt(t) + s));
            t = xef.timeOf(i);
        };
        chk("Loop", &loop, false);
        SameLine();
        PushID("speed");
        slide(&speed, .1f, 4, "%.2f x", true, F * 5);
        PopID();
        tip("Speed. Click to type a number.");
        if (std::fabs(speed - 1) > .001f) {
            SameLine(0, 4);
            if (Button("1x")) {
                speed = 1;
            }
            tip("Back to normal speed");
        }
        SameLine(std::max(F * 14, w / 2 - b * 3));
        auto ic = [&](const char* id, int k, const char* tt) {
            bool c = Button(id, { b * 1.2f, b });
            tip(tt);
            ImVec2 a = GetItemRectMin(), z = GetItemRectMax(), m{ (a.x + z.x) / 2, (a.y + z.y) / 2 };
            float s = b * .2f;
            auto* q = GetWindowDrawList();
            ImU32 u = grey(230);
            auto T = [&](float o, float dr) {
                q->AddTriangleFilled({ m.x + (o + .8f * dr) * s, m.y }, { m.x + (o - .7f * dr) * s, m.y - s },
                                     { m.x + (o - .7f * dr) * s, m.y + s }, u);
            };
            auto B = [&](float o) {
                q->AddRectFilled({ m.x + (o - .2f) * s, m.y - s }, { m.x + (o + .2f) * s, m.y + s }, u);
            };
            if (k == 0) {
                B(-1);
                T(.3f, -1);
            }
            if (k == 1) {
                T(0, -1);
            }
            if (k == 2) {
                T(0, 1);
            }
            if (k == 3) {
                B(-.55f);
                B(.55f);
            }
            if (k == 4) {
                B(1);
                T(-.3f, 1);
            }
            return c;
        };
        if (ic("##a", 0, "Jump to the start")) {
            t = in;
        }
        SameLine(0, 2);
        if (ic("##b", 1, "Previous frame")) {
            step(-1);
        }
        SameLine(0, 2);
        if (ic("##c", play ? 3 : 2, "Play or pause (Space)")) {
            play = !play;
        }
        SameLine(0, 2);
        if (ic("##d", 2, "Next frame")) {
            step(1);
        }
        SameLine(0, 2);
        if (ic("##e", 4, "Jump to the end")) {
            t = end();
            play = false;
        }
        char l[80];
        float R = F * 15;
        SameLine(w - R - 8);
        if (Button("Start")) {
            setIn();
        }
        tip("Start here (I). Playback and export use this range.");
        SameLine(0, 4);
        if (Button("End")) {
            setOut();
        }
        tip("End here (O)");
        SameLine(0, 4);
        if (Button("All")) {
            in = 0;
            outT = -1;
        }
        tip("Use the whole recording");
        SameLine();
        snprintf(l, 80, "%d:%05.2f", (int)t / 60, fmod(t, 60));
        AlignTextToFramePadding();
        TextUnformatted(l);
        ImVec2 p = GetCursorScreenPos();
        float W = GetContentRegionAvail().x, H = std::max(14.f, GetContentRegionAvail().y);
        InvisibleButton("##tl", { W, H });
        if (IsItemActive()) {
            t = std::max(0., std::min(1., (double)(GetIO().MousePos.x - p.x) / W)) * d;
        }
        auto X = [&](double s) {
            return p.x + (float)(s / d) * W;
        };
        auto* dl = GetWindowDrawList();
        float my = p.y + F * 1.15f + (H - F * 1.15f) * .5f;
        dl->AddRectFilled({ p.x, my - 2 }, { p.x + W, my + 2 }, grey(38), 2);
        dl->AddRectFilled({ X(in), my - 2 }, { X(end()), my + 2 }, grey(92), 2);
        double st = .1;
        for (double c : { .1, .2, .5, 1., 2., 5., 10., 30., 60., 120., 300. }) {
            st = c;
            if (c / d * W > F * 8) {
                break;
            }
        }
        for (double s = 0; s <= d; s += st) {
            snprintf(l, 80, st < 1 ? "%.1f" : "%.0f", s);
            dl->AddText(0, F * .82f, { X(s) + 3, p.y + 1 }, grey(105), l);
        }
        int i0 = xef.frameAt(t), rdy = cache.readyAhead();
        if (rdy > 0) {
            dl->AddRectFilled({ X(t), my - 2 }, { X(xef.timeOf(i0 + rdy - 1)), my + 2 }, grey(135), 2);
        }
        if (follow && job.active()) {
            for (float q = 0; q < W; q += 3) {
                if (job.sureAt(xef.frameAt(q / W * d))) {
                    dl->AddRectFilled({ p.x + q, my + 5 }, { p.x + q + 3, my + 7 }, acc(.9f));
                }
            }
        }
        for (auto& k : keys) {
            dl->AddNgonFilled({ X(k.t), my }, F * .32f, IM_COL32(240, 200, 90, 255), 4);
        }
        dl->AddCircleFilled({ X(t), my }, F * .42f, acc());
        EndDisabled();
        End();
        PopStyleVar();
    }

    // With everything hidden, one faint arrow brings the interface back. It is never part of a recording.
    void handle(float W) {
        using namespace ImGui;
        if (showBars) {
            return;
        }
        float b = GetFrameHeight();
        SetNextWindowPos({ W - b - 6, 6 });
        SetNextWindowSize({ b, b });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
        PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1, 1 });
        SetNextWindowBgAlpha(0);
        Begin("##back", 0,
              ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        PushStyleVar(ImGuiStyleVar_Alpha,
                     GetIO().MousePos.x > W - 160 && GetIO().MousePos.y < 160 ? 1.f : .3f);
        if (ArrowButton("##b", ImGuiDir_Left)) {
            showBars = true;
        }
        tip("Show the interface (Tab)");
        PopStyleVar();
        End();
        PopStyleVar(2);
    }

    // After a recording: choose its name and folder.
    void nameBox(float W, float H) {
        using namespace ImGui;
        if (moving) {
            if (!moveDone) {
                return;
            }
            moveTh.join();
            moving = false;
            if (moveOk) {
                if (lastXef == moveFrom) {
                    lastXef = moveTo;
                } else {
                    saved = moveTo;
                }
                say("Saved " + moveTo);
            } else {
                say("Could not move the file. It is still at " + moveFrom, true);
            }
        }
        if (pend.empty() || busy()) {
            return;
        }
        if (win2) {
        }
        float w = GetFontSize() * 26;
        SetNextWindowPos({ W / 2, H / 2 }, 0, { .5f, .5f });
        SetNextWindowSize({ w, 0 });
        PushStyleVar(ImGuiStyleVar_WindowRounding, 8);
        PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
        Begin("##name", 0, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        std::string f = pend.front();
        std::string e = f.substr(f.find_last_of('.'));
        TextUnformatted(e == ".png" || e == ".jpg"                      ? "Picture saved"
                            : e == ".mp4" || e == ".mov" || e == ".mkv" ? "Video recorded"
                                                                        : "Kinect recording finished");
        Spacing();
        PushID("nm");
        row("Name");
        if (pendFresh) {
            SetKeyboardFocusHere();
            std::string n = f.substr(f.find_last_of("\\/") + 1);
            n = n.substr(0, n.size() - e.size());
            snprintf(pendName, sizeof pendName, "%s", n.c_str());
            pendDir = f.substr(0, f.find_last_of("\\/"));
            pendFresh = false;
        }
        bool go = InputText("##v", pendName, sizeof pendName,
                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        PopID();
        folder("Folder", pendDir, nullptr);
        Spacing();
        float b = (GetContentRegionAvail().x - GetStyle().ItemSpacing.x) / 2;
        if (Button("Keep as it is", { b, 0 }) || IsKeyPressed(ImGuiKey_Escape, false)) {
            pend.erase(pend.begin());
            pendFresh = true;
        }
        SameLine();
        go |= pushb("Save", { b, 0 });
        if (go && !pend.empty()) {
            std::string n = pendName;
            for (auto& c : n) {
                if (strchr("<>:\"/\\|?*", c) || (unsigned char)c < 32) {
                    c = '_';
                }
            }
            while (!n.empty() && (n.back() == ' ' || n.back() == '.')) {
                n.pop_back();
            }
            if (!n.empty() && !pendDir.empty()) {
                char sep = pendDir.find('\\') != std::string::npos ? '\\' : '/';
                while (pendDir.size() > 3 && (pendDir.back() == '\\' || pendDir.back() == '/')) {
                    pendDir.pop_back();
                }
                std::string to = pendDir + (pendDir.back() == sep ? "" : std::string(1, sep)) + n + e;
                for (int k = 2; to != f && plat::exists(to) && k < 1000; k++) {
                    to = pendDir + sep + n + " " + std::to_string(k) + e;
                }
                (e != ".xef" && e != ".xrf" ? videoDir : recDir) = pendDir;
                plat::writeFile(plat::configDir() +
                                    (e != ".xef" && e != ".xrf" ? "/videodir.txt" : "/recdir.txt"),
                                pendDir.data(), pendDir.size());
                if (to != f) {
                    moving = true;
                    moveDone = false;
                    moveFrom = f;
                    moveTo = to;
                    say("Moving the file...");
                    moveTh = std::thread([this] {
                        moveOk = plat::moveFile(moveFrom, moveTo);
                        if (moveOk && moveFrom.size() > 4 && moveFrom[moveFrom.size() - 4] == '.' &&
                            moveFrom[moveFrom.size() - 3] == 'x') {
                            for (const char* x :
                                 { ".wav", ".room", ".pair", "_Kinect360.xef", "_Kinect360.room" }) {
                                if (plat::exists(side(moveFrom, x))) {
                                    plat::moveFile(side(moveFrom, x), side(moveTo, x));
                                }
                            }
                        }
                        moveDone = true;
                    });
                } else {
                    say("Saved " + f);
                }
                pend.erase(pend.begin());
                pendFresh = true;
            }
        }
        End();
        PopStyleVar(2);
    }

    // ---- follow a spot or a head ("gimbal") ----
    V3 mir(V3 p) const {
        if (look.mirror) {
            p.x = -p.x;
        }
        return p;
    }

    V3 disp(V3 p) const { return mir((scan.on() ? scan.pose() : stab) * p); }

    bool project(V3 p, float& sx, float& sy, float& depth) { return projectV(disp(p), sx, sy, depth); }

    bool projectV(V3 p, float& sx, float& sy, float& depth) {
        float m[16];
        shown.matrix(vpW / vpH, m);
        float x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
              y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
              w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
        if (w <= .05f) {
            return false;
        }
        sx = vpX + (x / w * .5f + .5f) * vpW;
        sy = vpY + (.5f - y / w * .5f) * vpH;
        depth = w;
        return true;
    }

    bool pickAt(float mx, float my, V3& out) {
        if (!held || !held->data[kDepth]) {
            return false;
        }
        const Calib& c = calib();
        float best = 1e9f;
        bool hit = false;
        const uint8_t* d = held->data[kDepth];
        for (int i = 0; i < DW * DH; i++) {
            uint16_t z;
            memcpy(&z, d + i * 2, 2);
            if (!z) {
                continue;
            }
            V3 p{ c.ray[i * 2] * z * .001f, c.ray[i * 2 + 1] * z * .001f, z * .001f };
            if (p.z < look.zmin || p.z > look.zmax) {
                continue;
            }
            float x, y, w;
            if (!project(p, x, y, w)) {
                continue;
            }
            float e = std::hypot(x - mx, y - my);
            if (e > 14) {
                continue;
            }
            float s = w + e * .02f;
            if (s < best) {
                best = s;
                out = p;
                hit = true;
            }
        }
        return hit;
    }

    void beginFollow(V3 p, bool head) {
        picking = false;
        headMsg = false;
        followHead = head;
        follow = true;
        followLost = false;
        followPan = V3();
        followFrom = lockAt = shown.target;
        followBlend = 0;
        lf1 = lf2 = stab * p;
        if (mode == Mode::File) {
            if (xef.indexing()) {
                follow = false;
                say("The recording is still being scanned. Try again in a moment.", true);
                return;
            }
            job.start(&xef, calib(), std::max(0, shownIdx), p, followArea, head);
        } else if (held && !head) {
            if (!lt.start((const uint16_t*)held->data[kDepth], (const uint16_t*)held->data[kIR], calib(), p,
                          followArea)) {
                follow = false;
                say("There is not enough depth data at that spot. Try another one.", true);
            }
        }
    }

    void stopFollow() {
        follow = picking = false;
        job.stop();
    }

    void followNearestHead() {
        headMsg = false;
        FramePtr f = held;
        if (mode == Mode::File && shownIdx >= 0) {
            f = xef.load(shownIdx, 1u << kDepth | 1u << kSkel);
        }
        if (f && f->data[kSkel]) {
            BodyFrameRec b;
            memcpy(&b, f->data[kSkel], sizeof b);
            int i = nearestBody(b, disp(shown.target));
            if (i >= 0) {
                beginFollow({ b.body[i].pos[3].x, b.body[i].pos[3].y, b.body[i].pos[3].z }, true);
                return;
            }
        }
        headMsg = true;
    }

    void liveFollow(const Frame& f, float dt) {
        if (!follow || mode != Mode::Live) {
            return;
        }
        V3 p = lf1;
        if (followHead) {
            followLost = true;
            if (f.data[kSkel]) {
                BodyFrameRec b;
                memcpy(&b, f.data[kSkel], sizeof b);
                int i = nearestBody(b, liveP);
                if (i >= 0) {
                    liveP = { b.body[i].pos[3].x, b.body[i].pos[3].y, b.body[i].pos[3].z };
                    followLost = false;
                }
            }
        } else if (f.data[kDepth]) {
            followLost = !lt.step((const uint16_t*)f.data[kDepth], (const uint16_t*)f.data[kIR], calib());
            liveP = lt.pos();
        }
        (void)p;
        (void)dt;
    }

    void applyFollow(float dt, bool snap) {
        if (!follow) {
            return;
        }
        V3 p;
        if (mode == Mode::File) {
            std::function<V3(int, V3)> turn = [this](int k, V3 q) {
                Pose m;
                return motion.frame(k, m) ? undo(m) * q : stab * q;
            };
            if (!job.at(xef, t, followSmooth, p, gimbal() ? &turn : nullptr)) {
                return;
            }
            followLost = job.finished() && !job.sureAt(xef.frameAt(t));
        } else {
            float k = followSmooth <= .01f ? 1 : 1 - std::exp(-dt / (followSmooth * .3f));
            lf1 = lf1 + (stab * liveP - lf1) * k;
            lf2 = lf2 + (lf1 - lf2) * k;
            p = lf2;
        }
        followP = p;
        V3 g = mir(p) + followPan;
        if (posX) {
            g.x = lockAt.x + followPan.x;
        }
        if (posY) {
            g.y = lockAt.y + followPan.y;
        }
        if (posZ) {
            g.z = lockAt.z + followPan.z;
        }
        followBlend = snap ? 1 : std::min(1.f, followBlend + dt / .7f);
        float s = followBlend * followBlend * (3 - 2 * followBlend);
        shown.target = followFrom + (g - followFrom) * s;
        cam.target = shown.target;
    }

    void marks(ImDrawList* d) {
        auto ring = [&](float x, float y, float r, ImU32 c) {
            d->AddCircle({ x, y }, r, IM_COL32(0, 0, 0, 160), 40, 3.5f);
            d->AddCircle({ x, y }, r, c, 40, 1.6f);
        };
        float x, y, w, u = vpH / 2 / std::tan(shown.fov * .0087266f);
        d->PushClipRect({ vpX, vpY }, { vpX + vpW, vpY + vpH }, true);
        if (picking) {
            ImVec2 m = ImGui::GetIO().MousePos;
            V3 p;
            float r = pickAt(m.x, m.y, p) && project(p, x, y, w) ? followArea * u / w : 14;
            ring(m.x, m.y, r, IM_COL32_WHITE);
        } else if (follow && !busy() && projectV(mir(followP), x, y, w)) {
            float r = (followHead ? .12f : followArea) * u / w;
            ring(x, y, std::max(6.f, r), followLost ? IM_COL32(255, 150, 130, 255) : acc());
            d->AddCircleFilled({ x, y }, 2.5f, IM_COL32_WHITE);
        }
        d->PopClipRect();
    }

    void resetCam() { view(0, 0); }

    void setIn() {
        in = t;
        if (outT >= 0 && outT <= in) {
            outT = -1;
        }
    }

    void setOut() {
        if (t > in) {
            outT = t;
        }
    }

    void input(bool hover, float viewH, float dt) {
        using namespace ImGui;
        auto& io = GetIO();
        if (exporting || seqOn) {
            return;
        }
        V3 tBefore = cam.target;
        static bool grab = false;
        bool any = io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2];
        if (!any) {
            grab = false;
        } else if (hover && (IsMouseClicked(0) || IsMouseClicked(1) || IsMouseClicked(2))) {
            grab = true;
        }
        bool touched = false;
        static bool rc = false;
        if (hover && IsMouseClicked(1)) {
            rc = true;
        }
        if (rc && IsMouseReleased(1)) {
            rc = false;
            if (io.MouseDragMaxDistanceSqr[1] < 25 && !picking) {
                menuAsk = true;
                menuHit = (mode == Mode::File || mode == Mode::Live) && !look.flat &&
                    pickAt(io.MousePos.x, io.MousePos.y, menuP);
            }
        }
        if (full && !showBars && !picking && !io.WantTextInput && IsKeyPressed(ImGuiKey_Escape, false)) {
            fullscreen();
            showBars = true;
        }
        if (look.flat && mode != Mode::Cloud) {
            if (grab) {
                ren.pan[0] += io.MouseDelta.x / viewH;
                ren.pan[1] += io.MouseDelta.y / viewH;
            }
            if (hover && io.MouseWheel) {
                ren.zoom = std::max(.2f, std::min(20.f, ren.zoom * std::pow(1.13f, io.MouseWheel)));
            }
            if (IsKeyPressed(ImGuiKey_R, false) && !io.WantTextInput) {
                ren.pan[0] = ren.pan[1] = 0;
                ren.zoom = 1;
            }
        }
        bool d3 = (!look.flat || mode == Mode::Cloud) && !lockView;
        if (d3 && hover && IsMouseDoubleClicked(0) && io.KeyCtrl) {
            if (follow) {
                stopFollow();
            }
            grab = false;
        } else if (d3 && hover && (picking ? IsMouseClicked(0) : IsMouseDoubleClicked(0)) &&
                   (mode == Mode::File || mode == Mode::Live)) {
            V3 p;
            if (pickAt(io.MousePos.x, io.MousePos.y, p)) {
                beginFollow(p, false);
                grab = false;
            }
        }
        if (picking && IsKeyPressed(ImGuiKey_Escape, false)) {
            picking = false;
        }
        if (d3 && grab && (io.MouseDelta.x || io.MouseDelta.y)) {
            touched = true;
            if ((io.MouseDown[0] || io.MouseDown[2]) && !io.KeyShift) {
                cam.yaw -= io.MouseDelta.x * .3f;
                cam.pitch = std::max(-89.f, std::min(89.f, cam.pitch + io.MouseDelta.y * .3f));
            } else {
                V3 r, u;
                cam.axes(r, u);
                float s = 2 * cam.dist * std::tan(cam.fov * .0087266f) / viewH;
                cam.target = cam.target - r * (io.MouseDelta.x * s) + u * (io.MouseDelta.y * s);
            }
        }
        if (d3 && hover && io.MouseWheel) {
            touched = true;
            float d = cam.dist * std::pow(.88f, io.MouseWheel);
            if (d < .15f) {
                cam.target = cam.target + cam.forward() * (.15f - d + .02f);
                d = .15f;
            }
            cam.dist = std::min(d, 20.f);
        }
        if (!io.WantTextInput) {
            V3 r, u, f = cam.forward(), m;
            cam.axes(r, u);
            float s = dt * (io.KeyShift ? 2.5f : .8f);
            if (IsKeyDown(ImGuiKey_W)) {
                m = m + f;
            }
            if (IsKeyDown(ImGuiKey_S)) {
                m = m - f;
            }
            if (IsKeyDown(ImGuiKey_D)) {
                m = m + r;
            }
            if (IsKeyDown(ImGuiKey_A)) {
                m = m - r;
            }
            if (IsKeyDown(ImGuiKey_E)) {
                m = m + u;
            }
            if (IsKeyDown(ImGuiKey_Q)) {
                m = m - u;
            }
            if (d3 && dot(m, m) > 0) {
                touched = true;
                cam.target = cam.target + m * s;
            }
            if (IsKeyPressed(ImGuiKey_F9, false)) {
                toggleRec();
            }
            if (IsKeyPressed(ImGuiKey_F10, false) && mode == Mode::Live) {
                if (xefOn()) {
                    stopXef();
                } else {
                    startXef();
                }
            }
            if (IsKeyPressed(ImGuiKey_Tab, false)) {
                showBars = !showBars;
            }
            if (IsKeyPressed(ImGuiKey_N, false)) {
                showPanel = !showPanel;
            }
            if (IsKeyPressed(ImGuiKey_T, false)) {
                showTime = !showTime;
            }
            if (IsKeyPressed(ImGuiKey_L, false)) {
                lockView = !lockView;
            }
            if (d3 && IsKeyPressed(ImGuiKey_R, false)) {
                resetCam();
            }
            if (io.KeyCtrl) {
                if (IsKeyPressed(ImGuiKey_0, false)) {
                    uiScale = 100;
                }
                if (IsKeyPressed(ImGuiKey_Equal) || IsKeyPressed(ImGuiKey_KeypadAdd)) {
                    uiScale = std::min(200.f, uiScale + 10);
                }
                if (IsKeyPressed(ImGuiKey_Minus) || IsKeyPressed(ImGuiKey_KeypadSubtract)) {
                    uiScale = std::max(70.f, uiScale - 10);
                }
            }
            if (IsKeyPressed(ImGuiKey_F11, false)) {
                fullscreen();
            }
            if (IsKeyPressed(ImGuiKey_F12, false) && !exporting) {
                wantImage = snap = true;
            }
            if (mode == Mode::File) {
                if (IsKeyPressed(ImGuiKey_Space, false)) {
                    play = !play;
                }
                if (IsKeyPressed(ImGuiKey_K, false)) {
                    addKey();
                }
                if (IsKeyPressed(ImGuiKey_I, false)) {
                    setIn();
                }
                if (IsKeyPressed(ImGuiKey_O, false)) {
                    setOut();
                }
            }
        }
        if (follow) {
            followPan = followPan + (cam.target - tBefore);
        }
        cam.yaw -= spin * dt;
        if (touched && usePath) {
            usePath = false; // grabbing the view takes over from the path
        }
    }

    // Borderless: an ordinary window the size of the screen it is on, so other windows and the taskbar can
    // still come to the front.
    void fullscreen() {
        static int x, y, w, h;
        static bool maxed = false;
        full = !full;
        // one line taller than the screen: graphics drivers take over windows that match it exactly
        if (full) {
            maxed = glfwGetWindowAttrib(win, GLFW_MAXIMIZED);
            if (maxed) {
                glfwRestoreWindow(win);
            }
            glfwGetWindowPos(win, &x, &y);
            glfwGetWindowSize(win, &w, &h);
            int n = 0;
            GLFWmonitor **ms = glfwGetMonitors(&n), *best = glfwGetPrimaryMonitor();
            long long most = -1;
            for (int i = 0; i < n; i++) {
                int a, b;
                glfwGetMonitorPos(ms[i], &a, &b);
                const GLFWvidmode* v = glfwGetVideoMode(ms[i]);
                long long o = (long long)std::max(0, std::min(x + w, a + v->width) - std::max(x, a)) *
                    std::max(0, std::min(y + h, b + v->height) - std::max(y, b));
                if (o > most) {
                    most = o;
                    best = ms[i];
                }
            }
            int a, b;
            glfwGetMonitorPos(best, &a, &b);
            const GLFWvidmode* v = glfwGetVideoMode(best);
            glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE);
            glfwSetWindowPos(win, a, b);
            glfwSetWindowSize(win, v->width, v->height + 1);
        } else {
            glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_TRUE);
            glfwSetWindowPos(win, x, y);
            glfwSetWindowSize(win, w, h);
            if (maxed) {
                glfwMaximizeWindow(win);
            }
        }
    }

    void ease(float dt) {
        if (usePath && keys.size() > 1 && mode == Mode::File) {
            shown = cam = pathAt(t);
            applyFollow(dt, false);
            return;
        }
        float k = camSmooth <= .001f ? 1 : 1 - std::exp(-dt / camSmooth);
        auto L = [k](float& a, float b) {
            a += (b - a) * k;
        };
        V3 g = cam.target;
        L(shown.target.x, g.x);
        L(shown.target.y, g.y);
        L(shown.target.z, g.z);
        L(shown.yaw, cam.yaw);
        L(shown.pitch, cam.pitch);
        L(shown.dist, cam.dist);
        L(shown.fov, cam.fov);
        L(shown.roll, cam.roll);
        applyFollow(dt, false);
    }
};

static App* A;

static void style(float s) { // Blender's dark theme; called again when the interface size changes
    auto& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.FrameRounding = 6;
    st.GrabRounding = 6;
    st.PopupRounding = 5;
    st.WindowRounding = 6;
    st.WindowBorderSize = 0;
    st.PopupBorderSize = 1;
    st.FramePadding = { 7, 3.5f };
    st.ItemSpacing = { 7, 7 };
    st.WindowPadding = { 10, 9 };
    st.ScrollbarSize = 8;
    st.GrabMinSize = 8;
    ImGui::GetIO().ConfigDebugHighlightIdConflicts = false;
    ImGui::GetIO().ConfigDragClickToInputText = true;
    st.ScaleAllSizes(s);
    st.FontSizeBase = 14.5f;
    st.FontScaleDpi = s;
    const char* f = "C:\\Windows\\Fonts\\segoeui.ttf";
    static bool first = true;
    if (first && plat::exists(f)) {
        ImGui::GetIO().Fonts->AddFontFromFileTTF(f);
    }
    first = false;
}

static int fatal(const std::string& s) {
#ifdef _WIN32
    MessageBoxA(0, s.c_str(), APP_NAME, MB_ICONERROR);
#endif
    fprintf(stderr, "%s\n", s.c_str());
    return 1;
}

int main(int argc, char** argv) {
    auto av = plat::args(argc, argv);
    App app;
    A = &app;
    app.loadSettings();
    app.loadViews();
    // Command line, for batch exports: --export out.mp4 [--from s] [--to s] [--set key=value] file.xef
    std::string file, exp, shot, recTo, scanTo, pointsTo;
    bool learn = false, goPair = false, matchWant = false;
    int scanStep = 0;
    double shotAt = 3, recSec = 0, from = 0, to = -1;
    bool goLive = false, quit = false;
    double xefRec = 0;
    int xefState = 0, wantFollow = 0;
    V3 fp;
    for (size_t i = 1; i < av.size(); i++) {
        auto& a = av[i];
        auto nx = [&] {
            return i + 1 < av.size() ? av[++i] : std::string();
        };
        if (a == "--export") {
            exp = nx();
        } else if (a == "--from") {
            from = atof(nx().c_str());
        } else if (a == "--to") {
            to = atof(nx().c_str());
        } else if (a == "--live") {
            goLive = true;
        } else if (a == "--image") {
            app.imagePath = nx();
            app.wantImage = true;
        } else if (a == "--scan") {
            scanTo = nx();
        } else if (a == "--points") {
            pointsTo = nx();
        } else if (a == "--learn") {
            learn = true;
        } else if (a == "--pair") {
            goPair = true;
        } else if (a == "--match") {
            matchWant = true;
        } else if (a == "--ndi") {
            std::string e;
            if (!app.ndi.start(APP_NAME, e)) {
                fprintf(stderr, "%s\n", e.c_str());
            }
        } else if (a == "--shot") {
            shot = nx();
            shotAt = atof(nx().c_str());
        } else if (a == "--rec") {
            recTo = nx();
            recSec = atof(nx().c_str());
        } else if (a == "--preset") {
            app.preset(atoi(nx().c_str()));
        } else if (a == "--mine") {
            std::string n = nx();
            int i = 0;
            while (i < (int)app.mine.size() && app.mine[i].name != n) {
                i++;
            }
            if (i == (int)app.mine.size()) {
                return fatal("No preset called " + n);
            }
            app.applyMine(i);
            app.lookSel = 100 + i;
        } else if (a == "--tab") {
            app.tab = atoi(nx().c_str());
            app.clampAll();
        } else if (a == "--follow") {
            sscanf(nx().c_str(), "%f,%f,%f", &fp.x, &fp.y, &fp.z);
            wantFollow = 1;
        } else if (a == "--xefrec") {
            xefRec = atof(nx().c_str());
            app.recDir = nx();
        } else if (a == "--set") {
            std::string k = nx();
            size_t e = k.find('=');
            if (e == std::string::npos || !app.set(k.substr(0, e), k.substr(e + 1))) {
                return fatal("Unknown setting: " + k);
            }
        } else {
            file = a;
        }
    }
    app.clampAll();
    app.shown = app.cam;
    bool batch = !exp.empty();
    glfwSetErrorCallback([](int, const char* e) { fprintf(stderr, "glfw: %s\n", e); });
    if (!glfwInit()) {
        return fatal("Could not start the window system.");
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, 1);
    glfwWindowHint(GLFW_DEPTH_BITS, 0);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);
    GLFWwindow* w = app.win = glfwCreateWindow(1500, 880, APP_NAME " " APP_VERSION, 0, 0);
    if (!w) {
        return fatal("This app needs a graphics card and driver with OpenGL 4.5. Update the GPU driver from "
                     "NVIDIA, AMD or Intel.");
    }
    glfwMakeContextCurrent(w);
    glfwSwapInterval(1);
    if (const char* m = G.load([](const char* n) { return (void*)glfwGetProcAddress(n); })) {
        return fatal(std::string("The graphics driver is missing ") + m + ". Please update it.");
    }
    if (const char* e = app.ren.init()) {
        return fatal(std::string("Shader error: ") + e);
    }
    if (const char* e = app.ov.init()) {
        return fatal(std::string("Shader error: ") + e);
    }
    app.audio.init();
    if (const char* e = app.scan.init()) {
        return fatal(std::string("Shader error: ") + e);
    }
    app.textures = true;
    app.typical = Calib::typical();
    app.haveOwn = app.own.load(app.calibPath());
    app.applyCalib();
    app.enc.probe();
    if (app.dispOn && !batch) {
        app.openSecond();
    }
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    float sc = 1, sy;
    glfwGetWindowContentScale(w, &sc, &sy);
    style(sc);
    float styled = 100;
    if (const char* e = getenv("KC_THEME")) {
        app.setTheme(atoi(e));
    }
    glfwSetDropCallback(w, [](GLFWwindow*, int n, const char** p) {
        if (n) {
            A->open(p[0]);
        }
    });
    ImGui_ImplGlfw_InitForOpenGL(w, true);
    ImGui_ImplOpenGL3_Init("#version 450");
    if (goPair) {
        app.goPair();
    } else if (goLive) {
        app.goLive();
    } else {
        app.open(file);
    }
    if (batch || !shot.empty()) {
        fprintf(stderr, "%s\n%s\n", (const char*)glGetString(GL_RENDERER), app.msg.c_str());
    }
    double last = plat::now(), t0 = last;
    int code = 0;
    bool started = false;
    while (!quit) {
        glfwPollEvents();
        double now = plat::now();
        float dt = (float)std::min(.1, now - last);
        last = now;
        if (glfwWindowShouldClose(w)) {
            if (app.rec.active()) {
                app.exporting = false;
                app.rec.finish();
            }
            break;
        }
        if (now - app.lastRate > .5) {
            uint64_t b = app.xef.bytesRead;
            app.mbps = b >= app.lastBytes ? (float)((b - app.lastBytes) / 1e6 / (now - app.lastRate)) : 0;
            app.lastBytes = b;
            app.lastRate = now;
        }
        int fw, fh;
        glfwGetFramebufferSize(w, &fw, &fh);
        bool vis = fw > 0 && fh > 0;
        // Layout in ImGui points
        if (styled != app.uiScale && !ImGui::IsMouseDown(0)) {
            style(sc * (styled = app.uiScale) /
                  100); // on release, or the slider would run away from the mouse
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        auto& io = ImGui::GetIO();
        float W = io.DisplaySize.x, H = io.DisplaySize.y, fs = ImGui::GetFontSize();
        const float gp = 3;
        bool bars = app.showBars;
        float tb = bars ? fs * 2.3f : 0, sb = bars ? fs * 1.55f : 0,
              pw = bars && app.showPanel ? std::min(fs * app.panelW, W * .6f) : 0,
              th = bars && app.showTime && app.mode == Mode::File ? std::min(fs * app.timeH, H * .4f) : 0;
        float g1 = bars ? gp : 0, vx = 0, vy = tb + g1, vw = std::max(16.f, W - pw - (pw ? gp : 0)),
              vh = std::max(16.f, H - vy - sb - g1 - (th ? th + gp : 0));
        auto& r = RES[app.out.res];
        float asp = (float)r.w / r.h, iw = std::min(vw, vh * asp), ih = iw / asp;
        float px = W > 0 ? fw / W : 1;
        iw = std::floor(iw * px) / px;
        ih = std::floor(ih * px) / px;
        ImVec2 a{ std::floor((vx + (vw - iw) / 2) * px) / px,
                  std::floor((vy + (vh - ih) / 2) * px) / px }; // whole pixels, or every dot is blurred
        app.vpX = a.x;
        app.vpY = a.y;
        app.vpW = iw;
        app.vpH = ih;
        bool hover = !io.WantCaptureMouse && io.MousePos.x >= vx && io.MousePos.x < vx + vw &&
            io.MousePos.y >= vy && io.MousePos.y < vy + vh;
        app.paint();
        app.input(hover, ih, dt);
        app.secondInput();
        if (app.seqOn) {
            app.seqStep();
        } else if (app.exporting && !app.rec.finalizing()) {
            app.exportStep();
        } else if (!app.exporting) {
            if (app.mode == Mode::File) {
                app.updateFile(dt);
            }
            if (app.mode == Mode::Live) {
                app.updateLive();
            }
            app.ease(dt);
            app.ren.dt = dt;
            bool on = app.rec.active() && !app.rec.finalizing(), full = false;
            app.steady();
            if (app.mode == Mode::File && app.follow && app.gimbal()) {
                app.applyFollow(0, false);
            }
            (void)full;
            const bool send = app.ndi.on() && app.mode != Mode::None;
            // The preview, the video and NDI are drawn separately, each at its own size, so none of them is a
            // shrunken (and darker) copy of another.
            auto shot_ = [&](int set, int w, int h, auto use) {
                app.ren.useSet(set);
                app.render(w, h);
                if (!app.accInVideo) {
                    use();
                }
                if (app.accInVideo) {
                    app.accessories(w, h);
                    use();
                }
            };
            if (on) {
                app.ren.alpha = app.rec.kind() && app.clearBg;
                shot_(1, r.w, r.h, [&] { app.recordStep(); });
                app.ren.alpha = false;
            }
            if (send && app.ndi.due(plat::now())) {
                const int L[] = { 540, 720, 1080, 0 };
                int lim = L[app.ndiOut], sm = std::min(r.w, r.h);
                float q = lim && sm > lim ? (float)lim / sm : 1;
                int nw = (int)std::lround(r.w * q) & ~1, nh = (int)std::lround(r.h * q) & ~1;
                shot_(2, nw, nh, [&] {
                    app.ndi.frame(app.ren.texture(), nw, nh, 0,
                                  app.ndiOut ? app.out.fps : std::min(30, app.out.fps), plat::now());
                });
            }
            if (app.wantImage) {
                app.saveImage();
            }
            app.drawSecond();
            app.ren.useSet(0);
            if (vis && !app.moved()) {
                int rw = app.bigView ? r.w : std::max(16, (int)std::lround(iw * px)),
                    rh = app.bigView ? r.h : std::max(16, (int)std::lround(ih * px));
                app.render(rw, rh);
                app.accessories(rw, rh);
            }
        }
        if (app.exporting && app.ndi.on() && app.ren.texture()) {
            const int L[] = { 540, 720, 1080, 0 };
            app.ndi.frame(app.ren.texture(), app.ren.w(), app.ren.h(), L[app.ndiOut], app.out.fps,
                          plat::now());
        }
        {
            std::string m;
            bool ok;
            if (app.scan.takeResult(m, ok)) {
                app.say(m, !ok);
                if (ok) {
                    app.saved = m.substr(6, m.rfind(" (") - 6);
                }
            }
        }
        // above 60 fps the screen must not set the pace
        {
            static int si = 1;
            bool fast =
                app.gen > 1 && !app.exporting && (app.rec.active() || app.ndi.on()) && app.out.fps > 60;
            if (si != !fast) {
                si = !fast;
                glfwSwapInterval(si);
            }
        }
        app.rec.poll();
        app.endCheck();
        app.soundPoll();
        app.convPoll();
        app.xefPoll();
        auto* bg = ImGui::GetBackgroundDrawList();
        bg->AddRectFilled({ 0, 0 }, { W, H }, App::grey(8));
        bg->AddRectFilled({ vx, vy }, { vx + vw, vy + vh }, App::grey(12), bars ? 6.f : 0.f);
        if (app.moved() && !app.exporting) {
            const char* m = "The view is on the other display. You can still steer it from here.";
            ImVec2 z = ImGui::CalcTextSize(m);
            bg->AddText({ vx + (vw - z.x) / 2, vy + vh / 2 }, App::grey(150), m);
        } else if (app.ren.texture()) {
            bg->AddImage((ImTextureID)(intptr_t)app.ren.small((int)std::lround(iw * px)), a,
                         { a.x + iw, a.y + ih }, { 0, 1 }, { 1, 0 });
        }
        if (app.rec.active()) {
            bg->AddRect(a, { a.x + iw, a.y + ih }, IM_COL32(225, 70, 70, 255), 0.0f, 2.0f);
        }
        app.marks(bg);
        if (app.mode == Mode::None) {
            const char* s = "Drop a .xef recording here, or choose Live Kinect";
            ImVec2 z = ImGui::CalcTextSize(s);
            bg->AddText({ vx + (vw - z.x) / 2, vy + vh / 2 }, App::grey(170), s);
        }
        if (!pw) {
            app.scanSetupOpen = false;
        }
        if (bars) {
            app.topbar(W, tb);
            app.statusbar(W, H - sb, sb);
        }
        if (pw) {
            app.properties(W - pw, vy, pw, H - vy - sb - g1);
        }
        if (th) {
            app.timeline(0, vy + vh + gp, vw, th);
        }
        {
            float e = std::max(8.f, fs * .55f);
            if (pw) {
                app.edge("##ex", W - pw - gp / 2 - e / 2, vy, e, H - vy - sb, true, &app.panelW, fs);
            }
            if (th) {
                app.edge("##ey", 0, vy + vh + gp / 2 - e / 2, vw - e / 2, e, false, &app.timeH, fs);
            }
        }
        app.handle(W);
        app.popButton(vx, vy, vw);
        app.nameBox(W, H);
        app.viewMenu();
        ImGui::Render();
        glViewport(0, 0, fw, fh);
        glClearColor(.05f, .05f, .05f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        double el = now - t0;
        if (!shot.empty() && el > shotAt) {
            std::vector<uint8_t> b(fw * fh * 3), o;
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, fw, fh, GL_RGB, GL_UNSIGNED_BYTE, b.data());
            std::string h = "P6 " + std::to_string(fw) + " " + std::to_string(fh) + " 255\n";
            o.assign(h.begin(), h.end());
            for (int y = fh; y--;) {
                o.insert(o.end(), b.begin() + y * fw * 3, b.begin() + (y + 1) * fw * 3);
            }
            plat::writeFile(shot, o.data(), o.size());
            fprintf(stderr, "status: %s | %s | sensor %.1f fps | ndi %lld frames, %d viewers\n",
                    app.live.status().c_str(), app.msg.c_str(), app.sensorRate(), app.ndi.sent(),
                    app.ndi.viewers());
            quit = true;
        }
        if (wantFollow == 1 && app.shownIdx >= 0 && !app.xef.indexing()) {
            app.beginFollow(fp, false);
            wantFollow = 2;
        }
        if (batch && wantFollow) {
            app.play = false;
        }
        if (batch && wantFollow && !(wantFollow == 2 && app.job.finished())) {
        } else if (learn && app.shownIdx >= 0 && !app.xef.indexing()) {
            learn = false;
            app.learnFromFile(true);
        }
        if (batch && !started && !learn && app.enc.ready() &&
            !(app.mode == Mode::File && app.xef.indexing())) {
            started = true;
            app.in = from;
            app.outT = to;
            app.beginExport(exp);
            if (!app.rec.active()) {
                code = fatal("Export failed: " + app.msg);
                quit = true;
            }
        } else if (batch && started && !app.busy()) {
            fprintf(stderr, "%s\n", app.msg.c_str());
            code = app.msgBad;
            quit = true;
        }
        if (!scanTo.empty()) {
            if (scanStep == 0 && app.xef.count() && !app.xef.indexing() && app.shownIdx >= 0) {
                app.startScan();
                scanStep = 1;
            } else if (scanStep == 1 && app.scan.state() == Scanner::Done) {
                fprintf(stderr, "scanned %d frames, final fit %.2f\n", app.scan.frames(), app.scan.fit());
                app.scan.save(scanTo, app.scanBig, app.scanSmooth);
                scanStep = 2;
            } else if (scanStep == 2 && !app.scan.saving() && app.msg.rfind("Scanned", 0) != 0) {
                fprintf(stderr, "%s\n", app.msg.c_str());
                code = app.msgBad;
                if (shot.empty()) {
                    quit = true;
                }
                scanStep = 3;
            }
        }
        if (recSec > 0 && !started && app.enc.ready() && (app.xef.count() || app.live.latest())) {
            started = true;
            app.nextVideo = recTo;
            app.toggleRec();
            app.nextVideo.clear();
            if (app.rec.active()) {
            } else {
                fprintf(stderr, "%s\n", app.msg.c_str());
                quit = true;
            }
        } else if (recSec > 0 && started) {
            if (!app.busy()) {
                fprintf(stderr, "%s late=%d\n", app.msg.c_str(), app.recLate);
                quit = true;
            } else if (app.rec.active() && plat::now() - app.recStart > recSec) {
                app.rec.requestFinish();
            }
        }
        if (xefRec > 0) {
            if (!xefState && app.live.latest()) {
                app.startXef();
                xefState = 1;
            } else if (xefState == 1 && app.xefSecs > xefRec) {
                app.stopXef();
                xefState = 2;
            } else if (xefState && !app.xefOn()) {
                fprintf(stderr, "xef: %s | %s\n", app.msg.c_str(), app.lastXef.c_str());
                quit = true;
            }
        }
        if (matchWant && app.haveCal2 && app.live2.latest() && app.live.latest()) {
            matchWant = false;
            app.matchOn = 1;
            app.matchAt = plat::now();
        }
        if (app.matchOn == 0 && !app.matchMsg.empty()) {
            static bool told = false;
            if (!told) {
                told = true;
                fprintf(stderr, "%s\npose %.2f %.2f %.2f %.3f %.3f %.3f\n", app.matchMsg.c_str(),
                        app.pairTurn, app.pairTilt, app.pairRoll, app.pairX, app.pairY, app.pairZ);
            }
        }
        if (!pointsTo.empty() && app.shownIdx >= 0 && !app.xef.indexing() &&
            !(app.pair && app.xef2.indexing())) {
            if (!started) {
                started = true;
                app.in = from;
                app.outT = to;
                app.beginSeq(pointsTo);
                if (!app.seqOn) {
                    code = fatal("Export failed: " + app.msg);
                    quit = true;
                }
            } else if (!app.busy()) {
                fprintf(stderr, "%s\n", app.msg.c_str());
                code = app.msgBad;
                quit = true;
            }
        }
        if (vis) {
            glfwSwapBuffers(w);
        } else if (!app.exporting) {
            plat::sleepMs(4);
        }
    }
    if (app.moveTh.joinable()) {
        app.moveTh.join();
    }
    if (!batch) {
        app.saveSettings();
    }
    app.ndi.stop();
    app.closeSource();
    {
        bool d = app.dispOn;
        app.closeSecond();
        app.dispOn = d;
    }
    if (!app.muxVideo.empty()) {
        app.mux.wait();
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwTerminate();
    return code;
}
