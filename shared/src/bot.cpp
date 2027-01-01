#include "bot.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace wz {

using enum Element;

static constexpr float kRemember = 5;   // seconds that a wizard out of sight is still looked for
static constexpr float kFar = 1e9f;
static constexpr float kHabitFades = 8; // seconds in which they forget what somebody has cast
static constexpr float kLearns = 3;     // seconds of somebody casting after which they know mostly that about them
static constexpr float kAhead = 5;      // seconds that count when they think about what protecting themselves would save
static constexpr float kAimed = 0.35f, kElsewhere = 0.5f; // radians in which somebody looks at them, and how likely those who do not are to turn to them
static constexpr float kUnknown = 12; // health per second that somebody takes of whom they do not know what comes next. Only a wall helps against that
static constexpr float kCareHurt = 1.5f; // what a health saved is worth to somebody badly hurt. In good health as much as one taken from an enemy
static constexpr float kFleeWorth = 0.1f; // how much a place to stand on loses for each health per second that it would cost there
// What protecting oneself is worth, in health like everything else. Settled in matches against bots without it: more care costs them wins
static constexpr float kCoverHealth = 60, kCoverSpan = 25; // below the first they want to be out of sight, more and more over the second
static constexpr float kWallWorth = 0.3f; // a wall ends the fight for both sides. What it saves counts this much in good health, and in full when they want to be out of sight
static constexpr float kWallPause = 8;
static constexpr float kWaterWorth = 1.5f; // of the damage by fire that it saves
static constexpr float kHealUrgency = 2.9f; // how much more than the health it gives healing is worth to somebody who is badly hurt
static constexpr float kFreezeWorth = 28;  // health that being frozen costs, about
static constexpr float kBreaksSoon = 1.5f; // seconds before the end of a wall in which they step away from it
// Capture: whether to go onto a point. Odds are how much stronger the enemies there would be, in wizards. Settled in uneven matches, one to three against four
static constexpr float kThere = 8, kAway = 12;  // whoever is this close to a point counts in full, and from the second on not at all
static constexpr float kOddsWorth = 12;         // what each wizard they would be outnumbered by takes from the value of a point
static constexpr float kAboutEven = 0.25f;      // odds up to which a contested point is worth the most
static constexpr float kChoose = 80;            // seconds between two choices, about, as long as nothing happens. Choosing often lets the larger team take everything
static constexpr float kCareful = 0.2f, kCarefulMore = 1.4f; // how likely they are careful about a point: at least, and with "choice" of the level
static constexpr float kRiskScore = 0.85f, kRiskTime = 30, kRiskOdds = 0.2f; // nearly lost: the enemy has this share of the score, or leads with this many seconds left. Then odds count this much
static constexpr float kWaitFrom = 0.75f, kEnterAt = 0;  // odds from which they stay outside, and at which they step in
static constexpr float kWaitTime = 8, kShunTime = 10;    // seconds until they give up on a point, and for how long
static constexpr float kWaitNear = 8, kWaitFar = 9, kWaitRoom = 2.5f; // how far from the point they wait, and the room they have there
static constexpr float kRetreatFrom = 1;        // odds from which they leave a point they are on
static constexpr float kRetreatHealth = 35, kHurtOdds = 0.5f; // or with less health than this, but then the odds have to be this bad: a duel is worth finishing
static constexpr float kRetreatUntil = 65, kRetreatTime = 5;  // health with which they come back, and seconds after which they do anyway
static constexpr float kNearlyOurs = 1;         // a point that is taken in this many seconds is worth staying for

// ---------------------------------------------------------------- seeing

void Eyes::look(const World& w) {
    Sight& s = m_sights[size_t(m_count++ % kKept)];
    s.tick = w.tick;
    for (size_t i = 0; i < w.actors.size(); ++i) {
        const Actor& a = w.actors[i];
        Sight::Wizard& o = s.wizards[i];
        o = {};
        if (!a.used) continue;
        o.here = a.core.alive && !a.left;
        o.team = a.team;
        o.pos = a.core.pos;
        o.vel = a.core.vel + a.core.push;
        o.facing = a.core.facing;
        o.health = a.health;
        o.castTime = a.core.castTime;
        o.resist = a.resistMask;
        o.wet = a.wet > 0, o.frozen = a.core.freeze > 0, o.chilled = a.core.chill > 0, o.burning = a.burn > 0, o.safe = a.protect > 0, o.frost = a.frost;
        o.cast = a.core.cast;
        o.queue = a.core.queue, o.spell = a.core.spell;
    }
    s.things.clear();
    for (const Structure& t : w.structures) s.things.push_back({t.kind, t.spell, t.box, t.owner, t.kind == StructureKind::SolidWall && (t.life < kBreaksSoon || t.health < 0.5f * w.gd.solidWall.health)});
    s.shots.clear();
    for (const Projectile& p : w.projectiles) s.shots.push_back({p.id, p.owner, p.pos, p.vel, p.radius});
    s.zones.clear();
    for (const Storm& z : w.storms) {
        const float r = z.kind == Magick::MeteorStorm ? w.gd.meteor.radius + w.gd.meteor.blastRadius * 0.6f : z.kind == Magick::Thunderbolt ? w.gd.thunderbolt.radius : z.kind == Magick::Blizzard ? w.gd.blizzard.radius
                      : z.kind == Magick::Vortex ? w.gd.vortex.radius : z.kind == Magick::Rain ? w.gd.rain.radius : w.gd.sanctuary.radius;
        s.zones.push_back({z.kind, z.pos, r, z.owner});
    }
    for (const Meteor& m : w.meteors) s.zones.push_back({Magick::MeteorStorm, m.pos, w.gd.meteor.blastRadius, m.owner});
}

bool onScreen(vec2 from, vec2 place, float margin) {
    static const glm::vec3 view = groundInView(kCameraDistance);
    const vec2 d = place - from;
    return std::abs(d.x) <= view.x + margin && d.y >= -view.y - margin && d.y <= view.z + margin;
}

MagickSet botMagicks(u32 seed, int slots) {
    std::vector<Magick> all{Magick::Haste, Magick::MeteorStorm, Magick::FrostNova, Magick::Thunderbolt, Magick::Blizzard, Magick::Vortex, Magick::Earthquake, Magick::Sanctuary};
    MagickSet set = 0;
    for (int i = 0; i < slots && !all.empty(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        const size_t k = (seed >> 12) % all.size();
        set |= magickBit(all[k]);
        all.erase(all.begin() + long(k));
    }
    return set;
}

// Every mix that hurts, with the keys that make it. Water and Cold melt into Ice, so a mix may need more keys than it has elements
struct Mix { ElementSet spell; std::array<Element, 2 * kQueueSize> keys{}; int n = 0; };
static const std::vector<Mix>& mixes() {
    static const std::vector<Mix> all = [] {
        std::vector<Mix> v;
        const Element parts[] = {Water, Cold, Lightning, Arcane, Earth, Fire, Steam, Ice};
        auto add = [&](std::initializer_list<Element> l) {
            Mix m;
            ElementSet want;
            for (Element e : l) {
                want.add(e);
                if (e == Steam || e == Ice) m.keys[size_t(m.n++)] = Water, m.keys[size_t(m.n++)] = e == Steam ? Fire : Cold;
                else m.keys[size_t(m.n++)] = e;
            }
            for (int i = 0; i < m.n; ++i) pushElement(m.spell, m.keys[size_t(i)]);
            if (sameElements(m.spell, want) && std::none_of(v.begin(), v.end(), [&](const Mix& o) { return sameElements(o.spell, want); })) v.push_back(m);
        };
        for (Element a : parts) {
            add({a});
            for (Element b : parts) {
                add({a, b});
                for (Element c : parts) add({a, b, c});
            }
        }
        return v;
    }();
    return all;
}

float Bot::random(float from, float to) {
    m_rng ^= m_rng << 13, m_rng ^= m_rng >> 17, m_rng ^= m_rng << 5;
    return from + (to - from) * float(m_rng >> 8) / float(1 << 24);
}

bool Bot::hostile(const Scene& c, u8 id) const { return id != c.self && !(allies(c) && c.s.wizards[id].team == c.me.team); }
bool Bot::inSight(const Scene& c, u8 id) const { return m_known[id].known && m_known[id].tick == c.s.tick; }

vec2 Bot::guess(const Scene& c, u8 id, float ahead) const {
    const Known& k = m_known[id];
    const float late = std::min(float(c.w.tick - k.tick) * kDt, 0.7f);
    vec2 p = k.w.pos + k.w.vel * ((late + ahead) * c.skill.lead);
    c.w.arena.clampInside(p, 0.6f);
    return p;
}

// What a player would see too: on the screen, and in the mist no further than it lets them
static bool visible(const World& w, vec2 from, vec2 place, float margin = 0) { return onScreen(from, place, margin) && (w.sight <= 0 || glm::length(place - from) <= w.sight + margin); }

void Bot::remember(const Scene& c) {
    const vec2 from = c.s.wizards[c.self].pos; // where the picture was then
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (i == c.self) continue;
        const Sight::Wizard& o = c.s.wizards[i];
        Known& k = m_known[i];
        if (!o.here) k.known = false; // everyone is told
        else if (visible(c.w, from, o.pos)) k = {true, o, c.s.tick};
        else if (k.known && (c.s.tick > k.tick + u32(kRemember * kTickRate) || visible(c.w, from, k.w.pos, -2))) k.known = false; // not there any more
    }
    m_walls.clear(), m_ownWalls.clear();
    m_barriers.clear(), m_ownBarriers.clear();
    m_danger.clear();
    auto stands = [&](StructureKind kind, const Obb& box, bool own) {
        if (kind == StructureKind::SolidWall) m_walls.push_back(box), m_ownWalls.push_back(own);
        else if (kind == StructureKind::Barrier) m_barriers.push_back(box), m_ownBarriers.push_back(own);
    };
    for (const Structure& t : c.w.structures) // they know what they have just raised without having to see it
        if (t.owner == c.self && t.life > c.w.gd.structure(t.kind).duration - c.skill.reaction) stands(t.kind, t.box, true);
    for (const Sight::Thing& t : c.s.things) {
        if (!visible(c.w, from, t.box.pos, 2)) continue;
        stands(t.kind, t.box, t.owner == c.self);
        if (t.kind == StructureKind::SolidWall) {
            if (const ElementSet out = wallExtras(t.spell); t.breaking && !out.empty() && !out.has(Life)) m_danger.push_back({t.box.pos, c.w.gd.breaking.radius + 0.6f, 5});
        } else if (t.kind == StructureKind::Mine) {
            if (mineElement(t.spell) != Life) m_danger.push_back({t.box.pos, c.w.gd.mineType(t.spell).triggerRadius + 0.5f, 25});
        } else if (t.kind == StructureKind::Field) m_danger.push_back({t.box.pos, t.box.half.x + 0.4f, 5});
        else if (t.kind == StructureKind::StormWall)
            for (float x = -t.box.half.x; x <= t.box.half.x; x += 1) m_danger.push_back({t.box.pos + dirFromAngle(t.box.angle) * x, 1.3f, 8});
    }
    for (const Sight::Zone& z : c.s.zones)
        if (visible(c.w, from, z.pos, z.radius) && z.kind != Magick::Sanctuary && z.kind != Magick::Rain) m_danger.push_back({z.pos, z.radius + 0.6f, 6});
}

// ---------------------------------------------------------------- staying alive

void Bot::notice(const Scene& c) {
    for (Habit& h : m_habits) h.fresh = std::max(0.f, h.fresh - kDt / kHabitFades);
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (i == c.self || !inSight(c, i)) continue;
        const Sight::Wizard& o = m_known[i].w;
        const ElementSet& spell = o.cast != CastState::None ? o.spell : o.queue; // above their head, for everyone to see
        if (spell.empty() || spell.has(Shield) || spell.count(Life) == spell.n) continue;
        Habit& h = m_habits[i];
        for (int k = 0; k < kElementCount; ++k) {
            const float share = float(spell.count(Element(k))) / float(spell.n);
            h.mix[size_t(k)] = h.fresh <= 0 ? share : glm::mix(h.mix[size_t(k)], share, kDt / kLearns);
        }
        if (spell.n >= h.spell.n || h.fresh < 0.8f || o.cast != CastState::None) h.spell = spell, h.fresh = 1; // not while they are only beginning to put it together
    }
}

Sight::Wizard Bot::mine(const Scene& c) const {
    Sight::Wizard o;
    o.here = true, o.team = c.me.team, o.pos = c.pos, o.health = c.me.health, o.resist = c.me.resistMask;
    o.wet = c.me.wet > 0, o.frozen = c.me.core.freeze > 0, o.frost = c.me.frost;
    return o;
}

// The one picture of what the others can do that everything else follows from: where to stand, and what protection is worth
std::vector<Bot::Threat> Bot::threats(const Scene& c, vec2 at, std::span<const Obb> barriers, std::span<const Obb> walls) const {
    const GameData& gd = c.w.gd;
    std::vector<Threat> all;
    int friends = 0; // whom they could mean instead
    for (u8 i = 0; i < kMaxActors; ++i) friends += i != c.self && !hostile(c, i) && inSight(c, i);
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (i == c.self || !inSight(c, i)) continue;
        const Sight::Wizard& o = m_known[i].w;
        const bool casting = o.cast != CastState::None;
        const ElementSet& s = m_habits[i].spell;
        const vec2 foe = guess(c, i), to = at - foe;
        const float far = glm::length(to);
        float here = 1;
        if (far > 1 && std::abs(wrapAngle(angleOf(c.pos - foe) - o.facing)) > kAimed) here = hostile(c, i) ? kElsewhere / float(1 + friends) : 0.f; // nobody can attack everybody at once
        else if (!hostile(c, i) && !casting) here = 0; // friends do it only by accident
        if (here <= 0 || !pathClear(foe, at, c.w.arena, walls)) continue;
        const float sure = here * m_habits[i].fresh;
        if (!casting && hostile(c, i) && here > sure) all.push_back({i, {}, Form::None, kUnknown * (here - sure), 0, 0});
        if (sure <= 0) continue;
        const Form form = forwardForm(s);
        if ((form == Form::Beam || form == Form::Spray) && !pathClear(foe, at, c.w.arena, barriers)) continue;
        float steady = 0;
        for (int k = 0; k < kElementCount; ++k) steady += std::min(m_habits[i].mix[size_t(k)], float(s.count(Element(k))) / float(s.n));
        auto reaches = [&](float range) { return 1 - glm::smoothstep(range, range + 2, far); }; // they come closer
        auto add = [&](const ElementSet& part, float scale) { if (scale > 0 && !part.empty()) all.push_back({i, part, form, scale * sure, sure, steady}); };
        const float pause = gd.castCooldown + 0.4f; // and the time for the elements
        switch (form) {
        case Form::Spray: add(s, gd.spray.damageScale * reaches(gd.sprayRange(s) + gd.wizard.radius)); break;
        case Form::Beam: add(s, gd.beam.damageScale * 0.75f * reaches(gd.beam.range)); break;
        case Form::Lightning: add(s, gd.lightning.damageScale / pause * reaches(gd.lightning.range)); break;
        case Form::Projectile: {
            const bool rock = s.has(Earth);
            const float charge = rock ? gd.rock.chargeTime : gd.shards.chargeTime;
            const float hits = std::max(0.25f, 1 - far / 20) / (charge + (casting ? 0.f : pause)); // one that is about to come counts for more
            if (rock) { add(s, gd.rock.damageScaleMax * hits); break; }
            ElementSet ice, rest;
            for (int k = 0; k < s.n; ++k) (s.e[size_t(k)] == Ice ? ice : rest).add(s.e[size_t(k)]);
            const float share = std::min(1.f, 2 * std::asin(std::min(1.f, 0.8f / std::max(far, 0.8f))) / gd.shards.spreadMin) * gd.shards.damageScaleMax * hits; // of the shards
            add(ice, share * float(gd.shardCount(ice.n)) / gd.stack(ice.n));
            add(rest, share * float(gd.shardCount(ice.n)) * gd.shardShare(ice.n));
            break;
        }
        default: break;
        }
    }
    return all;
}
std::vector<Bot::Threat> Bot::threats(const Scene& c, vec2 at) const { return threats(c, at, m_barriers, m_walls); }

float Bot::danger(const Scene& c, const std::vector<Threat>& all, const Sight::Wizard& who) const {
    float sum = 0;
    for (const Threat& t : all) {
        if (t.form == Form::None) sum += t.scale;
        sum += harm(c, t.spell, who, true, t.scale);
        if (who.wet && !who.frozen && t.spell.has(Cold) && !t.spell.has(Fire) && c.me.freezeImmune <= 0 && c.w.gd.wardShare(who.resist, Cold) <= 0) sum += kFreezeWorth / kAhead * t.sure;
    }
    return sum;
}

// Steps out of the way of rocks, shards, beams and sprays. Everything that takes longer is weighed with the spells
void Bot::watchOut(const Scene& c) {
    m_dodging = std::max(0.f, m_dodging - kDt);
    m_walled = std::max(0.f, m_walled - kDt);
    notice(c);
    const vec2 from = c.s.wizards[c.self].pos;
    const float late = float(c.w.tick - c.s.tick) * kDt;
    auto step = [&](vec2 threat, vec2 source, u32 id, bool shot) {
        if (m_dodging > 0 || std::find(m_judged.begin(), m_judged.end(), id) != m_judged.end()) return;
        m_judged[m_nextJudged++ % m_judged.size()] = id;
        if (!chance(c.skill.dodge)) return;
        vec2 side{-threat.y, threat.x};
        if (glm::dot(side, c.pos - source) < 0) side = -side; // to the side one is on already
        for (vec2 d : {side, -side})
            if (c.nav.straight(c.pos, c.pos + d * 2.2f, m_danger, m_walls)) {
                m_dodge = d;
                m_dodging = 0.38f;
                m_dodgeShot = shot;
                return;
            }
    };
    for (const Sight::Shot& p : c.s.shots) {
        if (p.owner == c.self || !visible(c.w, from, p.pos)) continue;
        const float speed = glm::length(p.vel);
        if (speed < 1) continue;
        const vec2 d = p.vel / speed, at = p.pos + p.vel * late, to = c.pos - at;
        const float along = glm::dot(to, d);
        if (along > 0 && along < speed * 0.7f && std::abs(cross2(d, to)) < p.radius + 1.0f) step(d, at, u32(p.id) + 1, true);
    }
    for (u8 i = 0; i < kMaxActors; ++i) {
        const Sight::Wizard& o = c.s.wizards[i];
        if (i == c.self || !o.here || !inSight(c, i) || (o.cast != CastState::Beam && o.cast != CastState::Spray)) continue;
        if (o.spell.count(Life) == o.spell.n) continue;
        const vec2 to = c.pos - o.pos;
        const float len = glm::length(to), reach = o.cast == CastState::Beam ? c.w.gd.beam.range : c.w.gd.sprayRange(o.spell) + 1;
        if (len > reach || std::abs(wrapAngle(angleOf(to) - o.facing)) > (o.cast == CastState::Beam ? 0.12f + 0.7f / std::max(len, 1.f) : c.w.gd.spray.cone / 2 + 0.15f)) continue;
        step(dirFromAngle(o.facing), o.pos, u32(100000 + int(i)) + u32(std::max(0.f, float(c.s.tick) - o.castTime * kTickRate) / 30) * 16, false);
    }
}

// ---------------------------------------------------------------- whom to fight

u8 Bot::pickTarget(const Scene& c) {
    u8 best = kNoActor;
    float most = -kFar;
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (!m_known[i].known || !hostile(c, i) || !inSight(c, i)) continue;
        const Sight::Wizard& o = m_known[i].w;
        const float d = glm::length(guess(c, i) - c.pos);
        float v = -d - 0.06f * std::min(o.health, 100.f) * c.skill.choice;
        if (clear(c, c.pos, o.pos)) v += 6;
        if (o.safe) v -= 10;
        if (i == m_target) v += 3; // no change of mind without a reason
        if (v > most) most = v, best = i;
    }
    return best;
}

bool Bot::clear(const Scene& c, vec2 from, vec2 to) const { return pathClear(from, to, c.w.arena, m_walls); }

bool Bot::friendInWay(const Scene& c, vec2 to, float width) const {
    const vec2 d = to - c.pos;
    const float len = glm::length(d);
    if (!allies(c) || len < 0.1f) return false;
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (i == c.self || hostile(c, i) || !inSight(c, i)) continue;
        const vec2 x = guess(c, i) - c.pos;
        const float along = glm::dot(x, d / len);
        if (along > 0 && along < len + 2.5f && std::abs(cross2(d / len, x)) < width) return true;
    }
    return false;
}

bool Bot::wouldHitFriend(const Scene& c, const Plan& p, vec2 at) const {
    if (!allies(c) || p.friendly) return false;
    auto near = [&](vec2 middle, float r) {
        for (u8 i = 0; i < kMaxActors; ++i)
            if (i != c.self && !hostile(c, i) && inSight(c, i) && glm::length(guess(c, i) - middle) < r) return true;
        return false;
    };
    const GameData& gd = c.w.gd;
    if (p.button == BtnSelf) return !p.spell.has(Shield) && p.spell.count(Life) < p.spell.n && near(c.pos, gd.area.radius + 0.6f);
    if (p.button == BtnMagick) switch (gd.findMagick(p.spell)) {
        case Magick::MeteorStorm: return near(at, gd.meteor.radius + 1.2f);
        case Magick::Thunderbolt: return near(at, gd.thunderbolt.radius + 1);
        case Magick::Blizzard: return near(at, gd.blizzard.radius);
        case Magick::Vortex: return near(at, gd.vortex.radius);
        case Magick::FrostNova: return near(c.pos, gd.nova.radius + 0.6f);
        case Magick::Earthquake: return near(c.pos, gd.earthquake.radius + 0.6f);
        default: return false;
        }
    switch (forwardForm(p.spell)) {
    case Form::Barrier: return false;
    case Form::Spray: return friendInWay(c, c.pos + glm::normalize(at - c.pos + vec2(1e-4f, 0)) * gd.sprayRange(p.spell), 1.8f);
    case Form::Lightning: return friendInWay(c, at, 2.f) || near(at, gd.lightning.jumpRange);
    case Form::Projectile: return friendInWay(c, at, p.spell.has(Earth) ? 1.3f : 2.2f);
    default: return friendInWay(c, at, 1.1f);
    }
}

// ---------------------------------------------------------------- choosing a spell

// What a spell takes from this wizard, as far as one can tell by looking at them. clever: uses what is on them
float Bot::harm(const Scene& c, const ElementSet& s, const Sight::Wizard& t, bool clever, float scale) const {
    const GameData& gd = c.w.gd;
    float sum = 0;
    for (int i = 0; i < kElementCount; ++i) {
        const Element e = Element(i);
        float d = gd.elements[size_t(i)].damage * gd.stack(s.count(e));
        if (clever) {
            d *= 1 - gd.wardShare(t.resist, e);
            if (e == Lightning && t.wet && !s.has(Fire)) d *= gd.wet.lightningMultiplier;
            if (e == Earth && t.frozen) d *= gd.frozen.earthMultiplier;
        }
        sum += d;
    }
    return sum * scale;
}

// amount: health it is worth. The best one per second wins, more or less, depending on how well they play
void Bot::consider(const Scene& c, Plan p, float amount, float time, Plan& best) {
    if (amount <= 0) return;
    p.amount = amount, p.time = time;
    p.value = amount / (time + float(p.n) * c.skill.pressTime + 0.15f) * random(c.skill.choice, 1);
    if (p.value > best.value) best = p;
}

static bool gapBehind(const Arena& a, vec2 at, vec2 dir, float far) {
    if (a.gaps.empty()) return false;
    for (float d = 0.6f; d <= far; d += 0.4f)
        if (a.overGap(at + dir * d)) return true;
    return false;
}

void Bot::attacks(const Scene& c, Plan& best) {
    const GameData& gd = c.w.gd;
    const Sight::Wizard& t = m_known[m_target].w;
    const vec2 at = guess(c, m_target);
    const float far = std::max(0.3f, glm::length(at - c.pos)), left = t.health + 12;
    const vec2 dir = (at - c.pos) / far;
    const bool clever = chance(c.skill.combos), open = clear(c, c.pos, at);
    const float moving = std::min(1.f, glm::length(t.vel) / gd.wizard.moveSpeed) * (t.frozen ? 0.f : 1.f);
    const bool edge = clever && gapBehind(c.w.arena, at, dir, 3.2f);
    const bool mirror = barrierBetween(c, at + dir); // sends beams back
    auto guarded = [&](Element e) { return gd.wardShare(t.resist, e) > 0; };
    const bool freezes = clever && t.wet && !t.frozen && !guarded(Cold);
    // One that would hurt themselves when a spray sets it off
    const bool mined = std::any_of(c.s.things.begin(), c.s.things.end(), [&](const Sight::Thing& w) {
        const vec2 to = w.box.pos - c.pos;
        return w.kind == StructureKind::Mine && mineElement(w.spell) != Life && glm::length(to) < gd.mineType(w.spell).blastRadius + gd.wizard.radius && std::abs(wrapAngle(angleOf(to) - angleOf(dir))) < gd.spray.cone / 2 + 0.15f;
    });
    auto after = [&](const ElementSet& s, float frost) { // what stays on them is worth something too. frost: how much of it this brings
        float v = 0;
        if (s.has(Fire) && !t.wet && !guarded(Fire)) v += gd.burning.dps * gd.burning.duration * (t.burning ? 0.15f : 0.6f);
        if (freezes && s.has(Cold) && !s.has(Fire)) v += t.frost + frost > 0.99f ? kFreezeWorth : 0.4f * kFreezeWorth;
        else if (s.has(Cold) && !guarded(Cold)) v += 3;
        if (clever && ((s.has(Water) && !guarded(Water)) || (s.has(Steam) && !guarded(Steam))) && !t.wet) v += 14;
        return v;
    };
    int close = 0;
    for (u8 i = 0; i < kMaxActors; ++i) close += hostile(c, i) && inSight(c, i) && glm::length(guess(c, i) - c.pos) < gd.area.radius;

    for (const Mix& m : mixes()) {
        if (m.spell.n > c.skill.elements) continue;
        Plan p;
        p.keys = m.keys, p.n = m.n, p.spell = m.spell, p.target = m_target;
        const float push = edge ? (m.spell.count(Water) ? 22.f : 0.f) + (m.spell.count(Earth) ? 26.f : 0.f) : 0.f;
        if (close > 0) {
            Plan a = p;
            a.button = BtnSelf;
            if (!wouldHitFriend(c, a, at)) consider(c, a, float(close) * (std::min(left, harm(c, m.spell, t, clever, gd.area.damageScale * 0.75f)) + after(m.spell, gd.frozen.hitShare)) + (far < gd.area.radius ? push : 0), gd.self.cooldown, best);
        }
        if (!open) continue;
        p.button = BtnCast;
        float amount = 0, time = gd.castCooldown, frost = gd.frozen.hitShare;
        switch (forwardForm(m.spell)) {
        case Form::Projectile: {
            const bool rock = m.spell.has(Earth);
            const float charge = rock ? (far > 9 ? 1.f : random(0.35f, 1.f)) : random(0.4f, 1.f), full = rock ? gd.rock.chargeTime : gd.shards.chargeTime;
            p.hold = charge * full;
            p.flight = rock ? glm::mix(gd.rock.speedMin, gd.rock.speedMax, charge) : glm::mix(gd.shards.speedMin, gd.shards.speedMax, charge);
            const float reach = p.flight * (rock ? gd.rock.lifetime : gd.shards.lifetime);
            if (far > std::min(reach, 17.f)) continue;
            if (rock) amount = harm(c, m.spell, t, clever, glm::mix(gd.rock.damageScaleMin, gd.rock.damageScaleMax, charge)) * std::max(0.12f, 1 - 1.1f * moving * far / p.flight);
            else {
                const float spread = glm::mix(gd.shards.spreadMax, gd.shards.spreadMin, charge), wide = 2 * std::asin(std::min(1.f, 0.8f / far));
                const float count = float(gd.shardCount(m.spell.count(Ice))), hits = std::max(1.f, count * std::min(1.f, wide / spread));
                float each = gd.elements[size_t(Ice)].damage;
                ElementSet extra;
                for (int i = 0; i < m.spell.n; ++i)
                    if (m.spell.e[size_t(i)] != Ice) extra.add(m.spell.e[size_t(i)]);
                each += harm(c, extra, t, clever, gd.shardShare(m.spell.count(Ice)));
                frost = gd.frozen.hitShare * hits / count;
                amount = hits * each * glm::mix(gd.shards.damageScaleMin, gd.shards.damageScaleMax, charge) * (1 - 0.5f * moving * far / p.flight);
            }
            if (rock && charge >= gd.rock.heavyCharge) amount += push;
            time += p.hold;
            break;
        }
        case Form::Beam: {
            if (mirror && c.skill.choice > 0.3f) continue;
            if (far > gd.beam.range - 1) continue;
            p.hold = random(0.9f, 1.8f);
            // Longer as long as it hits, see act(). With a steady hand it is on somebody three quarters of the time, whether they run or not (measured).
            // Close up it costs up to twice the health that it does from beyond the reach of lightning: a beam makes slow
            const float rate = harm(c, m.spell, t, clever, gd.beam.damageScale) * 0.75f * glm::mix(0.8f, 1.f, glm::smoothstep(6.f, gd.lightning.range, far));
            const float held = std::min(glm::mix(p.hold, gd.beam.maxDuration, 0.4f), std::max(0.3f, left / std::max(rate, 1.f)));
            amount = rate * held;
            time += held, frost = 0.75f * held / gd.frozen.buildUp;
            break;
        }
        case Form::Lightning:
            if (far > gd.lightning.range) continue;
            p.hold = 0.04f;
            amount = harm(c, m.spell, t, clever, gd.lightning.damageScale);
            break;
        case Form::Spray:
            if (mirror || mined || far > gd.sprayRange(m.spell) - 0.5f) continue;
            p.hold = random(0.6f, 1.3f);
            if (freezes && m.spell.has(Cold)) p.hold = std::max(p.hold, 1.25f * (1 - t.frost) * gd.frozen.buildUp); // until they are frozen
            frost = 0.8f * p.hold / gd.frozen.buildUp;
            amount = harm(c, m.spell, t, clever, gd.spray.damageScale) * p.hold * (0.9f - 0.2f * moving);
            if (m.spell.has(Water)) amount += push;
            time += p.hold;
            break;
        default: continue;
        }
        if (wouldHitFriend(c, p, at)) continue;
        consider(c, p, std::min(left, amount) + after(m.spell, frost), time, best);
    }
}

void Bot::magicks(const Scene& c, Plan& best) {
    const GameData& gd = c.w.gd;
    const vec2 at = guess(c, m_target, 0.4f);
    const float far = glm::length(at - c.pos);
    const Sight::Wizard& t = m_known[m_target].w;
    auto around = [&](vec2 p, float r) {
        int n = 0;
        for (u8 i = 0; i < kMaxActors; ++i) n += hostile(c, i) && inSight(c, i) && !m_known[i].w.safe && glm::length(guess(c, i, 0.4f) - p) < r;
        return float(n);
    };
    for (int i = 0; i < kMagickCount; ++i) {
        const Magick m = Magick(i);
        if (!hasMagick(c.me.core.magicks, m) || c.me.core.magickCd[size_t(i)] > 0) continue;
        Plan p;
        p.button = BtnMagick;
        p.spell = gd.magickElements[size_t(i)];
        p.n = p.spell.n;
        for (int k = 0; k < p.n; ++k) p.keys[size_t(k)] = p.spell.e[size_t(k)];
        p.target = m_target;
        float amount = 0;
        switch (m) {
        case Magick::MeteorStorm: if (far < gd.meteor.range && far > gd.meteor.radius + 1.5f) amount = 34 * around(at, gd.meteor.radius); break;
        case Magick::Thunderbolt: if (far < gd.thunderbolt.range && far > gd.thunderbolt.radius + 1.5f) amount = (t.wet ? 45.f : 30.f) * (t.frozen ? 1.6f : 1.f) * around(at, gd.thunderbolt.radius); break;
        case Magick::Blizzard: if (far < gd.blizzard.range && far > gd.blizzard.radius + 1) amount = 18 * around(at, gd.blizzard.radius) + (t.wet ? 20.f : 0.f); break;
        case Magick::Vortex: if (far < gd.vortex.range && far > gd.vortex.blastRadius + 2) amount = 20 * around(at, gd.vortex.radius); break;
        case Magick::FrostNova: // freezes only the wet
            for (u8 k = 0; k < kMaxActors; ++k)
                if (const Sight::Wizard& o = m_known[k].w; hostile(c, k) && inSight(c, k) && !o.safe && glm::length(guess(c, k, 0.4f) - c.pos) < gd.nova.radius)
                    amount += o.wet && !o.frozen && gd.wardShare(o.resist, Cold) <= 0 ? 17 + kFreezeWorth : 17.f;
            break;
        case Magick::Earthquake: amount = (gapBehind(c.w.arena, at, (at - c.pos) / std::max(far, 0.1f), 3.5f) ? 45.f : 16.f) * around(c.pos, gd.earthquake.radius - 1); break;
        case Magick::Sanctuary: if (c.me.health < 55) amount = 45; break;
        case Magick::Haste: if (far > 11) amount = 14; break;
        default: break;
        }
        if (amount > 0 && !wouldHitFriend(c, p, at)) consider(c, p, amount, gd.castCooldown, best);
    }
}

static float urgency(float health) { return glm::clamp((70 - health) / 35, 0.f, 1.f); } // more and more from 70 down to 35, where a single rock can be the end

float Bot::healing(const Scene& c, float health) const {
    const GameData& gd = c.w.gd;
    const float missing = gd.wizard.health - health;
    if (missing <= 12) return 0;
    const float gain = std::min(missing, gd.elements[size_t(Life)].heal * gd.stack(c.skill.elements));
    // Without anybody around there is time for it anyway.
    // It cannot keep up with somebody who hits all the time: then a wall, a step aside or striking back is better
    const float rate = gain / (gd.self.cooldown + float(c.skill.elements) * c.skill.pressTime + 0.15f);
    return gain * std::max(m_target != kNoActor ? 0.f : 1.f, kHealUrgency * urgency(health)) * rate / std::max(rate, m_losing);
}

float Bot::cover(const Scene& c) const {
    return glm::clamp((kCoverHealth - c.me.health) / kCoverSpan, 0.f, 1.f);
}

bool Bot::friendNeeds(const Scene& c, std::span<const Obb> walls, vec2 foe) const {
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (i == c.self || hostile(c, i) || !inSight(c, i)) continue;
        if (const vec2 at = guess(c, i); clear(c, at, foe) && !pathClear(at, foe, c.w.arena, walls)) return true;
    }
    return false;
}

// Everything here is worth the health it saves: the danger as it is less the danger as it would be, for as long as that lasts. It has to be worth
// more than an attack or healing. What follows from it follows by itself: behind a wall no attack gets through, so healing is the best there is
void Bot::protect(const Scene& c, Plan& best) {
    const GameData& gd = c.w.gd;
    auto mix = [](std::initializer_list<Element> keys, u8 button) {
        Plan p;
        for (Element e : keys) p.keys[size_t(p.n++)] = e, pushElement(p.spell, e);
        p.button = button;
        return p;
    };
    const Sight::Wizard me = mine(c);
    const std::vector<Threat> now = threats(c, c.pos);
    const float care = glm::mix(1.f, kCareHurt, urgency(c.me.health));
    auto saves = [&](float after, float seconds) { return care * std::min(gd.wizard.health, (m_losing - after) * std::min(seconds, kAhead)); };
    std::vector<Obb> barriers, walls; // without their own, which make room for new ones and do not last
    for (size_t i = 0; i < m_barriers.size(); ++i) if (!m_ownBarriers[i]) barriers.push_back(m_barriers[i]);
    for (size_t i = 0; i < m_walls.size(); ++i) if (!m_ownWalls[i]) walls.push_back(m_walls[i]);
    std::vector<Threat> later = threats(c, c.pos, barriers, walls); // resistance outlasts a barrier, so it is for what comes then, if it is the same again
    for (Threat& t : later) if (t.form != Form::None) t.scale *= t.steady, t.sure *= t.steady;
    // Resistance
    const float bare = danger(c, later, me);
    const Element some[] = {Water, Cold, Lightning, Arcane, Earth, Fire};
    for (size_t i = 0; i < std::size(some) && !later.empty(); ++i)
        for (size_t k = i; k <= std::size(some); ++k) { // the last one: alone
            const bool two = k < std::size(some);
            if (two && c.skill.elements < 3) continue;
            const Plan p = two ? mix({Shield, some[i], some[k]}, BtnSelf) : mix({Shield, some[i]}, BtnSelf);
            Sight::Wizard warded = me;
            warded.resist = wardMask(p.spell);
            if (!warded.resist) continue; // they do not go together
            if (const float worth = care * std::min(gd.wizard.health, (bare - danger(c, later, warded)) * kAhead); worth > 2) consider(c, p, worth, gd.self.cooldown, best);
        }
    // The element that ends it, on oneself: alone, or with as much Life as they can add
    auto rid = [&](Element e, float saved) {
        if (saved <= 0) return;
        for (int life = 0; life < c.skill.elements; ++life) {
            Plan p = life == 0 ? mix({e}, BtnSelf) : life == 1 ? mix({Life, e}, BtnSelf) : mix({Life, Life, e}, BtnSelf);
            if (wouldHitFriend(c, p, c.pos)) continue;
            consider(c, p, saved + (life > 0 ? healing(c, c.me.health) * gd.stack(life) / gd.stack(c.skill.elements) : 0.f), gd.self.cooldown, best);
        }
    };
    if (c.me.burn > 0.3f) rid(Water, kWaterWorth * gd.burning.dps * (1 - gd.wardShare(c.me.resistMask, Fire)) * c.me.burn);
    else if (c.me.wet > 1) {
        Sight::Wizard dry = me;
        dry.wet = false;
        rid(Fire, saves(danger(c, now, dry), c.me.wet));
    }
    // Barriers and walls, towards each of those who are a danger
    auto raise = [&](Plan p, u8 from) {
        const bool circle = p.button == BtnSelf, solid = p.spell.has(Earth);
        const vec2 foe = guess(c, from);
        const StructurePlan plan = planStructure(p.spell, c.pos, angleOf(foe - c.pos), circle, gd, c.w.arena);
        if (solid && friendNeeds(c, plan.boxes, foe)) return;
        std::vector<Obb>& mine = solid ? walls : barriers;
        const size_t others = mine.size();
        mine.insert(mine.end(), plan.boxes.begin(), plan.boxes.end());
        const std::vector<Threat> after = threats(c, c.pos, barriers, walls);
        mine.resize(others);
        float wear = 0; // health per second that it loses itself
        for (const Threat& t : now)
            if (std::none_of(after.begin(), after.end(), [&](const Threat& o) { return o.from == t.from; }))
                wear += solid && t.spell.has(Water) ? kFar : harm(c, t.spell, {}, false, t.scale) * (solid ? (t.spell.has(Earth) ? 1.f : gd.solidWall.frailty) : t.form == Form::Beam ? gd.barrier.frailty : gd.barriers.sprayFrailty);
        const GameData::StructureData& rules = solid ? gd.solidWall : gd.barrier;
        const float worth = saves(danger(c, after, me), std::min(rules.duration, rules.health / std::max(wear, 0.1f))) * (solid ? glm::mix(kWallWorth, 1.f, cover(c)) : 1.f);
        if (!circle) p.hold = 0.04f, p.target = from;
        if (worth > 2) consider(c, p, worth, circle ? gd.self.cooldown : gd.castCooldown, best);
    };
    u8 last = kNoActor;
    const bool life = c.skill.elements >= 3 && chance(0.3f); // with Life it heals whoever is close when it breaks
    for (const Threat& t : now) {
        if (t.from == std::exchange(last, t.from)) continue;
        raise(mix({Shield}, BtnCast), t.from);
        if (m_walled <= 0) raise(life ? mix({Shield, Earth, Life}, BtnCast) : mix({Shield, Earth}, BtnCast), t.from);
    }
    if (!now.empty()) raise(mix({Shield}, BtnSelf), now[0].from);
}

// Healing, for oneself and for friends, and shields
void Bot::help(const Scene& c, Plan& best) {
    const GameData& gd = c.w.gd;
    m_losing = danger(c, threats(c, c.pos), mine(c));
    if (const float worth = healing(c, c.me.health); worth > 0) {
        Plan p;
        p.n = c.skill.elements;
        for (int i = 0; i < p.n; ++i) p.keys[size_t(i)] = Life, p.spell.add(Life);
        p.button = BtnSelf;
        consider(c, p, worth, gd.self.cooldown, best);
    }
    if (chance(c.skill.guard)) protect(c, best);
    if (!allies(c) || !chance(c.skill.combos)) return;
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (i == c.self || hostile(c, i) || !inSight(c, i) || m_known[i].w.health > 55) continue;
        const vec2 at = guess(c, i);
        const float far = glm::length(at - c.pos);
        if (far > gd.beam.range - 3 || !clear(c, c.pos, at)) continue;
        Plan p;
        p.n = 2, p.keys[0] = p.keys[1] = Life, p.spell.add(Life), p.spell.add(Life);
        p.button = BtnCast, p.hold = 1.2f, p.target = i, p.friendly = true;
        consider(c, p, std::min(gd.wizard.health - m_known[i].w.health, gd.elements[size_t(Life)].heal * gd.stack(2) * gd.beam.healScale * p.hold) * 0.8f, p.hold + gd.castCooldown, best);
    }
}

Bot::Plan Bot::weighAll(const Scene& c) {
    Plan best;
    if (m_target != kNoActor && inSight(c, m_target) && !m_known[m_target].w.safe && !leaving(c)) {
        attacks(c, best);
        if (chance(c.skill.magicks)) magicks(c, best);
    }
    help(c, best);
    return best;
}

void Bot::choose(const Scene& c) {
    if (const Plan best = weighAll(c); best.value > 0) begin(c, best);
    else m_pause = 0.15f;
}

void Bot::begin(const Scene& c, const Plan& p) {
    m_plan = p;
    m_step = Step::Press;
    m_pressed = 0;
    m_time = 0;
    m_error = (random(-1, 1) + random(-1, 1)) * 0.5f * c.skill.aimError;
    m_drift = random(-1, 1) * c.skill.aimError;
}

bool Bot::rethink(const Scene& c, InputCmd& in) {
    if ((m_rethink -= kDt) > 0) return false;
    m_rethink = random(0.7f, 1.3f) * c.skill.rethink;
    if (m_step == Step::Think) return false;
    const bool holding = m_step == Step::Hold;
    if (holding && c.me.core.cast == CastState::Beam && m_missed <= 0 && m_known[m_plan.target].w.health < harm(c, m_plan.spell, m_known[m_plan.target].w, c.skill.combos > 0.5f, c.w.gd.beam.damageScale) * 0.6f) return false; // nearly done
    const Plan other = weighAll(c);
    if (other.value <= 0 || (other.button == m_plan.button && sameElements(other.spell, m_plan.spell))) return false;
    // What is left of it, and the time for that. What already runs gives the same every second. Whatever they hold ends with a pause, which something else has to wait for
    const CastState cast = c.me.core.cast;
    const bool runs = holding && (cast == CastState::Beam || cast == CastState::Spray);
    const float typing = m_step == Step::Press ? float(m_plan.n - m_pressed) * c.skill.pressTime : 0.f;
    const float seconds = runs ? m_plan.time - c.w.gd.castCooldown : holding ? m_plan.time - m_time : m_plan.time + typing + 0.15f;
    const float stay = m_plan.amount / std::max(0.3f, seconds) * (m_missed > 0.3f ? 0.3f : 1.f);
    const float press = float(other.n) * c.skill.pressTime, pause = holding ? c.w.gd.castCooldown : 0.f;
    const float go = other.value * (other.time + press + 0.15f) / (other.time + std::max(press, pause) + 0.15f); // no better than they take it to be
    if (go <= stay) return false;
    drop(in, 0);
    begin(c, other);
    return true;
}

vec2 Bot::aimAt(const Scene& c) {
    if (m_plan.target == kNoActor) return m_plan.place.value_or(c.pos + dirFromAngle(c.me.core.facing) * 3.f);
    const vec2 at = guess(c, m_plan.target, m_plan.flight > 0 ? glm::length(m_known[m_plan.target].w.pos - c.pos) / m_plan.flight : m_plan.button == BtnMagick ? 0.5f : 0.f);
    const vec2 d = at - c.pos;
    const float a = m_error + m_drift * std::sin(m_time * 2.1f) * (m_plan.hold > 0.5f && m_plan.flight <= 0 ? 0.6f : 0.f), s = std::sin(a), k = std::cos(a);
    return c.pos + vec2(d.x * k - d.y * s, d.x * s + d.y * k);
}

void Bot::drop(InputCmd& in, float pause) {
    in.buttons |= BtnClear;
    m_step = Step::Think;
    m_pause = pause;
}

bool Bot::barrierBetween(const Scene& c, vec2 to) const {
    const vec2 d = to - c.pos;
    const float len = glm::length(d);
    return len > 0.01f && std::any_of(m_barriers.begin(), m_barriers.end(), [&](const Obb& b) { return rayObb(c.pos, d / len, len, b, 0.2f); });
}

bool Bot::beamHits(const Scene& c) const {
    const Sight::Wizard &me = c.s.wizards[c.self], &o = c.s.wizards[m_plan.target];
    const vec2 to = o.pos - me.pos, dir = dirFromAngle(me.facing);
    const float along = glm::dot(to, dir);
    if (along < 0 || along > c.w.gd.beam.range || std::abs(cross2(dir, to)) > c.w.gd.beam.width + c.w.gd.wizard.radius || !clear(c, me.pos, o.pos)) return false;
    return std::none_of(c.s.things.begin(), c.s.things.end(), [&](const Sight::Thing& t) { return t.kind == StructureKind::Barrier && rayObb(me.pos, dir, along, t.box, 0.2f); });
}

bool Bot::mustDodge(const Scene& c) const {
    const Sight::Wizard& t = m_known[m_plan.target].w;
    return m_dodging > 0 && m_dodgeShot && (m_missed > 0 || t.health >= harm(c, m_plan.spell, t, c.skill.combos > 0.5f, c.w.gd.beam.damageScale) * 0.6f); // unless they are nearly done
}

// Runs the plan. Whatever it leaves free of "in" belongs to walking
void Bot::act(const Scene& c, InputCmd& in) {
    const PlayerCore& me = c.me.core;
    const GameData& gd = c.w.gd;
    if (rethink(c, in)) return;
    if (m_step == Step::Think) {
        if ((m_pause -= kDt) > 0 || me.cooldown > 0.25f || me.cast != CastState::None) return;
        choose(c);
        if (m_step == Step::Think) return;
    }
    m_time += kDt;
    if (leaving(c) && m_plan.button == BtnCast && !m_plan.spell.has(Shield)) return drop(in, 0); // it would hold them up
    const bool aimed = m_plan.target != kNoActor, lost = aimed && !inSight(c, m_plan.target);
    if (m_step == Step::Press) {
        if (lost) return drop(in, 0.1f);
        if (m_time < c.skill.pressTime * float(m_pressed)) return;
        if (m_pressed == 0 && me.queue.n > 0) in.buttons |= BtnClear;
        if (m_pressed < m_plan.n) {
            in.presses[in.pressCount++] = m_plan.keys[size_t(m_pressed++)];
            return;
        }
        m_step = Step::Aim;
        m_time = 0;
    }
    const vec2 at = aimAt(c);
    if (m_step == Step::Aim) {
        if (lost || m_time > 1.2f || !sameElements(me.queue, m_plan.spell)) return drop(in, 0.1f);
        if (wouldHitFriend(c, m_plan, aimed ? guess(c, m_plan.target) : at)) return drop(in, 0.2f);
        if (m_plan.button == BtnCast) {
            const vec2 them = guess(c, m_plan.target);
            if (!m_plan.friendly && !m_plan.spell.has(Shield) && (!clear(c, c.pos, them) || (forwardForm(m_plan.spell) == Form::Spray && barrierBetween(c, them)))) return drop(in, 0.1f);
            const bool charged = m_plan.flight > 0; // there is time to turn while it charges
            in.aim = at;
            if (!charged && std::abs(wrapAngle(angleOf(at - c.pos) - me.facing)) > 0.06f) return;
        }
        if (me.cooldown > 0.02f) return;
        in.aim = at;
        in.buttons = u8(in.buttons & ~BtnMove) | m_plan.button;
        m_time = m_missed = 0;
        ++casts;
        if (m_plan.button == BtnCast && m_plan.spell.has(Shield) && m_plan.spell.has(Earth)) m_walled = kWallPause;
        if (m_plan.button == BtnCast) m_step = Step::Hold;
        else m_step = Step::Think, m_pause = random(0.3f, 1) * c.skill.pause;
        return;
    }
    // Hold
    const bool sustained = me.cast == CastState::Beam || me.cast == CastState::Spray;
    bool stop = m_time >= m_plan.hold;
    if (me.cast == CastState::Beam && !m_plan.friendly && !lost) {
        m_error *= 1 - kDt / (2.5f * std::max(c.skill.reaction, 0.1f)); // the beam shows where it goes
        if (c.s.wizards[c.self].cast == CastState::Beam) m_missed = beamHits(c) ? 0.f : m_missed + kDt;
        const bool danger = std::any_of(m_danger.begin(), m_danger.end(), [&](const NavGrid::Avoid& z) { return glm::length(z.pos - c.pos) < z.radius; });
        stop = stop && (m_missed > 0.3f || danger || m_idle > 3.8f); // goes on for as long as it is worth it, but does not take root
        if (mustDodge(c)) { // free to step aside
            m_step = Step::Think;
            m_pause = 0;
            return;
        }
    }
    if (sustained) {
        if (lost || wouldHitFriend(c, m_plan, guess(c, m_plan.target))) stop = true;
        else if (m_plan.friendly && m_known[m_plan.target].w.health > gd.wizard.health - 3) stop = true;
        else if (me.cast == CastState::Spray && barrierBetween(c, guess(c, m_plan.target))) stop = true;
    } else if (m_time > 0.15f && me.cast == CastState::None) stop = true;
    if (!sustained && m_plan.flight > 0 && m_time < m_plan.hold - 0.28f) { // walks on until it is time to aim
        in.buttons |= BtnCast;
        return;
    }
    in.aim = at;
    in.buttons = u8(in.buttons & ~BtnMove);
    if (!stop) {
        in.buttons |= BtnCast;
        const float far = glm::length(at - c.pos); // walking goes where it aims
        if (sustained && !m_plan.friendly && far > (me.cast == CastState::Beam ? 9.f : 4.f) && c.nav.straight(c.pos, c.pos + (at - c.pos) / far * 1.5f, m_danger, m_walls)) in.buttons |= BtnMove;
        return;
    }
    m_step = Step::Think;
    m_pause = random(0.3f, 1) * c.skill.pause;
}

// ---------------------------------------------------------------- walking

bool Bot::mustRisk(const Scene& c) const {
    const int us = c.news.score[c.me.team & 1], them = c.news.score[1 - (c.me.team & 1)];
    return c.news.scoreToWin > 0 && (float(them) >= kRiskScore * float(c.news.scoreToWin) || (c.news.timeLeft < kRiskTime && us < them));
}

float Bot::oddsAt(const Scene& c, int point) const {
    const vec2 at = c.w.arena.points[size_t(point)];
    auto strength = [&](float health) { return glm::mix(0.5f, 1.f, glm::clamp(health / c.w.gd.wizard.health, 0.f, 1.f)); };
    float foes = 0, friends = strength(c.me.health); // they themselves would be there
    for (u8 i = 0; i < kMaxActors; ++i) {
        const Known& k = m_known[i];
        if (i == c.self || !k.known) continue;
        const float close = glm::clamp((kAway - glm::length(k.w.pos - at)) / (kAway - kThere), 0.f, 1.f), fresh = std::max(0.f, 1 - float(c.s.tick - k.tick) * kDt / kRemember);
        (hostile(c, i) ? foes : friends) += close * fresh * strength(k.w.health);
    }
    if (c.news.points[size_t(point)].contested || m_held[size_t(point)].taken) foes = std::max(foes, 1.f); // the interface says that somebody is there
    return foes - friends;
}

std::optional<vec2> Bot::outside(const Scene& c, int point, bool retreat) {
    const Arena& a = c.w.arena;
    const vec2 at = a.points[size_t(point)];
    vec2 home{0};
    for (const Spawn& s : a.teamSpawns[c.me.team & 1]) home += s.pos / float(a.teamSpawns[c.me.team & 1].size());
    const float ours = angleOf(home - at);
    std::vector<std::pair<float, vec2>> places;
    constexpr int kAngles = 16;
    for (int i = 0; i < 2 * kAngles; ++i) {
        const float turn = 2 * kPi * float(i / 2) / kAngles;
        const vec2 dir = dirFromAngle(ours + turn), p = at + dir * (i % 2 ? kWaitFar : kWaitNear);
        if (a.blocked(p, 0.7f) || std::any_of(m_danger.begin(), m_danger.end(), [&](const NavGrid::Avoid& z) { return glm::length(z.pos - p) < z.radius; })) continue;
        float v = random(0, 1) + 3 * std::cos(turn) - 0.35f * glm::length(p - c.pos);
        if (a.hitsTall(p, 1.8f)) v += 1.5f; // cover
        if (gapBehind(a, p, dir, 2.5f)) v -= 3;
        if (!retreat && clear(c, p, at + dir * (c.w.gd.capture.radius - 1))) v += 4; // not to the middle, where a map may have something
        for (u8 k = 0; k < kMaxActors; ++k) {
            if (k == c.self || !m_known[k].known) continue;
            const vec2 other = m_known[k].w.pos;
            const float far = glm::length(other - p);
            if (!hostile(c, k)) v += retreat ? 2 * std::max(0.f, 1 - far / 12) : far < 2.5f ? -2.f : 0.f;
            else {
                if (far < 5) v -= 4;
                if (retreat) v += (clear(c, other, p) ? 0.f : 1.5f) + 1.5f * glm::dot((p - c.pos) / std::max(0.1f, glm::length(p - c.pos)), (c.pos - other) / std::max(0.1f, glm::length(c.pos - other)));
            }
        }
        places.push_back({v, p});
    }
    std::stable_sort(places.begin(), places.end(), [](auto& x, auto& y) { return x.first > y.first; });
    for (size_t i = 0; i < std::min<size_t>(places.size(), 3); ++i)
        if (const std::vector<vec2> way = c.nav.path(c.pos, places[i].second, m_danger, m_walls); !way.empty() && glm::length(way.back() - places[i].second) < 1) return places[i].second;
    return {};
}

bool Bot::leaving(const Scene& c) const { return m_care == Care::Retreat && glm::length(c.pos - m_place) > kWaitRoom + 0.3f; }

void Bot::choosePoint(const Scene& c) {
    const Arena& a = c.w.arena;
    const bool risk = mustRisk(c);
    const float minds = glm::mix(0.2f, 1.f, c.skill.choice); // how much they think about it
    float most = -kFar;
    int best = 0;
    const std::vector<Spawn>& home = a.teamSpawns[c.me.team & 1];
    auto fromHome = [&](int i) { return home.empty() ? float(i) : glm::length(a.points[size_t(i)] - home[0].pos); };
    for (int i = 0; i < int(c.news.points.size()); ++i) {
        const PointState& p = c.news.points[size_t(i)];
        const vec2 at = a.points[size_t(i)];
        const float odds = oddsAt(c, i);
        const bool ours = p.owner == c.me.team;
        float v = p.contested && (risk || odds <= kAboutEven) ? 13.f : !ours || p.contested ? 12.f : 2.f - 4 * std::abs(p.hold);
        v -= glm::length(at - c.pos) * 0.16f;
        v -= std::max(0.f, odds) * kOddsWorth * minds * (risk ? kRiskOdds : 1.f);
        for (u8 k = 0; k < kMaxActors; ++k) // one is enough for an empty point
            if (k != c.self && !hostile(c, k) && inSight(c, k) && glm::length(m_known[k].w.pos - at) < c.w.gd.capture.radius + 1) v -= p.contested ? 0.f : 4.f;
        int rank = 0; // counted from the own side, so that both teams spread in the same way
        for (int k = 0; k < int(c.news.points.size()); ++k) rank += fromHome(k) < fromHome(i) || (fromHome(k) == fromHome(i) && k < i);
        if (rank == int((c.self / 2 + u32(c.w.tick / 1500)) % c.news.points.size())) v += 3; // not all to the same one
        if (i == m_point) v += 2.5f;
        if (i == m_shunned && m_shunTime > 0) v -= 12;
        if (v > most) most = v, best = i;
    }
    if (best == m_point) return;
    m_point = best;
    m_care = Care::None;
    m_goalTime = 0;
    m_careful = chance(kCareful + kCarefulMore * c.skill.choice);
}

void Bot::weigh(const Scene& c) {
    if (c.news.mode != Mode::Capture || c.news.points.empty()) return;
    const auto& rules = c.w.gd.capture;
    const float theirs = c.me.team & 1 ? -1.f : 1.f; // where "hold" goes when the enemy takes a point
    if (m_held.size() != c.news.points.size()) {
        m_held.clear();
        for (const PointState& p : c.news.points) m_held.push_back({p.hold, false});
    }
    for (size_t i = 0; i < m_held.size(); ++i) { // an empty point also moves, back to its owner, but more slowly
        const float hold = c.news.points[i].hold;
        m_held[i] = {hold, (hold - m_held[i].hold) * theirs > 1.5f * kDt / rules.decayTime};
    }
    m_pointTime -= kDt;
    m_shunTime -= kDt;
    m_carePause -= kDt;
    const bool risk = mustRisk(c);
    auto begin = [&](Care care, int point) {
        m_carePause = 1; // there may be no such place
        const std::optional<vec2> place = outside(c, point, care == Care::Retreat);
        if (!place) return;
        m_care = care, m_place = *place, m_point = point;
        m_careTime = m_goalTime = 0;
    };
    auto end = [&] { m_care = Care::None, m_pointTime = m_goalTime = 0; };
    if (risk && m_care != Care::None) end();
    if (m_care == Care::Retreat) {
        m_careTime += kDt;
        if (m_careTime > kRetreatTime || (c.me.health > kRetreatUntil && oddsAt(c, m_point) <= kEnterAt)) end();
        else return;
    }
    if (m_pointTime <= 0 || m_point < 0) {
        m_pointTime = random(0.7f, 1.3f) * kChoose;
        choosePoint(c);
    }
    if (risk || !m_careful) return;
    if (m_carePause <= 0)
        for (int i = 0; i < int(c.news.points.size()); ++i) {
            if (glm::length(c.pos - c.w.arena.points[size_t(i)]) > rules.radius + 1) continue;
            const PointState& p = c.news.points[size_t(i)];
            const bool hurt = c.me.health < kRetreatHealth, nearly = !hurt && !p.contested && p.owner == kNoActor && (1 + p.hold * theirs) * rules.time < kNearlyOurs;
            if (const float odds = oddsAt(c, i); (hurt && m_target != kNoActor && inSight(c, m_target) && odds >= kHurtOdds) || (!nearly && odds >= kRetreatFrom)) return begin(Care::Retreat, i);
        }
    const float odds = oddsAt(c, m_point);
    if (m_care == Care::None) {
        if (odds < kWaitFrom || m_carePause > 0) return;
        const int before = m_point;
        choosePoint(c); // perhaps there is a better one
        if (m_point == before) begin(Care::Wait, m_point);
        return;
    }
    if (odds <= kEnterAt) return end();
    if (glm::length(c.pos - m_place) < kWaitRoom + 2) m_careTime += kDt;
    if (m_careTime < kWaitTime) return;
    if (c.news.points.size() > 1) m_shunned = m_point, m_shunTime = kShunTime, end();
    else begin(Care::Wait, m_point);
}

// Where the match wants this wizard to be, and how close is close enough
std::optional<vec2> Bot::objective(const Scene& c, float& within) const {
    if (m_care != Care::None) {
        within = kWaitRoom;
        return m_place;
    }
    if (m_point >= 0) { // only in Capture
        within = c.w.gd.capture.radius - 0.9f;
        return c.w.arena.points[size_t(m_point)];
    }
    if (c.news.safeRadius > 0) {
        const bool closing = c.news.roundTime > c.w.gd.lws.shrinkStart - 6;
        within = std::max(0.8f, closing ? c.news.safeRadius * 0.7f - 1 : c.news.safeRadius - 1.5f); // nobody turns back before it matters
        if (closing || glm::length(c.pos - c.news.safeCenter) > within) return c.news.safeCenter;
    }
    return {};
}

// A good place to fight from: the right distance, a free line, away from edges, danger and friends
vec2 Bot::fightingPlace(const Scene& c, std::optional<vec2> stay, float within) {
    const vec2 them = guess(c, m_target);
    // Easy ones raise a wall now and then, but do not go into hiding before it gets bad: they hit so seldom that it would take for ever to beat them
    const bool simple = m_level == BotLevel::Easy;
    const float care = simple ? 0.f : c.skill.guard, need = simple ? (c.me.health < 35 ? 1.f : 0.f) : cover(c), hurt = 4 * need;
    std::vector<vec2> behind; // the walls around here
    if (need > 0 && !simple)
        for (const Obb& w : m_walls) {
            vec2 n = dirFromAngle(w.angle + kPi / 2);
            if (glm::dot(n, w.pos - them) < 0) n = -n;
            if (glm::length(w.pos - c.pos) < 6 && behind.size() < 3) behind.push_back(w.pos + n * (w.half.y + c.w.gd.wizard.radius + 0.3f));
        }
    vec2 best = c.pos;
    float most = -kFar;
    const float now = angleOf(c.pos - them);
    constexpr int kTries = 16;
    for (int i = 0; i < kTries + int(behind.size()); ++i) {
        vec2 p = i == 0 ? c.pos : i >= kTries ? behind[size_t(i - kTries)] : i < 9 ? them + dirFromAngle(now + float(m_side) * random(-0.35f, 1.1f)) * random(m_distance - 1.5f, m_distance + 1.5f + hurt) : c.pos + dirFromAngle(random(0, 2 * kPi)) * random(2, 5);
        if (stay && glm::length(p - *stay) > within) p = *stay + dirFromAngle(random(0, 2 * kPi)) * random(0, within);
        if (const vec2 d = p - c.pos; glm::length(d) > 5) p = c.pos + d * (5 / glm::length(d));
        if (c.w.arena.blocked(p, 0.7f)) continue;
        float v = random(0, 2) - std::abs(glm::length(p - them) - m_distance - hurt) * 0.8f;
        const bool open = clear(c, p, them);
        if (open) v += glm::mix(4.f, -2 - 3 * care, need);
        if (care > 0) v -= kFleeWorth * care * danger(c, threats(c, p), mine(c));
        if (!c.nav.straight(c.pos, p, m_danger, m_walls)) v -= 2.5f;
        if (gapBehind(c.w.arena, p, (p - them) / std::max(0.1f, glm::length(p - them)), 2.5f)) v -= 3 * (0.4f + c.skill.choice);
        for (const NavGrid::Avoid& z : m_danger)
            if (glm::length(p - z.pos) < z.radius) v -= 8;
        for (u8 k = 0; k < kMaxActors; ++k)
            if (k != c.self && k != m_target && inSight(c, k) && glm::length(m_known[k].w.pos - p) < 2.5f) v -= 1.5f;
        if (glm::length(p - c.pos) < 1) v -= (2 + 4 * m_idle) * (open || m_idle > 3 ? 1.f : 1 - 0.8f * need * care); // standing still makes an easy target, for a while not behind cover
        if (v > most) most = v, best = p;
    }
    return best;
}

void Bot::go(const Scene& c, vec2 to) {
    if (glm::length(to - m_goal) > 0.8f || m_pathTime <= 0 || (m_way.empty() && glm::length(to - c.pos) > 0.8f)) {
        m_goal = to;
        m_pathTime = random(0.7f, 1.1f);
        std::vector<NavGrid::Avoid> avoid = m_danger;
        if (m_care != Care::None) avoid.push_back({c.w.arena.points[size_t(m_point)], c.w.gd.capture.radius + 0.5f, 6}); // around the circle, not through it
        if (glm::length(to - c.pos) < 9 && c.nav.straight(c.pos, to, avoid, m_walls)) m_way = {to};
        else m_way = c.nav.path(c.pos, to, avoid, m_walls);
    }
}

void Bot::walk(const Scene& c, InputCmd& in) {
    m_goalTime -= kDt;
    m_pathTime -= kDt;
    if (glm::length(c.pos - m_stood) > 1) m_stood = c.pos, m_idle = 0;
    else m_idle += kDt;
    m_free = std::max(0.f, m_free - kDt);
    // Out of whatever is dangerous here
    const NavGrid::Avoid* inside = nullptr;
    for (const NavGrid::Avoid& z : m_danger)
        if (glm::length(z.pos - c.pos) < z.radius && (!inside || z.radius > inside->radius)) inside = &z;
    if (m_dodging > 0) {
        in.aim = c.pos + m_dodge * 2.f;
        in.buttons |= BtnMove;
        m_goalTime = 0;
        return;
    }
    if (m_free > 0) { // was stuck: go on for a moment
    } else if (inside && m_goalTime <= 0) {
        vec2 best = c.pos;
        float most = -kFar;
        for (int i = 0; i < 12; ++i) {
            const vec2 p = c.pos + dirFromAngle(2 * kPi * float(i) / 12) * (inside->radius + 0.8f);
            if (c.w.arena.blocked(p, 0.65f)) continue;
            float v = c.nav.straight(c.pos, p, {}, m_walls) ? 4.f : 0.f;
            v += std::min(3.f, glm::length(p - inside->pos) - inside->radius);
            for (const NavGrid::Avoid& z : m_danger)
                if (glm::length(p - z.pos) < z.radius) v -= 3;
            if (v > most) most = v, best = p;
        }
        go(c, best);
        m_goalTime = 0.5f;
    } else if (m_goalTime <= 0) {
        float within = 0;
        const std::optional<vec2> stay = objective(c, within);
        const bool there = !stay || glm::length(c.pos - *stay) < within + 0.3f, fight = m_target != kNoActor && inSight(c, m_target);
        if (stay && !there && !(fight && m_care != Care::Retreat && c.news.safeRadius <= 0 && glm::length(guess(c, m_target) - c.pos) < 5)) {
            go(c, *stay + dirFromAngle(random(0, 2 * kPi)) * random(0, within * 0.6f));
            m_goalTime = random(0.8f, 1.3f);
        } else if (fight) {
            if (chance(0.25f)) m_side = -m_side;
            if (chance(0.2f)) m_distance = random(5, 9);
            go(c, fightingPlace(c, stay, within));
            m_goalTime = random(0.45f, 0.95f);
        } else if (stay) {
            vec2 to = *stay + dirFromAngle(random(0, 2 * kPi)) * random(0, within);
            for (int i = 0; i < 8 && m_care != Care::None && (glm::length(to - c.pos) < 1.5f || c.w.arena.blocked(to, 0.7f)); ++i) to = *stay + dirFromAngle(random(0, 2 * kPi)) * random(0, within); // keeps moving out there
            go(c, to);
            m_goalTime = random(1.5f, 3);
        } else {
            // Nobody in sight: where somebody was last, otherwise through the map
            u8 trail = kNoActor;
            for (u8 i = 0; i < kMaxActors; ++i)
                if (m_known[i].known && hostile(c, i) && (trail == kNoActor || m_known[i].tick > m_known[trail].tick)) trail = i;
            if (trail != kNoActor) m_roam = m_known[trail].w.pos;
            if ((trail == kNoActor && (!m_roam || glm::length(*m_roam - c.pos) < 2.5f || chance(0.03f))) || m_idle > 1.2f) {
                std::vector<vec2> places = c.w.arena.points;
                for (const Spawn& s : c.w.arena.ffaSpawns) places.push_back(s.pos);
                places.insert(places.end(), c.w.arena.graves.begin(), c.w.arena.graves.end());
                if (c.w.teams)
                    for (const Spawn& s : c.w.arena.teamSpawns[1 - (c.me.team & 1)]) places.push_back(s.pos);
                m_roam = places[size_t(random(0, float(places.size()) - 0.01f))];
                if (c.news.safeRadius > 0 && glm::length(*m_roam - c.news.safeCenter) > c.news.safeRadius * 0.85f) m_roam = c.news.safeCenter + (*m_roam - c.news.safeCenter) * 0.6f;
            }
            go(c, *m_roam);
            m_goalTime = random(0.6f, 1);
        }
    }
    while (!m_way.empty() && glm::length(m_way.front() - c.pos) < 0.45f) m_way.erase(m_way.begin());
    const bool lost = m_way.empty() && glm::length(m_goal - c.pos) > 0.8f; // found no way there
    if (m_way.empty() && !lost) return;
    if (!lost) in.aim = m_way.front(), in.buttons |= BtnMove;
    // Not getting on: somewhere else first
    m_stuck = glm::length(c.pos - m_last) > 0.6f || c.me.core.freeze > 0 ? 0.f : m_stuck + kDt;
    if (m_stuck == 0) m_last = c.pos;
    if (m_stuck > 0.9f || (m_idle > 2.5f && m_step != Step::Hold && m_free <= 0)) {
        m_stuck = 0;
        m_free = 0.6f;
        m_roam.reset();
        for (int i = 0; i < 10; ++i) {
            const vec2 p = c.pos + dirFromAngle(random(0, 2 * kPi)) * random(1.5f, 4);
            if (!c.nav.straight(c.pos, p, {}, m_walls)) continue;
            m_goal = p;
            m_way = {p};
            break;
        }
    }
}

// ---------------------------------------------------------------- all together

void Bot::reset() {
    m_step = Step::Think;
    m_pause = 0.4f + random(0, 0.5f);
    m_way.clear();
    m_goalTime = m_pathTime = m_dodging = m_losing = m_rethink = m_walled = m_stuck = m_free = 0;
    m_habits = {};
    m_target = kNoActor;
    m_roam.reset();
    m_point = m_shunned = -1;
    m_care = Care::None;
    m_pointTime = m_careTime = m_carePause = m_shunTime = 0;
    m_careful = false;
    m_held.clear();
    m_distance = random(5.5f, 8.5f);
}

InputCmd Bot::think(const World& w, const Eyes& eyes, const NavGrid& nav, u8 self, const BotNews& news) {
    InputCmd in;
    const Actor& me = w.actors[self];
    in.viewTick = w.tick;
    in.aim = me.core.pos + dirFromAngle(me.core.facing);
    if (!me.core.alive) {
        if (m_alive) reset();
        m_alive = false;
        return in;
    }
    m_alive = true;
    const GameData::BotSkill& skill = w.gd.bots[size_t(m_level)];
    const Sight* s = eyes.ago(int(std::lround(skill.reaction * kTickRate)));
    if (m_level == BotLevel::None || !s) return in;
    const Scene c{w, nav, *s, news, skill, self, me, me.core.pos};
    remember(c);
    watchOut(c);
    if ((m_targetTime -= kDt) <= 0 || m_target == kNoActor || !m_known[m_target].known) m_target = pickTarget(c), m_targetTime = random(0.3f, 0.6f);
    weigh(c);
    if (me.core.freeze > 0) { // nothing to be done
        if (m_step != Step::Think) drop(in, 0.1f);
        return in;
    }
    walk(c, in);
    if (!(in.buttons & BtnMove) && m_target != kNoActor && inSight(c, m_target)) in.aim = guess(c, m_target);
    act(c, in);
    return in;
}

} // namespace wz
