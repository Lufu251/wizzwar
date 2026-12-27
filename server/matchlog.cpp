#include "matchlog.hpp"
#include "log.hpp"
#include <algorithm>
#include <cmath>

namespace wz {

static double rounded(float v) { return std::round(double(v) * 10) / 10; }
static const char* teamName(int t) { return t ? "red" : "blue"; }
static std::string timeText(std::time_t t, const char* format, bool utc) {
    std::tm tm{};
#ifdef _WIN32
    utc ? gmtime_s(&tm, &t) : localtime_s(&tm, &t);
#else
    utc ? gmtime_r(&t, &tm) : localtime_r(&t, &tm);
#endif
    char buf[40];
    std::strftime(buf, sizeof buf, format, &tm);
    return buf;
}
static const char* modeId(Mode m) { return m == Mode::TeamDeathmatch ? "tdm" : m == Mode::LastWizardStanding ? "lws" : m == Mode::Capture ? "capture" : m == Mode::LongNight ? "night" : "sandbox"; }

json toJson(const MatchReport& r) {
    const MatchStats& s = r.stats;
    const bool teams = isTeamMode(r.mode), early = r.shutdown || s.end == MatchEnd::PlayersLeft || s.end == MatchEnd::None;
    json j;
    j["format"] = 1;
    j["game"] = WZ_VERSION;
    j["balance"] = std::format("{:016x}", r.balanceSum); // changes with every edit of the balance files
    j["started"] = timeText(r.started, "%Y-%m-%dT%H:%M:%SZ", true);
    j["mode"] = modeId(r.mode);
    j["map"] = r.map;
    j["mapVersion"] = std::format("{:016x}", r.mapSum);
    j["modifiers"] = json::array(); // there are none yet
    const auto bots = std::count_if(s.players.begin(), s.players.end(), [](const PlayerRecord& p) { return p.bot != BotLevel::None; });
    j["bots"] = bots; // wizzwar_stats leaves such matches out unless it is told otherwise
    j["seconds"] = rounded(s.seconds);
    j["end"] = r.shutdown ? "shutdown" : s.end == MatchEnd::Score ? "score" : s.end == MatchEnd::Time ? "time" : "players left";
    j["early"] = early;
    json players = json::array();
    int winner = 0; // number of the player
    for (size_t i = 0; i < s.players.size(); ++i) {
        const PlayerRecord& p = s.players[i];
        if (!teams && p.slot == r.winner) winner = int(i) + 1; // the last one on this place
        json o = {{"number", i + 1}, {"seconds", rounded(p.seconds)}, {"casts", p.casts}, {"hits", p.hits}, {"friendHits", p.friendHits}, {"damage", rounded(p.damage)}, {"friendDamage", rounded(p.friendDamage)},
                  {"kills", p.kills}, {"friendKills", p.friendKills}, {"selfKills", p.selfKills}, {"deaths", p.deaths}, {"longestLife", rounded(p.longestLife)}};
        if (teams) o["team"] = teamName(p.team);
        if (p.bot != BotLevel::None) o["bot"] = p.bot == BotLevel::Easy ? "easy" : p.bot == BotLevel::Normal ? "normal" : "hard";
        players.push_back(o);
    }
    j["players"] = players;
    json& result = j["result"];
    if (isNight(r.mode)) { // wizards or the dead. "rounds" is the wave they reached
        result["winner"] = r.winner == kNoActor || r.shutdown ? json(nullptr) : json(r.winner == 0 ? "wizards" : "dead");
    } else if (r.winner == kNoActor || r.shutdown || (!teams && !winner)) result["winner"] = nullptr;
    else if (teams) result["winner"] = teamName(r.winner);
    else result["winner"] = winner;
    if (teams) result["score"] = {{"blue", r.teamScore[0]}, {"red", r.teamScore[1]}};
    else result["rounds"] = r.rounds;
    json spells = json::array();
    for (const auto& [key, v] : s.spells) {
        json o = {{"cast", wayName(key.way)}, {"group", spellGroup(key)}, {"casts", v.casts}, {"hits", v.hits}, {"friendHits", v.friendHits}, {"selfHits", v.selfHits},
                  {"damage", rounded(v.damage)}, {"friendDamage", rounded(v.friendDamage)}, {"selfDamage", rounded(v.selfDamage)},
                  {"kills", v.kills}, {"friendKills", v.friendKills}, {"selfKills", v.selfKills}, {"reflectedKills", v.reflectedKills}};
        for (Element e : key.elements)
            if (e != Element::None) o["elements"].push_back(elementName(e));
        spells.push_back(o);
    }
    j["spells"] = spells;
    if (r.mode == Mode::Capture)
        for (size_t i = 0; i < s.points.size(); ++i) {
            const PointRecord& p = s.points[i];
            j["points"].push_back({{"name", std::string(1, char('A' + i))}, {"contested", rounded(p.contested)}, {"held", {{"blue", rounded(p.held[0])}, {"red", rounded(p.held[1])}}}, {"taken", {{"blue", p.taken[0]}, {"red", p.taken[1]}}}});
        }
    return j;
}

void MatchLog::add(MatchReport r) {
    std::lock_guard lock(m_mutex);
    if (m_waiting.size() >= 20) return logInfo("match log: the disk is too slow, one match is left out");
    m_waiting.push_back(std::move(r));
    if (!m_thread.joinable()) m_thread = std::thread([this] { work(); });
    m_wake.notify_one();
}
void MatchLog::finish() {
    std::unique_lock lock(m_mutex);
    m_idle.wait(lock, [&] { return m_waiting.empty() && !m_busy; });
}
MatchLog::~MatchLog() {
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
        m_wake.notify_one();
    }
    if (m_thread.joinable()) m_thread.join();
}

void MatchLog::work() {
    std::unique_lock lock(m_mutex);
    while (true) {
        m_wake.wait(lock, [&] { return m_stop || !m_waiting.empty(); });
        if (m_waiting.empty()) return;
        MatchReport r = std::move(m_waiting.front());
        m_waiting.pop_front();
        m_busy = true;
        lock.unlock();
        try {
            write(r);
        } catch (const std::exception& e) {
            logInfo("match log: {}. The match is not recorded", e.what());
        }
        lock.lock();
        m_busy = false;
        m_idle.notify_all();
    }
}

// First under another name, so that nobody ever reads half a file
void MatchLog::write(const MatchReport& r) {
    namespace fs = std::filesystem;
    fs::create_directories(m_folder);
    const std::string base = timeText(r.started, "%Y-%m-%d_%H-%M-%S", false) + "_" + r.map + "_" + modeId(r.mode);
    fs::path file = m_folder / (base + ".json");
    for (int i = 2; fs::exists(file); ++i) file = m_folder / std::format("{}_{}.json", base, i);
    fs::path half = file;
    half += ".part";
    std::ofstream f(half, std::ios::binary);
    f << toJson(r).dump(1, '\t') << "\n";
    f.close();
    std::error_code ec;
    if (f) fs::rename(half, file, ec);
    if (f && !ec) return;
    fs::remove(half, ec);
    throw std::runtime_error("cannot write " + file.string());
}

} // namespace wz
