// A simple player made of dice, not the bot that plays in the game (see shared/src/bot.hpp): walks to a place, turns to an enemy and fires one spell after the other.
// Used for measurements and long test runs. The same seed always gives the same inputs.
#pragma once
#include "core.hpp"
#include "elements.hpp"
#include <random>

namespace wz {

class DiceBot {
public:
    explicit DiceBot(u32 seed) : m_rng(seed) {}

    // Call once per tick. goal: where to stay around, enemy: whom to fire at
    InputCmd next(vec2 self, vec2 goal, vec2 enemy) {
        using enum Element;
        struct Plan { std::array<Element, 3> keys; u8 button; int hold; };
        static constexpr Plan plans[] = {
            {{Fire, Fire, Fire}, BtnCast, 100},       {{Water, Water, None}, BtnCast, 60},      {{Cold, Cold, None}, BtnCast, 60},          {{Earth, Earth, Earth}, BtnCast, 80},
            {{Water, Cold, None}, BtnCast, 60},       {{Lightning, Lightning, None}, BtnCast, 4}, {{Arcane, Arcane, None}, BtnCast, 110},   {{Arcane, Fire, None}, BtnCast, 110},
            {{Shield, Earth, None}, BtnCast, 4},      {{Shield, None, None}, BtnCast, 4},       {{Shield, Arcane, Fire}, BtnCast, 4},       {{Shield, Lightning, None}, BtnCast, 4},
            {{Fire, Fire, None}, BtnSelf, 4},         {{Lightning, Arcane, None}, BtnSelf, 4},  {{Shield, Earth, None}, BtnSelf, 4},        {{Life, Life, None}, BtnSelf, 20},
            {{Fire, Fire, Earth}, BtnMagick, 4},      {{Cold, Cold, Arcane}, BtnMagick, 4},     {{Lightning, Arcane, Fire}, BtnMagick, 4},  {{Lightning, Lightning, Arcane}, BtnMagick, 4},
            {{Arcane, Arcane, Lightning}, BtnMagick, 4}, {{Lightning, Lightning, Lightning}, BtnMagick, 4}, {{Cold, Cold, Earth}, BtnMagick, 4}, {{Water, Water, Arcane}, BtnMagick, 4},
            {{Arcane, Arcane, Arcane}, BtnMagick, 4}, {{Earth, Earth, Arcane}, BtnMagick, 4},   {{Life, Life, Shield}, BtnMagick, 4},       {{Arcane, Arcane, Shield}, BtnMagick, 4},
        };
        constexpr int kKeys = 24, kWalk = 40; // ticks for typing the elements and for walking before that
        const Plan& p = plans[m_plan];
        InputCmd in;
        in.aim = enemy;
        if (m_t < kWalk) {
            in.aim = goal + m_offset;
            if (glm::length(in.aim - self) > 0.5f) in.buttons = BtnMove;
        }
        if (m_t % 8 == 0 && m_t < kKeys && p.keys[size_t(m_t / 8)] != None) in.presses[in.pressCount++] = p.keys[size_t(m_t / 8)];
        if (m_t >= kWalk && m_t < kWalk + p.hold) in.buttons = p.button;
        if (++m_t >= kWalk + p.hold + 12) {
            m_t = 0;
            m_plan = m_rng() % std::size(plans); // not a distribution of the library: those differ between compilers
            m_offset = dirFromAngle(float(m_rng() % 628) * 0.01f) * (2 + float(m_rng() % 60) * 0.1f);
        }
        return in;
    }

private:
    std::mt19937 m_rng;
    size_t m_plan = 0;
    int m_t = 0;
    vec2 m_offset{0};
};

} // namespace wz
