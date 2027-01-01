// Recording and converting .xef files, with the help of the Kinect SDK where it is installed.
#include "app.h"

// Where the Kinect SDK is installed: the chosen folder, or the usual place.
std::string App::sdkDir() {
    std::string d = !sdkFolder.empty() ? sdkFolder : plat::env("KINECTSDK20_DIR");
    while (!d.empty() && (d.back() == '\\' || d.back() == '/')) {
        d.pop_back();
    }
    if (d.empty()) {
        d = plat::env("ProgramFiles") + "\\Microsoft SDKs\\Kinect\\v2.0_1409";
    }
    return d;
}

// Lets Microsoft's KSConvert turn a file into one this app can read.
void App::convert(const std::string& p, bool color) {
    std::string o = p.substr(0, p.size() - 4) + (color ? "_color.xef" : "_processed.xef");
    if (plat::exists(o)) {
        open(o);
        return;
    }
#ifdef KAR_MAC
    return showMessage(
        "Only Microsoft's Windows tools can read this kind of recording. Convert it on a PC first.", true);
#endif
    std::string t = plat::findFile(sdkDir(), "KSConvert.exe", 4);
    if (t.empty()) {
        showMessage(
            "This file needs KSConvert.exe from the Kinect for Windows SDK 2.0, which was not found on "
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
    if (!converter.start(a, plat::configDir() + "/ksconvert.log")) {
        showMessage("KSConvert.exe could not be started.", true);
        return;
    }
    converter.closeStdin();
    convertedFile = o;
    showMessage("");
}

// Opens the converted file once KSConvert is done.
void App::pollConverter() {
    int c;
    if (!converter.running() || !converter.exited(c)) {
        return;
    }
    if (c == 0 && plat::exists(convertedFile)) {
        open(convertedFile);
    } else {
        std::string l = plat::readText(plat::configDir() + "/ksconvert.log");
        showMessage("The Kinect SDK could not convert this file. " + l.substr(0, 400), true);
    }
}

// Starts an .xef recording. XefRecorder.exe records through the Kinect SDK, so Kinect Studio can open the
// file. Without the SDK, the built-in recorder takes over.
void App::startXef() {
    if (mode != Mode::Live || xefOn()) {
        return;
    }
    if (xefFolder.empty()) {
        xefFolder = plat::videosDir();
    }
    xefPath = xefFolder + "/Kinect_" + plat::timestamp() + (recordRaw && !twoKinects ? ".xrf" : ".xef");
    for (auto& c : xefPath) {
        if (c == '/' && xefFolder.find('\\') != std::string::npos) {
            c = '\\';
        }
    }
    xefStarted = plat::now();
    xefSeconds = xefBytes = 0;
    xefMsg.clear();
    showMessage("");
    if (twoKinects) {
        startBuiltInRecorder();
        if (xefOn()) {
            startXefSound();
        }
        return;
    }
    std::string h = plat::exeDir() + "/XefRecorder.exe", st = recordRaw ? "rawir" : "depth";
    if (!recordRaw) {
        if (recordColor) {
            st += ",color";
        }
        if (recordInfrared) {
            st += ",ir";
        }
        if (recordBodies) {
            st += ",body,bodyindex";
        }
    }
    sdkStopping = false;
    std::vector<std::string> a = { h, xefPath, st, sdkFolder.empty() ? "-" : sdkFolder };
#ifndef _WIN32
    a.insert(a.begin(), "mono");
#endif
    plat::writeFile(sdkLog(), "", 0);
    if (!sdkUnavailable && plat::exists(h) && sdkRecorder.start(a, sdkLog())) {
        sdkRecording = true;
        xefMsg = "Starting the Kinect recorder";
    } else {
        startBuiltInRecorder();
    }
    if (xefOn()) {
        startXefSound();
    }
}

// Records .xef without the SDK. Two Kinects are always recorded this way, one file each.
void App::startBuiltInRecorder() {
    if (recordRaw && !twoKinects) {
        showMessage("Raw .xrf recording needs the full Kinect for Windows SDK 2.0 on this PC.", true);
        return;
    }
    live.kinds = recordedStreams();
    if (live.writer.start(xefPath, recordedStreams(), (haveOwnCalib ? ownCalib : Calib::typical()).pack())) {
        xefStarted = plat::now();
    } else {
        showMessage("Could not create the recording in " + xefFolder + ". Choose another folder.", true);
    }
    if (twoKinects && live.writer.active()) {
        secondXefPath = withEnding(xefPath, "_Kinect360.xef");
        secondLive.kinds = recordedStreams();
        if (!haveSecondCalib || !secondLive.latest() ||
            !secondLive.writer.start(secondXefPath, recordedStreams(), secondCalib.pack())) {
            secondXefPath.clear();
            showMessage("The Kinect 360 is not sending pictures, so only the Kinect v2 is recorded.", true);
        }
    }
}

// Stops the recording and saves what belongs to it.
void App::stopXef(bool wait) {
    if (live.writer.active()) {
        int d = live.writer.dropped();
        bool ok = live.writer.stop();
        if (secondLive.writer.active()) {
            d += secondLive.writer.dropped();
            ok &= secondLive.writer.stop();
            pairOffset = live.writer.zero() - secondLive.writer.zero();
            pairShiftMs = 0;
            savePair(withEnding(xefPath, ".pair"));
            pairOffset = 0;
            if (secondRoom.on) {
                secondRoom.save(withEnding(secondXefPath, ".room"));
            }
        }
        if (room.on) {
            room.save(withEnding(xefPath, ".room"));
        }
        finishXefSound(ok);
        lastXef = xefPath;
        if (ok && askForName) {
            filesToName.push_back(xefPath);
            nameBoxIsNew = true;
        }
        if (ok) {
            showMessage(d ? "Recording saved, but the disk was too slow for " + std::to_string(d) + " frames."
                          : "Recording saved.");
        } else {
            showMessage("The disk ran out of space or could not keep the recording.", true);
        }
    }
    if (sdkRecording) {
        sdkRecorder.closeStdin();
        sdkStopping = true;
        if (wait) {
            int c = sdkRecorder.wait();
            sdkRecorderEnded(c);
        }
    }
}

// Called when XefRecorder.exe has closed: checks its log to see how it went.
void App::sdkRecorderEnded(int code) {
    sdkRecording = sdkStopping = false;
    std::string l = plat::readText(sdkLog());
    size_t e = l.find("ERROR ");
    if (l.find("NOSDK") != std::string::npos ||
        (!recordRaw &&
         l.find("STREAMS") == std::string::npos)) { /* SDK tools missing or refusing: record anyway */
        sdkUnavailable = true;
        if (mode == Mode::Live) {
            startBuiltInRecorder();
        }
        return;
    }
    if (code || e != std::string::npos) {
        finishXefSound(false);
        std::string m = e == std::string::npos ? l.substr(0, 300) : l.substr(e + 6, 300);
        showMessage("The Kinect SDK could not record: " + m, true);
        return;
    }
    finishXefSound(true);
    if (room.on) {
        room.save(withEnding(xefPath, ".room"));
    }
    lastXef = xefPath;
    if (askForName) {
        filesToName.push_back(xefPath);
        nameBoxIsNew = true;
    }
    showMessage("Recording saved.");
    if (l.find("CompressedColor") != std::string::npos) {
        showMessage("Recording saved. Color is compressed, so it needs decoding when you open it.");
    }
}

// Called every frame: reads the recorder's progress.
void App::pollXefRecording() {
    if (live.writer.active()) {
        xefSeconds = live.writer.seconds();
        xefBytes = (double)live.writer.bytes() +
            (secondLive.writer.active() ? (double)secondLive.writer.bytes() : 0);
    }
    if (!sdkRecording) {
        return;
    }
    int c;
    if (sdkRecorder.exited(c)) {
        sdkRecorderEnded(c);
        return;
    }
    if (plat::now() < nextLogRead) {
        return;
    }
    nextLogRead = plat::now() + .25;
    std::string l = plat::readText(sdkLog());
    size_t r = l.rfind("REC ");
    if (r != std::string::npos) {
        std::istringstream i(l.substr(r + 4));
        double b = 0;
        i >> xefSeconds >> b;
        xefBytes = b;
    }
    xefMsg = l.find("FLUSH") != std::string::npos || sdkStopping ? "Finishing the file"
        : r == std::string::npos                                 ? "Starting the Kinect recorder"
                                                                 : "";
}
