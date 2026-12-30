#include "window.hpp"
#include "files.hpp"
#include "style.hpp"
#include <format>
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include <stb_image.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace wz::launcher {

static constexpr float kEdge = 28, kBanner = 292, kNotes = 278, kBarHigh = 116; // where the parts begin
static ImVec4 vec(look::Colour c) { return ImGui::ColorConvertU32ToFloat4(c); }

Window::Window(SDL_Renderer* renderer) : m_renderer(renderer) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    auto load = [&](std::string_view f) {
        ImFontConfig c;
        c.FontDataOwnedByAtlas = false;
        return io.Fonts->AddFontFromMemoryTTF(const_cast<char*>(f.data()), int(f.size()), 0, &c);
    };
    m_body = load(files::body);
    m_title = load(files::title);
    int w, h, n;
    if (stbi_uc* p = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(files::banner.data()), int(files::banner.size()), &w, &h, &n, 4)) {
        m_banner = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
        if (m_banner) SDL_UpdateTexture(m_banner, nullptr, p, w * 4), SDL_SetTextureScaleMode(m_banner, SDL_SCALEMODE_LINEAR);
        stbi_image_free(p);
    }
}
Window::~Window() {
    for (ImTextureData* t : ImGui::GetPlatformIO().Textures)
        if (t->TexID != ImTextureID_Invalid) {
            SDL_DestroyTexture(reinterpret_cast<SDL_Texture*>(t->TexID));
            t->SetTexID(ImTextureID_Invalid);
            t->SetStatus(ImTextureStatus_Destroyed);
        }
    ImGui::DestroyContext();
    SDL_DestroyTexture(m_banner);
}

void Window::handle(const SDL_Event& e, float density) {
    ImGuiIO& io = ImGui::GetIO();
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: io.AddMousePosEvent(e.motion.x * density, e.motion.y * density); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) {
            io.AddMousePosEvent(e.button.x * density, e.button.y * density);
            io.AddMouseButtonEvent(0, e.button.down);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL: io.AddMouseWheelEvent(e.wheel.x, e.wheel.y); break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const SDL_Keycode k = e.key.key;
        io.AddKeyEvent(ImGuiMod_Shift, (e.key.mod & SDL_KMOD_SHIFT) != 0);
        const ImGuiKey i = k == SDLK_TAB ? ImGuiKey_Tab : k == SDLK_LEFT ? ImGuiKey_LeftArrow : k == SDLK_RIGHT ? ImGuiKey_RightArrow : k == SDLK_UP ? ImGuiKey_UpArrow : k == SDLK_DOWN ? ImGuiKey_DownArrow
                         : k == SDLK_RETURN ? ImGuiKey_Enter : k == SDLK_KP_ENTER ? ImGuiKey_KeypadEnter : k == SDLK_SPACE ? ImGuiKey_Space : k == SDLK_PAGEUP ? ImGuiKey_PageUp : k == SDLK_PAGEDOWN ? ImGuiKey_PageDown : ImGuiKey_None;
        if (i != ImGuiKey_None) io.AddKeyEvent(i, e.key.down);
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST: io.AddFocusEvent(false); break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(true); break;
    default: break;
    }
}

// ---------------------------------------------------------------- parts

void Window::text(ImFont* f, float size, float x, float y, ImU32 colour, const std::string& s, float align) {
    const float w = align > 0 ? f->CalcTextSizeA(px(size), FLT_MAX, 0, s.c_str()).x : 0;
    ImGui::GetWindowDrawList()->AddText(f, px(size), {std::round(px(x) - w * align), std::round(px(y))}, colour, s.c_str());
}
std::string Window::fit(float size, const std::string& s, float width) const {
    auto wide = [&](const std::string& t) { return m_body->CalcTextSizeA(px(size), FLT_MAX, 0, t.c_str()).x; };
    if (wide(s) <= px(width)) return s;
    std::string t = s;
    while (!t.empty() && wide(t + "...") > px(width)) {
        while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xc0) == 0x80) t.pop_back(); // a whole letter
        if (!t.empty()) t.pop_back();
    }
    return t + "...";
}

bool Window::button(const char* label, float x, float y, float w, float h, bool primary) {
    using namespace look;
    ImGui::SetCursorPos({px(x), px(y)});
    ImGui::PushStyleColor(ImGuiCol_Button, vec(primary ? gold : raised));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(primary ? goldLit : lit));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, vec(primary ? goldDeep : card));
    ImGui::PushStyleColor(ImGuiCol_Text, vec(primary ? onGold : white));
    ImGui::PushFont(m_title, px(h * 0.46f));
    const bool hit = ImGui::Button(label, {px(w), px(h)});
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (primary) d->AddRect({a.x + px(3), a.y + px(3)}, {b.x - px(3), b.y - px(3)}, faded(onGold, 0.35f), px(6), px(1.2f));
    else d->AddRect(a, b, faded(ImGui::IsItemHovered() ? gold : line, 0.8f), px(cornerSmall), px(1.4f));
    return hit;
}

void Window::banner() {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float h = px(kBanner);
    if (m_banner) { // fills the width and is cut off above and below. Not through ImGui: without a graphics card SDL leaves out large triangles with a picture
        float w = 1, t = 1;
        SDL_GetTextureSize(m_banner, &w, &t);
        const float part = std::min(1.f, h / (size.x * t / w)), from = std::min(0.02f, 1 - part);
        const SDL_FRect source{0, from * t, w, part * t}, to{0, 0, size.x, h};
        SDL_RenderTexture(m_renderer, m_banner, &source, &to);
    }
}
void Window::fade() { // from the banner into the ground
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float h = px(kBanner);
    const ImU32 clear = look::faded(look::night, 0);
    ImGui::GetWindowDrawList()->AddRectFilledMultiColor({0, h - px(110)}, {size.x, h + 1}, clear, clear, look::night, look::night);
}

void Window::notes(const State& s) {
    using namespace look;
    if (s.notes != m_notesFrom) m_notes = readNotes(m_notesFrom = s.notes);
    const auto v = s.next ? s.next : s.version;
    text(m_title, 24, kEdge, kNotes, gold, v ? "What's new in " + toText(*v) : "Welcome to Wizzwar");
    ImGui::SetCursorPos({px(kEdge), px(kNotes + 36)});
    ImGui::BeginChild("notes", {ImGui::GetIO().DisplaySize.x - px(2 * kEdge - 6), px(m_bar - kNotes - 48)}, 0, ImGuiWindowFlags_NoBackground);
    if (m_notes.empty()) {
        ImGui::PushFont(m_body, px(17));
        ImGui::TextColored(vec(soft), "%s", v ? "This release has no notes." : "The game is about 13 MB. It is downloaded now, and again whenever there is a new version.");
        ImGui::PopFont();
    }
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x - px(8);
    bool first = true;
    for (const NoteLine& l : m_notes) {
        const bool heading = l.kind == NoteLine::Heading;
        const float size = px(heading ? 19 : 17), row = size * 1.42f, left = px(l.kind == NoteLine::Bullet ? 18 + 18 * float(l.depth) : 0);
        if (heading && !first) ImGui::Dummy({0, px(3)});
        first = false;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (l.kind == NoteLine::Bullet) d->AddCircleFilled({at.x + left - px(11), at.y + row * 0.47f}, px(3), goldDeep, 12);
        float x = left, y = 0;
        for (const NoteLine::Piece& p : l.pieces) // word by word
            for (size_t i = 0; i < p.text.size();) {
                const size_t end = std::min(p.text.find(' ', i), p.text.size());
                const std::string word = p.text.substr(i, end - i);
                const float w = m_body->CalcTextSizeA(size, FLT_MAX, 0, word.c_str()).x;
                if (x > left && x + w > width) x = left, y += row;
                d->AddText(m_body, size, {std::round(at.x + x), std::round(at.y + y)}, heading ? goldLit : p.strong ? white : soft, word.c_str());
                x += w;
                if (end < p.text.size()) x += size * 0.27f;
                i = end + 1;
            }
        ImGui::Dummy({width, y + row});
    }
    ImGui::EndChild();
}

void Window::differences(const State& s) {
    using namespace look;
    const size_t n = s.differences.size();
    text(m_title, 24, kEdge, kNotes, gold, std::format("{} not as {} came with {}", n == 1 ? "1 file is" : std::format("{} files are", n), n == 1 ? "it" : "they", s.version ? toText(*s.version) : "the game"));
    ImGui::SetCursorPos({px(kEdge), px(kNotes + 36)});
    ImGui::BeginChild("differences", {ImGui::GetIO().DisplaySize.x - px(2 * kEdge - 6), px(m_bar - kNotes - 48)}, 0, ImGuiWindowFlags_NoBackground);
    ImGui::PushFont(m_body, px(17));
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(vec(soft), "Repair gets the originals again. Files in the folder \"data\" that you have changed are copied to \"my changes\" first. Your own maps, records and settings stay as they are.");
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0, px(2)});
    for (const Game::Difference& f : s.differences) {
        ImGui::TextColored(vec(f.missing ? bad : warn), "%s", f.missing ? "missing" : "changed");
        ImGui::SameLine(px(90));
        ImGui::TextColored(vec(bright), "%s", f.file.c_str());
    }
    ImGui::PopFont();
    ImGui::EndChild();
}

// ---------------------------------------------------------------- all of it

Press Window::draw(const State& s, float dt) {
    using namespace look;
    int w = kWidth, h = kHeight;
    SDL_GetCurrentRenderOutputSize(m_renderer, &w, &h);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {float(std::max(w, 1)), float(std::max(h, 1))};
    io.DeltaTime = std::max(dt, 1e-4f);
    m_scale = std::max(0.3f, std::min(io.DisplaySize.x / kWidth, io.DisplaySize.y / kHeight));
    m_bar = io.DisplaySize.y / m_scale - kBarHigh;
    m_looking = s.kind == State::Looking ? m_looking + dt : 0;

    ImGuiStyle style;
    style.WindowPadding = {0, 0};
    style.WindowBorderSize = style.ChildBorderSize = style.FrameBorderSize = 0;
    style.FrameRounding = style.ScrollbarRounding = cornerSmall;
    style.ScrollbarSize = 12;
    style.ItemSpacing = {8, 4};
    style.ScaleAllSizes(m_scale);
    style.Colors[ImGuiCol_Text] = vec(bright);
    style.Colors[ImGuiCol_ScrollbarBg] = vec(ink);
    style.Colors[ImGuiCol_ScrollbarGrab] = vec(raised);
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = style.Colors[ImGuiCol_ScrollbarGrabActive] = vec(lit);
    style.Colors[ImGuiCol_NavCursor] = vec(gold);
    style.FontSizeBase = px(17);
    ImGui::GetStyle() = style;

    ImGui::NewFrame();
    ImGui::PushFont(m_body, px(17));
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
    Press press = Press::Nothing;
    const float right = io.DisplaySize.x / m_scale - kEdge;
    const bool asks = s.kind == State::Different, trouble = s.kind == State::Offline || s.kind == State::Failed;
    fade();
    asks ? differences(s) : notes(s);

    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled({0, px(m_bar)}, io.DisplaySize, ink);
    d->AddLine({0, px(m_bar)}, {io.DisplaySize.x, px(m_bar)}, faded(goldDeep, 0.6f), px(1.5f));

    // On the right what most people want to press
    constexpr float kPlay = 214, kHigh = 66;
    const float room = right - kPlay - 24 - kEdge;
    // Enter is enough, unless somebody has chosen something else with the keyboard
    const bool enter = !io.NavVisible && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
    if (asks) {
        if (button("Repair", right - kPlay, m_bar + 22, kPlay, kHigh, true)) press = Press::Repair;
        if (button("Leave them", kEdge, m_bar + 72, 130, 34, false)) press = Press::Leave;
    } else if (!s.version) {
        if (trouble) {
            if (button("Try again", right - kPlay, m_bar + 22, kPlay, kHigh, true) || enter) press = Press::TryAgain;
        } else {
            ImGui::BeginDisabled();
            button("Play", right - kPlay, m_bar + 22, kPlay, kHigh, false);
            ImGui::EndDisabled();
        }
    } else {
        const bool now = !s.busy(), can = s.canPlay() && (s.kind != State::Looking || m_looking > 3); // looking is over in a moment, unless the network is slow
        ImGui::BeginDisabled(!can);
        const std::string label = now ? "Play" : "Play " + toText(*s.version);
        if (button((label + "###play").c_str(), right - kPlay, m_bar + 22, kPlay, kHigh, now) || (now && enter)) press = Press::Play;
        ImGui::EndDisabled();
        if (now) {
            if (button("Repair", kEdge, m_bar + 72, 100, 34, false)) press = Press::Check;
            if (trouble && button("Try again", kEdge + 112, m_bar + 72, 120, 34, false)) press = Press::TryAgain;
        }
    }

    // On the left what is going on
    std::string line = s.message, more = s.more;
    look::Colour colour = s.kind == State::Failed ? bad : s.kind == State::Offline ? warn : bright;
    if (s.kind == State::Looking) line = "Looking for a new version...";
    if (s.kind == State::Downloading) line = std::format("Downloading {}", s.next ? toText(*s.next) : "");
    if (s.kind == State::Installing) line = std::format("Installing {}...", s.next ? toText(*s.next) : "");
    if (s.kind == State::Checking) line = "Checking all files...";
    if (asks) line = "Get the originals again?";
    if (s.kind == State::Offline) more = s.version ? std::format("You can play {} anyway. {}", toText(*s.version), s.more) : "The game has to be downloaded once. " + s.more;
    if (s.busy()) {
        text(m_body, 18, kEdge, m_bar + 20, colour, line);
        const float y = m_bar + 56, part = s.total ? std::clamp(float(double(s.done) / double(s.total)), 0.f, 1.f) : 0;
        d->AddRectFilled({px(kEdge), px(y)}, {px(kEdge + room), px(y + 14)}, card, px(7));
        if (part > 0) d->AddRectFilled({px(kEdge), px(y)}, {px(kEdge + std::max(14.f, room * part)), px(y + 14)}, gold, px(7));
        if (s.kind == State::Downloading && s.total) text(m_body, 15, kEdge + room, m_bar + 23, soft, std::format("{:.1f} of {:.1f} MB", double(s.done) / 1e6, double(s.total) / 1e6), 1);
        if (s.version && s.kind == State::Downloading) text(m_body, 15, kEdge, y + 24, quiet, "You have " + toText(*s.version));
    } else { // up to two lines each, so that nothing runs under the button
        const bool two = m_body->CalcTextSizeA(px(18), FLT_MAX, 0, line.c_str()).x > px(room);
        ImGui::SetCursorPos({px(kEdge), px(m_bar + 12)});
        ImGui::PushTextWrapPos(px(kEdge + room));
        ImGui::PushFont(m_body, px(two ? 16 : 18));
        ImGui::PushStyleColor(ImGuiCol_Text, vec(colour));
        ImGui::TextWrapped("%s", line.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
        if (!more.empty() && !two) {
            const std::string shown = fit(15, more, room);
            text(m_body, 15, kEdge, m_bar + 41, soft, shown);
            if (shown != more && ImGui::IsMouseHoveringRect({px(kEdge), px(m_bar + 38)}, {px(kEdge + room), px(m_bar + 62)})) ImGui::SetTooltip("%s", more.c_str());
        }
        if (s.version) text(m_body, 15, right - kPlay - 24, m_bar + 80, quiet, "Version " + toText(*s.version), 1);
    }
    ImGui::End();
    ImGui::PopFont();
    ImGui::Render();
    SDL_SetRenderDrawColor(m_renderer, 9, 7, 20, 255);
    SDL_RenderClear(m_renderer);
    banner();
    render(ImGui::GetDrawData());
    return press;
}

// ---------------------------------------------------------------- Dear ImGui with SDL's renderer, which works on every computer, also without Vulkan

void Window::updateTexture(ImTextureData& t) {
    if (t.Status == ImTextureStatus_WantCreate) {
        SDL_Texture* x = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, t.Width, t.Height);
        if (!x) throw std::runtime_error(std::string("cannot draw: ") + SDL_GetError());
        SDL_UpdateTexture(x, nullptr, t.GetPixels(), t.GetPitch());
        SDL_SetTextureBlendMode(x, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(x, SDL_SCALEMODE_LINEAR);
        t.SetTexID(ImTextureID(x));
        t.SetStatus(ImTextureStatus_OK);
    } else if (t.Status == ImTextureStatus_WantUpdates) {
        for (const ImTextureRect& r : t.Updates) {
            const SDL_Rect to{r.x, r.y, r.w, r.h};
            SDL_UpdateTexture(reinterpret_cast<SDL_Texture*>(t.TexID), &to, t.GetPixelsAt(r.x, r.y), t.GetPitch());
        }
        t.SetStatus(ImTextureStatus_OK);
    } else if (t.Status == ImTextureStatus_WantDestroy && t.UnusedFrames > 0) {
        SDL_DestroyTexture(reinterpret_cast<SDL_Texture*>(t.TexID));
        t.SetTexID(ImTextureID_Invalid);
        t.SetStatus(ImTextureStatus_Destroyed);
    }
}

void Window::render(ImDrawData* data) {
    if (data->Textures)
        for (ImTextureData* t : *data->Textures)
            if (t->Status != ImTextureStatus_OK) updateTexture(*t);
    std::vector<SDL_FColor> colours;
    for (const ImDrawList* l : data->CmdLists) {
        colours.clear();
        for (const ImDrawVert& v : l->VtxBuffer) {
            const ImVec4 c = ImGui::ColorConvertU32ToFloat4(v.col);
            colours.push_back({c.x, c.y, c.z, c.w});
        }
        for (const ImDrawCmd& c : l->CmdBuffer) {
            if (c.UserCallback) continue;
            const SDL_Rect clip{int(c.ClipRect.x), int(c.ClipRect.y), int(c.ClipRect.z - c.ClipRect.x), int(c.ClipRect.w - c.ClipRect.y)};
            if (clip.w <= 0 || clip.h <= 0) continue;
            SDL_SetRenderClipRect(m_renderer, &clip);
            const ImDrawVert* v = l->VtxBuffer.Data + c.VtxOffset;
            SDL_RenderGeometryRaw(m_renderer, reinterpret_cast<SDL_Texture*>(c.GetTexID()), &v->pos.x, sizeof *v, colours.data() + c.VtxOffset, sizeof(SDL_FColor), &v->uv.x, sizeof *v, l->VtxBuffer.Size - int(c.VtxOffset),
                                  l->IdxBuffer.Data + c.IdxOffset, int(c.ElemCount), sizeof(ImDrawIdx));
        }
    }
    SDL_SetRenderClipRect(m_renderer, nullptr);
}

} // namespace wz::launcher
