// The whole app in one class. What it does is spread over the app_*.cpp and ui_*.cpp files, one topic each.
#pragma once
#include "gl.h"
#include "render.h"
#include "ndi.h"
#include "version.h"
#include "scan.h"
#include "audio.h"
#include <zlib.h>
#include <chrono>
#include "recorder.h"
#include "overlay.h"
#include "track.h"
#include "room.h"
#include "pair.h"
#include "specks.h"
#include "sequence.h"
#if defined(KAR_MAC) && !defined(GLFW_INCLUDE_NONE)
#define GLFW_INCLUDE_NONE // gl_mac.h already has OpenGL
#endif
#include <GLFW/glfw3.h>
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <algorithm>
#include <cstring>
#include <sstream>

// Shortcuts as they are written in menus. Mac keyboards keep the F keys for the system.
#ifdef KAR_MAC
#define KEY_VIDEO "Cmd+R"
#define KEY_XEF "Cmd+E"
#define KEY_FULL "Cmd+F"
#define KEY_PHOTO "Cmd+S"
#define KEY_MOD "Cmd"
#define SOUND_DEFAULT "Mac default"
#define NO_ENCODER "No working video encoder. Run install.sh again to get ffmpeg."
constexpr bool kOnMac = true;
#else
#define KEY_VIDEO "F9"
#define KEY_XEF "F10"
#define KEY_FULL "F11"
#define KEY_PHOTO "F12"
#define KEY_MOD "Ctrl"
#define SOUND_DEFAULT "Windows default"
#define NO_ENCODER "No working video encoder. Keep ffmpeg.exe in the same folder as " APP_EXE "."
constexpr bool kOnMac = false;
#endif

enum class Mode { None, File, Cloud, Live };

// These numbers are stored in the settings and presets, so their order must never change.
enum LookColor {
    kLookCamera,
    kLookGradient,
    kLookInfrared,
    kLookSolid,
    kLookBodies,
    kLookGrey,
    kLookRainbow,
    kLookNormals,
    kLookFade
};

enum PointSizeMode { kSizeSurface, kSizeMillimetres, kSizePixels };

enum SidebarTab {
    kTabLook,
    kTabAdjust,
    kTabCamera,
    kTabFollowOld,
    kTabAccessories,
    kTabOutput,
    kTabSystem,
    kTabTools,
    kTabSettings
};

enum VideoType { kMp4, kMov, kMkv, kProRes, kPngPictures };

enum DisplayMode { kCloneView, kMoveView };

enum PairShow { kShowBoth, kShowKinectV2, kShowKinect360 };

// Steps of the two countdowns in the Tools tab.
enum LearnStep { kLearnIdle, kLearnCountdown, kLearnLooking };

enum LineUpStep { kLineUpIdle, kLineUpCountdown, kLineUpWatching };

struct CameraKey {
    double t;
    Camera c;
};

struct Output {
    int res = 0, fps = 30, quality = 1, enc = 0;
};

inline const struct {
    const char* n;
    int w, h;
} kVideoSizes[] = { { "1080p  1920 x 1080", 1920, 1080 },       { "4K  3840 x 2160", 3840, 2160 },
                    { "2K  2560 x 1440", 2560, 1440 },          { "Vertical 1080 x 1920", 1080, 1920 },
                    { "Vertical 4K  2160 x 3840", 2160, 3840 }, { "Square  2160 x 2160", 2160, 2160 },
                    { "720p  1280 x 720", 1280, 720 } };

inline const char* const kVideoSizeShort[] = { "1080p", "4K", "2K", "Tall", "Tall 4K", "Square", "720p" };
inline const int kVideoSizeOrder[] = { 6, 0, 2, 1, 3, 4, 5 };
inline const int kFrameRates[] = { 24, 25, 30, 60, 90, 120, 150 };
inline const int kEncoderQuality[] = { 26, 20, 15 };

inline const char kVideoTypeNames[] =
    "MP4, works everywhere\0MOV, for editing on a Mac\0MKV, survives a crash\0ProRes "
    "4444, transparent\0PNG pictures, transparent\0";

// What the windows ask of OpenGL. Every window that shares pictures must ask for the same.
void glContextHints();

struct App {

    // window, drawing and sources
    GLFWwindow* window = nullptr;
    Renderer renderer;
    Recorder recorder;
    EncoderList encoders;
    XefFile recording;
    FrameCache frameCache;
    LiveKinect live;
    Mode mode = Mode::None;
    std::string path, message, savedFile;
    bool messageIsError = false;

    // look and settings panel
    Look look, lookForUndo;
    bool canUndo = false;
    int selectedLook = -1;
    int tab = kTabLook;
    bool showInterface = true, askForName = true, lockView = false;
    std::string videoFolder, sdkFolder;

    // the box that names a new recording; moving to another drive happens on a thread
    std::vector<std::string> filesToName;
    bool nameBoxIsNew = true;
    char newName[200] = "";
    std::string newFolder, moveFrom, moveTo;
    bool moving = false, moveWorked = false;
    std::atomic<bool> moveDone{ false };
    std::thread moveThread;

    // following a spot or a head
    bool following = false, picking = false, followingHead = false, followLost = false, headMsg = false;
    float followPatchSize = .15f, followSteadiness = .8f, followBlend = 0, viewportX = 0, viewportY = 0,
          viewportW = 16, viewportH = 9;
    V3 followPan, followStart, followPoint, followEased1, followEased2, liveFollowPoint;
    TrackJob trackJob;
    PatchTracker liveTracker;
    Extras extrasForUndo;

    // the user's own presets
    struct Preset {
        std::string name, body;
    };

    std::vector<Preset> presets;
    char presetName[48] = "";
    bool presetIncludesCamera = false;
    int presetToDelete = -1;

    // what is on screen now
    Extras extras;
    Overlay overlay;
    FramePtr currentFrame;
    Output output;
    Camera camera, shownCamera;
    float cameraGlide = .12f, autoOrbit = 0;
    bool showPanel = true, showTimeline = true, full = false;

    // playback
    double playhead = 0, rangeStart = 0, rangeEnd = -1;
    bool playing = true, looping = true;
    float speed = 1;
    int shownIndex = -1;
    unsigned shownKinds = 0;
    bool buffering = false;

    // camera moves
    std::vector<CameraKey> cameraKeys;
    bool followCameraPath = false;
    std::vector<Camera> savedViews;

    // sound
    Audio audio;
    bool recordSound = false, listening = false;
    float micBoost = 0, listenVolume = 80, soundDelayMs = 60;
    std::string chosenMic, chosenSpeaker;
    std::shared_ptr<Audio::Take> videoSound, xefSound;
    double xefSoundZero = 0;
    bool soundIsFromFile = false;
    plat::Process soundJob;
    std::string soundJobVideo, soundJobTemp, soundJobWav, soundJobMessage;
    bool soundJobOwnsWav = false;
    double micRetry = 0, speakerRetry = 0;

    // interface and file type
    float uiScale = 100;
    int videoType = 0;

    // second display
    GLFWwindow* secondWindow = nullptr;
    int displayIndex = -1, displayMode = kCloneView;
    bool displayOpen = false, displayFill = true, displayAccessories = false;
    std::string displayName;
    float secondWheel = 0;
    bool secondWantsClose = false, secondWantsFullscreen = false;

    // NDI
    NdiOut ndi;
    int ndiHeight = 2;

    // holding the picture steady when the Kinect itself moves
    bool gpuReady = false;
    MotionTracker liveMotion;
    MotionJob motionJob;
    Pose steadyPose, sensorPose, gimbalReference;
    bool holdPosition = false, gimbalLost = false, gimbalWas = false;

    // 3D scanning
    Scanner scanner;
    ScanSetup scanSetup;
    int scanLook = 0, nextScanFrame = -1, scanFormat = 0, scanSmoothing = 3, sensorChoice = 0,
        tiltDegrees = 0;
    bool scanMainPieceOnly = true, scanShowsPoints = true;
    float scanBox[4] = {};
    int ndiSize = 1;
    bool ndiMissing = false;

    // generated frames
    int frameFactor = 1, nextIndex = -1, liveCount = 0, generatedStep = 0;
    double liveAt = 0;
    FramePtr nextLiveFrame, currentLiveFrame, nextFrame;

    // panel sizes, in letters, so they follow the interface size
    float panelWidth = 23, timelineHeight = 5.6f;

    // axes of the sensor's own movement that are held still or ignored
    bool lockTilt = false, lockTurn = false, lockRoll = false, ignoreSideways = false, ignoreHeight = false,
         ignoreDepth = false;
    V3 ignoredMoveOrigin;
    bool followOpen = false, accessoriesInVideo = false, openViewMenu = false, menuIsOnPoint = false;
    V3 menuPoint;

    // picture quality and speed
    bool finePoints = false, fullSizePreview = false;
    int sizeBeforeFine4K = 0;
    int antialiasing = 4, readAheadGB = 2, readThreads = 8;

    // calibration: the file's own first, then a connected Kinect's, then a typical one
    bool haveOwnCalib = false, haveFileCalib = false, fileCalibTried = false;
    Calib typicalCalib, ownCalib, fileCalib;
    const Frame* liveShown = nullptr;
    FramePtr liveFrame;

    // .xef recording
    std::string xefFolder, xefPath, xefMsg;
    plat::Process sdkRecorder, converter;
    bool sdkRecording = false, sdkStopping = false, sdkUnavailable = kOnMac, recordRaw = false,
         recordColor = true, recordInfrared = true, recordBodies = true;
    double xefStarted = 0, xefSeconds = 0, xefBytes = 0, nextLogRead = 0;
    std::string lastXef, convertedFile;

    // export
    bool exporting = false;
    long long exportedFrames = 0, framesToExport = 0;
    double recordingStarted = 0;
    long long framesSent = 0;
    bool recordingIsLate = false;

    // background removal (one per Kinect)
    Room room, secondRoom;
    int learnStep = kLearnIdle;
    double learnTime = 0;
    const Frame *learnedFrame = nullptr, *learnedFrame2 = nullptr;
    bool roomFile = false;

    // floating specks (one filter per Kinect)
    SpeckFilter specks, secondSpecks;
    bool removeSpecks = false;
    float speckSize = 4;

    // two Kinects
    LiveKinect secondLive;
    XefFile secondRecording;
    FrameCache secondCache;
    Calib secondCalib;
    bool twoKinects = false, pairChanged = false, haveSecondCalib = false;
    int pairShow = kShowBoth, pairFront = 0, pairPlace = 0;
    float pairDist = 3, pairTurn = 180, pairTilt = 0, pairRoll = 0, pairX = 0, pairY = 0, pairZ = 3,
          pairShiftMs = 0;
    double pairOffset = 0;
    int secondShownIndex = -1;
    unsigned secondShownKinds = 0;
    const Frame* secondLiveShown = nullptr;
    FramePtr secondFrame;
    Pose steadyPoseV2, secondPose;
    BodyMatch bodyMatch;
    int lineUpStep = kLineUpIdle;
    double lineUpTime = 0;
    std::string lineUpMessage;
    std::string secondXefPath, pairPath;

    // point cloud sequence
    CloudWriter cloudWriter;
    bool exportingClouds = false;
    long long writtenClouds = 0, cloudsToWrite = 0;
    int cloudAxis = 0;
    std::string cloudFolder;

    // transparent video and disk speed
    bool transparentVideo = true, transparentImage = false;
    float diskSpeed = 0;
    uint64_t lastBytesRead = 0;
    double lastSpeedCheck = 0;
    bool calibIsFrom360 = false;

    std::string calibPath() { return plat::configDir() + "/kinect_calibration.bin"; }

    std::string keyPath();
    void showMessage(const std::string& s, bool bad = false);

    double playbackEnd() {
        return rangeEnd < 0 ? recording.duration() : std::min(rangeEnd, recording.duration());
    }

    bool busy() { return recorder.active() || !soundJobVideo.empty() || exportingClouds; }

    const Calib& calib() {
        return mode == Mode::File && haveFileCalib ? fileCalib : haveOwnCalib ? ownCalib : typicalCalib;
    }

    void applyCalib();
    // Kinect Studio recordings carry the calibration of the sensor that made them: always prefer that.
    void findCalib();
    unsigned neededStreams();
    unsigned recordedStreams();
    void closeSource();
    void open(const std::string& p);

    // ---- Kinect SDK helpers ----
    std::string sdkDir();
    // Raw .xrf files and compressed color need Microsoft's own decoder, KSConvert, which ships with the SDK.
    void convert(const std::string& p, bool color);
    void pollConverter();

    bool xefOn() { return sdkRecording || live.writer.active(); }

    std::string sdkLog() { return plat::configDir() + "/xefrecorder.log"; }

    void startXef();
    void startBuiltInRecorder();
    void stopXef(bool wait = false);
    void sdkRecorderEnded(int code);
    void pollXefRecording();

    // ---- background removal ----
    std::string roomPath(int k) { return plat::configDir() + (k ? "/room_360.bin" : "/room.bin"); }

    // redraw the current frame with new settings
    void redrawCurrentFrame();
    void startLearningRoom();
    void pollRoomLearning();
    // From a recording: the whole range (people move around in it), or a moment when the room is empty.
    void learnRoomFromRecording(bool whole);
    void forgetRoom();

    // ---- two Kinects: a Kinect v2 with a Kinect 360 ----
    bool secondIsPresent = true; // the second recording covers this moment
    // Kinect 360 -> Kinect v2
    Pose secondToFirst() const;
    void setSecondPose(const Pose& p);
    void placeSecondKinect();
    void connectBothKinects();
    // kept, but switched off: the Kinect may have moved since
    void loadRooms();
    void closePair();
    void savePair(const std::string& p);
    // X.xef and X_Kinect360.xef belong together when X.pair is there too.
    void openPair(const std::string& p);
    void showSecondFrame(const FramePtr& f, bool jump);
    void updateSecondFromFile(bool wait);
    void updateSecondLive();
    // Lining up: one person moves in front of both Kinects, and their joints are matched.
    void lineUpWithBody(const Frame& b);

    // ---- looks, named after Kinect Studio's plugins ----
    void rememberLook();

    // The user's own presets: every look and accessory setting, optionally the camera too. Stored as text in
    // presets.txt.
    std::string presetsPath() { return plat::configDir() + "/presets.txt"; }

    void loadPresets();
    void storePresets();
    int savePreset(std::string n, bool withCam);
    // Afterimage is an ordinary preset that comes with the app: it can be updated or deleted like any other.
    bool hadAfterimage = false;
    void addAfterimage();
    void applyPreset(int i);
    void applyBuiltInLook(int i);
    void connectKinect();

    // ---- camera path ----
    void saveCameraPath();
    void loadCameraPath();
    void addCameraKey();
    Camera cameraOnPath(double s);
    // Kinect Studio's views: 2 m from a point 2 m in front of the sensor, 57.3 degree lens. Front is
    // therefore exactly what the sensor saw.
    void setView(float yaw, float pitch);

    // ---- sound ----
    // an opened recording that has its own sound
    bool ownSound() const { return mode == Mode::File && audio.track(); }

    void pollSound();
    static std::string withEnding(const std::string& p, const char* e);
    static std::string soundFileFor(const std::string& p);
    void startXefSound();
    void finishXefSound(bool keep);
    static const char* videoEnding(int i);
    // The picture is encoded first; the sound is added to the finished file without touching the picture
    // again.
    bool addSound(const std::string& video, const std::string& wav, double late, double secs, bool own);
    void pollSoundJob();
    bool soundJobAsksName = false;
    static bool removeFile(const std::string& p);

    // ---- a second display ----
    struct Screen {
        GLFWmonitor* m;
        std::string name, label;
        int x, y, w, h;
    };

    static std::vector<Screen> screens();
    void closeSecond();
    void openSecond();
    // Orbit, pan and zoom work in the second window as well.
    void secondInput();
    void drawSecond();
    void popOutView();
    // Fills whichever display the popped-out window is on, and back.
    void toggleSecondFullscreen();
    // A small pop-out button in the corner of the viewport, faint until the mouse is near.
    void popOutButton(float x, float y, float w);

    bool viewIsElsewhere() const { return secondWindow && displayMode == kMoveView; }

    // ---- recording ----
    std::string nextVideo;
    std::string nextVideoName();
    bool startRecorder(const std::string& path_);
    void toggleRecording();
    void beginExport(const std::string& p);
    void finishRecorderIfDone();

    // ---- per-frame work ----
    void useFrame(const FramePtr& f);
    // Distance to the nearest real subject, eased from frame to frame so the light does not flicker.
    void measureNearest(const uint8_t* src, bool jump, float& nz);

    // The depth picture as it is shown: without the background and without floating specks, if those tools
    // are on. The .xef recording never goes through here.
    const uint8_t* cleanDepth(const Frame& f) {
        const uint8_t* d = room.apply(f.data[kDepth], live.is360);
        return removeSpecks ? specks.apply(d, speckSize, live.is360) : d;
    }

    void showFrame(const FramePtr& f, int i, unsigned k);

    bool gimbal() const { return lockTilt || lockTurn || lockRoll || holdPosition; }

    // The part of the sensor's own movement that should be undone, axis by axis.
    Pose movementToUndo(const Pose& p) const;
    bool updateSteadyPose(bool wait = false);
    bool measureSteadyPose(bool wait);
    void scanFrame(const FramePtr& f);
    void startScan();
    void render(int w, int h);
    bool scanSetupOpen = false, scanOpen = false;
    void drawPoints(int w, int h);
    void drawAccessories(int w, int h);

    size_t cacheBytes() { return (size_t)readAheadGB << 30; }

    // Frame generation: between two sensor frames, show gen - 1 extra ones. step / gen says how far along we
    // are.
    void blendTowards(const FramePtr& a, const FramePtr& b, int id);
    // Skeletons move with the points.
    void blendBodies();
    // The sensor frame to start from at time s, and in `step` how many generated frames past it.
    int baseFrame(double s, int last);
    void updateFile(double dt);
    void updateLive();
    // Brings everything to moment `at` of the recording for an offline render. false: not ready yet.
    bool seekForExport(double at, bool first);
    void exportStep();

    // ---- point clouds as files, one per video frame ----
    void startCloudExport(const std::string& parent);
    void cloudExportStep();
    void finishCloudExport();
    void recordStep();

    // ---- settings ----
    template <class F>
    void forEachSetting(F f);
    bool setSetting(const std::string& k, const std::string& v);
    void limitSettings();
    std::string factorySettings;
    bool confirmReset = false;
    std::string settingsAsText();
    // Everything back to how the app first opens. Saved presets, recordings and camera paths stay.
    void resetSettings();

    std::string devicesPath() { return plat::configDir() + "/devices.txt"; }

    void saveDevices();
    void loadDevices();
    void loadSettings();
    void saveSettings();

    // ---- UI: laid out like Blender (top bar, viewport, timeline, settings, status bar) ----
    void* nativeWindow();
    // Colors: every grey of the interface lies between the background and the text color, so three colors
    // make a theme.
    inline static float themeBackground[3] = { 0, 0, 0 }, themeText[3] = { 1, 1, 1 },
                        themeAccent[3] = { .9f, .9f, .9f };
    int themeIndex = 0;

    struct Theme {
        const char* n;
        float base[3], text[3], accent[3];
    };

    static const Theme* themes(int& n);
    void setTheme(int i);
    static ImVec4 greyColor(float v, float a = 1);
    static ImU32 grey(int v, int a = 255);

    static ImVec4 accent() { return { themeAccent[0], themeAccent[1], themeAccent[2], 1 }; }

    static ImU32 onAccent();
    static bool plainAccent();
    static void paint();
    ImU32 accentColor(float a = 1) const;
    static void tooltip(const char* s);
    // A heading with a thin line, not a box.
    static bool section(const char* n, bool open = true);

    // Property rows: label on the left, right-aligned; the control fills the rest.
    static float labelW() { return ImGui::GetContentRegionAvail().x * .36f; }

    static void labelRow(const char* label);
    // Drag to slide, click to type. Enter or clicking away keeps the typed number, Esc leaves the old one.
    ImGuiID typedSlider = 0;
    bool focusTypedSlider = false;
    char typedText[32] = "";
    float valueBeforeTyping = 0;
    bool sliderBox(float* v, float lo, float hi, const char* fmt, bool lg, float w);
    bool numberRow(const char* label, float* v, float lo, float hi, const char* fmt, bool lg = false);
    bool wholeNumberRow(const char* label, int* v, int lo, int hi, const char* fmt);
    bool checkboxRow(const char* label, bool* v, bool indent = true);
    static bool comboRow(const char* label, int* v, const char* items);
    static bool colorRow(const char* label, float* v);
    static bool rangeRow(const char* label, float* a, float* b, float lo, float hi);
    // A button that shows the accent color when it is the main action or the current choice.
    bool accentButton(const char* n, ImVec2 z, bool on = true);
    // Folder field with a browse button, as in Blender's Output tab.
    bool folderRow(const char* label, std::string& dir, const char* file);
    static void icon(ImDrawList* d, int i, ImVec2 c, float s, ImU32 k);
    void settingsSidebar(float x, float y, float w, float h);
    void lookTab();
    void adjustTab();
    void cameraTab();
    void accessoriesTab();
    void outputTab();
    void systemTab();
    float sensorRate();
    void setFrameFactor(int g);
    void setAntialiasing(int n);
    // One list of devices, with "Automatic" on top.
    void deviceRow(const char* label, bool in, std::string& pick);
    void soundPanel();

    // ---- settings ----
    void settingsPanel();
    // Tools: 3D scanning, network output and generated frames.
    void scanPanel();
    void pairPanel();
    void toolsPanel();
    // Thin grab strips on the edges between view, settings panel and timeline.
    void resizeEdge(const char* id, float x, float y, float w, float h, bool across, float* v, float unit);

    // ---- still pictures ----
    bool wantImage = false, imageAsJpg = false, quickSnapshot = false;
    double snapshotTime = -1;
    std::string imagePath;
    static bool writePng(const std::string& path, const std::vector<uint8_t>& rgb, int w, int h, int ch = 3);
    // Draws the view once more at the video size and saves exactly that.
    void saveImage();

    // ---- right-click menu in the view ----
    std::string viewsPath() { return plat::configDir() + "/views.txt"; }

    void loadViews();
    void storeViews();
    void flyTo(Camera c);
    void videoSizeMenu();
    void viewMenu();
    void topbar(float W, float h);
    void statusbar(float W, float y, float h);
    void timeline(float x, float y, float w, float h);
    // With everything hidden, one faint arrow brings the interface back. It is never part of a recording.
    void showInterfaceButton(float W);
    // After a recording: choose its name and folder.
    void nameBox(float W, float H);

    // ---- follow a spot or a head ("gimbal") ----
    V3 mirrored(V3 p) const;

    V3 toDisplayed(V3 p) const { return mirrored((scanner.on() ? scanner.pose() : steadyPose) * p); }

    bool project(V3 p, float& sx, float& sy, float& depth) {
        return projectDisplayed(toDisplayed(p), sx, sy, depth);
    }

    bool projectDisplayed(V3 p, float& sx, float& sy, float& depth);
    bool pointUnderMouse(float mx, float my, V3& out);
    void startFollowing(V3 p, bool head);
    void stopFollowing();
    void followNearestHead();
    void followLive(const Frame& f, float dt);
    void moveCameraToFollow(float dt, bool snap);
    void drawFollowMarks(ImDrawList* d);

    void resetCamera() { setView(0, 0); }

    void setRangeStart();
    void setRangeEnd();
    void handleInput(bool hover, float viewH, float dt);
    // Borderless: an ordinary window the size of the screen it is on, so other windows and the taskbar can
    // still come to the front.
    void fullscreen();
    void easeCamera(float dt);
};
