// The Tools tab: 3D scan, background removal, two Kinects, NDI and more.
#include "app.h"

// The 3D scan tool.
void App::scanPanel() {
    using namespace ImGui;
    float fh = GetFrameHeight();
    PushID("sc");
    bool can = (mode == Mode::File && recording.count() > 0) || (mode == Mode::Live && live.latest());
    auto st = scanner.state();
    if (!scanner.on()) {
        numberRow("Box size", &scanSetup.size, .2f, 3, "%.2f m", true);
        tooltip("Only what is inside the blue box is scanned. Make it just big enough.");
        numberRow("Distance", &scanSetup.distance, .5f, 4, "%.2f m");
        tooltip("From the Kinect to the middle of the box.");
        numberRow("Height", &scanSetup.height, -1, 1, "%.2f m");
        numberRow("Sideways", &scanSetup.side, -1, 1, "%.2f m");
        comboRow("Detail", &scanSetup.detail, "Low\000Medium\000High\0");
        {
            static const int N[] = { 128, 256, 384 };
            TextDisabled("One cell is %.1f mm", scanSetup.size * 1000 / N[scanSetup.detail]);
        }
        checkboxRow("Scan color", &scanSetup.color);
        checkboxRow("Nothing moves", &scanSetup.still);
        tooltip("For one side of something, with the Kinect on a stand. Best for flat or plain things, where "
                "normal scanning slips. Every frame is averaged, so about 4 seconds is enough.");
        BeginDisabled(!can || busy());
        if (accentButton("Start scanning", { -1, fh * 1.25f })) {
            startScan();
        }
        EndDisabled();
        TextWrapped(
            can && scanSetup.still ? "Keep the Kinect and the object completely still, then press Finish."
                : can ? "Walk slowly around the object with the Kinect, or turn the object on a table. "
                        "If you turn the object, raise the box so the table is outside it."
                      : "Connect a Kinect or open a recording first.");
        PopID();
        return;
    }
    float h2 = (GetContentRegionAvail().x - GetStyle().ItemSpacing.x) / 2;
    if (st == Scanner::Done) {
        if (Button("Continue", { h2, 0 })) {
            scanner.resume();
            if (mode == Mode::File) {
                nextScanFrame = shownIndex + 1;
            }
        }
    } else if (Button(st == Scanner::Paused ? "Resume" : "Pause", { h2, 0 })) {
        scanner.pause(st != Scanner::Paused);
    }
    SameLine();
    if (st == Scanner::Done) {
        if (Button("New scan", { h2, 0 })) {
            scanner.clear();
            nextScanFrame = -1;
        }
    } else if (accentButton("Finish", { h2, 0 })) {
        scanner.finish();
    }
    if (st == Scanner::Scanning) {
        if (scanner.lost()) {
            PushStyleColor(ImGuiCol_Text, IM_COL32(255, 150, 130, 255));
            TextWrapped("Lost track. Go back to a view it has already seen, and move slower.");
            PopStyleColor();
        } else {
            TextDisabled("Scanning, %d frames", scanner.frames());
        }
        if (mode == Mode::File) {
            ProgressBar((float)(nextScanFrame - recording.frameAt(rangeStart)) /
                            std::max(1, recording.frameAt(playbackEnd()) - recording.frameAt(rangeStart)),
                        { -1, 0 }, "");
        }
    } else {
        TextDisabled(st == Scanner::Paused ? "Paused, %d frames" : "Finished, %d frames", scanner.frames());
    }
    comboRow("Show", &scanLook, "Color\000Clay\000Normals\0");
    checkboxRow("Live points", &scanShowsPoints);
    tooltip("What the Kinect sees right now, in blue.");
    Spacing();
    comboRow("Format", &scanFormat,
             "PLY, with color\000OBJ, with color\000STL, for 3D printing\000GLB, with color\0");
    wholeNumberRow("Smoothing", &scanSmoothing, 0, 10, "%.0f");
    checkboxRow("Main piece only", &scanMainPieceOnly);
    tooltip("Leaves out loose bits that are not connected to the object.");
    BeginDisabled(scanner.saving() || scanner.frames() < 1);
    if (accentButton(scanner.saving() ? "Saving..." : "Save 3D model", { -1, fh * 1.25f })) {
        static const char* X[] = { ".ply", ".obj", ".stl", ".glb" };
        std::string f =
            plat::modelDialog(nativeWindow(), "Scan_" + plat::timestamp() + X[scanFormat], scanFormat);
        if (!f.empty()) {
            scanner.save(f, scanMainPieceOnly, scanSmoothing);
        }
    }
    EndDisabled();
    TextWrapped("All four open in Blender with File > Import, at real size.");
    PopID();
}

// The two Kinects tool.
void App::pairPanel() {
    using namespace ImGui;
    float fh = GetFrameHeight(), h2 = (GetContentRegionAvail().x - GetStyle().ItemSpacing.x) / 2;
    PushID("pr");
    PushStyleColor(ImGuiCol_Text,
                   themeBackground[0] > .5f ? IM_COL32(170, 95, 0, 255) : IM_COL32(255, 200, 110, 255));
    TextWrapped("Experimental. Only works with one Kinect v2 (Xbox One) and one Kinect 360 (v1) "
                "together. Two of the same kind are not supported.");
    PopStyleColor();
    if (!twoKinects) {
        if (kOnMac) {
            TextWrapped(
                "Connecting two Kinects works only on Windows. A recording made there opens here, merged.");
            PopID();
            return;
        }
        BeginDisabled(busy() || xefOn());
        if (accentButton("Connect both Kinects", { -1, fh * 1.25f })) {
            connectBothKinects();
        }
        EndDisabled();
        TextWrapped("Needs the Kinect SDK 2.0 and the Kinect SDK 1.8, both power adapters, and a "
                    "separate USB controller for each Kinect.");
        PopID();
        return;
    }
    const bool lv = mode == Mode::Live;
    if (lv) {
        TextWrapped("Kinect v2: %s", live.latest() ? "live" : live.status().c_str());
        TextWrapped("Kinect 360: %s", secondLive.latest() ? "live" : secondLive.status().c_str());
        if (Button("Disconnect both", { -1, 0 })) {
            closeSource();
            PopID();
            return;
        }
    }
    comboRow("Show", &pairShow, "Both, merged\0Only the Kinect v2\0Only the Kinect 360\0");
    tooltip("What you see is what videos, pictures, NDI and point cloud exports contain.");
    if (comboRow("Front", &pairFront, "Kinect v2\0Kinect 360\0")) {
        pairChanged = true;
        resetCamera();
    }
    tooltip("Which Kinect stands in front of you. The Front view looks from there.");
    Spacing();
    TextDisabled("1. Where they stand");
    if (comboRow("Kinect 360 is", &pairPlace,
                 "Opposite the v2\0On the v2's left\0On the v2's right\0Beside the v2\0")) {
        placeSecondKinect();
    }
    if (pairPlace < 3) {
        numberRow("Apart", &pairDist, .5f, 8, "%.2f m");
        if (IsItemDeactivatedAfterEdit() || Button("Use this position", { -1, 0 })) {
            placeSecondKinect();
        }
    }
    if (lv) {
        TextDisabled("2. Line them up exactly");
        if (lineUpStep) {
            TextWrapped(lineUpStep == kLineUpCountdown ? "Get ready, starting in %d s."
                                                       : "Turn a little and move your arms slowly. %d of 150",
                        lineUpStep == kLineUpCountdown ? (int)std::ceil(lineUpTime - plat::now())
                                                       : bodyMatch.count());
            ProgressBar(lineUpStep == kLineUpWatching ? bodyMatch.count() / 150.f : 0, { -1, 0 }, "");
            if (Button("Cancel", { -1, 0 })) {
                lineUpStep = kLineUpIdle;
            }
        } else {
            BeginDisabled(!live.latest() || !secondLive.latest() || xefOn() || busy());
            if (accentButton("Line up with my body", { -1, fh * 1.25f })) {
                lineUpStep = kLineUpCountdown;
                lineUpTime = plat::now() + 5;
                lineUpMessage.clear();
            }
            EndDisabled();
            tooltip("Stand where both Kinects see all of you, facing the front one, about 2 m from each. "
                    "Nobody else in the picture.");
        }
        if (!lineUpMessage.empty()) {
            TextWrapped("%s", lineUpMessage.c_str());
        }
    }
    if (TreeNodeEx("Fine-tune by hand", lv ? 0 : ImGuiTreeNodeFlags_DefaultOpen)) {
        bool c = numberRow("Turn", &pairTurn, -180, 180, "%.1f\xC2\xB0");
        c |= numberRow("Tilt", &pairTilt, -45, 45, "%.1f\xC2\xB0");
        c |= numberRow("Roll", &pairRoll, -45, 45, "%.1f\xC2\xB0");
        c |= numberRow("Sideways", &pairX, -5, 5, "%.2f m");
        c |= numberRow("Height", &pairY, -2, 2, "%.2f m");
        c |= numberRow("Depth", &pairZ, -6, 8, "%.2f m");
        if (!lv) {
            c |= numberRow("Time shift", &pairShiftMs, -300, 300, "%.0f ms");
            tooltip("Moves the Kinect 360 earlier or later, if the two halves do not move together.");
        }
        if (c) {
            pairChanged = true;
        }
        TreePop();
    }
    (void)h2;
    TextWrapped(lv ? "Record .xef saves two separate recordings, one per Kinect. Open the first one "
                     "later and both appear, merged."
                   : "This recording was made with two Kinects. The second half is the file ending in "
                     "_Kinect360.");
    PopID();
}

// The Tools tab.
void App::toolsPanel() {
    using namespace ImGui;
    float fh = GetFrameHeight();
    if (section("3D scan", scanner.on() || scanOpen)) {
        scanSetupOpen = true;
        scanPanel();
    }
    if (section("NDI output")) {
        PushID("nd");
        if (accentButton(ndi.on() ? "Stop sending" : "Start sending", { -1, fh * 1.25f }, !ndi.on())) {
            if (ndi.on()) {
                ndi.stop();
            } else {
                std::string e;
                ndiMissing = !ndi.start(APP_NAME, e);
                if (ndiMissing) {
                    showMessage(e, true);
                }
            }
        }
        tooltip("Shares the view on your network. In TouchDesigner add an NDI In TOP. On a phone, open an "
                "NDI viewer app on the same Wi-Fi. Pick \"" APP_NAME "\".");
        comboRow("Size", &ndiHeight, "540p, for phones\000720p\0001080p\000Same as video\0");
        tooltip("Phones usually get a small version of the picture, which makes fine points almost black. "
                "540p keeps them bright and is easy on Wi-Fi.");
        if (ndi.on()) {
            int v = ndi.viewers();
            if (v) {
                TextDisabled("Sending to %d viewer%s", v, v == 1 ? "" : "s");
            } else {
                TextDisabled("Ready, waiting for a viewer");
#ifdef KAR_MAC
                TextWrapped(
                    "If nothing shows up in the viewer, allow " APP_NAME
                    " under System Settings > Privacy & Security > Local Network, and use the same Wi-Fi.");
                if (Button("Open network settings", { -1, 0 })) {
#else
                TextWrapped("If your phone lists " APP_NAME
                            " but this still says waiting, Windows Firewall is blocking it. Allow " APP_NAME
                            " there, for private and public networks.");
                if (Button("Open firewall settings", { -1, 0 })) {
#endif
                    plat::firewallPage();
                }
            }
        } else if (ndiMissing) {
            TextWrapped("NDI was not found. It comes with TouchDesigner and NDI Tools, or install the "
                        "free runtime, then press Start again.");
            if (Button("Get the NDI runtime", { -1, 0 })) {
                plat::openUrl(kOnMac ? "https://ndi.link/NDIRedistV6Apple" : "https://ndi.link/NDIRedistV6");
            }
        }
        PopID();
    }
    if (section(room.on ? "Background removal (on)###room" : "Background removal###room",
                room.have() || learnStep)) {
        PushID("rm");
        const bool fl = mode == Mode::File && recording.count() > 2, lv = mode == Mode::Live && live.latest();
        BeginDisabled(busy());
        if (room.have()) {
            if (checkboxRow("Remove background", &room.on, false)) {
                secondRoom.on = room.on && secondRoom.have();
                redrawCurrentFrame();
            }
            if (numberRow("Margin", &room.margin, 1, 30, "%.0f cm")) {
                secondRoom.margin = room.margin;
                redrawCurrentFrame();
            }
            tooltip("How far in front of the background something must be to stay. Raise it if bits of wall "
                    "or floor remain, lower it if feet or hands vanish.");
            if (wholeNumberRow("Tidy up", &room.clean, 0, 3, "%.0f")) {
                secondRoom.clean = room.clean;
                redrawCurrentFrame();
            }
            tooltip("Drops loose specks. 0 keeps everything.");
        }
        if (learnStep) {
            TextWrapped(learnStep == kLearnCountdown ? "Leave the picture now. Learning in %d s."
                                                     : "Looking at the empty room.",
                        (int)std::ceil(learnTime - plat::now()));
            if (Button("Cancel", { -1, 0 })) {
                learnStep = kLearnIdle;
            }
        } else if (fl) {
            if (accentButton("Learn from the whole clip", { -1, fh * 1.25f }, !room.have())) {
                learnRoomFromRecording(true);
            }
            tooltip("Whatever stays put is background. People are left out if the recording has body data; "
                    "otherwise it works best when they move around. Uses the start/end range.");
            if (Button("The room is empty right now", { -1, 0 })) {
                learnRoomFromRecording(false);
            }
            tooltip("Go to a moment with nobody in it first.");
        } else {
            BeginDisabled(!lv || xefOn());
            if (accentButton(room.have() ? "Learn the room again" : "Learn the empty room",
                             { -1, fh * 1.25f }, !room.have())) {
                startLearningRoom();
            }
            EndDisabled();
            tooltip("You get 5 seconds to walk out of the picture.");
        }
        if (room.have() && !learnStep && Button("Forget the room", { -1, 0 })) {
            forgetRoom();
        }
        EndDisabled();
        TextWrapped(!fl && !lv ? "Connect a Kinect or open a recording first."
                        : room.have() && !room.on
                        ? "A room was learned earlier. If the Kinect has moved since, learn it again."
                        : "Keeps only what was not there before, people and objects. The Kinect must "
                          "stand still. The .xef recording itself keeps everything.");
        PopID();
    }
    if (section(removeSpecks ? "Remove specks (on)###specks" : "Remove specks###specks", removeSpecks)) {
        PushID("sk");
        if (checkboxRow("Remove floating specks", &removeSpecks, false)) {
            redrawCurrentFrame();
        }
        BeginDisabled(!removeSpecks);
        if (numberRow("Speck size", &speckSize, 1, 20, "%.0f cm")) {
            redrawCurrentFrame();
        }
        EndDisabled();
        tooltip("Anything smaller than this that hangs loose in the air is removed. Lower it if small things "
                "you want to keep disappear.");
        TextWrapped(
            "Cleans up loose dots in the view, videos, pictures, NDI, point clouds and 3D scans. The .xef "
            "recording itself keeps everything.");
        PopID();
    }
    if (section("Point cloud sequence", exportingClouds)) {
        PushID("sq");
        if (exportingClouds) {
            ProgressBar((float)writtenClouds / std::max(1ll, cloudsToWrite), { -1, 0 });
            if (Button("Stop", { -1, 0 })) {
                finishCloudExport();
            }
        } else {
            const bool can = mode == Mode::File && recording.count() > 0;
            comboRow("For", &cloudAxis, "Blender, Unreal (Z up)\0TouchDesigner, Unity (Y up)\0");
            if (can) {
                double q = (playbackEnd() - rangeStart) / speed;
                TextDisabled("%d files at %d fps, up to %.1f GB", (int)(q * output.fps) + 1, output.fps,
                             (q * output.fps + 1) * DW * DH * 15. * look.points * (twoKinects ? 2 : 1) / 1e9);
            }
            BeginDisabled(!can || busy());
            if (accentButton("Export point clouds", { -1, fh * 1.25f })) {
                std::string d = plat::folderDialog(nativeWindow(), videoFolder);
                if (!d.empty()) {
                    startCloudExport(d);
                }
            }
            EndDisabled();
            tooltip("Uses the start/end range, the video's frame rate, and the colors and points you see "
                    "now.");
            TextWrapped(can ? "Saves the moving points themselves, one .ply file per frame. In Blender's "
                              "Scripting tab, open and run load_in_blender.py from the new folder, then "
                              "press play."
                            : "Open an .xef recording first. The moving points are saved as one .ply "
                              "file per frame, ready for Blender.");
        }
        PopID();
    }
    if (section(twoKinects ? "Two Kinects, experimental (on)###pair" : "Two Kinects, experimental###pair",
                twoKinects)) {
        pairPanel();
    }
    if (section("Frame generation")) {
        PushID("fg");
        BeginDisabled(busy());
        float q = (GetContentRegionAvail().x - 4 * GetStyle().ItemSpacing.x) / 5;
        const char* N[] = { "Off", "2x", "3x", "4x", "5x" };
        for (int i = 0; i < 5; i++) {
            if (i) {
                SameLine();
            }
            if (accentButton(N[i], { q, 0 }, frameFactor == i + 1)) {
                setFrameFactor(i + 1);
            }
        }
        tooltip("Moves the points between sensor frames, so 30 fps becomes 60, 90, 120 or 150. Works on "
                "recordings, live view, video and NDI.");
        if (frameFactor > 1) {
            TextWrapped("Video is set to %d fps. Export every frame gives the cleanest result. Also "
                        "makes slow motion smoother.",
                        output.fps);
        }
        EndDisabled();
        PopID();
    }
}
