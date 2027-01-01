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
    using namespace look;
    ImGuiStyle s;
    s.WindowRounding = 16;
    s.FrameRounding = s.GrabRounding = s.PopupRounding = s.ScrollbarRounding = cornerSmall;
    s.WindowBorderSize = 0; // frame() draws it
    s.FrameBorderSize = 1.3f;
    s.PopupBorderSize = 1.5f;
    s.WindowPadding = {34, 28};
    s.FramePadding = {inside, 9};
    s.ItemSpacing = {12, 11};
    s.ItemInnerSpacing = {inside, 6};
    s.ScrollbarSize = 14;
    s.GrabMinSize = 18;
    s.ScaleAllSizes(m_scale);
    auto set = [&](std::initializer_list<ImGuiCol_> which, Colour c) {
        for (ImGuiCol_ i : which) s.Colors[i] = vec(c);
    };
    set({ImGuiCol_Text}, bright);
    set({ImGuiCol_TextDisabled}, quiet);
    set({ImGuiCol_WindowBg}, 0);
    set({ImGuiCol_PopupBg}, faded(ink, 0.98f));
    set({ImGuiCol_Border}, faded(line, 0.7f));
    set({ImGuiCol_FrameBg, ImGuiCol_ScrollbarBg}, ink);
    set({ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive}, look::card);
    set({ImGuiCol_Button, ImGuiCol_Header, ImGuiCol_ScrollbarGrab}, raised);
    set({ImGuiCol_ButtonHovered, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_ScrollbarGrabHovered, ImGuiCol_ScrollbarGrabActive}, lit);
    set({ImGuiCol_ButtonActive}, look::card);
    set({ImGuiCol_CheckMark, ImGuiCol_SliderGrab, ImGuiCol_NavCursor}, gold);
    set({ImGuiCol_SliderGrabActive}, goldLit);
    set({ImGuiCol_Separator}, faded(goldDeep, 0.45f));
    set({ImGuiCol_TableBorderLight, ImGuiCol_TableBorderStrong}, faded(line, 0.4f));
    set({ImGuiCol_TableRowBgAlt}, faded(white, 0.04f));
    set({ImGuiCol_TextSelectedBg}, lit);
    s.FontSizeBase = body * m_scale;
    ImGui::GetStyle() = s;
}

void Ui::begin(SDL_Window* window, glm::vec2 size, float dt) {
    ImGuiIO& io = ImGui::GetIO();
    m_size = glm::max(size, glm::vec2(1));
    look::chosenTeamColours = m_settings.teamColours;
    { // who we are in the match on the screen
        const bool match = (m_session.state == Session::State::Match || m_session.state == Session::State::Lost) && m_session.arena;
        const RosterEntry* me = match ? m_session.known(m_session.slot) : nullptr;
        look::ownSlot = me ? me->slot : -1;
        look::ownTeam = me && isTeamMode(m_session.matchInfo.mode) ? me->team & 1 : -1;
    }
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

// ---------------------------------------------------------------- panels

// h = 0: as high as its content. If that does not fit on the screen, everything in it gets smaller.
bool Ui::beginPanel(const char* id, float w, float h, float yCenter, float xCenter) {
    m_panel = id;
    auto& [seen, open] = m_panelSeen[id];
    open = seen >= ImGui::GetFrameCount() - 1 ? open + ImGui::GetIO().DeltaTime : 0;
    seen = ImGui::GetFrameCount();
    if (open == 0) play("page", Sound::Page);
    m_wantedScale = m_scale;
    float most = m_size.x * (xCenter > 0.5f ? 0.6f : 0.98f) / w; // beside the panel there is something to see
    if (h > 0) most = std::min(most, std::max(m_size.y * 0.97f / h, 0.8f * m_scale)); // what does not fit then scrolls
    most = most < m_scale ? std::floor(most * 100) / 100 : m_scale; // in steps, so that it does not tremble
    if (h <= 0) {
        PanelFit& fit = m_panelFit[id];
        if (open == 0) fit.reset();
        most = fit.next(most, m_panelNeed[id], m_size.y * 0.97f);
    }
    if (most < m_scale) {
        m_scale = most;
        style();
    }
    ImGui::SetNextWindowPos({std::max(m_size.x * 0.01f, std::min(m_size.x * xCenter - px(w) / 2, m_size.x * 0.99f - px(w))), m_size.y * yCenter}, ImGuiCond_Always, {0, 0.5f});
    ImGui::SetNextWindowSize({px(w), h > 0 ? std::min(px(h), m_size.y * 0.97f) : 0}, ImGuiCond_Always);
    ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (h <= 0) f |= ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushFont(m_body, px(look::body));
    const bool shown = ImGui::Begin(id, nullptr, f);
    const ImVec2 p = ImGui::GetWindowPos(), s = ImGui::GetWindowSize();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->PushClipRectFullScreen(); // it glows a little
    frame(d, {p.x, p.y, p.x + s.x, p.y + s.y});
    d->PopClipRect();
    return shown;
}
void Ui::endPanel() {
    m_panelNeed[m_panel] = (ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + ImGui::GetStyle().WindowPadding.y) / m_scale;
    if (const float fade = m_panelSeen[m_panel].second / 0.12f; fade < 1) { // everything in it at once, also what is drawn by hand
        auto dim = [&](auto&& self, ImGuiWindow* w) -> void {
            for (ImDrawVert& v : w->DrawList->VtxBuffer) v.col = look::faded(v.col, fade);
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

} // namespace wz
