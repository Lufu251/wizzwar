// Whom the camera follows while our own wizard is out of the round, or while we only watch. No rendering, so the tests can run it.
#pragma once
#include "net/session.hpp"

namespace wz {

class Spectator {
public:
    static constexpr float kPause = 1.2f; // seconds that it stays where somebody fell

    // next, previous: whether these buttons are down. Holding one counts once.
    void update(const WorldView& v, u8 me, Mode mode, bool next, bool previous, float dt);
    void reset() { *this = {}; }
    bool on() const { return m_on; }
    u8 watching() const { return m_id; }      // kNoActor: still at the place where we fell
    vec2 place() const { return m_place; }    // while on

private:
    bool m_on = false, m_next = false, m_previous = false;
    u8 m_id = kNoActor;
    vec2 m_place{0};
    float m_since = 0; // the fall of whoever we were looking at
};

} // namespace wz
