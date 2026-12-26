#include "log.hpp"
#include "ui.hpp"
#include <SDL3/SDL.h>
#include <imgui_internal.h> // UnregisterUserTexture

namespace wz {

ImU32 toU32(glm::vec3 c, float a) {
    c = glm::pow(glm::clamp(c, glm::vec3(0), glm::vec3(1)), glm::vec3(1 / 2.2f));
    return ImGui::ColorConvertFloat4ToU32({c.r, c.g, c.b, a});
}

Ui::Ui(Settings& settings, Session& session, Training& training, RejoinFile& rejoin, Scene& scene, Audio& audio, const std::filesystem::path& assetDir)
    : m_mapDir(assetDir.parent_path() / "data/maps"), m_pictureDir(assetDir),
      m_settings(settings), m_session(session), m_training(training), m_rejoin(rejoin), m_scene(scene), m_audio(audio) {
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImGui::GetCurrentContext()->ConfigNavWindowingKeyNext = ImGui::GetCurrentContext()->ConfigNavWindowingKeyPrev = 0; // there is only one window
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    auto load = [&](const char* file) -> ImFont* {
        std::string p = (assetDir / "fonts" / file).string();
        if (std::filesystem::exists(p))
            if (ImFont* f = io.Fonts->AddFontFromFileTTF(p.c_str())) return f;
        logInfo("missing font {}", p);
        return io.Fonts->AddFontDefault();
    };
    m_body = load("Poppins-SemiBold.ttf");
    m_title = load("LilitaOne-Regular.ttf");
    ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext*, const char* t) { SDL_SetClipboardText(t); };
    ImGui::GetPlatformIO().Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* {
        static std::string s;
        char* t = SDL_GetClipboardText();
        s = t ? t : "";
        SDL_free(t);
        return s.c_str();
    };
}

Ui::~Ui() {
    for (auto& [id, t] : m_pictures)
        if (t) ImGui::UnregisterUserTexture(t.get());
}

void Ui::style() {
    ImGuiStyle s;
    s.WindowRounding = 18;
    s.FrameRounding = 9;
    s.GrabRounding = 9;
    s.PopupRounding = 9;
    s.ScrollbarRounding = 9;
    s.WindowBorderSize = 3;
    s.FrameBorderSize = 0;
    s.WindowPadding = {30, 26};
    s.FramePadding = {14, 9};
    s.ItemSpacing = {12, 11};
    s.ScrollbarSize = 14;
    s.GrabMinSize = 18;
    s.ScaleAllSizes(m_scale);
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = {0.96f, 0.95f, 1.0f, 1};
    c[ImGuiCol_TextDisabled] = {0.66f, 0.64f, 0.78f, 1};
    c[ImGuiCol_WindowBg] = {0.11f, 0.09f, 0.20f, 0.95f};
    c[ImGuiCol_PopupBg] = {0.14f, 0.12f, 0.25f, 0.98f};
    c[ImGuiCol_Border] = {0.42f, 0.34f, 0.72f, 0.9f};
    c[ImGuiCol_FrameBg] = {0.20f, 0.17f, 0.34f, 1};
    c[ImGuiCol_FrameBgHovered] = {0.27f, 0.23f, 0.45f, 1};
    c[ImGuiCol_FrameBgActive] = {0.32f, 0.27f, 0.54f, 1};
    c[ImGuiCol_Button] = {0.29f, 0.24f, 0.50f, 1};
    c[ImGuiCol_ButtonHovered] = {0.38f, 0.32f, 0.65f, 1};
    c[ImGuiCol_ButtonActive] = {0.24f, 0.20f, 0.42f, 1};
    c[ImGuiCol_CheckMark] = {1.0f, 0.80f, 0.28f, 1};
    c[ImGuiCol_SliderGrab] = {1.0f, 0.80f, 0.28f, 1};
    c[ImGuiCol_SliderGrabActive] = {1.0f, 0.88f, 0.5f, 1};
    c[ImGuiCol_Header] = {0.29f, 0.24f, 0.50f, 1};
    c[ImGuiCol_HeaderHovered] = {0.38f, 0.32f, 0.65f, 1};
    c[ImGuiCol_HeaderActive] = {0.38f, 0.32f, 0.65f, 1};
    c[ImGuiCol_Separator] = {0.36f, 0.30f, 0.60f, 0.7f};
    c[ImGuiCol_TableRowBgAlt] = {1, 1, 1, 0.04f};
    c[ImGuiCol_NavCursor] = {1.0f, 0.80f, 0.28f, 1};
    s.FontSizeBase = 20 * m_scale;
    ImGui::GetStyle() = s;
}

void Ui::begin(SDL_Window* window, glm::vec2 size, float dt) {
    ImGuiIO& io = ImGui::GetIO();
    m_size = glm::max(size, glm::vec2(1));
    m_scale = std::min(m_size.y / 1080, m_size.x / 1500) * m_settings.uiScale;
    m_scale = std::max(m_scale, 0.4f);
    io.DisplaySize = {m_size.x, m_size.y};
    io.DeltaTime = std::max(dt, 1e-4f);
    m_time += dt;
    m_fps = glm::mix(m_fps, 1 / io.DeltaTime, 0.05f);
    style();
    // In menus the arrows, Tab and Enter work. Never in a fight, where these keys may be spells
    io.ConfigFlags = m_menu ? io.ConfigFlags | ImGuiConfigFlags_NavEnableKeyboard : io.ConfigFlags & ~ImGuiConfigFlags_NavEnableKeyboard;
    m_menu = false;
    m_hoveredBefore = m_hovered;
    // Servers that let us in, into the lobby or right into a match
    using S = Session::State;
    if (m_session.state == S::Offline) m_remembered = false;
    if ((m_session.state == S::Lobby || m_session.state == S::Match) && !m_remembered && !m_training.active()) {
        m_remembered = settingsChanged = true;
        rememberServer(m_settings.servers, {m_session.serverName, m_session.place.host, m_session.place.port});
    }
    m_hovered = 0;
    ImGui::NewFrame();
    if (window && io.WantTextInput != m_textInput) {
        m_textInput = io.WantTextInput;
        if (m_textInput) SDL_StartTextInput(window);
        else SDL_StopTextInput(window);
    }
}
ImDrawData* Ui::end() {
    ImGui::Render();
    return ImGui::GetDrawData();
}

static ImGuiKey imguiKey(SDL_Keycode k) {
    switch (k) {
    case SDLK_TAB: return ImGuiKey_Tab;
    case SDLK_LEFT: return ImGuiKey_LeftArrow;
    case SDLK_RIGHT: return ImGuiKey_RightArrow;
    case SDLK_UP: return ImGuiKey_UpArrow;
    case SDLK_DOWN: return ImGuiKey_DownArrow;
    case SDLK_HOME: return ImGuiKey_Home;
    case SDLK_END: return ImGuiKey_End;
    case SDLK_DELETE: return ImGuiKey_Delete;
    case SDLK_BACKSPACE: return ImGuiKey_Backspace;
    case SDLK_SPACE: return ImGuiKey_Space;
    case SDLK_RETURN: return ImGuiKey_Enter;
    case SDLK_KP_ENTER: return ImGuiKey_KeypadEnter;
    case SDLK_ESCAPE: return ImGuiKey_Escape;
    case SDLK_A: return ImGuiKey_A;
    case SDLK_C: return ImGuiKey_C;
    case SDLK_V: return ImGuiKey_V;
    case SDLK_X: return ImGuiKey_X;
    case SDLK_Y: return ImGuiKey_Y;
    case SDLK_Z: return ImGuiKey_Z;
    default: return ImGuiKey_None;
    }
}

void Ui::handle(const SDL_Event& e, SDL_Window* window) {
    ImGuiIO& io = ImGui::GetIO();
    float density = window ? SDL_GetWindowPixelDensity(window) : 1.f; // events are in window units, the UI in pixels
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: io.AddMousePosEvent(e.motion.x * density, e.motion.y * density); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
        if (b >= 0) io.AddMouseButtonEvent(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: io.AddMouseWheelEvent(e.wheel.x, e.wheel.y); break;
    case SDL_EVENT_TEXT_INPUT: io.AddInputCharactersUTF8(e.text.text); break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        io.AddKeyEvent(ImGuiMod_Ctrl, (e.key.mod & SDL_KMOD_CTRL) != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (e.key.mod & SDL_KMOD_SHIFT) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (e.key.mod & SDL_KMOD_ALT) != 0);
        if (ImGuiKey k = imguiKey(e.key.key); k != ImGuiKey_None && !(k == ImGuiKey_Enter && e.key.mod & SDL_KMOD_ALT)) io.AddKeyEvent(k, e.type == SDL_EVENT_KEY_DOWN); // Alt + Enter is for fullscreen
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: io.AddFocusEvent(false); break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(true); break;
    default: break;
    }
}

bool Ui::wantsMouse() const { return paused || m_session.state != Session::State::Match || ImGui::GetIO().WantCaptureMouse; }
bool Ui::wantsKeyboard() const { return paused || m_session.state != Session::State::Match || rebinding >= 0 || ImGui::GetIO().WantTextInput; }

// ---------------------------------------------------------------- widgets

float Ui::feel() {
    const ImGuiID id = ImGui::GetItemID();
    const bool hover = ImGui::IsItemHovered();
    if (hover) {
        const ImVec2 moved = ImGui::GetIO().MouseDelta; // not for a menu that opens under a resting mouse
        if (m_hoveredBefore != id && (moved.x != 0 || moved.y != 0)) m_audio.play(Sound::Click, 0.22f, 1.7f);
        m_hovered = id;
    }
    float& shine = *ImGui::GetStateStorage()->GetFloatRef(id);
    return shine += (float(hover) - shine) * std::min(1.f, ImGui::GetIO().DeltaTime * 18);
}

std::string Ui::fit(ImFont* f, float size, const std::string& s, float width) {
    auto wide = [&](const std::string& t) { return f->CalcTextSizeA(size, FLT_MAX, 0, t.c_str()).x; };
    if (wide(s) <= width) return s;
    std::string t = s;
    while (!t.empty() && wide(t + "...") > width) {
        while (!t.empty() && (t.back() & 0xC0) == 0x80) t.pop_back(); // a whole letter, not half of an umlaut
        if (!t.empty()) t.pop_back();
    }
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t + "...";
}

bool Ui::button(const char* label, glm::vec2 size, bool primary) {
    const float shine = *ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID(label));
    const ImVec4 rest = primary ? ImVec4(0.98f, 0.70f, 0.16f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_Button), lit = primary ? ImVec4(1.0f, 0.82f, 0.38f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered);
    const ImVec4 now{glm::mix(rest.x, lit.x, shine), glm::mix(rest.y, lit.y, shine), glm::mix(rest.z, lit.z, shine), 1};
    ImGui::PushStyleColor(ImGuiCol_Button, now);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, now);
    if (primary) {
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.85f, 0.58f, 0.10f, 1});
        ImGui::PushStyleColor(ImGuiCol_Text, {0.16f, 0.09f, 0.02f, 1});
    }
    ImGui::PushFont(m_title, px(24));
    bool hit = ImGui::Button(label, {size.x > 0 ? px(size.x) : size.x, px(size.y)});
    ImGui::PopFont();
    ImGui::PopStyleColor(primary ? 4 : 2);
    feel();
    if (hit) m_audio.play(Sound::Click);
    return hit;
}

void Ui::title(const char* t, float size) {
    ImGui::PushFont(m_title, px(size));
    float w = ImGui::CalcTextSize(t).x;
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w) * 0.5f);
    ImGui::TextUnformatted(t);
    ImGui::PopFont();
}

// h = 0: as high as its content. If that does not fit on the screen, everything in it gets smaller.
bool Ui::beginPanel(const char* id, float w, float h, float yCenter) {
    m_panel = id;
    auto& [seen, open] = m_panelSeen[id];
    open = seen >= ImGui::GetFrameCount() - 1 ? open + ImGui::GetIO().DeltaTime : 0;
    seen = ImGui::GetFrameCount();
    m_wantedScale = m_scale;
    float most = m_size.x * 0.98f / w;
    if (h <= 0 && m_panelNeed[id] > 0) most = std::min(most, m_size.y * 0.97f / m_panelNeed[id]);
    if (most < m_scale) {
        m_scale = std::floor(most * 100) / 100; // in steps, so that it does not tremble
        style();
    }
    ImGui::SetNextWindowPos({m_size.x * 0.5f, m_size.y * yCenter}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(w), h > 0 ? std::min(px(h), m_size.y * 0.96f) : 0}, ImGuiCond_Always);
    ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (h <= 0) f |= ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushFont(m_body, px(20));
    return ImGui::Begin(id, nullptr, f);
}
void Ui::endPanel() {
    m_panelNeed[m_panel] = (ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + ImGui::GetStyle().WindowPadding.y) / m_scale;
    if (const float fade = m_panelSeen[m_panel].second / 0.12f; fade < 1) { // everything in it at once, also what is drawn by hand
        auto dim = [&](auto&& self, ImGuiWindow* w) -> void {
            for (ImDrawVert& v : w->DrawList->VtxBuffer) v.col = (v.col & ~IM_COL32_A_MASK) | (ImU32(float(v.col >> IM_COL32_A_SHIFT) * fade) << IM_COL32_A_SHIFT);
            for (ImGuiWindow* c : w->DC.ChildWindows)
                if (c->Active && !(c->Flags & ImGuiWindowFlags_Popup)) self(self, c);
        };
        dim(dim, ImGui::GetCurrentWindow());
    }
    ImGui::End();
    ImGui::PopFont();
    if (m_scale == m_wantedScale) return;
    m_scale = m_wantedScale;
    style();
}
void Ui::note(const std::string& t, ImVec4 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(t.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void Ui::text(ImDrawList* d, ImFont* f, float size, glm::vec2 pos, ImU32 col, const std::string& s, float alignX, bool outline) {
    ImVec2 e = f->CalcTextSizeA(size, FLT_MAX, 0, s.c_str());
    ImVec2 p{std::round(pos.x - e.x * alignX), std::round(pos.y)};
    if (outline) {
        ImU32 dark = IM_COL32(15, 8, 30, (col >> IM_COL32_A_SHIFT) * (size < px(24) ? 150 : 200) / 255);
        float o = std::max(1.f, size / 14);
        if (size < px(24)) { // small text turns muddy with a full outline: use a soft plate instead
            d->AddRectFilled({p.x - px(7), p.y - px(1)}, {p.x + e.x + px(7), p.y + e.y + px(1)}, dark, px(7));
        } else
            for (ImVec2 k : {ImVec2(-o, 0), ImVec2(o, 0), ImVec2(0, -o), ImVec2(0, o), ImVec2(o * 0.7f, o * 0.9f), ImVec2(-o * 0.7f, o * 0.9f)}) d->AddText(f, size, {p.x + k.x, p.y + k.y}, dark, s.c_str());
    }
    d->AddText(f, size, p, col, s.c_str());
}

// Same silhouettes as in particle.frag.
void Ui::icon(ImDrawList* d, Element e, glm::vec2 c, float r, float alpha) {
    ImU32 col = toU32(elementColor(e), alpha);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y - y * r); };
    auto thick = [&](float w) { return std::max(1.5f, w * r); };
    switch (e) {
    case Element::Water:
        d->AddCircleFilled(P(0, -0.25f), 0.55f * r, col, 20);
        d->AddTriangleFilled(P(-0.5f, -0.03f), P(0, 0.9f), P(0.5f, -0.03f), col);
        break;
    case Element::Life:
        d->AddRectFilled(P(-0.24f, 0.8f), P(0.24f, -0.8f), col, r * 0.1f);
        d->AddRectFilled(P(-0.8f, 0.24f), P(0.8f, -0.24f), col, r * 0.1f);
        break;
    case Element::Shield: d->AddNgon({c.x, c.y}, 0.72f * r, col, 6, thick(0.3f)); break;
    case Element::Cold:
        for (int i = 0; i < 3; ++i) {
            float a = float(i) * kPi / 3 + kPi / 6;
            d->AddLine(P(std::cos(a) * 0.85f, std::sin(a) * 0.85f), P(-std::cos(a) * 0.85f, -std::sin(a) * 0.85f), col, thick(0.22f));
        }
        break;
    case Element::Lightning: {
        ImVec2 z[] = {P(0.3f, 0.9f), P(-0.32f, 0.02f), P(0.28f, 0.1f), P(-0.3f, -0.9f)};
        d->AddPolyline(z, 4, col, thick(0.27f));
        break;
    }
    case Element::Arcane: {
        ImVec2 s[8];
        for (int i = 0; i < 8; ++i) {
            float a = kPi / 2 - float(i) * kPi / 4, k = i % 2 ? 0.3f : 0.95f;
            s[i] = P(std::cos(a) * k, std::sin(a) * k);
        }
        d->AddConcavePolyFilled(s, 8, col);
        break;
    }
    case Element::Earth: d->AddNgonFilled({c.x, c.y}, 0.78f * r, col, 5); break;
    case Element::Fire:
        d->AddCircleFilled(P(0, -0.32f), 0.52f * r, col, 20);
        d->AddTriangleFilled(P(-0.5f, -0.2f), P(0.18f, 0.95f), P(0.5f, -0.2f), col);
        d->AddTriangleFilled(P(-0.52f, -0.25f), P(-0.38f, 0.45f), P(0.1f, -0.2f), col);
        break;
    case Element::Steam: d->AddCircle({c.x, c.y}, 0.58f * r, col, 20, thick(0.34f)); break;
    case Element::Ice: {
        ImVec2 q[] = {P(0, 0.95f), P(0.42f, 0), P(0, -0.95f), P(-0.42f, 0)};
        d->AddConvexPolyFilled(q, 4, col);
        break;
    }
    default: break;
    }
}
void Ui::slot(ImDrawList* d, Element e, glm::vec2 c, float r, float alpha) {
    d->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(24, 18, 44, int(225 * alpha)), r * 0.35f);
    if (e == Element::None) {
        d->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, IM_COL32(120, 110, 160, int(120 * alpha)), r * 0.35f, std::max(1.f, r * 0.06f));
        return;
    }
    d->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, toU32(elementColor(e), alpha), r * 0.35f, std::max(1.f, r * 0.1f));
    icon(d, e, c, r * 0.68f, alpha);
}

} // namespace wz
