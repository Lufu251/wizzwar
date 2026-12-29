#include "night.hpp"
#include "ui.hpp"
#include <format>

// The Long Night: what comes next, how far it goes, and who got how far before
namespace wz {

using namespace look;

std::string Ui::wizardCount(int n) { return n == 1 ? "alone" : std::format("with {} wizards", n); }

// What is there for the first time or only now and then, and what helps against it. At most two: nobody reads more between two waves
std::vector<std::pair<std::string, std::string>> Ui::comesNext(int wave, Twist twist) const {
    std::vector<std::pair<std::string, std::string>> all;
    if (!m_session.gd || wave < 1) return all;
    const GameData& gd = *m_session.gd;
    switch (twist) {
    case Twist::Horde: all.emplace_back(twistName(twist), "Many, fast and weak. A spell cast around you reaches several at once"); break;
    case Twist::Minefield: all.emplace_back(twistName(twist), "Mines lie everywhere. They hurt the dead as well: set them off from afar"); break;
    case Twist::Stars: all.emplace_back(twistName(twist), "Stay out of the circles on the ground. The dead are not that careful"); break;
    case Twist::Mist: all.emplace_back(twistName(twist), "You see only a few steps far. Look for glowing eyes and staffs"); break;
    case Twist::Restless: all.emplace_back(twistName(twist), "They get up once more, unless they are burning or frozen when they fall"); break;
    default: break;
    }
    const NightWave now = Night::waveAt(gd, wave, 1);
    std::array<bool, kFoeCount> known{};
    bool champions = false;
    for (int w = 1; w < wave && wave <= int(gd.night.waves.size() + gd.night.endless.mixes.size()); ++w) {
        const NightWave before = Night::waveAt(gd, w, 1);
        for (size_t f = 0; f < known.size(); ++f) known[f] = known[f] || before.foes[f] > 0;
        champions = champions || before.champions > 0;
    }
    const bool early = wave <= int(gd.night.waves.size() + gd.night.endless.mixes.size()); // by then everything has been there
    for (int f = int(Foe::Lich); f > 0 && early; --f) {
        if (!now.foes[size_t(f)] || known[size_t(f)]) continue;
        switch (Foe(f)) {
        case Foe::Thrower: all.emplace_back("Throwers", "They throw rocks at where you are going: change your direction when they let go"); break;
        case Foe::Frostbinder: all.emplace_back("Frostbinders", "First water, then cold, and you are frozen. Fire keeps you dry and warm"); break;
        case Foe::Bulwark: all.emplace_back("Bulwarks", "Their shield throws beams back. Use rocks or lightning, or get behind them"); break;
        case Foe::Sapper: all.emplace_back("Sappers", "They lay mines and run. Walk around them, or set them off with a spell cast around you"); break;
        case Foe::Mender: all.emplace_back("Menders", "They heal the others with a green beam. Get them first, or put a wall in between"); break;
        case Foe::Rusher: all.emplace_back("Rushers", "They run at you and burst. Leave the ring in time, or stop them with a wall or ice"); break;
        case Foe::Lich: all.emplace_back("The Lich", "When it calls the dead, it stands still. Hit it then, and the spell breaks"); break;
        default: break;
        }
    }
    if (now.champions > 0 && !champions && early) all.emplace_back("Champions", "Large, and their own element does not harm them. Step back when they fall: they blow up");
    if (all.empty() && now.foes[size_t(Foe::Lich)] > 0) all.emplace_back("The Lich", now.phases > 2 ? "It is back, with everything it can do. Do not all stand next to it" : "It is back, and stronger");
    if (all.size() > 2) all.resize(2);
    return all;
}

void Ui::nightNews(const WorldView& v) {
    const ActorState* lich = nullptr;
    int alive = 0;
    for (const ActorState& a : v.actors) {
        if (a.foe == Foe::Lich && (a.status & StAlive)) lich = &a;
        alive += a.id < kMaxPlayers && (a.status & StAlive);
    }
    if (alive == 1 && m_lastAlive > 1) {
        const bool me = std::any_of(v.actors.begin(), v.actors.end(), [&](const ActorState& a) { return a.id == m_session.slot && (a.status & StAlive); });
        m_banner.tell({.text = me ? "You are the last one standing: stay alive!" : "Only one wizard is left", .colour = warn, .stays = 3, .weight = 3});
    }
    m_lastAlive = alive;
    if (v.foesLeft == 1 && m_lastLeft > 1 && !lich) m_banner.tell({.text = "One enemy left", .colour = bright, .stays = 2, .key = "left"});
    m_lastLeft = v.foesLeft;
    const int state = lich ? lich->state : 0, fresh = state & ~m_lastState;
    if (fresh & FoePhase3) m_banner.tell({.text = "The Lich opens a vortex: keep your distance", .colour = strange, .stays = 3, .weight = 4, .key = "lich"});
    else if (fresh & FoePhase2) m_banner.tell({.text = "The Lich calls a blizzard: leave the circle", .colour = strange, .stays = 3, .weight = 4, .key = "lich"});
    else if (fresh & FoeRaising) m_banner.tell({.text = "The Lich calls the dead: hit it now!", .colour = good, .stays = 2.5f, .weight = 3, .key = "lich"});
    else if (fresh & FoeBroken) m_banner.tell({.text = "The spell is broken!", .colour = gold, .stays = 2, .weight = 3, .key = "lich"});
    else if (fresh & FoeBursting) m_banner.tell({.text = "The Lich is about to burst: get away from it!", .colour = warn, .stays = 1.6f, .weight = 3, .key = "lich"});
    m_lastState = state;
}

// ---------------------------------------------------------------- how far it goes

const NightRecord* Ui::firstHere(int group) const {
    if (!m_session.records.on || group < 1 || group > kMaxPlayers) return nullptr;
    const auto& list = m_session.records.best[size_t(group - 1)];
    return list.empty() ? nullptr : &list.front();
}

// Every frame of a night. The own best counts at once, so that nothing is lost for somebody who leaves
void Ui::nightBest(const WorldView& v) {
    if (v.group < 1 || v.group > kMaxPlayers || v.round < 1 || v.phase == Phase::Countdown || v.phase == Phase::Lobby) return;
    NightBest& best = m_settings.nights[size_t(v.group - 1)];
    if (!m_nightFrom) { // the first moment of it for us
        m_nightFrom = v.phase == Phase::RoundEnd ? v.round + 1 : v.round;
        m_bestBefore = m_settings.nights;
        m_hereBefore.fill(0);
        for (int g = 1; g <= kMaxPlayers; ++g)
            if (const NightRecord* r = firstHere(g)) m_hereBefore[size_t(g - 1)] = r->wave;
    }
    const bool ours = (v.round - m_nightFrom + 1) * 2 >= v.round; // not for somebody who only comes to see the end
    if (ours && (v.round > best.wave || (v.round == best.wave && v.felled > best.felled))) {
        if (v.round != best.wave || (v.phase == Phase::MatchEnd && m_lastPhase != Phase::MatchEnd)) settingsChanged = true;
        best = {v.round, v.felled};
    }
    if (v.round == m_nightWave || v.phase != Phase::Playing || v.timer < 2.5f) return; // after the name of the wave
    m_nightWave = v.round;
    const int mine = m_bestBefore[size_t(v.group - 1)].wave, here = m_hereBefore[size_t(v.group - 1)];
    if (here > 0 && v.round == here + 1) m_banner.tell({.text = "Further than anybody here before!", .colour = gold, .stays = 3.5f, .weight = 4, .key = "record"});
    else if (ours && mine > 0 && v.round == mine + 1) m_banner.tell({.text = "Further than ever before!", .colour = gold, .stays = 3.5f, .weight = 4, .key = "record"});
    else return;
    m_audio.play(Sound::MultiKill, 0.7f);
}

// What there is to beat: first our own best, then that of the server
std::pair<std::string, bool> Ui::nightGoal(const WorldView& v) const {
    if (v.group < 1 || v.group > kMaxPlayers || !m_nightFrom) return {};
    const int mine = m_bestBefore[size_t(v.group - 1)].wave, here = m_hereBefore[size_t(v.group - 1)];
    if (mine >= v.round) return {std::format("Your best: {}", mine), false};
    if (here >= v.round) return {std::format("Record here: {}", here), false};
    return {mine || here ? "New record" : "", true};
}

bool Ui::nightRecord(const WorldView& v) const { // did this night go further than all before?
    if (!isNight(m_session.matchInfo.mode) || v.group < 1 || v.group > kMaxPlayers) return false;
    const NightBest &before = m_bestBefore[size_t(v.group - 1)], &now = m_settings.nights[size_t(v.group - 1)];
    return m_session.records.place == 0 || now.wave > before.wave || (now.wave == before.wave && now.felled > before.felled);
}

// The best nights of this server for one size of the group. mark: this line is new
void Ui::nightList(int group, int mark, int rows) {
    if (!m_session.records.on || group < 1 || group > kMaxPlayers) return;
    const auto& list = m_session.records.best[size_t(group - 1)];
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float w = ImGui::GetContentRegionAvail().x, h = px(46), size = px(small);
    if (list.empty()) note(std::format("Nobody has been here {} yet.", wizardCount(group)));
    for (int i = 0; i < std::min<int>(rows, int(list.size())); ++i) {
        const NightRecord& r = list[size_t(i)];
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const bool own = i == mark;
        plate(d, {o.x, o.y, o.x + w, o.y + h}, own ? raised : look::card, own ? gold : lineSoft, cornerSmall);
        text(d, m_title, px(strong), {o.x + px(24), o.y + px(11)}, i == 0 ? gold : quiet, std::to_string(i + 1), 0.5f, false);
        const std::string wave = std::format("Wave {}", r.wave);
        text(d, m_title, px(body), {o.x + w - px(12), o.y + px(3)}, own ? goldLit : white, wave, 1, false);
        text(d, m_body, px(14), {o.x + w - px(12), o.y + px(26)}, soft, std::format("{} defeated", r.felled), 1, false);
        std::string names;
        for (const std::string& n : r.names) names += (names.empty() ? "" : ", ") + n;
        const float room = w - px(48 + 24) - std::max(wide(m_title, px(body), wave), wide(m_body, px(14), std::format("{} defeated", r.felled)));
        text(d, m_body, size, {o.x + px(48), o.y + px(4)}, own ? white : bright, fit(m_body, size, names, room), 0, false);
        text(d, m_body, px(14), {o.x + px(48), o.y + px(26)}, soft, fit(m_body, px(14), (r.bots ? std::format("+ {} {}, ", r.bots, r.bots == 1 ? "bot" : "bots") : "") + r.date, room), 0, false);
        ImGui::Dummy({w, h});
    }
}

// Our own best nights, one small tile per size of the group. now: this one is chosen
void Ui::nightTiles(int now) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float full = ImGui::GetContentRegionAvail().x, between = px(8), w = (full - between * float(kMaxPlayers - 1)) / float(kMaxPlayers), h = px(66);
    for (int g = 1; g <= kMaxPlayers; ++g) {
        const float x = o.x + float(g - 1) * (w + between);
        const NightBest& b = m_settings.nights[size_t(g - 1)];
        plate(d, {x, o.y, x + w, o.y + h}, g == now ? raised : look::card, g == now ? gold : lineSoft, cornerSmall);
        text(d, m_body, px(14), {x + w / 2, o.y + px(6)}, g == now ? goldLit : soft, g == 1 ? "alone" : std::format("{} wizards", g), 0.5f, false);
        text(d, m_title, px(strong), {x + w / 2, o.y + px(28)}, b.wave ? white : quiet, b.wave ? std::format("Wave {}", b.wave) : "-", 0.5f, false);
    }
    ImGui::Dummy({full, h});
}

} // namespace wz
