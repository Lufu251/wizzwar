// What is on our wizard right now, and for how much longer. No rendering, so the tests can check it against the server.
#pragma once
#include "protocol.hpp"

namespace wz {

struct Effect {
    enum class Kind : u8 { Wet, Burning, Chilled, Frozen, Tired, Haste, Ward, Resist, Healing, Safe, Count }; // the first ones are bad for us
    Kind kind{};
    float left = 0, full = 1; // seconds
    u16 mask = 0;             // Resist: against which elements
};
constexpr int kEffects = int(Effect::Kind::Count);
constexpr bool helps(Effect::Kind k) { return k >= Effect::Kind::Haste; }
const char* effectName(Effect::Kind k);
const char* effectText(Effect::Kind k); // what it means and what to do about it. With {names} for keys
Element effectElement(Effect::Kind k);

class Effects {
public:
    // The newest state of the server. In a fixed order, so that nothing jumps around
    void update(const PlayerCore& core, const OwnTimes& times, u16 resistMask);
    void clear() { *this = {}; }
    const std::vector<Effect>& all() const { return m_all; }
    const Effect* find(Effect::Kind k) const;

private:
    std::vector<Effect> m_all;
    std::array<float, size_t(Effect::Kind::Count)> m_left{}, m_full{};
};

} // namespace wz
