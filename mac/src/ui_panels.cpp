// The settings panel on the right, tab by tab.
#include "app.h"

// Colors, saved looks and presets.
void App::lookTab() {
    using namespace ImGui;
    bool cloud = mode == Mode::Cloud;
    bool ready = mode == Mode::File && !recording.indexing();
    float fh = GetFrameHeight();
    float gap = GetStyle().ItemSpacing.x;
    float full = GetContentRegionAvail().x;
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
            if (accentButton(PN[i], { c3, 0 }, selectedLook == i)) {
                applyBuiltInLook(i);
                selectedLook = i;
            }
            tooltip(PT[i]);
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
        tooltip("The flat picture from the sensor. Scroll to zoom, drag to move. It records too.");
        if (look.color == kLookBodies && ready && !recording.has(kBody)) {
            TextWrapped("This recording has no body index stream.");
        }
        if (look.color == kLookInfrared && ready && !recording.has(kIR)) {
            TextWrapped("This recording has no infrared stream, so grey depth is shown.");
        }
    }
    if (section("My presets")) {
        for (int i = 0; i < (int)presets.size(); i++) {
            PushID(1000 + i);
            float xw = presetToDelete == i ? CalcTextSize("Delete?").x + GetFontSize() : fh;
            if (accentButton(presets[i].name.c_str(), { GetContentRegionAvail().x - xw - gap, 0 },
                             selectedLook == 100 + i)) {
                applyPreset(i);
                selectedLook = 100 + i;
                presetToDelete = -1;
                snprintf(presetName, sizeof presetName, "%s", presets[i].name.c_str());
                presetIncludesCamera = presets[i].body.find("cam.") != std::string::npos;
            }
            SameLine();
            bool gone = false;
            if (Button(presetToDelete == i ? "Delete?##d" : "x##d", { xw, 0 })) {
                if (presetToDelete == i) {
                    presets.erase(presets.begin() + i);
                    storePresets();
                    presetToDelete = selectedLook = -1;
                    gone = true;
                } else {
                    presetToDelete = i;
                }
            }
            PopID();
            if (gone) {
                break;
            }
        }
        bool same = false;
        for (auto& m : presets) {
            same |= m.name == presetName;
        }
        float sw = CalcTextSize("Update").x + GetFontSize() * 1.3f;
        SetNextItemWidth(GetContentRegionAvail().x - sw - gap);
        bool go = InputTextWithHint("##name", "Name this look", presetName, sizeof presetName,
                                    ImGuiInputTextFlags_EnterReturnsTrue);
        SameLine();
        BeginDisabled(!presetName[0]);
        go |= Button(same ? "Update###savelook" : "Save###savelook", { sw, 0 });
        EndDisabled();
        tooltip("Saves all look, color, crop and accessory settings under this name.");
        if (go && presetName[0]) {
            int k = savePreset(presetName, presetIncludesCamera);
            if (k >= 0) {
                selectedLook = 100 + k;
            }
            presetToDelete = -1;
        }
        if (presetName[0]) {
            checkboxRow("Include camera angle", &presetIncludesCamera, false);
            tooltip("The preset also moves the camera back to where it is now.");
        }
    }
    if (canUndo && Button("Undo look change", { -1, 0 })) {
        std::swap(look, lookForUndo);
        std::swap(extras, extrasForUndo);
        selectedLook = -1;
    }
}

// Point size, picture, background and motion.
void App::adjustTab() {
    using namespace ImGui;
    bool cloud = mode == Mode::Cloud;
    bool ready = mode == Mode::File && !recording.indexing();
    if (section("Points")) {
        PushID("pt");
        comboRow("Size by", &look.sizeMode, "Surface\0Millimetres\0Pixels\0");
        tooltip("Surface grows points with distance from the sensor, so 1.0 just closes the gaps.");
        if (look.sizeMode == kSizeSurface) {
            numberRow("Size", &look.size, .1f, 5, "%.2f x", true);
        } else if (look.sizeMode == kSizeMillimetres) {
            numberRow("Size", &look.sizeMm, .5f, 40, "%.1f mm", true);
        } else {
            numberRow("Size", &look.sizePx, 1, 20, "%.1f px");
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
            labelRow("Density");
            if (BeginCombo("##v", nm(look.points, b))) {
                for (int n : DN) {
                    if (Selectable(nm(n, b), n == look.points)) {
                        look.points = n;
                    }
                }
                EndCombo();
            }
            PopID();
            tooltip("1x is what the sensor gives and what Kinect Studio shows. Higher adds points "
                    "between them, on the GPU.");
        }
        float pc = look.density * 100;
        if (numberRow("Keep", &pc, 1, 100, "%.0f %%", true)) {
            look.density = pc / 100;
        }
        tooltip("Randomly thins the cloud.");
        numberRow("Scatter", &look.scatter, 0, 1, look.scatter <= 0 ? "off" : "%.2f");
        tooltip("Nudges each point off the sensor's regular grid. Removes the plus-shaped line and moire "
                "patterns in straight-on views.");
        checkboxRow("Crisp pixels", &look.crisp);
        tooltip("Hard square pixels with no antialiasing, like Kinect Studio.");
        if (!look.crisp) {
            if (!look.surface) {
                numberRow("Softness", &look.soft, 0, 1, look.soft <= 0 ? "off" : "%.2f");
                tooltip("Soft, see-through dots that glow where they overlap.");
            }
            if (look.soft <= 0) {
                checkboxRow("Round", &look.round);
            }
        }
        if (!cloud) {
            checkboxRow("Solid surface", &look.surface);
            checkboxRow("People only", &look.people);
            tooltip("Needs the body index stream: always available live; in a file only if it was "
                    "recorded.");
            if (look.people && ready && !recording.has(kBody)) {
                TextWrapped("This recording has no body index stream.");
            }
        }
        PopID();
    }
    if (!cloud && section("Clean up", false)) {
        PushID("cl");
        numberRow("Stray points", &look.edge, 0, 200, look.edge <= 0 ? "keep all" : "%.0f mm");
        tooltip("Removes points floating between a person and the background. Lower is stricter, 0 keeps "
                "everything.");
        numberRow("Smoothing", &look.smooth, 0, 1, "%.2f");
        numberRow("Surface gap", &look.gap, .02f, .6f, "%.2f m");
        tooltip("A solid surface is cut where depth jumps by more than this. Kinect Studio uses 0.20 m.");
        PopID();
    }
    if (section("Color")) {
        PushID("co");
        comboRow("Color by", &look.color,
                 cloud ? "File colors\0Depth\0Depth \0One color\0Depth  \0Grey ramp\0Rainbow\0Depth   "
                         "\0Falloff\0"
                       : "Color camera\0Depth, my colors\0Infrared\0One color\0Body index\0Grey "
                         "ramp\0Rainbow\0Surface angle\0Falloff\0");
        if (look.color == kLookCamera && ready && !recording.has(kColor)) {
            TextWrapped("No usable color stream in this file, so depth colors are shown.");
        }
        if (look.color == kLookGradient) {
            checkboxRow("Heat map", &look.turbo);
            if (!look.turbo) {
                colorRow("Near", look.gradNear);
                colorRow("Far", look.gradFar);
            }
        }
        if (look.color == kLookSolid || look.color == kLookFade) {
            colorRow("Points", look.solid);
        }
        if (look.color == kLookFade) {
            numberRow("Falloff", &look.fade, .05f, 4, "%.2f m", true);
            tooltip("How far behind the subject the light reaches.");
            if (!cloud) {
                checkboxRow("Follow nearest subject", &look.fadeAuto);
                if (!look.fadeAuto) {
                    numberRow("Start", &look.fadeStart, .5f, 6, "%.2f m");
                }
            }
        }
        colorRow("Background", look.bg);
        if (look.color == kLookInfrared) {
            numberRow("Amplify", &look.irAmp, .1f, 10, "%.2f", true);
            numberRow("Gamma", &look.irGamma, .1f, 2, "%.2f");
            tooltip("Kinect Studio's defaults are 1.00 and 0.32.");
        }
        numberRow("Exposure", &look.exposure, .2f, 4, "%.2f", true);
        numberRow("Contrast", &look.contrast, .5f, 2, "%.2f");
        numberRow("Saturation", &look.saturation, 0, 2, "%.2f");
        if (look.color == kLookCamera && !cloud) {
            checkboxRow("Remove color ghosts", &look.noGhost);
            tooltip("Drops points the color camera could not see, which would otherwise wear the color "
                    "of whatever is in front.");
            checkboxRow("Hide uncolored points", &look.hideUncolored);
            numberRow("Shift X", &look.offX, -60, 60, "%.0f px");
            numberRow("Shift Y", &look.offY, -60, 60, "%.0f px");
        }
        PopID();
    }
    if (section("Effects")) {
        PushID("fx");
        numberRow("Edge depth", &look.edl, 0, 1.5f, "%.2f");
        tooltip("Darkens edges so shapes stand out.");
        if (!cloud) {
            numberRow("Side light", &look.shade, 0, 1, "%.2f");
            numberRow("Light angle", &look.lightX, -1.5f, 1.5f, "%.2f");
            tooltip("Moves the light from one side to the other.");
        }
        numberRow("Lens split", &look.fringe, 0, 8, "%.1f px");
        tooltip("Splits red and blue at the edges, like an old lens.");
        numberRow("Light trail", &look.trail, 0, 3, look.trail <= 0 ? "off" : "%.2f s");
        tooltip("Movement leaves a fading trail. Best with a still camera.");
        if (look.trail > 0) {
            numberRow("Trail strength", &look.trailMix, 0, 1, "%.2f");
        }
        PopID();
    }
    if (section("Crop", false)) {
        PushID("cr");
        rangeRow("Depth", &look.zmin, &look.zmax, 0, 10);
        rangeRow("Width", &look.xmin, &look.xmax, -6, 6);
        rangeRow("Height", &look.ymin, &look.ymax, -5, 5);
        PopID();
    }
}

// View, lens, following and camera moves.
void App::cameraTab() {
    using namespace ImGui;
    bool cloud = mode == Mode::Cloud;
    bool file = mode == Mode::File;
    float fh = GetFrameHeight();
    float gap = GetStyle().ItemSpacing.x;
    if (section("View")) {
        PushID("vw");
        float q = (GetContentRegionAvail().x - 3 * gap) / 4;
        if (Button("Front", { q, 0 })) {
            setView(0, 0);
        }
        SameLine();
        if (Button("Side", { q, 0 })) {
            setView(-90, 0);
        }
        SameLine();
        if (Button("Top", { q, 0 })) {
            setView(0, 89);
        }
        tooltip("The same views as Kinect Studio. Front looks out from the sensor itself.");
        SameLine();
        if (Button("Reset", { q, 0 })) {
            resetCamera();
        }
        numberRow("Lens", &camera.fov, 10, 110, "%.0f\xC2\xB0");
        tooltip("Kinect Studio uses 57 degrees.");
        BeginDisabled(false);
        numberRow("Roll", &camera.roll, -180, 180, "%.0f\xC2\xB0");
        EndDisabled();
        numberRow("Glide", &cameraGlide, 0, .6f, "%.2f s");
        tooltip("Softens mouse moves, which looks better on video.");
        numberRow("Auto-orbit", &autoOrbit, -60, 60, "%.0f\xC2\xB0/s");
        checkboxRow("Mirror", &look.mirror);
        tooltip("On matches Kinect Studio. Off shows left and right as in the real room.");
        checkboxRow("Lock view (L)", &lockView);
        tooltip("Ignores the mouse, so nothing moves by accident.");
        PopID();
    }
    if (!cloud && section(gimbal() ? "Gimbal (on)###gimbal" : "Gimbal###gimbal", gimbal())) {
        PushID("gb");
        labelRow("Lock rotation");
        float w3 = (GetContentRegionAvail().x - 2 * gap) / 3;
        bool* v[3] = { &lockTilt, &lockTurn, &lockRoll };
        const char* L[3] = { "X", "Y", "Z" };
        static const char* const T[3] = { "Undo tilting the Kinect up and down",
                                          "Undo turning the Kinect left and right",
                                          "Undo rolling the Kinect sideways" };
        BeginDisabled(busy());
        for (int i = 0; i < 3; i++) {
            if (i) {
                SameLine();
            }
            if (accentButton(L[i], { w3, 0 }, *v[i])) {
                *v[i] = !*v[i];
            }
            tooltip(T[i]);
        }
        if (lockTilt && lockTurn && lockRoll) {
            if (Button("Release all", { -1, 0 })) {
                lockTilt = lockTurn = lockRoll = false;
            }
        } else if (accentButton("Lock all rotation", { -1, 0 })) {
            lockTilt = lockTurn = lockRoll = true;
        }
        checkboxRow("Hold position", &holdPosition, false);
        tooltip("Also undo carrying the Kinect around.");
        if (gimbal() && Button("Make this the original angle", { -1, 0 })) {
            gimbalReference = sensorPose;
        }
        EndDisabled();
        if (gimbal() && file && !motionJob.finished()) {
            ProgressBar(motionJob.progress(), { -1, 0 }, "Measuring the Kinect's movement");
        } else if (gimbal() && mode == Mode::Live) {
            TextDisabled(gimbalLost ? "Lost. Point the Kinect back at the room." : "Steady");
        }
        TextWrapped("When the Kinect itself turns, the scene is turned back so it stays in its "
                    "original position. Works live, in recordings and in exports.");
        PopID();
    }
    if (mode == Mode::Live && live.is360 && section("Kinect 360")) {
        PushID("k3");
        wholeNumberRow("Tilt", &tiltDegrees, -27, 27, "%.0f\xC2\xB0");
        if (!IsMouseDown(0) && live.tilt != tiltDegrees && (live.tilt != 99 || tiltDegrees)) {
            live.tilt = tiltDegrees;
        }
        tooltip("Moves the Kinect's motor.");
        PopID();
    }
    if (section(following ? "Follow (on)###followsec" : "Follow###followsec", followOpen || following)) {
        PushID("fl");
        bool can = (file && recording.count() > 0) || (mode == Mode::Live && live.latest());
        BeginDisabled(!can);
        if (accentButton(picking ? "Click the spot in the view" : "Pick a spot to follow", { -1, fh * 1.25f },
                         picking || !following)) {
            picking = !picking;
        }
        tooltip("Then click a face, a hand or an object. The camera stays centred on it. Double-clicking "
                "in the view does the same.");
        bool body = currentFrame && currentFrame->data[kSkel];
        if (Button("Follow the nearest head", { -1, 0 })) {
            followNearestHead();
        }
        tooltip("Uses the Kinect's own body tracking. Needs a body stream.");
        if (headMsg) {
            TextWrapped(body ? "Nobody is being tracked in this frame."
                             : "This recording has no body stream. Pick the face as a spot instead.");
        }
        EndDisabled();
        if (following) {
            if (Button("Stop following", { -1, 0 })) {
                stopFollowing();
            }
            if (file && !trackJob.finished()) {
                ProgressBar(trackJob.progress(), { -1, 0 }, "Tracking through the clip");
            } else {
                TextDisabled(followLost          ? "Lost here, holding the last position"
                                 : followingHead ? "Following a head"
                                                 : "Following the spot");
            }
        }
        PushID("fo");
        numberRow("Area", &followPatchSize, .05f, .6f, "%.2f m", true);
        tooltip("Size of the patch to follow. About 0.15 m suits a face. Applies to the next pick.");
        numberRow("Steadiness", &followSteadiness, 0, 4, "%.2f s");
        tooltip("0 sticks tightly to the subject. Higher glides like a gimbal. In a recording there is "
                "no delay, because the path is worked out in advance.");
        PopID();
        {
            PushID("lk");
            auto axes = [&](const char* n, bool* x, bool* y, bool* z, const char* const* tips) {
                bool ch = false;
                PushID(n);
                labelRow(n);
                float w3 = (GetContentRegionAvail().x - 2 * gap) / 3;
                bool* v[3] = { x, y, z };
                const char* L[3] = { "X", "Y", "Z" };
                for (int i = 0; i < 3; i++) {
                    if (i) {
                        SameLine();
                    }
                    if (accentButton(L[i], { w3, 0 }, *v[i])) {
                        *v[i] = !*v[i];
                        ch = true;
                    }
                    tooltip(tips[i]);
                }
                PopID();
                return ch;
            };
            static const char* const RT[3] = { "Lock tilting up and down", "Lock turning left and right",
                                               "Lock rolling" };
            static const char* const PT3[3] = { "Do not follow left and right", "Do not follow up and down",
                                                "Do not follow nearer and farther" };
            (void)RT;
            if (axes("Ignore moves", &ignoreSideways, &ignoreHeight, &ignoreDepth, PT3) && following) {
                ignoredMoveOrigin = shownCamera.target - followPan;
                followStart = shownCamera.target;
                followBlend = 0;
            }
            PopID();
        }
        TextWrapped("You can still orbit, zoom and pan while following. " KEY_MOD "+double-click in the "
                    "view stops following.");
        PopID();
    }
    if (file && section("Camera path")) {
        PushID("pa");
        if (Button("Add key (K)", { -1, 0 })) {
            addCameraKey();
        }
        tooltip("Remembers this view at the current time. Two or more keys make a smooth move.");
        BeginDisabled(cameraKeys.size() < 2);
        checkboxRow("Follow path", &followCameraPath, false);
        EndDisabled();
        int del = -1;
        for (int i = 0; i < (int)cameraKeys.size(); i++) {
            PushID(i);
            char b[48];
            snprintf(b, 48, "%d.  %.2f s", i + 1, cameraKeys[i].t);
            if (Selectable(b, std::abs(cameraKeys[i].t - playhead) < .02, 0,
                           { GetContentRegionAvail().x - fh, 0 })) {
                playhead = cameraKeys[i].t;
                camera = cameraKeys[i].c;
                playing = false;
            }
            SameLine();
            if (SmallButton("x")) {
                del = i;
            }
            PopID();
        }
        if (del >= 0) {
            cameraKeys.erase(cameraKeys.begin() + del);
            if (cameraKeys.size() < 2) {
                followCameraPath = false;
            }
        }
        PopID();
    }
}

// Grid, axes, frustum and the other guides.
void App::accessoriesTab() {
    using namespace ImGui;
    bool cloud = mode == Mode::Cloud;
    bool ready = mode == Mode::File && !recording.indexing();
    float fh = GetFrameHeight();
    float gap = GetStyle().ItemSpacing.x;
    checkboxRow("Show in recording", &accessoriesInVideo, false);
    tooltip("Off: accessories are only for you, and stay out of the video and NDI. On: they are filmed "
            "too. Menus and the fps counter are never filmed.");
    Separator();
    auto sub = [&](const char* n, bool* v) {
        Indent(fh + gap);
        bool c = checkboxRow(n, v, false);
        Unindent(fh + gap);
        return c;
    };
    checkboxRow("Frustum", &extras.frustum, false);
    if (extras.frustum) {
        PushID("f");
        colorRow("Box", extras.frustumC);
        colorRow("Rays", extras.rayC);
        PopID();
    }
    checkboxRow("Floor plane", &extras.floor, false);
    if (extras.floor) {
        PushID("g");
        colorRow("Squares", extras.floorA);
        colorRow("Other squares", extras.floorB);
        numberRow("Opacity", &extras.floorAlpha, .02f, 1, "%.2f");
        PopID();
        if (!cloud && mode != Mode::None) {
            if (!overlay.hasFloor()) {
                TextDisabled("No floor found");
            } else {
                TextDisabled(overlay.estimated() ? "Estimated from depth, sensor at %.2f m"
                                                 : "From the Kinect, sensor at %.2f m",
                             overlay.sensorHeight());
            }
        }
    }
    checkboxRow("Orientation cube", &extras.cube, false);
    if (extras.cube) {
        sub("Black and white", &extras.cubeMono);
    }
    checkboxRow("Bodies", &extras.bodies, false);
    if (extras.bodies) {
        PushID("b");
        sub("One color for all", &extras.bodyOwn);
        if (extras.bodyOwn) {
            colorRow("Bones", extras.bodyC);
        }
        colorRow("Joints", extras.jointC);
        PopID();
    }
    checkboxRow("Hands", &extras.hands, false);
    checkboxRow("Joint directions", &extras.orient, false);
    checkboxRow("Body numbers", &extras.info, false);
    if ((extras.bodies || extras.hands || extras.orient || extras.info) && ready && !recording.has(kSkel)) {
        TextWrapped("This recording has no body stream, so there are no skeletons to show.");
    }
    Spacing();
    if (Button("Kinect Studio's colors", { -1, 0 })) {
        Extras d;
        d.frustum = extras.frustum;
        d.floor = extras.floor;
        d.cube = extras.cube;
        d.bodies = extras.bodies;
        d.orient = extras.orient;
        d.hands = extras.hands;
        d.info = extras.info;
        extras = d;
    }
}

// Video, sound, NDI and Kinect recording settings.
void App::outputTab() {
    using namespace ImGui;
    bool file = mode == Mode::File;
    float fh = GetFrameHeight();
    if (section("Video")) {
        PushID("vi");
        BeginDisabled(busy());
        PushID("sz");
        labelRow("Size");
        if (BeginCombo("##v", kVideoSizes[output.res].n)) {
            for (int i : kVideoSizeOrder) {
                if (Selectable(kVideoSizes[i].n, i == output.res)) {
                    output.res = i;
                }
            }
            EndCombo();
        }
        PopID();
        checkboxRow("Finer points", &finePoints);
        tooltip("For 1440p and 4K. On: points stay the same number of pixels, so in 1440p and 4K they "
                "are smaller and spread apart, with room for more of them. Off: the video looks like "
                "1080p, only sharper.");
        checkboxRow("Full-size preview", &fullSizePreview);
        tooltip("Draws the preview at the video's full size and shrinks it to fit, so spacing and "
                "brightness match the video.");
        comboRow("File type", &videoType, kVideoTypeNames);
        if (videoType >= kProRes) {
            checkboxRow("Transparent", &transparentVideo);
            tooltip("Only the points are kept, so you can lay them over other footage. Glowing dots, as "
                    "in Afterimage, become see-through light.");
        }
        if (videoType == kProRes) {
            TextWrapped("ProRes 4444 for After Effects, Premiere, DaVinci Resolve and Final Cut. "
                        "Made by the processor, so use Export for a smooth 4K result. Large files.");
        }
        if (videoType == kPngPictures) {
            TextWrapped("One PNG per frame, in a folder of their own.");
        }
        int fi = 2;
        for (int i = 0; i < 7; i++) {
            if (kFrameRates[i] == output.fps) {
                fi = i;
            }
        }
        if (comboRow("Frame rate", &fi,
                     "24 fps\00025 fps\00030 fps\00060 fps\00090 fps\000120 fps\000150 fps\0")) {
            output.fps = kFrameRates[fi];
        }
        if (videoType != kPngPictures) {
            comboRow("Quality", &output.quality, "Smaller file\0High\0Very high\0");
        }
        if (videoType >= kProRes) {
        } else if (encoders.ready() && !encoders.list.empty()) {
            output.enc = std::min(output.enc, (int)encoders.list.size() - 1);
            PushID("en");
            labelRow("Encoder");
            if (BeginCombo("##v", encoders.list[output.enc].label.c_str())) {
                for (int i = 0; i < (int)encoders.list.size(); i++) {
                    if (Selectable(encoders.list[i].label.c_str(), i == output.enc)) {
                        output.enc = i;
                    }
                }
                EndCombo();
            }
            PopID();
        } else {
            TextDisabled(encoders.ready() ? "No encoder found (ffmpeg missing?)" : "Checking encoders");
        }
        folderRow("Save to", videoFolder, "videodir.txt");
        checkboxRow("Ask for a name", &askForName);
        tooltip("When you stop, choose the file's name and folder.");
        EndDisabled();
        PopID();
    }
    if (file) {
        BeginDisabled(busy());
        if (accentButton("Export every frame", { -1, fh * 1.25f })) {
            beginExport(plat::saveDialog(nativeWindow(), nextVideoName()));
        }
        EndDisabled();
        tooltip("Renders the start/end range offline. Never drops a frame, and uses the camera path and "
                "Follow.");
    }
    if (section(recordSound || ownSound() ? "Audio (on)###sound" : "Audio###sound", true)) {
        soundPanel();
    }
    if (section("Image")) {
        PushID("im");
        int j = imageAsJpg;
        if (comboRow("Format", &j, "PNG, best quality\0JPG, smaller\0")) {
            imageAsJpg = j;
            if (j) {
                transparentImage = false;
            }
        }
        if (!imageAsJpg) {
            checkboxRow("Transparent##i", &transparentImage);
        }
        BeginDisabled(mode == Mode::None || exporting);
        if (accentButton("Save image", { -1, fh * 1.25f })) {
            wantImage = true;
        }
        EndDisabled();
        tooltip("Saves the view as a picture at the video size, into the folder above (" KEY_PHOTO ").");
        PopID();
    }
    if (section(".xef recording", mode == Mode::Live)) {
        PushID("xe");
        BeginDisabled(xefOn());
        folderRow("Save to", xefFolder, "recdir.txt");
        if (!recordRaw || sdkUnavailable) {
            checkboxRow("Color", &recordColor);
            checkboxRow("Infrared", &recordInfrared);
            if (!kOnMac) {
                checkboxRow("Bodies", &recordBodies);
                tooltip("Skeletons, floor plane and body index.");
            }
        }
        if (!sdkUnavailable) {
            checkboxRow("Raw sensor data (.xrf)", &recordRaw);
            tooltip("Unprocessed infrared. The SDK's converter turns it into depth and infrared when you "
                    "open it.");
        }
        double rate = 13.1 + (recordColor && !recordRaw ? 124.4 : 0) + (recordInfrared ? 13.1 : 0) +
            (recordBodies && !kOnMac ? 6.7 : 0);
        TextDisabled("Room for about %.0f minutes", plat::freeGB(xefFolder) * 1000 / rate / 60);
        if (sdkUnavailable) {
            TextWrapped(
                kOnMac ? "These files follow Kinect Studio's format, so they can be opened on Windows too."
                       : "The SDK's recording service is not available, so the built-in recorder is "
                         "used. Its files open here; Kinect Studio may refuse them.");
        }
        EndDisabled();
        PopID();
    }
}

// Speed, SDK folder and reset.
void App::systemTab() {
    using namespace ImGui;
    bool cloud = mode == Mode::Cloud;
    bool file = mode == Mode::File;
    if (section("Interface")) {
        TextDisabled("Hide: Tab all, N panel, T timeline");
        TextDisabled("Click any number to type it");
        BeginDisabled(busy() || xefOn());
        if (Button(confirmReset ? "Click again to reset###reset" : "Reset all settings###reset", { -1, 0 })) {
            if (confirmReset) {
                resetSettings();
            }
            confirmReset = !confirmReset;
        } else if (confirmReset && !IsItemHovered() && IsMouseClicked(0)) {
            confirmReset = false;
        }
        EndDisabled();
        tooltip("Back to how the app looks the first time you open it. Keeps your saved presets, "
                "recordings and camera paths.");
    }
    if (section("Speed")) {
        PushID("sp");
        int mi = antialiasing == 8 ? 3 : antialiasing == 4 ? 2 : antialiasing == 2 ? 1 : 0;
        BeginDisabled(busy());
        if (look.crisp && !look.surface) {
            mi = 0;
        }
        if (comboRow("Antialiasing", &mi, "Off\0002 x\0004 x\0008 x\0")) {
            setAntialiasing(1 << mi);
        }
        EndDisabled();
        wholeNumberRow("Read-ahead", &readAheadGB, 1, 16, "%.0f GB");
        if (wholeNumberRow("SSD reads", &readThreads, 1, 16, "%.0f at once") && file && !busy()) {
            frameCache.start(&recording, readThreads);
            shownIndex = -1;
        }
        PopID();
        TextDisabled("%s", (const char*)glGetString(GL_RENDERER));
        TextDisabled("GPU %.2f ms   %.2f M points", renderer.gpuMs(), renderer.points() / 1e6);
        if (file) {
            TextDisabled("Disk %.0f MB/s   %d frames ready", diskSpeed, frameCache.readyAhead());
        }
        if (mode == Mode::Live) {
            TextDisabled("Kinect %.0f fps", live.fps());
        }
    }
    if (section(kOnMac ? "Kinect" : "Kinect SDK")) {
        PushID("sd");
        if (!kOnMac) {
            folderRow("SDK folder", sdkFolder, "sdkdir.txt");
            tooltip("Only needed if the app does not find the SDK by itself.");
        }
        if (mode != Mode::None && !cloud) {
            TextWrapped("Calibration: %s", calib().name.c_str());
        }
        PopID();
    }
    Spacing();
    TextDisabled("%s", APP_NAME " " APP_VERSION);
}

// Draws the tab names, then the open tab.
void App::settingsSidebar(float x, float y, float w, float h) {
    scanSetupOpen = false;
    using namespace ImGui;
    auto fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    SetNextWindowPos({ x, y });
    SetNextWindowSize({ w, h });
    PushStyleVar(ImGuiStyleVar_WindowPadding, { 14, 10 });
    Begin("##props", 0, fl & ~ImGuiWindowFlags_NoScrollbar);
    PopStyleVar();
    static const char* kTabNames[9] = { "Look",   "Adjust", "Camera", "Follow",  "Accessories",
                                        "Output", "System", "Tools",  "Settings" };
    static const int kTabOrder[8] = { 0, 1, 2, 4, 5, 7, 6, 8 };
    {
        float left = GetCursorPosX(), end = left + GetContentRegionAvail().x, cx = left, cy = GetCursorPosY(),
              lh = GetFontSize() * 1.75f;
        auto* d = GetWindowDrawList(); // plain words, the open one underlined
        for (int i : kTabOrder) {
            ImVec2 z = CalcTextSize(kTabNames[i]);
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
            d->AddText({ p.x, p.y + 2 }, grey(tab == i ? 255 : hv ? 210 : 135), kTabNames[i]);
            if (tab == i) {
                d->AddRectFilled({ p.x, p.y + z.y + 5 }, { p.x + z.x, p.y + z.y + 6.5f }, accentColor());
            }
            cx += z.x + GetFontSize() * 1.15f;
        }
        SetCursorPos({ left, cy + lh + 4 });
    }
    PushID(tab);
    if (tab == kTabLook) {
        lookTab();
    } else if (tab == kTabAdjust) {
        adjustTab();
    } else if (tab == kTabCamera) {
        cameraTab();
    } else if (tab == kTabAccessories) {
        accessoriesTab();
    } else if (tab == kTabOutput) {
        outputTab();
    } else if (tab == kTabTools) {
        toolsPanel();
    } else if (tab == kTabSettings) {
        settingsPanel();
    } else {
        systemTab();
    }
    PopID();
    End();
}

// How many frames per second the Kinect or the recording really has.
float App::sensorRate() {
    if (mode == Mode::Live) {
        return live.latest() ? live.fps() : 0;
    }
    if (mode != Mode::File || recording.count() < 3 || shownIndex < 0) {
        return 0;
    }
    int a = std::max(0, shownIndex - 15), b = std::min(recording.count() - 1, shownIndex + 15);
    double d = recording.timeOf(b) - recording.timeOf(a);
    return d > 0 ? (float)((b - a) / d) : 0;
}

// How many frames to show for each one from the Kinect.
void App::setFrameFactor(int g) {
    frameFactor = g;
    output.fps = 30 * g;
}

// Smoother edges. It cannot be combined with crisp points.
void App::setAntialiasing(int n) {
    antialiasing = n;
    if (n > 1) {
        look.crisp = false;
    }
}

// A list to pick a microphone or speaker from.
void App::deviceRow(const char* label, bool in, std::string& pick) {
    using namespace ImGui;
    PushID(label);
    labelRow(label);
    std::string now = pick.empty() ? in ? "Automatic" : SOUND_DEFAULT : pick;
    if (BeginCombo("##v", now.c_str())) {
        if (IsWindowAppearing()) {
            audio.refresh();
        }
        std::string was = pick;
        if (Selectable(in ? "Automatic" : SOUND_DEFAULT, pick.empty())) {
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
            saveDevices();
            if (in) {
                audio.closeMic();
                micRetry = 0;
            } else {
                audio.closeOut();
                speakerRetry = 0;
            }
        }
    }
    PopID();
}

// The sound settings in the Output tab.
void App::soundPanel() {
    using namespace ImGui;
    PushID("au");
    bool own = ownSound(), lock = busy() || xefOn();
    if (own) {
        TextWrapped("This recording has its own sound. You hear it while it plays, and videos made from "
                    "it include it.");
    }
    BeginDisabled(lock);
    checkboxRow("Record sound", &recordSound);
    tooltip("Adds sound to videos, and saves it next to Kinect recordings as a .wav file.");
    EndDisabled();
    if (recordSound) {
        BeginDisabled(lock);
        deviceRow("Microphone", true, chosenMic);
        EndDisabled();
        if (audio.mic() && chosenMic.empty()) {
            PushStyleColor(ImGuiCol_Text, greyColor(150));
            TextWrapped("Using %s", audio.micName().c_str());
            PopStyleColor();
        }
        labelRow("Level");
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
                                                 : accentColor(),
                             r);
            d->PopClipRect();
        }
        Dummy({ w, h });
        tooltip("Speak normally: the bar should reach about three quarters. Red means too loud.");
        numberRow("Mic boost", &micBoost, 0, 40, "%.0f dB");
        tooltip("The Kinect's microphones are quiet. Try 15 to 25 dB with them.");
        Spacing();
        checkboxRow("Listen live", &listening);
        tooltip("Hear the microphone right away. Use headphones: with speakers the microphone hears itself "
                "and starts to howl.");
        if (listening) {
            deviceRow("Listen on", false, chosenSpeaker);
            numberRow("Volume", &listenVolume, 0, 100, "%.0f %%");
        }
    } else if (own) {
        deviceRow("Listen on", false, chosenSpeaker);
        numberRow("Volume", &listenVolume, 0, 100, "%.0f %%");
    }
    if (recordSound || own) {
        numberRow("Sound delay", &soundDelayMs, -500, 500, "%.0f ms");
        tooltip("Lines the sound up with the picture. The Kinect's picture arrives a little late, so about "
                "60 ms is normal. Clap once on camera to check.");
    }
    PopID();
}

// The Settings tab: themes, file types and devices.
void App::settingsPanel() {
    using namespace ImGui;
    float fh = GetFrameHeight();
    if (section("Interface")) {
        PushID("ui");
        numberRow("UI scale", &uiScale, 70, 200, "%.0f %%");
        uiScale = std::max(70.f, std::min(std::round(uiScale), 200.f));
        tooltip("Size of the text, buttons and panels. It changes when you let go. " KEY_MOD
                " and + or - work too, " KEY_MOD " + 0 goes back to 100 %.");
        PopID();
    }
    if (section("Displays")) {
        PushID("dp");
        auto s = screens();
        labelRow("Show view on");
        std::string now =
            displayIndex < 0 || displayIndex >= (int)s.size() ? "Separate window" : s[displayIndex].label;
        bool ch = false;
        if (BeginCombo("##v", now.c_str())) {
            if (Selectable("Separate window", displayIndex < 0)) {
                ch = displayIndex != -1;
                displayIndex = -1;
            }
            for (int i = 0; i < (int)s.size(); i++) {
                if (Selectable(s[i].label.c_str(), i == displayIndex)) {
                    ch = i != displayIndex;
                    displayIndex = i;
                    displayName = s[i].name;
                }
            }
            EndCombo();
        }
        comboRow("Mode", &displayMode, "Clone, show it in both places\0Move, only over there\0");
        checkboxRow("Fill the screen", &displayFill);
        tooltip("On: the picture uses the whole display. Off: exactly the framing of your video, with black "
                "bars if needed.");
        checkboxRow("Show accessories", &displayAccessories);
        tooltip("Frustum, floor, cube and bodies on the other display too.");
        if (accentButton(secondWindow ? "Close second view" : "Open second view", { -1, fh * 1.25f },
                         !secondWindow)) {
            if (secondWindow) {
                closeSecond();
            } else {
                openSecond();
            }
        } else if (ch && secondWindow) {
            openSecond();
        }
        if (s.size() < 2) {
            TextWrapped("Only one display is connected right now.");
        }
        TextWrapped(
            "The second view has no menus on it. You can orbit, pan and zoom in it with the mouse, " KEY_FULL
            " "
            "fills the screen, and Esc closes it. It opens again by itself next time.");
        PopID();
    }
    if (section("Color theme")) {
        PushID("th");
        int n;
        auto* t = themes(n);
        labelRow("Theme");
        if (BeginCombo("##v", themeIndex < n ? t[themeIndex].n : "My own")) {
            for (int i = 0; i < n; i++) {
                ImVec2 p = GetCursorScreenPos();
                float q = GetFontSize();
                PushID(i);
                if (Selectable("##t", themeIndex == i, 0, { 0, q })) {
                    setTheme(i);
                }
                PopID();
                auto* d = GetWindowDrawList();
                auto C = [](const float* c) {
                    return ColorConvertFloat4ToU32({ c[0], c[1], c[2], 1 });
                };
                d->AddRectFilled(p, { p.x + q, p.y + q }, C(t[i].base), 3);
                d->AddRect(p, { p.x + q, p.y + q }, grey(90), 3);
                d->AddRectFilled({ p.x + q * 1.15f, p.y }, { p.x + q * 2.15f, p.y + q }, C(t[i].accent), 3);
                d->AddText({ p.x + q * 2.7f, p.y }, grey(230), t[i].n);
            }
            if (Selectable("My own", themeIndex >= n)) {
                themeIndex = n;
            }
            EndCombo();
        }
        float a[9];
        memcpy(a, themeBackground, 12);
        memcpy(a + 3, themeAccent, 12);
        memcpy(a + 6, themeText, 12);
        colorRow("Background", themeBackground);
        colorRow("Highlights", themeAccent);
        colorRow("Text", themeText);
        if (memcmp(a, themeBackground, 12) || memcmp(a + 3, themeAccent, 12) ||
            memcmp(a + 6, themeText, 12)) {
            themeIndex = n;
        }
        tooltip("Click a color to change it. The other shades follow.");
        PopID();
    }
    if (section("Default file types")) {
        PushID("ft");
        BeginDisabled(busy());
        comboRow("Video", &videoType, kVideoTypeNames);
        int j = imageAsJpg;
        if (comboRow("Image", &j, "PNG, best quality\0JPG, smaller\0")) {
            imageAsJpg = j;
        }
        comboRow("3D model", &scanFormat,
                 "PLY, with color\0OBJ, with color\0STL, for 3D printing\0GLB, with color\0");
#ifndef KAR_MAC
        int x = recordRaw;
        BeginDisabled(xefOn());
        if (comboRow("Kinect", &x, "XEF, ready to use\0XRF, raw sensor data\0")) {
            recordRaw = x;
        }
        EndDisabled();
        tooltip("XRF needs a Kinect v2 and Microsoft's full SDK 2.0.");
#endif
        EndDisabled();
        PopID();
    }
    if (section("Default devices")) {
        PushID("dd");
#ifndef KAR_MAC
        BeginDisabled(mode == Mode::Live || busy());
        comboRow("Kinect", &sensorChoice, "Automatic\0Kinect v2 (Xbox One)\0Kinect 360 (v1)\0");
        EndDisabled();
        tooltip("Automatic uses a Kinect 360 if one is plugged in, otherwise a Kinect v2. A Kinect 360 needs "
                "the Kinect for Windows SDK 1.8. Disconnect to change it.");
#endif
        BeginDisabled(busy() || xefOn());
        deviceRow("Microphone", true, chosenMic);
        deviceRow("Listen on", false, chosenSpeaker);
        if (encoders.ready() && !encoders.list.empty()) {
            output.enc = std::min(output.enc, (int)encoders.list.size() - 1);
            PushID("en");
            labelRow("Video encoder");
            if (BeginCombo("##v", encoders.list[output.enc].label.c_str())) {
                for (int i = 0; i < (int)encoders.list.size(); i++) {
                    if (Selectable(encoders.list[i].label.c_str(), i == output.enc)) {
                        output.enc = i;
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
