#include "log.hpp"
#include "ui.hpp"
#include <cstring>
#include <format>
#include <imgui_internal.h> // RegisterUserTexture
#include <imgui_stdlib.h>
#include <stb_image.h>
#include <bit>

namespace wz {

void Ui::menus() {
    using S = Session::State;
    if (tutorial.on() && !m_training.active()) tutorial.leave(m_training);
    if (m_training.active()) return connecting();
    if (!m_training.error.empty() && screen == Screen::Main) screen = Screen::Training; // show why it ended
    if (m_session.state == S::Lobby) {
        // The last seconds can be heard, even if the player looks elsewhere
        const std::optional<double> startsIn = m_session.startsIn();
        const int seconds = startsIn ? int(std::ceil(*startsIn)) : 0;
        if (seconds != m_lobbyBeep && seconds > 0 && seconds <= 5) m_audio.play(Sound::Beep);
        m_lobbyBeep = seconds;
        return screen == Screen::Settings ? settingsMenu() : screen == Screen::Magicks ? chooseMagicks() : lobby();
    }
    if (m_session.state != S::Offline) return connecting();
    if (m_connectAttempted && !m_session.error.empty() && !(m_session.wrongPassword && m_return) && screen == Screen::Main) screen = Screen::Connect; // show why we were dropped
    switch (screen) {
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
                if (m_session.wrongPassword) note(m_session.error, {1, 0.5f, 0.45f, 1});
            }
            if (button(std::format("Return to match ({:.0f} s)###return", std::ceil(m_return->secondsLeft)).c_str(), {-1, 62}, true) || go) {
                m_connectAttempted = true;
                m_session.comeBack(m_return->place, m_return->place.password ? password : "", m_return->secondsLeft);
            }
        }
        if (advice) {
            static constexpr const char* names[] = {"Low", "Medium", "High"};
            note(std::format("Large fights may not run smoothly on this computer. The graphics preset \"{}\" suits it better and shows every spell just as clearly.", names[*advice]), {1, 0.85f, 0.45f, 1});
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
            note("New here? The tutorial shows you how to cast in about five minutes.", {1, 0.85f, 0.45f, 1});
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
        if (button("Play", {-1, 62}, !m_return && !(offerTutorial && !advice))) screen = Screen::Connect;
        if (button("Tutorial", {-1, 52})) startTutorial();
        if (button("Training", {-1, 52})) screen = Screen::Training;
        if (button("Spellbook", {-1, 52})) screen = Screen::Spellbook;
        if (button("Settings", {-1, 52})) screen = Screen::Settings;
        if (button("Quit", {-1, 52})) quit = true;
        if (!m_scene.missing.empty()) note(std::format("{} model file(s) are missing and shown as boxes. See ASSETS.md.", m_scene.missing.size()), {1, 0.75f, 0.4f, 1});
    }
    endPanel();
    if (m_scale != wanted) {
        m_scale = wanted;
        style();
    }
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
            paused = false;
            screen = next;
        };
        if (end) {
            note("That is all you need. The spellbook lists every mix, and the training lets you try them in peace.");
            ImGui::Spacing();
            if (button("Play with friends", {-1, 58}, true)) leave(Screen::Connect);
            if (button("Go on practising", {-1, 50})) leave(Screen::Training);
            if (button("Spellbook", {-1, 50})) screen = Screen::Spellbook;
            if (button("Main menu", {-1, 50})) leave(Screen::Main);
        } else {
            note(std::format("Step {} of {}: {}", tutorial.step() + 1, Tutorial::kSteps, tutorial.title()));
            ImGui::Spacing();
            if (button("Resume", {-1, 58}, true)) paused = false;
            if (button("Repeat this step", {-1, 50})) tutorial.repeat(), paused = false;
            if (button("Skip this step", {-1, 50})) tutorial.skip(), paused = false;
            if (button("Spellbook", {-1, 50})) screen = Screen::Spellbook;
            if (button("Settings", {-1, 50})) screen = Screen::Settings;
            if (button("Leave the tutorial", {-1, 50})) leave(Screen::Main);
        }
    }
    endPanel();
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
        row("Server address");
        go |= ImGui::InputText("##addr", &m_settings.address, ImGuiInputTextFlags_EnterReturnsTrue);
        row("Port");
        ImGui::InputInt("##port", &m_settings.port, 0);
        m_settings.port = glm::clamp(m_settings.port, 1, 65535);
        row("Password");
        go |= ImGui::InputTextWithHint("##pw", "only if the server has one", &password, ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::Checkbox("Simulate a bad connection (debug)", &m_settings.simulateLag)) m_audio.play(Sound::Click);
        if (m_settings.simulateLag) {
            row("Extra ping");
            ImGui::SliderInt("##lat", &m_settings.simLatency, 0, 500, "%d ms");
            row("Jitter");
            ImGui::SliderInt("##jit", &m_settings.simJitter, 0, 100, "%d ms");
            row("Packet loss");
            float pct = m_settings.simLoss * 100;
            if (ImGui::SliderFloat("##loss", &pct, 0, 30, "%.0f %%")) m_settings.simLoss = pct / 100;
        }
        if (!m_session.error.empty()) note(m_session.error, {1, 0.5f, 0.45f, 1});
        ImGui::Spacing();
        float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
        if (button("Back", {half, 56})) {
            screen = Screen::Main;
            m_session.error.clear();
            settingsChanged = true;
        }
        ImGui::SameLine();
        if (button("Join", {half, 56}, true) || go) {
            settingsChanged = true;
            m_connectAttempted = true;
            // Forgive spaces and an address pasted as host:port
            std::string host = m_settings.address;
            std::erase(host, ' ');
            if (size_t c = host.find(':'); c != std::string::npos && host.find(':', c + 1) == std::string::npos) {
                int p = std::atoi(host.c_str() + c + 1);
                if (p > 0 && p < 65536) m_settings.port = p;
                host.resize(c);
                m_settings.address = host;
            }
            m_session.connect(host, u16(m_settings.port), m_settings.name, password, m_settings.simulateLag);
        }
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
            screen = Screen::Main;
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
        ImGui::BeginChild("maps", {0, px(float(std::max<size_t>(rows, 1)) * 194 + 4)});
        for (size_t i = 0; i < maps.size(); ++i) {
            if (i % kColumns) ImGui::SameLine(0, px(10));
            ImGui::PushID(int(i));
            static constexpr const char* sizes[] = {"Small", "Medium", "Large"};
            const Arena* a = mapFile(maps[i]);
            if (mapCard(maps[i], a ? a->title : maps[i], a ? sizes[size_t(a->size)] : "Damaged map file", false, maps[i] == m_chosenMap)) m_chosenMap = maps[i];
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (maps.empty()) note("No maps found. The folder data/maps next to the game is missing.", {1, 0.5f, 0.45f, 1});
        if (!m_training.error.empty()) note(m_training.error, {1, 0.5f, 0.45f, 1});
        magickRow("Your magicks");
        ImGui::Spacing();
        float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
        if (button("Back", {half, 56})) {
            screen = Screen::Main;
            m_training.error.clear();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(m_chosenMap.empty());
        if (button("Start", {half, 56}, true)) {
            paused = false;
            screen = Screen::Main;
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
    return screen == Screen::Training && m_session.state == Session::State::Offline ? mapFile(m_chosenMap) : nullptr;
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
    bool clicked = ImGui::InvisibleButton("card", im(s));
    if (clicked) m_audio.play(Sound::Click);
    bool hover = ImGui::IsItemHovered();
    c->AddRectFilled(im(o), im(o + s), marked ? IM_COL32(78, 60, 132, 255) : hover ? IM_COL32(54, 46, 88, 255) : IM_COL32(36, 30, 62, 255), px(10));
    ImGui::SetCursorScreenPos({corner.x + px(6), corner.y + px(6)});
    mapPreview(id, {kMapCard.x - 12, 124});
    c->AddRect(im(o + px(1)), im(o + s - px(1)), mine ? IM_COL32(255, 255, 255, 255) : marked ? IM_COL32(255, 205, 80, 255) : IM_COL32(80, 70, 120, 255), px(10), px(mine || marked ? 3.f : 1.f));
    text(c, m_title, px(20), o + glm::vec2(px(10), px(133)), IM_COL32_WHITE, name);
    const float room = s.x - px(20), width = m_body->CalcTextSizeA(px(15), FLT_MAX, 0, info.c_str()).x;
    text(c, m_body, px(15) * std::min(1.f, room / width), o + glm::vec2(px(10), px(159)), IM_COL32(190, 184, 215, 255), info);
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
    ImGui::BeginChild("maps", {0, px(kMapCard.y + (r.candidates.size() > 4 ? 22 : 6))}, 0, ImGuiWindowFlags_HorizontalScrollbar);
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
        note(modeTitle(r.mode), {0.93f, 0.92f, 1, 1});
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
        ImGui::BeginChild("who", {0, px(260)});
        for (bool playing : {true, false})
            for (const RosterEntry& p : r.players) {
                if (bool(p.playing) != playing) continue;
                ImGui::PushStyleColor(ImGuiCol_Text, playing ? toU32(glm::mix(playerColor(p.slot, p.team, r.mode), glm::vec3(1), 0.25f)) : IM_COL32(175, 170, 200, 255));
                ImGui::TextUnformatted((p.name + (p.slot == m_session.slot ? " (you)" : "")).c_str());
                ImGui::PopStyleColor();
                const std::string st = p.lostFor ? std::format("Lost the connection ({} s)", p.lostFor) : !playing ? "In the lobby" : teams ? std::format("{} kills, {} deaths", p.kills, p.deaths) : std::format("{} rounds, {} kills", p.score, p.kills);
                ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(st.c_str()).x - px(14));
                ImGui::TextColored({0.66f, 0.64f, 0.78f, 1}, "%s", st.c_str());
            }
        ImGui::EndChild();
        note(teams ? "You get into the team with fewer wizards." : "You play from the next round on.");
        magickRow("Your magicks");
        ImGui::Spacing();
        float third = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3 / m_scale;
        if (button("Leave", {third, 56})) {
            m_session.disconnect();
            screen = Screen::Main;
        }
        ImGui::SameLine();
        if (button("Settings", {third, 56})) screen = Screen::Settings;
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
            note(std::format("Next: {} on {}", mode, r.mapTitle), {1, 0.85f, 0.45f, 1});
        } else {
        ImGui::PushFont(m_title, px(32));
        ImGui::TextUnformatted(r.mapTitle.c_str());
        ImGui::PopFont();
        static constexpr const char* sizes[] = {"Duel map", "Medium map", "Large map"};
        note(std::format("{}, best with {} to {} wizards", sizes[size_t(r.mapSize)], std::max<int>(r.mapMin, 2), r.mapMax));
        note(mode, {0.93f, 0.92f, 1, 1});
        note(std::format("{} of {} wizards here", r.players.size(), r.maxPlayers));
        }
        for (const auto& m : m_session.serverMaps)
            if (m.id == r.mapId && m_mapFiles[m.id].second != m.checksum) note("This server has its own version of the map. You will play that one.", {1, 0.8f, 0.45f, 1});
        ImGui::EndGroup();
        ImGui::Spacing();
        auto entry = [&](const RosterEntry& p) {
            ImGui::PushStyleColor(ImGuiCol_Text, toU32(glm::mix(playerColor(p.slot, p.team, r.mode), glm::vec3(1), 0.25f)));
            ImGui::TextUnformatted((p.name + (p.slot == m_session.slot ? " (you)" : "")).c_str());
            ImGui::PopStyleColor();
            std::string st = p.lostFor ? std::format("Lost the connection ({} s)", p.lostFor) : p.ready ? "Ready" : "Not ready";
            ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(st.c_str()).x - px(14));
            ImGui::TextColored(p.ready ? ImVec4(0.5f, 1, 0.55f, 1) : ImVec4(0.66f, 0.64f, 0.78f, 1), "%s", st.c_str());
        };
        if (teams) {
            if (ImGui::BeginTable("teams", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
                ImGui::TableNextRow();
                for (int t = 0; t < 2; ++t) {
                    ImGui::TableNextColumn();
                    ImGui::PushFont(m_title, px(28));
                    ImGui::TextColored(t ? ImVec4(1, 0.45f, 0.4f, 1) : ImVec4(0.5f, 0.68f, 1, 1), t ? "Red team" : "Blue team");
                    ImGui::PopFont();
                    int n = 0;
                    ImGui::BeginChild(t ? "red" : "blue", {0, px(vote ? 150 : 190)});
                    for (const RosterEntry& p : r.players)
                        if (p.team == t) {
                            entry(p);
                            ++n;
                        }
                    if (n == 0) note("Empty");
                    ImGui::EndChild();
                    if (me && me->team != t) {
                        if (button(t ? "Join red" : "Join blue", {-1, 46})) m_session.setTeam(t);
                    } else ImGui::Dummy({1, px(46)});
                }
                ImGui::EndTable();
            }
        } else {
            ImGui::BeginChild("all", {0, px(vote ? 200 : 260)});
            for (const RosterEntry& p : r.players) entry(p);
            ImGui::EndChild();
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
        const int buttons = mix ? 4 : 3;
        float third = (ImGui::GetContentRegionAvail().x - float(buttons - 1) * ImGui::GetStyle().ItemSpacing.x) / float(buttons) / m_scale;
        if (button("Leave", {third, 56})) {
            m_session.disconnect();
            screen = Screen::Main;
        }
        ImGui::SameLine();
        if (button("Settings", {third, 56})) screen = Screen::Settings;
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
    if (screen == Screen::Settings) return settingsMenu();
    if (screen == Screen::Spellbook) return spellbook();
    if (screen == Screen::Magicks) return chooseMagicks();
    if (tutorial.on()) return tutorialMenu();
    if (screen == Screen::Training) return trainingMenu();
    const bool training = m_training.active();
    if (beginPanel("##pause", training ? 620 : 440, 0)) {
        title(training ? "Training" : "Menu", 44);
        if (training) {
            trainingPanel();
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
        } else note("The match goes on while this menu is open.");
        if (!training && m_session.matchInfo.mode == Mode::Sandbox && button("Choose magicks", {-1, 50})) screen = Screen::Magicks;
        if (button("Resume", {-1, 58}, true)) paused = false;
        if (button("Spellbook", {-1, 50})) screen = Screen::Spellbook;
        if (button("Settings", {-1, 50})) screen = Screen::Settings;
        if (training && button("Change map", {-1, 50})) m_chosenMap = m_training.map, screen = Screen::Training;
        if (!training && m_session.matchInfo.mode == Mode::Sandbox && button("End sandbox", {-1, 50})) {
            m_session.leaveSandbox();
            paused = false;
        }
        if (button(training ? "Main menu" : "Disconnect", {-1, 50})) {
            m_training.stop();
            m_session.disconnect();
            paused = false;
            screen = Screen::Main;
        }
    }
    endPanel();
}

void Ui::settingsMenu() {
    if (!beginPanel("##settings", 900, 860)) return endPanel();
    title("Settings", 44);
    static constexpr const char* tabs[] = {"Graphics", "Sound", "Controls"};
    float third = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3 / m_scale;
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine();
        if (button(tabs[i], {third, 46}, m_settingsTab == i)) m_settingsTab = i;
    }
    ImGui::Spacing();
    ImGui::BeginChild("body", {0, -px(72)});
    auto row = [&](const char* label) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(px(330));
        ImGui::SetNextItemWidth(-px(6));
    };
    bool gfx = false;
    auto combo = [&](const char* label, int& value, std::initializer_list<std::pair<const char*, int>> options) {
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
                }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    };
    auto check = [&](const char* label, bool& v) {
        row(label);
        ImGui::PushID(label);
        bool c = ImGui::Checkbox("##k", &v);
        ImGui::PopID();
        return c;
    };
    auto percent = [&](const char* label, float& v, float lo, float hi) {
        row(label);
        float p = v * 100;
        ImGui::PushID(label);
        bool c = ImGui::SliderFloat("##s", &p, lo * 100, hi * 100, "%.0f %%");
        if (c) v = p / 100;
        bool done = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::PopID();
        return done;
    };
    if (m_settingsTab == 0) {
        gfx |= check("Fullscreen", m_settings.fullscreen);
        gfx |= check("Vertical sync", m_settings.gfx.vsync);
        combo("Frame rate limit", m_settings.fpsLimit, {{"None", 0}, {"60", 60}, {"120", 120}, {"144", 144}, {"240", 240}});
        int preset = m_settings.preset(), chosen = preset;
        combo("Quality", chosen, {{"Low", Settings::Low}, {"Medium", Settings::Medium}, {"High", Settings::High}, {"Custom", Settings::Custom}});
        if (chosen != preset) m_settings.applyPreset(Settings::Preset(chosen));
        combo("Anti-aliasing", m_settings.gfx.msaa, {{"Off", 1}, {"2x MSAA", 2}, {"4x MSAA", 4}, {"8x MSAA", 8}});
        combo("Shadows", m_settings.gfx.shadowSize, {{"Off", 0}, {"Low", 1024}, {"Medium", 2048}, {"High", 4096}});
        gfx |= check("Outlines", m_settings.gfx.outlines);
        combo("Spell shadows", m_settings.gfx.lightShadows, {{"Off", 0}, {"2 lights", 2}, {"4 lights", 4}});
        gfx |= check("Contact shading", m_settings.gfx.ao);
        gfx |= percent("Glow", m_settings.gfx.bloomAmount, 0, 1.5f);
        gfx |= percent("Brightness", m_settings.gfx.brightness, 0.6f, 1.6f);
        settingsChanged |= percent("Flash intensity", m_settings.flash, 0, 1);
        gfx |= percent("Render resolution", m_settings.gfx.renderScale, 0.5f, 1);
        static float ui = 0; // applied when the slider is released, otherwise it would move under the cursor
        if (!ImGui::IsAnyItemActive()) ui = m_settings.uiScale;
        if (percent("Interface size", ui, 0.6f, 1.6f)) {
            m_settings.uiScale = ui;
            settingsChanged = true;
        }
        settingsChanged |= percent("Camera shake", m_settings.cameraShake, 0, 1);
        settingsChanged |= percent("Camera follows cursor", m_settings.cameraShift, 0, 1);
    } else if (m_settingsTab == 1) {
        settingsChanged |= percent("Master volume", m_settings.masterVolume, 0, 1);
        settingsChanged |= percent("Music", m_settings.musicVolume, 0, 1);
        settingsChanged |= percent("Spells and wizards", m_settings.effectsVolume, 0, 1);
        settingsChanged |= percent("Interface", m_settings.uiVolume, 0, 1);
        m_audio.setVolumes(m_settings.masterVolume, m_settings.effectsVolume, m_settings.uiVolume, m_settings.musicVolume);
    } else {
        note("Click a control, then press the new key or mouse button. Esc cancels.");
        for (int i = 0; i < kActionCount; ++i) {
            row(actionName(Action(i)));
            ImGui::PushID(i);
            bool dup = false;
            for (int k = 0; k < kActionCount; ++k) dup |= k != i && m_settings.keys[size_t(k)] == m_settings.keys[size_t(i)] && m_settings.keys[size_t(i)].code;
            std::string l = rebinding == i ? "Press a key..." : bindingName(m_settings.keys[size_t(i)]) + (dup ? "  (used twice)" : "");
            if (ImGui::Button(l.c_str(), {-px(6), 0})) rebinding = i;
            ImGui::PopID();
        }
        if (button("Restore defaults", {300, 46})) {
            m_settings.keys = defaultBindings();
            settingsChanged = true;
        }
    }
    ImGui::EndChild();
    if (gfx) {
        m_settings.gfx.fine = m_settings.preset() != Settings::Low;
        graphicsChanged = settingsChanged = true;
    }
    if (button("Done", {-1, 56}, true)) {
        screen = Screen::Main;
        rebinding = -1;
        settingsChanged = true;
    }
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
    std::string names;
    for (int i = 0; i < kMagickCount; ++i)
        if (hasMagick(taken(), Magick(i))) names += (names.empty() ? "" : ", ") + std::string(magickName(Magick(i)));
    ImGui::SameLine(std::max(px(130), ImGui::CalcTextSize(label).x + px(46))); // below the other rows of the training panel
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, {1, 0.85f, 0.45f, 1});
    ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x - px(w + 14));
    ImGui::TextUnformatted(names.empty() ? "None" : names.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    const float end = ImGui::GetCursorPosY();
    ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - px(w), top});
    if (button("Change###magicks", {w, 42})) screen = Screen::Magicks;
    ImGui::SetCursorPosY(std::max(end, ImGui::GetCursorPosY()));
}

constexpr glm::vec2 kMagickCard{272, 140};
bool Ui::magickCard(Magick m, const GameData& gd, bool chosen, bool room) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const glm::vec2 o{corner.x, corner.y}, s{px(kMagickCard.x), px(kMagickCard.y)};
    const bool clicked = ImGui::InvisibleButton(magickName(m), im(s)), hover = ImGui::IsItemHovered() && (chosen || room);
    const float shine = chosen || room ? 1.f : 0.55f;
    d->AddRectFilled(im(o), im(o + s), chosen ? IM_COL32(78, 60, 132, 255) : hover ? IM_COL32(54, 46, 88, 255) : IM_COL32(36, 30, 62, 255), px(10));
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
    if (!gd) return void(screen = Screen::Main);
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
        if (button("Done", {-1, 56}, true)) screen = m_session.state == Session::State::Offline ? Screen::Training : Screen::Main;
    }
    endPanel();
}

void Ui::spellbook() {
    if (!beginPanel("##book", 1180, 960)) return endPanel();
    title("Spellbook", 44);
    ImGui::BeginChild("body", {0, -px(72)});
    ImDrawList* d = ImGui::GetWindowDrawList();
    auto heading = [&](const char* t) {
        ImGui::Spacing();
        ImGui::PushFont(m_title, px(28));
        ImGui::TextColored({1, 0.82f, 0.36f, 1}, "%s", t);
        ImGui::PopFont();
    };
    auto icons = [&](std::initializer_list<Element> l, const char* join = "") { // inline icons, then a cursor on the same line
        float r = px(15);
        for (size_t i = 0; i < l.size(); ++i) {
            ImVec2 c = ImGui::GetCursorScreenPos();
            slot(d, l.begin()[i], {c.x + r, c.y + r}, r);
            ImGui::Dummy({r * 2, r * 2});
            ImGui::SameLine(0, px(6));
            if (*join && i + 1 < l.size()) {
                ImGui::TextUnformatted(join);
                ImGui::SameLine(0, px(6));
            }
        }
    };
    auto key = [&](Action a) { return bindingName(m_settings.keys[size_t(a)]); };
    using enum Element;

    heading("Casting");
    note(std::format("Queue up to three elements, then cast.\n{}: forward. Hold to charge projectiles or to keep beams and sprays going.\n{} + {}: burst around you.   {}: on yourself, with a small burst around you.   {}: magick.   {} (hold): walk.\n{}: clear all elements that are not cast yet.",
                     key(Action::Cast), key(Action::AreaModifier), key(Action::Cast), key(Action::SelfCast), key(Action::Magick), key(Action::Move), key(Action::Clear)), {0.93f, 0.92f, 1, 1});

    heading("Elements");
    if (ImGui::BeginTable("elements", 4)) {
        for (int i = 0; i < kBasicElementCount; ++i) {
            ImGui::TableNextColumn();
            icons({Element(i)});
            ImGui::Text("%s  %s", key(Action(i)).c_str(), actionName(Action(i)));
        }
        ImGui::EndTable();
    }
    icons({Water, Fire}, "+"); ImGui::TextUnformatted("="); ImGui::SameLine(); icons({Steam}); ImGui::TextUnformatted("Steam"); ImGui::SameLine(px(480));
    icons({Water, Cold}, "+"); ImGui::TextUnformatted("="); ImGui::SameLine(); icons({Ice}); ImGui::TextUnformatted("Ice");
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
        ImGui::TextUnformatted(t);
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
            ImGui::Text("%s: %s", magickName(Magick(i)), kMagickText[i]);
        }
    }
    ImGui::EndChild();
    if (button("Close", {-1, 56}, true)) screen = Screen::Main;
    endPanel();
}

} // namespace wz
