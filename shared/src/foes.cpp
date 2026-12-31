#include "foes.hpp"
#include <algorithm>

namespace wz {

using enum Element;

static constexpr float kPress = 0.12f;  // seconds between two elements
static constexpr float kLock = 0.32f;   // so long before a rock leaves, the aim stays where it is: time to step aside
static constexpr int kLate = 12;        // ticks: they aim at where somebody was

float FoeMind::random(float from, float to) {
    m_rng ^= m_rng << 13, m_rng ^= m_rng >> 17, m_rng ^= m_rng << 5;
    return from + (to - from) * float(m_rng >> 8) / float(1 << 24);
}

// The closest wizard, but not everyone picks the same one, and nobody changes their mind all the time
u8 FoeMind::pickTarget(const Scene& c) {
    u8 best = kNoActor;
    float least = 1e9f;
    for (u8 i = 0; i < kMaxPlayers; ++i) {
        const Actor& a = c.w.actors[i];
        if (!a.used || a.left || !a.core.alive) continue;
        float d = glm::length(a.core.pos - c.pos) + 5 * float((u32(i) * 2654435761u ^ u32(c.self) * 40503u) >> 7 & 255) / 255;
        if (i == m_target) d -= 3;
        if (a.protect > 0) d += 8;
        if (d < least) least = d, best = i;
    }
    return best;
}

vec2 FoeMind::seen(const Scene& c, int ticks) const {
    const Actor& t = c.w.actors[m_target];
    return c.w.tick > u32(ticks) ? t.history[(c.w.tick - u32(ticks)) % t.history.size()] : t.core.pos;
}

bool FoeMind::clear(const Scene& c, vec2 from, vec2 to) const { return pathClear(from, to, c.w.arena, c.me.foe == Foe::Frostbinder ? m_shields : m_walls); }

// The average of the last third of a second: whoever runs straight on is led by a full rock, whoever zigzags hardly at all
vec2 FoeMind::moving(const Scene& c) const {
    static constexpr int kPart = 3, kParts = 6;
    if (c.w.actors[m_target].core.freeze > 0 || c.w.tick <= u32(kLate + kPart * kParts)) return vec2(0);
    const vec2 now = seen(c, kLate);
    vec2 last = now;
    int n = 0;
    for (; n < kParts; ++n) {
        const vec2 p = seen(c, kLate + kPart * (n + 1));
        if (glm::length(last - p) > 0.75f) break; // a teleport is no walking
        last = p;
    }
    return n < 3 ? vec2(0) : (now - last) / (float(n * kPart) * kDt);
}

vec2 FoeMind::aimAt(const Scene& c) const {
    if (m_act.mate != kNoActor) return c.w.actors[m_act.mate].core.pos;
    if (m_act.place) return *m_act.place;
    const vec2 now = seen(c, kLate), vel = moving(c) * std::min(0.97f, c.kind.lead + c.me.power.lead);
    const float late = float(kLate) * kDt;
    float ahead = m_act.button == BtnMagick ? 0.5f : c.me.foe == Foe::Sapper ? 0.8f : c.me.foe == Foe::Frostbinder ? 0.15f : 0.f; // mines: where they are about to walk
    if (m_act.flight > 0)
        for (int i = 0; i < 2; ++i) ahead = glm::length(now + vel * (ahead + late) - c.pos) / m_act.flight + kLock;
    const vec2 way = vel * (ahead + late);
    const int steps = int(std::ceil(glm::length(way) / 0.4f));
    vec2 at = now;
    for (int i = 1; i <= steps; ++i) { // nobody walks through a wall or over an edge
        const vec2 next = now + way * (float(i) / float(steps));
        if (c.w.arena.blocked(next, 0.35f) || !pathClear(at, next, c.w.arena, m_walls)) break;
        at = next;
    }
    c.w.arena.clampInside(at, 0.5f);
    return glm::length(at - c.pos) < 0.3f ? now : at;
}

void FoeMind::begin(std::initializer_list<Element> keys, u8 button, float hold, float warning) {
    m_act = {};
    for (Element e : keys) m_act.keys[size_t(m_act.n++)] = e, pushElement(m_act.spell, e);
    m_act.button = button, m_act.hold = hold, m_act.warning = warning;
    m_stage = Stage::Show;
    m_pressed = 0;
    m_time = 0;
}

void FoeMind::beginMagick(const Scene& c, Magick m, float warning) {
    const ElementSet& s = c.w.gd.magickElements[size_t(m)];
    begin({}, BtnMagick, 0, warning);
    for (int i = 0; i < s.n; ++i) m_act.keys[size_t(m_act.n++)] = s.e[size_t(i)];
    m_act.spell = s;
    m_act.free = true;
}

void FoeMind::drop(InputCmd& in, float pause) {
    in.buttons |= BtnClear;
    m_stage = Stage::Idle;
    m_pause = pause;
}

// Another Frostbinder that is close enough to help with the same wizard
bool FoeMind::partner(const Scene& c) const {
    for (u8 i = kMaxPlayers; i < kMaxActors; ++i)
        if (const Actor& o = c.w.actors[i]; i != c.self && o.used && o.core.alive && o.foe == Foe::Frostbinder && glm::length(o.core.pos - c.w.actors[m_target].core.pos) < c.w.gd.spray.fireWaterRange + 2) return true;
    return false;
}

// ---------------------------------------------------------------- what each of them does

void FoeMind::decide(const Scene& c) {
    const GameData& gd = c.w.gd;
    const Actor& t = c.w.actors[m_target];
    const float far = glm::length(t.core.pos - c.pos), warning = c.kind.warning;
    const bool open = clear(c, c.pos, t.core.pos);
    switch (c.me.foe) {
    case Foe::Thrower: // far away, with full weight. Somebody close only gets a weak one
        if (far > (c.w.sight > 0 ? c.w.sight + 1 : 16.f)) break; // in the mist nobody is hit by somebody they cannot see
        if (!open && (m_blind < 1.5f || !c.w.arena.lineOfSight(c.pos, t.core.pos))) break; // a wall of stone is in the way? It will not stand for ever
        begin({Earth}, BtnCast, far > 5 ? gd.rock.chargeTime : 0.25f, warning);
        m_act.flight = glm::mix(gd.rock.speedMin, gd.rock.speedMax, std::min(1.f, m_act.hold / gd.rock.chargeTime));
        m_act.free = !open;
        return;
    case Foe::Frostbinder: { // one makes wet, the next one freezes. Alone it takes twice as long
        bool wet = t.wet > 1;
        for (u8 i = kMaxPlayers; i < kMaxActors && !wet; ++i) {
            const Actor& o = c.w.actors[i];
            if (i == c.self || !o.used || !o.core.alive || o.foe != Foe::Frostbinder) continue;
            wet = (o.core.queue.has(Water) || o.core.spell.has(Water)) && glm::length(o.core.pos - t.core.pos) < gd.spray.fireWaterRange;
        }
        if (!open || far > (wet ? gd.spray.range : gd.spray.fireWaterRange) - 0.7f) break;
        begin({wet ? Cold : Water}, BtnCast, wet ? gd.frozen.buildUp + 0.3f : 0.7f, warning); // long enough to freeze whoever stays in it
        return;
    }
    case Foe::Bulwark:
        if (m_barrier <= 0 && std::none_of(c.w.structures.begin(), c.w.structures.end(), [&](const Structure& s) { return s.owner == c.self && s.kind == StructureKind::Barrier; })) {
            begin({Shield}, BtnCast, 0.04f, 0.5f);
            m_act.free = true;
            m_barrier = 6;
            return;
        }
        if (far > gd.area.radius - 0.4f || !open) break;
        begin({Earth}, BtnSelf, 0, warning);
        m_act.burst = true;
        return;
    case Foe::Sapper:
        if (m_flee > 0 || far > 8.5f || far < 2 || !open) break;
        if (random(0, 1) < 0.6f) begin({Shield, Arcane}, BtnCast, 0.04f, warning);
        else begin({Shield, Arcane, random(0, 1) < 0.5f ? Fire : Cold}, BtnCast, 0.04f, warning);
        return;
    case Foe::Mender: { // the one who has lost most. Whoever steps into the beam is healed instead
        u8 worst = kNoActor;
        float least = 0.92f;
        for (u8 i = kMaxPlayers; i < kMaxActors; ++i) {
            const Actor& o = c.w.actors[i];
            if (i == c.self || !o.used || !o.core.alive || glm::length(o.core.pos - c.pos) > gd.beam.range - 2 || !clear(c, c.pos, o.core.pos)) continue;
            if (const float share = o.health / c.w.maxHealth(i); share < least) least = share, worst = i;
        }
        if (worst != kNoActor) {
            begin({Life, Life}, BtnCast, 1.6f, warning);
            m_act.mate = worst;
            m_act.free = true;
            return;
        }
        const bool help = std::any_of(c.w.actors.begin() + kMaxPlayers, c.w.actors.end(), [](const Actor& o) { return o.used && o.core.alive && o.foe != Foe::Mender; });
        if (!open || far > 13 || (help && far > 6)) break; // without anybody to heal they have to fight
        begin({Arcane}, BtnCast, 0.8f, warning + 0.3f);
        return;
    }
    case Foe::Rusher: // runs at somebody and bursts. Far away it hurries first
        if (far < gd.area.radius * 0.62f && open) {
            begin({Fire, Earth}, BtnSelf, 0, warning);
            m_act.burst = true;
            return;
        }
        if (far < 4.5f || far > 18 || c.me.core.haste > 0 || c.me.core.magickCd[size_t(Magick::Haste)] > 0) break;
        beginMagick(c, Magick::Haste, 0.85f);
        return;
    case Foe::Lich: return decideLich(c);
    default: break;
    }
    m_pause = 0.2f; // looks again in a moment
}

// It looks at what the wizards are doing, weighs its answers and takes the best one, with some luck. Never the same one three times in a row
void FoeMind::decideLich(const Scene& c) {
    const GameData& gd = c.w.gd;
    const float warning = c.kind.warning, most = c.w.maxHealth(c.self), hurt = (m_worst - c.me.health) / most;
    auto ready = [&](Magick m) { return c.me.core.magickCd[size_t(m)] <= 0; };
    auto at = [&](u8 id) { const Actor& a = c.w.actors[id]; return c.w.tick > u32(kLate) ? a.history[(c.w.tick - u32(kLate)) % a.history.size()] : a.core.pos; };

    int close = 0, together = 1; // wizards next to it, and the largest group further off
    float nearest = 1e9f;
    vec2 group{0};
    u8 beamed = kNoActor, frozen = kNoActor, wet = kNoActor, weak = kNoActor;
    for (u8 i = 0; i < kMaxPlayers; ++i) {
        if (!wizard(c, i)) continue;
        const Actor& a = c.w.actors[i];
        const vec2 p = at(i);
        const float d = glm::length(p - c.pos);
        const bool open = clear(c, c.pos, p);
        nearest = std::min(nearest, d);
        close += d < gd.area.radius + 0.4f;
        if (a.core.cast == CastState::Beam && open && d < gd.beam.range && std::abs(wrapAngle(angleOf(c.pos - p) - a.core.facing)) < 0.2f) beamed = i;
        if (open && a.core.freeze > 0.5f) frozen = i;
        if (open && d < gd.lightning.range && a.wet > 1) wet = i;
        if (open && d < gd.lightning.range && a.health < 0.3f * gd.wizard.health) weak = i;
        int n = 0;
        vec2 sum{0};
        for (u8 k = 0; k < kMaxPlayers; ++k)
            if (wizard(c, k) && glm::length(at(k) - p) < 3.6f) ++n, sum += at(k);
        if (n > together && d > 4) together = n, group = sum / float(n);
    }
    const vec2 them = at(m_target);
    const float far = glm::length(them - c.pos);
    const bool open = clear(c, c.pos, them), behindStone = !open && c.w.arena.lineOfSight(c.pos, them);
    const bool stoneNear = std::any_of(m_walls.begin(), m_walls.end(), [&](const Obb& w) { return distanceTo(w, c.pos) < gd.earthquake.radius - 1; });
    const bool grouped = together > 1;

    if (close == 0 && m_raisePause <= 0 && c.news.room > 0 && c.news.others <= 1 + c.news.wizards) return raise(c);

    Answer best = Answer::None;
    float top = 0;
    auto weigh = [&](Answer a, float value) {
        if (value <= 0 || (a == m_last1 && a == m_last2)) return;
        if (value *= random(0.7f, 1); value > top) top = value, best = a;
    };
    const float more = 0.4f * float(together - 1);
    if (m_burstPause <= 0 && close > 0) weigh(Answer::Burst, close > 1 ? 3.2f + 0.4f * float(close) : hurt > 0.05f ? 2.4f : 1.7f);
    if (ready(Magick::Teleport)) {
        if (close > 0) weigh(Answer::Leave, m_last1 == Answer::Burst ? 3.f : hurt > 0.10f ? 2.6f : 1.6f);
        else if (hurt > 0.10f) weigh(Answer::Leave, 1.8f);
        if (far > 11 || !open) weigh(Answer::Close, far > 11 ? 2.f : 1.6f); // nobody shoots at it from a safe distance, or hides for long
    }
    if (beamed != kNoActor && m_barrierPause <= 0) weigh(Answer::Barrier, 3.6f);
    if (behindStone && stoneNear && ready(Magick::Earthquake)) weigh(Answer::Quake, 2.2f);
    if (m_phase >= 2) {
        if (ready(Magick::MeteorStorm) && far < gd.meteor.range) weigh(Answer::Meteors, (grouped ? 2.f + more : 1.2f) + (behindStone ? 1.f : 0.f));
        if (ready(Magick::Blizzard) && far < gd.blizzard.range) weigh(Answer::Blizzard, (grouped ? 2.f + more : 1.6f) + (behindStone ? 0.6f : 0.f));
    }
    if (m_phase >= 3 && ready(Magick::Vortex) && far < gd.vortex.range && far > 4) weigh(Answer::Vortex, 1.9f + more);
    if (frozen != kNoActor) weigh(Answer::Rock, 2.6f); // rocks crack the ice
    else if (open && far < 15) weigh(Answer::Rock, 0.8f);
    if (wet != kNoActor || weak != kNoActor || (open && far < gd.lightning.range)) weigh(Answer::Bolt, wet != kNoActor ? 2.5f : weak != kNoActor ? 1.9f : 1.3f);
    if (best == Answer::None) {
        m_pause = 0.2f;
        return;
    }
    m_last2 = std::exchange(m_last1, best);
    const std::optional<vec2> middle = grouped ? std::optional(group) : std::nullopt;
    switch (best) {
    case Answer::Burst: // a different one each time, whatever is ready
        if (m_phase >= 2 && ready(Magick::FrostNova) && random(0, 1) < 0.7f) beginMagick(c, Magick::FrostNova, gd.night.burstWarning);
        else if (ready(Magick::Earthquake) && (stoneNear || random(0, 1) < 0.4f)) beginMagick(c, Magick::Earthquake, gd.night.burstWarning);
        else begin({Fire, Fire, Earth}, BtnSelf, 0, gd.night.burstWarning);
        m_act.burst = true;
        m_burstPause = gd.night.burstPause;
        return;
    case Answer::Quake:
        beginMagick(c, Magick::Earthquake, gd.night.burstWarning);
        m_act.burst = true;
        return;
    case Answer::Leave:
        m_worst = c.me.health;
        beginMagick(c, Magick::Teleport, 0.55f);
        m_act.place = away(c, gd.teleportRange);
        return;
    case Answer::Close: { // a place from where it sees them
        beginMagick(c, Magick::Teleport, 0.55f);
        vec2 to = them + (far > 0.1f ? (c.pos - them) / far : vec2(1, 0)) * 7.f;
        for (int i = 0; i < 12; ++i) {
            const vec2 p = them + dirFromAngle(random(0, 2 * kPi)) * random(5.5f, 8);
            if (glm::length(p - c.pos) < gd.teleportRange && !c.w.arena.blocked(p, 0.8f) && clear(c, p, them)) {
                to = p;
                break;
            }
        }
        m_act.place = to;
        return;
    }
    case Answer::Meteors:
        beginMagick(c, Magick::MeteorStorm, warning);
        m_act.place = middle;
        return;
    case Answer::Blizzard:
        beginMagick(c, Magick::Blizzard, warning);
        m_act.place = middle;
        return;
    case Answer::Vortex: return beginMagick(c, Magick::Vortex, warning);
    case Answer::Barrier: // the beam goes back to where it came from
        begin({Shield}, BtnCast, 0.04f, 0.4f);
        m_act.place = at(beamed);
        m_act.free = true;
        m_barrierPause = gd.night.barrierPause;
        return;
    case Answer::Rock:
        if (frozen != kNoActor) m_target = frozen, m_targetTime = 2.5f;
        begin({Earth, Earth}, BtnCast, gd.rock.chargeTime * 0.7f, warning * 0.8f);
        m_act.flight = glm::mix(gd.rock.speedMin, gd.rock.speedMax, 0.7f);
        return;
    default:
        if (wet != kNoActor || weak != kNoActor) m_target = wet != kNoActor ? wet : weak, m_targetTime = 2;
        if (m_phase >= 3) return begin({Lightning, Lightning, Lightning}, BtnCast, 0.04f, warning);
        return begin({Lightning, Lightning}, BtnCast, 0.04f, warning);
    }
}

void FoeMind::sidestep(const Scene& c) {
    if (m_sidestep > 0 || m_stage == Stage::Hold || (m_stage == Stage::Show && (m_act.burst || m_time > m_act.warning - 0.5f))) return;
    for (u8 i = 0; i < kMaxPlayers; ++i) {
        const Actor& a = c.w.actors[i];
        if (!wizard(c, i) || a.core.cast != CastState::Charging || a.core.castTime < 0.4f) continue;
        const vec2 d = c.pos - a.core.pos;
        const float far = glm::length(d);
        if (far < 3 || far > 18 || std::abs(wrapAngle(angleOf(d) - a.core.facing)) > 0.2f || !clear(c, a.core.pos, c.pos)) continue;
        m_sidestep = 2.4f;
        if (random(0, 1) > 0.7f) return; // not every time
        const float side = random(0, 1) < 0.5f ? 1.f : -1.f;
        for (float s : {side, -side})
            if (const vec2 p = c.pos + vec2(-d.y, d.x) / far * (3.f * s); c.nav.straight(c.pos, p, m_danger, m_walls)) {
                m_way = {p};
                m_goal = p;
                m_goalTime = 0.6f;
                return;
            }
        return;
    }
}

void FoeMind::raise(const Scene& c) {
    m_stage = Stage::Raise;
    m_time = 0;
    m_before = c.me.health;
}

// ---------------------------------------------------------------- doing it

void FoeMind::act(const Scene& c, InputCmd& in) {
    const PlayerCore& me = c.me.core;
    const GameData& gd = c.w.gd;
    if (m_stage == Stage::Idle) {
        if ((m_pause -= kDt) > 0 || me.cooldown > 0.05f || me.cast != CastState::None) return;
        decide(c);
        if (m_stage == Stage::Idle) return;
    }
    m_time += kDt;
    if (m_act.mate != kNoActor && m_stage != Stage::Raise)
        if (const Actor& o = c.w.actors[m_act.mate]; !o.used || !o.core.alive) return drop(in, 0.4f);
    if (m_stage == Stage::Raise) {
        in.aim = c.pos + dirFromAngle(me.facing);
        in.buttons = 0;
        if (m_before - c.me.health > gd.night.raiseBreak * c.w.maxHealth(c.self)) {
            m_broken = 1.6f;
            m_raisePause = gd.night.raisePause * 0.7f;
            drop(in, m_broken);
        } else if (m_time >= gd.night.raiseTime) {
            m_called = gd.night.raise.with(c.news.wizards);
            m_raisePause = gd.night.raisePause * (m_phase > 2 ? 0.75f : 1.f);
            drop(in, 0.4f);
        }
        return;
    }
    if (m_stage == Stage::Show) {
        if (m_pressed < m_act.n) {
            if (m_time < kPress * float(m_pressed)) return;
            if (m_pressed == 0) in.buttons |= BtnClear;
            in.presses[in.pressCount++] = m_act.keys[size_t(m_pressed++)];
            return;
        }
        // Later in the night it goes faster, but never so fast that nobody can read it
        const float warning = std::max(m_act.warning * c.me.power.warning, std::min(m_act.warning, 0.5f + kPress * float(m_act.n - 1)));
        if (m_time < warning - 0.3f) return;
        const vec2 at = aimAt(c);
        in.aim = at; // stands and looks at it for the last moment
        in.buttons = u8(in.buttons & ~BtnMove);
        if (m_time < warning) return;
        const bool aimed = m_act.button != BtnCast || std::abs(wrapAngle(angleOf(at - c.pos) - me.facing)) < 0.2f;
        const bool open = m_act.free || m_act.spell.has(Shield) || m_act.button == BtnSelf || clear(c, c.pos, seen(c, 0));
        if (!sameElements(me.queue, m_act.spell) || m_time > warning + 1.2f) return drop(in, 0.5f);
        if (!aimed || !open || me.cooldown > 0.02f) return;
        in.buttons |= m_act.button;
        shown = m_time;
        m_time = 0;
        m_aim = at;
        m_stage = Stage::Hold;
        return;
    }
    // Hold
    if (m_act.flight <= 0 || m_time < m_act.hold - kLock) m_aim = aimAt(c);
    in.aim = m_aim;
    in.buttons = u8(in.buttons & ~BtnMove);
    if (m_act.button == BtnCast && m_time < m_act.hold && (m_time < 0.1f || me.cast != CastState::None)) {
        in.buttons |= BtnCast;
        return;
    }
    m_stage = Stage::Idle;
    m_pause = random(c.kind.pauseMin, c.kind.pauseMax) * (m_phase > 2 ? 0.7f : 1.f) * c.me.power.pause;
    if (c.me.foe == Foe::Thrower && m_act.hold < c.w.gd.rock.chargeTime) m_pause += 1.6f;             // hurried by somebody close
    if (c.me.foe == Foe::Frostbinder && m_act.spell.has(Water) && !partner(c)) m_pause += 2.2f; // has to do both alone: time to get dry
    if (c.me.foe == Foe::Bulwark && m_act.spell.has(Shield)) m_pause = 0.4f;
    if (c.me.foe == Foe::Rusher && m_act.button == BtnMagick) m_pause = 0.1f;
    if (c.me.foe == Foe::Sapper) m_flee = c.news.others > 0 ? 3.6f : 1.8f, m_goalTime = 0; // the last one gets bolder
}

// ---------------------------------------------------------------- walking

vec2 FoeMind::away(const Scene& c, float most) const {
    vec2 best = c.pos;
    float furthest = -1;
    for (int ring = 0; ring < 2; ++ring)
        for (int i = 0; i < 16; ++i) {
            const vec2 p = c.pos + dirFromAngle(2 * kPi * float(i) / 16) * (most - 0.2f - 2.5f * float(ring));
            if (c.w.arena.blocked(p, 0.8f)) continue;
            float d = 1e9f;
            for (u8 k = 0; k < kMaxPlayers; ++k)
                if (const Actor& a = c.w.actors[k]; a.used && a.core.alive && !a.left) d = std::min(d, glm::length(a.core.pos - p));
            d = std::min(d, 9.f) - 0.15f * glm::length(p); // stays in the middle of things
            if (d > furthest) furthest = d, best = p;
        }
    return best;
}

vec2 FoeMind::place(const Scene& c) {
    const Actor& t = c.w.actors[m_target];
    const vec2 them = t.core.pos;
    const float far = glm::length(them - c.pos);
    float want = 7;
    vec2 around = them;
    switch (c.me.foe) {
    case Foe::Thrower: want = 10; break;
    case Foe::Frostbinder: want = 4.8f; break;
    case Foe::Bulwark: return them;
    case Foe::Sapper:
        want = m_flee > 0 ? 13.f : 5.5f;
        if (m_flee <= 0) around = them + t.core.vel * 0.7f; // where they are going
        break;
    case Foe::Mender: { // behind the others, and away from anybody who comes for it
        if (far < 6.5f) return away(c, 6);
        vec2 middle{0};
        int n = 0;
        for (u8 k = kMaxPlayers; k < kMaxActors; ++k)
            if (const Actor& o = c.w.actors[k]; k != c.self && o.used && o.core.alive && o.foe != Foe::Mender) middle += o.core.pos, ++n;
        if (n > 0) {
            middle /= float(n);
            const vec2 d = middle - them;
            const float len = glm::length(d);
            vec2 p = them + (len > 0.1f ? d / len : vec2(1, 0)) * glm::clamp(len + 3.5f, 9.f, 14.f);
            c.w.arena.clampInside(p, 1);
            if (!c.w.arena.blocked(p, 0.8f)) return p;
        }
        want = n > 0 ? 11.f : 8.f;
        break;
    }
    case Foe::Rusher:
        if (m_stage != Stage::Idle || m_pause < 0.5f || c.me.core.haste > 0) return them;
        want = 6; // steps back after a burst
        break;
    case Foe::Lich: want = 7.5f; break;
    default: break;
    }
    if (far > want + 4 || (m_blind > 4 && m_flee <= 0)) return them; // along the way
    vec2 best = c.pos;
    float most = -1e9f;
    const float now = angleOf(c.pos - around);
    for (int i = 0; i < 12; ++i) {
        vec2 p = i == 0 ? c.pos : around + dirFromAngle(now + random(-1.3f, 1.3f)) * random(want - 1.5f, want + 1.5f);
        if (const vec2 d = p - c.pos; glm::length(d) > 6) p = c.pos + d * (6 / glm::length(d));
        if (c.w.arena.blocked(p, 0.7f)) continue;
        float v = random(0, 1.5f) - std::abs(glm::length(p - them) - want);
        if (m_flee <= 0 && clear(c, p, them)) v += 5;
        if (!c.nav.straight(c.pos, p, m_danger, m_walls)) v -= 2;
        for (u8 k = 0; k < kMaxActors; ++k) {
            const Actor& o = c.w.actors[k];
            if (k == c.self || k == m_target || !o.used || !o.core.alive) continue;
            if (glm::length(o.core.pos - p) < (o.dummy ? 2.2f : 4.f)) v -= o.dummy ? 2.f : 3.f;
        }
        if (v > most) most = v, best = p;
    }
    return best;
}

void FoeMind::walk(const Scene& c, InputCmd& in) {
    m_goalTime -= kDt;
    if (m_goalTime <= 0) {
        m_goalTime = random(0.5f, 0.9f);
        m_goal = place(c);
        if (glm::length(m_goal - c.pos) < 9 && c.nav.straight(c.pos, m_goal, m_danger, m_walls)) m_way = {m_goal};
        else m_way = c.nav.path(c.pos, m_goal, m_danger, m_walls);
    }
    // Close enough, but not with a corner in between: there they would stand for ever, with nobody able to hit anybody
    const vec2 them = c.w.actors[m_target].core.pos;
    auto there = [&](float close) { return glm::length(them - c.pos) < close && clear(c, c.pos, them); };
    if (c.me.foe == Foe::Bulwark && there(2.2f)) return;
    if (c.me.foe == Foe::Rusher && ((m_act.burst && m_stage == Stage::Show) || there(1.7f))) return;
    if (c.me.foe == Foe::Lich && m_act.burst && m_stage == Stage::Show) return; // stands still, so that everyone can see how far it reaches
    while (!m_way.empty() && glm::length(m_way.front() - c.pos) < 0.45f) m_way.erase(m_way.begin());
    if (m_way.empty()) return;
    in.aim = m_way.front();
    in.buttons |= BtnMove;
    m_stuck = glm::length(c.pos - m_last) > 0.5f ? 0.f : m_stuck + kDt;
    if (m_stuck == 0) m_last = c.pos;
    if (m_stuck < 1.2f) return;
    m_stuck = 0; // somewhere else for a moment
    m_goalTime = 0.7f;
    for (int i = 0; i < 8; ++i)
        if (const vec2 p = c.pos + dirFromAngle(random(0, 2 * kPi)) * random(1.5f, 3.5f); c.nav.straight(c.pos, p, {}, m_walls)) {
            m_way = {p};
            break;
        }
}

InputCmd FoeMind::think(const World& w, const NavGrid& nav, u8 self, const FoeNews& news) {
    InputCmd in;
    const Actor& me = w.actors[self];
    in.viewTick = w.tick;
    in.aim = me.core.pos + dirFromAngle(me.core.facing);
    if (!me.core.alive) return in;
    const Scene c{w, nav, news, self, me, me.core.pos, w.gd.foe(me.foe)};
    m_flee = std::max(0.f, m_flee - kDt);
    m_barrier = std::max(0.f, m_barrier - kDt);
    m_raisePause = std::max(0.f, m_raisePause - kDt);
    m_broken = std::max(0.f, m_broken - kDt);
    m_barrierPause = std::max(0.f, m_barrierPause - kDt);
    m_burstPause = std::max(0.f, m_burstPause - kDt);
    m_sidestep = std::max(0.f, m_sidestep - kDt);
    if (me.foe == Foe::Lich) {
        m_worst = std::max(me.health, m_worst - 0.03f * w.maxHealth(self) * kDt); // what it has lost lately. It gets over it slowly
        const float share = me.health / w.maxHealth(self);
        const int phase = std::max(m_phase, std::min(news.phases, share < 1.f / 3 ? 3 : share < 2.f / 3 ? 2 : 1));
        if (phase > m_phase) {
            m_phase = phase;
            m_newPhase = true;
            m_called += w.gd.night.raise.with(news.wizards);
            m_raisePause = w.gd.night.raisePause;
            drop(in, 0.6f);
            return in;
        }
    }
    if (!news.fighting) {
        if (m_stage != Stage::Idle) drop(in, 0.5f);
        return in;
    }
    if (me.core.freeze > 0) { // forgets what it was up to
        if (m_stage != Stage::Idle) drop(in, 0.6f);
        return in;
    }
    if ((m_targetTime -= kDt) <= 0 || m_target == kNoActor || !w.actors[m_target].core.alive || !w.actors[m_target].used) m_target = pickTarget(c), m_targetTime = random(0.5f, 1);
    if (m_target == kNoActor) {
        if (m_stage != Stage::Idle) drop(in, 0.5f);
        return in;
    }
    if (w.tick % 6 == self % 6) {
        m_walls = w.solidWalls();
        m_shields.clear();
        for (const Structure& s : w.structures)
            if (s.stopsBeams()) m_shields.push_back(s.box);
        m_danger.clear();
        for (const Structure& s : w.structures) // what their own side has laid. Those of the wizards they walk into
            if (s.owner >= kMaxPlayers && (s.kind == StructureKind::Mine || s.kind == StructureKind::Field || s.kind == StructureKind::Bomb)) m_danger.push_back({s.box.pos, s.kind == StructureKind::Mine ? w.gd.mineType(s.spell).triggerRadius + 0.5f : s.box.half.x + 0.3f, 12});
        for (const Storm& s : w.storms)
            if (s.owner >= kMaxPlayers) m_danger.push_back({s.pos, 4.5f, 5});
    }
    m_blind = clear(c, c.pos, w.actors[m_target].core.pos) ? 0.f : m_blind + kDt;
    if (me.foe == Foe::Lich) sidestep(c);
    if (m_stage != Stage::Raise && m_broken <= 0) walk(c, in);
    if (!(in.buttons & BtnMove)) in.aim = seen(c, kLate);
    act(c, in);
    return in;
}

// ---------------------------------------------------------------- all of them

int Foes::up(const World& w) {
    return int(std::count_if(w.actors.begin() + kMaxPlayers, w.actors.end(), [](const Actor& a) { return a.used && a.core.alive; }));
}
void Foes::makeChampion(const GameData& gd, Rising& r, std::mt19937& rng) {
    static constexpr Element kinds[] = {Fire, Cold, Lightning, Arcane, Steam};
    r.aspect = kinds[rng() % std::size(kinds)];
    r.power.health *= gd.night.endless.championHealth;
}
int Foes::room(const World& w) const {
    return kMaxDummies - int(rising.size()) - int(std::count_if(w.actors.begin() + kMaxPlayers, w.actors.end(), [](const Actor& a) { return a.used; }));
}

void Foes::rise(World& w, const Rising& r) {
    rising.push_back(r);
    GameEvent e;
    e.type = EventType::Rising;
    e.tick = w.tick;
    e.pos = r.pos;
    e.a = r.left;
    e.value = u16(r.kind);
    if (r.aspect != None) e.elems.add(r.aspect);
    w.events.push_back(e);
}

void Foes::step(World& w, const NavGrid& nav, bool fighting, int wizards, int phases) {
    for (size_t i = 0; i < rising.size();) {
        Rising& r = rising[i];
        if ((r.left -= kDt) > 0) {
            ++i;
            continue;
        }
        const Rising now = r;
        const u8 id = w.addFoe(now.kind, now.power, kNoActor, now.aspect);
        if (id == kNoActor) { // no place yet: waits
            ++i;
            continue;
        }
        rising.erase(rising.begin() + long(i));
        vec2 middle{0}; // looks at the wizards
        int n = 0;
        for (u8 k = 0; k < kMaxPlayers; ++k)
            if (w.actors[k].used && w.actors[k].core.alive) middle += w.actors[k].core.pos, ++n;
        const vec2 d = (n ? middle / float(n) : vec2(0)) - now.pos;
        w.spawn(id, {now.pos, glm::length(d) > 0.1f ? angleOf(d) : 0.f});
        w.actors[id].raised = now.raised;
        w.actors[id].stays = now.stays;
        add(id);
    }
    for (u8 id = kMaxPlayers; id < kMaxActors; ++id) {
        Actor& a = w.actors[id];
        if (!a.used || a.foe == Foe::None) continue;
        FoeMind& m = m_minds[size_t(id - kMaxPlayers)];
        const FoeNews news{up(w) + int(rising.size()) - 1, room(w), wizards, phases, fighting};
        const InputCmd in = m.think(w, nav, id, news);
        w.applyInput(id, in);
        a.state = a.core.alive ? m.state() : u8(0);
        if (m.newPhase()) {
            a.protect = 1.2f; // a moment to see what happens
            GameEvent e;
            e.type = EventType::FoePhase;
            e.tick = w.tick;
            e.actor = id;
            e.pos = a.core.pos;
            e.value = a.state;
            w.events.push_back(e);
        }
        const int called = std::min(m.called(), room(w));
        for (int k = 0, tries = 0; k < called && tries < 60; ++tries) { // around the one who calls
            std::uniform_real_distribution<float> turn(0, 2 * kPi), out(2.5f, 6.5f);
            const vec2 at = a.core.pos + dirFromAngle(turn(m_rng)) * out(m_rng);
            if (w.arena.blocked(at, 0.8f) || !w.arena.lineOfSight(a.core.pos, at)) continue;
            if (std::any_of(rising.begin(), rising.end(), [&](const Rising& r) { return glm::length(r.pos - at) < 1.8f; })) continue;
            Rising r{calls[m_rng() % calls.size()], at, w.gd.night.rise, power, true};
            if (callsChampions && k == 0) makeChampion(w.gd, r, m_rng);
            rise(w, r);
            ++k;
        }
    }
}

} // namespace wz
