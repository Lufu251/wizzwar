#include "log.hpp"
#include "ui.hpp"
#include <cstring>
#include <format>
#include <imgui_internal.h> // RegisterUserTexture
#include <imgui_stdlib.h>
#include <stb_image.h>
#include <bit>
#include <random>

namespace wz {

bool Ui::back() {
    using S = Session::State;
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return true; // an open list closes by itself
    if (m_askLeave) return m_askLeave = m_askWatch = false, true;
    if (!m_training.active() && (m_session.state == S::Connecting || m_session.state == S::Joining)) return m_session.disconnect(), true;
    const Screen from = trail.now();
    if (from == Screen::Connect) m_session.error.clear(); // otherwise the menu would show it again
    if (from == Screen::Training || from == Screen::Tutorial || from == Screen::Play || from == Screen::Night || from == Screen::Host) m_training.error.clear();
    if (from == Screen::Play || from == Screen::Host || from == Screen::Training) settingsChanged = true;
    if (from == Screen::Connect || from == Screen::Settings || from == Screen::Wizard) settingsChanged = true;
    rebinding = -1;
    return trail.back();
}

static constexpr const char* kLevels[] = {"Easy", "Normal", "Hard"}; // of bots

void Ui::resume() {
    paused = m_askLeave = m_askWatch = m_fromResults = false;
    trail.home();
}

void Ui::menus() {
    using S = Session::State;
    m_menu = true;
    if (tutorial.on() && !m_training.active()) {
        tutorial.leave(m_training);
        if (!m_training.error.empty()) trail.open(Screen::Tutorial); // back to the lessons, with the reason
    }
    if (trail.now() != Screen::Connect || m_session.state != S::Offline) m_lan.reset();
    if (m_training.active() && !(m_training.hosting() && m_session.state == S::Lobby)) return connecting();
    if (!m_training.error.empty() && trail.now() == Screen::Main) trail.open(m_training.failed == Training::Kind::Bots ? m_training.night ? Screen::Night : Screen::Play : m_training.failed == Training::Kind::Host ? Screen::Host : Screen::Training); // show why it ended
    if (m_session.state == S::Lobby) {
        // The last seconds can be heard, even if the player looks elsewhere
        const std::optional<double> startsIn = m_session.startsIn();
        const int seconds = startsIn ? int(std::ceil(*startsIn)) : 0;
        if (seconds != m_lobbyBeep && seconds > 0 && seconds <= 5) play("beep", Sound::Beep);
        m_lobbyBeep = seconds;
        switch (trail.now()) {
        case Screen::Settings: return settingsMenu();
        case Screen::Spellbook: return spellbook();
        case Screen::Magicks: return chooseMagicks();
        case Screen::Wizard: return wizardMenu();
        case Screen::Internet: return internetPage();
        case Screen::Maps:
            if (host()) return mapsMenu();
            trail.home();
            return lobby();
        case Screen::Host:
            if (host()) return hostMenu();
            [[fallthrough]];
        default: trail.home(); return m_askLeave ? askLeave() : lobby();
        }
    }
    if (m_session.state != S::Offline) return connecting();
    if (m_connectAttempted && !m_session.error.empty() && !(m_session.wantsPassword && m_return) && (trail.now() == Screen::Main || trail.now() == Screen::Friends)) trail.open(Screen::Connect); // show why we were dropped
    switch (trail.now()) {
    case Screen::Main: mainMenu(); break;
    case Screen::Friends: friendsMenu(); break;
    case Screen::Learn: learnMenu(); break;
    case Screen::Play: playMenu(); break;
    case Screen::Night: nightMenu(); break;
    case Screen::Host: hostMenu(); break;
    case Screen::Internet: internetPage(); break;
    case Screen::Maps: mapsMenu(); break;
    case Screen::Training: trainingMenu(); break;
    case Screen::Tutorial: lessonsMenu(); break;
    case Screen::Connect: connectMenu(); break;
    case Screen::Settings: settingsMenu(); break;
    case Screen::Spellbook: spellbook(); break;
    case Screen::Magicks: chooseMagicks(); break;
    case Screen::Wizard: wizardMenu(); break;
    }
}

// The main menu and the two screens behind it: a column at the left, the title above it, and beside it our wizard
bool Ui::beginColumn(const char* id, float header) {
    m_columnScale = m_scale;
    const float need = std::max(m_panelNeed[id], 300.f);
    if (const float most = m_size.y * 0.94f / (header + need); most < m_scale) { // together they get smaller where there is no room
        m_scale = std::floor(most * 100) / 100;
        style();
    }
    constexpr float wide = 540;
    const float left = std::max(m_size.x * 0.055f, px(30)), top = (m_size.y - px(header + need)) * 0.42f;
    stageMiddle = (left + px(wide) + m_size.x) / 2 / m_size.x;
    if (header > 0) {
        ImDrawList* d = ImGui::GetBackgroundDrawList();
        ImTextureData* hat = picture(m_pictureDir / "icon/256.png", px(112));
        if (hat) d->AddImage(hat->GetTexRef(), {left - px(4), top + px(2)}, {left + px(108), top + px(114)});
        text(d, m_title, px(108), {left + (hat ? px(118) : 0), top + px(6)}, look::gold, "Wizzwar");
    }
    return beginPanel(id, wide, 0, (top + px(header + need / 2)) / m_size.y, (left + px(wide) / 2) / m_size.x);
}
void Ui::endColumn() {
    endPanel();
    if (m_scale != m_columnScale) {
        m_scale = m_columnScale;
        style();
    }
    // Who we are, below the wizard. Whoever clicks on them wants to change them
    const glm::vec2 mid{stageMiddle * m_size.x, m_size.y * 0.86f}, half{px(170), m_size.y * 0.30f};
    ImGui::SetNextWindowPos({mid.x - half.x, mid.y - 2 * half.y + px(64)});
    ImGui::SetNextWindowSize({2 * half.x, 2 * half.y});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    if (ImGui::Begin("##me", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing)) { // the keyboard belongs to the column
        if (ImGui::InvisibleButton("me", {2 * half.x, 2 * half.y})) play("click", Sound::Click), trail.open(Screen::Wizard);
        const float shine = feel(), here = glm::smoothstep(0.7f, 1.f, m_scene.stageNear());
        ImDrawList* d = ImGui::GetWindowDrawList();
        const std::string name = fit(m_title, px(look::heading), m_settings.name.empty() ? "Wizard" : m_settings.name, 2 * half.x - px(40)), what = "Your wizard";
        const float w = std::max(wide(m_title, px(look::heading), name), wide(m_body, px(look::small), what)) / 2 + px(24);
        plate(d, {mid.x - w, mid.y, mid.x + w, mid.y + px(62)}, look::faded(look::plate, here), look::faded(look::mixed(look::faded(look::lineSoft, 0.8f), look::gold, shine), here));
        text(d, m_title, px(look::heading), {mid.x, mid.y + px(3)}, look::faded(look::white, here), name, 0.5f, false);
        text(d, m_body, px(look::small), {mid.x, mid.y + px(34)}, look::faded(look::mixed(look::soft, look::goldLit, shine), here), what, 0.5f, false);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// At most one of these stands above the entries: what is urgent comes first. true: it has the golden button
bool Ui::notice() {
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
    auto ask = [&](const std::string& words, const char* yes, const char* no) { // 1: yes, 2: no
        note(words, look::bright);
        const bool agreed = button(yes, {half, 46}, true);
        ImGui::SameLine();
        const bool refused = calmButton(no, {half, 46});
        ImGui::Spacing();
        return agreed ? 1 : refused ? 2 : 0;
    };
    if (m_return) {
        bool go = false;
        if (m_return->place.password) {
            ImGui::SetNextItemWidth(-1);
            go = ImGui::InputTextWithHint("##pw", "Password of the server", &password, ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
            if (m_session.wantsPassword && !m_session.error.empty()) note(m_session.error, look::bad);
        }
        if (button(std::format("Return to match ({:.0f} s)###return", std::ceil(m_return->secondsLeft)).c_str(), {-1, 62}, true) || go) {
            m_connectAttempted = true;
            m_session.comeBack(m_return->place, m_return->place.password ? password : "", m_return->secondsLeft);
        }
        ImGui::Spacing();
        return true;
    }
    if (advice) {
        static constexpr const char* names[] = {"Low", "Medium", "High"};
        if (const int answer = ask(std::format("Large fights may not run smoothly here. The preset \"{}\" suits this computer better and shows every spell just as clearly.", names[*advice]), std::format("Use {}", names[*advice]).c_str(), "Keep High")) {
            if (answer == 1) m_settings.applyPreset(*advice);
            graphicsChanged = answer == 1;
            settingsChanged = true; // also when nothing changes: from now on there is a file, and this does not come again
            advice.reset();
        }
        return true;
    }
    if (offerTutorial) {
        if (const int answer = ask("New here? Twelve short lessons show you how to cast.", "Start tutorial", "Not now")) {
            offerTutorial = false;
            settingsChanged = true; // from now on there is a file, and this does not come again
            if (answer == 1) startTutorial();
        }
        return true;
    }
    return false;
}

// One large entry. Who comes back from it finds the keyboard there, and not at the top
void Ui::entry(const char* label, const char* more, Screen to, float height, bool primary) {
    const Screen here = trail.now();
    if (twoLines(label, more, {-1, height}, primary)) m_cameFrom[here] = to, trail.open(to);
    if (const auto it = m_cameFrom.find(here); it != m_cameFrom.end() && it->second == to) ImGui::SetItemDefaultFocus();
}

void Ui::mainMenu() {
    if ((m_returnAge += ImGui::GetIO().DeltaTime) > 0.5f) {
        m_return = m_rejoin.find();
        m_returnAge = 0;
    }
    if (beginColumn("##main", 136)) {
        const bool told = notice();
        // What one comes for, large. What is seldom needed, small at the end
        entry("Play", "A match with bots, at once", Screen::Play, 88, !told);
        entry("The Long Night", "Together against the dead", Screen::Night, 76);
        entry("With friends", "Host a game or join one", Screen::Friends, 76);
        entry("Learn", "Tutorial, practice and the spellbook", Screen::Learn, 76);
        ImGui::Spacing();
        const float third = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3 / m_scale;
        if (calmButton("Your wizard", {third, 44})) trail.open(Screen::Wizard);
        ImGui::SameLine();
        if (calmButton("Settings", {third, 44})) trail.open(Screen::Settings);
        ImGui::SameLine();
        if (calmButton("Quit", {third, 44})) quit = true;
        if (!m_scene.missing.empty()) note(std::format("{} model file(s) are missing and shown as boxes. See ASSETS.md.", m_scene.missing.size()), look::warn);
    }
    endColumn();
    text(ImGui::GetBackgroundDrawList(), m_body, px(look::small), {m_size.x - px(20), m_size.y - px(38)}, look::soft, "Version " WZ_VERSION, 1);
}

// A game of our own, one of somebody else, or back to where we have been
void Ui::friendsMenu() {
    if (beginColumn("##friends", 136)) {
        title("With friends");
        entry("Host a game", "It runs on this computer, friends come to you", Screen::Host, 76);
        entry("Join a game", "In your network, or with an address", Screen::Connect, 76);
        if (!m_settings.servers.empty()) recentServers();
        if (footBack()) back();
    }
    endColumn();
}

void Ui::learnMenu() {
    if (beginColumn("##learn", 136)) {
        title("Learn");
        const int done = std::popcount(unsigned(m_settings.lessons) & ((1u << Tutorial::kSteps) - 1));
        entry("Tutorial", done ? std::format("{} of {} lessons done", done, Tutorial::kSteps).c_str() : "Learn to cast, step by step", Screen::Tutorial, 76);
        entry("Practice", "Try spells on dummies, bots and the dead", Screen::Training, 76);
        entry("Spellbook", "All elements, spells and magicks", Screen::Spellbook, 76);
        if (footBack()) back();
    }
    endColumn();
}

std::optional<WizardLook> Ui::stage() const {
    const Screen now = trail.now();
    if (now == Screen::Wizard) return m_settings.look ? *m_settings.look : lookOfPlace(int(ImGui::GetTime() / 2.4) % kMaxPlayers); // one after the other
    if (m_session.state == Session::State::Offline && !m_training.active() && (now == Screen::Main || now == Screen::Friends || now == Screen::Learn)) return m_settings.look.value_or(lookOfPlace(0));
    return {};
}

void Ui::wizardMenu() {
    if (beginPanel("##wizard", 700, 0, 0.5f, 0.74f)) { // the wizard stands on the left
        stageMiddle = ImGui::GetWindowPos().x / m_size.x / 2;
        title(countdownTitle("Your wizard").c_str());
        row("Name", 110, 40);
        ImGui::SetNextItemWidth(-1);
        ImGui::BeginDisabled(m_session.state == Session::State::Lobby);
        ImGui::InputText("##name", &m_settings.name);
        ImGui::EndDisabled();
        if (m_session.state == Session::State::Lobby && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("The others know you by this name. It can be changed when you are not in a game");
        ImGui::Spacing();
        const std::optional<WizardLook> before = m_settings.look;
        int own = before ? 1 : 0;
        static constexpr const char* kOwn[] = {"New in every game", "Your own look"};
        row("Look", 110);
        const int wants = choice("own", kOwn, 2, own);
        if (wants != own) m_settings.look = wants ? stage() : std::nullopt;
        ImGui::Spacing();
        const WizardLook none{-1, -1, -1, -1};
        WizardLook l = m_settings.look.value_or(none);
        static constexpr const char* kHatNames[kHats] = {"Hood", "Tall", "Wide", "Horned"};
        static constexpr const char* kSignNames[kEmblems] = {"Star", "Moon", "Sun", "Diamond", "Triangle", "Eye", "Hourglass", "Crown"};
        static constexpr const char* kRobeNames[kRobes] = {"Plain", "Stripes", "Quarters", "Zigzag"};
        static constexpr const char* kStaffNames[kStaffs] = {"Claws", "Crescent", "Sun", "Crook"};
        auto part = [&](const char* label, const char* const* names, int n, int now) {
            row(label, 110);
            return choice(label, names, n, now, -1, 4);
        };
        l.hat = part("Hat", kHatNames, kHats, l.hat);
        l.robe = part("Robe", kRobeNames, kRobes, l.robe);
        l.staff = part("Staff", kStaffNames, kStaffs, l.staff);
        l.emblem = part("Emblem", kSignNames, kEmblems, l.emblem);
        if (!m_settings.look && l != none) { // who chooses something wants to keep it, with the rest of what stands there now
            const WizardLook shown = *stage();
            l = {l.hat < 0 ? shown.hat : l.hat, l.emblem < 0 ? shown.emblem : l.emblem, l.robe < 0 ? shown.robe : l.robe, l.staff < 0 ? shown.staff : l.staff};
            m_settings.look = l;
        } else if (m_settings.look && l != none) m_settings.look = l;
        if (m_settings.look != before) settingsChanged = true;
        ImGui::Spacing();
        note("The game gives out your main colour, because it shows the team. The second colour goes with the robe.");
        ImGui::Spacing();
        if (footBack()) back();
        ImGui::SameLine(ImGui::GetContentRegionMax().x - px(240));
        if (button("Surprise me", {240, 58})) {
            const std::optional<WizardLook> old = m_settings.look;
            do m_settings.look = unpackLook(u16(1 + (unsigned(ImGui::GetFrameCount()) * 197u + (m_surprise += 61u)) % kLookCodes), 0);
            while (m_settings.look == old);
            settingsChanged = true;
        }
    }
    endPanel();
}

// All lessons, one by one or in a row, and what comes after them
void Ui::lessonsMenu() {
    if (beginPanel("##lessons", 1060, 0)) {
        title("Tutorial");
        const int first = kFirstMatch;
        int next = 0;
        while (next < Tutorial::kSteps && m_settings.lessons >> next & 1) ++next;
        const bool all = next == Tutorial::kSteps, begun = m_settings.lessons != 0;
        const float third = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3 / m_scale;
        section("Lessons", std::format("{} of {} done", std::popcount(unsigned(m_settings.lessons) & ((1u << Tutorial::kSteps) - 1)), Tutorial::kSteps));
        ImDrawList* d = ImGui::GetWindowDrawList();
        for (int i = 0; i < Tutorial::kSteps; ++i) { // a number or a tick, and the next one in gold
            if (i % 3) ImGui::SameLine();
            const ImVec2 o = ImGui::GetCursorScreenPos();
            const bool done = m_settings.lessons >> i & 1, now = i == next;
            ImGui::PushID(i);
            if (card("lesson", {third, 50}, now)) startTutorial(i);
            ImGui::PopID();
            if (done) tick(d, {o.x + px(26), o.y + px(25)}, px(11));
            else text(d, m_title, px(look::body), {o.x + px(26), o.y + px(14)}, now ? look::gold : look::quiet, std::to_string(i + 1), 0.5f, false);
            text(d, m_title, px(look::body), {o.x + px(50), o.y + px(14)}, now ? look::goldLit : done ? look::soft : look::white, Tutorial::name(i), 0, false);
        }
        section("What you can play");
        struct Card { const char* map; const char* name; std::string what; Mode mode; };
        const Card cards[] = {
            {"sunken_ruins", "Team Deathmatch", "Two teams. Defeat the others.", Mode::TeamDeathmatch},
            {"moonwell", "Last Wizard Standing", "Everybody alone. The circle shrinks.", Mode::LastWizardStanding},
            {"harvest_vale", "Capture", "Stand on the circles to hold them.", Mode::Capture},
            {"ruined_chapel", "The Long Night", "Together against the dead. How far do you get?", Mode::LongNight}};
        const float between = px(look::gap), w = (ImGui::GetContentRegionAvail().x - 3 * between) / 4;
        for (const Card& c : cards) {
            if (&c != cards) ImGui::SameLine(0, between);
            ImGui::BeginGroup();
            const ImVec2 o = ImGui::GetCursorScreenPos();
            const bool go = card(c.name, {w / m_scale, 208}, false);
            ImGui::SetCursorScreenPos({o.x + px(7), o.y + px(7)});
            mapPreview(c.map, {w / m_scale - 14, 110});
            text(d, m_title, px(look::body), {o.x + px(11), o.y + px(125)}, look::white, c.name, 0, false);
            d->AddText(m_body, px(look::small), {o.x + px(11), o.y + px(151)}, look::soft, c.what.c_str(), nullptr, w - px(18));
            ImGui::SetCursorScreenPos(o);
            ImGui::Dummy({w, px(208)});
            ImGui::EndGroup();
            if (!go) continue;
            if (!isNight(c.mode)) m_settings.play.mode = u8(c.mode), m_settings.play.duel = false;
            trail.open(isNight(c.mode) ? Screen::Night : Screen::Play);
        }
        ImGui::Spacing();
        if (!m_training.error.empty()) note(m_training.error, look::bad);
        if (footBack()) back();
        if (footMore("First match")) startFirstMatch();
        if (m_settings.lessons >> first & 1) {
            const ImVec2 o = ImGui::GetItemRectMin();
            tick(ImGui::GetWindowDrawList(), {o.x + px(24), o.y + px(29)}, px(10));
        }
        if (footMain(all ? "Start again###go" : begun ? std::format("Go on with {}###go", next + 1).c_str() : "Start###go")) startTutorial(all ? 0 : next);
    }
    endPanel();
}

void Ui::startFirstMatch() {
    resume();
    m_connectAttempted = false;
    m_training.play({.bots = BotLevel::Easy, .map = "pumpkin_hollow", .friends = 1, .foes = 2, .friendLevel = BotLevel::Easy}, m_settings.name);
    m_firstMatch = m_training.active();
}

void Ui::startTutorial(int step) {
    if (offerTutorial) settingsChanged = true;
    offerTutorial = paused = m_connectAttempted = false;
    m_lessonStep = step;
    m_lessonTask = 0;
    tutorial.start(m_training, m_settings.name, step);
}

void Ui::tutorialMenu() {
    const bool end = tutorial.finished();
    if (beginPanel("##tutorial", end ? 560 : 440, 0)) {
        title(end ? "You are ready!" : "Tutorial");
        auto leave = [&](Screen next) {
            tutorial.leave(m_training);
            m_training.stop();
            m_session.disconnect();
            resume();
            trail.open(next);
        };
        if (end) {
            note("Now a real match: you and a friend against two easy bots.");
            keyNote("{ping} shows your friends a place. Hold {emote} to say hello.");
            ImGui::Spacing();
            if (button("Your first match", {-1, 58}, true)) {
                leave(Screen::Main);
                startFirstMatch();
            }
            if (button("All lessons", {-1, 50})) leave(Screen::Tutorial);
            if (button("Go on practising", {-1, 50})) leave(Screen::Training);
            if (button("Spellbook", {-1, 50})) trail.open(Screen::Spellbook);
            if (calmButton("Main menu", {-1, 50})) leave(Screen::Main);
        } else {
            note(std::format("Step {} of {}: {}", tutorial.step() + 1, Tutorial::kSteps, tutorial.title()));
            ImGui::Spacing();
            if (button("Resume", {-1, 58}, true)) paused = false;
            if (button("Repeat this step", {-1, 50})) tutorial.repeat(), paused = false;
            if (button("Skip this step", {-1, 50})) tutorial.skip(), paused = false;
            if (button("Spellbook", {-1, 50})) trail.open(Screen::Spellbook);
            if (button("Settings", {-1, 50})) trail.open(Screen::Settings);
            if (button("All lessons", {-1, 50})) leave(Screen::Tutorial);
            if (calmButton("Main menu", {-1, 50})) leave(Screen::Main);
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
    section("Where you have been");
    const RecentServer *go = nullptr, *forget = nullptr;
    for (const RecentServer& r : m_settings.servers) {
        ImGui::PushID(&r);
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        const float h = px(46), w = ImGui::GetContentRegionAvail().x - h - px(8);
        if (ImGui::InvisibleButton("join", {w, h}, ImGuiButtonFlags_EnableNav)) go = &r;
        ImDrawList* d = ImGui::GetWindowDrawList();
        const float shine = feel();
        d->AddRectFilled(corner, {corner.x + w, corner.y + h}, look::mixed(look::raised, look::lit, shine), px(look::cornerSmall));
        d->AddRect(corner, {corner.x + w, corner.y + h}, look::mixed(look::lineSoft, look::gold, shine), px(look::cornerSmall), px(1.4f));
        const std::string where = r.port == kDefaultPort ? r.address : std::format("{}:{}", r.address, r.port);
        const std::string at = fit(m_body, px(look::small), where, w * 0.45f);
        const float left = w - wide(m_body, px(look::small), at) - px(44);
        text(d, m_title, px(look::body), {corner.x + px(14), corner.y + px(11)}, look::white, fit(m_title, px(look::body), r.name.empty() ? where : r.name, left), 0, false);
        text(d, m_body, px(look::small), {corner.x + w - px(14), corner.y + px(12)}, look::soft, at, 1, false);
        ImGui::SameLine(0, px(8));
        if (cross("forget", h, "Forget this server")) forget = &r;
        ImGui::PopID();
    }
    if (go) play("click", Sound::Click);
    if (go) {
        const RecentServer r = *go;
        join(r.address, r.port);
    } else if (forget) {
        m_settings.servers.erase(m_settings.servers.begin() + (forget - m_settings.servers.data()));
        settingsChanged = true;
    }
}

void Ui::connectMenu() {
    if (beginPanel("##connect", 760, 0)) {
        title("Join a game");
        ImGui::Spacing();
        row("Your name", 150, 40);
        ImGui::SetNextItemWidth(-1);
        bool go = ImGui::InputText("##name", &m_settings.name, ImGuiInputTextFlags_EnterReturnsTrue);
        lanGames();
        section("With an address");
        note("The host sees it in the lobby and can send it to you.");
        row("Address", 150, 40);
        ImGui::SetNextItemWidth(-px(200));
        go |= ImGui::InputTextWithHint("##addr", "for example 192.168.1.20", &m_settings.address, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        row("Port", 64, 40);
        ImGui::SetNextItemWidth(-1);
        ImGui::InputInt("##port", &m_settings.port, 0);
        m_settings.port = glm::clamp(m_settings.port, 1, 65535);
        row("Password", 150, 40);
        ImGui::SetNextItemWidth(-1);
        if (m_askPassword && m_session.wantsPassword && m_session.state == Session::State::Offline) ImGui::SetKeyboardFocusHere();
        if (m_session.state == Session::State::Offline) m_askPassword = false;
        if (ImGui::InputTextWithHint("##pw", "only if the game has one", &password, ImGuiInputTextFlags_Password)) m_passwordFor.clear(); // for the next one that is joined
        go |= ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
        if (!m_session.error.empty()) note(m_session.error, look::bad);
        if (m_settings.simulateLag) note("A bad connection is simulated: the game will stutter. Settings, Game, turns it off.", look::warn);
        if (footBack()) back();
        const bool nowhere = m_settings.address.find_first_not_of(' ') == std::string::npos;
        ImGui::BeginDisabled(nowhere);
        if (footMain("Join") || (go && !nowhere)) join(m_settings.address, m_settings.port);
        ImGui::EndDisabled();
    }
    endPanel();
}

void Ui::lostConnection() {
    m_menu = true;
    if (beginPanel("##lost", 520, 0)) {
        title("Connection lost");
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
        title(tutorial.on() ? "Starting tutorial" : m_training.playing() ? m_training.duel ? "The duel begins" : "The match begins" : m_training.hosting() ? "Opening your game" : training ? "Starting practice" : "Connecting");
        note((training ? "One moment" : m_settings.address) + std::string(size_t(m_time * 3) % 4, '.'));
        if (button("Cancel", {-1, 52})) {
            m_training.stop();
            m_session.disconnect();
        }
    }
    endPanel();
}

// The small maps first: they suit most people who play alone
std::vector<std::string> Ui::mapList(bool night) {
    std::vector<std::string> maps = m_training.maps();
    std::erase_if(maps, [&](const std::string& m) { const Arena* f = mapFile(m); return f && isNight(f->defaultMode) != night; });
    std::stable_sort(maps.begin(), maps.end(), [&](const std::string& a, const std::string& b) {
        auto rank = [&](const std::string& m) { const Arena* f = mapFile(m); return f ? int(f->size) : 9; };
        return rank(a) < rank(b);
    });
    return maps;
}

std::vector<std::string> Ui::mapsFor(MapsFor who) {
    std::vector<std::string> maps = mapList(who == MapsFor::Host && m_settings.host.play.mode == u8(Mode::LongNight));
    if (const auto night = mapList(true); who == MapsFor::Practice) maps.insert(maps.end(), night.begin(), night.end()); // there one may practise everywhere
    return maps;
}

// Name and size of a map. Without one the players vote, or the game takes any
std::pair<std::string, std::string> Ui::mapWords(const std::string& id, bool vote) {
    static constexpr const char* sizes[] = {"Small", "Medium", "Large"};
    if (id.empty()) return vote ? std::pair<std::string, std::string>{"By vote", "Everybody has a say"} : std::pair<std::string, std::string>{"Surprise me", "Another map every time"};
    const Arena* a = mapFile(id);
    if (!a) return {id, "Damaged map file"};
    return {a->title, std::format("{}, {} to {}", sizes[size_t(a->size)], std::max(a->minPlayers, 2), a->maxPlayers)};
}

bool Ui::mapGrid(const std::vector<std::string>& files, std::string& chosen, int rowsInView, bool any, bool vote) {
    std::vector<std::string> maps = files;
    if (any) maps.insert(maps.begin(), "");
    if (std::find(maps.begin(), maps.end(), chosen) == maps.end()) chosen = maps.empty() ? "" : maps[0];
    bool clicked = false;
    const float between = px(10);
    const int columns = std::max(1, int((ImGui::GetContentRegionAvail().x + between) / (px(212) + between)));
    const int rows = std::clamp((int(maps.size()) + columns - 1) / columns, 1, rowsInView); // more than that scroll
    ImGui::BeginChild("maps", {0, px(float(rows) * 208 + 4)}, ImGuiChildFlags_NavFlattened);
    for (size_t i = 0; i < maps.size(); ++i) {
        if (int(i) % columns) ImGui::SameLine(0, between);
        ImGui::PushID(int(i));
        const auto [name, info] = mapWords(maps[i], vote);
        if (mapCard(maps[i], name, info, maps[i] == chosen, false)) chosen = maps[i], clicked = true;
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (files.empty()) note("No maps found. The folder data/maps next to the game is missing.", look::bad);
    return clicked;
}

// The map of a match that is being set up, large. A click shows all of them
void Ui::mapChoice(std::string& map, MapsFor who) {
    const bool vote = who == MapsFor::Host;
    const std::vector<std::string> maps = mapsFor(who);
    if (std::find(maps.begin(), maps.end(), map) == maps.end()) map.clear();
    const bool only = maps.size() < 2;
    const std::string id = only && !maps.empty() ? maps[0] : map;
    const auto [name, info] = mapWords(id, vote);
    constexpr glm::vec2 size{440, 316};
    ImGui::BeginGroup();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const bool clicked = card("map", size, false, !only);
    const bool over = !only && (ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible));
    ImGui::SetCursorScreenPos({o.x + px(8), o.y + px(8)});
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (!id.empty() || maps.size() < 6) mapPreview(id, {size.x - 16, 236});
    else { // any of them: some small ones in the dark
        constexpr glm::vec2 part{(size.x - 16 - 8) / 3, (236 - 4) / 2.f};
        for (int i = 0; i < 6; ++i) {
            ImGui::SetCursorScreenPos({o.x + px(8 + float(i % 3) * (part.x + 4)), o.y + px(8 + float(i / 3) * (part.y + 4))});
            mapPreview(maps[size_t(i) * maps.size() / 6], part);
        }
        d->AddRectFilled({o.x + px(8), o.y + px(8)}, {o.x + px(size.x - 8), o.y + px(244)}, look::faded(look::ink, 0.55f), px(8));
        text(d, m_title, px(110), {o.x + px(size.x / 2), o.y + px(70)}, look::gold, "?", 0.5f);
    }
    const float side = only ? 0 : px(158);
    text(d, m_title, px(look::strong), {o.x + px(look::inside), o.y + px(253)}, look::goldLit, fit(m_title, px(look::strong), name, px(size.x) - side - px(28)), 0, false);
    text(d, m_body, px(look::small), {o.x + px(look::inside), o.y + px(283)}, look::soft, fit(m_body, px(look::small), info, px(size.x) - side - px(28)), 0, false);
    if (!only) { // looks like a button, but the whole card is one
        const Box b{o.x + px(size.x - 156), o.y + px(258), o.x + px(size.x - 12), o.y + px(302)};
        plate(d, b, over ? look::lit : look::raised, over ? look::gold : look::line, look::cornerSmall);
        text(d, m_title, px(look::body), {b.middle().x, b.y0 + px(10)}, look::white, "Change map", 0.5f, false);
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy({px(size.x), px(size.y)});
    ImGui::EndGroup();
    if (clicked) m_mapsFor = who, trail.open(Screen::Maps);
}

// All maps, for the match that is being set up. A click takes one and leads back
void Ui::mapsMenu() {
    if (beginPanel("##maps", 1390, 0)) {
        title(countdownTitle("Choose a map").c_str());
        SetupMsg& h = m_settings.host.play;
        const bool ofHost = m_mapsFor == MapsFor::Host;
        std::string& map = ofHost ? h.map : m_mapsFor == MapsFor::Practice ? m_settings.practice.map : m_settings.play.map;
        if (mapGrid(mapsFor(m_mapsFor), map, 2, true, ofHost)) {
            settingsChanged = true;
            if (ofHost && host()) m_session.setup(h);
            back();
        }
        if (footBack()) back();
    }
    endPanel();
}

// One sentence about the chosen mode
static std::string modeHint(u8 mode, bool host, const GameData* gd) {
    switch (Mode(mode)) {
    case Mode::TeamDeathmatch: return gd ? std::format("Two teams. The first with {} kills wins.", gd->tdm.killsToWin) : "Two teams. Defeat the others.";
    case Mode::LastWizardStanding: return "Everybody alone, and the circle shrinks. The last one standing wins the round.";
    case Mode::Capture: return "Two teams. Stand in the circles to hold them: that brings points.";
    case Mode::LongNight: return "All together against the dead. The night has no end: how far do you get?";
    default: return host ? "The players vote for the mode before every match." : "Each map with the mode that it was made for.";
    }
}

void Ui::startPlaying(const PlaySetup& setup) {
    resume();
    m_firstMatch = false;
    m_connectAttempted = false;
    settingsChanged = true;
    m_training.play(setup, m_settings.name);
}

void Ui::playMenu() {
    if (beginPanel("##play", 1180, 0)) {
        PlaySetup& s = m_settings.play;
        title("Play");
        static constexpr const char* modes[] = {"Duel", "Team Deathmatch", "Last Wizard Standing", "Capture", "By map"};
        static_assert(int(Mode::TeamDeathmatch) == 1 && int(Mode::Capture) == 3);
        const int mode = choice("mode", modes, 5, s.duel ? 0 : s.mode == kNoVote ? 4 : s.mode);
        s.duel = mode == 0;
        s.mode = s.duel ? u8(Mode::TeamDeathmatch) : mode == 4 ? kNoVote : u8(mode);
        middle(s.duel ? std::format("{}. The first with {} kills wins.", s.watch ? "Two bots, one against the other" : "You against one bot", kDuelKills) : modeHint(s.mode, false, rules()), look::bright);
        ImGui::Spacing();
        mapChoice(s.map, MapsFor::Play);
        ImGui::SameLine(0, px(28));
        ImGui::BeginGroup();
        section("Who fights");
        constexpr float column = 150;
        float next = ImGui::GetCursorPosY(); // the same three rows in every mode, so that nothing moves
        auto line = [&](const std::string& label) {
            ImGui::SetCursorPosY(next);
            next += px(46) + ImGui::GetStyle().ItemSpacing.y;
            row(label.c_str(), column);
        };
        auto strength = [&](const char* id, BotLevel& level) { level = BotLevel(choice(id, kLevels, 3, int(level) - 1) + 1); };
        line("You");
        static constexpr const char* part[] = {"Fight", "Watch"};
        if (const bool watch = choice("you", part, 2, s.watch); watch != s.watch) s.watch = watch, s.friends += watch ? 1 : -1; // a bot takes our place
        s.fit();
        const int me = !s.watch;
        const bool sides = s.sides() && !s.duel;
        if (sides || (s.duel && s.watch)) {
            auto side = [&](int t, int& bots, int least, int& against, BotLevel& level) {
                ImGui::PushID(t);
                line(me ? t ? "Against you" : "On your side" : std::string(look::team(t).name) + (s.duel ? " bot" : " team"));
                if (sides) {
                    if (const int n = stepper("many", bots, least, kMaxPlayers - 1 - (t ? 0 : me), bots ? std::format("{} {}", bots, bots == 1 ? "bot" : "bots") : "Only you", 190); n != bots) bots = n, against = std::min(against, kMaxPlayers - me - n); // more here, fewer there
                    ImGui::SameLine(0, px(14));
                }
                ImGui::BeginDisabled(!bots);
                strength("level", level);
                ImGui::EndDisabled();
                ImGui::PopID();
            };
            side(0, s.friends, 1 - me, s.foes, s.friendLevel);
            side(1, s.foes, 1, s.friends, s.bots);
        } else {
            line("Wizards");
            if (!s.duel) s.wizards = stepper("wizards", s.wizards, 2, kMaxPlayers, std::format("{} wizards", s.wizards), 250), ImGui::SameLine(0, px(18));
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + px(11));
            note(s.watch ? "All of them bots" : s.duel || s.wizards == 2 ? "You and a bot" : std::format("You and {} bots", s.wizards - 1));
            line("Strength");
            strength("bots", s.bots);
        }
        ImGui::SetCursorPosY(next);
        static constexpr const char* how[] = {"Slow, and misses often.", "Knows the spells, and uses them.", "Fast, aims well and punishes mistakes."};
        const Arena* a = s.map.empty() ? nullptr : mapFile(s.map);
        const bool same = (!sides && !(s.duel && s.watch)) || !s.friends || s.friendLevel == s.bots;
        const std::string words = (sides ? std::format("{} against {}. ", me + s.friends, s.foes) : "") + (same ? how[int(s.bots) - 1] : "");
        if (const int wizards = s.duel ? 2 : sides ? me + s.friends + s.foes : s.wizards; a && (wizards > a->maxPlayers || wizards < a->minPlayers)) note(std::format("{} is best with {} to {} wizards.", a->title, std::max(a->minPlayers, 2), a->maxPlayers), look::warn);
        else ImGui::SetCursorPosX(ImGui::GetCursorPosX() + px(column)), note(words);
        section("What you take along");
        ImGui::BeginDisabled(s.watch);
        magickRow("Magicks", false, column);
        ImGui::EndDisabled();
        ImGui::EndGroup();
        const bool none = mapList(false).empty();
        if (none) note("No maps found. The folder data/maps next to the game is missing.", look::bad);
        if (!m_training.error.empty()) note(m_training.error, look::bad);
        if (footBack()) back();
        ImGui::BeginDisabled(none);
        if (footMain(s.watch ? "Watch" : s.duel ? "Begin the duel" : "Fight!")) startPlaying(s);
        ImGui::EndDisabled();
    }
    endPanel();
}

void Ui::nightMenu() {
    if (beginPanel("##night", 1000, 0)) {
        PlaySetup& s = m_settings.night;
        title("The Long Night");
        std::string map;
        for (const std::string& m : m_training.maps())
            if (const Arena* a = mapFile(m); map.empty() && a && isNight(a->defaultMode)) map = m;
        mapPreview(map, {390, 250});
        ImGui::SameLine(0, px(24));
        ImGui::BeginGroup();
        ImGui::PushTextWrapPos(0);
        note("The dead climb out of their graves, wave after wave, and every wave is worse. All wizards fight on the same side.", look::bright);
        note("Whoever falls returns after the wave. If all are down at the same time, the night is over. How far do you get?", look::bright);
        note("The more wizards you are, the more enemies come. Some waves are special, and now and then the Lich joins in.", look::bright);
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
        section("Who fights");
        row("Wizards");
        s.wizards = stepper("wizards", s.wizards, 1, kMaxPlayers, s.wizards == 1 ? "You alone" : std::format("You and {} {}", s.wizards - 1, s.wizards == 2 ? "bot" : "bots"), 290);
        if (s.wizards > 1) {
            ImGui::SameLine(0, px(18));
            s.bots = BotLevel(choice("bots", kLevels, 3, int(s.bots) - 1) + 1);
        }
        section("How far you got");
        nightTiles(s.wizards);
        if (map.empty()) note("There is no map for The Long Night in the folder data/maps.", look::bad);
        else if (!m_training.error.empty()) note(m_training.error, look::bad);
        magickRow("Magicks", false, 130);
        if (footBack()) back();
        if (footMore("With friends")) { // from here the same way as for every other game
            if (m_session.state != Session::State::Offline) leaveMatch();
            m_settings.host.play = {0, m_settings.host.play.bots, u8(Mode::LongNight), ""};
            trail.open(Screen::Host);
        }
        ImGui::BeginDisabled(map.empty());
        if (footMain("Begin the night")) {
            resume();
            m_connectAttempted = false;
            settingsChanged = true;
            s.mode = u8(Mode::LongNight);
            m_firstMatch = false;
            m_training.play(s, m_settings.name);
        }
        ImGui::EndDisabled();
    }
    endPanel();
}

// The addresses are looked up again now and then: a cable or a wireless network may have come or gone
std::vector<std::string> Ui::ownPlaces() {
    if ((m_addressAge += ImGui::GetIO().DeltaTime) > 3) m_addresses = ownAddresses(), m_addressAge = 0;
    const int port = m_training.hosting() ? m_training.port() : m_settings.host.port;
    std::vector<std::string> all;
    for (u32 a : m_addresses) all.push_back(port == kDefaultPort ? addressText(a) : std::format("{}:{}", addressText(a), port));
    return all;
}

// For the host: how friends get in. It has a golden frame, because without it nobody comes
void Ui::invite() {
    const std::vector<std::string> at = ownPlaces();
    m_copied += ImGui::GetIO().DeltaTime;
    if (at.empty()) return note("This computer is in no network at the moment, so nobody can join yet.", look::warn);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = px(62), mid = o.y + h / 2, inside = px(18);
    plate(d, {o.x, o.y, o.x + w, o.y + h}, look::card, look::gold);
    const std::string more = "Not in your network?";
    float x = o.x + inside;
    auto say = [&](ImFont* f, float size, ImU32 col, const std::string& t) {
        text(d, f, px(size), {x, mid - px(size) / 2}, col, t, 0, false);
        x += wide(f, px(size), t) + px(14);
    };
    say(m_title, look::strong, look::goldLit, "Invite friends");
    say(m_body, look::small, look::soft, "They join at");
    say(m_title, look::heading, look::white, at[0]);
    ImGui::SetCursorScreenPos({x, mid - px(21)});
    if (button(m_copied < 1.5f ? "Copied###copy" : "Copy###copy", {110, 42})) ImGui::SetClipboardText(at[0].c_str()), m_copied = 0;
    ImGui::SetCursorScreenPos({o.x + w - px(260 + 10), mid - px(21)});
    if (button(more.c_str(), {260, 42})) trail.open(Screen::Internet);
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy({w, h});
    if (at.size() > 1) {
        std::string others;
        for (size_t i = 1; i < std::min<size_t>(at.size(), 4); ++i) others += (i > 1 ? ", " : "") + at[i];
        ImGui::PushFont(m_body, px(look::small));
        note("If that does not work: " + others);
        ImGui::PopFont();
    }
}

void Ui::internetPage() {
    if (beginPanel("##internet", 900, 0)) {
        title("Friends over the internet");
        const int port = m_training.hosting() ? m_training.port() : m_settings.host.port;
        note("Your router keeps strangers out, and with them your friends. Three steps let them in. You need to do the first two only once.");
        ImGui::Spacing();
        ownPlaces(); // looks them up
        const std::string me = m_addresses.empty() ? "this computer" : addressText(m_addresses[0]);
        auto step = [&](int n, const char* what, const std::string& how) {
            ImGui::PushFont(m_title, px(look::heading));
            ImGui::TextColored(vec(look::gold), "%d.  %s", n, what);
            ImGui::PopFont();
            note(how, look::bright);
            ImGui::Spacing();
        };
        auto rule = [&](int port, const std::string& to) { // what has to be typed there, easy to find
            const std::pair<const char*, std::string> values[] = {{"Protocol", "UDP"}, {"Port, outside and inside", std::to_string(port)}, {"To", to}};
            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImVec2 o = ImGui::GetCursorScreenPos();
            const float w = (ImGui::GetContentRegionAvail().x - 2 * px(look::gap)) / 3, h = px(66);
            for (int i = 0; i < 3; ++i) {
                const float x = o.x + float(i) * (w + px(look::gap));
                plate(d, {x, o.y, x + w, o.y + h}, look::card, look::lineSoft);
                text(d, m_body, px(look::small), {x + w / 2, o.y + px(7)}, look::soft, values[i].first, 0.5f, false);
                text(d, m_title, px(look::strong), {x + w / 2, o.y + px(33)}, look::gold, values[i].second, 0.5f, false);
            }
            ImGui::Dummy({1, h});
            ImGui::Spacing();
        };
        step(1, "Tell the router where the game is", std::string("Open the page of your router in a browser. Its address is often printed on the router, for example 192.168.1.1. Look for \"Port forwarding\", sometimes called \"NAT\" or \"Virtual server\", and add a rule with these values:"));
        rule(port, me);
#ifdef _WIN32
        step(2, "Let the game through the firewall", "When you open a game for the first time, Windows asks about Wizzwar. Allow it, for private and for public networks.");
#else
        step(2, "Let the game through the firewall", std::format("If this computer has one, allow UDP port {}. With ufw: sudo ufw allow {}/udp", port, port));
#endif
        step(3, "Send your friends your public address", std::format("A search for \"what is my IP\" shows it. {}", port == kDefaultPort ? "They enter it under \"Join a game\"." : std::format("They enter it under \"Join a game\", with port {}.", port)));
        note("The game cannot check this by itself: ask a friend to try. If it still does not work, your provider may share one address between several homes. Then somebody else has to host.");
        if (footBack()) back();
    }
    endPanel();
}

void Ui::hostMenu() {
    const bool open = m_session.state == Session::State::Lobby || m_session.state == Session::State::Match; // our own game: from here on every change counts at once
    if (beginPanel("##host", 1240, 0)) {
        HostSetup& s = m_settings.host;
        const SetupMsg before = s.play;
        title(open ? countdownTitle("Host settings").c_str() : "Host a game");
        middle(m_session.state == Session::State::Match ? "This match goes on as it is. Changes count from the next one on." : open ? "Changes count at once, for everybody." : "The game runs on this computer. It ends when you leave.");
        static constexpr const char* modes[] = {"Team Deathmatch", "Last Wizard Standing", "Capture", "The Long Night", "By vote"};
        static_assert(kModeCount == 5);
        const int mode = choice("mode", modes, 5, s.play.mode == kNoVote ? 4 : s.play.mode - 1);
        s.play.mode = mode == 4 ? kNoVote : u8(mode + 1);
        middle(modeHint(s.play.mode, true, rules()), look::bright);
        ImGui::Spacing();
        mapChoice(s.play.map, MapsFor::Host);
        ImGui::SameLine(0, px(28));
        ImGui::BeginGroup();
        auto entry = [&](const char* label, const char* id, const char* hint, std::string& text, ImGuiInputTextFlags flags = 0) {
            row(label, 160, 40);
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint(id, hint, &text, flags);
        };
        if (!open) {
            section("Your game");
            entry("Your name", "##you", "", m_settings.name);
            entry("Password", "##pw", "none: everybody may join", s.password, ImGuiInputTextFlags_Password);
        }
        section("Who fights");
        const int most = open ? std::max<int>(m_session.roster.maxPlayers, 2) : s.places;
        if (!open) {
            row("Places", 160);
            s.places = stepper("places", s.places, 2, kMaxPlayers, std::format("{} wizards", s.places), 270);
        }
        row("Bots", 160);
        const int fill = std::min<int>(s.play.places, most); // 0 = none, otherwise from two on
        const int bots = stepper("bots", std::max(fill - 1, 0), 0, most - 1, fill ? std::format("Fill up to {}", fill) : "No bots", 270);
        if (bots != std::max(fill - 1, 0)) s.play.places = u8(bots ? bots + 1 : 0);
        if (s.play.places) {
            ImGui::SameLine(0, px(14));
            s.play.bots = BotLevel(choice("levels", kLevels, 3, int(s.play.bots) - 1) + 1);
            note("A bot makes room when somebody joins.");
        }
        row("", 160);
        bool vote = s.play.voteBots;
        if (ImGui::Checkbox("The players may vote on the bots", &vote)) s.play.voteBots = vote;
        if (!open) { // almost nobody needs these. A port that is in use does
            if (!m_training.error.empty()) m_hostMore = true;
            if (m_hostMore) {
                row("", 160);
                ImGui::Checkbox("Keep the best nights of The Long Night, with names", &s.records);
                entry("Game name", "##game", (m_settings.name + "'s game").c_str(), s.name);
                row("Port", 160, 40);
                ImGui::SetNextItemWidth(-1);
                ImGui::InputInt("##port", &s.port, 0);
                s.port = glm::clamp(s.port, 1, 65535);
            } else if (calmButton("More options", {200, 40})) m_hostMore = true;
        } else if (m_session.state == Session::State::Match) { // in the lobby the list stands there
            section("Players");
            if (!others()) note("Nobody else is here yet.");
            for (const RosterEntry& p : m_session.roster.players)
                if (p.bot == BotLevel::None && p.slot != m_session.slot) lobbyRow(p, p.playing ? "Plays" : "In the lobby", look::quiet, -1);
        }
        if (open && !m_session.roster.watchers.empty()) { // here, so that they can be removed too
            if (m_session.state == Session::State::Lobby) section("Who watches");
            for (const RosterEntry& p : m_session.roster.watchers)
                if (p.slot != m_session.slot || m_session.state == Session::State::Lobby) lobbyRow(p, "Watches", look::quiet, -1);
        }
        ImGui::EndGroup();
        if (open && (before.places != s.play.places || before.bots != s.play.bots || before.mode != s.play.mode || before.map != s.play.map || before.voteBots != s.play.voteBots)) m_session.setup(s.play), settingsChanged = true;
        const bool none = mapList(false).empty();
        if (none) note("No maps found. The folder data/maps next to the game is missing.", look::bad);
        if (open) {
            if (m_session.state == Session::State::Match) ImGui::Spacing(), invite();
            if (footBack()) back();
        } else {
            if (!m_training.error.empty()) note(m_training.error, look::bad);
            else middle("Once it is open, the game shows you the address for your friends.");
            if (footBack()) back();
            ImGui::BeginDisabled(none);
            if (footMain("Open the game")) {
                resume();
                m_connectAttempted = false;
                settingsChanged = true;
                m_training.host(s, m_settings.name);
            }
            ImGui::EndDisabled();
        }
    }
    endPanel();
}

// Games that answer in this network
void Ui::lanGames() {
    if (!m_lan) m_lan = std::make_unique<LanSearch>();
    m_lan->update(m_time);
    section("In your network");
    if (m_lan->games().empty()) { // as high as a game, so that nothing jumps when the first one comes
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = px(46);
        track({w, h});
        text(ImGui::GetWindowDrawList(), m_body, px(look::small), {o.x + px(14), o.y + px(12)}, look::soft, "Looking for games. They appear here by themselves" + std::string(size_t(m_time * 2) % 4, '.'), 0, false);
        ImGui::Dummy({w, h});
    }
    for (const LanSearch::Game& g : m_lan->games()) {
        ImGui::PushID(int(g.host ^ g.port));
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        const float h = px(46), w = ImGui::GetContentRegionAvail().x;
        ImGui::BeginDisabled(!g.fits());
        const bool go = ImGui::InvisibleButton("join", {w, h}, ImGuiButtonFlags_EnableNav);
        ImGui::EndDisabled();
        const float shine = g.fits() ? feel() : 0;
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(corner, {corner.x + w, corner.y + h}, look::mixed(look::raised, look::lit, shine), px(look::cornerSmall));
        d->AddRect(corner, {corner.x + w, corner.y + h}, look::mixed(look::lineSoft, look::gold, shine), px(look::cornerSmall), px(1.4f));
        const FoundMsg& i = g.info;
        const std::string state = !g.fits() ? (i.version < kProtocolVersion ? "older version of the game" : "newer version of the game") : std::format("{}{} of {}{}", i.password ? "password, " : "", i.people, i.places, i.inMatch ? std::string(", ") + modeTitle(i.mode) : ", in the lobby");
        const std::string name = i.name.empty() ? g.address() : i.name;
        text(d, m_title, px(look::body), {corner.x + px(14), corner.y + px(11)}, g.fits() ? look::white : look::quiet, fit(m_title, px(look::body), name, w - wide(m_body, px(look::small), state) - px(44)), 0, false);
        text(d, m_body, px(look::small), {corner.x + w - px(14), corner.y + px(12)}, look::soft, state, 1, false);
        ImGui::PopID();
        if (!go) continue;
        play("click", Sound::Click);
        const std::string address = g.address(); // joining ends the search
        const int port = g.port;
        if (i.password && password.empty()) { // ask for it first
            m_settings.address = address;
            m_settings.port = port;
            m_session.error = "This game needs a password.";
            m_session.wantsPassword = m_askPassword = true;
        } else join(address, port);
        break;
    }
}

static constexpr const char* kSides[] = {"Dummies", "Bots", "The dead"}; // to practise on
static int sideOf(const TrainingOptions& o) { return o.foe != Foe::None ? 2 : o.bot != BotLevel::None ? 1 : 0; }
static void takeSide(TrainingOptions& o, int side) {
    o.foe = side == 2 ? Foe::Thrower : Foe::None;
    o.bot = side == 1 ? BotLevel::Normal : BotLevel::None;
    o.dummies = side == 1 ? 1 : std::max(o.dummies, 1);
}

// What to do in practice, and where. Also shown during practice, to change it
void Ui::trainingMenu() {
    if (beginPanel("##training", 1240, 0)) {
        PracticeSetup& p = m_settings.practice;
        title("Practice");
        const int was = sideOf(p.options), side = choice("kind", kSides, 3, was);
        if (side != was) takeSide(p.options, side);
        static constexpr const char* what[] = {"Try your spells on somebody who does what you want. Nothing counts.", "Try your spells on bots that fight back. Nothing counts.",
                                               "The enemies of The Long Night, one kind at a time. Nothing counts."};
        middle(what[side], look::bright);
        ImGui::Spacing();
        mapChoice(p.map, MapsFor::Practice);
        ImGui::SameLine(0, px(28));
        ImGui::BeginGroup();
        section("Against whom");
        practiceOptions(p.options);
        section("What you take along");
        magickRow("Magicks", false, 130);
        ImGui::EndGroup();
        const std::vector<std::string> maps = mapsFor(MapsFor::Practice);
        if (maps.empty()) note("No maps found. The folder data/maps next to the game is missing.", look::bad);
        if (!m_training.error.empty()) note(m_training.error, look::bad);
        if (footBack()) back();
        ImGui::BeginDisabled(maps.empty());
        if (footMain("Start")) startPractice();
        ImGui::EndDisabled();
    }
    endPanel();
}

void Ui::startPractice() {
    PracticeSetup& p = m_settings.practice;
    resume();
    m_firstMatch = m_connectAttempted = false;
    settingsChanged = true;
    std::string map = p.map;
    if (const auto small = mapList(p.options.foe != Foe::None); map.empty() && !small.empty()) map = small[std::random_device{}() % small.size()];
    m_training.options = p.options;
    m_training.start(map, m_settings.name);
}

// Which ones, how many, and what they do
void Ui::practiceOptions(TrainingOptions& o) {
    const int side = sideOf(o);
    auto hint = [&](const char* t) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + px(130));
        note(t);
    };
    static constexpr const char* kinds[] = {"Throwers", "Frostbinders", "Bulwarks", "Sappers", "Menders", "Rushers", "The Lich"};
    static_assert(std::size(kinds) == size_t(kFoeCount) - 1);
    if (side == 1) {
        row("Strength");
        o.bot = BotLevel(choice("strength", kLevels, 3, int(o.bot) - 1) + 1);
        hint("They fight as in a match, with magicks of their own. Several are on one side.");
    } else if (side == 2) {
        row("Which ones");
        if (const Foe f = Foe(choice("which", kinds, kFoeCount - 1, int(o.foe) - 1, -1, 3) + 1); f != o.foe) o.foe = f, o.dummies = f == Foe::Lich ? 1 : std::max(o.dummies, 1);
        hint("These come from The Long Night. They fight back.");
    }
    row("How many");
    o.dummies = stepper("many", o.dummies, 0, kMaxDummies, o.dummies ? std::to_string(o.dummies) : "None");
    if (side == 0) {
        static constexpr const char* modes[] = {"Stand still", "Walk", "Raise barriers", "Cast spells"};
        row("They");
        o.mode = DummyMode(choice("they", modes, 4, int(o.mode), -1, 2));
        if (o.mode == DummyMode::Cast) {
            static constexpr const char* spells[] = {"Beam", "Rock", "Spray", "Lightning", "Mixed"};
            row("Spell");
            o.spell = DummySpell(choice("spell", spells, 5, int(o.spell)));
            hint("They cast when they see you and you are close enough.");
        }
    }
    static constexpr const char* pauses[] = {"As in a match", "Off"};
    row("Cooldowns");
    o.cooldowns = choice("cooldowns", pauses, 2, o.cooldowns ? 0 : 1) == 0;
}

// The same while one practises
void Ui::trainingPanel() {
    TrainingOptions& o = m_training.options;
    const TrainingOptions before = o;
    row("Against");
    const int was = sideOf(o), side = choice("against", kSides, 3, was);
    if (side != was) takeSide(o, side);
    practiceOptions(o);
    if (before.foe != o.foe || before.bot != o.bot || before.dummies != o.dummies || before.mode != o.mode || before.spell != o.spell || before.cooldowns != o.cooldowns) m_training.apply();
    magickRow("Magicks", false, 130);
    if (button("Reset health, cooldowns and all others", {-1, 46})) m_training.apply(1);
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
    if (m_training.practising()) return mapFile(m_training.map);
    if (m_session.state == Session::State::Lobby) { // the server has already counted the votes
        const Arena* a = mapFile(m_session.roster.mapId);
        for (const auto& m : m_session.serverMaps)
            if (a && m.id == a->id && m.checksum == a->checksum) return a;
        return nullptr;
    }
    if ((trail.now() == Screen::Play || (trail.now() == Screen::Maps && m_mapsFor == MapsFor::Play)) && m_session.state == Session::State::Offline) return m_settings.play.map.empty() ? nullptr : mapFile(m_settings.play.map);
    if (trail.now() == Screen::Night && m_session.state == Session::State::Offline)
        for (const std::string& m : m_training.maps())
            if (const Arena* a = mapFile(m); a && isNight(a->defaultMode)) return a;
    return (trail.now() == Screen::Training || (trail.now() == Screen::Maps && m_mapsFor == MapsFor::Practice)) && m_session.state == Session::State::Offline && !m_settings.practice.map.empty() ? mapFile(m_settings.practice.map) : nullptr;
}

void Ui::curtain(float dark) {
    if (dark > 0) ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, im(m_size), look::faded(look::ink, dark * dark * (3 - 2 * dark)));
}
void Ui::mapLoading(bool title) {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    d->AddRectFilled({0, 0}, im(m_size), look::ink);
    if (title && m_scene.arena()) text(d, m_title, px(60), {m_size.x / 2, m_size.y * 0.45f}, look::bright, m_scene.arena()->title, 0.5f);
}

// How a map looks. Without a picture a small plan: walls light, low cover dark, water blue, spawns in the team colours.
void Ui::mapPreview(const std::string& id, glm::vec2 size) {
    ImVec2 corner = ImGui::GetCursorScreenPos();
    glm::vec2 s{px(size.x), px(size.y)}, o{corner.x, corner.y};
    ImGui::Dummy(im(s));
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(im(o), im(o + s), look::ink, px(8));
    if (id.empty()) return text(d, m_title, px(84), o + s * 0.5f - glm::vec2(0, px(54)), look::gold, "?", 0.5f); // by chance
    const Arena* a = mapFile(id);
    if (ImTextureData* t = a ? mapPicture(id, s.x) : nullptr) { // fills the frame, cut at the sides that are too long
        float have = float(t->Width) / float(t->Height), want = s.x / s.y;
        glm::vec2 cut = have > want ? glm::vec2((1 - want / have) / 2, 0) : glm::vec2(0, (1 - have / want) / 2);
        return d->AddImageRounded(t->GetTexRef(), im(o), im(o + s), im(cut), im(1.f - cut), look::white, px(8));
    }
    if (!a) return text(d, m_body, px(look::small), o + s * 0.5f - glm::vec2(0, px(10)), look::quiet, "No preview", 0.5f);
    d->PushClipRect(im(o), im(o + s), true); // a map may go on beyond its bounds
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
        for (const Spawn& p : a->teamSpawns[t]) d->AddCircleFilled(im(mid + p.pos * k), std::max(px(2.5f), 0.7f * k), look::team(t).text, 12);
    d->PopClipRect();
}

// A picture with a name to click on. marked: filled and golden, mine: white frame
static constexpr glm::vec2 kMapCard{212, 196};
bool Ui::mapCard(const std::string& id, const std::string& name, const std::string& info, bool marked, bool mine, bool votes) {
    ImDrawList* c = ImGui::GetWindowDrawList();
    ImGui::BeginGroup();
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const glm::vec2 o{corner.x, corner.y}, s{px(kMapCard.x), px(kMapCard.y)};
    const bool clicked = card("card", kMapCard, marked, true, mine);
    ImGui::SetCursorScreenPos({corner.x + px(7), corner.y + px(7)});
    mapPreview(id, {kMapCard.x - 14, 124});
    text(c, m_title, px(look::body), o + glm::vec2(px(11), px(137)), marked ? look::goldLit : look::white, fit(m_title, px(look::body), name, s.x - px(20)), 0, false);
    text(c, m_body, px(look::small), o + glm::vec2(px(11), px(165)), look::soft, fit(m_body, px(look::small), info, s.x - px(20)), 0, false);
    if (votes) { // in words, so that nobody has to know what the colours of the frames mean
        float x = o.x + px(13);
        auto tag = [&](const char* t, ImU32 ground, ImU32 ink) {
            const float w = wide(m_title, px(look::small), t) + px(18);
            plate(c, {x, o.y + px(13), x + w, o.y + px(41)}, ground, 0, look::cornerSmall);
            text(c, m_title, px(look::small), {x + w / 2, o.y + px(16)}, ink, t, 0.5f, false);
            x += w + px(6);
        };
        if (marked) tag("Next", look::gold, look::onGold);
        if (mine) tag("Your vote", look::white, look::onGold);
    }
    ImGui::SetCursorScreenPos(corner);
    ImGui::Dummy(im(s));
    ImGui::EndGroup();
    return clicked;
}

// The maps to choose from and the modes. Dots in the colours of the players show who wants what.
void Ui::voting() {
    const RosterMsg& r = m_session.roster;
    const RosterEntry* me = m_session.me();
    std::string myMap = me && me->mapVote < r.candidates.size() ? r.candidates[me->mapVote].id : "";
    const bool myRematch = !myMap.empty() && r.candidates[me->mapVote].rematch;
    u8 myMode = me ? me->modeVote : kNoVote;
    ImDrawList* d = ImGui::GetWindowDrawList();
    auto dots = [&](ImDrawList* d, glm::vec2 at, auto&& votedForThis) { // from the right to the left. On the upper edge of a segment, so that they do not cover its name
        for (const auto* list : {&r.players, &r.watchers})
            for (const RosterEntry& p : *list) {
                if (!votedForThis(p)) continue;
                d->AddCircleFilled(im(at), px(7), list == &r.watchers ? look::soft : toU32(glm::mix(playerColor(p.slot, p.team, r.mode), glm::vec3(1), 0.28f)), 16);
                d->AddCircle(im(at), px(7), look::ink, 16, px(1.5f));
                at.x -= px(17);
            }
    };
    static constexpr const char* sizes[] = {"Small", "Medium", "Large"};
    ImGui::BeginChild("maps", {0, px(kMapCard.y + 22)}, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_HorizontalScrollbar);
    ImDrawList* c = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < r.candidates.size(); ++i) {
        const MapChoice& m = r.candidates[i];
        if (i) ImGui::SameLine(0, px(12));
        ImGui::PushID(int(i));
        ImVec2 corner = ImGui::GetCursorScreenPos();
        const bool mine = m.id == myMap && bool(m.rematch) == myRematch, next = m.id == r.mapId && m.rematch == r.rematch;
        const std::string info = m.rematch ? std::string("Same map and mode") : std::format("{}, {} to {}", sizes[size_t(m.size)], std::max<int>(m.least, 2), m.most);
        if (mapCard(m.id, m.rematch ? "Rematch" : m.title, info, next, mine, true)) m_session.vote(mine ? "" : m.id, myMode, !mine && m.rematch);
        dots(c, {corner.x + px(kMapCard.x - 16), corner.y + px(178)}, [&](const RosterEntry& p) { return p.mapVote == i; });
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (r.voteBots) {
        int people = 0, bots = 0;
        for (const RosterEntry& p : r.players) (p.bot == BotLevel::None ? people : bots) += 1;
        const int most = std::clamp(r.maxPlayers - people, 0, kMaxPlayers - 1), count = most + 1;
        const u8 mine = me ? me->botVote : kNoVote;
        if (most > 0) {
            row("Bots", 84);
            const BotLevel myLevel = me ? me->levelVote : BotLevel::None;
            const float all = ImGui::GetContentRegionAvail().x, gap = px(18), h = px(46), w = (all - gap) * 0.58f / float(count), third = (all - gap) * 0.42f / 3;
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
            ImGui::BeginGroup();
            track({w * float(count), h});
            for (int i = 0; i < count; ++i) {
                if (i) ImGui::SameLine();
                const ImVec2 corner = ImGui::GetCursorScreenPos();
                if (segment(i ? std::to_string(i).c_str() : "None", {w, h}, i == bots, mine == i)) m_session.voteBots(mine == i ? kNoVote : u8(i), myLevel);
                dots(d, {corner.x + w - px(14), corner.y + px(3)}, [&](const RosterEntry& p) { return p.botVote == i || (p.botVote != kNoVote && i == most && p.botVote > most); });
            }
            ImGui::SameLine(0, gap);
            ImGui::BeginDisabled(bots == 0); // stays where it is, so that nothing jumps under the mouse
            track({third * 3, h});
            for (int i = 0; i < 3; ++i) {
                if (i) ImGui::SameLine();
                const ImVec2 corner = ImGui::GetCursorScreenPos();
                const BotLevel level = BotLevel(i + 1);
                if (segment(kLevels[i], {third, h}, r.botLevel == level, myLevel == level)) m_session.voteBots(mine, myLevel == level ? BotLevel::None : level);
                dots(d, {corner.x + third - px(14), corner.y + px(3)}, [&](const RosterEntry& p) { return p.levelVote == level; });
            }
            ImGui::EndDisabled();
            ImGui::PopStyleVar(); // what follows keeps its distance
            ImGui::EndGroup();
        }
    }
    if (!r.modeVote) return;
    if (m_session.connected() < 2) { // alone there is only one mode to play, if the server has a map for it
        if (!r.nights) return;
        static constexpr const char* names[] = {"Sandbox", "The Long Night"};
        const int now = isNight(r.mode);
        if (const int next = choice("alone", names, 2, now); next != now) m_session.vote("", next ? u8(Mode::LongNight) : kNoVote, false);
        return;
    }
    const int count = kModeCount - 1 - !r.nights;
    const float w = ImGui::GetContentRegionAvail().x / float(count), h = px(46);
    track({w * float(count), h});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    ImGui::BeginGroup();
    for (int i = 1; i <= count; ++i) {
        if (i > 1) ImGui::SameLine();
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        if (segment(modeTitle(Mode(i)), {w, h}, r.mode == Mode(i), myMode == i)) m_session.vote(myMap, myMode == i ? kNoVote : u8(i), myRematch);
        dots(d, {corner.x + w - px(16), corner.y + px(3)}, [&](const RosterEntry& p) { return p.modeVote == i; });
    }
    ImGui::PopStyleVar();
    ImGui::EndGroup();
}

// Somebody in the lobby: a tick or an empty circle, the name, and at the right how it stands with them
void Ui::lobbyRow(const RosterEntry& p, std::string state, ImU32 color, int ready) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float h = px(33), size = px(look::body);
    float w = ImGui::GetContentRegionAvail().x - px(10);
    if (host() && p.bot == BotLevel::None && p.slot != m_session.slot) { // the second click counts, so that nobody has to go by accident
        const bool sure = m_kick == p.slot && m_time - m_kickAt < 4;
        w -= h;
        ImGui::PushID(p.slot);
        ImGui::SetCursorScreenPos({o.x + w, o.y});
        if (cross("kick", h, "Remove from the game", sure)) {
            if (sure) m_session.kick(p.slot), m_kick = -1;
            else m_kick = p.slot, m_kickAt = m_time;
        }
        ImGui::SetCursorScreenPos(o);
        ImGui::PopID();
        if (sure) state = "Click again to remove", color = look::bad;
    }
    const float right = wide(m_body, px(look::small), state);
    if (p.slot == m_session.slot) d->AddRectFilled(o, {o.x + w, o.y + h}, look::faded(look::gold, 0.14f), px(7));
    float x = o.x + px(8);
    if (ready >= 0) {
        const ImVec2 c{x + px(9), o.y + h / 2};
        if (ready) {
            d->AddCircleFilled(c, px(9), look::good, 24);
            const ImVec2 tick[] = {{c.x - px(4.5f), c.y}, {c.x - px(1), c.y + px(3.5f)}, {c.x + px(4.5f), c.y - px(3.5f)}};
            d->AddPolyline(tick, 3, look::onGold, 0, px(2.5f));
        } else d->AddCircle(c, px(8), look::quiet, 24, px(2));
        x += px(28);
    }
    const std::string name = shownName(p) + (p.slot == m_session.slot ? " (you)" : "");
    text(d, m_body, size, {x, o.y + px(4)}, isWatcher(p.slot) ? look::bright : toU32(glm::mix(playerColor(p.slot, p.team, m_session.roster.mode), glm::vec3(1), 0.28f)), fit(m_body, size, name, o.x + w - right - px(20) - x), 0, false);
    text(d, m_body, px(look::small), {o.x + w - px(8), o.y + px(6)}, color, state, 1, false);
    ImGui::Dummy({w, h});
}

std::string Ui::whoWatches() const {
    const auto& w = m_session.roster.watchers;
    if (w.empty()) return "";
    std::string names;
    for (size_t i = 0; i < w.size() && w.size() < 3; ++i) names += (i ? " and " : "") + (w[i].slot == m_session.slot ? i ? "you" : "You" : w[i].name);
    return w.size() > 2 ? std::format("{} people watch", w.size()) : names + (w.size() == 1 && w[0].slot != m_session.slot ? " watches" : " watch");
}

void Ui::runningMatch() {
    const RosterMsg& r = m_session.roster;
    const bool teams = isTeamMode(r.mode);
    if (beginPanel("##running", 900, 0)) {
        title(m_session.serverName.c_str());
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
            ImGui::TextColored(vec(look::team(0).text), "%s %d", look::team(0).name, r.teamScore[0]);
            ImGui::SameLine(0, px(26));
            ImGui::TextColored(vec(look::team(1).text), "%d %s", r.teamScore[1], look::team(1).name);
        } else ImGui::Text(isNight(r.mode) ? "Wave %d" : "Round %d", r.round);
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
                const std::string st = p.bot != BotLevel::None && !playing ? "" : p.lostFor ? std::format("Lost the connection ({} s)", p.lostFor) : !playing ? "In the lobby" : teams || isNight(r.mode) ? std::format("{} kills, {} deaths", p.kills, p.deaths) : std::format("{} rounds, {} kills", p.score, p.kills);
                lobbyRow(p, st, p.lostFor ? look::warn : look::quiet, -1);
            }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::Dummy({1, std::max(0.f, gap - px(8))});
        const bool bots = std::any_of(r.players.begin(), r.players.end(), [](const RosterEntry& p) { return p.bot != BotLevel::None && p.playing; });
        note(bots ? "You take over the wizard of a bot, right where it stands." : teams ? "You get into the team with fewer wizards." : isNight(r.mode) ? "You come to help as soon as this wave is over." : "You play from the next round on.");
        magickRow("Your magicks");
        if (footBack("Leave")) {
            m_session.disconnect();
            trail.home();
        }
        ImGui::SameLine();
        if (calmButton("Settings", {140, 58})) trail.open(Screen::Settings);
        ImGui::SameLine();
        if (calmButton("Spellbook", {140, 58})) trail.open(Screen::Spellbook);
        if (roomToWatch()) {
            ImGui::SameLine();
            if (calmButton("Watch", {110, 58})) m_session.watch(true);
        }
        if (footMain("Join match", 250)) m_session.joinMatch();
    }
    endPanel();
}

void Ui::lobby() {
    const RosterMsg& r = m_session.roster;
    const std::optional<double> startsIn = m_session.startsIn();
    const int seconds = startsIn ? int(std::ceil(*startsIn)) : 0;
    if (r.inMatch && r.mode != Mode::Sandbox) return runningMatch();
    const RosterEntry* me = m_session.me();
    const bool watching = m_session.watching(), show = watching && !playing(); // show: nobody plays, so those who watch begin
    const long bots = std::count_if(r.players.begin(), r.players.end(), [](const RosterEntry& p) { return p.bot != BotLevel::None; });
    bool vote = !r.candidates.empty();
    if (beginPanel("##lobby", vote ? 1180 : 1000, 0)) {
        std::string color = look::team(r.waitFor == 1).name;
        color[0] = char(std::tolower(color[0]));
        if (startsIn) {
            title(seconds > 0 ? std::format("The match starts in {}", seconds).c_str() : std::format("Waiting for the {} team", color).c_str());
        } else title(m_session.serverName.c_str());
        const bool night = isNight(r.mode);
        bool alone = m_session.connected() < 2 && !night, teams = !alone && isTeamMode(r.mode);
        std::string mode = alone ? "Sandbox" : modeTitle(r.mode);
        // What comes next, and at the right what helps while one waits
        const float top = ImGui::GetCursorPosY(), quiet = host() ? 470 : 290;
        ImGui::SetCursorPosY(top + px(8));
        ImGui::PushFont(m_title, px(look::strong));
        note(fit(m_title, px(look::strong), std::format("Next: {} on {}", mode, r.mapTitle), ImGui::GetContentRegionAvail().x - px(quiet + 20)), look::goldLit);
        ImGui::PopFont();
        ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - px(quiet), top});
        if (calmButton("Spellbook", {140, 42})) trail.open(Screen::Spellbook);
        ImGui::SameLine(0, px(10));
        if (calmButton("Settings", {140, 42})) trail.open(Screen::Settings);
        if (host()) {
            ImGui::SameLine(0, px(10));
            if (calmButton("Host settings", {170, 42})) trail.open(Screen::Host);
        }
        const auto count = [&](bool all) { return std::count_if(r.players.begin(), r.players.end(), [&](const RosterEntry& p) { return p.bot == BotLevel::None && !p.lostFor && (all || p.ready); }); };
        const std::string watchers = whoWatches();
        section("Who is here", (alone ? std::format("{} of {} places taken", r.players.size(), r.maxPlayers) : !playing() ? "Only bots play" : std::format("{} of {} ready", count(false), count(true))) + (watchers.empty() ? "" : ".  " + watchers));
        auto entry = [&](const RosterEntry& p) {
            lobbyRow(p, p.bot != BotLevel::None ? botLevelName(p.bot) : p.lostFor ? std::format("Lost ({} s)", p.lostFor) : p.ready ? "Ready" : "Not ready", p.lostFor ? look::warn : p.bot != BotLevel::None ? look::soft : p.ready ? look::good : look::quiet, p.bot != BotLevel::None ? -1 : p.ready);
        };
        // Two columns: the teams, or everybody one after the other. Every mode fills the same room, so that nothing moves while people vote
        ImVec2 below{}; // the line under the list: buttons for the teams, otherwise a sentence about the mode
        if (ImGui::BeginTable("teams", 2, ImGuiTableFlags_SizingStretchSame | (teams ? ImGuiTableFlags_BordersInnerV : 0))) {
            ImGui::TableNextRow();
            const size_t half = std::max<size_t>((r.players.size() + 1) / 2, 4);
            for (int t = 0; t < 2; ++t) {
                ImGui::TableNextColumn();
                if (teams) {
                    const ImVec2 o = ImGui::GetCursorScreenPos();
                    teamSign(ImGui::GetWindowDrawList(), t, {o.x + px(14), o.y + px(16)}, px(13), look::team(t).text);
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + px(38));
                    ImGui::PushFont(m_title, px(look::heading));
                    ImGui::TextColored(vec(look::team(t).text), "%s team", look::team(t).name);
                    ImGui::PopFont();
                } else {
                    ImGui::PushFont(m_title, px(look::heading));
                    ImGui::TextColored(vec(look::bright), "%s", t ? " " : alone ? !playing() ? "Nobody plays yet" : watching ? "Only one so far" : "Only you so far" : night ? "All on one side" : "Each for themselves");
                    ImGui::PopFont();
                }
                int n = 0;
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, px(3)});
                ImGui::BeginChild(t ? "red" : "blue", {0, px(vote ? 146 : 200)}, ImGuiChildFlags_NavFlattened);
                for (size_t i = 0; i < r.players.size(); ++i)
                    if (teams ? r.players[i].team == t : (i >= half) == (t == 1)) {
                        entry(r.players[i]);
                        ++n;
                    }
                if (n == 0 && teams) note("Empty");
                ImGui::EndChild();
                ImGui::PopStyleVar();
                if (!teams) {
                    if (!t) below = ImGui::GetCursorScreenPos();
                    ImGui::Dummy({1, px(46)});
                } else if (me && (watching ? roomToPlay() : me->team != t)) {
                    if (button(std::format("Join the {} team", char(std::tolower(look::team(t).name[0])) + std::string(look::team(t).name + 1)).c_str(), {-1, 46})) {
                        if (watching) m_session.watch(false);
                        m_session.setTeam(t);
                    }
                } else if (r.shuffleIn != kNoShuffle && !watching) {
                    ImGui::BeginDisabled(r.shuffleIn > 0);
                    if (calmButton(r.shuffleIn > 0 ? std::format("Mix the teams ({})###mix", r.shuffleIn).c_str() : "Mix the teams###mix", {-1, 46})) m_session.shuffleTeams();
                    ImGui::EndDisabled();
                } else ImGui::Dummy({1, px(46)});
                ImGui::GetCurrentWindow()->DC.PrevLineTextBaseOffset = 0; // otherwise the button moves the heading of the next column
            }
            ImGui::EndTable();
        }
        if (!teams) {
            std::string words = alone ? "In the sandbox nothing counts. It ends when a match can begin." : modeHint(u8(r.mode), true, rules());
            ImU32 color = look::soft;
            const int group = int(std::clamp<size_t>(r.players.size(), 1, kMaxPlayers));
            if (const NightRecord* best = night ? firstHere(group) : nullptr) {
                std::string names;
                for (const std::string& n : best->names) names += (names.empty() ? "" : ", ") + n;
                words = std::format("The best night here {}: wave {}, by {}", wizardCount(group), best->wave, names), color = look::gold;
            }
            const float room = ImGui::GetContentRegionAvail().x;
            text(ImGui::GetWindowDrawList(), m_body, px(look::body), {below.x, below.y + px(10)}, color, fit(m_body, px(look::body), words, room), 0, false);
        }
        if (vote) {
            section(m_session.connected() < 2 ? "Choose what to play" : "Vote for what comes next");
            voting();
        } else {
            section("The map");
            mapPreview(r.mapId, {212, 112});
            ImGui::SameLine(0, px(20));
            ImGui::BeginGroup();
            ImGui::PushFont(m_title, px(look::heading));
            ImGui::TextUnformatted(r.mapTitle.c_str());
            ImGui::PopFont();
            static constexpr const char* sizes[] = {"Duel map", "Medium map", "Large map"};
            note(std::format("{}, best with {} to {} wizards", sizes[size_t(r.mapSize)], std::max<int>(r.mapMin, 2), r.mapMax));
            ImGui::EndGroup();
        }
        const bool ownMap = std::any_of(m_session.serverMaps.begin(), m_session.serverMaps.end(), [&](const auto& m) { return m.id == r.mapId && m_mapFiles[m.id].second != m.checksum; });
        std::string info = !watching && night && m_session.connected() < 2 ? "You can begin alone, and friends can join at any time."
                         : show ? bots > 1 || (night && bots) ? std::string("Nobody plays, so you start the match of the bots.") : "You watch. Add bots, or wait for somebody who plays."
                         : watching ? std::string("You watch. ") + (alone ? "The match can begin once a second wizard is here." : startsIn ? "The match is about to begin." : "The match starts when the players are ready.")
                         : alone ? std::string("You are alone: getting ready starts a sandbox with training dummies.") + (r.voteBots ? " With a bot it is a match." : "")
                         : r.waitFor != kNoTeam ? std::format("The {} team needs a wizard who is ready.", color)
                         : startsIn ? "Whoever is not ready stays here and can join later."
                         : r.countdown ? std::format("The match starts when everyone is ready, or {} seconds after more than half are.", r.countdown) : "The match starts when everyone is ready.";
        if (ownMap) info = "This server has its own version of the map. " + info;
        else if (bots && !watching && !startsIn && r.waitFor == kNoTeam) info = (r.votedBots != kNoVote ? std::string("A bot makes room when somebody joins. ") : std::format("Bots fill up to {} places. ", r.botPlaces)) + info;
        if (!r.notice.empty()) info = r.notice + (r.notice.back() == '!' || r.notice.back() == '.' ? "  " : ".  ") + info;
        magickRow("Your magicks", true);
        if (m_training.hosting()) invite();
        ImGui::Spacing();
        const float infoTop = ImGui::GetCursorPosY(), line = ImGui::GetTextLineHeight(), lines = ImGui::CalcTextSize(info.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y;
        ImGui::SetCursorPosY(infoTop + std::max(0.f, 2 * line - lines) / 2); // always room for two lines
        middle(info, r.waitFor != kNoTeam || ownMap ? look::warn : look::bright);
        ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), infoTop + 2 * line + ImGui::GetStyle().ItemSpacing.y));
        if (footBack(m_training.hosting() ? "End the game" : "Leave")) {
            if (m_training.hosting() && others()) m_askLeave = true;
            else leaveMatch();
        }
        bool ready = me && me->ready;
        const bool begins = show && bots >= (night ? 1 : 2); // otherwise there is nothing that we could start
        if (watching ? begins : roomToWatch()) {
            ImGui::SameLine(ImGui::GetContentRegionMax().x - px(320 + 180) - ImGui::GetStyle().ItemSpacing.x);
            if (calmButton(watching ? "Play along" : "Only watch", {180, 58})) m_session.watch(!watching);
        }
        ImGui::SameLine(ImGui::GetContentRegionMax().x - px(320));
        if (watching && !begins) {
            ImGui::BeginDisabled(!roomToPlay());
            if (button("Play along", {320, 58}, true)) m_session.watch(false);
            ImGui::EndDisabled();
        } else if (button(ready ? "Not ready" : show ? "Start the match" : night && m_session.connected() < 2 ? "Begin the night" : alone ? "Start sandbox" : "Ready!", {320, 58}, !ready)) m_session.setReady(!ready);
    }
    endPanel();
}

void Ui::askLeave() {
    if (beginPanel("##leave", 520, 0)) {
        const int n = others();
        title(m_askWatch ? "Only watch?" : m_training.hosting() ? "End the game?" : "Leave the match?");
        note(m_askWatch ? "You give up your wizard and what you have scored. You can play along again at any time." : m_training.hosting() ? std::format("The game runs on your computer. If you leave, it ends for {} too.", n == 1 ? "the other player" : std::format("the {} others", n)) : "The others play on without you. You give up your place and what you have scored.");
        ImGui::Spacing();
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
        if (button("Stay", {half, 56}, true)) resume();
        ImGui::SameLine();
        if (m_askWatch) {
            if (button("Watch", {half, 56})) m_session.watch(true), resume();
        } else if (button(m_training.hosting() ? "End the game" : "Leave", {half, 56})) leaveMatch();
    }
    endPanel();
}

void Ui::leaveMatch() {
    m_training.stop();
    m_session.disconnect();
    resume();
}

void Ui::pauseMenu() {
    m_menu = true;
    if (trail.now() == Screen::Settings) return settingsMenu();
    if (trail.now() == Screen::Spellbook) return spellbook();
    if (trail.now() == Screen::Magicks) return chooseMagicks();
    if (tutorial.on()) return tutorialMenu();
    if (trail.now() == Screen::Training) return trainingMenu();
    if (trail.now() == Screen::Play) return playMenu();
    if (trail.now() == Screen::Night) return nightMenu();
    if (trail.now() == Screen::Host) return hostMenu();
    if (trail.now() == Screen::Internet) return internetPage();
    if (trail.now() == Screen::Maps) return mapsMenu();
    const bool training = m_training.practising(), alone = m_training.playing(), sandbox = !training && m_session.matchInfo.mode == Mode::Sandbox, night = isNight(m_session.matchInfo.mode);
    auto leave = [&] { leaveMatch(); };
    if (m_askLeave) return askLeave();
    if (m_fromResults) return resume();
    if (beginPanel("##pause", training ? 1060 : 480, 0)) {
        title(training ? "Practice" : "Menu");
        const float w = training ? 300 : -1;
        if (training) ImGui::Spacing(), ImGui::BeginGroup(); // on the left where to go, on the right what to practise on
        else note("The match goes on while this menu is open.");
        const float top = ImGui::GetCursorPosY();
        if (button("Resume", {w, 60}, true)) resume();
        if (sandbox && button("Choose magicks", {w, 50})) trail.open(Screen::Magicks);
        if (alone && button(night ? "Change the group" : m_training.duel ? "Change the duel" : "Change the match", {w, 50})) trail.open(night ? Screen::Night : Screen::Play);
        if (training && button("Change map", {w, 50})) {
            m_settings.practice.options = m_training.options;
            m_settings.practice.map = m_training.map;
            trail.open(Screen::Training);
        }
        if (host() && button("Host settings", {w, 50})) trail.open(Screen::Host);
        if (!training && !alone && !sandbox && m_lastPhase != Phase::MatchEnd) {
            if (m_session.watching() ? roomToPlay() && button("Play along", {w, 50}) : roomToWatch() && button("Only watch", {w, 50})) {
                if (m_session.watching()) m_session.watch(false), resume();
                else m_askLeave = m_askWatch = true;
            }
        }
        if (button("Spellbook", {w, 50})) trail.open(Screen::Spellbook);
        if (button("Settings", {w, 50})) trail.open(Screen::Settings);
        // Leaving keeps its distance, so that nobody hits it by accident
        if (training) ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY() + px(18), top + m_practiceHeight * m_scale - px(50)));
        else ImGui::Dummy({1, px(14)});
        if (sandbox && calmButton("End sandbox", {w, 50})) {
            m_session.leaveSandbox();
            resume();
        }
        if (calmButton(training || alone ? "Main menu" : m_training.hosting() ? "End the game" : sandbox ? "Leave the server" : "Leave the match", {w, 50})) {
            if (m_training.hosting() ? others() == 0 : training || alone || sandbox || m_session.watching() || m_lastPhase == Phase::MatchEnd) leave(); // nothing is lost
            else m_askLeave = true;
        }
        if (training) {
            ImGui::EndGroup();
            ImGui::SameLine(0, px(34));
            ImGui::BeginGroup();
            trainingPanel();
            ImGui::EndGroup();
            m_practiceHeight = ImGui::GetItemRectSize().y / m_scale;
        }
    }
    endPanel();
}

void Ui::settingsMenu() {
    if (!beginPanel("##settings", 960, 1010)) return endPanel();
    title(countdownTitle("Settings").c_str());
    static constexpr const char* names[] = {"Game", "Graphics", "Sound", "Controls"};
    if (tabs(names, 4, m_settingsTab)) rebinding = -1;
    const char* help = nullptr;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {px(14), px(7)});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, px(8)});
    ImGui::BeginChild("body", {0, -px(152)}, ImGuiChildFlags_NavFlattened);
    float rowTop = 0;
    auto row = [&](const char* label) {
        rowTop = ImGui::GetCursorScreenPos().y;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(px(350));
        ImGui::SetNextItemWidth(-px(6));
    };
    auto explain = [&](const char* t) { // for the row above, when the mouse or the keyboard is on it
        const ImVec2 p = ImGui::GetWindowPos();
        if ((ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({p.x, rowTop}, {p.x + ImGui::GetWindowWidth(), ImGui::GetItemRectMax().y})) || (ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible)) help = t;
    };
    auto heading = [&](const char* t) {
        if (ImGui::GetCursorPosY() > px(10)) ImGui::Dummy({1, px(4)});
        ImGui::PushFont(m_title, px(look::strong));
        ImGui::TextColored(vec(look::gold), "%s", t);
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
                    play("click", Sound::Click);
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
        if (c) play("click", Sound::Click);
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
        combo("Team colours", s.teamColours, {{look::teamColours[0].name, 0}, {look::teamColours[1].name, 1}, {look::teamColours[2].name, 2}}, "Blue and orange helps with red-green colour blindness, purple and yellow differ the most in brightness. In a match the first colour is always you and your team, the second one the enemy. A moon and a sun stand for them as well.");
        { // how they look
            const float h = px(40), w = (ImGui::GetContentRegionAvail().x - px(356)) / 2;
            const ImVec2 o{ImGui::GetCursorScreenPos().x + px(350), ImGui::GetCursorScreenPos().y};
            ImDrawList* d = ImGui::GetWindowDrawList();
            for (int i = 0; i < 2; ++i) {
                const int t = look::side(i); // the first colour on the left, in a match too
                const Box b{o.x + float(i) * (w + px(6)), o.y, o.x + float(i) * (w + px(6)) + w, o.y + h};
                plate(d, b, look::team(t).fill, look::team(t).text, look::cornerSmall);
                teamSign(d, t, {b.x0 + px(26), o.y + h / 2}, px(12), look::white);
                text(d, m_title, px(look::body), {b.middle().x, o.y + px(9)}, look::white, look::teamTitle(t), 0.5f, false);
            }
            ImGui::Dummy({1, h});
        }
        settingsChanged |= check("Element keys on screen", s.showKeys, "The eight elements with their keys, at the lower left of a fight. Turn it off once you know them by heart.");
        settingsChanged |= check("Pings of your team", s.showPings, "Places that others point out for you. Your own ones are always shown.");
        settingsChanged |= check("Emotes of others", s.showEmotes, "Hello, thanks, sorry and so on, next to the wizard who says it.");
        heading("Comfort");
        settingsChanged |= percent("Camera follows cursor", s.cameraShift, 0, 1, "How far the picture moves towards your cursor. At 0 your wizard always stays in the middle.");
        settingsChanged |= percent("Camera shake", s.cameraShake, 0, 1, "How much big hits shake the picture. 0 turns it off.");
        settingsChanged |= percent("Flash intensity", s.flash, 0, 1, "How bright short flashes are, for example from lightning. Lower it if they bother your eyes.");
        heading("For testing");
        if (check("Simulate a bad connection", s.simulateLag, "For the next game you join: messages arrive late, unevenly or not at all.")) settingsChanged = true;
        if (s.simulateLag) {
            row("Extra ping");
            ImGui::SliderInt("##lat", &s.simLatency, 0, 500, "%d ms");
            row("Jitter");
            ImGui::SliderInt("##jit", &s.simJitter, 0, 100, "%d ms");
            settingsChanged |= percent("Packet loss", s.simLoss, 0, 0.3f, "How many messages get lost.");
        }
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
        if (master || effects) play("fireHit", Sound::FireHit); // so that one hears what was set
        if (interface) play("element", Sound::AddLife);
    } else {
        note("Click a control, then press the new key or mouse button. Esc cancels.");
        auto key = [&](Action a, const char* label, float width, const char* what) {
            const size_t i = size_t(a);
            const char* other = nullptr;
            for (int k = 0; k < kActionCount; ++k)
                if (k != int(a) && s.keys[size_t(k)] == s.keys[i] && s.keys[i].code) other = actionName(Action(k));
            ImGui::PushID(int(a));
            if (other) ImGui::PushStyleColor(ImGuiCol_Text, vec(look::bad));
            const std::string l = rebinding == int(a) ? "Press a key..." : bindingName(s.keys[i]) + (other && width < 0 ? std::format("  (also: {})", other) : "");
            if (ImGui::Button((l + "###key").c_str(), {width, 0})) rebinding = int(a), play("click", Sound::Click);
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
        line(Action::SelfCast, "A burst all around you that never hurts you. Life heals only you, Shield protects, Water puts out flames and Fire dries.");
        line(Action::Magick, "Casts a magick you took along, once its elements are queued.");
        line(Action::Clear, "Throws away the elements that are not cast yet.");
        heading("Other");
        line(Action::Move, "Your wizard walks towards the cursor as long as you hold it.");
        line(Action::Scoreboard, "Shows everybody's kills and deaths while you hold it.");
        line(Action::Ping, "Shows your team the place at the cursor. Hold it to choose: danger, help me, attack or defend.");
        line(Action::Emote, "Hold it to choose something to say to everyone: hello, thanks, sorry and so on.");
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    if (gfx && m_settingsTab == 0) settingsChanged = true; // the team colours: nothing to load again
    else if (gfx) {
        s.gfx.fine = s.preset() != Settings::Low;
        graphicsChanged = settingsChanged = true;
    }
    // What the option does, always at the same place
    ImGui::BeginChild("help", {0, px(54)}, 0, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
    ImGui::PushFont(m_body, px(look::small));
    note(help ? help : "Point at an option to see what it does.", help ? look::bright : look::quiet);
    ImGui::PopFont();
    ImGui::EndChild();
    if (footBack()) back();
    ImGui::SameLine(ImGui::GetContentRegionMax().x - px(240));
    if (calmButton("Restore defaults", {240, 58})) { // only what is on this page
        if (m_settingsTab == 0) s.uiScale = standard.uiScale, s.teamColours = standard.teamColours, s.showKeys = standard.showKeys, s.showPings = standard.showPings, s.showEmotes = standard.showEmotes, s.learned = 0, s.cameraShift = standard.cameraShift, s.cameraShake = standard.cameraShake, s.flash = standard.flash, s.simulateLag = standard.simulateLag, s.simLatency = standard.simLatency, s.simJitter = standard.simJitter, s.simLoss = standard.simLoss;
        if (m_settingsTab == 1) s.gfx = standard.gfx, s.fpsLimit = standard.fpsLimit, graphicsChanged = true; // the window stays as it is
        if (m_settingsTab == 2) {
            s.masterVolume = standard.masterVolume, s.musicVolume = standard.musicVolume, s.effectsVolume = standard.effectsVolume, s.uiVolume = standard.uiVolume;
            m_audio.setVolumes(s.masterVolume, s.effectsVolume, s.uiVolume, s.musicVolume);
        }
        if (m_settingsTab == 3) s.keys = standard.keys, rebinding = -1;
        settingsChanged = true;
    }
    endPanel();
}

} // namespace wz
