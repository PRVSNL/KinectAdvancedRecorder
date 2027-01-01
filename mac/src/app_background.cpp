// Background removal: learning the empty room, live or from a recording.
#include "app.h"

// Shows the current frame again, for when a setting changed while playback is paused.
void App::redrawCurrentFrame() {
    shownIndex = secondShownIndex = -1;
    liveShown = secondLiveShown = nullptr;
}

// Starts the countdown, so there is time to step out of the picture first.
void App::startLearningRoom() {
    if (mode != Mode::Live) {
        return;
    }
    learnStep = kLearnCountdown;
    learnTime = plat::now() + 5;
}

// Called every frame: counts down, then adds live frames until the empty room is known.
void App::pollRoomLearning() {
    if (!learnStep || mode != Mode::Live) {
        return;
    }
    if (learnStep == kLearnCountdown) {
        if (plat::now() < learnTime) {
            return;
        }
        learnStep = kLearnLooking;
        learnTime = plat::now();
        room.begin();
        secondRoom.begin();
        learnedFrame = learnedFrame2 = nullptr;
    }
    auto f = live.latest();
    if (f && f.get() != learnedFrame) {
        learnedFrame = f.get();
        room.add(f->data[kDepth]);
    }
    if (twoKinects) {
        auto g = secondLive.latest();
        if (g && g.get() != learnedFrame2) {
            learnedFrame2 = g.get();
            secondRoom.add(g->data[kDepth]);
        }
    }
    if (room.samples() < 45 && plat::now() - learnTime < 4) {
        return;
    }
    learnStep = kLearnIdle;
    if (!room.finish(false)) {
        showMessage("The Kinect sent no pictures, so the room could not be learned.", true);
        return;
    }
    room.on = true;
    room.save(roomPath(0));
    if (twoKinects && secondRoom.finish(false)) {
        secondRoom.on = true;
        secondRoom.save(roomPath(1));
    }
    redrawCurrentFrame();
    showMessage("Learned the empty room. Only new things are shown now.");
}

// Learns the empty room from the opened recording instead of the live Kinect.
void App::learnRoomFromRecording(bool whole) {
    if (mode != Mode::File || recording.count() < 3) {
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
        r.save(withEnding(p, ".room"));
        return true;
    };
    bool ok = go(recording, room, whole ? rangeStart : playhead, playbackEnd(), path);
    if (ok && twoKinects) {
        go(secondRecording, secondRoom, (whole ? rangeStart : playhead) + pairOffset,
           playbackEnd() + pairOffset, pairPath);
    }
    roomFile = true;
    redrawCurrentFrame();
    if (ok) {
        showMessage(whole ? "Worked out the room from the whole clip."
                          : "This moment is now the empty room.");
    } else {
        showMessage("There are too few frames here.", true);
    }
}

// Forgets the learned room and shows everything again.
void App::forgetRoom() {
    if (mode == Mode::File) {
        plat::removeFile(withEnding(path, ".room"));
        if (twoKinects) {
            plat::removeFile(withEnding(pairPath, ".room"));
        }
    } else {
        plat::removeFile(roomPath(0));
        plat::removeFile(roomPath(1));
    }
    room.clear();
    secondRoom.clear();
    redrawCurrentFrame();
}
