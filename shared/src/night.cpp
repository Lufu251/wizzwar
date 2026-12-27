#include "night.hpp"
#include <algorithm>

namespace wz {

void Night::begin(const World& w, int wave, int wizards) {
    const auto& n = w.gd.night;
    const GameData::Wave& v = n.waves[size_t(std::clamp(wave, 1, int(n.waves.size())) - 1)];
    m_waiting.clear();
    for (int f = 1; f < kFoeCount; ++f)
        if (Foe(f) != Foe::Lich) m_waiting.insert(m_waiting.end(), size_t(v.foes[size_t(f)].with(wizards)), Foe(f));
    std::shuffle(m_waiting.begin(), m_waiting.end(), m_rng);
    m_waiting.insert(m_waiting.end(), size_t(v.foes[size_t(Foe::Lich)].with(wizards)), Foe::Lich); // comes first
    m_lich = lichStrength(w.gd, wizards);
    m_phases = v.phases;
    m_atOnce = std::min(n.atOnce.with(wizards), kMaxDummies);
    m_between = glm::mix(n.between.x, n.between.y, float(std::clamp(wizards, 1, kMaxPlayers) - 1) / float(kMaxPlayers - 1));
    m_next = 0.8f;
}

// A free one, not right next to a wizard
vec2 Night::grave(const World& w, const Foes& foes) {
    std::vector<vec2> good;
    vec2 best = w.arena.graves[0];
    float furthest = -1;
    for (vec2 g : w.arena.graves) {
        if (std::any_of(foes.rising.begin(), foes.rising.end(), [&](const Foes::Rising& r) { return glm::length(r.pos - g) < 1; })) continue;
        float d = 1000;
        for (u8 i = 0; i < kMaxPlayers; ++i)
            if (const Actor& a = w.actors[i]; a.used && a.core.alive) d = std::min(d, glm::length(a.core.pos - g));
        if (d > furthest) furthest = d, best = g;
        if (d > 7 && d < 26) good.push_back(g);
    }
    return good.empty() ? best : good[m_rng() % good.size()];
}

void Night::step(World& w, Foes& foes) {
    if ((m_next -= kDt) > 0 || m_waiting.empty()) return;
    if (foes.room(w) <= 0 || Foes::up(w) + int(foes.rising.size()) >= m_atOnce) return;
    const Foe f = m_waiting.back();
    m_waiting.pop_back();
    if (f == Foe::Lich) foes.rise(w, f, w.arena.altar, w.gd.night.rise * 1.6f, m_lich);
    else foes.rise(w, f, grave(w, foes), w.gd.night.rise);
    m_next = m_between;
}

} // namespace wz
