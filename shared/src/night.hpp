// The Long Night: who comes in which wave, and when.
#pragma once
#include "foes.hpp"

namespace wz {

class Night {
public:
    explicit Night(u32 seed) : m_rng(seed) {}
    void begin(const World& w, int wave, int wizards); // wave: from 1
    void step(World& w, Foes& foes);                   // once per tick while a wave is fought
    int left(const World& w, const Foes& foes) const { return int(m_waiting.size() + foes.rising.size()) + Foes::up(w); }
    int phases() const { return m_phases; }
    static float lichStrength(const GameData& gd, int wizards) { return 1 + gd.night.lichHealthMore * float(std::max(0, wizards - 1)); }

private:
    vec2 grave(const World& w, const Foes& foes);
    std::vector<Foe> m_waiting; // the next one last
    float m_next = 0, m_between = 1, m_lich = 1;
    int m_atOnce = 1, m_phases = 1;
    std::mt19937 m_rng;
};

} // namespace wz
