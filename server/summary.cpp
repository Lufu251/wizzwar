#include "summary.hpp"
#include "matchlog.hpp"
#include <cctype>
#include <cstdio>
#include <ctime>
#include <format>

namespace wz {

static std::string spellText(const json& s) {
    const std::string way = s.at("cast").get<std::string>(), group = s.at("group").get<std::string>();
    std::string t;
    for (const json& e : s.value("elements", json::array())) {
        std::string n = e.get<std::string>();
        if (!n.empty()) n[0] = char(std::toupper(static_cast<unsigned char>(n[0])));
        t += (t.empty() ? "" : " ") + n;
    }
    return way == "magick" ? group : t + (way == "forward" ? "" : way == "around" ? ", around" : ", on oneself");
}

// The files hold UTC. Days are counted as in the names of the files: in the time of this computer
static std::string localTime(const std::string& utc) {
    std::tm t{};
    int used = 0;
    if (std::sscanf(utc.c_str(), "%4d-%2d-%2dT%2d:%2d:%2dZ%n", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, &used) != 6 || used != int(utc.size())) throw std::runtime_error("\"started\" is not a time");
    t.tm_year -= 1900, t.tm_mon -= 1;
#ifdef _WIN32
    const std::time_t at = _mkgmtime(&t);
#else
    const std::time_t at = timegm(&t);
#endif
    if (at == std::time_t(-1)) throw std::runtime_error("\"started\" is not a time");
    return timeText(at, "%Y-%m-%dT%H:%M:%S", false);
}

void Summary::add(const json& m) {
    if (!m.is_object() || m.value("format", 0) != 1) throw std::runtime_error("this is not the file of a match, or it comes from a newer version");
    // Read all of it before anything is counted, so that a damaged file changes nothing
    const std::string map = m.at("map").get<std::string>(), mode = m.at("mode").get<std::string>(), balance = m.at("balance").get<std::string>(), started = localTime(m.at("started").get<std::string>());
    const bool early = m.at("early").get<bool>();
    if ((!m_opt.map.empty() && m_opt.map != map) || (!m_opt.mode.empty() && m_opt.mode != mode) || (!m_opt.balance.empty() && m_opt.balance != balance) || (!m_opt.since.empty() && started < m_opt.since)) {
        ++m_other;
        return;
    }
    if (early && !m_opt.early) {
        ++m_early;
        return;
    }
    if (m.value("bots", 0) > 0 && !m_opt.bots) { // they play differently from people
        ++m_bots;
        return;
    }
    std::vector<std::pair<std::string, Line>> lines;
    for (const json& s : m.at("spells")) {
        auto n = [&](const char* key) { return s.at(key).get<double>(); };
        lines.push_back({m_opt.groups ? s.at("group").get<std::string>() : spellText(s), {n("casts"), n("hits"), n("damage"), n("kills"), n("friendKills"), n("selfKills"), n("reflectedKills")}});
    }
    double deaths = 0, selfKills = 0, friendKills = 0, seconds = m.at("seconds").get<double>();
    for (const json& p : m.at("players")) {
        deaths += p.at("deaths").get<double>();
        selfKills += p.at("selfKills").get<double>();
        friendKills += p.at("friendKills").get<double>();
    }
    const json& winner = m.at("result").at("winner");
    Place now;
    now.matches = 1;
    now.seconds = seconds;
    if (winner == "blue") now.blue = 1;
    else if (winner == "red") now.red = 1;
    else if (winner.is_null() && !early) now.draw = 1; // a match that was cut off has no result
    for (const json& p : m.value("points", json::array())) {
        now.contested += p.at("contested").get<double>();
        now.held[0] += p.at("held").at("blue").get<double>();
        now.held[1] += p.at("held").at("red").get<double>();
    }

    for (auto& [name, l] : lines) {
        Line& t = m_spells[name];
        t.casts += l.casts, t.hits += l.hits, t.damage += l.damage, t.kills += l.kills, t.friendKills += l.friendKills, t.selfKills += l.selfKills, t.reflectedKills += l.reflectedKills;
    }
    Place& t = m_places[{map, mode}];
    t.matches += 1, t.seconds += now.seconds, t.blue += now.blue, t.red += now.red, t.draw += now.draw, t.contested += now.contested, t.held[0] += now.held[0], t.held[1] += now.held[1];
    m_deaths += deaths;
    m_selfKills += selfKills;
    m_friendKills += friendKills;
    m_seconds += seconds;
    ++m_matches;
    ++m_balances[balance];
    if (m_first.empty() || started < m_first) m_first = started;
    m_last = std::max(m_last, started);
}

void Summary::print(std::ostream& out) const {
    auto percent = [](double part, double all) { return all > 0 ? std::format("{:.1f} %", 100 * part / all) : std::string("-"); };
    out << std::format("{} match{}", m_matches, m_matches == 1 ? "" : "es");
    if (m_matches) out << std::format(", {} of fighting, {} to {}", m_seconds < 7200 ? std::format("{:.0f} minutes", m_seconds / 60) : std::format("{:.1f} hours", m_seconds / 3600), m_first.substr(0, 10), m_last.substr(0, 10));
    out << "\n";
    if (m_early) out << std::format("{} more ended early and {} left out (--early counts them too)\n", m_early, m_early == 1 ? "is" : "are");
    if (m_bots) out << std::format("{} more had bots in them and {} left out (--bots counts them too)\n", m_bots, m_bots == 1 ? "is" : "are");
    if (m_other) out << std::format("{} more do not fit the options\n", m_other);
    if (!m_matches) return;
    if (m_matches < 20) out << "NOTE: these are few matches. Small differences below can be pure chance.\n";
    if (m_balances.size() > 1) {
        out << "NOTE: the balance files changed between these matches. Look at one version with --balance:\n";
        for (auto& [id, n] : m_balances) out << std::format("  {}  {} match{}\n", id, n, n == 1 ? "" : "es");
    }

    std::vector<std::pair<std::string, Line>> v(m_spells.begin(), m_spells.end());
    auto unused = [&](const char* name) { if (!m_spells.contains(name)) v.push_back({name, {}}); }; // also those that nobody uses. Of the single mixes only the magicks, there are too many others
    if (m_opt.groups)
        for (const char* g : kSpellGroups) unused(g);
    for (int i = 0; i < kMagickCount; ++i) unused(magickName(Magick(i)));
    double casts = 0, kills = 0;
    for (auto& [name, l] : v) casts += l.casts, kills += l.kills;
    auto table = [&](const std::string& title, auto&& before, size_t count) {
        std::sort(v.begin(), v.end(), [&](auto& a, auto& b) { return before(a.second, b.second) || (!before(b.second, a.second) && a.first < b.first); });
        out << std::format("\n{}\n  {:<34}{:>7}{:>9}{:>11}{:>13}{:>7}{:>9}{:>12}{:>12}\n", title, "", "casts", "share", "hits/cast", "damage/cast", "kills", "share", "self-kills", "team kills");
        for (size_t i = 0; i < std::min(count, v.size()); ++i) {
            const Line& l = v[i].second;
            auto each = [&](double x) { return l.casts > 0 ? std::format("{:.2f}", x / l.casts) : std::string("-"); };
            out << std::format("  {:<34}{:>7.0f}{:>9}{:>11}{:>13}{:>7.0f}{:>9}{:>12.0f}{:>12.0f}\n", v[i].first, l.casts, percent(l.casts, casts), each(l.hits), each(l.damage), l.kills, percent(l.kills, kills), l.selfKills, l.friendKills);
        }
    };
    const size_t top = size_t(std::max(1, m_opt.top));
    if (m_opt.groups) table("Kinds of spells, most used first", [](auto& a, auto& b) { return a.casts > b.casts; }, v.size());
    else {
        table("Most used spells", [](auto& a, auto& b) { return a.casts > b.casts; }, top);
        table("Least used spells (mixes that nobody cast are not listed, magicks always are)", [](auto& a, auto& b) { return a.casts < b.casts; }, top);
    }
    const size_t deadly = size_t(std::count_if(v.begin(), v.end(), [](auto& s) { return s.second.kills > 0; }));
    if (deadly) table("Highest share of all kills", [](auto& a, auto& b) { return a.kills > b.kills; }, std::min(top, deadly));
    else out << "\nNobody was defeated by an enemy's spell.\n";

    out << std::format("\nSelf-kills: {:.0f} of {:.0f} deaths ({}). Team kills: {:.0f} ({})\n", m_selfKills, m_deaths, percent(m_selfKills, m_deaths), m_friendKills, percent(m_friendKills, m_deaths));

    out << std::format("\nResults per map and side\n  {:<24}{:<10}{:>8}{:>10}{:>8}{:>8}{:>10}{:>12}{:>12}{:>11}\n", "", "mode", "matches", "blue won", "red won", "draw", "minutes", "blue held", "red held", "contested");
    for (auto& [key, p] : m_places) {
        const bool sides = key.second != "lws" && key.second != "night", points = key.second == "capture";
        auto cell = [](bool show, auto x) { return show ? std::format("{}", x) : std::string("-"); };
        const double all = p.held[0] + p.held[1];
        out << std::format("  {:<24}{:<10}{:>8}{:>10}{:>8}{:>8}{:>10.1f}{:>12}{:>12}{:>11}\n", key.first, key.second, p.matches, cell(sides, p.blue), cell(sides, p.red), cell(true, p.draw), p.seconds / 60 / p.matches,
                           points ? percent(p.held[0], all) : "-", points ? percent(p.held[1], all) : "-", points ? std::format("{:.0f} s", p.contested / p.matches) : "-");
    }
}

} // namespace wz
