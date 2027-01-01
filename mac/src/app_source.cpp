// Opening recordings and starting the live Kinect.
#include "app.h"

std::string App::keyPath() {
    size_t h = std::hash<std::string>()(path);
    return plat::configDir() + "/camera_" + std::to_string(h) + ".txt";
}

// Shows a line in the status bar. bad marks it as an error.
void App::showMessage(const std::string& s, bool bad) {
    message = s;
    messageIsError = bad;
}

// Hands the current calibration to the graphics card.
void App::applyCalib() {
    renderer.setCalib(calib());
    if (gpuReady) {
        scanner.setCalib(calib());
        liveMotion.setCalib(calib());
        gimbalReference = Pose();
        motionJob.stop();
    }
}

void App::findCalib() {
    if (haveFileCalib || fileCalibTried) {
        return;
    }
    auto c = recording.calibration();
    if (c.empty()) {
        return;
    }
    fileCalibTried = true;
    if (fileCalib.fromXef(c.data(), c.size())) {
        haveFileCalib = true;
        applyCalib();
        shownIndex = -1;
    }
}

// Which Kinect streams the current look needs. Reading fewer is faster.
unsigned App::neededStreams() {
    unsigned k = 1u << kDepth;
    if (look.color == kLookCamera || (scanner.on() && scanSetup.color)) {
        k |= 1u << kColor;
    }
    if (look.color == kLookInfrared) {
        k |= 1u << kIR;
    }
    if (look.people || look.color == kLookBodies) {
        k |= 1u << kBody;
    }
    if (extras.needBody() || (following && followingHead) || (mode == Mode::Live && tab == kTabCamera)) {
        k |= 1u << kSkel;
    }
    if (mode == Mode::Live && (following || picking)) {
        k |= 1u << kIR;
    }
    if (lineUpStep) {
        k |= 1u << kSkel;
    }
    if (mode == Mode::Live && live.writer.active()) {
        k = recordedStreams();
    }
    return k;
}

// Which Kinect streams go into an .xef recording, as chosen in the Output tab.
unsigned App::recordedStreams() {
    unsigned k = 1u << kDepth;
    if (recordColor) {
        k |= 1u << kColor;
    }
    if (recordInfrared) {
        k |= 1u << kIR;
    }
    if (recordBodies && !kOnMac) { // the Mac driver has no bodies
        k |= 1u << kBody | 1u << kSkel;
    }
    return k;
}

// Closes the recording or the live Kinect.
void App::closeSource() {
    stopFollowing();
    scanner.clear();
    nextScanFrame = -1;
    motionJob.stop();
    liveMotion.reset();
    gimbalReference = steadyPose = sensorPose = Pose();
    stopXef(true);
    saveCameraPath();
    live.stop();
    closePair();
    room.clear();
    learnStep = kLearnIdle;
    roomFile = false;
    if (calibIsFrom360) {
        calibIsFrom360 = false;
        haveOwnCalib = ownCalib.load(calibPath());
    }
    currentFrame.reset();
    overlay.clear();
    liveFrame.reset();
    nextLiveFrame.reset();
    currentLiveFrame.reset();
    nextFrame.reset();
    nextIndex = -1;
    generatedStep = 0;
    renderer.mix = 0;
    liveShown = nullptr;
    frameCache.stop();
    audio.dropTrack();
    recording.close();
    renderer.dropCloud();
    renderer.clearFrame();
    mode = Mode::None;
    haveFileCalib = fileCalibTried = false;
    applyCalib();
    path.clear();
    shownIndex = -1;
    cameraKeys.clear();
    followCameraPath = false;
    lastBytesRead = 0;
}

// Opens any supported file and picks the right way to load it.
void App::open(const std::string& p) {
    if (p.empty() || busy() || converter.running()) {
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
        if (renderer.loadCloud(p, err, c, r)) {
            mode = Mode::Cloud;
            path = p;
            camera = shownCamera = Camera();
            showMessage("");
        } else {
            showMessage(err, true);
        }
        return;
    }
    if (e == ".xrf") {
        convert(p, false);
        return;
    }
    if (!recording.open(p, err)) {
        showMessage(err, true);
        return;
    }
    frameCache.start(&recording, readThreads);
    mode = Mode::File;
    path = p;
    playhead = rangeStart = 0;
    rangeEnd = -1;
    playing = true;
    showMessage("");
    loadCameraPath();
    audio.loadTrack(soundFileFor(p));
    if (room.load(withEnding(p, ".room"))) {
        room.on = roomFile = true;
    }
    openPair(p);
}

// Starts the live Kinect.
void App::connectKinect() {
    if (busy()) {
        return;
    }
    closeSource();
    live.prefer = sensorChoice;
    live.tilt = 99;
    live.start();
    mode = Mode::Live;
    loadRooms();
    applyCalib();
    showMessage("");
}
