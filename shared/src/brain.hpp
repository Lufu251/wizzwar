// What decides for a wizard that nobody plays. It sees the world and answers with the same inputs a player sends, so every
// rule holds for it too, and the rules know nothing about it. So far only training dummies have one.
#pragma once
#include "core.hpp"

namespace wz {

class World;

struct Habits { DummyMode mode = DummyMode::Stand; DummySpell spell = DummySpell::Mixed; }; // spell: for DummyMode::Cast

class Brain {
public:
    static constexpr float kWarning = 1.0f; // seconds that the elements of a spell are to be seen above the head before it comes

    Brain() = default;
    explicit Brain(u32 seed) : m_rng(seed * 2654435761u + 1) {}
    InputCmd think(const World& w, u8 self, const Habits& h); // once per tick while the wizard is alive

private:
    struct Plan { ElementSet spell; float hold = 0, reach = 0; }; // hold: how long the button stays down

    void walkUpAndDown(const World& w, u8 self, InputCmd& in);
    void raiseBarrier(const World& w, u8 self, InputCmd& in);
    bool cast(const World& w, u8 self, u8 target, InputCmd& in); // the spell that has been started. False: there is none
    bool begin(const World& w, u8 self, u8 target, DummySpell what);
    void stroll(const World& w, u8 self, u8 target, InputCmd& in);
    void findPath(const World& w, u8 self);
    Plan plan(const World& w, DummySpell s) const;
    float random(float from, float to);

    struct { vec2 from{0}, to{0}; bool found = false; float stuck = 0, wait = 0.5f; } m_path; // the stretch they walk, seconds without getting on, pause. At first a moment to arrive
    DummyMode m_mode = DummyMode::Stand;
    Plan m_plan;
    bool m_casting = false;
    int m_pressed = 0;    // elements so far
    float m_time = 0;     // since the first one
    float m_pause = 0.8f; // until the next spell may begin
    vec2 m_goal{0};       // fighting: where to go
    float m_walk = 0;     // and for how long at most. Below 0: standing there
    u32 m_rng = 1;
};

} // namespace wz
