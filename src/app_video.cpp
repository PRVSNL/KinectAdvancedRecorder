// Recording and exporting: video, pictures and point clouds.
#include "app.h"

// Makes a file name from the date and time.
std::string App::nextVideoName() {
    if (!nextVideo.empty()) {
        return nextVideo;
    }
    if (videoFolder.empty()) {
        videoFolder = plat::videosDir();
    }
    char c = videoFolder.find('\\') != std::string::npos ? '\\' : '/';
    return videoFolder + c + "Kinect_" + plat::timestamp() + videoEnding(videoType);
}

// Starts the video encoder with the chosen size, type and quality.
bool App::startRecorder(const std::string& path_) {
    std::string p = path_, x = p.size() > 4 ? p.substr(p.size() - 4) : "";
    for (auto& c : x) {
        c = (char)tolower(c);
    }
    const int kind = x == ".png" ? 2 : x == ".mov" && videoType == kProRes ? 1 : 0;
    if (!encoders.ready()) {
        showMessage("Still checking which video encoders work. Try again in a moment.", true);
        return false;
    }
    if (!kind && encoders.list.empty()) {
        showMessage("No working video encoder. Keep ffmpeg.exe in the same folder as " APP_EXE ".", true);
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
            showMessage("Could not create the folder " + d, true);
            return false;
        }
        p = d + (d.find('\\') != std::string::npos ? "\\" : "/") + n + ".png";
    }
    std::string err;
    auto& r = kVideoSizes[output.res];
    if (!encoders.list.empty()) {
        output.enc = std::max(0, std::min(output.enc, (int)encoders.list.size() - 1));
    }
    Encoder e0{};
    const Encoder& en = kind ? e0 : encoders.list[output.enc];
    if (!recorder.start(encoders.ffmpeg, en, p, r.w, r.h, output.fps,
                        kEncoderQuality[output.quality] + (en.hevc ? 2 : 0), err, kind, transparentVideo)) {
        showMessage(err, true);
        return false;
    }
    savedFile.clear();
    showMessage("");
    return true;
}

// The Record video button: starts recording, or stops it.
void App::toggleRecording() {
    if (recorder.active()) {
        if (!exporting) {
            recorder.requestFinish();
        }
        return;
    }
    if (mode == Mode::None) {
        return;
    }
    if (startRecorder(nextVideoName())) {
        recordingStarted = plat::now();
        framesSent = 0;
        recordingIsLate = false;
        std::string e;
        soundIsFromFile = ownSound();
        if (soundIsFromFile || (recordSound && (audio.mic() || audio.openMic(chosenMic, e)))) {
            videoSound = audio.begin(soundFileFor(recorder.path()), soundIsFromFile, e);
        }
        if (!plat::env("KC_TIMES").empty()) {
            fprintf(
                stderr, "video starts at %.4f\n",
                std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() -
                    (plat::now() - recordingStarted));
        }
        if (!e.empty()) {
            showMessage(e + " The video has no sound.", true);
        }
    }
}

// Renders the chosen range of a recording to a file, frame by frame.
void App::beginExport(const std::string& p) {
    if (p.empty() || mode != Mode::File || recording.count() < 1) {
        return;
    }
    if (recording.indexing() || (twoKinects && secondRecording.indexing())) {
        showMessage("The recording is still being scanned. Try again when the scan is done.", true);
        return;
    }
    if (following && !trackJob.finished()) {
        showMessage("Follow is still tracking through the clip. Try again when it is done.", true);
        return;
    }
    if (!startRecorder(p)) {
        return;
    }
    exporting = true;
    exportedFrames = 0;
    framesToExport = (long long)std::floor((playbackEnd() - rangeStart) / speed * output.fps + 1e-3) + 1;
    glfwSwapInterval(0);
}

// Called every frame: finishes up once the encoder has written the last picture.
void App::finishRecorderIfDone() {
    pollSoundJob();
    if (recorder.active() && recorder.failed() && !recorder.finalizing()) {
        recorder.requestFinish();
    }
    if (recorder.active() && recorder.done()) {
        bool cancelled = exporting && exportedFrames < framesToExport, wasExport = exporting;
        exporting = false;
        glfwSwapInterval(1);
        long long n = recorder.frames();
        int fps = recorder.fps();
        std::string p = recorder.path();
        bool good = recorder.finish();
        const bool pics = recorder.kind() == kPngFiles;
        double secs = (double)n / fps;
        if (good) {
            double a = 0, len = 0;
            std::string wav = soundFileFor(p);
            bool sound = false;
            double late = 0, st = 0;
            bool own_ = true;
            if (videoSound) {
                sound = Audio::end(videoSound, a, len);
                late = a - recordingStarted + (soundIsFromFile ? 0 : soundDelayMs * .001);
                if (!sound) {
                    removeFile(wav);
                }
            } else if (wasExport && ownSound() && std::fabs(speed - 1) < .01f) {
                wav = soundFileFor(path);
                st = rangeStart;
                late = soundDelayMs * .001 - st;
                own_ = false;
                sound = plat::exists(wav);
            }
            char b[64];
            snprintf(b, 64, "%.1f s", secs);
            soundJobMessage =
                std::string(cancelled ? "Stopped early, saved " : "Saved ") + b + " of video with sound.";
            if (pics) {
                soundJobMessage = std::string(cancelled ? "Stopped early, saved " : "Saved ") +
                    std::to_string(n) + " pictures, with the sound beside them.";
            }
            soundJobAsksName = !wasExport && askForName && !pics;
            if (sound) {
                if (addSound(p, wav, late, secs, own_)) {
                    showMessage("Adding the sound...");
                    return;
                }
                soundJobVideo.clear();
                showMessage("The sound could not be added.", true);
            }
        } else if (videoSound) {
            double a, len;
            std::string wav = soundFileFor(p);
            Audio::end(videoSound, a, len);
            removeFile(wav);
        }
        if (good && pics) {
            char b[16];
            snprintf(b, 16, "_%05d.png", 1);
            savedFile = withEnding(p, b);
            showMessage(std::string(cancelled ? "Stopped early, saved " : "Saved ") + std::to_string(n) +
                        (transparentVideo ? " see-through pictures." : " pictures."));
        } else if (good) {
            if (!wasExport && askForName) {
                filesToName.push_back(p);
                nameBoxIsNew = true;
            }
            char b[64];
            snprintf(b, 64, "%.1f s", (double)n / fps);
            savedFile = p;
            showMessage(std::string(cancelled ? "Stopped early, saved " : "Saved ") + b + " of video.");
        } else {
            showMessage("The video could not be written. " + recorder.log(), true);
        }
    }
}

// Loads the frame for one moment of the export. Returns false while it is still loading.
bool App::seekForExport(double at, bool first) {
    unsigned k = neededStreams();
    int b = recording.frameAt(playbackEnd());
    playhead = at;
    int i = baseFrame(playhead, b);
    frameCache.aim(i, 0, b, false, k, cacheBytes());
    if (i != shownIndex || k != shownKinds) {
        FramePtr f = frameCache.wait(i, 2);
        if (!f) {
            f = recording.load(i, k);
        }
        if (f) {
            showFrame(f, i, k);
        }
    }
    if (generatedStep) {
        FramePtr f = nextIndex == i + 1 ? nextFrame : frameCache.wait(i + 1, 2);
        if (!f) {
            f = recording.load(i + 1, k);
        }
        blendTowards(currentFrame, f, i + 1);
    } else {
        renderer.mix = 0;
    }
    blendBodies();
    updateSecondFromFile(true);
    if (!updateSteadyPose(true)) {
        plat::sleepMs(3);
        return false;
    }
    shownCamera = followCameraPath && cameraKeys.size() > 1 ? cameraOnPath(playhead) : camera;
    if (following) {
        moveCameraToFollow(0, true);
    }
    renderer.dt = 1.f / output.fps;
    if (first) {
        renderer.resetTrail();
        if (currentFrame) {
            measureNearest(withoutBackground(*currentFrame), true, renderer.nearZ);
        }
    }
    return true;
}

// Renders the next frame of the export.
void App::exportStep() {
    renderer.useSet(1);
    double stopAt = plat::now() + .03;
    auto& r = kVideoSizes[output.res];
    renderer.alpha = recorder.kind() && transparentVideo;
    while (exportedFrames < framesToExport && plat::now() < stopAt && !recorder.failed()) {
        if (!seekForExport(rangeStart + (double)exportedFrames / output.fps * speed, !exportedFrames)) {
            break;
        }
        render(r.w, r.h);
        if (accessoriesInVideo) {
            drawAccessories(r.w, r.h);
        }
        if (!recorder.submit(renderer.texture(), 1, true)) {
            break;
        }
        exportedFrames++;
    }
    renderer.alpha = false;
    if (exportedFrames >= framesToExport) {
        recorder.requestFinish();
    }
}

void App::startCloudExport(const std::string& parent) {
    if (parent.empty() || mode != Mode::File || busy() || recording.count() < 1) {
        return;
    }
    if (recording.indexing() || (twoKinects && secondRecording.indexing())) {
        showMessage("The recording is still being scanned. Try again when the scan is done.", true);
        return;
    }
    if (following && !trackJob.finished()) {
        showMessage("Follow is still tracking through the clip. Try again when it is done.", true);
        return;
    }
    char c = parent.find('\\') != std::string::npos ? '\\' : '/';
    std::string n = "Points_" + plat::timestamp();
    cloudFolder = parent + (parent.back() == '\\' || parent.back() == '/' ? "" : std::string(1, c)) + n;
    std::string e;
    cloudsToWrite = (long long)std::floor((playbackEnd() - rangeStart) / speed * output.fps + 1e-3) + 1;
    if (!cloudWriter.start(cloudFolder, "points", output.fps, (int)cloudsToWrite, cloudAxis, e)) {
        showMessage(e, true);
        return;
    }
    writtenClouds = 0;
    exportingClouds = true;
    showMessage("");
    savedFile.clear();
}

// Writes the next point cloud of the export.
void App::cloudExportStep() {
    double stopAt = plat::now() + .03;
    while (writtenClouds < cloudsToWrite && plat::now() < stopAt && !cloudWriter.failed()) {
        if (!seekForExport(rangeStart + (double)writtenClouds / output.fps * speed, !writtenClouds)) {
            return;
        }
        renderer.pose = &steadyPose;
        renderer.under = nullptr;
        renderer.points_on = true;
        renderer.pose2 = &secondPose;
        renderer.show1 = !twoKinects || pairShow != kShowKinect360;
        renderer.show2 = twoKinects && pairShow != kShowKinectV2 && secondIsPresent;
        renderer.fine = 1;
        std::vector<Renderer::CloudPoint> v;
        renderer.capture(shownCamera, look, v);
        cloudWriter.add(std::move(v));
        writtenClouds++;
    }
    if (writtenClouds >= cloudsToWrite || cloudWriter.failed()) {
        finishCloudExport();
    }
}

// Finishes the point clouds and writes the Blender script beside them.
void App::finishCloudExport() {
    long long n = writtenClouds;
    bool all = writtenClouds >= cloudsToWrite, ok = cloudWriter.finish((int)n);
    exportingClouds = false;
    if (!ok) {
        showMessage("The point clouds could not be written. Is the disk full?", true);
        return;
    }
    savedFile = cloudWriter.script();
    showMessage(std::string(all ? "Saved " : "Stopped early, saved ") + std::to_string(n) +
                " point clouds, with a script that loads them into Blender.");
}

// Sends the pictures for this moment to the video encoder while recording.
void App::recordStep() {
    long long due = (long long)((plat::now() - recordingStarted) * recorder.fps()) + 1 - framesSent;
    if (due <= 0) {
        return;
    }
    if (recorder.submit(renderer.texture(), (int)due, false)) {
        framesSent += due;
        if (due > 2 && framesSent > 10) {
            recordingIsLate = true;
        }
    }
}

// Saves a picture as PNG, with transparency when it has four channels.
bool App::writePng(const std::string& path, const std::vector<uint8_t>& rgb, int w, int h, int ch) {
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

void App::saveImage() {
    if (mode == Mode::File && shownIndex < 0) {
        return;
    }
    wantImage = false;
    if (mode == Mode::None) {
        return;
    }
    auto& r = kVideoSizes[output.res];
    const int ch = transparentImage ? 4 : 3;
    renderer.alpha = transparentImage;
    renderer.useSet(1);
    render(r.w, r.h);
    if (accessoriesInVideo) {
        drawAccessories(r.w, r.h);
    }
    renderer.alpha = false;
    std::vector<uint8_t> a((size_t)r.w * r.h * ch), b(a.size());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    G.GetTextureImage(renderer.texture(), 0, ch == 4 ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, (GLsizei)a.size(),
                      a.data());
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    renderer.useSet(0);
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
    std::string base = videoFolder +
        (videoFolder.empty() || videoFolder.back() == '/' || videoFolder.back() == '\\' ? "" : "/") +
        "Kinect_" + plat::timestamp(),
                png = base + ".png";
    bool given = !imagePath.empty();
    if (given) {
        png = imagePath;
    }
    bool ok = writePng(png, b, r.w, r.h, ch);
    std::string done = png;
    if (ok && imageAsJpg && !given && !transparentImage) {
        std::string jpg = base + ".jpg";
        plat::Process p;
        if (p.start(
                { encoders.ffmpeg, "-y", "-v", "error", "-i", png, "-q:v", "2", "-pix_fmt", "yuvj444p", jpg },
                plat::configDir() + "/image.log") &&
            p.wait() == 0 && plat::exists(jpg)) {
            std::remove(png.c_str());
            done = jpg;
        } else {
            showMessage("The JPG could not be made, so the picture was kept as PNG.", true);
        }
    }
    if (!ok) {
        showMessage("The picture could not be saved in " + videoFolder, true);
        return;
    }
    savedFile = done;
    if (!messageIsError || message.rfind("The JPG", 0) != 0) {
        showMessage("Saved " + done);
    }
    snapshotTime = plat::now();
    if (askForName && !given && !quickSnapshot) {
        filesToName.push_back(done);
        nameBoxIsNew = true;
    }
    quickSnapshot = false;
}
