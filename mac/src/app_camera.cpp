// The camera: paths, saved views, follow, mouse and keyboard.
#include "app.h"

// Every recording has its own camera path, kept in the app's settings folder.
void App::saveCameraPath() {
    if (mode != Mode::File || path.empty()) {
        return;
    }
    std::ostringstream o;
    for (auto& k : cameraKeys) {
        o << k.t << ' ' << k.c.target.x << ' ' << k.c.target.y << ' ' << k.c.target.z << ' ' << k.c.yaw << ' '
          << k.c.pitch << ' ' << k.c.dist << ' ' << k.c.fov << ' ' << k.c.roll << '\n';
    }
    std::string s = o.str();
    if (!s.empty() || plat::exists(keyPath())) {
        plat::writeFile(keyPath(), s.data(), s.size());
    }
}

void App::loadCameraPath() {
    cameraKeys.clear();
    std::istringstream i(plat::readText(keyPath()));
    CameraKey k;
    while (i >> k.t >> k.c.target.x >> k.c.target.y >> k.c.target.z >> k.c.yaw >> k.c.pitch >> k.c.dist >>
           k.c.fov >> k.c.roll) {
        cameraKeys.push_back(k);
    }
    followCameraPath = cameraKeys.size() > 1;
}

// Remembers the current camera at the current time.
void App::addCameraKey() {
    for (auto& k : cameraKeys) {
        if (std::abs(k.t - playhead) < .02) {
            k.c = camera;
            return;
        }
    }
    cameraKeys.push_back({ playhead, camera });
    std::sort(cameraKeys.begin(), cameraKeys.end(),
              [](const CameraKey& a, const CameraKey& b) { return a.t < b.t; });
    if (cameraKeys.size() == 2) {
        followCameraPath = true;
    }
}

// Where the camera is at time s, moving smoothly between the saved points.
Camera App::cameraOnPath(double s) {
    if (cameraKeys.empty()) {
        return camera;
    }
    if (s <= cameraKeys.front().t) {
        return cameraKeys.front().c;
    }
    if (s >= cameraKeys.back().t) {
        return cameraKeys.back().c;
    }
    int i = 0;
    while (cameraKeys[i + 1].t < s) {
        i++;
    }
    int n = (int)cameraKeys.size();
    double dt = cameraKeys[i + 1].t - cameraKeys[i].t;
    float u = (float)((s - cameraKeys[i].t) / dt), u2 = u * u, u3 = u2 * u;
    auto val = [](const Camera& c, int j) {
        const float v[8] = { c.target.x, c.target.y, c.target.z, c.yaw, c.pitch, c.dist, c.fov, c.roll };
        return v[j];
    };
    float r[8];
    for (int j = 0; j < 8; j++) { // cubic Hermite, monotone-limited so it never overshoots a key
        float a = val(cameraKeys[i].c, j), b = val(cameraKeys[i + 1].c, j);
        auto slope = [&](int k) {
            if (k <= 0 || k >= n - 1) {
                return 0.f;
            }
            float d0 = (float)((val(cameraKeys[k].c, j) - val(cameraKeys[k - 1].c, j)) /
                               (cameraKeys[k].t - cameraKeys[k - 1].t)),
                  d1 = (float)((val(cameraKeys[k + 1].c, j) - val(cameraKeys[k].c, j)) /
                               (cameraKeys[k + 1].t - cameraKeys[k].t));
            return d0 * d1 <= 0 ? 0.f : 2 * d0 * d1 / (d0 + d1);
        };
        r[j] = (2 * u3 - 3 * u2 + 1) * a + (u3 - 2 * u2 + u) * (float)dt * slope(i) + (3 * u2 - 2 * u3) * b +
            (u3 - u2) * (float)dt * slope(i + 1);
    }
    Camera c;
    c.target = { r[0], r[1], r[2] };
    c.yaw = r[3];
    c.pitch = r[4];
    c.dist = r[5];
    c.fov = r[6];
    c.roll = r[7];
    return c;
}

void App::setView(float yaw, float pitch) {
    float b = std::round(camera.yaw / 360) * 360;
    camera = Camera();
    camera.yaw = b + yaw;
    camera.pitch = pitch;
    followPan = V3();
    followCameraPath = false;
}

// Saved views are kept in views.txt.
void App::loadViews() {
    savedViews.clear();
    std::istringstream i(plat::readText(viewsPath()));
    Camera c;
    while (savedViews.size() < 20 &&
           i >> c.target.x >> c.target.y >> c.target.z >> c.yaw >> c.pitch >> c.dist >> c.fov >> c.roll) {
        savedViews.push_back(c);
    }
}

void App::storeViews() {
    std::ostringstream o;
    for (auto& c : savedViews) {
        o << c.target.x << ' ' << c.target.y << ' ' << c.target.z << ' ' << c.yaw << ' ' << c.pitch << ' '
          << c.dist << ' ' << c.fov << ' ' << c.roll << '\n';
    }
    std::string s = o.str();
    plat::writeFile(viewsPath(), s.data(), s.size());
}

// Moves the camera to another view, easing instead of jumping.
void App::flyTo(Camera c) {
    stopFollowing();
    followCameraPath = false;
    c.yaw += std::round((camera.yaw - c.yaw) / 360) * 360;
    camera = c;
}

// Flips left and right when the mirror setting is on.
V3 App::mirrored(V3 p) const {
    if (look.mirror) {
        p.x = -p.x;
    }
    return p;
}

// From a 3D point to its place on screen. Returns false when it cannot be seen.
bool App::projectDisplayed(V3 p, float& sx, float& sy, float& depth) {
    float m[16];
    shownCamera.matrix(viewportW / viewportH, m);
    float x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
          w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
    if (w <= .05f) {
        return false;
    }
    sx = viewportX + (x / w * .5f + .5f) * viewportW;
    sy = viewportY + (.5f - y / w * .5f) * viewportH;
    depth = w;
    return true;
}

// Finds the 3D point under the mouse. Returns false when there is nothing there.
bool App::pointUnderMouse(float mx, float my, V3& out) {
    if (!currentFrame || !currentFrame->data[kDepth]) {
        return false;
    }
    const Calib& c = calib();
    float best = 1e9f;
    bool hit = false;
    const uint8_t* d = currentFrame->data[kDepth];
    for (int i = 0; i < DW * DH; i++) {
        uint16_t z;
        memcpy(&z, d + i * 2, 2);
        if (!z) {
            continue;
        }
        V3 p{ c.ray[i * 2] * z * .001f, c.ray[i * 2 + 1] * z * .001f, z * .001f };
        if (p.z < look.zmin || p.z > look.zmax) {
            continue;
        }
        float x, y, w;
        if (!project(p, x, y, w)) {
            continue;
        }
        float e = std::hypot(x - mx, y - my);
        if (e > 14) {
            continue;
        }
        float s = w + e * .02f;
        if (s < best) {
            best = s;
            out = p;
            hit = true;
        }
    }
    return hit;
}

// Starts following a clicked spot, or a head.
void App::startFollowing(V3 p, bool head) {
    picking = false;
    headMsg = false;
    followingHead = head;
    following = true;
    followLost = false;
    followPan = V3();
    followStart = ignoredMoveOrigin = shownCamera.target;
    followBlend = 0;
    followEased1 = followEased2 = steadyPose * p;
    if (mode == Mode::File) {
        if (recording.indexing()) {
            following = false;
            showMessage("The recording is still being scanned. Try again in a moment.", true);
            return;
        }
        trackJob.start(&recording, calib(), std::max(0, shownIndex), p, followPatchSize, head);
    } else if (currentFrame && !head) {
        if (!liveTracker.start((const uint16_t*)currentFrame->data[kDepth],
                               (const uint16_t*)currentFrame->data[kIR], calib(), p, followPatchSize)) {
            following = false;
            showMessage("There is not enough depth data at that spot. Try another one.", true);
        }
    }
}

void App::stopFollowing() {
    following = picking = false;
    trackJob.stop();
}

void App::followNearestHead() {
    headMsg = false;
    FramePtr f = currentFrame;
    if (mode == Mode::File && shownIndex >= 0) {
        f = recording.load(shownIndex, 1u << kDepth | 1u << kSkel);
    }
    if (f && f->data[kSkel]) {
        BodyFrameRec b;
        memcpy(&b, f->data[kSkel], sizeof b);
        int i = nearestBody(b, toDisplayed(shownCamera.target));
        if (i >= 0) {
            startFollowing({ b.body[i].pos[3].x, b.body[i].pos[3].y, b.body[i].pos[3].z }, true);
            return;
        }
    }
    headMsg = true;
}

// Follows the spot in the live picture, one frame at a time.
void App::followLive(const Frame& f, float dt) {
    if (!following || mode != Mode::Live) {
        return;
    }
    V3 p = followEased1;
    if (followingHead) {
        followLost = true;
        if (f.data[kSkel]) {
            BodyFrameRec b;
            memcpy(&b, f.data[kSkel], sizeof b);
            int i = nearestBody(b, liveFollowPoint);
            if (i >= 0) {
                liveFollowPoint = { b.body[i].pos[3].x, b.body[i].pos[3].y, b.body[i].pos[3].z };
                followLost = false;
            }
        }
    } else if (f.data[kDepth]) {
        followLost =
            !liveTracker.step((const uint16_t*)f.data[kDepth], (const uint16_t*)f.data[kIR], calib());
        liveFollowPoint = liveTracker.pos();
    }
    (void)p;
    (void)dt;
}

// Moves the camera along with the followed spot. snap skips the easing.
void App::moveCameraToFollow(float dt, bool snap) {
    if (!following) {
        return;
    }
    V3 p;
    if (mode == Mode::File) {
        std::function<V3(int, V3)> turn = [this](int k, V3 q) {
            Pose m;
            return motionJob.frame(k, m) ? movementToUndo(m) * q : steadyPose * q;
        };
        if (!trackJob.at(recording, playhead, followSteadiness, p, gimbal() ? &turn : nullptr)) {
            return;
        }
        followLost = trackJob.finished() && !trackJob.sureAt(recording.frameAt(playhead));
    } else {
        float k = followSteadiness <= .01f ? 1 : 1 - std::exp(-dt / (followSteadiness * .3f));
        followEased1 = followEased1 + (steadyPose * liveFollowPoint - followEased1) * k;
        followEased2 = followEased2 + (followEased1 - followEased2) * k;
        p = followEased2;
    }
    followPoint = p;
    V3 g = mirrored(p) + followPan;
    if (ignoreSideways) {
        g.x = ignoredMoveOrigin.x + followPan.x;
    }
    if (ignoreHeight) {
        g.y = ignoredMoveOrigin.y + followPan.y;
    }
    if (ignoreDepth) {
        g.z = ignoredMoveOrigin.z + followPan.z;
    }
    followBlend = snap ? 1 : std::min(1.f, followBlend + dt / .7f);
    float s = followBlend * followBlend * (3 - 2 * followBlend);
    shownCamera.target = followStart + (g - followStart) * s;
    camera.target = shownCamera.target;
}

// Draws the marker on the followed spot. It is only on screen, never in the video.
void App::drawFollowMarks(ImDrawList* d) {
    auto ring = [&](float x, float y, float r, ImU32 c) {
        d->AddCircle({ x, y }, r, IM_COL32(0, 0, 0, 160), 40, 3.5f);
        d->AddCircle({ x, y }, r, c, 40, 1.6f);
    };
    float x, y, w, u = viewportH / 2 / std::tan(shownCamera.fov * .0087266f);
    d->PushClipRect({ viewportX, viewportY }, { viewportX + viewportW, viewportY + viewportH }, true);
    if (picking) {
        ImVec2 m = ImGui::GetIO().MousePos;
        V3 p;
        float r = pointUnderMouse(m.x, m.y, p) && project(p, x, y, w) ? followPatchSize * u / w : 14;
        ring(m.x, m.y, r, IM_COL32_WHITE);
    } else if (following && !busy() && projectDisplayed(mirrored(followPoint), x, y, w)) {
        float r = (followingHead ? .12f : followPatchSize) * u / w;
        ring(x, y, std::max(6.f, r), followLost ? IM_COL32(255, 150, 130, 255) : accentColor());
        d->AddCircleFilled({ x, y }, 2.5f, IM_COL32_WHITE);
    }
    d->PopClipRect();
}

void App::setRangeStart() {
    rangeStart = playhead;
    if (rangeEnd >= 0 && rangeEnd <= rangeStart) {
        rangeEnd = -1;
    }
}

void App::setRangeEnd() {
    if (playhead > rangeStart) {
        rangeEnd = playhead;
    }
}

// Everything the mouse and keyboard do in the view.
void App::handleInput(bool hover, float viewH, float dt) {
    using namespace ImGui;
    auto& io = GetIO();
    if (exporting || exportingClouds) {
        return;
    }
    V3 tBefore = camera.target;
    static bool grab = false;
    bool any = io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2];
    if (!any) {
        grab = false;
    } else if (hover && (IsMouseClicked(0) || IsMouseClicked(1) || IsMouseClicked(2))) {
        grab = true;
    }
    bool touched = false;
    static bool rc = false;
    if (hover && IsMouseClicked(1)) {
        rc = true;
    }
    if (rc && IsMouseReleased(1)) {
        rc = false;
        if (io.MouseDragMaxDistanceSqr[1] < 25 && !picking) {
            openViewMenu = true;
            menuIsOnPoint = (mode == Mode::File || mode == Mode::Live) && !look.flat &&
                pointUnderMouse(io.MousePos.x, io.MousePos.y, menuPoint);
        }
    }
    if (full && !showInterface && !picking && !io.WantTextInput && IsKeyPressed(ImGuiKey_Escape, false)) {
        fullscreen();
        showInterface = true;
    }
    if (look.flat && mode != Mode::Cloud) {
        if (grab) {
            renderer.pan[0] += io.MouseDelta.x / viewH;
            renderer.pan[1] += io.MouseDelta.y / viewH;
        }
        if (hover && io.MouseWheel) {
            renderer.zoom = std::max(.2f, std::min(20.f, renderer.zoom * std::pow(1.13f, io.MouseWheel)));
        }
        if (IsKeyPressed(ImGuiKey_R, false) && !io.WantTextInput) {
            renderer.pan[0] = renderer.pan[1] = 0;
            renderer.zoom = 1;
        }
    }
    bool d3 = (!look.flat || mode == Mode::Cloud) && !lockView;
    if (d3 && hover && IsMouseDoubleClicked(0) && io.KeyCtrl) {
        if (following) {
            stopFollowing();
        }
        grab = false;
    } else if (d3 && hover && (picking ? IsMouseClicked(0) : IsMouseDoubleClicked(0)) &&
               (mode == Mode::File || mode == Mode::Live)) {
        V3 p;
        if (pointUnderMouse(io.MousePos.x, io.MousePos.y, p)) {
            startFollowing(p, false);
            grab = false;
        }
    }
    if (picking && IsKeyPressed(ImGuiKey_Escape, false)) {
        picking = false;
    }
    if (d3 && grab && (io.MouseDelta.x || io.MouseDelta.y)) {
        touched = true;
        if ((io.MouseDown[0] || io.MouseDown[2]) && !io.KeyShift) {
            camera.yaw -= io.MouseDelta.x * .3f;
            camera.pitch = std::max(-89.f, std::min(89.f, camera.pitch + io.MouseDelta.y * .3f));
        } else {
            V3 r, u;
            camera.axes(r, u);
            float s = 2 * camera.dist * std::tan(camera.fov * .0087266f) / viewH;
            camera.target = camera.target - r * (io.MouseDelta.x * s) + u * (io.MouseDelta.y * s);
        }
    }
    if (d3 && hover && io.MouseWheel) {
        touched = true;
        float d = camera.dist * std::pow(.88f, io.MouseWheel);
        if (d < .15f) {
            camera.target = camera.target + camera.forward() * (.15f - d + .02f);
            d = .15f;
        }
        camera.dist = std::min(d, 20.f);
    }
    if (!io.WantTextInput) {
        V3 r, u, f = camera.forward(), m;
        camera.axes(r, u);
        float s = dt * (io.KeyShift ? 2.5f : .8f);
        const bool walk = !kOnMac || !io.KeyCtrl; // on a Mac, Cmd with a letter is a shortcut
        if (walk && IsKeyDown(ImGuiKey_W)) {
            m = m + f;
        }
        if (walk && IsKeyDown(ImGuiKey_S)) {
            m = m - f;
        }
        if (IsKeyDown(ImGuiKey_D)) {
            m = m + r;
        }
        if (IsKeyDown(ImGuiKey_A)) {
            m = m - r;
        }
        if (walk && IsKeyDown(ImGuiKey_E)) {
            m = m + u;
        }
        if (walk && IsKeyDown(ImGuiKey_Q)) {
            m = m - u;
        }
        if (d3 && dot(m, m) > 0) {
            touched = true;
            camera.target = camera.target + m * s;
        }
        auto command = [&](ImGuiKey k) {
            return kOnMac && io.KeyCtrl && IsKeyPressed(k, false);
        };
        if (IsKeyPressed(ImGuiKey_F9, false) || command(ImGuiKey_R)) {
            toggleRecording();
        }
        if ((IsKeyPressed(ImGuiKey_F10, false) || command(ImGuiKey_E)) && mode == Mode::Live) {
            if (xefOn()) {
                stopXef();
            } else {
                startXef();
            }
        }
        if (IsKeyPressed(ImGuiKey_Tab, false)) {
            showInterface = !showInterface;
        }
        if (IsKeyPressed(ImGuiKey_N, false)) {
            showPanel = !showPanel;
        }
        if (IsKeyPressed(ImGuiKey_T, false)) {
            showTimeline = !showTimeline;
        }
        if (IsKeyPressed(ImGuiKey_L, false)) {
            lockView = !lockView;
        }
        if (d3 && walk && IsKeyPressed(ImGuiKey_R, false)) {
            resetCamera();
        }
        if (io.KeyCtrl) {
            if (IsKeyPressed(ImGuiKey_0, false)) {
                uiScale = 100;
            }
            if (IsKeyPressed(ImGuiKey_Equal) || IsKeyPressed(ImGuiKey_KeypadAdd)) {
                uiScale = std::min(200.f, uiScale + 10);
            }
            if (IsKeyPressed(ImGuiKey_Minus) || IsKeyPressed(ImGuiKey_KeypadSubtract)) {
                uiScale = std::max(70.f, uiScale - 10);
            }
        }
        if (IsKeyPressed(ImGuiKey_F11, false) || command(ImGuiKey_F)) {
            fullscreen();
        }
        if ((IsKeyPressed(ImGuiKey_F12, false) || command(ImGuiKey_S)) && !exporting) {
            wantImage = quickSnapshot = true;
        }
        if (mode == Mode::File) {
            if (IsKeyPressed(ImGuiKey_Space, false)) {
                playing = !playing;
            }
            if (IsKeyPressed(ImGuiKey_K, false)) {
                addCameraKey();
            }
            if (IsKeyPressed(ImGuiKey_I, false)) {
                setRangeStart();
            }
            if (IsKeyPressed(ImGuiKey_O, false)) {
                setRangeEnd();
            }
        }
    }
    if (following) {
        followPan = followPan + (camera.target - tBefore);
    }
    camera.yaw -= autoOrbit * dt;
    if (touched && followCameraPath) {
        followCameraPath = false; // grabbing the view takes over from the path
    }
}

// Lets the shown camera glide towards the real one, so moves look smooth.
void App::easeCamera(float dt) {
    if (followCameraPath && cameraKeys.size() > 1 && mode == Mode::File) {
        shownCamera = camera = cameraOnPath(playhead);
        moveCameraToFollow(dt, false);
        return;
    }
    float k = cameraGlide <= .001f ? 1 : 1 - std::exp(-dt / cameraGlide);
    auto L = [k](float& a, float b) {
        a += (b - a) * k;
    };
    V3 g = camera.target;
    L(shownCamera.target.x, g.x);
    L(shownCamera.target.y, g.y);
    L(shownCamera.target.z, g.z);
    L(shownCamera.yaw, camera.yaw);
    L(shownCamera.pitch, camera.pitch);
    L(shownCamera.dist, camera.dist);
    L(shownCamera.fov, camera.fov);
    L(shownCamera.roll, camera.roll);
    moveCameraToFollow(dt, false);
}
