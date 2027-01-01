// Colors and the small building blocks of the interface.
#include "app.h"

void* App::nativeWindow() {
#ifdef _WIN32
    return glfwGetWin32Window(window);
#else
    return nullptr;
#endif
}

// The built-in color themes.
const App::Theme* App::themes(int& n) {
    static const Theme T[] = {
        { "Black", { 0, 0, 0 }, { 1, 1, 1 }, { .9f, .9f, .9f } },
        { "Black and blue", { 0, 0, 0 }, { 1, 1, 1 }, { .278f, .447f, .702f } },
        { "Sculpt, dark grey and orange", { .15f, .15f, .155f }, { .96f, .94f, .9f }, { .93f, .5f, .13f } },
        { "Graphite and blue", { .13f, .13f, .13f }, { .95f, .95f, .95f }, { .3f, .5f, .8f } },
        { "Midnight and teal", { .02f, .05f, .09f }, { .88f, .95f, 1 }, { .15f, .68f, .66f } },
        { "Warm dark and red", { .09f, .06f, .06f }, { 1, .94f, .9f }, { .82f, .24f, .22f } },
        { "Light", { .97f, .97f, .97f }, { .06f, .06f, .07f }, { .16f, .4f, .75f } }
    };
    n = 7;
    return T;
}

void App::setTheme(int i) {
    int n;
    auto* t = themes(n);
    themeIndex = std::max(0, std::min(i, n));
    if (themeIndex < n) {
        for (int k = 0; k < 3; k++) {
            themeBackground[k] = t[themeIndex].base[k];
            themeText[k] = t[themeIndex].text[k];
            themeAccent[k] = t[themeIndex].accent[k];
        }
    }
}

// A grey between the background and the text color, so it fits every theme.
ImVec4 App::greyColor(float v, float a) {
    return { themeBackground[0] + (themeText[0] - themeBackground[0]) * v / 255,
             themeBackground[1] + (themeText[1] - themeBackground[1]) * v / 255,
             themeBackground[2] + (themeText[2] - themeBackground[2]) * v / 255, a };
}

ImU32 App::grey(int v, int a) {
    return ImGui::ColorConvertFloat4ToU32(greyColor((float)v, a / 255.f));
}

ImU32 App::onAccent() {
    return .299f * themeAccent[0] + .587f * themeAccent[1] + .114f * themeAccent[2] > .55f
        ? IM_COL32(0, 0, 0, 255)
        : IM_COL32_WHITE;
}

bool App::plainAccent() {
    return std::max(themeAccent[0], std::max(themeAccent[1], themeAccent[2])) -
        std::min(themeAccent[0], std::min(themeAccent[1], themeAccent[2])) <
        .08f;
}

// Gives the current theme's colors to all buttons, sliders and menus.
void App::paint() {
    auto* c = ImGui::GetStyle().Colors;
    auto g = [](float v, float a = 1) {
        return greyColor(v, a);
    };
    static ImVec4 orig[ImGuiCol_COUNT];
    static bool got = false;
    if (!got) {
        ImGuiStyle d;
        ImGui::StyleColorsDark(&d);
        for (int i = 0; i < ImGuiCol_COUNT; i++) {
            orig[i] = d.Colors[i];
        }
        got = true;
    }
    for (int i = 0; i < ImGuiCol_COUNT; i++) {
        c[i] = g((orig[i].x * .3f + orig[i].y * .59f + orig[i].z * .11f) * 255, orig[i].w);
    }
    c[ImGuiCol_Text] = g(230);
    c[ImGuiCol_TextDisabled] = g(150);
    c[ImGuiCol_WindowBg] = g(20);
    c[ImGuiCol_ChildBg] = g(0, 0);
    c[ImGuiCol_PopupBg] = g(24);
    c[ImGuiCol_Border] = g(74);
    c[ImGuiCol_Separator] = g(66);
    c[ImGuiCol_FrameBg] = g(36);
    c[ImGuiCol_FrameBgHovered] = g(46);
    c[ImGuiCol_FrameBgActive] = g(30);
    c[ImGuiCol_Button] = g(42);
    c[ImGuiCol_ButtonHovered] = g(62);
    c[ImGuiCol_ButtonActive] = g(34);
    c[ImGuiCol_SliderGrab] = g(130);
    c[ImGuiCol_SliderGrabActive] = g(190);
    c[ImGuiCol_CheckMark] = g(255);
    c[ImGuiCol_Header] = g(80);
    c[ImGuiCol_HeaderHovered] = g(74);
    c[ImGuiCol_HeaderActive] = g(84);
    c[ImGuiCol_PlotHistogram] = g(140);
    c[ImGuiCol_ScrollbarBg] = g(0, 0);
    c[ImGuiCol_ScrollbarGrab] = g(84);
}

ImU32 App::accentColor(float a) const {
    ImVec4 c = accent();
    c.w = a;
    return ImGui::ColorConvertFloat4ToU32(c);
}

// The help text shown when the mouse rests on something.
void App::tooltip(const char* s) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", s);
    }
}

bool App::section(const char* n, bool open) {
    using namespace ImGui;
    Dummy({ 0, 1 });
    for (auto c : { ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive }) {
        PushStyleColor(c, IM_COL32(0, 0, 0, 0));
    }
    PushStyleVar(ImGuiStyleVar_FramePadding, { 3, 3 });
    bool o = CollapsingHeader(n, open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
    PopStyleVar();
    PopStyleColor(3);
    ImVec2 a = GetItemRectMin(), z = GetItemRectMax();
    GetWindowDrawList()->AddLine({ a.x, z.y }, { z.x, z.y }, grey(48));
    Dummy({ 0, 1 });
    return o;
}

// Puts the label on the left and leaves the rest of the row for the control.
void App::labelRow(const char* label) {
    using namespace ImGui;
    float x = GetCursorPosX(), l = labelW(), t = CalcTextSize(label).x;
    AlignTextToFramePadding();
    (void)t;
    TextUnformatted(label);
    SameLine(x + l + GetStyle().ItemSpacing.x);
    SetNextItemWidth(-1);
}

// A slider that also takes typed numbers.
bool App::sliderBox(float* v, float lo, float hi, const char* fmt, bool lg, float w) {
    using namespace ImGui;
    ImGuiID id = GetID("##v");
    auto& io = GetIO();
    SetNextItemWidth(w);
    if (typedSlider == id) {
        if (focusTypedSlider) {
            SetKeyboardFocusHere();
        }
        bool ok = InputText("##type", typedText, sizeof typedText,
                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        bool first = focusTypedSlider;
        focusTypedSlider = false;
        bool esc = IsKeyPressed(ImGuiKey_Escape, false);
        if (!ok && !esc && (first || !IsItemDeactivated())) {
            return false;
        }
        typedSlider = 0;
        if (esc) {
            return false;
        }
        for (auto& c : typedText) {
            if (c == ',') {
                c = '.';
            }
        }
        char* e;
        float f = strtof(typedText, &e);
        if (e == typedText || !std::isfinite(f)) {
            return false;
        }
        f = std::max(lo, std::min(hi, f));
        bool ch = f != *v;
        *v = f;
        return ch;
    }
    ImVec2 p = GetCursorScreenPos();
    float h = GetFrameHeight(), r = GetStyle().FrameRounding,
          f = lg ? std::log(std::max(*v, lo) / lo) / std::log(hi / lo) : (*v - lo) / (hi - lo);
    f = std::max(0.f, std::min(1.f, f));
    bool hv = IsMouseHoveringRect(p, { p.x + w, p.y + h });
    auto* dl = GetWindowDrawList();
    dl->AddRectFilled(p, { p.x + w, p.y + h }, grey(hv ? 48 : 36), r);
    if (f > .01f) {
        dl->PushClipRect(p, { p.x + w * f, p.y + h }, true);
        dl->AddRectFilled(p, { p.x + w, p.y + h }, plainAccent() ? grey(hv ? 112 : 96) : accentColor(), r);
        dl->PopClipRect();
    }
    for (auto c : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab,
                    ImGuiCol_SliderGrabActive }) {
        PushStyleColor(c, IM_COL32(0, 0, 0, 0));
    }
    float before = *v;
    bool c = SliderFloat("##v", v, lo, hi, fmt,
                         (lg ? ImGuiSliderFlags_Logarithmic : 0) | ImGuiSliderFlags_NoInput);
    PopStyleColor(5);
    if (IsItemActivated()) {
        valueBeforeTyping = before;
    }
    float d = 4 * GetStyle().FontScaleDpi;
    bool still = io.MouseDragMaxDistanceSqr[0] < d * d;
    // a press that does not move is a click, not a slide
    if ((IsItemActive() || IsItemDeactivated()) && still && (io.MouseDown[0] || io.MouseReleased[0])) {
        *v = valueBeforeTyping;
        c = false;
        if (IsItemDeactivated()) {
            typedSlider = id;
            focusTypedSlider = true;
            snprintf(typedText, sizeof typedText, "%.5g", *v);
        }
    }
    return c;
}

// A label with a slider.
bool App::numberRow(const char* label, float* v, float lo, float hi, const char* fmt, bool lg) {
    ImGui::PushID(label);
    labelRow(label);
    bool c = sliderBox(v, lo, hi, fmt, lg, ImGui::GetContentRegionAvail().x);
    ImGui::PopID();
    return c;
}

// A label with a slider for whole numbers.
bool App::wholeNumberRow(const char* label, int* v, int lo, int hi, const char* fmt) {
    float f = (float)*v;
    bool c = numberRow(label, &f, (float)lo, (float)hi, fmt);
    if (c) {
        *v = (int)std::lround(f);
    }
    return c;
}

// A label with a checkbox.
bool App::checkboxRow(const char* label, bool* v, bool indent) {
    using namespace ImGui;
    if (indent) {
        SetCursorPosX(GetCursorPosX() + labelW() + GetStyle().ItemSpacing.x);
    }
    PushStyleColor(ImGuiCol_CheckboxSelectedBg, accent());
    PushStyleColor(ImGuiCol_CheckMark, onAccent());
    bool c = Checkbox(label, v);
    PopStyleColor(2);
    return c;
}

// A label with a list to choose from.
bool App::comboRow(const char* label, int* v, const char* items) {
    ImGui::PushID(label);
    labelRow(label);
    bool c = ImGui::Combo("##v", v, items);
    ImGui::PopID();
    return c;
}

// A label with a color picker.
bool App::colorRow(const char* label, float* v) {
    ImGui::PushID(label);
    labelRow(label);
    ImVec2 z{ ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() };
    if (ImGui::ColorButton("##b", { v[0], v[1], v[2], 1 }, ImGuiColorEditFlags_NoTooltip, z)) {
        ImGui::OpenPopup("pick");
    }
    bool c = false;
    if (ImGui::BeginPopup("pick")) {
        c = ImGui::ColorPicker3("##p", v, ImGuiColorEditFlags_NoSidePreview);
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return c;
}

// A label with two sliders, for a lowest and a highest value.
bool App::rangeRow(const char* label, float* a, float* b, float lo, float hi) {
    ImGui::PushID(label);
    labelRow(label);
    bool c = ImGui::DragFloatRange2("##v", a, b, .01f, lo, hi, "%.2f m", "%.2f m");
    ImGui::PopID();
    return c;
}

bool App::accentButton(const char* n, ImVec2 z, bool on) {
    using namespace ImGui;
    if (on) {
        ImVec4 a = accent(), b = a;
        b.x *= 1.15f;
        b.y *= 1.15f;
        b.z *= 1.15f;
        PushStyleColor(ImGuiCol_Button, a);
        PushStyleColor(ImGuiCol_ButtonHovered, b);
        PushStyleColor(ImGuiCol_ButtonActive, a);
        PushStyleColor(ImGuiCol_Text, onAccent());
    }
    bool r = Button(n, z);
    if (on) {
        PopStyleColor(4);
    }
    return r;
}

bool App::folderRow(const char* label, std::string& dir, const char* file) {
    using namespace ImGui;
    PushID(label);
    labelRow(label);
    float b = GetFrameHeight();
    char t[1024];
    snprintf(t, sizeof t, "%s", dir.c_str());
    SetNextItemWidth(GetContentRegionAvail().x - b - 2);
    bool c = InputText("##p", t, sizeof t);
    if (c) {
        dir = t;
    }
    bool done = IsItemDeactivatedAfterEdit();
    tooltip(dir.c_str());
    SameLine(0, 2);
    ImVec2 p = GetCursorScreenPos();
    if (Button("##b", { b, b })) {
        std::string d = plat::folderDialog(nativeWindow(), dir);
        if (!d.empty()) {
            dir = d;
            done = true;
        }
    }
    tooltip("Browse");
    auto* dl = GetWindowDrawList();
    float s = b * .22f;
    ImVec2 m{ p.x + b / 2, p.y + b / 2 };
    dl->AddRectFilled({ m.x - s * 1.3f, m.y - s }, { m.x - .1f * s, m.y }, grey(225), 1);
    dl->AddRectFilled({ m.x - s * 1.3f, m.y - s * .6f }, { m.x + s * 1.3f, m.y + s }, grey(225), 1);
    if (done && file) {
        plat::writeFile(plat::configDir() + "/" + file, dir.data(), dir.size());
    }
    PopID();
    return done;
}

// Draws the small icons as shapes, so they stay sharp at any size.
void App::icon(ImDrawList* d, int i, ImVec2 c, float s, ImU32 k) {
    auto P = [&](float x, float y) {
        return ImVec2(c.x + x * s, c.y + y * s);
    };
    float w = std::max(1.2f, s * .16f);
    switch (i) {
    case 0:
        d->AddCircle(c, s * .85f, k, 24, w);
        d->PathArcTo(c, s * .85f, -1.57f, 1.57f, 16);
        d->PathFillConvex(k);
        break; // look
    case 1:
        for (int j = -1; j <= 1; j++) {
            float y = j * .62f, x = j == 0 ? -.35f : .35f;
            d->AddLine(P(-.9f, y), P(.9f, y), k, w);
            d->AddCircleFilled(P(x, y), s * .22f, k);
        }
        break; // adjust
    case 2:
        d->AddRectFilled(P(-.95f, -.5f), P(.35f, .5f), k, s * .15f);
        {
            ImVec2 t[3] = { P(.4f, 0), P(.95f, -.45f), P(.95f, .45f) };
            d->AddConvexPolyFilled(t, 3, k);
        }
        break; // camera
    case 3:
        d->AddCircle(c, s * .55f, k, 24, w);
        d->AddLine(P(0, -1), P(0, -.35f), k, w);
        d->AddLine(P(0, .35f), P(0, 1), k, w);
        d->AddLine(P(-1, 0), P(-.35f, 0), k, w);
        d->AddLine(P(.35f, 0), P(1, 0), k, w);
        break; // follow
    case 4:
        d->AddRect(P(-.8f, -.35f), P(.35f, .8f), k, 0, w);
        d->AddLine(P(-.8f, -.35f), P(-.35f, -.8f), k, w);
        d->AddLine(P(.35f, -.35f), P(.8f, -.8f), k, w);
        d->AddLine(P(.35f, .8f), P(.8f, .35f), k, w);
        d->AddLine(P(-.35f, -.8f), P(.8f, -.8f), k, w);
        d->AddLine(P(.8f, -.8f), P(.8f, .35f), k, w);
        break; // overlays
    case 5:
        d->AddRect(P(-.9f, -.7f), P(.9f, .7f), k, s * .1f, w);
        {
            ImVec2 t[3] = { P(-.3f, -.38f), P(.42f, 0), P(-.3f, .38f) };
            d->AddConvexPolyFilled(t, 3, k);
        }
        break; // output
    case 6:
        d->AddCircle(c, s * .5f, k, 20, w * 1.4f);
        for (int j = 0; j < 8; j++) {
            float a = j * .7854f;
            d->AddLine(P(std::cos(a) * .6f, std::sin(a) * .6f), P(std::cos(a) * .95f, std::sin(a) * .95f), k,
                       w * 1.5f);
        }
        break;
    }
}
