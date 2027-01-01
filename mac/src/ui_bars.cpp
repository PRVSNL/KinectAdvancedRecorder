// Top bar, status bar, timeline, right-click menu and the name box.
#include "app.h"

// The thin edge you drag to resize the settings panel or the timeline.
void App::resizeEdge(const char* id, float x, float y, float w, float h, bool across, float* v, float unit) {
    using namespace ImGui;
    SetNextWindowPos({ x, y });
    SetNextWindowSize({ w, h });
    PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
    PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1, 1 });
    SetNextWindowBgAlpha(0);
    Begin(id, 0, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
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
        limitSettings();
    }
    if (IsItemHovered() && IsMouseDoubleClicked(0)) {
        *v = across ? 23 : 5.6f;
    }
    End();
    PopStyleVar(2);
}

// The list of video sizes.
void App::videoSizeMenu() {
    using namespace ImGui;
    for (int i : kVideoSizeOrder) {
        if (MenuItem(kVideoSizes[i].n, 0, i == output.res)) {
            output.res = i;
        }
    }
}

// The right-click menu in the view.
void App::viewMenu() {
    using namespace ImGui;
    PushStyleVar(ImGuiStyleVar_WindowPadding, { 10, 9 });
    PushStyleVar(ImGuiStyleVar_ItemSpacing, { 12, 8 });
    if (openViewMenu) {
        openViewMenu = false;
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
                    stopFollowing();
                    setView(a.y, a.p);
                }
            }
            ImGui::EndMenu();
        }
        if (BeginMenu("Camera position", d3)) {
            if (MenuItem("Look at this spot", 0, false, menuIsOnPoint)) {
                stopFollowing();
                followCameraPath = false;
                camera.target = toDisplayed(menuPoint);
            }
            if (MenuItem("Go close to this spot", 0, false, menuIsOnPoint)) {
                stopFollowing();
                followCameraPath = false;
                camera.target = toDisplayed(menuPoint);
                camera.dist = .7f;
            }
            if (MenuItem("At the sensor")) {
                stopFollowing();
                setView(0, 0);
            }
            Separator();
            int del = -1;
            for (int i = 0; i < (int)savedViews.size(); i++) {
                char b[32];
                snprintf(b, 32, "Saved view %d", i + 1);
                if (BeginMenu(b)) {
                    if (MenuItem("Go there")) {
                        flyTo(savedViews[i]);
                    }
                    if (MenuItem("Replace with current")) {
                        savedViews[i] = camera;
                        storeViews();
                    }
                    if (MenuItem("Delete")) {
                        del = i;
                    }
                    ImGui::EndMenu();
                }
            }
            if (del >= 0) {
                savedViews.erase(savedViews.begin() + del);
                storeViews();
            }
            if (MenuItem("Save this view", 0, false, savedViews.size() < 20)) {
                savedViews.push_back(camera);
                storeViews();
            }
            ImGui::EndMenu();
        }
        if (following) {
            if (MenuItem("Stop following", KEY_MOD "+double-click")) {
                stopFollowing();
            }
        } else if (MenuItem("Follow this spot", 0, false, menuIsOnPoint && d3)) {
            startFollowing(menuPoint, false);
        }
        MenuItem("Lock view", "L", &lockView);
        Separator();
        if (BeginMenu("Look", mode != Mode::Cloud)) {
            static const char* PN[] = { "Raw",     "Infrared", "IR solid",   "Color",  "White",
                                        "Rainbow", "Shaded",   "Body index", "Default" };
            for (int i = 0; i < 9; i++) {
                if (MenuItem(PN[i], 0, selectedLook == i)) {
                    applyBuiltInLook(i);
                    selectedLook = i;
                }
            }
            if (!presets.empty()) {
                Separator();
            }
            for (int i = 0; i < (int)presets.size(); i++) {
                PushID(i);
                if (MenuItem(presets[i].name.c_str(), 0, selectedLook == 100 + i)) {
                    applyPreset(i);
                    selectedLook = 100 + i;
                }
                PopID();
            }
            ImGui::EndMenu();
        }
        if (BeginMenu("Accessories")) {
            MenuItem("Frustum", 0, &extras.frustum);
            MenuItem("Floor plane", 0, &extras.floor);
            MenuItem("Orientation cube", 0, &extras.cube);
            MenuItem("Bodies", 0, &extras.bodies);
            Separator();
            MenuItem("Show in recording", 0, &accessoriesInVideo);
            ImGui::EndMenu();
        }
        if (BeginMenu("Antialiasing", !busy())) {
            int now = look.crisp && !look.surface ? 1 : antialiasing;
            for (int n : { 1, 2, 4, 8 }) {
                char b[8];
                snprintf(b, 8, "%d x", n);
                if (MenuItem(n == 1 ? "Off" : b, 0, now == n)) {
                    setAntialiasing(n);
                }
            }
            ImGui::EndMenu();
        }
        if (BeginMenu("Frame generation", !busy())) {
            for (int g = 1; g <= 5; g++) {
                char b[8];
                snprintf(b, 8, "%dx", g);
                if (MenuItem(g == 1 ? "Off" : b, 0, frameFactor == g)) {
                    setFrameFactor(g);
                }
            }
            ImGui::EndMenu();
        }
        if (BeginMenu("Resolution", !busy())) {
            videoSizeMenu();
            ImGui::EndMenu();
        }
        if (BeginMenu("Duplicate to")) {
            if (MenuItem("Separate window", 0, secondWindow && !displayMode && displayIndex < 0)) {
                displayMode = kCloneView;
                displayIndex = -1;
                openSecond();
            }
            auto s = screens();
            for (int i = 0; i < (int)s.size(); i++) {
                if (MenuItem(s[i].label.c_str(), 0, secondWindow && !displayMode && displayIndex == i)) {
                    displayMode = kCloneView;
                    displayIndex = i;
                    displayName = s[i].name;
                    openSecond();
                }
            }
            if (secondWindow && !displayMode) {
                Separator();
                if (MenuItem("Stop duplicating")) {
                    closeSecond();
                }
            }
            ImGui::EndMenu();
        }
        if (viewIsElsewhere()) {
            if (MenuItem("Put viewport back")) {
                closeSecond();
            }
        } else if (MenuItem("Pop out viewport")) {
            popOutView();
        }
        Separator();
        if (MenuItem("Fullscreen view", 0, full && !showInterface)) {
            bool on = !(full && !showInterface);
            if (full != on) {
                fullscreen();
            }
            showInterface = !on;
        }
        if (MenuItem("Hide interface", "Tab", !showInterface)) {
            showInterface = !showInterface;
        }
        if (MenuItem("Save image", KEY_PHOTO, false, mode != Mode::None && !exporting)) {
            wantImage = true;
        }
        if (MenuItem(recorder.active() ? "Stop recording" : "Record video", KEY_VIDEO, false,
                     mode != Mode::None && !exporting && !recorder.finalizing())) {
            toggleRecording();
        }
        EndPopup();
    }
    PopStyleVar(2);
}

// Open, live, video size and the record buttons.
void App::topbar(float W, float h) {
    using namespace ImGui;
    SetNextWindowPos({ 0, 0 });
    SetNextWindowSize({ W, h });
    PushStyleVar(ImGuiStyleVar_WindowPadding, { 8, (h - GetFrameHeight()) / 2 });
    PushStyleColor(ImGuiCol_WindowBg, App::grey(13));
    Begin("##top", 0,
          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    BeginDisabled(busy() || converter.running());
    if (Button("Open")) {
        open(plat::openDialog(nativeWindow()));
    }
    tooltip(kOnMac ? "An .xef Kinect recording, or a .ply / .obj point cloud"
                   : ".xef or raw .xrf from Kinect Studio, or a .ply / .obj point cloud");
    SameLine(0, 4);
    if (Button(mode == Mode::Live ? "Disconnect" : "Live Kinect")) {
        if (mode == Mode::Live) {
            closeSource();
        } else {
            connectKinect();
        }
    }
    EndDisabled();
    SameLine(0, 14);
    AlignTextToFramePadding();
    if (converter.running()) {
        TextUnformatted("Converting with the Kinect SDK...");
    } else if (mode == Mode::Live) {
        TextDisabled("%s", live.latest() ? "Live" : live.status().c_str());
    } else if (mode != Mode::None) {
        TextDisabled("%s", path.substr(path.find_last_of("\\/") + 1).c_str());
        if (mode == Mode::File && recording.indexing()) {
            SameLine();
            TextDisabled("scanning %.0f%%", recording.progress() * 100);
        }
        if (recording.compressedColor() && !kOnMac) {
            SameLine();
            if (Button("Decode color")) {
                convert(path, true);
            }
        }
    }
    float b = GetFrameHeight(), rw = GetFontSize() * 9.5f, xw = rw + 6, cw = GetFrameHeight() * 1.35f,
          qw = GetFontSize() * 5, ww = CalcTextSize(kVideoSizeShort[output.res]).x + GetFontSize() * 2;
    SameLine(W - rw - xw - 2 * b - 40 - qw - ww - cw);
    {
        bool q = finePoints && fullSizePreview &&
            (kVideoSizes[output.res].w == 3840 || kVideoSizes[output.res].h == 3840);
        BeginDisabled(busy());
        if (accentButton("Fine 4K", { qw, 0 }, q)) {
            if (q) {
                output.res = sizeBeforeFine4K;
                finePoints = fullSizePreview = false;
            } else {
                if (kVideoSizes[output.res].w != 3840 && kVideoSizes[output.res].h != 3840) {
                    sizeBeforeFine4K = output.res;
                }
                output.res = kVideoSizes[output.res].h > kVideoSizes[output.res].w ? 4 : 1;
                finePoints = fullSizePreview = true;
            }
        }
        EndDisabled();
        tooltip("Renders the frame in 4K with smaller points that spread apart, so you can add more without "
                "clumping. The preview shows the 4K frame shrunk to fit.");
        SameLine(0, 2);
        BeginDisabled(busy());
        if (Button("##res", { ww, 0 })) {
            OpenPopup("##resmenu");
        }
        EndDisabled();
        tooltip("Video size");
        ImVec2 a = GetItemRectMin(), z = GetItemRectMax();
        auto* d = GetWindowDrawList();
        float F = GetFontSize(), ax = z.x - F * .75f, ay = (a.y + z.y) / 2;
        d->AddText({ a.x + F * .45f, a.y + GetStyle().FramePadding.y }, grey(busy() ? 120 : 230),
                   kVideoSizeShort[output.res]);
        ImVec2 v[3] = { { ax - F * .2f, ay - F * .1f },
                        { ax, ay + F * .12f },
                        { ax + F * .2f, ay - F * .1f } };
        d->AddPolyline(v, 3, grey(170), 0, 1.6f);
        SetNextWindowPos({ a.x, z.y + 4 });
        PushStyleVar(ImGuiStyleVar_WindowPadding, { 10, 9 });
        PushStyleVar(ImGuiStyleVar_ItemSpacing, { 12, 8 });
        if (BeginPopup("##resmenu")) {
            videoSizeMenu();
            Separator();
            MenuItem("Finer points", 0, &finePoints);
            MenuItem("Full-size preview", 0, &fullSizePreview);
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
                snprintf(s, 64, "   %d:%02d  %.1f GB###xr", (int)xefSeconds / 60, (int)xefSeconds % 60,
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
        tooltip("Saves the Kinect's own data, so you can film it later from any angle (" KEY_XEF ")");
        if (!lv && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            SetTooltip("Click Live Kinect first. Then this saves the Kinect's own data as .xef.");
        }
        SameLine(0, 6);
    }
    char s[64];
    bool on = recorder.active() && !exporting;
    if (recorder.active() && recorder.finalizing()) {
        snprintf(s, 64, "   Finishing###rv");
    } else if (exporting) {
        snprintf(s, 64, "   Stop  %d%%###rv", (int)(100 * exportedFrames / std::max(1ll, framesToExport)));
    } else if (on) {
        double z = (double)recorder.frames() / recorder.fps();
        snprintf(s, 64, "   Stop  %d:%04.1f###rv", (int)z / 60, fmod(z, 60));
    } else {
        snprintf(s, 64, "   Record video###rv");
    }
    BeginDisabled(mode == Mode::None || (recorder.active() && recorder.finalizing()));
    if (Button(s, { rw, 0 })) {
        if (exporting) {
            recorder.requestFinish();
        } else {
            toggleRecording();
        }
    }
    dot(recorder.active());
    EndDisabled();
    tooltip("Records what you see, including your camera moves (" KEY_VIDEO ")");
    SameLine(0, 6);
    BeginDisabled(mode == Mode::None || exporting);
    if (Button("##snap", { cw, 0 })) {
        wantImage = quickSnapshot = true;
    }
    EndDisabled();
    tooltip("Takes a picture of the view, without the interface (" KEY_PHOTO
            "). Accessories are left out unless Show "
            "in recording is on.");
    {
        ImVec2 a = GetItemRectMin(), z = GetItemRectMax(), m{ (a.x + z.x) / 2, (a.y + z.y) / 2 + 1 };
        float u = (z.y - a.y) * .1f;
        auto* d = GetWindowDrawList();
        ImU32 k = grey(mode == Mode::None || exporting ? 120 : plat::now() - snapshotTime < .25 ? 90 : 230);
        d->AddRectFilled({ m.x - 3.4f * u, m.y - 2 * u }, { m.x + 3.4f * u, m.y + 2.6f * u }, k, u * .8f);
        d->AddRectFilled({ m.x - 1.4f * u, m.y - 3 * u }, { m.x + 1.4f * u, m.y - 1.5f * u }, k, u * .5f);
        d->AddCircleFilled({ m.x, m.y + .3f * u }, 1.65f * u, grey(42));
        d->AddCircleFilled({ m.x, m.y + .3f * u }, .85f * u, k);
    }
    SameLine(0, 10);
    if (ArrowButton("##tt", showTimeline ? ImGuiDir_Down : ImGuiDir_Up)) {
        showTimeline = !showTimeline;
    }
    tooltip("Timeline (T)");
    SameLine(0, 4);
    if (ArrowButton("##pp", showPanel ? ImGuiDir_Right : ImGuiDir_Left)) {
        showPanel = !showPanel;
    }
    tooltip("Settings panel (N)");
    End();
    PopStyleColor();
    PopStyleVar();
}

// Hints, messages and speed along the bottom.
void App::statusbar(float W, float y, float h) {
    using namespace ImGui;
    SetNextWindowPos({ 0, y });
    SetNextWindowSize({ W, h });
    PushStyleVar(ImGuiStyleVar_WindowPadding, { 10, (h - GetFontSize()) / 2 });
    PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1, 1 });
    PushStyleColor(ImGuiCol_WindowBg, App::grey(13));
    Begin("##st", 0,
          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    std::string nt = mode == Mode::File ? recording.note() : "",
                m = !message.empty() ? message
        : !xefMsg.empty() && xefOn() ? xefMsg
        : recordingIsLate && recorder.active()
        ? "Some frames were repeated to keep up. Export renders every frame."
        : live.writer.dropped()
        ? "The disk is too slow and frames were lost. Turn off Color or use a faster drive."
        : nt;
    for (auto& c : m) {
        if (c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    if (!m.empty()) {
        PushStyleColor(ImGuiCol_Text,
                       messageIsError && !message.empty() ? IM_COL32(255, 150, 130, 255) : grey(225));
        TextUnformatted(m.c_str());
        PopStyleColor();
        if (IsItemHovered()) {
            SetTooltip("%s", m.c_str());
        }
        if (!savedFile.empty() && !messageIsError) {
            SameLine();
            PushStyleVar(ImGuiStyleVar_FramePadding, { 4, 0 });
            if (SmallButton("Show in folder")) {
                plat::reveal(savedFile);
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
        if (frameFactor > 1) {
            snprintf(g, 24, " (%.0f)", sf * frameFactor);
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

// Playback controls and the timeline.
void App::timeline(float x, float y, float w, float h) {
    using namespace ImGui;
    SetNextWindowPos({ x, y });
    SetNextWindowSize({ w, h });
    PushStyleVar(ImGuiStyleVar_WindowPadding, { 8, 5 });
    Begin("##time", 0,
          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    BeginDisabled(exporting);
    double d = std::max(recording.duration(), 1e-3);
    float b = GetFrameHeight(), F = GetFontSize();
    auto step = [&](int s) {
        playing = false;
        int i = std::max(0, std::min(recording.count() - 1, recording.frameAt(playhead) + s));
        playhead = recording.timeOf(i);
    };
    checkboxRow("Loop", &looping, false);
    SameLine();
    PushID("speed");
    sliderBox(&speed, .1f, 4, "%.2f x", true, F * 5);
    PopID();
    tooltip("Speed. Click to type a number.");
    if (std::fabs(speed - 1) > .001f) {
        SameLine(0, 4);
        if (Button("1x")) {
            speed = 1;
        }
        tooltip("Back to normal speed");
    }
    SameLine(std::max(F * 14, w / 2 - b * 3));
    auto ic = [&](const char* id, int k, const char* tt) {
        bool c = Button(id, { b * 1.2f, b });
        tooltip(tt);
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
        playhead = rangeStart;
    }
    SameLine(0, 2);
    if (ic("##b", 1, "Previous frame")) {
        step(-1);
    }
    SameLine(0, 2);
    if (ic("##c", playing ? 3 : 2, "Play or pause (Space)")) {
        playing = !playing;
    }
    SameLine(0, 2);
    if (ic("##d", 2, "Next frame")) {
        step(1);
    }
    SameLine(0, 2);
    if (ic("##e", 4, "Jump to the end")) {
        playhead = playbackEnd();
        playing = false;
    }
    char l[80];
    float R = F * 15;
    SameLine(w - R - 8);
    if (Button("Start")) {
        setRangeStart();
    }
    tooltip("Start here (I). Playback and export use this range.");
    SameLine(0, 4);
    if (Button("End")) {
        setRangeEnd();
    }
    tooltip("End here (O)");
    SameLine(0, 4);
    if (Button("All")) {
        rangeStart = 0;
        rangeEnd = -1;
    }
    tooltip("Use the whole recording");
    SameLine();
    snprintf(l, 80, "%d:%05.2f", (int)playhead / 60, fmod(playhead, 60));
    AlignTextToFramePadding();
    TextUnformatted(l);
    ImVec2 p = GetCursorScreenPos();
    float W = GetContentRegionAvail().x, H = std::max(14.f, GetContentRegionAvail().y);
    InvisibleButton("##tl", { W, H });
    if (IsItemActive()) {
        playhead = std::max(0., std::min(1., (double)(GetIO().MousePos.x - p.x) / W)) * d;
    }
    auto X = [&](double s) {
        return p.x + (float)(s / d) * W;
    };
    auto* dl = GetWindowDrawList();
    float my = p.y + F * 1.15f + (H - F * 1.15f) * .5f;
    dl->AddRectFilled({ p.x, my - 2 }, { p.x + W, my + 2 }, grey(38), 2);
    dl->AddRectFilled({ X(rangeStart), my - 2 }, { X(playbackEnd()), my + 2 }, grey(92), 2);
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
    int i0 = recording.frameAt(playhead), rdy = frameCache.readyAhead();
    if (rdy > 0) {
        dl->AddRectFilled({ X(playhead), my - 2 }, { X(recording.timeOf(i0 + rdy - 1)), my + 2 }, grey(135),
                          2);
    }
    if (following && trackJob.active()) {
        for (float q = 0; q < W; q += 3) {
            if (trackJob.sureAt(recording.frameAt(q / W * d))) {
                dl->AddRectFilled({ p.x + q, my + 5 }, { p.x + q + 3, my + 7 }, accentColor(.9f));
            }
        }
    }
    for (auto& k : cameraKeys) {
        dl->AddNgonFilled({ X(k.t), my }, F * .32f, IM_COL32(240, 200, 90, 255), 4);
    }
    dl->AddCircleFilled({ X(playhead), my }, F * .42f, accentColor());
    EndDisabled();
    End();
    PopStyleVar();
}

void App::showInterfaceButton(float W) {
    using namespace ImGui;
    if (showInterface) {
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
    PushStyleVar(ImGuiStyleVar_Alpha, GetIO().MousePos.x > W - 160 && GetIO().MousePos.y < 160 ? 1.f : .3f);
    if (ArrowButton("##b", ImGuiDir_Left)) {
        showInterface = true;
    }
    tooltip("Show the interface (Tab)");
    PopStyleVar();
    End();
    PopStyleVar(2);
}

void App::nameBox(float W, float H) {
    using namespace ImGui;
    if (moving) {
        if (!moveDone) {
            return;
        }
        moveThread.join();
        moving = false;
        if (moveWorked) {
            if (lastXef == moveFrom) {
                lastXef = moveTo;
            } else {
                savedFile = moveTo;
            }
            showMessage("Saved " + moveTo);
        } else {
            showMessage("Could not move the file. It is still at " + moveFrom, true);
        }
    }
    if (filesToName.empty() || busy()) {
        return;
    }
    if (secondWindow) {
    }
    float w = GetFontSize() * 26;
    SetNextWindowPos({ W / 2, H / 2 }, 0, { .5f, .5f });
    SetNextWindowSize({ w, 0 });
    PushStyleVar(ImGuiStyleVar_WindowRounding, 8);
    PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    Begin("##name", 0, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
    std::string f = filesToName.front();
    std::string e = f.substr(f.find_last_of('.'));
    TextUnformatted(e == ".png" || e == ".jpg"                      ? "Picture saved"
                        : e == ".mp4" || e == ".mov" || e == ".mkv" ? "Video recorded"
                                                                    : "Kinect recording finished");
    Spacing();
    PushID("nm");
    labelRow("Name");
    if (nameBoxIsNew) {
        SetKeyboardFocusHere();
        std::string n = f.substr(f.find_last_of("\\/") + 1);
        n = n.substr(0, n.size() - e.size());
        snprintf(newName, sizeof newName, "%s", n.c_str());
        newFolder = f.substr(0, f.find_last_of("\\/"));
        nameBoxIsNew = false;
    }
    bool go = InputText("##v", newName, sizeof newName,
                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    PopID();
    folderRow("Folder", newFolder, nullptr);
    Spacing();
    float b = (GetContentRegionAvail().x - GetStyle().ItemSpacing.x) / 2;
    if (Button("Keep as it is", { b, 0 }) || IsKeyPressed(ImGuiKey_Escape, false)) {
        filesToName.erase(filesToName.begin());
        nameBoxIsNew = true;
    }
    SameLine();
    go |= accentButton("Save", { b, 0 });
    if (go && !filesToName.empty()) {
        std::string n = newName;
        for (auto& c : n) {
            if (strchr("<>:\"/\\|?*", c) || (unsigned char)c < 32) {
                c = '_';
            }
        }
        while (!n.empty() && (n.back() == ' ' || n.back() == '.')) {
            n.pop_back();
        }
        if (!n.empty() && !newFolder.empty()) {
            char sep = newFolder.find('\\') != std::string::npos ? '\\' : '/';
            while (newFolder.size() > 3 && (newFolder.back() == '\\' || newFolder.back() == '/')) {
                newFolder.pop_back();
            }
            std::string to = newFolder + (newFolder.back() == sep ? "" : std::string(1, sep)) + n + e;
            for (int k = 2; to != f && plat::exists(to) && k < 1000; k++) {
                to = newFolder + sep + n + " " + std::to_string(k) + e;
            }
            (e != ".xef" && e != ".xrf" ? videoFolder : xefFolder) = newFolder;
            plat::writeFile(plat::configDir() +
                                (e != ".xef" && e != ".xrf" ? "/videodir.txt" : "/recdir.txt"),
                            newFolder.data(), newFolder.size());
            if (to != f) {
                moving = true;
                moveDone = false;
                moveFrom = f;
                moveTo = to;
                showMessage("Moving the file...");
                moveThread = std::thread([this] {
                    moveWorked = plat::moveFile(moveFrom, moveTo);
                    if (moveWorked && moveFrom.size() > 4 && moveFrom[moveFrom.size() - 4] == '.' &&
                        moveFrom[moveFrom.size() - 3] == 'x') {
                        for (const char* x :
                             { ".wav", ".room", ".pair", "_Kinect360.xef", "_Kinect360.room" }) {
                            if (plat::exists(withEnding(moveFrom, x))) {
                                plat::moveFile(withEnding(moveFrom, x), withEnding(moveTo, x));
                            }
                        }
                    }
                    moveDone = true;
                });
            } else {
                showMessage("Saved " + f);
            }
            filesToName.erase(filesToName.begin());
            nameBoxIsNew = true;
        }
    }
    End();
    PopStyleVar(2);
}
