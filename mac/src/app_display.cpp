// The second display, the popped-out view and fullscreen.
#include "app.h"

void glContextHints() {
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, kOnMac ? 1 : 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    if (kOnMac) {
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE); // macOS insists
    }
}

// Lists the connected displays.
std::vector<App::Screen> App::screens() {
    std::vector<Screen> r;
    int n = 0;
    GLFWmonitor** m = glfwGetMonitors(&n);
    for (int i = 0; i < n; i++) {
        const GLFWvidmode* v = glfwGetVideoMode(m[i]);
        if (!v) {
            continue;
        }
        Screen s;
        s.m = m[i];
        const char* a = glfwGetMonitorName(m[i]);
        s.name = a ? a : "Display";
        glfwGetMonitorPos(m[i], &s.x, &s.y);
        s.w = v->width;
        s.h = v->height;
        s.label =
            std::to_string(i + 1) + ": " + s.name + "  " + std::to_string(s.w) + " x " + std::to_string(s.h);
        r.push_back(s);
    }
    return r;
}

// Closes the second window and goes back to a single view.
void App::closeSecond() {
    if (secondWindow) {
        glfwDestroyWindow(secondWindow);
        secondWindow = nullptr;
        glfwMakeContextCurrent(window);
    }
    displayOpen = false;
}

// Opens the second window. It shares the graphics data with the main one.
void App::openSecond() {
    closeSecond();
    auto s = screens();
    int k = -1;
    if (displayIndex >= 0) {
        if (displayIndex < (int)s.size() && (displayName.empty() || s[displayIndex].name == displayName)) {
            k = displayIndex;
        } else {
            for (int i = 0; i < (int)s.size(); i++) {
                if (s[i].name == displayName) {
                    k = i;
                }
            }
        }
        if (k < 0) {
            showMessage("That display is not connected.", true);
            return;
        }
    }
    glfwWindowHint(GLFW_DECORATED, k < 0);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, 0);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
#ifdef KAR_MAC
    // Only a real fullscreen window covers the menu bar and the Dock. It must stay up while the main window
    // is used.
    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);
    glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_TRUE);
    glContextHints();
    GLFWmonitor* covers = k < 0 ? nullptr : s[k].m;
#else
    GLFWmonitor* covers = nullptr;
#endif
    secondWindow =
        glfwCreateWindow(k < 0 ? 960 : s[k].w, k < 0 ? 540 : s[k].h, APP_NAME " view", covers, window);
    glfwDefaultWindowHints();
    glfwMakeContextCurrent(window);
    if (!secondWindow) {
        showMessage("The second window could not be opened.", true);
        return;
    }
    if (k >= 0) {
        if (!covers) {
            glfwSetWindowPos(secondWindow, s[k].x, s[k].y);
            glfwSetWindowSize(secondWindow, s[k].w, s[k].h);
        }
        displayIndex = k;
        displayName = s[k].name;
    }
    saveDevices();
    glfwSetWindowUserPointer(secondWindow, this);
    glfwShowWindow(secondWindow);
#ifdef KAR_MAC
    glfwFocusWindow(window);
#endif
    glfwSetScrollCallback(secondWindow, [](GLFWwindow* w, double, double y) {
        ((App*)glfwGetWindowUserPointer(w))->secondWheel += (float)y;
    });
    glfwSetKeyCallback(secondWindow, [](GLFWwindow* w, int k, int, int a, int mods) {
        (void)mods;
        if (k == GLFW_KEY_ESCAPE && a == GLFW_PRESS) {
            ((App*)glfwGetWindowUserPointer(w))->secondWantsClose = true;
        }
        if (a == GLFW_PRESS &&
            (k == GLFW_KEY_F11 || (kOnMac && k == GLFW_KEY_F && (mods & GLFW_MOD_SUPER)))) {
            ((App*)glfwGetWindowUserPointer(w))->secondWantsFullscreen = true;
        }
    });
    glfwMakeContextCurrent(secondWindow);
    glfwSwapInterval(0);
    glfwMakeContextCurrent(window);
    displayOpen = true;
}

void App::secondInput() {
    if (!secondWindow) {
        return;
    }
    if (secondWantsClose || glfwWindowShouldClose(secondWindow)) {
        secondWantsClose = false;
        closeSecond();
        return;
    }
    if (secondWantsFullscreen) {
        secondWantsFullscreen = false;
        toggleSecondFullscreen();
    }
    double x, y;
    glfwGetCursorPos(secondWindow, &x, &y);
    static double px = 0, py = 0;
    static int held_ = 0;
    int w, h;
    glfwGetWindowSize(secondWindow, &w, &h);
    int b = glfwGetMouseButton(secondWindow, 0) || glfwGetMouseButton(secondWindow, 2) ? 1
        : glfwGetMouseButton(secondWindow, 1)                                          ? 2
                                                                                       : 0;
    float dx = (float)(x - px), dy = (float)(y - py);
    px = x;
    py = y;
    bool first = b != held_;
    held_ = b;
    bool ok = !look.flat && !lockView && !exporting;
    if (ok && b && !first && (dx || dy)) {
        followCameraPath = false;
        if (b == 1) {
            camera.yaw -= dx * .3f;
            camera.pitch = std::max(-89.f, std::min(89.f, camera.pitch + dy * .3f));
        } else {
            V3 r, u;
            camera.axes(r, u);
            float s = 2 * camera.dist * std::tan(camera.fov * .0087266f) / std::max(1, h);
            V3 d = u * (dy * s) - r * (dx * s);
            camera.target = camera.target + d;
            if (following) {
                followPan = followPan + d;
            }
        }
    }
    if (ok && secondWheel) {
        followCameraPath = false;
        camera.dist = std::max(.15f, std::min(20.f, camera.dist * std::pow(.88f, secondWheel)));
    }
    secondWheel = 0;
}

// Draws the view into the second window.
void App::drawSecond() {
    if (!secondWindow) {
        return;
    }
    if (displayIndex >= 0 && displayIndex >= (int)screens().size()) {
        closeSecond();
        showMessage("The second display was disconnected.");
        return;
    }
    int W, H;
    glfwGetFramebufferSize(secondWindow, &W, &H);
    if (W < 16 || H < 16) {
        return;
    }
    auto& r = kVideoSizes[output.res];
    int w = W, h = H;
    if (!displayFill) {
        float a = (float)r.w / r.h;
        w = std::min(W, (int)std::lround(H * a));
        h = std::min(H, (int)std::lround(w / a));
    }
    renderer.useSet(3);
    render(w, h);
    if (displayAccessories) {
        drawAccessories(w, h);
    }
    GLuint tx = renderer.texture();
    renderer.useSet(0);
    glFlush();
    glfwMakeContextCurrent(secondWindow);
    GLuint fb;
    G.CreateFramebuffers(1, &fb);
    G.NamedFramebufferTexture(fb, GL_COLOR_ATTACHMENT0, tx, 0);
    G.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    int x = (W - w) / 2, y = (H - h) / 2;
    G.BlitNamedFramebuffer(fb, 0, 0, 0, w, h, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    G.DeleteFramebuffers(1, &fb);
    glfwSwapBuffers(secondWindow);
    glfwMakeContextCurrent(window);
}

// Moves the view into its own window.
void App::popOutView() {
    displayMode = kMoveView;
    displayIndex = -1;
    openSecond();
}

void App::toggleSecondFullscreen() {
    static int x, y, w, h;
    static GLFWwindow* of = nullptr;
    static bool on = false;
    if (of != secondWindow) {
        of = secondWindow;
        on = !glfwGetWindowAttrib(secondWindow, GLFW_DECORATED) || glfwGetWindowMonitor(secondWindow);
        if (on) {
            return;
        }
    }
    if (displayIndex >= 0) {
        return;
    }
    on = !on;
    if (on) {
        glfwGetWindowPos(secondWindow, &x, &y);
        glfwGetWindowSize(secondWindow, &w, &h);
        int cx = x + w / 2, cy = y + h / 2;
        auto s = screens();
        if (s.empty()) {
            return;
        }
        Screen b = s[0];
        for (auto& q : s) {
            if (cx >= q.x && cx < q.x + q.w && cy >= q.y && cy < q.y + q.h) {
                b = q;
            }
        }
#ifdef KAR_MAC
        glfwSetWindowMonitor(secondWindow, b.m, 0, 0, b.w, b.h, GLFW_DONT_CARE);
#else
        glfwSetWindowAttrib(secondWindow, GLFW_DECORATED, GLFW_FALSE);
        glfwSetWindowPos(secondWindow, b.x, b.y);
        glfwSetWindowSize(secondWindow, b.w, b.h + 1);
#endif
    } else {
#ifdef KAR_MAC
        glfwSetWindowMonitor(secondWindow, nullptr, x, y, w, h, GLFW_DONT_CARE);
#else
        glfwSetWindowAttrib(secondWindow, GLFW_DECORATED, GLFW_TRUE);
        glfwSetWindowPos(secondWindow, x, y);
        glfwSetWindowSize(secondWindow, w, h);
#endif
    }
}

void App::popOutButton(float x, float y, float w) {
    using namespace ImGui;
    if (mode == Mode::None || !showInterface) {
        return;
    }
    float b = GetFrameHeight() * 1.1f;
    ImVec2 m = GetIO().MousePos;
    bool near_ = m.x > x && m.x < x + b * 6 && m.y > y && m.y < y + b * 5;
    SetNextWindowPos({ x + 6, y + 6 });
    SetNextWindowSize({ b, b });
    PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
    PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1, 1 });
    SetNextWindowBgAlpha(0);
    PushStyleVar(ImGuiStyleVar_Alpha, near_ || viewIsElsewhere() ? 1.f : .35f);
    Begin("##pop", 0,
          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    if (Button("##p", { b, b })) {
        if (viewIsElsewhere()) {
            closeSecond();
        } else {
            popOutView();
        }
    }
    tooltip(viewIsElsewhere() ? "Put the viewport back into this window"
                              : "Pop out the viewport, so you can move it to any monitor. " KEY_FULL
                                " there fills that "
                                "screen, "
                                "Esc puts it back.");
    ImVec2 a = GetItemRectMin();
    auto* d = GetWindowDrawList();
    ImU32 k = grey(230);
    float u = b / 10;
    (void)w;
    ImVec2 L[5] = { { a.x + 5 * u, a.y + 3 * u },
                    { a.x + 2.6f * u, a.y + 3 * u },
                    { a.x + 2.6f * u, a.y + 7.4f * u },
                    { a.x + 7 * u, a.y + 7.4f * u },
                    { a.x + 7 * u, a.y + 5 * u } };
    d->AddPolyline(L, 5, k, 0, 1.5f);
    ImVec2 p{ a.x + 4.8f * u, a.y + 5.2f * u }, q{ a.x + 7.8f * u, a.y + 2.2f * u };
    if (viewIsElsewhere()) {
        std::swap(p, q);
    }
    float z = viewIsElsewhere() ? -1.f : 1.f;
    d->AddLine(p, q, k, 1.5f);
    d->AddLine(q, { q.x - 2 * u * z, q.y }, k, 1.5f);
    d->AddLine(q, { q.x, q.y + 2 * u * z }, k, 1.5f);
    End();
    PopStyleVar(3);
}

// Borderless fullscreen for the main window, and back.
void App::fullscreen() {
    static int x, y, w, h;
    static bool maxed = false;
    full = !full;
    // one line taller than the screen: graphics drivers take over windows that match it exactly
    if (full) {
        maxed = glfwGetWindowAttrib(window, GLFW_MAXIMIZED);
        if (maxed) {
            glfwRestoreWindow(window);
        }
        glfwGetWindowPos(window, &x, &y);
        glfwGetWindowSize(window, &w, &h);
        int n = 0;
        GLFWmonitor **ms = glfwGetMonitors(&n), *best = glfwGetPrimaryMonitor();
        long long most = -1;
        for (int i = 0; i < n; i++) {
            int a, b;
            glfwGetMonitorPos(ms[i], &a, &b);
            const GLFWvidmode* v = glfwGetVideoMode(ms[i]);
            long long o = (long long)std::max(0, std::min(x + w, a + v->width) - std::max(x, a)) *
                std::max(0, std::min(y + h, b + v->height) - std::max(y, b));
            if (o > most) {
                most = o;
                best = ms[i];
            }
        }
        int a, b;
        glfwGetMonitorPos(best, &a, &b);
        const GLFWvidmode* v = glfwGetVideoMode(best);
#ifdef KAR_MAC
        (void)a;
        (void)b;
        glfwSetWindowMonitor(window, best, 0, 0, v->width, v->height, GLFW_DONT_CARE);
#else
        glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
        glfwSetWindowPos(window, a, b);
        glfwSetWindowSize(window, v->width, v->height + 1);
#endif
    } else {
#ifdef KAR_MAC
        glfwSetWindowMonitor(window, nullptr, x, y, w, h, GLFW_DONT_CARE);
#else
        glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_TRUE);
        glfwSetWindowPos(window, x, y);
        glfwSetWindowSize(window, w, h);
#endif
        if (maxed) {
            glfwMaximizeWindow(window);
        }
    }
}
