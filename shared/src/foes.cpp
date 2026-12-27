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

bool FoeMind::clear(const Scene& c, vec2 from, vec2 to) const { return pathClear(from, to, c.w.arena, m_walls); }

vec2 FoeMind::aimAt(const Scene& c) const {
    if (m_act.place) return *m_act.place;
    const vec2 now = seen(c, kLate), before = seen(c, kLate + 9);
    const vec2 vel = glm::length(now - before) < 2.5f ? (now - before) / (9 * kDt) : vec2(0); // not after a teleport
    const float ahead = m_act.flight > 0 ? glm::length(now - c.pos) / m_act.flight + kLock : m_act.button == BtnMagick ? 0.5f : 0.f;
    vec2 at = now + vel * (ahead + float(kLate) * kDt) * c.kind.lead;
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
        if (!open || far > 16) break;
        begin({Earth}, BtnCast, far > 5 ? gd.rock.chargeTime : 0.25f, warning);
        m_act.flight = glm::mix(gd.rock.speedMin, gd.rock.speedMax, std::min(1.f, m_act.hold / gd.rock.chargeTime));
        return;
    case Foe::Frostbinder: { // one makes wet, the next one freezes. Alone it takes twice as long
        bool wet = t.wet > 1;
        for (u8 i = kMaxPlayers; i < kMaxActors && !wet; ++i) {
            const Actor& o = c.w.actors[i];
            if (i == c.self || !o.used || !o.core.alive || o.foe != Foe::Frostbinder) continue;
            wet = (o.core.queue.has(Water) || o.core.spell.has(Water)) && glm::length(o.core.pos - t.core.pos) < gd.spray.fireWaterRange;
        }
        if (!open || far > (wet ? gd.spray.range : gd.spray.fireWaterRange) - 0.7f) break;
        begin({wet ? Cold : Water}, BtnCast, wet ? 0.9f : 0.7f, warning);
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
        begin({Earth}, BtnArea, 0, warning);
        return;
    case Foe::Sapper:
        if (m_flee > 0 || far > 8.5f || far < 2 || !open) break;
        if (random(0, 1) < 0.6f) begin({Shield, Arcane}, BtnCast, 0.04f, warning);
        else begin({Shield, Arcane, random(0, 1) < 0.5f ? Fire : Cold}, BtnCast, 0.04f, warning);
        return;
    case Foe::Lich: return decideLich(c);
    default: break;
    }
    m_pause = 0.2f; // looks again in a moment
}

void FoeMind::decideLich(const Scene& c) {
    const GameData& gd = c.w.gd;
    const Actor& t = c.w.actors[m_target];
    const float far = glm::length(t.core.pos - c.pos), warning = c.kind.warning;
    float nearest = 1e9f;
    for (u8 i = 0; i < kMaxPlayers; ++i)
        if (const Actor& a = c.w.actors[i]; a.used && a.core.alive && !a.left) nearest = std::min(nearest, glm::length(a.core.pos - c.pos));
    auto ready = [&](Magick m) { return c.me.core.magickCd[size_t(m)] <= 0; };
    auto magick = [&](Magick m, float w) {
        const ElementSet& s = gd.magickElements[size_t(m)];
        m_act = {};
        begin({}, BtnMagick, 0, w);
        for (int i = 0; i < s.n; ++i) m_act.keys[size_t(m_act.n++)] = s.e[size_t(i)];
        m_act.spell = s;
        m_act.free = true;
    };
    const float hurt = m_worst - c.me.health;
    if ((nearest < 4 || hurt > 0.10f * c.w.maxHealth(c.self)) && ready(Magick::Teleport)) {
        m_worst = c.me.health;
        magick(Magick::Teleport, 0.55f);
        m_act.place = away(c, gd.teleportRange);
        return;
    }
    if (m_raisePause <= 0 && c.news.room > 0 && c.news.others <= 1 + c.news.wizards) return raise(c);
    if (m_phase >= 3 && ready(Magick::Vortex) && far < gd.vortex.range && far > 4) return magick(Magick::Vortex, warning);
    if (m_phase >= 2 && ready(Magick::Blizzard) && far < gd.blizzard.range) return magick(Magick::Blizzard, warning);
    if (far < gd.lightning.range && clear(c, c.pos, t.core.pos)) {
        if (m_phase >= 3) return begin({Lightning, Lightning, Lightning}, BtnCast, 0.04f, warning);
        return begin({Lightning, Lightning}, BtnCast, 0.04f, warning);
    }
    if (far > 11 && ready(Magick::Teleport)) { // nobody shoots at it from a safe distance
        magick(Magick::Teleport, 0.55f);
        m_act.place = t.core.pos + glm::normalize(c.pos - t.core.pos) * 7.f;
        return;
    }
    m_pause = 0.2f;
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
        if (m_time < m_act.warning - 0.3f) return;
        const vec2 at = aimAt(c);
        in.aim = at; // stands and looks at it for the last moment
        in.buttons = u8(in.buttons & ~BtnMove);
        if (m_time < m_act.warning) return;
        const bool aimed = m_act.button != BtnCast || std::abs(wrapAngle(angleOf(at - c.pos) - me.facing)) < 0.2f;
        const bool open = m_act.free || m_act.spell.has(Shield) || m_act.button == BtnArea || clear(c, c.pos, seen(c, 0));
        if (!sameElements(me.queue, m_act.spell) || m_time > m_act.warning + 1.2f) return drop(in, 0.5f);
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
    m_pause = random(c.kind.pauseMin, c.kind.pauseMax) * (m_phase > 2 ? 0.7f : 1.f);
    if (c.me.foe == Foe::Thrower && m_act.hold < c.w.gd.rock.chargeTime) m_pause += 1.6f;             // hurried by somebody close
    if (c.me.foe == Foe::Frostbinder && m_act.spell.has(Water) && !partner(c)) m_pause += 2.2f; // has to do both alone: time to get dry
    if (c.me.foe == Foe::Bulwark && m_act.spell.has(Shield)) m_pause = 0.4f;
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
    if (c.me.foe == Foe::Bulwark && glm::length(c.w.actors[m_target].core.pos - c.pos) < 2.2f) return;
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
        m_danger.clear();
        for (const Structure& s : w.structures) // what their own side has laid. Those of the wizards they walk into
            if (s.owner >= kMaxPlayers && (s.kind == StructureKind::Mine || s.kind == StructureKind::Field)) m_danger.push_back({s.box.pos, s.kind == StructureKind::Mine ? w.gd.mineType(s.spell).triggerRadius + 0.5f : s.box.half.x + 0.3f, 12});
        for (const Storm& s : w.storms)
            if (s.owner >= kMaxPlayers) m_danger.push_back({s.pos, 4.5f, 5});
    }
    m_blind = clear(c, c.pos, w.actors[m_target].core.pos) ? 0.f : m_blind + kDt;
    if (m_stage != Stage::Raise && m_broken <= 0) walk(c, in);
    if (!(in.buttons & BtnMove)) in.aim = seen(c, kLate);
    act(c, in);
    return in;
}

// ---------------------------------------------------------------- all of them

int Foes::up(const World& w) {
    return int(std::count_if(w.actors.begin() + kMaxPlayers, w.actors.end(), [](const Actor& a) { return a.used && a.core.alive; }));
}
int Foes::room(const World& w) const {
    return kMaxDummies - int(rising.size()) - int(std::count_if(w.actors.begin() + kMaxPlayers, w.actors.end(), [](const Actor& a) { return a.used; }));
}

void Foes::rise(World& w, Foe kind, vec2 at, float seconds, float strength, bool raised) {
    rising.push_back({kind, at, seconds, strength, raised});
    GameEvent e;
    e.type = EventType::Rising;
    e.tick = w.tick;
    e.pos = at;
    e.a = seconds;
    e.value = u16(kind);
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
        rising.erase(rising.begin() + long(i));
        const u8 id = w.addFoe(now.kind, now.strength);
        if (id == kNoActor) continue;
        vec2 middle{0}; // looks at the wizards
        int n = 0;
        for (u8 k = 0; k < kMaxPlayers; ++k)
            if (w.actors[k].used && w.actors[k].core.alive) middle += w.actors[k].core.pos, ++n;
        const vec2 d = (n ? middle / float(n) : vec2(0)) - now.pos;
        w.spawn(id, {now.pos, glm::length(d) > 0.1f ? angleOf(d) : 0.f});
        w.actors[id].raised = now.raised;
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
            static constexpr Foe kinds[] = {Foe::Thrower, Foe::Thrower, Foe::Frostbinder, Foe::Sapper};
            rise(w, kinds[m_rng() % std::size(kinds)], at, w.gd.night.rise, 1, true);
            ++k;
        }
    }
}

} // namespace wz
