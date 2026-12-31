// What happens on every frame: loading, frame generation, gimbal and drawing.
#include "app.h"

// Makes this the current frame.
void App::useFrame(const FramePtr& f) {
    currentFrame = f;
    overlay.setBody(f->data[kSkel] ? (const BodyFrameRec*)f->data[kSkel] : nullptr);
    if (extras.floor && !overlay.hasFloor() || overlay.estimated()) {
        if (f->data[kDepth]) {
            if ((uintptr_t)f->data[kDepth] & 1) {
                std::vector<uint16_t> t(DW * DH);
                memcpy(t.data(), f->data[kDepth], DW * DH * 2);
                overlay.estimateFloor(t.data(), calib());
            } else {
                overlay.estimateFloor((const uint16_t*)f->data[kDepth], calib());
            }
        }
    }
}

// Finds how close the nearest subject is, so the light can fade with distance.
void App::measureNearest(const uint8_t* src, bool jump, float& nz) {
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

// Sends a frame to the graphics card and makes it the one on screen.
void App::showFrame(const FramePtr& f, int i, unsigned k) {
    bool jump = shownIndex < 0 || i < shownIndex || i > shownIndex + 15;
    if (jump) {
        renderer.resetTrail();
    }
    {
        const uint8_t* d = withoutBackground(*f);
        measureNearest(d, jump, renderer.nearZ);
        renderer.upload(*f, d);
    }
    useFrame(f);
    shownIndex = i;
    shownKinds = k;
    nextIndex = -1;
    nextFrame.reset();
}

// How much of the Kinect's own movement to cancel, for the axes that are locked.
Pose App::movementToUndo(const Pose& p) const {
    Pose q = gimbalReference.inverse() * p, r;
    if (lockTilt && lockTurn && lockRoll) {
        r = q;
        r.t = V3();
    } else {
        float y, x, z;
        q.euler(y, x, z);
        r = Pose::fromEuler(lockTurn ? y : 0, lockTilt ? x : 0, lockRoll ? z : 0);
    }
    if (holdPosition) {
        r.t = q.t;
    }
    return r;
}

bool App::updateSteadyPose(bool wait) {
    steadyPose = steadyPoseV2;
    bool r = measureSteadyPose(wait);
    steadyPoseV2 = steadyPose;
    if (twoKinects) {
        Pose m = secondToFirst();
        if (pairFront) {
            steadyPose = m.inverse() * steadyPose;
        }
        secondPose = pairFront ? Pose() : m;
    }
    return r;
}

bool App::measureSteadyPose(bool wait) { // false: the answer for this frame is still being worked out
    if (!gimbal() || mode == Mode::Cloud || scanner.on()) {
        steadyPose = Pose();
        if (gimbalWas) {
            liveMotion.reset();
            gimbalWas = false;
        }
        return true;
    }
    gimbalWas = true;
    if (mode == Mode::File) {
        if (!motionJob.active() && !recording.indexing() && recording.count()) {
            motionJob.start(&recording, calib());
        }
        if (shownIndex < 0) {
            return true;
        }
        double a = recording.timeOf(shownIndex),
               s = a + (renderer.mix > 0 ? renderer.mix * (recording.timeOf(shownIndex + 1) - a) : 0);
        Pose p;
        bool ok = motionJob.at(recording, s, p);
        if (ok) {
            sensorPose = p;
        } else if (wait) {
            return false;
        }
    } else if (mode == Mode::Live) {
        sensorPose = liveMotion.pose();
        gimbalLost = liveMotion.lost();
    }
    steadyPose = movementToUndo(sensorPose);
    return true;
}

// Draws one complete picture at the given size.
void App::render(int w, int h) {
    renderer.pose = scanner.on() ? &scanner.pose() : &steadyPose;
    overlay.pose = renderer.pose;
    overlay.box = nullptr;
    Look keepL = look;
    if (scanner.on()) {
        V3 c = scanner.center();
        scanBox[0] = c.x;
        scanBox[1] = c.y;
        scanBox[2] = c.z;
        scanBox[3] = scanner.size();
        overlay.box = scanBox;
        bool mr = look.mirror;
        int lk = scanLook;
        renderer.under = [this, mr, lk](const float* m, V3 e) {
            scanner.draw(m, e, mr, lk);
        };
        renderer.points_on = scanShowsPoints && scanner.state() != Scanner::Done;
        look.color = kLookSolid;
        look.solid[0] = .25f;
        look.solid[1] = .8f;
        look.solid[2] = 1;
        look.surface = look.crisp = false;
        look.soft = look.trail = look.fringe = look.shade = look.scatter = 0;
        look.points = 1;
        look.sizeMode = kSizePixels;
        look.sizePx = 1.6f;
        look.density = .35f;
        look.people = false;
        look.zmin = .3f;
        look.zmax = 6;
    } else {
        renderer.under = nullptr;
        renderer.points_on = true;
        if (scanSetupOpen && mode != Mode::None && mode != Mode::Cloud) {
            scanBox[0] = scanSetup.side;
            scanBox[1] = scanSetup.height;
            scanBox[2] = scanSetup.distance;
            scanBox[3] = scanSetup.size;
            overlay.box = scanBox;
        }
    }
    const bool two = twoKinects && !scanner.on();
    renderer.pose2 = &secondPose;
    renderer.show1 = !two || pairShow != kShowKinect360;
    renderer.show2 = two && pairShow != kShowKinectV2 && secondIsPresent;
    drawPoints(w, h);
    look = keepL;
}

// Draws the points or the surface.
void App::drawPoints(int w, int h) {
    renderer.fine = overlay.fine = finePoints ? std::min(1.f, 1080.f / kVideoSizes[output.res].h) : 1;
    renderer.draw(w, h, shownCamera, look, antialiasing);
}

// Draws the grid, frustum, skeletons and other guides on top.
void App::drawAccessories(int w, int h) {
    if (!look.flat || mode == Mode::Cloud) {
        overlay.draw(renderer.overlayFbo(), w, h, shownCamera, extras, look.mirror);
        if (twoKinects && extras.frustum && !scanner.on()) {
            Extras f;
            f.frustum = true;
            memcpy(f.frustumC, extras.rayC, 12);
            memcpy(f.rayC, extras.rayC, 12);
            auto* k = overlay.pose;
            auto* bx = overlay.box;
            overlay.pose = &secondPose;
            overlay.box = nullptr;
            overlay.draw(renderer.overlayFbo(), w, h, shownCamera, f, look.mirror);
            overlay.pose = k;
            overlay.box = bx;
        }
    }
}

// Frame generation: loads the next sensor frame, so in-between frames can be made.
void App::blendTowards(const FramePtr& a, const FramePtr& b, int id) {
    renderer.mix = 0;
    if (!a || !b || !b->data[kDepth] || generatedStep <= 0) {
        return;
    }
    if (nextIndex != id) {
        renderer.setNext(*b, withoutBackground(*b));
        nextIndex = id;
        nextFrame = b;
    }
    renderer.mix = (float)generatedStep / frameFactor;
}

void App::blendBodies() {
    static bool was = false;
    if (!extras.needBody() || !currentFrame || !currentFrame->data[kSkel]) {
        return;
    }
    bool on = renderer.mix > 0 && nextFrame && nextFrame->data[kSkel];
    if (!on && !was) {
        return;
    }
    was = on;
    BodyFrameRec p, q;
    memcpy(&p, currentFrame->data[kSkel], sizeof p);
    if (on) {
        memcpy(&q, nextFrame->data[kSkel], sizeof q);
        for (int i = 0; i < 6; i++) {
            if (p.body[i].tracked && q.body[i].tracked && p.body[i].id == q.body[i].id) {
                for (int j = 0; j < 25; j++) {
                    auto& u = p.body[i].pos[j];
                    auto& v = q.body[i].pos[j];
                    u.x += (v.x - u.x) * renderer.mix;
                    u.y += (v.y - u.y) * renderer.mix;
                    u.z += (v.z - u.z) * renderer.mix;
                }
            }
        }
    }
    overlay.setBody(&p);
}

int App::baseFrame(double s, int last) {
    int i = recording.frameAt(s);
    generatedStep = 0;
    if (frameFactor < 2 || i < 0) {
        return i;
    }
    if (i > 0 && recording.timeOf(i) > s + 1e-4) {
        i--;
    }
    if (i >= last) {
        return i;
    }
    double a = recording.timeOf(i), d = recording.timeOf(i + 1) - a;
    if (d <= 0 || d > .25) {
        return recording.frameAt(s);
    }
    generatedStep = std::max(0, (int)std::floor((s - a) / d * frameFactor + .5));
    if (generatedStep >= frameFactor) {
        generatedStep = 0;
        i++;
    }
    return i;
}

// Playback: works out which frame of the recording to show now.
void App::updateFile(double dt) {
    findCalib();
    int n = recording.count();
    if (!n) {
        return;
    }
    double e = playbackEnd();
    if (scanner.state() == Scanner::Scanning &&
        nextScanFrame >= 0) { // a recording is scanned frame by frame, as fast as the PC manages
        if (recording.indexing() && nextScanFrame >= n - 1) {
            return;
        }
        int b = recording.frameAt(e);
        if (nextScanFrame > b) {
            scanner.finish();
            nextScanFrame = -1;
            showMessage("Scanned to the end of the recording. Save the model in Tools.");
            return;
        }
        unsigned k = neededStreams();
        frameCache.aim(nextScanFrame, recording.frameAt(rangeStart), b, false, k, cacheBytes());
        if (auto f = frameCache.get(nextScanFrame)) {
            renderer.mix = 0;
            generatedStep = 0;
            showFrame(f, nextScanFrame, k);
            scanFrame(f);
            playhead = recording.timeOf(nextScanFrame);
            static const int hop = std::max(1, atoi(("0" + plat::env("KC_SCAN_HOP")).c_str()));
            nextScanFrame += hop;
        }
        playing = false;
        return;
    }
    if (playing && !buffering) {
        playhead += dt * speed;
        if (playhead > e) {
            if (looping) {
                playhead = rangeStart;
            } else {
                playhead = e;
                playing = false;
            }
        }
    }
    playhead = std::max(0., std::min(playhead, recording.duration()));
    unsigned k = neededStreams();
    int a = recording.frameAt(rangeStart), b = recording.frameAt(e), i = baseFrame(playhead, b);
    if (i < a || i > b) {
        a = 0;
        b = n - 1;
    }
    frameCache.aim(i, a, b, looping, k, cacheBytes());
    buffering = false;
    if (i != shownIndex || k != shownKinds) {
        if (auto f = frameCache.get(i)) {
            showFrame(f, i, k);
        } else {
            buffering = true;
        }
    }
    if (generatedStep && i == shownIndex) {
        blendTowards(currentFrame, nextIndex == i + 1 ? nextFrame : frameCache.get(i + 1), i + 1);
    } else {
        renderer.mix = 0;
    }
    blendBodies();
    updateSecondFromFile(false);
}

// Shows the newest frame from the live Kinect.
void App::updateLive() {
    pollRoomLearning();
    updateSecondLive();
    live.kinds = neededStreams();
    auto f = live.latest();
    // one frame behind, so there is always a next one to move to
    if (frameFactor > 1) {
        if (f && f != nextLiveFrame) {
            currentLiveFrame = nextLiveFrame ? nextLiveFrame : f;
            nextLiveFrame = f;
            liveAt = plat::now();
            liveCount++;
        }
        f = currentLiveFrame;
    } else {
        nextLiveFrame.reset();
        currentLiveFrame.reset();
        renderer.mix = 0;
    }
    if (f && f.get() != liveShown) {
        const uint8_t* bd = withoutBackground(*f);
        measureNearest(bd, !liveShown, renderer.nearZ);
        liveFrame = f;
        liveShown = f.get();
        renderer.upload(*f, bd);
        useFrame(f);
        followLive(*f, 0);
        if (gimbal() && !scanner.on()) {
            std::vector<uint16_t> d(DW * DH);
            memcpy(d.data(), f->data[kDepth], DW * DH * 2);
            liveMotion.step(d.data());
        }
        scanFrame(f);
    }
    Calib c;
    if (live.takeCalib(c)) {
        ownCalib = c;
        haveOwnCalib = true;
        if (live.is360) {
            calibIsFrom360 = true;
        } else {
            ownCalib.save(calibPath());
        }
        applyCalib();
    }
    if (frameFactor > 1 && liveFrame && nextLiveFrame && nextLiveFrame != liveFrame &&
        std::llabs(nextLiveFrame->time - liveFrame->time) < 2500000) {
        generatedStep = std::min(
            frameFactor - 1,
            (int)std::floor((plat::now() - liveAt) /
                                std::max(.02, std::llabs(nextLiveFrame->time - liveFrame->time) * 1e-7) *
                                frameFactor +
                            .25));
        blendTowards(liveFrame, nextLiveFrame, -2 - (liveCount & 0xFFFFFF));
    } else {
        renderer.mix = 0;
    }
    blendBodies();
}
