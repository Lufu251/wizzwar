#include "log.hpp"
#include "ui.hpp"
#include <cstring>
#include <format>
#include <imgui_internal.h> // RegisterUserTexture
#include <imgui_stdlib.h>
#include <stb_image.h>
#include <bit>

namespace wz {

bool Ui::back() {
    using S = Session::State;
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return true; // an open list closes by itself
    if (m_askLeave) return m_askLeave = false, true;
    if (!m_training.active() && (m_session.state == S::Connecting || m_session.state == S::Joining)) return m_session.disconnect(), true;
    const Screen from = trail.now();
    if (from == Screen::Connect) m_session.error.clear(); // otherwise the menu would show it again
    if (from == Screen::Training) m_training.error.clear();
    if (from == Screen::Connect || from == Screen::Settings) settingsChanged = true;
    rebinding = -1;
    return trail.back();
}

void Ui::resume() {
    paused = m_askLeave = false;
    trail.home();
}

void Ui::menus() {
    using S = Session::State;
    m_menu = true;
    if (tutorial.on() && !m_training.active()) tutorial.leave(m_training);
    if (m_training.active()) return connecting();
    if (!m_training.error.empty() && trail.now() == Screen::Main) trail.open(Screen::Training); // show why it ended
    if (m_session.state == S::Lobby) {
        // The last seconds can be heard, even if the player looks elsewhere
        const std::optional<double> startsIn = m_session.startsIn();
        const int seconds = startsIn ? int(std::ceil(*startsIn)) : 0;
        if (seconds != m_lobbyBeep && seconds > 0 && seconds <= 5) m_audio.play(Sound::Beep);
        m_lobbyBeep = seconds;
        switch (trail.now()) {
        case Screen::Settings: return settingsMenu();
        case Screen::Spellbook: return spellbook();
        case Screen::Magicks: return chooseMagicks();
        default: trail.home(); return lobby();
        }
    }
    if (m_session.state != S::Offline) return connecting();
    if (m_connectAttempted && !m_session.error.empty() && !(m_session.wrongPassword && m_return) && trail.now() == Screen::Main) trail.open(Screen::Connect); // show why we were dropped
    switch (trail.now()) {
    case Screen::Main: mainMenu(); break;
    case Screen::Training: trainingMenu(); break;
    case Screen::Connect: connectMenu(); break;
    case Screen::Settings: settingsMenu(); break;
    case Screen::Spellbook: spellbook(); break;
    case Screen::Magicks: chooseMagicks(); break;
    }
}

void Ui::mainMenu() {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    // The title stays above the panel: together they get smaller where there is no room
    const float wanted = m_scale, header = 238, need = std::max(m_panelNeed["##main"], 380.f);
    if (const float most = m_size.y * 0.86f / (header + need); most < m_scale) {
        m_scale = std::floor(most * 100) / 100;
        style();
    }
    ImTextureData* hat = picture(m_pictureDir / "icon/256.png", px(170));
    const float beside = hat ? px(182) : 0, wide = beside + m_title->CalcTextSizeA(px(150), FLT_MAX, 0, "Wizzwar").x, left = (m_size.x - wide) / 2, top = m_size.y * 0.12f;
    if (hat) d->AddImage(hat->GetTexRef(), {left, top - px(8)}, {left + px(170), top + px(162)});
    text(d, m_title, px(150), {left + beside, top}, IM_COL32(255, 212, 92, 255), "Wizzwar");
    for (int i = 0; i < kBasicElementCount; ++i) slot(d, Element(i), {m_size.x / 2 + (float(i) - 3.5f) * px(66), m_size.y * 0.12f + px(190)}, px(26));
    if ((m_returnAge += ImGui::GetIO().DeltaTime) > 0.5f) {
        m_return = m_rejoin.find();
        m_returnAge = 0;
    }
    const float room = m_size.y * 0.12f + px(header), half = px(need) / 2;
    if (beginPanel("##main", 440, 0, std::max(m_size.y * 0.66f, room + half) / m_size.y)) {
        if (m_return) {
            bool go = false;
            if (m_return->place.password) {
                ImGui::SetNextItemWidth(-1);
                go = ImGui::InputTextWithHint("##pw", "Password of the server", &password, ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
                if (m_session.wrongPassword) note(m_session.error, look::bad);
            }
            if (button(std::format("Return to match ({:.0f} s)###return", std::ceil(m_return->secondsLeft)).c_str(), {-1, 62}, true) || go) {
                m_connectAttempted = true;
                m_session.comeBack(m_return->place, m_return->place.password ? password : "", m_return->secondsLeft);
            }
        }
        if (advice) {
            static constexpr const char* names[] = {"Low", "Medium", "High"};
            note(std::format("Large fights may not run smoothly on this computer. The graphics preset \"{}\" suits it better and shows every spell just as clearly.", names[*advice]), look::gold);
            float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
            bool use = button(std::format("Use {}", names[*advice]).c_str(), {half, 46}, true);
            ImGui::SameLine();
            if (use || button("Keep High", {half, 46})) {
                if (use) m_settings.applyPreset(*advice);
                graphicsChanged = use;
                settingsChanged = true; // also when nothing changes: from now on there is a file, and this does not come again
                advice.reset();
            }
            ImGui::Spacing();
        }
        if (offerTutorial && !advice) {
            note("New here? The tutorial shows you how to cast in about five minutes.", look::gold);
            float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
            const bool yes = button("Start tutorial", {half, 46}, true);
            ImGui::SameLine();
            if (button("Not now", {half, 46}) || yes) {
                offerTutorial = false;
                settingsChanged = true; // from now on there is a file, and this does not come again
                if (yes) startTutorial();
            }
            ImGui::Spacing();
        }
        if (button("Play", {-1, 62}, !m_return && !(offerTutorial && !advice))) trail.open(Screen::Connect);
        if (button("Tutorial", {-1, 52})) startTutorial();
        if (button("Training", {-1, 52})) trail.open(Screen::Training);
        if (button("Spellbook", {-1, 52})) trail.open(Screen::Spellbook);
        if (button("Settings", {-1, 52})) trail.open(Screen::Settings);
        if (button("Quit", {-1, 52})) quit = true;
        if (!m_scene.missing.empty()) note(std::format("{} model file(s) are missing and shown as boxes. See ASSETS.md.", m_scene.missing.size()), {1, 0.75f, 0.4f, 1});
    }
    endPanel();
    if (m_scale != wanted) {
        m_scale = wanted;
        style();
    }
    text(d, m_body, px(16), {m_size.x - px(20), m_size.y - px(36)}, IM_COL32(200, 192, 225, 200), "Version " WZ_VERSION, 1);
}

void Ui::startTutorial() {
    if (offerTutorial) settingsChanged = true;
    offerTutorial = paused = m_connectAttempted = false;
    m_lessonStep = m_lessonTask = 0;
    tutorial.start(m_training, m_settings.name);
}

void Ui::tutorialMenu() {
    const bool end = tutorial.finished();
    if (beginPanel("##tutorial", end ? 560 : 440, 0)) {
        title(end ? "You are ready!" : "Tutorial", 44);
        auto leave = [&](Screen next) {
            tutorial.leave(m_training);
            m_training.stop();
            m_session.disconnect();
            resume();
            trail.open(next);
        };
        if (end) {
            note("That is all you need. The spellbook lists every mix, and the training lets you try them in peace.");
            ImGui::Spacing();
            if (button("Play with friends", {-1, 58}, true)) leave(Screen::Connect);
            if (button("Go on practising", {-1, 50})) leave(Screen::Training);
            if (button("Spellbook", {-1, 50})) trail.open(Screen::Spellbook);
            if (button("Main menu", {-1, 50})) leave(Screen::Main);
        } else {
            note(std::format("Step {} of {}: {}", tutorial.step() + 1, Tutorial::kSteps, tutorial.title()));
            ImGui::Spacing();
            if (button("Resume", {-1, 58}, true)) paused = false;
            if (button("Repeat this step", {-1, 50})) tutorial.repeat(), paused = false;
            if (button("Skip this step", {-1, 50})) tutorial.skip(), paused = false;
            if (button("Spellbook", {-1, 50})) trail.open(Screen::Spellbook);
            if (button("Settings", {-1, 50})) trail.open(Screen::Settings);
            if (button("Leave the tutorial", {-1, 50})) leave(Screen::Main);
        }
    }
    endPanel();
}

void Ui::join(std::string host, int port) {
    // Forgive spaces and an address pasted as host:port
    std::erase(host, ' ');
    if (size_t c = host.find(':'); c != std::string::npos && host.find(':', c + 1) == std::string::npos) {
        if (int p = std::atoi(host.c_str() + c + 1); p > 0 && p < 65536) port = p;
        host.resize(c);
    }
    m_settings.address = host;
    m_settings.port = port;
    const std::string where = std::format("{}:{}", host, port);
    if (!m_passwordFor.empty() && m_passwordFor != where) password.clear();
    m_passwordFor = password.empty() ? "" : where;
    settingsChanged = m_connectAttempted = m_askPassword = true;
    m_session.connect(host, u16(port), m_settings.name, password, m_settings.simulateLag);
}

// One click brings the player back to where they have been
void Ui::recentServers() {
    note("Where you have been");
    const RecentServer *go = nullptr, *forget = nullptr;
    for (const RecentServer& r : m_settings.servers) {
        ImGui::PushID(&r);
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        const float h = px(46), w = ImGui::GetContentRegionAvail().x - h - px(8);
        if (ImGui::InvisibleButton("join", {w, h}, ImGuiButtonFlags_EnableNav)) go = &r;
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(corner, {corner.x + w, corner.y + h}, ImGui::GetColorU32(ImLerp(ImGui::GetStyleColorVec4(ImGuiCol_Button), ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered), feel())), px(9));
        const std::string where = r.port == kDefaultPort ? r.address : std::format("{}:{}", r.address, r.port);
        const std::string at = fit(m_body, px(16), where, w * 0.45f);
        const float left = w - m_body->CalcTextSizeA(px(16), FLT_MAX, 0, at.c_str()).x - px(44);
        text(d, m_title, px(22), {corner.x + px(14), corner.y + px(10)}, IM_COL32_WHITE, fit(m_title, px(22), r.name.empty() ? where : r.name, left), 0, false);
        text(d, m_body, px(16), {corner.x + w - px(14), corner.y + px(14)}, IM_COL32(200, 194, 225, 255), at, 1, false);
        ImGui::SameLine(0, px(8));
        const ImVec2 x = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("forget", {h, h}, ImGuiButtonFlags_EnableNav)) forget = &r;
        const ImU32 col = ImGui::GetColorU32(ImLerp(look::quiet, look::bad, feel()));
        const ImVec2 mid{x.x + h / 2, x.y + h / 2};
        for (float side : {-1.f, 1.f}) d->AddLine({mid.x - px(7), mid.y - side * px(7)}, {mid.x + px(7), mid.y + side * px(7)}, col, px(3));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Forget this server");
        ImGui::PopID();
    }
    if (go || forget) m_audio.play(Sound::Click);
    if (go) {
        const RecentServer r = *go;
        join(r.address, r.port);
    } else if (forget) {
        m_settings.servers.erase(m_settings.servers.begin() + (forget - m_settings.servers.data()));
        settingsChanged = true;
    }
}

void Ui::connectMenu() {
    if (beginPanel("##connect", 620, 0)) {
        title("Join a server", 44);
        ImGui::Spacing();
        auto row = [&](const char* label) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(px(210));
            ImGui::SetNextItemWidth(-1);
        };
        row("Your name");
        bool go = ImGui::InputText("##name", &m_settings.name, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        if (!m_settings.servers.empty()) {
            recentServers();
            ImGui::Spacing();
            note("Or somewhere else");
        }
        row("Server address");
        go |= ImGui::InputText("##addr", &m_settings.address, ImGuiInputTextFlags_EnterReturnsTrue);
        row("Port");
        ImGui::InputInt("##port", &m_settings.port, 0);
        m_settings.port = glm::clamp(m_settings.port, 1, 65535);
        row("Password");
        if (m_askPassword && m_session.wantsPassword && m_session.state == Session::State::Offline) ImGui::SetKeyboardFocusHere();
        if (m_session.state == Session::State::Offline) m_askPassword = false;
        if (ImGui::InputTextWithHint("##pw", "only if the server has one", &password, ImGuiInputTextFlags_Password)) m_passwordFor.clear(); // for the next one that is joined
        go |= ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
        if (!m_session.error.empty()) note(m_session.error, look::bad);
        if (m_settings.simulateLag) note("A bad connection is simulated: the game will stutter. Turn this off to play.", look::warn);
        if (ImGui::TreeNodeEx("For testing", ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_FramePadding | (m_settings.simulateLag ? ImGuiTreeNodeFlags_DefaultOpen : 0))) {
            if (ImGui::Checkbox("Simulate a bad connection", &m_settings.simulateLag)) m_audio.play(Sound::Click);
            if (m_settings.simulateLag) {
                row("Extra ping");
                ImGui::SliderInt("##lat", &m_settings.simLatency, 0, 500, "%d ms");
                row("Jitter");
                ImGui::SliderInt("##jit", &m_settings.simJitter, 0, 100, "%d ms");
                row("Packet loss");
                float pct = m_settings.simLoss * 100;
                if (ImGui::SliderFloat("##loss", &pct, 0, 30, "%.0f %%")) m_settings.simLoss = pct / 100;
            }
        }
        ImGui::Spacing();
        float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
        if (button("Back", {half, 56})) back();
        ImGui::SameLine();
        if (button("Join", {half, 56}, true) || go) join(m_settings.address, m_settings.port);
    }
    endPanel();
}

void Ui::lostConnection() {
    if (beginPanel("##lost", 460, 0)) {
        title("Connection lost", 40);
        note("Trying to bring you back" + std::string(size_t(m_time * 3) % 4, '.'));
        note(std::format("Your place in the match is reserved for {:.0f} more seconds.", std::ceil(m_session.secondsLeft())));
        ImGui::Spacing();
        if (button("Give up", {-1, 52})) {
            m_session.disconnect();
            trail.home();
        }
    }
    endPanel();
}

void Ui::connecting() {
    if (m_session.state == Session::State::Lost) return lostConnection();
    if (beginPanel("##connecting", 460, 0)) {
        bool training = m_training.active();
        title(tutorial.on() ? "Starting tutorial" : training ? "Starting training" : "Connecting", 40);
        note((training ? "One moment" : m_settings.address) + std::string(size_t(m_time * 3) % 4, '.'));
        if (button("Cancel", {-1, 52})) {
            m_training.stop();
            m_session.disconnect();
        }
    }
    endPanel();
}

// Which map to practise on. Also shown during training, to change it.
void Ui::trainingMenu() {
    if (beginPanel("##training", 1170, 0)) {
        title("Training", 44);
        note("Practise alone against dummies. This needs no server and no network.");
        ImGui::Spacing();
        const std::vector<std::string> maps = m_training.maps();
        if (std::find(maps.begin(), maps.end(), m_chosenMap) == maps.end()) m_chosenMap = maps.empty() ? "" : maps[0];
        constexpr int kColumns = 5;
        size_t rows = std::min<size_t>((maps.size() + kColumns - 1) / kColumns, 3); // more than that scroll
        ImGui::BeginChild("maps", {0, px(float(std::max<size_t>(rows, 1)) * 198 + 4)}, ImGuiChildFlags_NavFlattened);
        for (size_t i = 0; i < maps.size(); ++i) {
            if (i % kColumns) ImGui::SameLine(0, px(10));
            ImGui::PushID(int(i));
            static constexpr const char* sizes[] = {"Small", "Medium", "Large"};
            const Arena* a = mapFile(maps[i]);
            if (mapCard(maps[i], a ? a->title : maps[i], a ? sizes[size_t(a->size)] : "Damaged map file", false, maps[i] == m_chosenMap)) m_chosenMap = maps[i];
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (maps.empty()) note("No maps found. The folder data/maps next to the game is missing.", look::bad);
        if (!m_training.error.empty()) note(m_training.error, look::bad);
        magickRow("Your magicks");
        ImGui::Spacing();
        float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
        if (button("Back", {half, 56})) back();
        ImGui::SameLine();
        ImGui::BeginDisabled(m_chosenMap.empty());
        if (button("Start", {half, 56}, true)) {
            resume();
            m_connectAttempted = false;
            m_training.start(m_chosenMap, m_settings.name);
        }
        ImGui::EndDisabled();
    }
    endPanel();
}

void Ui::trainingPanel() {
    TrainingOptions& o = m_training.options;
    bool changed = false;
    auto row = [&](const char* label) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(px(130));
    };
    row("Dummies");
    ImGui::SetNextItemWidth(-1);
    changed |= ImGui::SliderInt("##dummies", &o.dummies, 0, kMaxDummies, "%d", ImGuiSliderFlags_AlwaysClamp);
    row("They");
    auto choice = [&](const char* const* names, int n, int columns, int now) { // returns the one that is chosen
        const float w = (ImGui::GetContentRegionAvail().x - float(columns - 1) * ImGui::GetStyle().ItemSpacing.x) / float(columns) / m_scale;
        for (int i = 0; i < n; ++i) {
            if (i % columns) ImGui::SameLine();
            else if (i) ImGui::SetCursorPosX(px(130));
            if (button(names[i], {w, 42}, now == i) && now != i) now = i, changed = true;
        }
        return now;
    };
    static constexpr const char* modes[] = {"Stand still", "Walk", "Raise barriers", "Cast spells"};
    o.mode = DummyMode(choice(modes, 4, 2, int(o.mode)));
    if (o.mode == DummyMode::Cast) {
        row("Spell");
        static constexpr const char* spells[] = {"Beam", "Rock", "Spray", "Lightning", "Mixed"};
        o.spell = DummySpell(choice(spells, 5, 3, int(o.spell)));
        ImGui::SetCursorPosX(px(130));
        note("They cast when they see you and you are close enough.");
    }
    row("Cooldowns");
    if (ImGui::Checkbox("##cooldowns", &o.cooldowns)) {
        m_audio.play(Sound::Click);
        changed = true;
    }
    ImGui::SameLine();
    note(o.cooldowns ? "On, as in a match" : "Off: cast again at once");
    if (changed) m_training.apply();
    magickRow("Magicks");
    if (button("Reset health, cooldowns and dummies", {-1, 46})) m_training.apply(1);
}

ImTextureData* Ui::picture(const std::filesystem::path& file, float width) {
    const std::string id = file.string();
    if (auto it = m_pictures.find(id); it != m_pictures.end()) return it->second.get();
    auto& t = m_pictures[id];
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(id.c_str(), &w, &h, &n, 4);
    if (!px) return nullptr;
    while (float(w) >= width * 2 && h > 1) { // small copies are not blurred by the graphics card, so do it here
        for (int y = 0; y < h / 2; ++y)
            for (int x = 0; x < w / 2; ++x)
                for (int c = 0; c < 4; ++c) {
                    const unsigned char* p = px + (size_t(y) * 2 * size_t(w) + size_t(x) * 2) * 4 + c;
                    px[(size_t(y) * size_t(w / 2) + size_t(x)) * 4 + size_t(c)] = (unsigned char)((p[0] + p[4] + p[w * 4] + p[w * 4 + 4] + 2) / 4);
                }
        w /= 2;
        h /= 2;
    }
    t = std::make_unique<ImTextureData>();
    t->Create(ImTextureFormat_RGBA32, w, h);
    std::memcpy(t->GetPixels(), px, size_t(w) * size_t(h) * 4);
    stbi_image_free(px);
    t->SetStatus(ImTextureStatus_WantCreate);
    ImGui::RegisterUserTexture(t.get());
    return t.get();
}

// Our own copy of a map, or null if there is none or it is damaged
const Arena* Ui::mapFile(const std::string& id) {
    if (!m_mapFiles.contains(id)) {
        auto& f = m_mapFiles[id];
        try {
            if (id.empty() || id.find_first_of("/\\.") != std::string::npos) throw std::runtime_error("bad name");
            std::string text = readTextFile(m_mapDir / (id + ".json"));
            f = {std::make_unique<Arena>(parseArena(id, text)), mapChecksum(text)};
        } catch (const std::exception&) {} // the server has a map that we do not: it sends it when the match starts
    }
    return m_mapFiles[id].first.get();
}

const Arena* Ui::nextMap() {
    if (m_training.active()) return mapFile(m_training.map);
    if (m_session.state == Session::State::Lobby) { // the server has already counted the votes
        const Arena* a = mapFile(m_session.roster.mapId);
        for (const auto& m : m_session.serverMaps)
            if (a && m.id == a->id && m.checksum == a->checksum) return a;
        return nullptr;
    }
    return trail.now() == Screen::Training && m_session.state == Session::State::Offline ? mapFile(m_chosenMap) : nullptr;
}

void Ui::mapLoading(bool title) {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    d->AddRectFilled({0, 0}, im(m_size), IM_COL32(14, 11, 28, 255));
    if (title && m_scene.arena()) text(d, m_title, px(60), {m_size.x / 2, m_size.y * 0.45f}, IM_COL32(235, 230, 250, 255), m_scene.arena()->title, 0.5f);
}

// How a map looks. Without a picture a small plan: walls light, low cover dark, water blue, spawns in the team colours.
void Ui::mapPreview(const std::string& id, glm::vec2 size) {
    ImVec2 corner = ImGui::GetCursorScreenPos();
    glm::vec2 s{px(size.x), px(size.y)}, o{corner.x, corner.y};
    ImGui::Dummy(im(s));
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(im(o), im(o + s), IM_COL32(14, 11, 28, 255), px(8));
    const Arena* a = mapFile(id);
    if (ImTextureData* t = a ? mapPicture(id, s.x) : nullptr) { // fills the frame, cut at the sides that are too long
        float have = float(t->Width) / float(t->Height), want = s.x / s.y;
        glm::vec2 cut = have > want ? glm::vec2((1 - want / have) / 2, 0) : glm::vec2(0, (1 - have / want) / 2);
        return d->AddImageRounded(t->GetTexRef(), im(o), im(o + s), im(cut), im(1.f - cut), IM_COL32_WHITE, px(8));
    }
    if (!a) return text(d, m_body, px(18), o + s * 0.5f - glm::vec2(0, px(9)), IM_COL32(160, 155, 185, 255), "No preview", 0.5f);
    glm::vec2 mid = o + s * 0.5f;
    float k = std::min(s.x / a->half.x, s.y / a->half.y) * 0.47f;
    auto shape = [&](bool circle, const Obb& b, ImU32 c) {
        if (circle) return d->AddCircleFilled(im(mid + b.pos * k), b.half.x * k, c, 20);
        ImVec2 p[4];
        for (int i = 0; i < 4; ++i) p[i] = im(mid + (b.pos + dirToWorld(b, vec2(i == 0 || i == 3 ? -b.half.x : b.half.x, i < 2 ? -b.half.y : b.half.y))) * k);
        d->AddConvexPolyFilled(p, 4, c);
    };
    if (a->round) d->AddCircleFilled(im(mid), a->radius * k, IM_COL32(58, 52, 88, 255), 48);
    else d->AddRectFilled(im(mid - a->half * k), im(mid + a->half * k), IM_COL32(58, 52, 88, 255), px(3));
    for (const Zone& w : a->water) shape(w.isCircle, w.box, IM_COL32(52, 110, 160, 255));
    for (const Zone& w : a->ice) shape(w.isCircle, w.box, IM_COL32(150, 195, 220, 255));
    for (const Gap& g : a->gaps) shape(g.zone.isCircle, g.zone.box, g.fill == GapFill::Lava ? IM_COL32(235, 95, 30, 255) : g.fill == GapFill::Water ? IM_COL32(25, 62, 120, 255) : IM_COL32(8, 6, 16, 255));
    for (const Obstacle& b : a->obstacles)
        if (!b.gap) shape(b.isCircle, b.box, b.low ? IM_COL32(112, 104, 140, 255) : IM_COL32(205, 198, 228, 255));
    for (vec2 p : a->points) d->AddCircle(im(mid + p * k), std::max(px(4), 3.5f * k), IM_COL32(255, 220, 120, 255), 20, px(2));
    for (int t = 0; t < 2; ++t)
        for (const Spawn& p : a->teamSpawns[t]) d->AddCircleFilled(im(mid + p.pos * k), std::max(px(2.5f), 0.7f * k), t ? IM_COL32(255, 100, 90, 255) : IM_COL32(110, 155, 255, 255), 12);
}

// A picture with a name to click on. marked: filled and golden, mine: white frame
static constexpr glm::vec2 kMapCard{212, 186};
bool Ui::mapCard(const std::string& id, const std::string& name, const std::string& info, bool marked, bool mine) {
    ImDrawList* c = ImGui::GetWindowDrawList();
    ImGui::BeginGroup();
    ImVec2 corner = ImGui::GetCursorScreenPos();
    glm::vec2 o{corner.x, corner.y}, s{px(kMapCard.x), px(kMapCard.y)};
    bool clicked = ImGui::InvisibleButton("card", im(s), ImGuiButtonFlags_EnableNav);
    if (clicked) m_audio.play(Sound::Click);
    const float shine = feel();
    c->AddRectFilled(im(o), im(o + s), marked ? IM_COL32(78, 60, 132, 255) : ImAlphaBlendColors(IM_COL32(36, 30, 62, 255), IM_COL32(70, 60, 112, int(255 * shine))), px(10));
    ImGui::SetCursorScreenPos({corner.x + px(6), corner.y + px(6)});
    mapPreview(id, {kMapCard.x - 12, 124});
    c->AddRect(im(o + px(1)), im(o + s - px(1)), mine ? IM_COL32(255, 255, 255, 255) : marked ? IM_COL32(255, 205, 80, 255) : ImAlphaBlendColors(IM_COL32(80, 70, 120, 255), IM_COL32(150, 130, 215, int(255 * shine))), px(10), px(mine || marked ? 3.f : 1.f));
    text(c, m_title, px(20), o + glm::vec2(px(10), px(133)), IM_COL32_WHITE, fit(m_title, px(20), name, s.x - px(20)), 0, false);
    text(c, m_body, px(15), o + glm::vec2(px(10), px(159)), IM_COL32(190, 184, 215, 255), fit(m_body, px(15), info, s.x - px(20)), 0, false);
    ImGui::EndGroup();
    return clicked;
}

// The maps to choose from and the modes. Dots in the colours of the players show who wants what.
void Ui::voting() {
    const RosterMsg& r = m_session.roster;
    const RosterEntry* me = m_session.player(m_session.slot);
    std::string myMap = me && me->mapVote < r.candidates.size() ? r.candidates[me->mapVote].id : "";
    const bool myRematch = !myMap.empty() && r.candidates[me->mapVote].rematch;
    u8 myMode = me ? me->modeVote : kNoVote;
    ImDrawList* d = ImGui::GetWindowDrawList();
    auto dots = [&](ImDrawList* d, glm::vec2 at, auto&& votedForThis) { // from the right to the left
        for (const RosterEntry& p : r.players) {
            if (!votedForThis(p)) continue;
            d->AddCircleFilled(im(at), px(7), toU32(glm::mix(playerColor(p.slot, p.team, r.mode), glm::vec3(1), 0.25f)), 16);
            d->AddCircle(im(at), px(7), IM_COL32(12, 8, 24, 255), 16, px(1.5f));
            at.x -= px(17);
        }
    };
    static constexpr const char* sizes[] = {"Small", "Medium", "Large"};
    ImGui::BeginChild("maps", {0, px(kMapCard.y + (r.candidates.size() > 4 ? 22 : 6))}, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_HorizontalScrollbar);
    ImDrawList* c = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < r.candidates.size(); ++i) {
        const MapChoice& m = r.candidates[i];
        if (i) ImGui::SameLine(0, px(12));
        ImGui::PushID(int(i));
        ImVec2 corner = ImGui::GetCursorScreenPos();
        const bool mine = m.id == myMap && bool(m.rematch) == myRematch, next = m.id == r.mapId && m.rematch == r.rematch;
        const std::string info = m.rematch ? std::format("{}, {}", m.title, modeTitle(m.mode)) : std::format("{}, {} to {}", sizes[size_t(m.size)], std::max<int>(m.least, 2), m.most);
        if (mapCard(m.id, m.rematch ? "Rematch" : m.title, info, next, mine)) m_session.vote(mine ? "" : m.id, myMode, !mine && m.rematch);
        dots(c, {corner.x + px(kMapCard.x - 16), corner.y + px(168)}, [&](const RosterEntry& p) { return p.mapVote == i; });
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!r.modeVote || m_session.connected() < 2) return;
    float third = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3 / m_scale;
    for (int i = 1; i < kModeCount; ++i) {
        if (i > 1) ImGui::SameLine();
        ImVec2 corner = ImGui::GetCursorScreenPos();
        if (button(modeTitle(Mode(i)), {third, 46}, r.mode == Mode(i))) m_session.vote(myMap, myMode == i ? kNoVote : u8(i), myRematch);
        if (myMode == i) d->AddRect(corner, {corner.x + px(third), corner.y + px(46)}, IM_COL32_WHITE, px(10), px(3));
        dots(d, {corner.x + px(third - 14), corner.y + px(12)}, [&](const RosterEntry& p) { return p.modeVote == i; });
    }
}

// Somebody in the lobby: a tick or an empty circle, the name, and at the right how it stands with them
void Ui::lobbyRow(const RosterEntry& p, const std::string& state, ImVec4 color, int ready) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x - px(10), size = px(19), h = px(30), right = m_body->CalcTextSizeA(px(17), FLT_MAX, 0, state.c_str()).x;
    if (p.slot == m_session.slot) d->AddRectFilled(o, {o.x + w, o.y + h}, IM_COL32(255, 255, 255, 18), px(7));
    float x = o.x + px(8);
    if (ready >= 0) {
        const ImVec2 c{x + px(9), o.y + h / 2};
        if (ready) {
            d->AddCircleFilled(c, px(9), ImGui::GetColorU32(look::good), 24);
            const ImVec2 tick[] = {{c.x - px(4.5f), c.y}, {c.x - px(1), c.y + px(3.5f)}, {c.x + px(4.5f), c.y - px(3.5f)}};
            d->AddPolyline(tick, 3, IM_COL32(20, 50, 25, 255), 0, px(2.5f));
        } else d->AddCircle(c, px(8), ImGui::GetColorU32(look::quiet), 24, px(2));
        x += px(28);
    }
    const std::string name = p.name + (p.slot == m_session.slot ? " (you)" : "");
    text(d, m_body, size, {x, o.y + px(4)}, toU32(glm::mix(playerColor(p.slot, p.team, m_session.roster.mode), glm::vec3(1), 0.25f)), fit(m_body, size, name, o.x + w - right - px(20) - x), 0, false);
    text(d, m_body, px(17), {o.x + w - px(8), o.y + px(5)}, ImGui::GetColorU32(color), state, 1, false);
    ImGui::Dummy({w, h});
}

void Ui::runningMatch() {
    const RosterMsg& r = m_session.roster;
    const bool teams = isTeamMode(r.mode);
    if (beginPanel("##running", 860, 0)) {
        title(m_session.serverName.c_str(), 42);
        note("A match is running. Join it now, or wait here for the next one.");
        ImGui::Spacing();
        mapPreview(r.mapId, {250, 165});
        ImGui::SameLine(0, px(20));
        ImGui::BeginGroup();
        ImGui::PushFont(m_title, px(32));
        ImGui::TextUnformatted(r.mapTitle.c_str());
        ImGui::PopFont();
        note(modeTitle(r.mode), look::bright);
        ImGui::PushFont(m_title, px(36));
        if (teams) {
            ImGui::TextColored({0.5f, 0.68f, 1, 1}, "Blue %d", r.teamScore[0]);
            ImGui::SameLine(0, px(26));
            ImGui::TextColored({1, 0.45f, 0.4f, 1}, "%d Red", r.teamScore[1]);
        } else ImGui::Text("Round %d", r.round);
        ImGui::PopFont();
        if (teams && r.timeLeft > 0) note(std::format("{}:{:02} left", r.timeLeft / 60, r.timeLeft % 60));
        ImGui::EndGroup();
        ImGui::Spacing();
        const float gap = ImGui::GetStyle().ItemSpacing.y;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, px(3)});
        ImGui::BeginChild("who", {0, px(264)}, ImGuiChildFlags_NavFlattened);
        for (bool playing : {true, false})
            for (const RosterEntry& p : r.players) {
                if (bool(p.playing) != playing) continue;
                const std::string st = p.lostFor ? std::format("Lost the connection ({} s)", p.lostFor) : !playing ? "In the lobby" : teams ? std::format("{} kills, {} deaths", p.kills, p.deaths) : std::format("{} rounds, {} kills", p.score, p.kills);
                lobbyRow(p, st, p.lostFor ? look::warn : look::quiet, -1);
            }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::Dummy({1, std::max(0.f, gap - px(8))});
        note(teams ? "You get into the team with fewer wizards." : "You play from the next round on.");
        magickRow("Your magicks");
        ImGui::Spacing();
        float third = (ImGui::GetContentRegionAvail().x - 3 * ImGui::GetStyle().ItemSpacing.x) / 4 / m_scale;
        if (button("Leave", {third, 56})) {
            m_session.disconnect();
            trail.home();
        }
        ImGui::SameLine();
        if (button("Settings", {third, 56})) trail.open(Screen::Settings);
        ImGui::SameLine();
        if (button("Spellbook", {third, 56})) trail.open(Screen::Spellbook);
        ImGui::SameLine();
        if (button("Join match", {third, 56}, true)) m_session.joinMatch();
    }
    endPanel();
}

void Ui::lobby() {
    const RosterMsg& r = m_session.roster;
    const std::optional<double> startsIn = m_session.startsIn();
    const int seconds = startsIn ? int(std::ceil(*startsIn)) : 0;
    if (r.inMatch && r.mode != Mode::Sandbox) return runningMatch();
    const RosterEntry* me = m_session.player(m_session.slot);
    bool vote = !r.candidates.empty();
    if (beginPanel("##lobby", vote ? 960 : 860, 0)) {
        const char* color = r.waitFor == 1 ? "red" : "blue";
        if (startsIn) {
            ImGui::PushStyleColor(ImGuiCol_Text, {1, 0.84f, 0.36f, 1});
            title(seconds > 0 ? std::format("The match starts in {}", seconds).c_str() : std::format("Waiting for the {} team", color).c_str(), 42);
            ImGui::PopStyleColor();
        } else title(m_session.serverName.c_str(), 42);
        bool alone = m_session.connected() < 2, teams = !alone && isTeamMode(r.mode);
        std::string mode = alone ? "Sandbox" : modeTitle(r.mode);
        if (vote) {
            note(alone ? "Choose where to practise" : "Vote for the next map and mode");
            voting();
        } else {
            mapPreview(r.mapId, {250, 165});
            ImGui::SameLine(0, px(20));
        }
        ImGui::BeginGroup();
        if (vote) {
            note(std::format("Next: {} on {}", mode, r.mapTitle), look::gold);
            if (!alone) {
                const auto ready = std::count_if(r.players.begin(), r.players.end(), [](const RosterEntry& p) { return p.ready && !p.lostFor; });
                const std::string t = std::format("{} of {} ready", ready, m_session.connected());
                ImGui::SameLine();
                ImGui::SetCursorPosX(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(t.c_str()).x);
                ImGui::TextColored(ready * 2 > m_session.connected() ? look::good : look::soft, "%s", t.c_str());
            }
        } else {
        ImGui::PushFont(m_title, px(32));
        ImGui::TextUnformatted(r.mapTitle.c_str());
        ImGui::PopFont();
        static constexpr const char* sizes[] = {"Duel map", "Medium map", "Large map"};
        note(std::format("{}, best with {} to {} wizards", sizes[size_t(r.mapSize)], std::max<int>(r.mapMin, 2), r.mapMax));
        note(mode, look::bright);
        note(std::format("{} of {} wizards here", r.players.size(), r.maxPlayers));
        }
        for (const auto& m : m_session.serverMaps)
            if (m.id == r.mapId && m_mapFiles[m.id].second != m.checksum) note("This server has its own version of the map. You will play that one.", look::warn);
        ImGui::EndGroup();
        ImGui::Spacing();
        auto entry = [&](const RosterEntry& p) {
            lobbyRow(p, p.lostFor ? std::format("Lost ({} s)", p.lostFor) : p.ready ? "Ready" : "Not ready", p.lostFor ? look::warn : p.ready ? look::good : look::quiet, p.ready);
        };
        // Two columns: the teams, or everybody one after the other
        if (ImGui::BeginTable("teams", 2, ImGuiTableFlags_SizingStretchSame | (teams ? ImGuiTableFlags_BordersInnerV : 0))) {
            ImGui::TableNextRow();
            const size_t half = std::max<size_t>((r.players.size() + 1) / 2, 4);
            for (int t = 0; t < 2; ++t) {
                ImGui::TableNextColumn();
                if (teams) {
                    ImGui::PushFont(m_title, px(28));
                    ImGui::TextColored(t ? look::red : look::blue, t ? "Red team" : "Blue team");
                    ImGui::PopFont();
                }
                int n = 0;
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, px(3)});
                ImGui::BeginChild(t ? "red" : "blue", {0, px(teams && !vote ? 190 : teams ? 150 : 134)}, ImGuiChildFlags_NavFlattened);
                for (size_t i = 0; i < r.players.size(); ++i)
                    if (teams ? r.players[i].team == t : (i >= half) == (t == 1)) {
                        entry(r.players[i]);
                        ++n;
                    }
                if (n == 0 && teams) note("Empty");
                ImGui::EndChild();
                ImGui::PopStyleVar();
                if (!teams) continue;
                if (me && me->team != t) {
                    if (button(t ? "Join red" : "Join blue", {-1, 46})) m_session.setTeam(t);
                } else ImGui::Dummy({1, px(46)});
                ImGui::GetCurrentWindow()->DC.PrevLineTextBaseOffset = 0; // otherwise the button moves the heading of the next column
            }
            ImGui::EndTable();
        }
        std::string info = alone ? "You are alone: getting ready starts a sandbox with training dummies."
                         : r.waitFor != kNoTeam ? std::format("The {} team needs a wizard who is ready.", color)
                         : startsIn ? "Whoever is not ready stays here and can join later."
                         : r.countdown ? std::format("The match starts when everyone is ready, or {} seconds after more than half are.", r.countdown) : "The match starts when everyone is ready.";
        if (!r.notice.empty()) info = r.notice + (r.notice.back() == '!' || r.notice.back() == '.' ? "  " : ".  ") + info;
        magickRow("Your magicks");
        note(info);
        ImGui::Spacing();
        const bool mix = teams && r.shuffleIn != kNoShuffle;
        const int buttons = mix ? 5 : 4;
        float third = (ImGui::GetContentRegionAvail().x - float(buttons - 1) * ImGui::GetStyle().ItemSpacing.x) / float(buttons) / m_scale;
        if (button("Leave", {third, 56})) {
            m_session.disconnect();
            trail.home();
        }
        ImGui::SameLine();
        if (button("Settings", {third, 56})) trail.open(Screen::Settings);
        ImGui::SameLine();
        if (button("Spellbook", {third, 56})) trail.open(Screen::Spellbook);
        ImGui::SameLine();
        if (mix) {
            ImGui::BeginDisabled(r.shuffleIn > 0);
            if (button(r.shuffleIn > 0 ? std::format("Mix teams ({})###mix", r.shuffleIn).c_str() : "Mix teams###mix", {third, 56})) m_session.shuffleTeams();
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        bool ready = me && me->ready;
        if (button(ready ? "Not ready" : alone ? "Start sandbox" : "Ready!", {third, 56}, !ready)) m_session.setReady(!ready);
    }
    endPanel();
}

void Ui::pauseMenu() {
    m_menu = true;
    if (trail.now() == Screen::Settings) return settingsMenu();
    if (trail.now() == Screen::Spellbook) return spellbook();
    if (trail.now() == Screen::Magicks) return chooseMagicks();
    if (tutorial.on()) return tutorialMenu();
    if (trail.now() == Screen::Training) return trainingMenu();
    const bool training = m_training.active(), sandbox = !training && m_session.matchInfo.mode == Mode::Sandbox;
    auto leave = [&] {
        m_training.stop();
        m_session.disconnect();
        resume();
    };
    if (m_askLeave) {
        if (beginPanel("##leave", 520, 0)) {
            title("Leave the match?", 40);
            note("The others play on without you. You give up your place and what you have scored.");
            ImGui::Spacing();
            const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
            if (button("Stay", {half, 56}, true)) resume();
            ImGui::SameLine();
            if (button("Leave", {half, 56})) leave();
        }
        return endPanel();
    }
    if (beginPanel("##pause", training ? 620 : 440, 0)) {
        title(training ? "Training" : "Menu", 44);
        if (training) {
            trainingPanel();
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
        } else note("The match goes on while this menu is open.");
        if (sandbox && button("Choose magicks", {-1, 50})) trail.open(Screen::Magicks);
        if (button("Resume", {-1, 58}, true)) resume();
        if (button("Spellbook", {-1, 50})) trail.open(Screen::Spellbook);
        if (button("Settings", {-1, 50})) trail.open(Screen::Settings);
        if (training && button("Change map", {-1, 50})) m_chosenMap = m_training.map, trail.open(Screen::Training);
        if (sandbox && button("End sandbox", {-1, 50})) {
            m_session.leaveSandbox();
            resume();
        }
        if (button(training ? "Main menu" : sandbox ? "Leave the server" : "Leave the match", {-1, 50})) {
            if (training || sandbox || m_lastPhase == Phase::MatchEnd) leave(); // nothing is lost
            else m_askLeave = true;
        }
    }
    endPanel();
}

void Ui::settingsMenu() {
    if (!beginPanel("##settings", 900, 1000)) return endPanel();
    const std::optional<double> startsIn = m_session.state == Session::State::Lobby ? m_session.startsIn() : std::nullopt;
    title(startsIn ? std::format("The match starts in {}", std::max(0, int(std::ceil(*startsIn)))).c_str() : "Settings", 44);
    static constexpr const char* tabs[] = {"Game", "Graphics", "Sound", "Controls"};
    float fourth = (ImGui::GetContentRegionAvail().x - 3 * ImGui::GetStyle().ItemSpacing.x) / 4 / m_scale;
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        if (button(tabs[i], {fourth, 46}, m_settingsTab == i)) m_settingsTab = i, rebinding = -1;
    }
    ImGui::Spacing();
    const char* help = nullptr;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {px(14), px(7)});
    ImGui::BeginChild("body", {0, -px(128)}, ImGuiChildFlags_NavFlattened);
    float rowTop = 0;
    auto row = [&](const char* label) {
        rowTop = ImGui::GetCursorScreenPos().y;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(px(330));
        ImGui::SetNextItemWidth(-px(6));
    };
    auto explain = [&](const char* t) { // for the row above, when the mouse or the keyboard is on it
        const ImVec2 p = ImGui::GetWindowPos();
        if ((ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({p.x, rowTop}, {p.x + ImGui::GetWindowWidth(), ImGui::GetItemRectMax().y})) || (ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible)) help = t;
    };
    auto heading = [&](const char* t) {
        if (ImGui::GetCursorPosY() > px(10)) ImGui::Dummy({1, px(4)});
        ImGui::PushFont(m_title, px(22));
        ImGui::TextColored(look::gold, "%s", t);
        ImGui::PopFont();
    };
    bool gfx = false;
    auto combo = [&](const char* label, int& value, std::initializer_list<std::pair<const char*, int>> options, const char* what) {
        row(label);
        const char* now = "?";
        for (auto& o : options)
            if (o.second == value) now = o.first;
        ImGui::PushID(label);
        if (ImGui::BeginCombo("##c", now)) {
            for (auto& o : options)
                if (ImGui::Selectable(o.first, o.second == value)) {
                    value = o.second;
                    gfx = true;
                    m_audio.play(Sound::Click);
                }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        explain(what);
    };
    auto check = [&](const char* label, bool& v, const char* what) {
        row(label);
        ImGui::PushID(label);
        bool c = ImGui::Checkbox("##k", &v);
        ImGui::PopID();
        explain(what);
        if (c) m_audio.play(Sound::Click);
        return c;
    };
    auto percent = [&](const char* label, float& v, float lo, float hi, const char* what) {
        row(label);
        float p = v * 100;
        ImGui::PushID(label);
        bool c = ImGui::SliderFloat("##s", &p, lo * 100, hi * 100, "%.0f %%", ImGuiSliderFlags_AlwaysClamp);
        if (c) v = p / 100;
        bool done = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::PopID();
        explain(what);
        return done;
    };
    const Settings standard;
    Settings& s = m_settings;
    if (m_settingsTab == 0) {
        static float ui = 0; // applied when the slider is released, otherwise it would move under the cursor
        if (!ImGui::IsAnyItemActive()) ui = s.uiScale;
        if (percent("Interface size", ui, 0.6f, 1.6f, "Menus, names and everything around the fight. Menus that would not fit any more stay a bit smaller.")) {
            s.uiScale = ui;
            settingsChanged = true;
        }
        settingsChanged |= percent("Camera follows cursor", s.cameraShift, 0, 1, "How far the picture moves towards your cursor. At 0 your wizard always stays in the middle.");
        settingsChanged |= percent("Camera shake", s.cameraShake, 0, 1, "How much big hits shake the picture. 0 turns it off.");
        settingsChanged |= percent("Flash intensity", s.flash, 0, 1, "How bright short flashes are, for example from lightning. Lower it if they bother your eyes.");
    } else if (m_settingsTab == 1) {
        heading("Display");
        gfx |= check("Fullscreen", s.fullscreen, "F11 or Alt + Enter also switches this at any time.");
        gfx |= check("Vertical sync", s.gfx.vsync, "Prevents torn pictures. Off reacts a little faster.");
        combo("Frame rate limit", s.fpsLimit, {{"None", 0}, {"60", 60}, {"120", 120}, {"144", 144}, {"240", 240}}, "Fewer pictures per second keep the computer cooler and quieter.");
        gfx |= percent("Render resolution", s.gfx.renderScale, 0.5f, 1, "Lower is less sharp, but helps a slow graphics card the most. The interface stays sharp.");
        heading("Quality");
        int preset = s.preset(), chosen = preset;
        combo("Preset", chosen, {{"Low", Settings::Low}, {"Medium", Settings::Medium}, {"High", Settings::High}, {"Custom", Settings::Custom}}, "Sets the four options below and the number of particles. Every preset shows all spells equally clearly.");
        if (chosen != preset) s.applyPreset(Settings::Preset(chosen));
        combo("Anti-aliasing", s.gfx.msaa, {{"Off", 1}, {"2x MSAA", 2}, {"4x MSAA", 4}, {"8x MSAA", 8}}, "Smooths jagged edges.");
        combo("Shadows", s.gfx.shadowSize, {{"Off", 0}, {"Low", 1024}, {"Medium", 2048}, {"High", 4096}}, "How sharp the shadows of the sun or moon are.");
        combo("Spell shadows", s.gfx.lightShadows, {{"Off", 0}, {"2 lights", 2}, {"4 lights", 4}}, "How many glowing spells throw shadows at the same time.");
        gfx |= check("Contact shading", s.gfx.ao, "Darkens corners and the ground below things.");
        heading("Picture");
        gfx |= check("Outlines", s.gfx.outlines, "Dark lines around wizards and walls, as in a comic.");
        gfx |= percent("Glow", s.gfx.bloomAmount, 0, 1.5f, "How far bright spells and lights shine.");
        gfx |= percent("Brightness", s.gfx.brightness, 0.6f, 1.6f, "Raise it if dark maps are hard to see.");
    } else if (m_settingsTab == 2) {
        const bool master = percent("Master volume", s.masterVolume, 0, 1, "Everything together.");
        settingsChanged |= percent("Music", s.musicVolume, 0, 1, "At 0 the music is off and needs no computing time.");
        const bool effects = percent("Spells and wizards", s.effectsVolume, 0, 1, "Spells, hits, steps and the surroundings.");
        const bool interface = percent("Interface", s.uiVolume, 0, 1, "Buttons, elements you queue, messages and the countdown.");
        settingsChanged |= master || effects || interface;
        m_audio.setVolumes(s.masterVolume, s.effectsVolume, s.uiVolume, s.musicVolume);
        if (master || effects) m_audio.play(Sound::FireHit, 0.8f); // so that one hears what was set
        if (interface) m_audio.play(Sound::AddLife, 0.8f);
    } else {
        note("Click a control, then press the new key or mouse button. Esc cancels.");
        auto key = [&](Action a, const char* label, float width, const char* what) {
            const size_t i = size_t(a);
            const char* other = nullptr;
            for (int k = 0; k < kActionCount; ++k)
                if (k != int(a) && s.keys[size_t(k)] == s.keys[i] && s.keys[i].code) other = actionName(Action(k));
            ImGui::PushID(int(a));
            if (other) ImGui::PushStyleColor(ImGuiCol_Text, look::bad);
            const std::string l = rebinding == int(a) ? "Press a key..." : bindingName(s.keys[i]) + (other && width < 0 ? std::format("  (also: {})", other) : "");
            if (ImGui::Button((l + "###key").c_str(), {width, 0})) rebinding = int(a), m_audio.play(Sound::Click);
            if (other) ImGui::PopStyleColor();
            ImGui::PopID();
            if (label) explain(other ? "Two controls use this key. Give one of them another key." : what);
        };
        heading("Elements");
        const float column = ImGui::GetContentRegionAvail().x / 2;
        for (int i = 0; i < kBasicElementCount; ++i) {
            if (i % 2) ImGui::SameLine(column + px(8));
            else rowTop = ImGui::GetCursorScreenPos().y;
            const ImVec2 c = ImGui::GetCursorScreenPos();
            const float h = ImGui::GetFrameHeight();
            slot(ImGui::GetWindowDrawList(), Element(i), {c.x + h / 2, c.y + h / 2}, h * 0.42f);
            ImGui::Dummy({h, h});
            ImGui::SameLine(0, px(10));
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(actionName(Action(i)));
            ImGui::SameLine((i % 2 ? column + px(8) : 0) + px(170));
            key(Action(i), nullptr, column - px(182), nullptr);
            explain("Adds this element to the next spell. Up to three fit.");
        }
        auto line = [&](Action a, const char* what) {
            row(actionName(a));
            key(a, actionName(a), -px(6), what);
        };
        heading("Casting");
        line(Action::Cast, "Casts the elements towards the cursor. Hold it to charge a rock or to keep a beam or spray going.");
        line(Action::AreaModifier, "Hold it while you cast: the spell bursts all around you.");
        line(Action::SelfCast, "Casts on yourself: heals, shields and resistances.");
        line(Action::Magick, "Casts a magick you took along, once its elements are queued.");
        line(Action::Clear, "Throws away the elements that are not cast yet.");
        heading("Other");
        line(Action::Move, "Your wizard walks towards the cursor as long as you hold it.");
        line(Action::Scoreboard, "Shows everybody's kills and deaths while you hold it.");
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (gfx) {
        s.gfx.fine = s.preset() != Settings::Low;
        graphicsChanged = settingsChanged = true;
    }
    // What the option does, always at the same place
    ImGui::BeginChild("help", {0, px(46)}, 0, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
    ImGui::PushFont(m_body, px(17));
    if (help) note(help);
    ImGui::PopFont();
    ImGui::EndChild();
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
    if (button("Restore defaults", {half, 56})) { // only what is on this page
        if (m_settingsTab == 0) s.uiScale = standard.uiScale, s.cameraShift = standard.cameraShift, s.cameraShake = standard.cameraShake, s.flash = standard.flash;
        if (m_settingsTab == 1) s.gfx = standard.gfx, s.fpsLimit = standard.fpsLimit, graphicsChanged = true; // the window stays as it is
        if (m_settingsTab == 2) {
            s.masterVolume = standard.masterVolume, s.musicVolume = standard.musicVolume, s.effectsVolume = standard.effectsVolume, s.uiVolume = standard.uiVolume;
            m_audio.setVolumes(s.masterVolume, s.effectsVolume, s.uiVolume, s.musicVolume);
        }
        if (m_settingsTab == 3) s.keys = standard.keys, rebinding = -1;
        settingsChanged = true;
    }
    ImGui::SameLine();
    if (button("Done", {half, 56}, true)) back();
    endPanel();
}

// In the order of Magick. For the spellbook and for choosing
static constexpr const char* kMagickText[] = {
    "jump towards the cursor",
    "run faster for a few seconds",
    "burning rocks rain down at the cursor, on you too",
    "freezes everyone around you",
    "trade places with the wizard at the cursor",
    "after a moment, lightning strikes the cursor. Worst for the Wet",
    "a cold storm that chills, and freezes the Wet. You too",
    "makes everyone in it Wet and puts out fire",
    "pulls everyone to its middle, then bursts. You too",
    "throws everyone far away and breaks all walls, even from behind cover",
    "heals you and your friends inside. Nothing throws or freezes you there",
    "ends all walls, mines, storms and effects around you, good and bad",
};
static_assert(std::size(kMagickText) == size_t(kMagickCount));

const GameData* Ui::rules() {
    if (m_session.state != Session::State::Offline && m_session.rules) return m_session.rules.get();
    if (!m_ownRulesRead) {
        m_ownRulesRead = true;
        try {
            m_ownRules = std::make_unique<GameData>(parseGameData(loadBalanceText(m_mapDir.parent_path() / "balance")));
        } catch (const std::exception& e) {
            logInfo("the rules cannot be shown: {}", e.what());
        }
    }
    return m_ownRules.get();
}
MagickSet Ui::taken() {
    const GameData* gd = rules();
    return gd ? gd->allowedMagicks(m_settings.magicks) : m_settings.magicks;
}

void Ui::magickRow(const char* label) {
    const GameData* gd = rules();
    if (!gd) return;
    const float w = 170, top = ImGui::GetCursorPosY();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    // Its elements and its name, one magick after the other, in as many lines as it takes
    const float x0 = std::max(px(130), ImGui::CalcTextSize(label).x + px(46)), x1 = ImGui::GetContentRegionMax().x - px(w + 14), line = px(32), r = px(12); // below the other rows of the training panel
    const ImVec2 window = ImGui::GetWindowPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    float x = x0, y = top + px(5);
    const MagickSet set = taken();
    for (int i = 0; i < kMagickCount; ++i) {
        if (!hasMagick(set, Magick(i))) continue;
        const ElementSet& e = gd->magickElements[size_t(i)];
        const float icons = float(e.n) * px(27), wide = icons + px(4) + m_body->CalcTextSizeA(px(19), FLT_MAX, 0, magickName(Magick(i))).x;
        if (x > x0 && x + wide > x1) x = x0, y += line;
        for (int k = 0; k < e.n; ++k) slot(d, e.e[size_t(k)], {window.x + x + r + float(k) * px(27), window.y - ImGui::GetScrollY() + y + px(14)}, r);
        text(d, m_body, px(19), {window.x + x + icons + px(4), window.y - ImGui::GetScrollY() + y + px(3)}, ImGui::GetColorU32(look::gold), magickName(Magick(i)), 0, false);
        x += wide + px(22);
    }
    if (!set) text(d, m_body, px(19), {window.x + x0, window.y - ImGui::GetScrollY() + y}, ImGui::GetColorU32(look::warn), "None", 0, false);
    ImGui::SetCursorPosY(y + line);
    const float end = ImGui::GetCursorPosY();
    ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - px(w), top});
    if (button("Change###magicks", {w, 42})) trail.open(Screen::Magicks);
    ImGui::SetCursorPosY(std::max(end, ImGui::GetCursorPosY()));
}

constexpr glm::vec2 kMagickCard{272, 140};
bool Ui::magickCard(Magick m, const GameData& gd, bool chosen, bool room) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const glm::vec2 o{corner.x, corner.y}, s{px(kMagickCard.x), px(kMagickCard.y)};
    const bool clicked = ImGui::InvisibleButton(magickName(m), im(s), ImGuiButtonFlags_EnableNav);
    const float hover = chosen || room ? feel() : 0.f;
    const float shine = chosen || room ? 1.f : 0.55f;
    d->AddRectFilled(im(o), im(o + s), chosen ? IM_COL32(78, 60, 132, 255) : ImAlphaBlendColors(IM_COL32(36, 30, 62, 255), IM_COL32(70, 60, 112, int(255 * hover))), px(10));
    d->AddRect(im(o + px(1)), im(o + s - px(1)), chosen ? IM_COL32(255, 205, 80, 255) : IM_COL32(80, 70, 120, 255), px(10), px(chosen ? 3.f : 1.f));
    const ElementSet& e = gd.magickElements[size_t(m)];
    for (int i = 0; i < e.n; ++i) slot(d, e.e[size_t(i)], o + glm::vec2(px(28 + 36 * float(i)), px(30)), px(16), shine);
    text(d, m_body, px(16), o + glm::vec2(s.x - px(12), px(20)), IM_COL32(190, 184, 215, int(255 * shine)), std::format("{:.0f} s", gd.magickCooldown[size_t(m)]), 1, false);
    text(d, m_title, px(24), o + glm::vec2(px(12), px(54)), chosen ? IM_COL32(255, 220, 120, 255) : IM_COL32(255, 255, 255, int(255 * shine)), magickName(m), 0, false);
    std::string t = kMagickText[size_t(m)];
    t[0] = char(std::toupper(t[0]));
    d->AddText(m_body, px(16), im(o + glm::vec2(px(12), px(84))), IM_COL32(205, 200, 228, int(255 * shine)), t.c_str(), nullptr, s.x - px(24));
    return clicked && (chosen || room);
}

// Before a fight: which magicks to take along
void Ui::chooseMagicks() {
    const GameData* gd = rules();
    if (!gd) return void(back());
    if (beginPanel("##magicks", 1190, 0)) {
        const std::optional<double> startsIn = m_session.state == Session::State::Lobby ? m_session.startsIn() : std::nullopt;
        title(startsIn ? std::format("The match starts in {}", std::max(0, int(std::ceil(*startsIn)))).c_str() : "Choose your magicks", 44);
        MagickSet set = taken();
        const int n = std::popcount(set), slots = gd->magickSlots;
        note(std::format("{} of {} chosen. ", n, slots) + (n < slots ? "Click a magick to take it along." : "Click one of yours to make room for another.") + " In a fight you cast them with " + bindingName(m_settings.keys[size_t(Action::Magick)]) + ". The time is how long you wait until the next one.");
        ImGui::Spacing();
        for (int i = 0; i < kMagickCount; ++i) {
            if (i % 4) ImGui::SameLine(0, px(12));
            if (!magickCard(Magick(i), *gd, hasMagick(set, Magick(i)), n < slots)) continue;
            m_audio.play(Sound::Click);
            m_settings.magicks = MagickSet(set ^ magickBit(Magick(i)));
            settingsChanged = true;
        }
        ImGui::Spacing();
        if (m_session.state == Session::State::Match && m_session.matchInfo.mode != Mode::Sandbox) note("Counts from the next match on.");
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
        if (button("Spellbook", {half, 56})) trail.open(Screen::Spellbook);
        ImGui::SameLine();
        if (button("Done", {half, 56}, true)) back();
    }
    endPanel();
}

void Ui::spellbook() {
    if (!beginPanel("##book", 1180, 960)) return endPanel();
    const std::optional<double> startsIn = m_session.state == Session::State::Lobby ? m_session.startsIn() : std::nullopt;
    title(startsIn ? std::format("The match starts in {}", std::max(0, int(std::ceil(*startsIn)))).c_str() : "Spellbook", 44);
    ImGui::BeginChild("body", {0, -px(72)}, ImGuiChildFlags_NavFlattened);
    ImDrawList* d = ImGui::GetWindowDrawList();
    auto heading = [&](const char* t) {
        ImGui::Spacing();
        ImGui::PushFont(m_title, px(28));
        ImGui::TextColored({1, 0.82f, 0.36f, 1}, "%s", t);
        ImGui::PopFont();
    };
    float base = 0; // where a line with symbols begins
    auto words = [&](const char* t) { // next to symbols, at the height of their middle
        ImGui::SetCursorPosY(base + px(4));
        ImGui::TextUnformatted(t);
    };
    auto icons = [&](std::initializer_list<Element> l, const char* join = "") { // inline icons, then a cursor on the same line
        float r = px(15);
        base = ImGui::GetCursorPosY();
        for (size_t i = 0; i < l.size(); ++i) {
            ImGui::SetCursorPosY(base);
            ImVec2 c = ImGui::GetCursorScreenPos();
            slot(d, l.begin()[i], {c.x + r, c.y + r}, r);
            ImGui::Dummy({r * 2, r * 2});
            ImGui::SameLine(0, px(6));
            if (*join && i + 1 < l.size()) {
                words(join);
                ImGui::SameLine(0, px(6));
            }
        }
    };
    auto key = [&](Action a) { return bindingName(m_settings.keys[size_t(a)]); };
    using enum Element;

    heading("Casting");
    note(std::format("Queue up to three elements, then cast.\n{}: forward. Hold to charge projectiles or to keep beams and sprays going.\n{} + {}: burst around you.   {}: on yourself, with a small burst around you.   {}: magick.   {} (hold): walk.\n{}: clear all elements that are not cast yet.",
                     key(Action::Cast), key(Action::AreaModifier), key(Action::Cast), key(Action::SelfCast), key(Action::Magick), key(Action::Move), key(Action::Clear)), look::bright);

    heading("Elements");
    if (ImGui::BeginTable("elements", 4)) {
        for (int i = 0; i < kBasicElementCount; ++i) {
            ImGui::TableNextColumn();
            icons({Element(i)});
            words(std::format("{}  {}", key(Action(i)), actionName(Action(i))).c_str());
        }
        ImGui::EndTable();
    }
    icons({Water, Fire}, "+"); words("="); ImGui::SameLine(); ImGui::SetCursorPosY(base); icons({Steam}); words("Steam"); ImGui::SameLine(px(480)); ImGui::SetCursorPosY(base);
    icons({Water, Cold}, "+"); words("="); ImGui::SameLine(); ImGui::SetCursorPosY(base); icons({Ice}); words("Ice");
    ImGui::SetCursorPosY(base + px(42));
    note("These pairs cancel each other. Use that to fix a wrong key:");
    for (auto [a, b] : {std::pair{Water, Lightning}, {Earth, Lightning}, {Life, Arcane}, {Cold, Fire}, {Shield, Shield}}) {
        icons({a, b});
        ImGui::Dummy({px(22), 1});
        ImGui::SameLine();
    }
    ImGui::NewLine();

    heading("Forward casts, strongest element first");
    auto line = [&](std::initializer_list<Element> e, const char* t) {
        icons(e);
        ImGui::SameLine(px(190));
        words(t);
        ImGui::SetCursorPosY(base + px(38));
    };
    line({Shield}, "Barrier: only reflects beams, all else passes. With Earth or Ice a wall, otherwise a storm wall");
    line({Earth, Ice}, "Projectile. Hold to charge: one heavy rock, or a spread of shards");
    line({Arcane, Life}, "Beam. Arcane hurts, Life heals. Barriers reflect it, also back at you");
    line({Lightning}, "Lightning that jumps between nearby wizards, friends included, never you. Longer pause after it");
    line({Water, Fire, Cold, Steam}, "Spray. Short range cone, a bit longer with Water or Fire");
    note("The other elements add their damage and effects. Repeating an element makes it stronger.\nOnly your newest shield stands: raising another one removes it. Mines do not count.");

    heading("Mines: Shield with Arcane or Life, and a third element");
    line({Shield, Arcane}, "Arcane: the hardest blast");
    line({Shield, Life}, "Healing: waits for a hurt friend or you. Life mines never harm your side");
    line({Shield, Arcane, Fire}, "Fire: leaves the ground burning");
    line({Shield, Arcane, Water}, "Geyser: throws everyone far away and makes them Wet");
    line({Shield, Arcane, Cold}, "Freezing: freezes at once, Wet or not");
    line({Shield, Arcane, Lightning}, "Lightning: goes off from further away and strikes up to three others");
    line({Shield, Arcane, Steam}, "Steam: a cloud that stays, makes Wet and scalds");

    heading("Effects");
    line({Water}, "Wet: Lightning hurts more. Dried by Fire");
    line({Fire}, "Burning: damage over time. Put out by Water or Cold");
    line({Cold}, "Chilled: slower. Cold on a Wet wizard freezes them: no walking, no casting, and Earth hurts more");
    line({Shield}, "On yourself: absorbs damage, without a burst. With another element: resistance to that element");
    line({Shield, Life}, "On yourself: a heal shield. Absorbs nothing, but heals for eight seconds");

    heading("Magicks");
    if (const GameData* gd = rules()) {
        note(std::format("You can take {} of these into a fight. Choose them in the lobby, or before a training.", gd->magickSlots));
        for (int i = 0; i < kMagickCount; ++i) {
            const ElementSet& e = gd->magickElements[size_t(i)];
            for (int k = 0; k < e.n; ++k) icons({e.e[size_t(k)]});
            ImGui::SameLine(px(190));
            words(std::format("{}: {}", magickName(Magick(i)), kMagickText[i]).c_str());
            ImGui::SetCursorPosY(base + px(38));
        }
    }
    ImGui::Dummy({1, 1});
    ImGui::EndChild();
    if (button("Close", {-1, 56}, true)) back();
    endPanel();
}

} // namespace wz
