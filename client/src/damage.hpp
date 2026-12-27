// Remembers what has hurt our wizard: for the arcs that point at the attacker, and for the story of a death. No rendering.
#pragma once
#include "protocol.hpp"
#include <functional>

namespace wz {

struct Blow {
    enum class Way : u8 { Spell, Burning, Circle };
    u8 by = kNoActor;
    Way way{};
    ElementSet elems;
    float amount = 0;
    vec2 from{0}; // direction it came from, {0, 0} = from nowhere in particular
    float age = 0;
};

class DamageLog {
public:
    static constexpr float kArcStays = 1.3f, kStory = 8; // seconds
    // Events of any wizard; only what happens to "me" counts. burning, outside: what is true for us at the moment
    void onEvent(const GameEvent& e, u8 me, bool burning, bool outside);
    void update(float dt);
    void clear() { *this = {}; }

    struct Arc { float angle; float amount; Element element; float age; };
    const std::vector<Arc>& arcs() const { return m_arcs; }
    std::vector<Blow> story(size_t most) const; // the last seconds, one entry per attacker and spell, the newest first

private:
    std::vector<Blow> m_blows;
    std::vector<Arc> m_arcs;
    float m_told = 0; // damage of the hits since the last number: the rest of the next one came from flames or the circle
};

// How we died, in words
struct DeathStory {
    std::string who;   // "Bot 4", empty if it was nobody
    std::string how;   // "defeated you with Fire mine"
    std::string tip;   // what to do about it next time. With {names} for keys
    bool own = false;  // nobody else had a part in it
};
DeathStory deathStory(const GameEvent& death, u8 me, const std::function<std::string(u8)>& name, bool frozen, bool wet);

} // namespace wz
