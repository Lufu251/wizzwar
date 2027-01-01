#include "world.hpp"
#include <utility>

namespace wz {

static constexpr int kMaxRewindTicks = 15; // 250 ms of lag compensation at most
static constexpr float kCarried = 1.25f;   // how far in front of a Bulwark their barrier is
static constexpr float kChest = 0.35f;     // extra reach added to a wizard's radius for hit tests

static float approach(float v, float dt) { return std::max(0.f, v - dt); }

World::World(const GameData& g, const Arena& a, u32 seed) : gd(g), arena(a), m_rng(seed) {}

u8 World::addActor(u8 team, bool dummy, u8 slot, MagickSet magicks) {
    // Players use the first slots, dummies the rest.
    int from = dummy ? kMaxPlayers : 0, to = dummy ? kMaxActors : kMaxPlayers;
    if (slot != kNoActor) {
        from = slot;
        to = std::min(to, slot + 1);
    }
    for (int i = from; i < to; ++i)
        if (!actors[i].used) {
            actors[i] = {};
            actors[i].used = true;
            actors[i].dummy = dummy;
            actors[i].team = team;
            setMagicks(u8(i), magicks);
            return u8(i);
        }
    return kNoActor;
}

u8 World::addFoe(Foe kind, FoePower power, u8 slot, Element aspect) {
    const u8 id = addActor(1, true, slot);
    if (id == kNoActor) return id;
    Actor& a = actors[id];
    a.foe = kind;
    a.size = gd.foeSize(kind, aspect);
    a.power = power;
    a.aspect = aspect;
    return id;
}

u8 World::addRival(u8 slot, MagickSet magicks) {
    const u8 id = addActor(1, true, slot, magicks);
    if (id != kNoActor) actors[id].rival = true;
    return id;
}

void World::crumble(u8 id) {
    if (!actors[id].used || !actors[id].core.alive) return;
    actors[id].lastHitBy = kNoActor;
    m_crumbling = true;
    kill(id, kNoActor);
    m_crumbling = false;
}

float World::maxHealth(u8 id) const {
    const Actor& a = actors[id];
    return a.foe != Foe::None ? gd.foe(a.foe).health * a.power.health : a.dummy && !a.rival ? gd.sandbox.dummyHealth : gd.wizard.health;
}

void World::setMagicks(u8 id, MagickSet magicks) { actors[id].magicks = actors[id].core.magicks = magicks; }

void World::forget(u8 id) {
    std::erase_if(projectiles, [&](auto& p) { return p.owner == id; });
    std::erase_if(structures, [&](auto& s) { return s.owner == id; });
    std::erase_if(storms, [&](auto& s) { return s.owner == id; });
    std::erase_if(meteors, [&](auto& s) { return s.owner == id; });
    for (Actor& a : actors) {
        if (a.lastHitBy == id) a.lastHitBy = kNoActor;
        if (a.burnSource == id) a.burnSource = kNoActor;
        if (a.lastEnemy == id) a.lastEnemy = kNoActor;
    }
}

void World::removeActor(u8 id) {
    if (id >= kMaxActors) return;
    actors[id] = {};
    forget(id);
}

bool World::leave(u8 id) {
    Actor& a = actors[id];
    bool killed = a.used && a.core.alive && !friendlyPhase && a.lastEnemy != kNoActor && a.lastEnemyAge < gd.wizard.killCreditTime;
    if (!killed) {
        removeActor(id);
        return false;
    }
    m_cause = a.lastEnemyCause;
    kill(id, a.lastEnemy);
    m_cause = {};
    a.left = true;
    forget(id);
    return true;
}

void World::spawn(u8 id, const Spawn& at) {
    Actor& a = actors[id];
    u32 seq = a.core.castSeq;
    a.core = {};
    a.core.castSeq = seq;
    a.core.magicks = a.magicks;
    a.core.noCooldowns = m_noCooldowns && !a.rival;
    a.core.pos = at.pos;
    a.core.facing = at.facing;
    a.core.alive = true;
    a.core.castHeld = true; // a button that is still down from before does not count as a new press
    a.health = maxHealth(id);
    a.state = 0;
    a.resistTime = a.regen = a.regenTime = a.wet = a.burn = a.freezeImmune = a.frost = 0;
    a.resistMask = 0;
    a.lastHitBy = a.lastEnemy = a.burnSource = kNoActor;
    a.lastHitAge = a.lastEnemyAge = a.sinceHit = 1000;
    a.protect = a.dummy && !a.rival ? 0 : gd.wizard.spawnProtection;
    a.deadTime = a.shownDamage = a.shownHeal = 0;
    a.sustained = {};
    if (a.dummy) brains[size_t(id - kMaxPlayers)] = Brain(id + tick);
    a.history.fill(at.pos);
    emit(EventType::Respawn, id, at.pos);
}

void World::clearSpells() {
    projectiles.clear();
    structures.clear();
    storms.clear();
    meteors.clear();
}

void World::refresh(u8 id) {
    Actor& a = actors[id];
    if (!a.used || !a.core.alive) return;
    a.health = maxHealth(id);
    a.wet = a.burn = a.freezeImmune = a.frost = 0;
    a.core.chill = a.core.freeze = a.core.cooldown = 0;
    a.core.magickCd = {};
}

void World::setCooldowns(bool on) {
    m_noCooldowns = !on;
    for (Actor& a : actors) a.core.noCooldowns = !on && !a.rival; // bots always play as in a match
}

GameEvent& World::emit(EventType t, u8 actor, vec2 pos) {
    GameEvent e;
    e.type = t;
    e.tick = tick;
    e.actor = actor;
    e.pos = pos;
    return events.emplace_back(e);
}

std::vector<Obb> World::solidWalls() const {
    std::vector<Obb> v;
    for (const Structure& s : structures)
        if (s.solid()) v.push_back(s.box);
    return v;
}

World::Payload World::payload(const ElementSet& s) const {
    Payload p;
    for (int i = 0; i < kElementCount; ++i) p.mag[i] = gd.stack(s.count(Element(i)));
    return p;
}

float World::payloadDamage(const Payload& p) const {
    float d = 0;
    for (int i = 0; i < kElementCount; ++i) d += gd.elements[i].damage * p.mag[i];
    return d;
}

// ---------------------------------------------------------------- damage and statuses

void World::kill(u8 victim, u8 killer, u8 flags) {
    Actor& a = actors[victim];
    bool reflected = m_reflected;
    Cause cause = m_cause;
    const bool own = killer == victim, outside = killer == kNoActor && !(flags & DeathFell) && !m_burning && !cause.id; // whoever lit the fire may be gone, and some mines and rocks are nobody's
    // A wizard who dies to their own spell (or the storm) still gives credit to whoever hurt them last.
    if ((killer == victim || killer == kNoActor) && a.lastHitBy != kNoActor && a.lastHitAge < gd.wizard.killCreditTime) killer = a.lastHitBy, reflected = a.lastHitReflected, cause = a.lastHitCause;
    a.stays = a.stays || a.burn > 0 || a.core.freeze > 0;
    a.health = 0;
    a.core.alive = false;
    a.core.cast = CastState::None;
    a.core.queue.clear();
    a.core.spell.clear();
    a.core.castWant = 0;
    a.core.laterCount = 0;
    a.core.vel = {};
    a.core.haste = a.core.chill = a.core.freeze = 0;
    a.wet = a.burn = a.resistTime = a.regen = a.regenTime = 0;
    a.resistMask = 0;
    a.deadTime = 0;
    GameEvent& e = emit(EventType::Death, victim, a.core.pos);
    e.other = killer;
    e.flags = u8(flags | (reflected ? DeathReflected : 0) | (m_burning ? DeathBurned : 0) | (own ? DeathOwn : 0) | (outside ? DeathOutside : 0) | (m_bomb ? DeathBomb : 0));
    if (e.other != kNoActor || (cause.id && !(flags & DeathFell))) e.value = packCause(cause), e.elems = cause.spell;
    deaths.push_back({victim, killer, reflected, (flags & DeathFell) != 0, cause});
    if (a.aspect != Element::None && !m_crumbling && !(flags & DeathFell)) { // what was in a champion comes out. Not at once: time to run
        ElementSet spell;
        spell.add(Element::Arcane);
        if (a.aspect != Element::Arcane) spell.add(a.aspect);
        Cause from;
        from.id = ++m_casts, from.by = victim, from.spell = spell;
        from.way = Way::Self;
        m_bombs.push_back({m_nextId++, victim, StructureKind::Bomb, spell, {a.core.pos, 0, vec2(gd.mineType(spell).blastRadius)}, 1, gd.night.endless.championFuse, 0, 0, 0, from});
    }
}

// Tells the clients how a hit felt. Never changes the outcome.
void World::emitHit(u8 id, u8 attacker, float amount, vec2 dir, float push, const ElementSet& elems, u8 flags) {
    const Actor& a = actors[id];
    GameEvent& e = emit(EventType::Hit, id, a.core.pos);
    e.other = attacker;
    e.value = u16(std::min(amount * 10, 60000.f));
    e.pos2 = dir;
    e.a = push;
    e.elems = elems;
    e.flags = flags;
}

// Sends the damage number collected so far.
void World::flushDamage(u8 id) {
    Actor& a = actors[id];
    if (a.shownDamage < 0.5f) return;
    GameEvent& e = emit(EventType::Damage, id, a.core.pos);
    e.other = a.lastHitBy;
    e.value = u16(std::min(a.shownDamage * 10, 60000.f));
    a.shownDamage = 0;
}

void World::rememberHit(u8 id, u8 attacker) {
    if (attacker == kNoActor || attacker == id) return;
    Actor& a = actors[id];
    a.lastHitBy = attacker;
    a.lastHitReflected = m_reflected;
    a.lastHitCause = m_cause;
    a.lastHitAge = 0;
    if (friends(id, attacker)) return;
    a.lastEnemy = attacker;
    a.lastEnemyCause = m_cause;
    a.lastEnemyAge = 0;
}

void World::damage(u8 id, u8 attacker, float amount) {
    Actor& a = actors[id];
    if (!a.used || !a.core.alive || amount <= 0 || a.protect > 0 || friendlyPhase) return;
    rememberHit(id, attacker);
    a.sinceHit = 0;
    if (stats && attacker != kNoActor) stats->damage(m_cause, {attacker, id, friends(id, attacker), friends(m_cause.mirror, id)}, std::min(amount, a.health));
    a.health -= amount;
    a.shownDamage += amount;
    if (a.health <= 0) {
        GameEvent& e = emit(EventType::Damage, id, a.core.pos);
        e.other = attacker;
        e.value = u16(std::min(a.shownDamage * 10, 60000.f));
        a.shownDamage = 0;
        kill(id, attacker);
    }
}

void World::heal(u8 id, float amount) {
    Actor& a = actors[id];
    if (!a.core.alive || amount <= 0) return;
    float before = a.health;
    a.health = std::min(maxHealth(id), a.health + amount);
    a.shownHeal += a.health - before;
}

bool World::sheltered(u8 id) const {
    return std::any_of(storms.begin(), storms.end(), [&](const Storm& s) {
        return s.kind == Magick::Sanctuary && s.left > 0 && friends(s.owner, id) && glm::length(actors[id].core.pos - s.pos) <= gd.sanctuary.radius;
    });
}

// dt = 0 for a single hit, or the tick length for sprays and beams (scale is then per second).
void World::hit(u8 id, u8 attacker, const Payload& p, float scale, vec2 dir, float knockScale, float dt) {
    Actor& a = actors[id];
    if (!a.used || !a.core.alive || a.protect > 0 || friendlyPhase) return;
    using enum Element;
    auto mag = [&](Element e) { return p.mag[int(e)]; };
    auto resist = [&](Element e) { return resistance(id, e); };
    auto affects = [&](Element e) { return mag(e) > 0 && resist(e) <= 0; };
    float time = dt > 0 ? dt : 1.f;
    const bool safe = sheltered(id);

    // Statuses first: Fire dries, then Cold brings frost to whoever is still Wet, until they freeze.
    bool wasWet = a.wet > 0;
    float earth = a.core.freeze > 0 ? gd.frozen.earthMultiplier : 1.f; // rocks crack the ice, even hot ones that melt it
    if (affects(Fire)) {
        a.core.freeze = a.core.chill = a.frost = 0;
        if (wasWet) a.wet = 0;
        else if (!safe) {
            a.burn = gd.burning.duration;
            a.burnSource = attacker;
            a.burnReflected = m_reflected;
            a.burnCause = m_cause;
        }
        wasWet = false;
    }
    if (affects(Cold) || affects(Ice)) {
        if (affects(Cold)) a.burn = 0;
        if (safe) {
        } else if (affects(Cold) && wasWet && a.freezeImmune <= 0 && (a.frost += dt > 0 ? dt / gd.frozen.buildUp : gd.frozen.hitShare * p.frost) > 0.999f) {
            freeze(id, attacker);
        } else {
            a.thaw = affects(Cold) ? gd.frozen.thaw : a.thaw;
            a.core.chill = std::max(a.core.chill, affects(Cold) ? gd.chilled.duration : gd.chilled.duration * 0.4f);
        }
    }
    float lightning = wasWet ? gd.wet.lightningMultiplier : 1.f;
    if (affects(Water)) {
        a.burn = 0;
        a.wet = gd.wet.duration;
    }
    if (affects(Steam)) a.wet = gd.wet.duration;

    // Knockback
    float kb = 0, pushed = 0;
    for (Element e : {Water, Earth}) kb += gd.elements[int(e)].knockback * mag(e) * (1 - resist(e));
    if (kb > 0 && knockScale > 0 && !safe) {
        pushed = kb * knockScale * time;
        a.core.push += dir * kb * knockScale * time;
        rememberHit(id, attacker); // even if it does no damage
        float len = glm::length(a.core.push);
        if (len > gd.wizard.maxKnockback) a.core.push *= gd.wizard.maxKnockback / len;
    }

    float total = 0, healing = 0;
    for (int i = 0; i < kElementCount; ++i) {
        float d = gd.elements[i].damage * p.mag[i] * (1 - resist(Element(i)));
        if (Element(i) == Lightning) d *= lightning;
        if (Element(i) == Earth) d *= earth;
        total += d;
        healing += gd.elements[i].heal * p.mag[i];
    }
    if (healing > 0) {
        const float before = a.health;
        // Life is worth the same for everyone and in every spell: "scale" is for harm, and for what heals bit by bit
        heal(id, healing * (dt > 0 ? scale * dt : 1.f) * (id >= kMaxPlayers && attacker < kMaxActors && actors[attacker].foe != Foe::None ? actors[attacker].power.health : 1.f)); // a Mender keeps up with how much the others have
        if (PlayerRecord* p = stats && id != attacker && friends(id, attacker) ? stats->player(attacker) : nullptr) p->healedFriends += a.health - before;
    }
    float amount = total * scale * time * might(id, attacker);
    if (amount > 0 || pushed > 0) countHit(id, attacker);
    if (amount > 0) {
        ElementSet elems;
        for (int i = 0; i < kElementCount; ++i)
            if (p.mag[i] > 0) elems.add(Element(i));
        const bool lethal = a.health - amount <= 0;
        u8 flags = u8((lethal ? HitLethal : 0) | (earth > 1 && mag(Earth) > 0 ? HitCracked : 0));
        if (dt <= 0) emitHit(id, attacker, amount, dir, pushed, elems, flags);
        else {
            auto& s = a.sustained;
            s.damage += amount;
            s.dir = dir;
            s.elems = elems;
            s.by = attacker;
            if (lethal) emitHit(id, attacker, s.damage, dir, pushed, elems, u8(flags | HitSustained));
        }
    }
    damage(id, attacker, amount);
    if (dt <= 0 && a.core.alive) flushDamage(id); // the number appears together with the impact
}

void World::countHit(u8 id, u8 attacker) {
    if (stats && attacker != kNoActor) stats->hit(m_cause, {attacker, id, friends(id, attacker), friends(m_cause.mirror, id)});
}

// The same for everything that freezes, and equally long: enough frost on the Wet, Frost Nova on the Wet at once, and Cold mines on everyone.
void World::freeze(u8 id, u8 attacker) {
    Actor& a = actors[id];
    if (!a.core.alive || a.protect > 0 || friendlyPhase || a.freezeImmune > 0 || sheltered(id) || resistance(id, Element::Cold) > 0) return;
    a.core.freeze = gd.frozen.duration;
    a.wet = a.frost = a.core.chill = 0;
    a.freezeImmune = gd.frozen.duration + gd.frozen.immunity;
    emit(EventType::Freeze, id, a.core.pos);
    countHit(id, attacker);
    if (PlayerRecord* p = stats && !friends(id, attacker) ? stats->player(attacker) : nullptr) ++p->freezes;
}

void World::blast(vec2 pos, float radius, u8 owner, const Payload& p, float scale, float knock, bool hitOwner) {
    for (u8 i = 0; i < kMaxActors; ++i) {
        const Actor& a = actors[i];
        if (!a.used || !a.core.alive || (i == owner && !hitOwner)) continue;
        vec2 d = a.core.pos - pos;
        float len = glm::length(d);
        if (len > radius + girth(i) || !canReach(pos, a.core.pos)) continue;
        // Full strength near the middle, half at the rim.
        float falloff = 1.f - 0.5f * glm::clamp((len - girth(i)) / radius, 0.f, 1.f);
        hit(i, owner, p, scale * falloff, len > 0.01f ? d / len : vec2(1, 0), knock * falloff);
    }
    for (Structure& s : structures)
        if (distanceTo(s.box, pos) < radius) damageStructure(s, p, scale);
}

// ---------------------------------------------------------------- queries

vec2 World::seenPos(u8 target, u32 viewTick) const {
    const Actor& a = actors[target];
    u32 oldest = tick > u32(kMaxRewindTicks) ? tick - kMaxRewindTicks : 0;
    u32 t = glm::clamp(viewTick, oldest, tick);
    return t >= tick ? a.core.pos : a.history[t % a.history.size()];
}

float World::blockDistance(vec2 from, vec2 dir, float range, int* wall) const {
    float best = arena.raycast(from, dir, range);
    if (wall) *wall = -1;
    for (int i = 0; i < int(structures.size()); ++i) {
        if (!structures[i].stopsBeams()) continue;
        if (auto t = rayObb(from, dir, best, structures[i].box); t && *t < best) {
            best = *t;
            if (wall) *wall = i;
        }
    }
    return best;
}

bool World::canReach(vec2 a, vec2 b) const { return pathClear(a, b, arena, solidWalls()); }

// ---------------------------------------------------------------- casting

void World::applyInput(u8 id, const InputCmd& in) {
    Actor& a = actors[id];
    if (!a.used) return;
    m_viewTick[id] = in.viewTick;
    std::vector<Obb> walls = solidWalls();
    std::vector<vec2> others;
    for (u8 i = 0; i < kMaxActors; ++i)
        if (i != id && actors[i].used && actors[i].core.alive) others.push_back(actors[i].core.pos);
    std::vector<CastEvent> casts;
    const auto& mine = gd.foe(a.foe);
    if (a.foe == Foe::Lich) // too heavy to be thrown over an edge
        if (const float push = glm::length(a.core.push), most = gd.wizard.fallPush * 0.9f; push > most) a.core.push *= most / push;
    stepCore(a.core, in, {gd, arena, walls, others, mine.speed * a.power.speed, mine.turn}, casts);
    for (const CastEvent& c : casts)
        if (c.kind != CastKind::Fail) onCast(id, c, in.viewTick);
}

void World::onCast(u8 id, const CastEvent& c, u32 viewTick) {
    Actor& a = actors[id];
    a.protect = 0; // casting ends spawn protection
    GameEvent& e = emit(EventType::Cast, id, c.pos);
    e.value = u16(c.kind);
    e.elems = c.spell;
    e.a = c.facing;
    e.pos2 = {c.charge, 0};
    e.castSeq = c.seq;
    if (c.kind == CastKind::SustainEnd) return;
    const Way way = c.kind == CastKind::Self ? Way::Self : c.kind == CastKind::Magick ? Way::Magick : Way::Forward;
    m_cause = {++m_casts, id, way, c.magick, c.spell};
    if (stats && !friendlyPhase) stats->cast(m_cause);

    switch (c.kind) {
    case CastKind::SustainStart: a.holding = m_cause; break;
    case CastKind::Projectile: {
        // It left the hand when the thrower let go of the button, and flies past the others where the thrower saw them. So it catches up
        // on the way that it has already made on that screen. From then on everybody is where they are.
        const u32 late = std::min(tick - std::min(viewTick, tick), u32(kMaxRewindTicks));
        const Cause cause = m_cause;
        auto shots = projectileShots(c, gd);
        for (size_t i = 0; i < shots.size(); ++i) {
            const Shot& s = shots[i];
            Projectile p{m_nextId++, id, s.kind, c.spell, s.pos, s.vel, s.radius, s.life, s.damageScale, c.charge, c.seq, u8(i), cause};
            bool flies = true;
            for (u32 seen = tick - late; late > 0 && seen <= tick && flies; ++seen) flies = fly(p, seen); // the step of this tick has yet to come
            if (flies) projectiles.push_back(p);
        }
        break;
    }
    case CastKind::Lightning: castLightning(id, c, viewTick); break;
    case CastKind::Structure: castStructure(id, c); break;
    case CastKind::Self: castSelf(id, c); break;
    case CastKind::Magick: castMagick(id, c); break;
    default: break;
    }
    m_cause = {};
}

void World::castMagick(u8 id, const CastEvent& c) {
    GameEvent& m = emit(EventType::MagickCast, id, c.pos);
    m.pos2 = c.target;
    m.value = u16(c.magick);
    auto stays = [&](float duration) { storms.push_back({id, c.target, duration, 0, m_cause, c.magick}); };
    switch (c.magick) {
    case Magick::MeteorStorm: stays(gd.meteor.duration); break;
    case Magick::Thunderbolt: stays(gd.thunderbolt.delay); break;
    case Magick::Blizzard: stays(gd.blizzard.duration); break;
    case Magick::Rain: stays(gd.rain.duration); break;
    case Magick::Vortex: stays(gd.vortex.duration); break;
    case Magick::Sanctuary: stays(gd.sanctuary.duration); break;
    case Magick::FrostNova:
        blast(c.pos, gd.nova.radius, id, payload(c.spell), gd.nova.damageScale, 0, false);
        for (u8 i = 0; i < kMaxActors; ++i) {
            const Actor& t = actors[i];
            if (i == id || !t.used || t.wet <= 0 || glm::length(t.core.pos - c.pos) > gd.nova.radius + girth(i) || !canReach(c.pos, t.core.pos)) continue;
            freeze(i, id); // the dry are only chilled, by the blast
        }
        break;
    case Magick::Swap: { // the caster is already there
        u8 other = kNoActor;
        float best = gd.wizard.radius;
        for (u8 i = 0; i < kMaxActors; ++i)
            if (float d = glm::length(actors[i].core.pos - c.target); i != id && actors[i].used && actors[i].core.alive && d < best) best = d, other = i;
        if (other == kNoActor) break;
        actors[other].core.pos = c.pos;
        actors[other].core.push = {};
        if (!friendlyPhase) rememberHit(other, id); // whatever waits for them there
        countHit(other, id);
        break;
    }
    case Magick::Earthquake: {
        const Payload p = payload(c.spell);
        const float reach = gd.earthquake.radius;
        for (u8 i = 0; i < kMaxActors; ++i) {
            const Actor& t = actors[i];
            if (i == id || !t.used || !t.core.alive) continue;
            const vec2 d = t.core.pos - c.pos;
            const float len = glm::length(d);
            if (len <= reach + girth(i)) hit(i, id, p, gd.earthquake.damageScale, len > 0.01f ? d / len : vec2(1, 0), gd.earthquake.knockback);
        }
        for (Structure& s : structures)
            if (isShield(s.kind) && distanceTo(s.box, c.pos) < reach) s.health = 0; // storm walls too, which nothing else can damage
        removeDeadStructures();
        break;
    }
    case Magick::Nullify: nullify(c.pos); break;
    default: break; // Teleport and Haste are part of the core
    }
}

void World::nullify(vec2 pos) {
    const float r = gd.nullify.radius;
    auto near = [&](vec2 p) { return glm::length(p - pos) <= r; };
    std::erase_if(structures, [&](const Structure& s) { // mines do not go off
        if (distanceTo(s.box, pos) > r) return false;
        GameEvent& e = emit(EventType::StructureBreak, s.owner, s.box.pos);
        e.elems = s.spell;
        e.value = u16(s.kind);
        e.a = s.box.angle;
        return true;
    });
    std::erase_if(projectiles, [&](const Projectile& p) {
        if (!near(p.pos)) return false;
        GameEvent& e = emit(EventType::Impact, p.owner, p.pos); // bursts in the air, over nobody
        e.elems = p.spell;
        e.castSeq = p.castSeq;
        e.value = p.index;
        e.a = p.kind == ProjectileKind::Rock ? 1.f + p.charge : 0.f;
        e.pos2 = p.vel / std::max(glm::length(p.vel), 0.01f);
        return true;
    });
    std::erase_if(storms, [&](const Storm& s) { return near(s.pos); });
    std::erase_if(meteors, [&](const Meteor& m) { return near(m.pos); });
    for (Actor& a : actors) {
        if (!a.used || !a.core.alive || !near(a.core.pos)) continue;
        a.core.haste = a.core.chill = a.core.freeze = 0;
        a.wet = a.burn = a.resistTime = a.regen = a.regenTime = 0;
        a.resistMask = 0;
    }
}

void World::castLightning(u8 id, const CastEvent& c, u32 viewTick) {
    Payload p = payload(c.spell);
    std::vector<int> index; // solid structures behind the walls of the plan
    for (int i = 0; i < int(structures.size()); ++i)
        if (structures[i].solid()) index.push_back(i);
    std::vector<LightningTarget> targets;
    for (u8 i = 0; i < kMaxActors; ++i)
        if (i != id && actors[i].used && actors[i].core.alive) targets.push_back({i, seenPos(i, viewTick), actors[i].size});
    vec2 dir = dirFromAngle(c.facing);
    for (const LightningBolt& b : planLightning(c, gd, arena, solidWalls(), targets)) {
        GameEvent& e = emit(EventType::Bolt, id, b.from);
        e.other = b.target;
        e.pos2 = b.to;
        e.elems = c.spell;
        e.castSeq = c.seq;
        vec2 d = b.to - b.from;
        if (b.target != kNoActor) hit(b.target, id, p, b.scale, glm::length(d) > 0.01f ? glm::normalize(d) : dir, 0.5f);
        else if (b.wall >= 0) damageStructure(structures[size_t(index[size_t(b.wall)])], p, b.scale);
    }
    removeDeadStructures();
}

void World::castStructure(u8 id, const CastEvent& c) {
    const bool circle = raisesCircle(c);
    StructurePlan plan = planStructure(c.spell, c.pos, c.facing, circle, gd, arena, capture);
    const auto& d = gd.structure(plan.kind);
    const bool carried = actors[id].foe == Foe::Bulwark && plan.kind == StructureKind::Barrier; // flat, and always a step ahead of them
    if (carried) plan.boxes = {{c.pos + dirFromAngle(c.facing) * kCarried, wrapAngle(c.facing + kPi / 2), {gd.barriers.carriedHalf, d.halfThickness}}};
    if (plan.boxes.empty()) return;
    // One set of walls and one of mines at a time. The old ones go quietly
    std::erase_if(structures, [&](const Structure& s) { return s.owner == id && (isShield(plan.kind) ? isShield(s.kind) : s.kind == plan.kind); });
    for (size_t i = 0; i < plan.boxes.size(); ++i) structures.push_back({m_nextId++, id, plan.kind, plan.spell, plan.boxes[i], d.health, d.duration, 0, c.seq, u8(i), m_cause, carried});
}

// Bursts all around and never harms the caster. Healing is for the caster alone
void World::castSelf(u8 id, const CastEvent& c) {
    Actor& a = actors[id];
    Payload p = payload(c.spell);
    const float healing = gd.elements[int(Element::Life)].heal * std::exchange(p.mag[int(Element::Life)], 0.f);
    if (!c.spell.has(Element::Shield)) {
        GameEvent& e = emit(EventType::Area, id, c.pos);
        e.elems = c.spell;
        e.a = gd.area.radius;
        blast(c.pos, gd.area.radius, id, p, gd.area.damageScale, 1.0f, false);
        removeDeadStructures();
        if (!a.core.alive) return; // a mine went off
        // What the same elements do to everyone else, without the harm
        if (c.spell.has(Element::Water) || c.spell.has(Element::Cold)) a.burn = 0;
        if (c.spell.has(Element::Fire)) a.wet = a.frost = a.core.chill = 0;
        heal(id, healing);
        return;
    }
    emit(EventType::Self, id, c.pos).elems = c.spell;
    if (raisesCircle(c)) return castStructure(id, c);
    const ElementSet rest = withoutShield(c.spell);
    if (const u16 mask = wardMask(rest)) {
        a.resistMask = mask;
        a.resistTime = gd.ward.resistanceDuration;
    }
    if (rest.has(Element::Life)) { // a heal shield: heals bit by bit
        a.regen = healing * gd.ward.healPerSecondScale;
        a.regenTime = gd.ward.healDuration;
    }
}

// Who a reflected beam counts for: the owner of the last barrier it came from, or the caster if that barrier
// belongs to the victim or to one of their allies.
u8 World::beamCredit(u8 caster, u8 mirrorOwner, u8 victim) const {
    if (victim == caster || mirrorOwner == kNoActor || mirrorOwner == victim || !actors[mirrorOwner].used) return caster;
    if (teams && actors[mirrorOwner].team == actors[victim].team) return caster;
    return mirrorOwner;
}

// Beams and sprays, once per world tick while they are held.
void World::sustain(u8 id) {
    Actor& a = actors[id];
    if (!a.core.alive) return;
    Payload p = payload(a.core.spell);
    vec2 from = a.core.pos, dir = dirFromAngle(a.core.facing);
    u32 view = m_viewTick[id];
    m_cause = a.holding;

    if (a.core.cast == CastState::Beam) {
        Payload onWizards = p; // healing has a scale of its own
        onWizards.mag[int(Element::Life)] *= gd.beam.healScale / std::max(gd.beam.damageScale, 0.01f);
        std::vector<BeamWall> walls;
        std::vector<size_t> index; // structures behind the walls
        for (size_t i = 0; i < structures.size(); ++i)
            if (structures[i].stopsBeams()) walls.push_back({structures[i].box, structures[i].kind == StructureKind::Barrier, structures[i].owner}), index.push_back(i);
        std::vector<BeamTarget> targets;
        for (u8 i = 0; i < kMaxActors; ++i)
            if (actors[i].used && actors[i].core.alive) targets.push_back({i, i == id ? from : seenPos(i, view), actors[i].size});
        for (const BeamLeg& leg : traceBeam(from, dir, id, gd, arena, walls, targets)) {
            if (leg.wall >= 0) {
                Structure& s = structures[index[size_t(leg.wall)]];
                damageStructure(s, p, (s.kind == StructureKind::Barrier ? gd.barrier.frailty : gd.beam.structureScale) * kDt);
            }
            if (leg.target == kNoActor) continue;
            vec2 d = leg.to - leg.from;
            float len = glm::length(d);
            m_reflected = leg.mirrorOwner != kNoActor;
            m_cause.mirror = leg.mirrorOwner;
            hit(leg.target, beamCredit(id, leg.mirrorOwner, leg.target), onWizards, gd.beam.damageScale, len > 0.01f ? d / len : dir, 0.4f, kDt);
            m_reflected = false;
        }
    } else if (a.core.cast == CastState::Spray) {
        const float range = gd.sprayRange(a.core.spell);
        std::vector<Obb> shields; // barriers too, whoever they belong to
        for (const Structure& s : structures)
            if (s.stopsBeams()) shields.push_back(s.box);
        auto within = [&](vec2 at, float size, float more) { // size: radius of what is there, more: how far beyond the range it may be
            const vec2 d = at - from;
            const float len = glm::length(d);
            if (len > range + more) return false;
            if (len > size && std::abs(wrapAngle(angleOf(d) - a.core.facing)) > gd.spray.cone / 2 + std::asin(std::min(1.f, size / len))) return false;
            return pathClear(from, at, arena, shields);
        };
        for (u8 i = 0; i < kMaxActors; ++i) {
            if (i == id || !actors[i].used || !actors[i].core.alive) continue;
            const vec2 at = seenPos(i, view), d = at - from;
            const float len = glm::length(d);
            if (!within(at, girth(i), kChest)) continue;
            hit(i, id, p, gd.spray.damageScale, len > 0.01f ? d / len : dir, gd.spray.knockbackPerSecond, kDt);
        }
        int first; // what stands in the way of its middle
        blockDistance(from, dir, range, &first);
        if (first >= 0) damageStructure(structures[first], p, gd.spray.damageScale * (structures[first].solid() ? 1.f : gd.barriers.sprayFrailty) * kDt);
        std::vector<int> touched; // solid walls, wherever the cone meets them
        for (float k : {-1.f, -0.5f, 0.f, 0.5f, 1.f}) {
            int wall;
            blockDistance(from, dirFromAngle(a.core.facing + k * gd.spray.cone / 2), range, &wall);
            if (wall >= 0 && structures[size_t(wall)].solid() && std::find(touched.begin(), touched.end(), wall) == touched.end()) touched.push_back(wall);
        }
        for (int i : touched) weaken(structures[size_t(i)], a.core.spell);
        for (Structure& s : structures) {
            if (s.kind == StructureKind::Mine && within(s.box.pos, s.box.half.x, s.box.half.x)) damageStructure(s, p, gd.spray.damageScale * kDt);
            else if (s.kind == StructureKind::Field && within(s.box.pos, s.box.half.x, s.box.half.x)) putOut(s, a.core.spell);
            else if (s.kind == StructureKind::StormWall) { // long and thin: any part of it will do
                constexpr float kParts[] = {0, -0.8f, 0.8f};
                const vec2 along = dirFromAngle(s.box.angle) * s.box.half.x;
                if (std::any_of(std::begin(kParts), std::end(kParts), [&](float k) { return within(s.box.pos + along * k, s.box.half.y, s.box.half.y); })) putOut(s, a.core.spell);
            }
        }
    }
    m_cause = {};
}

// ---------------------------------------------------------------- stepping

void World::damageStructure(Structure& s, float amount) {
    s.health -= s.kind == StructureKind::StormWall || s.kind == StructureKind::Field || s.kind == StructureKind::Bomb ? 0 : amount;
}

void World::damageStructure(Structure& s, const Payload& p, float scale) {
    float all = payloadDamage(p);
    const float stone = gd.elements[int(Element::Earth)].damage * p.mag[int(Element::Earth)];
    if (s.kind == StructureKind::SolidWall && s.spell.has(Element::Earth) && p.mag[int(Element::Water)] > 0 && scale > 0) {
        s.health = 0; // washed away at once
        return;
    }
    if (s.kind == StructureKind::SolidWall && s.spell.has(Element::Ice))
        for (Element e : {Element::Water, Element::Cold, Element::Ice}) all -= gd.elements[int(e)].damage * p.mag[int(e)];
    damageStructure(s, (s.kind == StructureKind::SolidWall ? stone + (all - stone) * gd.solidWall.frailty : all) * scale);
}

// Storm walls and dangerous ground have 1 health, which nothing else takes from them. For one tick of a spray or of rain
void World::putOut(Structure& s, const ElementSet& spray) {
    ElementSet what = s.spell;
    float full = gd.stormWall.health;
    if (s.kind == StructureKind::Field) what = {}, what.add(mineElement(s.spell)), full = 1;
    if (const int n = putsOut(spray, what); n > 0) {
        s.health -= full * kDt * gd.stack(n) / gd.spray.putOutTime;
        s.putOut = s.health <= 0;
    }
}

// Solid walls: Water brings down stone at once, and what ends one of its elements breaks any wall soon. What is in it bursts out as always. For one tick of a spray or of rain
void World::weaken(Structure& s, const ElementSet& spray) {
    if (s.spell.has(Element::Earth) && spray.has(Element::Water)) s.health = 0;
    else if (const int n = putsOut(spray, s.spell); n > 0) s.health -= gd.solidWall.health * kDt * gd.stack(n) / gd.spray.putOutTime;
}

void World::removeDeadStructures() {
    // Mines that were shot go off, which can set off others.
    std::vector<Structure> broken;
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < structures.size(); ++i) {
            if (structures[i].health > 0) continue;
            Structure s = structures[i];
            structures.erase(structures.begin() + long(i));
            const bool bang = s.kind == StructureKind::Mine || s.kind == StructureKind::Bomb;
            GameEvent& e = emit(bang ? EventType::MineBlast : EventType::StructureBreak, s.owner, s.box.pos);
            e.elems = s.spell;
            e.value = u16(s.kind);
            e.a = bang ? gd.mineType(s.spell).blastRadius : s.box.angle;
            if (s.kind == StructureKind::SolidWall && !wallExtras(s.spell).empty()) e.flags = BreakBursts, broken.push_back(s);
            if (s.putOut) e.flags = BreakPutOut;
            if (bang) explodeMine(s);
            again = true;
            break;
        }
        if (again || broken.empty()) continue;
        burstWalls(std::exchange(broken, {})); // may break others
        again = true;
    }
}

// Takes no sides, like a mine, and every piece bursts for itself: whoever is close to several of them gets the healing and the harm of each
void World::burstWalls(const std::vector<Structure>& pieces) {
    const float radius = gd.breaking.radius, harm = gd.solidWall.damageScale;
    for (const Structure& s : pieces) {
        const Cause outer = std::exchange(m_cause, s.cause);
        Payload p = payload(wallExtras(s.spell));
        p.mag[int(Element::Life)] *= gd.breaking.healScale;
        for (u8 i = 0; i < kMaxActors; ++i) {
            const Actor& a = actors[i];
            if (!a.used || !a.core.alive) continue;
            const float away = distanceTo(s.box, a.core.pos) - girth(i);
            if (away > radius || !canReach(s.box.pos, a.core.pos)) continue;
            const float share = 1.f - 0.5f * glm::clamp(away / radius, 0.f, 1.f); // half at the rim
            const vec2 d = a.core.pos - s.box.pos;
            const float len = glm::length(d);
            hit(i, s.owner, p, harm * share, len > 0.01f ? d / len : vec2(1, 0), share);
        }
        for (Structure& o : structures)
            if (o.cause.id != s.cause.id && distanceTo(o.box, s.box.pos) < radius) damageStructure(o, p, harm); // the pieces of one wall do not break each other
        m_cause = outer;
    }
}

void World::layMine(vec2 at, const ElementSet& spell, float seconds) {
    Cause c;
    c.id = ++m_casts, c.spell = spell;
    structures.push_back({m_nextId++, kNoActor, StructureKind::Mine, spell, {at, 0, {0.3f, 0.3f}}, gd.mine.health, seconds, 0, 0, 0, c});
}
void World::dropMeteor(vec2 at, float fall) {
    Cause c;
    c.id = ++m_casts, c.way = Way::Magick, c.magick = Magick::MeteorStorm, c.spell = gd.magickElements[size_t(Magick::MeteorStorm)];
    meteors.push_back({kNoActor, at, fall, c});
    emit(EventType::MeteorFall, kNoActor, at).a = fall;
}

// Mines take no sides: whoever is close gets the healing and the harm, the owner too.
void World::explodeMine(const Structure& s) {
    const auto& type = gd.mineType(s.spell);
    const vec2 pos = s.box.pos;
    const Cause outer = std::exchange(m_cause, s.cause); // whatever set it off goes on afterwards
    m_bomb = s.kind == StructureKind::Bomb;
    const bool life = s.spell.has(Element::Life);
    Payload harm = payload(s.spell), healing;
    healing.mag[int(Element::Life)] = std::exchange(harm.mag[int(Element::Life)], 0.f) * gd.mines.healScale;
    const bool harmful = payloadDamage(harm) * type.damageScale > 0;

    std::vector<std::pair<float, u8>> struck; // by lightning, nearest first
    for (u8 i = 0; i < kMaxActors; ++i) {
        const Actor& a = actors[i];
        if (!a.used || !a.core.alive) continue;
        vec2 d = a.core.pos - pos;
        float len = glm::length(d);
        if (len > type.blastRadius + girth(i) || !canReach(pos, a.core.pos)) continue;
        vec2 dir = len > 0.01f ? d / len : vec2(1, 0);
        float falloff = 1.f - 0.5f * glm::clamp((len - girth(i)) / type.blastRadius, 0.f, 1.f);
        if (life) hit(i, s.owner, healing, 1, dir, 0);
        if (type.bolts > 0) struck.push_back({len, i});
        else if (harmful) {
            hit(i, s.owner, harm, type.damageScale * falloff, dir, type.knockback * falloff);
            if (type.freezes) freeze(i, s.owner);
        }
    }
    std::sort(struck.begin(), struck.end());
    for (size_t k = 0; k < struck.size() && k < size_t(type.bolts); ++k) {
        u8 i = struck[k].second;
        vec2 to = actors[i].core.pos;
        GameEvent& e = emit(EventType::Bolt, s.owner, pos);
        e.other = i;
        e.pos2 = to;
        e.elems = s.spell;
        hit(i, s.owner, harm, type.damageScale, struck[k].first > 0.01f ? (to - pos) / struck[k].first : vec2(1, 0), 0);
    }
    for (Structure& o : structures)
        if (distanceTo(o.box, pos) < type.blastRadius && !(o.kind == StructureKind::Mine && o.owner == s.owner)) // the mines of one set do not set each other off
            damageStructure(o, harm, type.damageScale);
    if (type.fieldDuration > 0 && gd.maxFields > 0) {
        const u8 owner = m_bomb ? kNoActor : s.owner; // the body of a champion is gone before the ground cools down, and takes along what belongs to it
        auto field = [&](const Structure& o) { return o.kind == StructureKind::Field && o.owner == owner; };
        if (owner != kNoActor && std::count_if(structures.begin(), structures.end(), field) >= gd.maxFields) structures.erase(std::find_if(structures.begin(), structures.end(), field)); // the oldest
        structures.push_back({m_nextId++, owner, StructureKind::Field, s.spell, {pos, 0, vec2(type.fieldRadius)}, 1, type.fieldDuration, 0, 0, 0, s.cause});
    }
    m_cause = outer;
    m_bomb = false;
}

void World::stepProjectiles() {
    // Nothing in here creates projectiles, so work through a copy of the list and keep the survivors.
    std::vector<Projectile> flying;
    flying.swap(projectiles);
    for (Projectile& p : flying)
        if (fly(p, tick)) projectiles.push_back(p);
    m_cause = {};
}

bool World::fly(Projectile& p, u32 seen) {
    std::vector<Obb> walls;
    std::vector<size_t> index; // structures behind the walls
    for (size_t i = 0; i < structures.size(); ++i)
        if (structures[i].solid()) walls.push_back(structures[i].box), index.push_back(i);
    std::vector<LightningTarget> others;
    for (u8 a = 0; a < kMaxActors; ++a)
        if (a != p.owner && actors[a].used && actors[a].core.alive) others.push_back({a, seenPos(a, seen), actors[a].size});
    const Flight f = flyOn(p.pos, p.vel, p.radius, gd, arena, walls, others);
    const vec2 dir = glm::normalize(p.vel);
    p.life -= kDt;
    if (!f.stop && p.life > 0) {
        p.pos += p.vel * kDt;
        return true;
    }

    p.pos += dir * f.dist;
    GameEvent& e = emit(EventType::Impact, p.owner, p.pos);
    e.elems = p.spell;
    e.castSeq = p.castSeq;
    e.value = p.index;
    e.other = f.victim;
    if (f.victim != kNoActor && (actors[f.victim].protect > 0 || friendlyPhase)) e.flags = ImpactProtected;
    e.a = p.kind == ProjectileKind::Rock ? 1.f + p.charge : 0.f;
    e.pos2 = dir;

    m_cause = p.cause;
    Payload pay = payload(p.spell);
    if (p.kind == ProjectileKind::Rock) {
        Payload body, extra = pay;
        body.mag[int(Element::Earth)] = pay.mag[int(Element::Earth)];
        extra.mag[int(Element::Earth)] = 0;
        float knock = p.charge >= gd.rock.heavyCharge ? p.charge : 0.f;
        if (f.victim != kNoActor) hit(f.victim, p.owner, body, p.damageScale, dir, knock);
        if (f.wall >= 0) damageStructure(structures[index[size_t(f.wall)]], body, p.damageScale);
        bool any = false;
        for (float m : extra.mag) any = any || m > 0;
        if (any) blast(p.pos, gd.rock.splashRadius, p.owner, extra, p.damageScale, 0.7f, true);
    } else {
        const int ice = p.spell.count(Element::Ice);
        pay.frost = 1.f / float(gd.shardCount(ice)); // all of them together count once: for the frost, for Life and for the other elements
        for (int k = 0; k < kElementCount; ++k)
            if (Element(k) == Element::Ice) pay.mag[k] = 1; // more Ice means more shards, not stronger ones
            else if (Element(k) == Element::Life) pay.mag[k] *= pay.frost;
            else pay.mag[k] *= gd.shardShare(ice);
        if (f.victim != kNoActor) hit(f.victim, p.owner, pay, p.damageScale, dir, 0.3f);
        if (f.wall >= 0) damageStructure(structures[index[size_t(f.wall)]], pay, p.damageScale * gd.shards.structureScale);
    }
    removeDeadStructures();
    return false;
}

// Always a step ahead of the Bulwark, towards where they look
void World::carryBarriers() {
    for (Structure& s : structures) {
        if (!s.carried) continue;
        const Actor& a = actors[s.owner];
        if (!a.used || !a.core.alive || a.foe != Foe::Bulwark) {
            s.life = 0;
            continue;
        }
        s.box.pos = a.core.pos + dirFromAngle(a.core.facing) * kCarried;
        s.box.angle = wrapAngle(a.core.facing + kPi / 2);
        s.life = std::max(s.life, 1.f);
    }
}

void World::stepStructures() {
    carryBarriers();
    for (Structure& s : structures) {
        s.age += kDt;
        s.life -= kDt;
        m_cause = s.cause;
        if (s.kind == StructureKind::Bomb) {
            if (s.life <= 0) s.health = 0;
        } else if (s.kind == StructureKind::Mine) {
            const auto& type = gd.mineType(s.spell);
            if (s.age < gd.mines.armTime) continue;
            for (u8 i = 0; i < kMaxActors; ++i) // whoever it is, and however healthy
                if (const Actor& a = actors[i]; a.used && a.core.alive && glm::length(a.core.pos - s.box.pos) < type.triggerRadius + girth(i) * 0.5f) s.health = 0;
        } else if (s.kind == StructureKind::Field) {
            const auto& type = gd.mineType(s.spell);
            Payload p;
            p.mag[int(mineElement(s.spell))] = 1;
            for (u8 i = 0; i < kMaxActors; ++i) {
                const Actor& a = actors[i];
                if (!a.used || !a.core.alive) continue;
                vec2 d = a.core.pos - s.box.pos;
                float len = glm::length(d);
                if (len < type.fieldRadius + girth(i) * 0.5f && canReach(s.box.pos, a.core.pos)) hit(i, s.owner, p, type.fieldScale, len > 0.01f ? d / len : vec2(1, 0), 0, kDt);
            }
        } else if (s.kind == StructureKind::StormWall) { // hurts whoever stands in it
            const Payload p = payload(s.spell);
            for (u8 i = 0; i < kMaxActors; ++i)
                if (actors[i].used && actors[i].core.alive && distanceTo(s.box, actors[i].core.pos) < girth(i)) {
                    vec2 d = actors[i].core.pos - s.box.pos;
                    float len = glm::length(d);
                    hit(i, s.owner, p, gd.stormWall.damageScale, len > 0.01f ? d / len : vec2(1, 0), 1.5f, kDt);
                }
        } else if (s.kind == StructureKind::SolidWall && s.life <= 0 && !wallExtras(s.spell).empty()) s.health = 0; // its time is up: that breaks it too
    }
    m_cause = {};
    std::erase_if(structures, [](const Structure& s) { return s.life <= 0 && s.health > 0; });
    removeDeadStructures();
}

void World::stepStorm(Storm& s) {
    auto inside = [&](float radius, auto&& f) { // f: id, direction to the middle, distance
        for (u8 i = 0; i < kMaxActors; ++i) {
            const Actor& a = actors[i];
            if (!a.used || !a.core.alive) continue;
            const vec2 d = s.pos - a.core.pos;
            if (const float len = glm::length(d); len <= radius) f(i, len > 0.01f ? d / len : vec2(0), len);
        }
    };
    ElementSet spell;
    switch (s.kind) {
    case Magick::MeteorStorm: {
        const auto& M = gd.meteor;
        s.next -= kDt;
        if (s.next <= 0 && s.left > 0) {
            s.next += M.interval;
            std::uniform_real_distribution<float> u(0, 1);
            float a = u(m_rng) * 2 * kPi, r = std::sqrt(u(m_rng)) * M.radius;
            vec2 at = s.pos + dirFromAngle(a) * r;
            arena.clampInside(at, 0);
            meteors.push_back({s.owner, at, M.fallTime, s.cause});
            emit(EventType::MeteorFall, s.owner, at).a = M.fallTime;
        }
        break;
    }
    case Magick::Thunderbolt:
        if (s.left > 0) break;
        emit(EventType::MagickHit, s.owner, s.pos).a = gd.thunderbolt.radius;
        events.back().value = u16(s.kind);
        blast(s.pos, gd.thunderbolt.radius, s.owner, payload(s.cause.spell), gd.thunderbolt.damageScale, 0, true);
        break;
    case Magick::Blizzard:
        spell.add(Element::Cold);
        inside(gd.blizzard.radius, [&](u8 i, vec2 dir, float) { hit(i, s.owner, payload(spell), gd.blizzard.damageScale, -dir, 0, kDt); });
        break;
    case Magick::Rain:
        spell.add(Element::Water);
        inside(gd.rain.radius, [&](u8 i, vec2, float) {
            if (actors[i].protect > 0 || friendlyPhase) return;
            hit(i, s.owner, payload(spell), 0, {0, 0}, 0, kDt); // makes Wet and puts out fire
            countHit(i, s.owner);
        });
        for (Structure& o : structures)
            if (glm::length(o.box.pos - s.pos) > gd.rain.radius) continue;
            else if (o.kind == StructureKind::StormWall || o.kind == StructureKind::Field) putOut(o, spell);
            else if (o.solid()) weaken(o, spell);
        break;
    case Magick::Vortex:
        inside(gd.vortex.radius, [&](u8 i, vec2 dir, float len) {
            if (actors[i].protect > 0 || friendlyPhase || sheltered(i) || !canReach(s.pos, actors[i].core.pos)) return;
            // Never faster than "pull". Whoever is being thrown out of it is slowed down bit by bit, not stopped at once
            vec2& push = actors[i].core.push;
            const float most = gd.vortex.pull, want = most * std::min(1.f, len), now = glm::dot(push, dir);
            if (now < want) push += dir * std::min(want - now, most * 0.25f);
            rememberHit(i, s.owner);
            countHit(i, s.owner);
        });
        if (s.left > 0) break;
        emit(EventType::MagickHit, s.owner, s.pos).a = gd.vortex.blastRadius;
        events.back().value = u16(s.kind);
        blast(s.pos, gd.vortex.blastRadius, s.owner, payload(s.cause.spell), gd.vortex.damageScale, 0, true);
        break;
    case Magick::Sanctuary:
        spell.add(Element::Life);
        inside(gd.sanctuary.radius, [&](u8 i, vec2, float) {
            if (!friends(s.owner, i)) return;
            Actor& a = actors[i];
            a.burn = a.frost = a.core.chill = a.core.freeze = 0; // what they brought along
            hit(i, s.owner, payload(spell), gd.sanctuary.healScale, {0, 0}, 0, kDt);
        });
        break;
    default: break;
    }
}

void World::stepStorms() {
    for (Storm& s : storms) {
        s.left -= kDt;
        m_cause = s.cause;
        stepStorm(s);
    }
    m_cause = {};
    removeDeadStructures();
    std::erase_if(storms, [](const Storm& s) { return s.left <= 0; });

    ElementSet spell;
    spell.add(Element::Fire);
    spell.add(Element::Earth);
    std::vector<Meteor> landed;
    for (Meteor& m : meteors)
        if ((m.fall -= kDt) <= 0) landed.push_back(m);
    std::erase_if(meteors, [](const Meteor& m) { return m.fall <= 0; });
    for (const Meteor& m : landed) {
        emit(EventType::MeteorHit, m.owner, m.pos).a = gd.meteor.blastRadius;
        m_cause = m.cause;
        blast(m.pos, gd.meteor.blastRadius, m.owner, payload(spell), gd.meteor.damageScale, 0.6f, true);
        removeDeadStructures();
    }
    m_cause = {};
}

// Dummies use the same rules as players. Standing ones only get pushed around.
void World::stepDummy(u8 id) {
    const InputCmd in = brains[size_t(id - kMaxPlayers)].think(*this, id, habits);
    if (habits.mode != DummyMode::Stand) return applyInput(id, in);
    std::vector<CastEvent> none;
    std::vector<Obb> walls = solidWalls();
    stepCore(actors[id].core, in, {gd, arena, walls, {}}, none);
}

void World::stepActor(u8 id) {
    Actor& a = actors[id];
    a.history[tick % a.history.size()] = a.core.pos;
    if (!a.core.alive) {
        a.deadTime += kDt;
        return;
    }
    if (a.dummy && !a.rival && a.foe == Foe::None) {
        stepDummy(id);
        if (a.sinceHit > gd.sandbox.dummyRegenDelay && habits.mode != DummyMode::Fight) a.health = std::min(gd.sandbox.dummyHealth, a.health + gd.sandbox.dummyRegen * kDt);
    }
    if (a.core.fell) {
        kill(id, kNoActor, DeathFell);
        m_reflected = false;
        return;
    }
    tickCoreStatus(a.core);
    a.protect = approach(a.protect, kDt);
    a.wet = approach(a.wet, kDt);
    a.freezeImmune = approach(a.freezeImmune, kDt);
    if (!arena.water.empty() && arena.inWater(a.core.pos)) {
        a.burn = 0;
        if (resistance(id, Element::Water) <= 0) a.wet = gd.wet.duration;
    }
    a.thaw = approach(a.thaw, kDt);
    if (a.wet <= 0 || a.thaw <= 0) a.frost = 0;
    a.lastHitAge += kDt;
    a.lastEnemyAge += kDt;
    a.sinceHit += kDt;
    if ((a.resistTime = approach(a.resistTime, kDt)) <= 0) a.resistMask = 0;
    if (a.regenTime > 0) {
        heal(id, a.regen * std::min(kDt, a.regenTime));
        a.regenTime = approach(a.regenTime, kDt);
    }
    if (a.burn > 0) {
        a.burn = approach(a.burn, kDt);
        float amount = gd.burning.dps * kDt * (1 - resistance(id, Element::Fire)) * might(id, a.burnSource);
        if (a.protect <= 0 && !friendlyPhase && a.health - amount <= 0) {
            ElementSet fire;
            fire.add(Element::Fire);
            emitHit(id, a.burnSource, amount, {0, 0}, 0, fire, HitLethal | HitSustained);
        }
        m_reflected = a.burnReflected;
        m_cause = a.burnCause;
        m_burning = true;
        damage(id, a.burnSource, amount);
        m_reflected = m_burning = false;
        m_cause = {};
    }
    if (a.core.alive && tick % 12 == id % 12) { // batch damage numbers to 5 per second
        if (a.sustained.damage > 0.3f) {
            const auto& s = a.sustained;
            emitHit(id, s.by, s.damage, s.dir, 0, s.elems, HitSustained);
            a.sustained = {};
        }
        flushDamage(id);
        if (a.shownHeal >= 0.5f) {
            emit(EventType::Heal, id, a.core.pos).value = u16(std::min(a.shownHeal * 10, 60000.f));
            a.shownHeal = 0;
        }
    }
}

void World::step() {
    ++tick;
    for (u8 i = 0; i < kMaxActors; ++i)
        if (actors[i].used && (actors[i].core.cast == CastState::Beam || actors[i].core.cast == CastState::Spray)) sustain(i);
    removeDeadStructures();
    stepProjectiles();
    stepStructures();
    stepStorms();
    for (u8 i = 0; i < kMaxActors; ++i)
        if (actors[i].used) {
            stepActor(i);
            if (actors[i].left && actors[i].deadTime > kBodyStays) removeActor(i);
        }
    structures.insert(structures.end(), m_bombs.begin(), m_bombs.end());
    m_bombs.clear();
}

} // namespace wz
