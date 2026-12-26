#include "brain.hpp"
#include "world.hpp"

namespace wz {

static float approach(float v, float dt) { return std::max(0.f, v - dt); }

float Brain::random(float from, float to) {
    m_rng ^= m_rng << 13, m_rng ^= m_rng >> 17, m_rng ^= m_rng << 5;
    return from + (to - from) * float(m_rng >> 8) / float(1 << 24);
}

static u8 nearestPlayer(const World& w, vec2 pos) {
    u8 best = kNoActor;
    float nearest = 1000;
    for (u8 i = 0; i < kMaxPlayers; ++i)
        if (const Actor& p = w.actors[i]; p.used && p.core.alive && glm::length(p.core.pos - pos) < nearest) nearest = glm::length(p.core.pos - pos), best = i;
    return best;
}

InputCmd Brain::think(const World& w, u8 self, const Habits& h) {
    const Actor& a = w.actors[self];
    InputCmd in;
    in.aim = a.core.pos;
    in.viewTick = w.tick;
    if (m_mode != h.mode) {
        m_mode = h.mode;
        m_casting = false;
        m_walk = 0;
        const float turn = float(self - kMaxPlayers);
        m_pause = m_mode == DummyMode::Fight ? 3 + 2 * turn : 0.8f + 0.7f * turn; // not all at once
    }
    if (h.mode == DummyMode::Stand) return in;
    if (h.mode == DummyMode::Walk || h.mode == DummyMode::Barrier) {
        m_path.wait = approach(m_path.wait, kDt);
        if (h.mode == DummyMode::Walk) walkUpAndDown(w, self, in);
        else raiseBarrier(w, self, in);
        return in;
    }

    const u8 target = nearestPlayer(w, a.core.pos);
    if (a.core.freeze > 0) { // forgets what it was up to
        if (m_casting) in.buttons = BtnClear;
        m_casting = false;
        m_pause = std::max(m_pause, 0.8f);
        return in;
    }
    if (target == kNoActor) {
        if (m_casting) in.buttons = BtnClear;
        m_casting = false;
        return in;
    }
    if (cast(w, self, target, in)) return in;
    m_pause = approach(m_pause, kDt);
    if (h.mode == DummyMode::Cast) {
        in.aim = w.actors[target].core.pos;
        if (m_pause <= 0 && !begin(w, self, target, h.spell)) m_pause = 0.25f; // looks again in a moment
    } else {
        if (m_pause <= 0) {
            const float far = glm::length(w.actors[target].core.pos - a.core.pos);
            const DummySpell close = random(0, 1) < 0.6f ? DummySpell::Spray : DummySpell::Rock, distant = random(0, 1) < 0.6f ? DummySpell::Rock : DummySpell::Beam;
            // One at a time: whoever sees that another one is about to cast waits
            const bool busy = std::any_of(w.actors.begin() + kMaxPlayers, w.actors.end(), [&](const Actor& o) { return &o != &a && o.used && o.core.alive && (o.core.queue.n > 0 || o.core.cast != CastState::None); });
            if (busy || !begin(w, self, target, far < 6 ? close : distant)) m_pause = 0.4f;
        }
        if (!m_casting) stroll(w, self, target, in);
    }
    if (m_casting) cast(w, self, target, in); // at once, so that the others see it
    return in;
}

// ---------------------------------------------------------------- casting

Brain::Plan Brain::plan(const World& w, DummySpell s) const {
    Plan p;
    auto spell = [&](Element e, float hold, float reach) { p.spell.add(e), p.hold = hold, p.reach = reach; };
    switch (s) {
    case DummySpell::Beam: spell(Element::Arcane, m_mode == DummyMode::Fight ? 0.9f : 1.6f, w.gd.beam.range - 2); break;
    case DummySpell::Rock: spell(Element::Earth, m_mode == DummyMode::Fight ? 0.3f : 0.55f, 14); break;
    case DummySpell::Spray: spell(Element::Fire, m_mode == DummyMode::Fight ? 0.6f : 0.9f, 0); p.reach = w.gd.sprayRange(p.spell) - 1; break;
    default: spell(Element::Lightning, 0, w.gd.lightning.range - 0.5f); break;
    }
    return p;
}

bool Brain::begin(const World& w, u8 self, u8 target, DummySpell what) {
    const vec2 from = w.actors[self].core.pos, to = w.actors[target].core.pos;
    const float far = glm::length(to - from);
    if (what == DummySpell::Mixed) { // any that gets there
        what = DummySpell(int(random(0, float(DummySpell::Mixed))));
        if (plan(w, what).reach < far) what = random(0, 1) < 0.5f ? DummySpell::Beam : DummySpell::Rock;
    }
    const Plan p = plan(w, what);
    if (far > p.reach || far < 0.1f || !pathClear(from, to, w.arena, w.solidWalls())) return false;
    for (const Actor& o : w.actors) { // not through the others
        if (!o.dummy || !o.core.alive || &o == &w.actors[self]) continue;
        const vec2 d = (to - from) / far, x = o.core.pos - from;
        const float along = glm::dot(x, d);
        if (along > 0 && along < far && std::abs(d.x * x.y - d.y * x.x) < 1.2f) return false;
    }
    m_plan = p;
    m_casting = true;
    m_pressed = 0;
    m_time = 0;
    return true;
}

bool Brain::cast(const World& w, u8 self, u8 target, InputCmd& in) {
    if (!m_casting) return false;
    // Where the target was a moment ago: whoever keeps moving is hard to hit
    const Actor& t = w.actors[target];
    constexpr u32 kLate = 18;
    in.aim = t.deadTime <= 0 && w.tick > kLate ? t.history[(w.tick - kLate) % t.history.size()] : t.core.pos;
    if (glm::length(in.aim - w.actors[self].core.pos) < 0.3f) in.aim = t.core.pos;
    if (m_pressed < m_plan.spell.n && m_time >= 0.25f * float(m_pressed)) {
        if (m_pressed == 0) in.buttons |= BtnClear; // nothing may be left of the last one
        in.presses[in.pressCount++] = m_plan.spell.e[size_t(m_pressed++)];
    }
    m_time += kDt;
    if (m_time < kWarning) return true;
    if (m_time <= kWarning + m_plan.hold + kDt) {
        in.buttons |= BtnCast;
        return true;
    }
    m_casting = false; // the button is up now
    m_walk = 0;
    m_pause = m_mode == DummyMode::Fight ? random(6, 9) : random(2.2f, 3.2f);
    return true;
}

// ---------------------------------------------------------------- walking

// Around the target, not too close, with a rest after every stretch
void Brain::stroll(const World& w, u8 self, u8 target, InputCmd& in) {
    const vec2 pos = w.actors[self].core.pos, them = w.actors[target].core.pos;
    in.aim = them;
    m_walk -= kDt;
    if (m_walk <= -0.7f) { // on to the next place
        const std::vector<Obb> walls = w.solidWalls();
        const float r = w.gd.wizard.radius + 0.15f;
        for (int i = 0; i < 12; ++i) {
            vec2 to = i < 8 ? them + dirFromAngle(random(0, 2 * kPi)) * random(4.5f, 8) : pos + dirFromAngle(random(0, 2 * kPi)) * random(2, 4); // the last ones: anywhere, out of a corner
            if (const float far = glm::length(to - pos); far > 6) to = pos + (to - pos) * (6 / far); // in several stretches
            const float len = glm::length(to - pos);
            bool free = len > 1.5f;
            for (float d = 0.3f; free && d < len + 0.3f; d += 0.3f) {
                const vec2 p = pos + (to - pos) / len * std::min(d, len);
                free = !w.arena.blocked(p, r) && glm::length(p - them) > 3 && std::none_of(walls.begin(), walls.end(), [&](const Obb& b) { return distanceTo(b, p) < r; });
            }
            if (!free) continue;
            m_goal = to;
            m_walk = len / w.gd.wizard.moveSpeed + 0.5f;
            break;
        }
        if (m_walk <= 0) m_walk = -0.4f; // no room at all: look again in a moment
    }
    if (m_walk <= 0) return;
    if (glm::length(m_goal - pos) < 0.3f) m_walk = 0;
    else in.aim = m_goal, in.buttons = BtnMove;
}

void Brain::walkUpAndDown(const World& w, u8 self, InputCmd& in) {
    const Actor& a = w.actors[self];
    if (!m_path.found && m_path.wait <= 0) {
        findPath(w, self);
        m_path.wait = 0.5f; // no room at all: look again in a moment
    }
    if (!m_path.found) return;
    if (glm::length(m_path.to - a.core.pos) < 0.3f) std::swap(m_path.from, m_path.to);
    in.aim = m_path.to;
    in.buttons = BtnMove;
    bool moved = glm::length(a.core.pos - a.history[(w.tick - 1) % a.history.size()]) > 0.01f;
    m_path.stuck = moved || a.core.freeze > 0 ? approach(m_path.stuck, 2 * kDt) : m_path.stuck + kDt;
    if (m_path.stuck > 0.4f) m_path.stuck = 0, m_path.found = false;
}

// The longest straight stretch through this place that is free of everything a wizard cannot walk through
void Brain::findPath(const World& w, u8 self) {
    constexpr float kStep = 0.25f, kLongest = 5, kShortest = 1.5f;
    const vec2 pos = w.actors[self].core.pos, heading = m_path.to - m_path.from;
    const std::vector<Obb> walls = w.solidWalls();
    const float radius = w.gd.wizard.radius;
    auto free = [&](vec2 dir) {
        float d = 0;
        for (; d < kLongest; d += kStep) {
            vec2 p = pos + dir * (d + kStep);
            // Someone who touches a wall has to get away from it first, everywhere else a little distance is kept
            float r = radius + (d < 0.5f ? -0.05f : 0.15f);
            if (w.arena.blocked(p, r) || std::any_of(walls.begin(), walls.end(), [&](const Obb& b) { return distanceTo(b, p) < r; })) break;
            if (std::any_of(w.actors.begin(), w.actors.end(), [&](const Actor& o) { return &o != &w.actors[self] && o.used && o.core.alive && glm::length(o.core.pos - p) < radius + r; })) break;
        }
        return d;
    };
    float longest = kShortest;
    m_path.found = false;
    for (int i = 0; i < 8; ++i) {
        vec2 dir = dirFromAngle(kPi * float(i) / 8);
        float there = free(dir), back = free(-dir);
        if (there + back <= longest + 0.01f) continue;
        longest = there + back;
        m_path.found = true;
        m_path.from = pos - dir * back;
        m_path.to = pos + dir * there;
    }
    if (m_path.found && glm::dot(m_path.to - pos, heading) > 0) std::swap(m_path.from, m_path.to); // that way was blocked
}

void Brain::raiseBarrier(const World& w, u8 self, InputCmd& in) {
    const u8 target = nearestPlayer(w, w.actors[self].core.pos);
    if (target == kNoActor) return;
    in.aim = w.actors[target].core.pos;
    if (m_path.wait > 0 || w.actors[self].core.freeze > 0) return;
    m_path.wait = 5 + 0.3f * float(self - kMaxPlayers); // not all at once
    in.buttons = BtnClear | BtnCast;
    in.presses[in.pressCount++] = Element::Shield;
}

} // namespace wz
