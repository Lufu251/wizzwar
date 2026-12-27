// Adds up the files of many matches, for the program wizzwar_stats.
#pragma once
#include "json_util.hpp"
#include "stats.hpp"
#include <map>
#include <ostream>
#include <set>

namespace wz {

struct SummaryOptions {
    std::string map = {}, mode = {}, balance = {}, since = {}; // empty = all. since: YYYY-MM-DD
    bool early = false;  // also matches that ended early
    bool bots = false;   // also matches with bots
    bool groups = false; // beams, rocks, ... instead of every single mix
    int top = 10;
};

class Summary {
public:
    explicit Summary(SummaryOptions o) : m_opt(std::move(o)) {}
    void add(const json& match); // throws if this is no match
    void print(std::ostream& out) const;
    int matches() const { return m_matches; }

private:
    struct Line { double casts = 0, hits = 0, damage = 0, kills = 0, friendKills = 0, selfKills = 0, reflectedKills = 0; };
    struct Place { int matches = 0, blue = 0, red = 0, draw = 0; double seconds = 0, contested = 0, held[2]{}; };
    SummaryOptions m_opt;
    int m_matches = 0, m_early = 0, m_bots = 0, m_other = 0;
    double m_seconds = 0, m_deaths = 0, m_selfKills = 0, m_friendKills = 0;
    std::string m_first, m_last;
    std::map<std::string, Line> m_spells;
    std::map<std::pair<std::string, std::string>, Place> m_places; // map, mode
    std::map<std::string, int> m_balances;
};

} // namespace wz
