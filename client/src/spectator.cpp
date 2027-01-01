#include "spectator.hpp"
#include <algorithm>
#include <iterator>

namespace wz {

void Spectator::update(const WorldView& v, u8 me, Mode mode, bool next, bool previous, float dt) {
    const bool forward = next && !m_next, back = previous && !m_previous;
    m_next = next;
    m_previous = previous;
    std::vector<const ActorState*> others; // by number, like in every snapshot
    const ActorState *self = nullptr, *seen = nullptr;
    for (const ActorState& a : v.actors) {
        if (a.id == me) self = &a;
        else if ((a.status & StAlive) && a.id < kMaxPlayers) others.push_back(&a); // friends, not the dead
    }
    const bool was = m_on, only = isWatcher(me), stays = mode == Mode::LastWizardStanding || isNight(mode); // stays: whoever falls is gone for a while
    m_on = only ? !v.actors.empty() : stays && (v.phase == Phase::Playing || v.phase == Phase::RoundEnd) && self && !(self->status & StAlive);
    if (!m_on) {
        m_id = kNoActor;
        return;
    }
    if (!was) m_place = self ? self->pos : vec2(0), m_since = only ? kPause : 0;

    auto look = [&](const ActorState* a) { m_id = a->id, m_since = 0; };
    if (!others.empty() && (forward || back)) {
        auto after = std::find_if(others.begin(), others.end(), [&](const ActorState* a) { return m_id != kNoActor && a->id > m_id; });
        auto from = std::find_if(others.begin(), others.end(), [&](const ActorState* a) { return m_id != kNoActor && a->id >= m_id; });
        if (forward) look(after == others.end() ? others.front() : *after);
        else look(from == others.begin() || from == others.end() ? others.back() : *std::prev(from));
    }
    for (const ActorState* a : others)
        if (a->id == m_id) seen = a;
    if (seen) {
        m_place = seen->pos;
        m_since = 0;
    } else if ((m_since += dt) >= kPause && !others.empty() && (stays || std::none_of(v.actors.begin(), v.actors.end(), [&](const ActorState& a) { return a.id == m_id; }))) {
        look(*std::min_element(others.begin(), others.end(), [&](auto* a, auto* b) { return glm::length(a->pos - m_place) < glm::length(b->pos - m_place); }));
        for (const ActorState* a : others)
            if (a->id == m_id) m_place = a->pos;
    }
}

} // namespace wz
