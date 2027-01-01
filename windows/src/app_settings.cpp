// Looks, presets and settings, and how they are stored.
#include "app.h"

// Keeps a copy of the look, so a change can be undone.
void App::rememberLook() {
    lookForUndo = look;
    extrasForUndo = extras;
    canUndo = true;
}

// Reads the saved presets from presets.txt.
void App::loadPresets() {
    presets.clear();
    std::istringstream i(plat::readText(presetsPath()));
    std::string l;
    while (std::getline(i, l)) {
        if (!l.empty() && l.back() == '\r') {
            l.pop_back();
        }
        if (l.size() > 2 && l[0] == '[') {
            presets.push_back({ l.substr(1, l.size() - 2), "" });
        } else if (!presets.empty() && l.find('=') != std::string::npos) {
            presets.back().body += l + "\n";
        }
    }
}

void App::storePresets() {
    std::string o;
    for (auto& m : presets) {
        o += "[" + m.name + "]\n" + m.body;
    }
    if (!plat::writeFile(presetsPath(), o.data(), o.size())) {
        showMessage("The preset could not be saved.", true);
    }
}

// Saves the current look as a preset, or updates the one with the same name.
int App::savePreset(std::string n, bool withCam) {
    for (auto& c : n) {
        if (c == '[' || c == ']' || (unsigned char)c < 32) {
            c = ' ';
        }
    }
    while (!n.empty() && n.back() == ' ') {
        n.pop_back();
    }
    while (!n.empty() && n[0] == ' ') {
        n.erase(0, 1);
    }
    if (n.empty()) {
        return -1;
    }
    std::ostringstream o;
    forEachSetting([&](const char* k, auto& x) {
        std::string s = k;
        if (s.rfind("look.", 0) == 0 || s.rfind("ex.", 0) == 0 || s == "msaa" ||
            (withCam && s.rfind("cam.", 0) == 0)) {
            o << s << '=' << x << '\n';
        }
    });
    int i = 0;
    while (i < (int)presets.size() && presets[i].name != n) {
        i++;
    }
    if (i == (int)presets.size()) {
        presets.push_back({ n, "" });
    }
    presets[i].body = o.str();
    storePresets();
    return i;
}

void App::addAfterimage() {
    if (hadAfterimage) {
        return;
    }
    hadAfterimage = true;
    for (auto& m : presets) {
        if (m.name == "Afterimage") {
            return;
        }
    }
    Look a = look;
    Extras e = extras;
    extras = Extras();
    applyBuiltInLook(9);
    savePreset("Afterimage", false);
    look = a;
    extras = e;
    canUndo = false;
}

void App::applyPreset(int i) {
    rememberLook();
    std::istringstream in(presets[i].body);
    std::string l;
    while (std::getline(in, l)) {
        size_t e = l.find('=');
        if (e != std::string::npos) {
            setSetting(l.substr(0, e), l.substr(e + 1));
        }
    }
    limitSettings();
    if (presets[i].body.find("cam.") != std::string::npos) {
        followCameraPath = false;
    }
}

// The looks that come with the app.
void App::applyBuiltInLook(int i) {
    rememberLook();
    Look n;
    n.mirror = look.mirror;
    n.offX = look.offX;
    n.offY = look.offY;
    n.edge = n.smooth = n.shade = n.edl = 0;
    n.zmin = .5f;
    n.zmax = 8;
    n.xmin = -6;
    n.xmax = 6;
    n.ymin = -5;
    n.ymax = 5;
    n.noGhost = false;
    n.flat = look.flat;
    n.sizeMode = kSizePixels;
    n.sizePx = 1;
    n.crisp = true;
    n.round = false;
    // everything below follows Kinect Studio's own shaders
    auto surf = [&] {
        n.surface = true;
        n.crisp = false;
    };
    if (i == 0) {
        n.color = kLookGrey; // raw: its grey point cloud, one hard pixel per sensor point, nothing filtered
    }
    if (i == 1) {
        n.color = kLookInfrared; // infrared points
    }
    // infrared on surface
    if (i == 2) {
        n.color = kLookInfrared;
        surf();
    }
    // color on surface
    if (i == 3) {
        n.color = kLookCamera;
        surf();
        n.noGhost = true;
    }
    if (i == 4) {
        n.color = kLookSolid; // plain white points
    }
    if (i == 5) {
        n.color = kLookRainbow; // color point cloud
    }
    // surface with normal
    if (i == 6) {
        n.color = kLookNormals;
        surf();
    }
    // body index
    if (i == 7) {
        n.color = kLookBodies;
        surf();
    }
    if (i == 8) {
        n = Look();
        n.mirror = look.mirror;
        n.flat = look.flat;
    }
    if (i == 9) { // Afterimage, which starts out under My presets: warm light on the nearest thing, dying
                  // into black
        n.color = kLookFade;
        n.solid[0] = 1;
        n.solid[1] = .955f;
        n.solid[2] = .9f;
        n.crisp = false;
        n.round = true;
        n.sizeMode = kSizeSurface;
        n.size = 1.35f;
        n.soft = .75f;
        n.smooth = .6f;
        n.zmin = .5f;
        n.fade = .65f;
        n.fadeAuto = true;
        n.shade = .85f;
        n.lightX = .9f;
        n.exposure = 1;
        n.fringe = 1.6f;
        n.trail = 0;
    }
    look = n;
}

// Every setting that is saved, with the name it has in the settings file.
// Do not change the names in quotes: old settings files and presets would stop loading.
template <class F>
void App::forEachSetting(F f) {
    f("look.color", look.color);
    f("look.sizeMode", look.sizeMode);
    f("look.size", look.size);
    f("look.sizeMm", look.sizeMm);
    f("look.sizePx", look.sizePx);
    f("look.points", look.points);
    f("look.soft", look.soft);
    f("look.density", look.density);
    f("look.scatter", look.scatter);
    f("look.round", look.round);
    f("look.opacity", look.opacity);
    f("look.solid[0]", look.solid[0]);
    f("look.solid[1]", look.solid[1]);
    f("look.solid[2]", look.solid[2]);
    f("look.bg[0]", look.bg[0]);
    f("look.bg[1]", look.bg[1]);
    f("look.bg[2]", look.bg[2]);
    f("look.gradNear[0]", look.gradNear[0]);
    f("look.gradNear[1]", look.gradNear[1]);
    f("look.gradNear[2]", look.gradNear[2]);
    f("look.gradFar[0]", look.gradFar[0]);
    f("look.gradFar[1]", look.gradFar[1]);
    f("look.gradFar[2]", look.gradFar[2]);
    f("look.turbo", look.turbo);
    f("look.exposure", look.exposure);
    f("look.contrast", look.contrast);
    f("look.saturation", look.saturation);
    f("look.irAmp", look.irAmp);
    f("look.irGamma", look.irGamma);
    f("look.surface", look.surface);
    f("look.crisp", look.crisp);
    f("look.flat", look.flat);
    f("ex.frustum", extras.frustum);
    f("ex.floor", extras.floor);
    f("ex.cube", extras.cube);
    f("ex.bodies", extras.bodies);
    f("ex.orient", extras.orient);
    f("ex.hands", extras.hands);
    f("ex.info", extras.info);
    f("recColor", recordColor);
    f("recIR", recordInfrared);
    f("recBody", recordBodies);
    f("showPanel", showPanel);
    f("showTime", showTimeline);
    f("tab", tab);
    f("theme", themeIndex);
    f("thBase[0]", themeBackground[0]);
    f("thBase[1]", themeBackground[1]);
    f("thBase[2]", themeBackground[2]);
    f("thText[0]", themeText[0]);
    f("thText[1]", themeText[1]);
    f("thText[2]", themeText[2]);
    f("thAccent[0]", themeAccent[0]);
    f("thAccent[1]", themeAccent[1]);
    f("thAccent[2]", themeAccent[2]);
    f("askName", askForName);
    f("followArea", followPatchSize);
    f("followSmooth", followSteadiness);
    f("ex.frustumC[0]", extras.frustumC[0]);
    f("ex.frustumC[1]", extras.frustumC[1]);
    f("ex.frustumC[2]", extras.frustumC[2]);
    f("ex.rayC[0]", extras.rayC[0]);
    f("ex.rayC[1]", extras.rayC[1]);
    f("ex.rayC[2]", extras.rayC[2]);
    f("ex.floorA[0]", extras.floorA[0]);
    f("ex.floorA[1]", extras.floorA[1]);
    f("ex.floorA[2]", extras.floorA[2]);
    f("ex.floorB[0]", extras.floorB[0]);
    f("ex.floorB[1]", extras.floorB[1]);
    f("ex.floorB[2]", extras.floorB[2]);
    f("ex.floorAlpha", extras.floorAlpha);
    f("ex.bodyC[0]", extras.bodyC[0]);
    f("ex.bodyC[1]", extras.bodyC[1]);
    f("ex.bodyC[2]", extras.bodyC[2]);
    f("ex.jointC[0]", extras.jointC[0]);
    f("ex.jointC[1]", extras.jointC[1]);
    f("ex.jointC[2]", extras.jointC[2]);
    f("ex.bodyOwn", extras.bodyOwn);
    f("ex.cubeMono", extras.cubeMono);
    f("look.edge", look.edge);
    f("look.smooth", look.smooth);
    f("look.shade", look.shade);
    f("look.edl", look.edl);
    f("look.lightX", look.lightX);
    f("look.gap", look.gap);
    f("look.fade", look.fade);
    f("look.fadeStart", look.fadeStart);
    f("look.fadeAuto", look.fadeAuto);
    f("look.fringe", look.fringe);
    f("look.trail", look.trail);
    f("look.trailMix", look.trailMix);
    f("look.zmin", look.zmin);
    f("look.zmax", look.zmax);
    f("look.xmin", look.xmin);
    f("look.xmax", look.xmax);
    f("look.ymin", look.ymin);
    f("look.ymax", look.ymax);
    f("look.offX", look.offX);
    f("look.offY", look.offY);
    f("look.mirror", look.mirror);
    f("look.people", look.people);
    f("look.hideUncolored", look.hideUncolored);
    f("look.noGhost", look.noGhost);
    f("out.res", output.res);
    f("out.fps", output.fps);
    f("out.quality", output.quality);
    f("out.enc", output.enc);
    f("camSmooth", cameraGlide);
    f("msaa", antialiasing);
    f("fine", finePoints);
    f("bigView", fullSizePreview);
    f("resBefore", sizeBeforeFine4K);
    f("cacheGB", readAheadGB);
    f("threads", readThreads);
    f("cam.yaw", camera.yaw);
    f("cam.pitch", camera.pitch);
    f("cam.dist", camera.dist);
    f("cam.fov", camera.fov);
    f("cam.roll", camera.roll);
    f("cam.target.x", camera.target.x);
    f("cam.target.y", camera.target.y);
    f("cam.target.z", camera.target.z);
    f("speed", speed);
    f("spin", autoOrbit);
    f("gen", frameFactor);
    f("panelW", panelWidth);
    f("timeH", timelineHeight);
    f("rotX", lockTilt);
    f("rotY", lockTurn);
    f("rotZ", lockRoll);
    f("posX", ignoreSideways);
    f("posY", ignoreHeight);
    f("posZ", ignoreDepth);
    f("accInVideo", accessoriesInVideo);
    f("ndiOut", ndiHeight);
    f("recAudio", recordSound);
    f("listenOn", listening);
    f("micGain", micBoost);
    f("listenVol", listenVolume);
    f("soundSync", soundDelayMs);
    f("videoType", videoType);
    f("hadAfterimage", hadAfterimage);
    f("clearBg", transparentVideo);
    f("clearImg", transparentImage);
    f("seqAxis", cloudAxis);
    f("room.margin", room.margin);
    f("room.clean", room.clean);
    f("specks", removeSpecks);
    f("speckSize", speckSize);
    f("pairShow", pairShow);
    f("pairFront", pairFront);
    f("pairPlace", pairPlace);
    f("pairDist", pairDist);
    f("pairTurn", pairTurn);
    f("pairTilt", pairTilt);
    f("pairRoll", pairRoll);
    f("pairX", pairX);
    f("pairY", pairY);
    f("pairZ", pairZ);
    f("uiScale", uiScale);
    f("dispTo", displayIndex);
    f("dispMode", displayMode);
    f("dispOn", displayOpen);
    f("dispFill", displayFill);
    f("dispAcc", displayAccessories);
    f("holdPos", holdPosition);
    f("imageJpg", imageAsJpg);
    f("sensorPick", sensorChoice);
    f("scanSet.size", scanSetup.size);
    f("scanSet.distance", scanSetup.distance);
    f("scanSet.side", scanSetup.side);
    f("scanSet.height", scanSetup.height);
    f("scanSet.detail", scanSetup.detail);
    f("scanSet.color", scanSetup.color);
    f("scanSet.still", scanSetup.still);
    f("scanLook", scanLook);
    f("scanFmt", scanFormat);
    f("scanSmooth", scanSmoothing);
    f("scanBig", scanMainPieceOnly);
    f("scanPoints", scanShowsPoints);
}

// Sets one setting from its saved name and value. Returns false for an unknown name.
bool App::setSetting(const std::string& k, const std::string& v) {
    bool hit = false;
    if (k == "mono") {
        if (v == "0") {
            setTheme(1);
        }
        return true;
    }
    // older presets counted per side
    if (k == "look.upsample") {
        int n = atoi(v.c_str());
        look.points = n * n;
        return true;
    }
    forEachSetting([&](const char* n, auto& x) {
        if (k == n) {
            std::istringstream(v) >> x;
            hit = true;
        }
    });
    return hit;
}

// Keeps every setting inside its allowed range.
void App::limitSettings() {
    tab = std::max(0, std::min(tab, 8));
    if (tab == kTabFollowOld) {
        tab = kTabCamera;
        followOpen = true;
    }
    output.res = std::max(0, std::min(output.res, (int)(sizeof kVideoSizes / sizeof *kVideoSizes) - 1));
    output.quality = std::max(0, std::min(output.quality, 2));
    panelWidth = std::max(14.f, std::min(panelWidth, 60.f));
    timelineHeight = std::max(4.4f, std::min(timelineHeight, 20.f));
    frameFactor = std::max(1, std::min(frameFactor, 5));
    ndiHeight = std::max(0, std::min(ndiHeight, 3));
    uiScale = std::max(70.f, std::min(uiScale, 200.f));
    videoType = std::max(0, std::min(videoType, 4));
    cloudAxis = std::max(0, std::min(cloudAxis, 1));
    room.clean = std::max(0, std::min(room.clean, 3));
    room.margin = std::max(1.f, std::min(room.margin, 50.f));
    speckSize = std::max(1.f, std::min(speckSize, 20.f));
    pairShow = std::max(0, std::min(pairShow, 2));
    pairFront = pairFront != 0;
    pairPlace = std::max(0, std::min(pairPlace, 3));
    displayMode = std::max(0, std::min(displayMode, 1));
    themeIndex = std::max(0, std::min(themeIndex, 7));
    micBoost = std::max(0.f, std::min(micBoost, 40.f));
    soundDelayMs = std::max(-500.f, std::min(soundDelayMs, 500.f));
    sensorChoice = std::max(0, std::min(sensorChoice, 2));
    scanSetup.detail = std::max(0, std::min(scanSetup.detail, 2));
    scanLook = std::max(0, std::min(scanLook, 2));
    scanFormat = std::max(0, std::min(scanFormat, 3));
    scanSmoothing = std::max(0, std::min(scanSmoothing, 10));
    ndiSize = std::max(0, std::min(ndiSize, 2));
    sizeBeforeFine4K = std::max(0, std::min(sizeBeforeFine4K, 6));
    {
        bool ok = false;
        for (int f : kFrameRates) {
            ok |= f == output.fps;
        }
        if (!ok) {
            output.fps = 30;
        }
    }
    look.points = std::max(1, std::min(look.points, 16));
    antialiasing = antialiasing >= 8 ? 8 : antialiasing >= 4 ? 4 : antialiasing >= 2 ? 2 : 1;
    readAheadGB = std::max(1, std::min(readAheadGB, 32));
    readThreads = std::max(1, std::min(readThreads, 32));
    speed = std::max(.1f, std::min(speed, 4.f));
}

std::string App::settingsAsText() {
    std::ostringstream o;
    forEachSetting([&](const char* n, auto& x) { o << n << '=' << x << '\n'; });
    return o.str();
}

void App::resetSettings() {
    rememberLook();
    stopFollowing();
    int keep = tab;
    std::istringstream i(factorySettings);
    std::string l;
    while (std::getline(i, l)) {
        size_t e = l.find('=');
        if (e != std::string::npos) {
            setSetting(l.substr(0, e), l.substr(e + 1));
        }
    }
    tab = keep;
    camera = Camera();
    followPan = V3();
    followCameraPath = false;
    looping = true;
    lockView = false;
    selectedLook = -1;
    renderer.zoom = 1;
    renderer.pan[0] = renderer.pan[1] = 0;
    renderer.resetTrail();
    limitSettings();
    xefFolder = videoFolder = plat::videosDir();
    sdkFolder.clear();
    chosenMic.clear();
    chosenSpeaker.clear();
    displayName.clear();
    saveDevices();
    audio.closeMic();
    audio.closeOut();
    closeSecond();
    for (const char* f : { "/recdir.txt", "/videodir.txt", "/sdkdir.txt" }) {
        plat::writeFile(plat::configDir() + f, "", 0);
    }
    if (mode == Mode::File) {
        frameCache.start(&recording, readThreads);
    }
    shownIndex = -1;
    showMessage("All settings are back to default. Your saved presets are still here.");
}

void App::saveDevices() {
    std::string o = "mic=" + chosenMic + "\nout=" + chosenSpeaker + "\ndisplay=" + displayName + "\n";
    plat::writeFile(devicesPath(), o.data(), o.size());
}

void App::loadDevices() {
    std::istringstream i(plat::readText(devicesPath()));
    std::string l;
    while (std::getline(i, l)) {
        if (!l.empty() && l.back() == '\r') {
            l.pop_back();
        }
        if (l.rfind("mic=", 0) == 0) {
            chosenMic = l.substr(4);
        }
        if (l.rfind("out=", 0) == 0) {
            chosenSpeaker = l.substr(4);
        }
        if (l.rfind("display=", 0) == 0) {
            displayName = l.substr(8);
        }
    }
}

// Reads the settings from last time.
void App::loadSettings() {
    factorySettings = settingsAsText();
    loadDevices();
    std::istringstream i(plat::readText(plat::configDir() + "/settings.txt"));
    std::string l;
    while (std::getline(i, l)) {
        size_t e = l.find('=');
        if (e != std::string::npos) {
            setSetting(l.substr(0, e), l.substr(e + 1));
        }
    }
    camera = Camera();
    loadPresets();
    addAfterimage();
    speed = 1;
    autoOrbit = 0;
    limitSettings();
    xefFolder = plat::readText(plat::configDir() + "/recdir.txt");
    videoFolder = plat::readText(plat::configDir() + "/videodir.txt");
    sdkFolder = plat::readText(plat::configDir() + "/sdkdir.txt");
    if (xefFolder.empty()) {
        xefFolder = plat::videosDir();
    }
    if (videoFolder.empty()) {
        videoFolder = plat::videosDir();
    }
    // version 1.0 defaults had a blue cast
    auto was = [](const float* v, float a, float b, float c) {
        return std::abs(v[0] - a) + std::abs(v[1] - b) + std::abs(v[2] - c) < .01f;
    };
    if (was(look.bg, .02f, .02f, .03f)) {
        look.bg[0] = look.bg[1] = look.bg[2] = 0;
    }
    if (was(look.solid, .85f, .92f, 1)) {
        look.solid[0] = look.solid[1] = look.solid[2] = 1;
    }
}

// Saves the settings for next time.
void App::saveSettings() {
    std::ostringstream o;
    forEachSetting([&](const char* n, auto& x) { o << n << '=' << x << '\n'; });
    std::string s = o.str();
    plat::writeFile(plat::configDir() + "/settings.txt", s.data(), s.size());
}
