// Kinect Advanced Recorder: GPU point-cloud viewer and 1080p/4K recorder for the Kinect.
// This file starts the app, reads the command line and runs the main loop.
#include "app.h"

#ifdef _WIN32
// Laptops with two GPUs: ask for the fast one.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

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
#ifdef KAR_MAC
    const char* f = "/System/Library/Fonts/SFNS.ttf";
    if (!plat::exists(f)) {
        f = "/System/Library/Fonts/Supplemental/Arial.ttf";
    }
#else
    const char* f = "C:\\Windows\\Fonts\\segoeui.ttf";
#endif
    static bool first = true;
    if (first && plat::exists(f)) {
        ImFontConfig quiet;
        quiet.Flags |= ImFontFlags_NoLoadError; // the built-in font is better than not starting
        ImGui::GetIO().Fonts->AddFontFromFileTTF(f, 0, &quiet);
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

// What the command line asked for. It lets the app run without anyone at the mouse, for batch exports and
// tests:
//   KinectAdvancedRecorder --export out.mp4 [--from s] [--to s] [--set key=value] file.xef
struct Automation {
    std::string openFile, exportTo, screenshotTo, recordTo, scanTo, pointsTo;
    double fromSecond = 0, toSecond = -1, screenshotAt = 3, recordSeconds = 0, xefRecordSeconds = 0;
    bool connectLive = false, connectBoth = false, learnRoom = false, lineUp = false;
    V3 followPoint;

    bool quit = false;
    int exitCode = 0;

    bool batch() const { return !exportTo.empty(); }

    int readCommandLine(App& app, const std::vector<std::string>& av);
    void step(App& app, double seconds, int fw, int fh);

private:
    bool started = false, lineUpReported = false;
    int scanStep = 0, xefState = 0, wantFollow = 0; // each counts up as its job moves on
};

// Returns 0, or the exit code when the command line makes no sense.
int Automation::readCommandLine(App& app, const std::vector<std::string>& av) {
    for (size_t i = 1; i < av.size(); i++) {
        auto& a = av[i];
        auto nx = [&] {
            return i + 1 < av.size() ? av[++i] : std::string();
        };
        if (a == "--export") {
            exportTo = nx();
        } else if (a == "--from") {
            fromSecond = atof(nx().c_str());
        } else if (a == "--to") {
            toSecond = atof(nx().c_str());
        } else if (a == "--live") {
            connectLive = true;
        } else if (a == "--image") {
            app.imagePath = nx();
            app.wantImage = true;
        } else if (a == "--scan") {
            scanTo = nx();
        } else if (a == "--points") {
            pointsTo = nx();
        } else if (a == "--learn") {
            learnRoom = true;
        } else if (a == "--pair") {
            connectBoth = true;
        } else if (a == "--match") {
            lineUp = true;
        } else if (a == "--ndi") {
            std::string e;
            if (!app.ndi.start(APP_NAME, e)) {
                fprintf(stderr, "%s\n", e.c_str());
            }
        } else if (a == "--shot") {
            screenshotTo = nx();
            screenshotAt = atof(nx().c_str());
        } else if (a == "--rec") {
            recordTo = nx();
            recordSeconds = atof(nx().c_str());
        } else if (a == "--preset") {
            app.applyBuiltInLook(atoi(nx().c_str()));
        } else if (a == "--mine") {
            std::string n = nx();
            int i = 0;
            while (i < (int)app.presets.size() && app.presets[i].name != n) {
                i++;
            }
            if (i == (int)app.presets.size()) {
                return fatal("No preset called " + n);
            }
            app.applyPreset(i);
            app.selectedLook = 100 + i;
        } else if (a == "--tab") {
            app.tab = atoi(nx().c_str());
            app.limitSettings();
        } else if (a == "--follow") {
            sscanf(nx().c_str(), "%f,%f,%f", &followPoint.x, &followPoint.y, &followPoint.z);
            wantFollow = 1;
        } else if (a == "--xefrec") {
            xefRecordSeconds = atof(nx().c_str());
            app.xefFolder = nx();
        } else if (a == "--set") {
            std::string k = nx();
            size_t e = k.find('=');
            if (e == std::string::npos || !app.setSetting(k.substr(0, e), k.substr(e + 1))) {
                return fatal("Unknown setting: " + k);
            }
        } else {
            openFile = a;
        }
    }
    return 0;
}

// Called once per frame, after everything is drawn.
void Automation::step(App& app, double seconds, int fw, int fh) {
    if (!screenshotTo.empty() && seconds > screenshotAt) {
        std::vector<uint8_t> b(fw * fh * 3), o;
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, fw, fh, GL_RGB, GL_UNSIGNED_BYTE, b.data());
        std::string h = "P6 " + std::to_string(fw) + " " + std::to_string(fh) + " 255\n";
        o.assign(h.begin(), h.end());
        for (int y = fh; y--;) {
            o.insert(o.end(), b.begin() + y * fw * 3, b.begin() + (y + 1) * fw * 3);
        }
        plat::writeFile(screenshotTo, o.data(), o.size());
        fprintf(stderr, "status: %s | %s | sensor %.1f fps | ndi %lld frames, %d viewers\n",
                app.live.status().c_str(), app.message.c_str(), app.sensorRate(), app.ndi.sent(),
                app.ndi.viewers());
        quit = true;
    }
    if (wantFollow == 1 && app.shownIndex >= 0 && !app.recording.indexing()) {
        app.startFollowing(followPoint, false);
        wantFollow = 2;
    }
    if (batch() && wantFollow) {
        app.playing = false;
    }
    if (batch() && wantFollow && !(wantFollow == 2 && app.trackJob.finished())) {
    } else if (learnRoom && app.shownIndex >= 0 && !app.recording.indexing()) {
        learnRoom = false;
        app.learnRoomFromRecording(true);
    }
    if (batch() && !started && !learnRoom && app.encoders.ready() &&
        !(app.mode == Mode::File && app.recording.indexing())) {
        started = true;
        app.rangeStart = fromSecond;
        app.rangeEnd = toSecond;
        app.beginExport(exportTo);
        if (!app.recorder.active()) {
            exitCode = fatal("Export failed: " + app.message);
            quit = true;
        }
    } else if (batch() && started && !app.busy()) {
        fprintf(stderr, "%s\n", app.message.c_str());
        exitCode = app.messageIsError;
        quit = true;
    }
    if (!scanTo.empty()) {
        if (scanStep == 0 && app.recording.count() && !app.recording.indexing() && app.shownIndex >= 0) {
            app.startScan();
            scanStep = 1;
        } else if (scanStep == 1 && app.scanner.state() == Scanner::Done) {
            fprintf(stderr, "scanned %d frames, final fit %.2f\n", app.scanner.frames(), app.scanner.fit());
            app.scanner.save(scanTo, app.scanMainPieceOnly, app.scanSmoothing);
            scanStep = 2;
        } else if (scanStep == 2 && !app.scanner.saving() && app.message.rfind("Scanned", 0) != 0) {
            fprintf(stderr, "%s\n", app.message.c_str());
            exitCode = app.messageIsError;
            if (screenshotTo.empty()) {
                quit = true;
            }
            scanStep = 3;
        }
    }
    if (recordSeconds > 0 && !started && app.encoders.ready() &&
        (app.recording.count() || app.live.latest())) {
        started = true;
        app.nextVideo = recordTo;
        app.toggleRecording();
        app.nextVideo.clear();
        if (app.recorder.active()) {
        } else {
            fprintf(stderr, "%s\n", app.message.c_str());
            quit = true;
        }
    } else if (recordSeconds > 0 && started) {
        if (!app.busy()) {
            fprintf(stderr, "%s late=%d\n", app.message.c_str(), app.recordingIsLate);
            quit = true;
        } else if (app.recorder.active() && plat::now() - app.recordingStarted > recordSeconds) {
            app.recorder.requestFinish();
        }
    }
    if (xefRecordSeconds > 0) {
        if (!xefState && app.live.latest()) {
            app.startXef();
            xefState = 1;
        } else if (xefState == 1 && app.xefSeconds > xefRecordSeconds) {
            app.stopXef();
            xefState = 2;
        } else if (xefState && !app.xefOn()) {
            fprintf(stderr, "xef: %s | %s\n", app.message.c_str(), app.lastXef.c_str());
            quit = true;
        }
    }
    if (lineUp && app.haveSecondCalib && app.secondLive.latest() && app.live.latest()) {
        lineUp = false;
        app.lineUpStep = kLineUpCountdown;
        app.lineUpTime = plat::now();
    }
    if (app.lineUpStep == kLineUpIdle && !app.lineUpMessage.empty()) {
        if (!lineUpReported) {
            lineUpReported = true;
            fprintf(stderr, "%s\npose %.2f %.2f %.2f %.3f %.3f %.3f\n", app.lineUpMessage.c_str(),
                    app.pairTurn, app.pairTilt, app.pairRoll, app.pairX, app.pairY, app.pairZ);
        }
    }
    if (!pointsTo.empty() && app.shownIndex >= 0 && !app.recording.indexing() &&
        !(app.twoKinects && app.secondRecording.indexing())) {
        if (!started) {
            started = true;
            app.rangeStart = fromSecond;
            app.rangeEnd = toSecond;
            app.startCloudExport(pointsTo);
            if (!app.exportingClouds) {
                exitCode = fatal("Export failed: " + app.message);
                quit = true;
            }
        } else if (!app.busy()) {
            fprintf(stderr, "%s\n", app.message.c_str());
            exitCode = app.messageIsError;
            quit = true;
        }
    }
}

// Draws the frame for everyone who wants one: the video, NDI, a saved image, the second display, the preview.
static void drawPictures(App& app, bool visible, int previewW, int previewH) {
    auto& r = kVideoSizes[app.output.res];
    bool on = app.recorder.active() && !app.recorder.finalizing();
    app.updateSteadyPose();
    if (app.mode == Mode::File && app.following && app.gimbal()) {
        app.moveCameraToFollow(0, false);
    }
    const bool send = app.ndi.on() && app.mode != Mode::None;
    // The preview, the video and NDI are drawn separately, each at its own size, so none of them is a
    // shrunken (and darker) copy of another.
    auto drawAt = [&](int set, int w, int h, auto use) {
        app.renderer.useSet(set);
        app.render(w, h);
        if (!app.accessoriesInVideo) {
            use();
        }
        if (app.accessoriesInVideo) {
            app.drawAccessories(w, h);
            use();
        }
    };
    if (on) {
        app.renderer.alpha = app.recorder.kind() && app.transparentVideo;
        drawAt(1, r.w, r.h, [&] { app.recordStep(); });
        app.renderer.alpha = false;
    }
    if (send && app.ndi.due(plat::now())) {
        const int L[] = { 540, 720, 1080, 0 };
        int lim = L[app.ndiHeight], sm = std::min(r.w, r.h);
        float q = lim && sm > lim ? (float)lim / sm : 1;
        int nw = (int)std::lround(r.w * q) & ~1, nh = (int)std::lround(r.h * q) & ~1;
        drawAt(2, nw, nh, [&] {
            app.ndi.frame(app.renderer.texture(), nw, nh, 0,
                          app.ndiHeight ? app.output.fps : std::min(30, app.output.fps), plat::now());
        });
    }
    if (app.wantImage) {
        app.saveImage();
    }
    app.drawSecond();
    app.renderer.useSet(0);
    if (visible && !app.viewIsElsewhere()) {
        int rw = app.fullSizePreview ? r.w : std::max(16, previewW),
            rh = app.fullSizePreview ? r.h : std::max(16, previewH);
        app.render(rw, rh);
        app.drawAccessories(rw, rh);
    }
}

int main(int argc, char** argv) {
    // KinectAdvancedRecorder --repair old.xef new.xef
    if (argc == 4 && std::string(argv[1]) == "--repair") {
        const std::string problem = repairXef(argv[2], argv[3]);
        fprintf(stderr, "%s\n", problem.empty() ? "Repaired." : problem.c_str());
        return problem.empty() ? 0 : 1;
    }
    auto args = plat::args(argc, argv);
    App app;
    A = &app;
    app.loadSettings();
    app.loadViews();
    Automation job;
    if (int failed = job.readCommandLine(app, args)) {
        return failed;
    }
    // Settings can come from an old version or the command line, so they are checked before use.
    app.limitSettings();
    app.shownCamera = app.camera;
    bool batch = job.batch();
    glfwSetErrorCallback([](int, const char* e) { fprintf(stderr, "glfw: %s\n", e); });
    if (!glfwInit()) {
        return fatal("Could not start the window system.");
    }
    glContextHints();
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, 1);
    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE); // fullscreen stays when another display is clicked
    glfwWindowHint(GLFW_DEPTH_BITS, 0);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);
    GLFWwindow* w = app.window = glfwCreateWindow(1500, 880, APP_NAME " " APP_VERSION, 0, 0);
    if (!w) {
        return fatal(
            kOnMac ? "The window could not be opened. This app needs macOS 12 or newer."
                   : "This app needs a graphics card and driver with OpenGL 4.5. Update the GPU driver from "
                     "NVIDIA, AMD or Intel.");
    }
    glfwMakeContextCurrent(w);
    glfwSwapInterval(1);
    if (const char* m = G.load([](const char* n) { return (void*)glfwGetProcAddress(n); })) {
        return fatal(std::string("The graphics driver is missing ") + m + ". Please update it.");
    }
    if (const char* e = app.renderer.init()) {
        return fatal(std::string("Shader error: ") + e);
    }
    if (const char* e = app.overlay.init()) {
        return fatal(std::string("Shader error: ") + e);
    }
    app.audio.init();
    if (const char* e = app.scanner.init()) {
        return fatal(std::string("Shader error: ") + e);
    }
    app.gpuReady = true;
    app.typicalCalib = Calib::typical();
    app.haveOwnCalib = app.ownCalib.load(app.calibPath());
    app.applyCalib();
    app.encoders.probe();
    if (app.displayOpen && !batch) {
        app.openSecond();
    }
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    float screenScale = 1, unusedY;
    glfwGetWindowContentScale(w, &screenScale, &unusedY);
#ifdef KAR_MAC
    screenScale = 1; // macOS measures windows in points already, and sharpens the text by itself
#endif
    style(screenScale);
    float shownUiScale = 100;
    if (const char* e = getenv("KC_THEME")) {
        app.setTheme(atoi(e));
    }
#ifdef KAR_MAC
    plat::whileWaiting = [] {
        glfwPollEvents();
    };
#endif
    glfwSetDropCallback(w, [](GLFWwindow*, int n, const char** p) {
#ifdef KAR_MAC
        if (plat::dialogOpen) {
            return;
        }
#endif
        if (n) {
            A->open(p[0]);
        }
    });
    ImGui_ImplGlfw_InitForOpenGL(w, true);
    ImGui_ImplOpenGL3_Init(kOnMac ? "#version 410" : "#version 450");
    if (job.connectBoth) {
        app.connectBothKinects();
    } else if (job.connectLive) {
        app.connectKinect();
    } else {
        app.open(job.openFile);
    }
    if (batch || !job.screenshotTo.empty()) {
        fprintf(stderr, "%s\n%s\n", (const char*)glGetString(GL_RENDERER), app.message.c_str());
    }
    double last = plat::now(), startTime = last;
    while (!job.quit) {
        glfwPollEvents();
        double now = plat::now();
        // After a hiccup the camera should ease on, not jump, so one step is never longer than 0.1 s.
        float dt = (float)std::min(.1, now - last);
        last = now;
        if (glfwWindowShouldClose(w)) {
            if (app.recorder.active()) {
                app.exporting = false;
                app.recorder.finish();
            }
            break;
        }
        if (now - app.lastSpeedCheck > .5) {
            uint64_t b = app.recording.bytesRead;
            app.diskSpeed = b >= app.lastBytesRead
                ? (float)((b - app.lastBytesRead) / 1e6 / (now - app.lastSpeedCheck))
                : 0;
            app.lastBytesRead = b;
            app.lastSpeedCheck = now;
        }
        int pixelsW, pixelsH;
        glfwGetFramebufferSize(w, &pixelsW, &pixelsH);
        bool visible = pixelsW > 0 && pixelsH > 0;
        if (shownUiScale != app.uiScale && !ImGui::IsMouseDown(0)) {
            style(screenScale * (shownUiScale = app.uiScale) /
                  100); // on release, or the slider would run away from the mouse
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        // Layout. ImGui counts in points; pixelsPerPoint converts to real pixels on scaled displays.
        auto& io = ImGui::GetIO();
        float W = io.DisplaySize.x, H = io.DisplaySize.y, fontSize = ImGui::GetFontSize();
        const float kGap = 3;
        bool bars = app.showInterface;
        float topH = bars ? fontSize * 2.3f : 0, statusH = bars ? fontSize * 1.55f : 0,
              panelW = bars && app.showPanel ? std::min(fontSize * app.panelWidth, W * .6f) : 0,
              timelineH = bars && app.showTimeline && app.mode == Mode::File
            ? std::min(fontSize * app.timelineHeight, H * .4f)
            : 0;
        float edge = bars ? kGap : 0, areaX = 0, areaY = topH + edge,
              areaW = std::max(16.f, W - panelW - (panelW ? kGap : 0)),
              areaH = std::max(16.f, H - areaY - statusH - edge - (timelineH ? timelineH + kGap : 0));
        auto& r = kVideoSizes[app.output.res];
        float aspect = (float)r.w / r.h, pictureW = std::min(areaW, areaH * aspect),
              pictureH = pictureW / aspect;
        float pixelsPerPoint = W > 0 ? pixelsW / W : 1;
        pictureW = std::floor(pictureW * pixelsPerPoint) / pixelsPerPoint;
        pictureH = std::floor(pictureH * pixelsPerPoint) / pixelsPerPoint;
        ImVec2 corner{ std::floor((areaX + (areaW - pictureW) / 2) * pixelsPerPoint) / pixelsPerPoint,
                       std::floor((areaY + (areaH - pictureH) / 2) * pixelsPerPoint) /
                           pixelsPerPoint }; // whole pixels, or every dot is blurred
        app.viewportX = corner.x;
        app.viewportY = corner.y;
        app.viewportW = pictureW;
        app.viewportH = pictureH;
        bool hover = !io.WantCaptureMouse && io.MousePos.x >= areaX && io.MousePos.x < areaX + areaW &&
            io.MousePos.y >= areaY && io.MousePos.y < areaY + areaH;
        app.paint();
        app.handleInput(hover, pictureH, dt);
        app.secondInput();
        if (app.exportingClouds) {
            app.cloudExportStep();
        } else if (app.exporting && !app.recorder.finalizing()) {
            app.exportStep();
        } else if (!app.exporting) {
            if (app.mode == Mode::File) {
                app.updateFile(dt);
            }
            if (app.mode == Mode::Live) {
                app.updateLive();
            }
            app.easeCamera(dt);
            app.renderer.dt = dt;
            drawPictures(app, visible, (int)std::lround(pictureW * pixelsPerPoint),
                         (int)std::lround(pictureH * pixelsPerPoint));
        }
        if (app.exporting && app.ndi.on() && app.renderer.texture()) {
            const int L[] = { 540, 720, 1080, 0 };
            app.ndi.frame(app.renderer.texture(), app.renderer.w(), app.renderer.h(), L[app.ndiHeight],
                          app.output.fps, plat::now());
        }
        {
            std::string m;
            bool ok;
            if (app.scanner.takeResult(m, ok)) {
                app.showMessage(m, !ok);
                if (ok) {
                    app.savedFile = m.substr(6, m.rfind(" (") - 6);
                }
            }
        }
        // Above 60 fps the screen must not set the pace, or a 120 fps video would only get 60 pictures.
        {
            static int si = 1;
            bool fast = app.frameFactor > 1 && !app.exporting && (app.recorder.active() || app.ndi.on()) &&
                app.output.fps > 60;
            if (si != !fast) {
                si = !fast;
                glfwSwapInterval(si);
            }
        }
        app.recorder.poll();
        app.finishRecorderIfDone();
        app.pollSound();
        app.pollConverter();
        app.pollXefRecording();
        auto* bg = ImGui::GetBackgroundDrawList();
        bg->AddRectFilled({ 0, 0 }, { W, H }, App::grey(8));
        bg->AddRectFilled({ areaX, areaY }, { areaX + areaW, areaY + areaH }, App::grey(12),
                          bars ? 6.f : 0.f);
        if (app.viewIsElsewhere() && !app.exporting) {
            const char* m = "The view is on the other display. You can still steer it from here.";
            ImVec2 z = ImGui::CalcTextSize(m);
            bg->AddText({ areaX + (areaW - z.x) / 2, areaY + areaH / 2 }, App::grey(150), m);
        } else if (app.renderer.texture()) {
            bg->AddImage(
                (ImTextureID)(intptr_t)app.renderer.small((int)std::lround(pictureW * pixelsPerPoint)),
                corner, { corner.x + pictureW, corner.y + pictureH }, { 0, 1 }, { 1, 0 });
        }
        if (app.recorder.active()) {
            bg->AddRect(corner, { corner.x + pictureW, corner.y + pictureH }, IM_COL32(225, 70, 70, 255),
                        0.0f, 2.0f);
        }
        app.drawFollowMarks(bg);
        if (app.mode == Mode::None) {
            const char* s = "Drop a .xef recording here, or choose Live Kinect";
            ImVec2 z = ImGui::CalcTextSize(s);
            bg->AddText({ areaX + (areaW - z.x) / 2, areaY + areaH / 2 }, App::grey(170), s);
        }
        if (!panelW) {
            app.scanSetupOpen = false;
        }
        if (bars) {
            app.topbar(W, topH);
            app.statusbar(W, H - statusH, statusH);
        }
        if (panelW) {
            app.settingsSidebar(W - panelW, areaY, panelW, H - areaY - statusH - edge);
        }
        if (timelineH) {
            app.timeline(0, areaY + areaH + kGap, areaW, timelineH);
        }
        {
            float e = std::max(8.f, fontSize * .55f);
            if (panelW) {
                app.resizeEdge("##ex", W - panelW - kGap / 2 - e / 2, areaY, e, H - areaY - statusH, true,
                               &app.panelWidth, fontSize);
            }
            if (timelineH) {
                app.resizeEdge("##ey", 0, areaY + areaH + kGap / 2 - e / 2, areaW - e / 2, e, false,
                               &app.timelineHeight, fontSize);
            }
        }
        app.showInterfaceButton(W);
        app.popOutButton(areaX, areaY, areaW);
        app.nameBox(W, H);
        app.viewMenu();
        ImGui::Render();
        glViewport(0, 0, pixelsW, pixelsH);
        glClearColor(.05f, .05f, .05f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        job.step(app, now - startTime, pixelsW, pixelsH);
        if (visible) {
            glfwSwapBuffers(w);
        } else if (!app.exporting) {
            plat::sleepMs(4);
        }
    }
    if (app.moveThread.joinable()) {
        app.moveThread.join();
    }
    if (!batch) {
        app.saveSettings();
    }
    app.ndi.stop();
    app.closeSource();
    {
        bool d = app.displayOpen;
        app.closeSecond();
        app.displayOpen = d;
    }
    if (!app.soundJobVideo.empty()) {
        app.soundJob.wait();
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwTerminate();
    return job.exitCode;
}
