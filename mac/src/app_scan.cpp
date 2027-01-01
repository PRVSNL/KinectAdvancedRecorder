// Feeding the 3D scanner.
#include "app.h"

// Adds one frame to the 3D scan.
void App::scanFrame(const FramePtr& f) {
    if (scanner.state() != Scanner::Scanning || !f || !f->data[kDepth]) {
        return;
    }
    static std::vector<uint16_t> d(DW * DH);
    memcpy(d.data(), f->data[kDepth], DW * DH * 2);
    scanner.frame(d.data(), renderer.depthTex(), renderer.colorTex(), renderer.mapTex(), renderer.hasColor());
}

// Starts a new 3D scan, from the live Kinect or the opened recording.
void App::startScan() {
    stopFollowing();
    followCameraPath = false;
    if (frameFactor > 1) {
        setFrameFactor(1);
    }
    if (!scanner.start(scanSetup)) {
        showMessage("The graphics card has no room for this level of detail. Choose a lower one.", true);
        return;
    }
    if (mode == Mode::File) {
        nextScanFrame = std::max(0, recording.frameAt(rangeStart));
        playing = false;
    }
    camera = Camera();
    camera.target = mirrored(scanner.center());
    camera.dist = scanSetup.size * 1.9f;
    camera.pitch = 12;
    camera.yaw = 0;
    look.flat = false;
}
