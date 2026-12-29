// The Long Night: who comes in which wave, and when. It has no end: after the waves of the balance data they go on, and get worse.
#pragma once
#include "foes.hpp"

namespace wz {

struct NightWave { // the same in every night, so that groups can compare how far they got
    std::array<int, kFoeCount> foes{};
    int phases = 1;     // of the Lich
    int champions = 0;
    int atOnce = 1;     // how many are up at the same time
    FoePower power;     // of everyone in it
    int all() const { int n = 0; for (int f : foes) n += f; return n; }
};

class Night {
public:
    explicit Night(u32 seed) : m_seed(seed), m_rng(seed) {}
    void begin(World& w, Foes& foes, int wave, int wizards); // wave: from 1
    void step(World& w, Foes& foes);                   // once per tick while a wave is fought
    void end(World& w);                                // what a special wave has left behind goes
    int left(const World& w, const Foes& foes) const { return int(m_waiting.size() + foes.rising.size()) + Foes::up(w); }
    int phases() const { return m_phases; }
    Twist twist(const GameData& gd, int wave) const;   // which one is luck, when there is one is not
    static bool lichComes(const GameData& gd, int wave);
    static NightWave waveAt(const GameData& gd, int wave, int wizards, Twist twist = Twist::None);
    static float lichStrength(const GameData& gd, int wizards) { return 1 + gd.night.lichHealthMore * float(std::max(0, wizards - 1)); }

private:
    vec2 grave(const World& w, const Foes& foes);
    void layMines(World& w);
    void stars(World& w);
    void getUp(World& w, Foes& foes);
    struct Next { Foe kind; bool champion; };
    std::vector<Next> m_waiting; // the next one last
    float m_next = 0, m_between = 1, m_lich = 1, m_star = 0;
    int m_atOnce = 1, m_phases = 1, m_wizards = 1;
    FoePower m_power;
    Twist m_twist{};
    u32 m_seed;
    std::mt19937 m_rng;
};

} // namespace wz
