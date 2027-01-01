// Two Kinects at once: connecting, lining up, recording and playing back.
#include "app.h"

// Moves points from the second Kinect into the space of the first.
Pose App::secondToFirst() const {
    Pose p = Pose::fromEuler(pairTurn * .0174533f, pairTilt * .0174533f, pairRoll * .0174533f);
    p.t = { pairX, pairY, pairZ };
    return p;
}

// Stores where the second Kinect stands.
void App::setSecondPose(const Pose& p) {
    float y, x, z;
    p.euler(y, x, z);
    pairTurn = y * 57.29578f;
    pairTilt = x * 57.29578f;
    pairRoll = z * 57.29578f;
    pairX = p.t.x;
    pairY = p.t.y;
    pairZ = p.t.z;
    pairChanged = true;
}

// Puts the second Kinect where the chosen setup says, before lining up.
void App::placeSecondKinect() {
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
    pairChanged = true;
}

// Starts both Kinects together.
void App::connectBothKinects() {
    if (busy()) {
        return;
    }
    closeSource();
    live.prefer = 1;
    live.tilt = 99;
    live.start();
    secondLive.prefer = 2;
    secondLive.tilt = 99;
    secondLive.start();
    mode = Mode::Live;
    twoKinects = true;
    secondIsPresent = true;
    pairOffset = 0;
    loadRooms();
    applyCalib();
    showMessage("");
}

void App::loadRooms() {
    room.load(roomPath(0));
    if (twoKinects) {
        secondRoom.load(roomPath(1));
    }
}

// Goes back to one Kinect.
void App::closePair() {
    if (secondLive.writer.active()) {
        secondLive.writer.stop();
    }
    secondLive.stop();
    if (twoKinects && mode == Mode::File && pairChanged) {
        savePair(withEnding(path, ".pair"));
    }
    secondCache.stop();
    secondRecording.close();
    secondFrame.reset();
    renderer.clear2();
    twoKinects = pairChanged = haveSecondCalib = false;
    secondShownIndex = -1;
    secondLiveShown = nullptr;
    lineUpStep = kLineUpIdle;
    lineUpMessage.clear();
    steadyPoseV2 = secondPose = Pose();
    secondRoom.clear();
    pairPath.clear();
}

// Saves where the two Kinects stood, next to the recording.
void App::savePair(const std::string& p) {
    std::ostringstream o;
    o << "KinectPair 1\noffset " << pairOffset + pairShiftMs * .001 << "\nfront " << pairFront << "\npose "
      << pairTurn << ' ' << pairTilt << ' ' << pairRoll << ' ' << pairX << ' ' << pairY << ' ' << pairZ
      << '\n';
    std::string t = o.str();
    plat::writeFile(p, t.data(), t.size());
}

void App::openPair(const std::string& p) {
    std::string f = withEnding(p, ".pair"), q = withEnding(p, "_Kinect360.xef"), e, w;
    if (!plat::exists(f) || !plat::exists(q)) {
        return;
    }
    if (!secondRecording.open(q, e)) {
        showMessage("The Kinect 360's half of this recording could not be opened: " + e, true);
        return;
    }
    std::istringstream i(plat::readText(f));
    pairShiftMs = 0;
    pairOffset = 0;
    while (i >> w) {
        if (w == "offset") {
            i >> pairOffset;
        } else if (w == "front") {
            i >> pairFront;
        } else if (w == "pose") {
            i >> pairTurn >> pairTilt >> pairRoll >> pairX >> pairY >> pairZ;
        }
    }
    pairPath = q;
    secondCache.start(&secondRecording, std::max(2, readThreads / 2));
    twoKinects = true;
    pairChanged = false;
    if (secondRoom.load(withEnding(q, ".room"))) {
        secondRoom.on = room.on;
    }
}

// Sends a frame of the second Kinect to the graphics card.
void App::showSecondFrame(const FramePtr& f, bool jump) {
    secondRoom.margin = room.margin;
    secondRoom.clean = room.clean;
    const uint8_t* d = secondRoom.apply(f->data[kDepth], true);
    if (removeSpecks) {
        d = secondSpecks.apply(d, speckSize, true);
    }
    measureNearest(d, jump, renderer.nearZ2);
    renderer.upload2(*f, d);
    secondFrame = f;
}

// Shows the frame of the second recording that belongs to the current time.
void App::updateSecondFromFile(bool wait) {
    if (!twoKinects || mode != Mode::File) {
        return;
    }
    if (!haveSecondCalib) {
        auto c = secondRecording.calibration();
        if (!c.empty() && secondCalib.fromXef(c.data(), c.size())) {
            renderer.setCalib2(secondCalib);
            haveSecondCalib = true;
        } else if (secondRecording.indexing()) {
            return;
        } else {
            secondCalib = typicalCalib;
            renderer.setCalib2(secondCalib);
            haveSecondCalib = true;
        }
    }
    int n = secondRecording.count();
    if (!n) {
        return;
    }
    double at = playhead + pairOffset + pairShiftMs * .001;
    secondIsPresent = at > -.05 && at < secondRecording.duration() + .05;
    int i = secondRecording.frameAt(std::max(0., at));
    unsigned k = neededStreams() & ~(1u << kSkel);
    secondCache.aim(i, 0, n - 1, false, k, cacheBytes() / 2);
    if (i == secondShownIndex && k == secondShownKinds) {
        return;
    }
    FramePtr f = secondCache.get(i);
    if (!f && wait) {
        f = secondCache.wait(i, 2);
        if (!f) {
            f = secondRecording.load(i, k);
        }
    }
    if (f) {
        showSecondFrame(f, secondShownIndex < 0);
        secondShownIndex = i;
        secondShownKinds = k;
    }
}

// Shows the newest frame of the second Kinect, and runs the line-up countdown.
void App::updateSecondLive() {
    if (!twoKinects || mode != Mode::Live) {
        return;
    }
    secondLive.kinds = neededStreams();
    Calib c;
    if (secondLive.takeCalib(c)) {
        secondCalib = c;
        renderer.setCalib2(c);
        haveSecondCalib = true;
    }
    auto f = secondLive.latest();
    if (f && haveSecondCalib && f.get() != secondLiveShown) {
        showSecondFrame(f, !secondLiveShown);
        secondLiveShown = f.get();
        if (lineUpStep == kLineUpWatching) {
            lineUpWithBody(*f);
        }
    }
    if (lineUpStep == kLineUpCountdown && plat::now() > lineUpTime) {
        lineUpStep = kLineUpWatching;
        lineUpTime = plat::now();
        bodyMatch.clear();
    }
}

void App::lineUpWithBody(const Frame& b) {
    FramePtr h = live.latest();
    if (h && h->data[kSkel] && b.data[kSkel] && std::fabs(h->at - b.at) < .06) {
        BodyFrameRec p, q;
        memcpy(&p, h->data[kSkel], sizeof p);
        memcpy(&q, b.data[kSkel], sizeof q);
        bodyMatch.add(p, q);
    }
    double el = plat::now() - lineUpTime;
    static const double most = std::max(20., atof(("0" + plat::env("KC_MATCH")).c_str()));
    if (bodyMatch.count() < 150 && el < most) {
        return;
    }
    lineUpStep = kLineUpIdle;
    Pose r;
    float e = 0;
    bool opp = false;
    char m[200];
    if (bodyMatch.count() < 40 || !bodyMatch.solve(r, e, opp)) {
        lineUpMessage =
            "Not enough was seen. Both Kinects must see the whole body of one person, and nobody else.";
        return;
    }
    if (e > .14f) {
        snprintf(m, 200,
                 "The two views do not agree (%.0f cm apart). Stand facing one of the Kinects and try again.",
                 e * 100);
        lineUpMessage = m;
        return;
    }
    setSecondPose(r);
    float y, x, z;
    r.euler(y, x, z);
    snprintf(m, 200, "Lined up to about %.0f cm. The Kinects are %.1f m apart and turned %.0f degrees.%s",
             e * 100, std::sqrt(dot(r.t, r.t)), std::fabs(y) * 57.3f, opp ? " They see opposite sides." : "");
    lineUpMessage = m;
}
