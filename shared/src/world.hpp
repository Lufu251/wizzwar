// The authoritative simulation. Only the server (and tests) run this.
#pragma once
#include "brain.hpp"
#include "core.hpp"
#include "stats.hpp"
#include <random>

namespace wz {

enum class EventType : u8 {
    Cast,        // actor cast something: value = CastKind, elems = spell, a = facing, pos2.x = charge 0..1
    Bolt,        // one lightning segment from pos to pos2
    Impact,      // a projectile ended: castSeq + index identify it, other = victim, pos2 = direction, a = 0 for shards, 1 + charge for rocks. flags: ImpactProtected
    Area,        // burst around pos, a = radius
    Self,
    MagickCast,  // value = Magick, pos -> pos2. flags: MagickRunning, then a = seconds left
    MeteorFall,  // lands at pos after a seconds
    MeteorHit,
    MagickHit,   // Thunderbolt strikes, or a Vortex bursts: value = Magick, a = radius
    MineBlast,
    StructureBreak, // value = StructureKind, a = angle. flags: BreakBursts, BreakPutOut
    Damage,      // value = amount * 10 for actor, other = attacker
    Heal,
    Freeze,
    Death,       // actor died, other = killer (or kNoActor). elems and value = the spell that gets the credit, see unpackCause(). flags: DeathFlags
    Respawn,
    PointTaken,  // Capture: value = which point, flags = team it belongs to now
    PointLost,   // the same, flags = team that no longer has it
    Rising,      // an enemy climbs out of the ground at pos after a seconds: value = Foe
    FoePhase,    // the Lich gets angrier: value = FoeState
    Hit,         // how a spell struck actor, for effects only: other = attacker, value = damage * 10, pos2 = direction, a = push speed, elems, flags
    Count
};

enum HitFlags : u8 {
    HitLethal = 1,
    HitSustained = 2, // sum of a spray, beam or storm wall since the last such event
    HitCracked = 4,   // Earth on a frozen wizard: extra damage
};

enum DeathFlags : u8 {
    DeathReflected = 1, // by a beam that came off a barrier
    DeathFell = 2,      // over the edge of a gap
    DeathBurned = 4,    // the spell had set them on fire
    DeathOwn = 8,       // the last blow was their own, whoever gets the credit
    DeathOutside = 16,  // the same, but it was the shrinking circle
    DeathBomb = 32,     // what came out of a fallen champion
};

constexpr u8 BreakBursts = 1; // of StructureBreak: its other elements strike whoever is close
constexpr u8 BreakPutOut = 2; // by a spray or by rain
constexpr u8 ImpactProtected = 1; // of Impact: whoever it hit cannot be hurt yet
constexpr u8 MagickRunning = 1; // cast before the receiver came: only what is left of it

struct GameEvent {
    EventType type{};
    u32 tick = 0;
    u8 actor = kNoActor, other = kNoActor;
    vec2 pos{0}, pos2{0};
    float a = 0;
    ElementSet elems;
    u16 value = 0;
    u32 castSeq = 0;
    u8 flags = 0;
};

// How strong an enemy of The Long Night is, as shares of what the balance data say for its kind
struct FoePower {
    FoePower(float h = 1) : health(h) {}
    float health, damage = 1, speed = 1, pause = 1, warning = 1;
    float lead = 0; // more of it
};

struct Actor {
    bool used = false, dummy = false;
    bool rival = false;    // practice: a bot on the place of a dummy. A wizard like any other
    Foe foe = Foe::None;   // an enemy with a will of its own. Those are dummies too: they use their places and nobody plays them
    float size = 1;        // share of a wizard's, for everything that hits
    FoePower power;        // enemies
    Element aspect = Element::None; // enemies: a champion. This element does not harm it, and it blows up when the champion falls
    bool stays = false;    // enemies: burnt or shattered, or already up for the second time. The restless dead get up once more otherwise
    bool raised = false;   // by a Lich: does not come back
    u8 state = 0;          // FoeState, for the players to see
    u8 team = 0;
    MagickSet magicks = kAllMagicks; // taken along; every life starts with these
    PlayerCore core;
    float health = 0;
    u16 resistMask = 0;
    float resistTime = 0;
    float regen = 0, regenTime = 0; // heal shield: health per second and seconds left
    float wet = 0, burn = 0, freezeImmune = 0;
    float frost = 0, thaw = 0; // 0..1: at 1 they freeze. Seconds until it is gone again
    u8 burnSource = kNoActor;
    bool burnReflected = false, lastHitReflected = false; // by a beam that came off a barrier
    float protect = 0;     // spawn protection
    float sinceHit = 100;  // for dummy regeneration
    u8 lastHitBy = kNoActor;
    float lastHitAge = 1000;
    u8 lastEnemy = kNoActor; // the same, but not wiped out by a teammate: who gets the kill if this wizard leaves the field
    float lastEnemyAge = 1000;
    Cause holding, burnCause, lastHitCause, lastEnemyCause; // the beam or spray that is being held, and the spells behind the values above
    bool left = false;       // the body of someone who has left the field: not a player any more, gone in a moment
    float deadTime = 0;
    float shownDamage = 0, shownHeal = 0; // collected until the next damage number
    struct { float damage = 0; vec2 dir{0}; ElementSet elems; u8 by = kNoActor; } sustained; // same, for the Hit event
    std::array<vec2, 32> history{};
};

enum FoeState : u8 { FoeRaising = 1, FoeBroken = 2, FoePhase2 = 4, FoePhase3 = 8, FoeBursting = 16 }; // raising: calls more of them. broken: that was stopped. bursting: about to burst around itself

struct Projectile {
    u16 id;
    u8 owner;
    ProjectileKind kind;
    ElementSet spell;
    vec2 pos, vel;
    float radius, life, damageScale, charge;
    u32 castSeq;
    u8 index;
    Cause cause;
};

struct Structure {
    u16 id;
    u8 owner;
    StructureKind kind;
    ElementSet spell; // without Shield
    Obb box;
    float health, life, age = 0;
    u32 castSeq = 0; // together with index: which piece of which cast
    u8 index = 0;
    Cause cause{};
    bool carried = false; // by a Bulwark: goes where they go
    bool putOut = false;  // by a spray or by rain
    bool solid() const { return kind == StructureKind::SolidWall; } // for wizards, projectiles, lightning and bursts
    bool stopsBeams() const { return solid() || kind == StructureKind::Barrier; } // and sprays: all that a barrier does
};

struct Storm { u8 owner; vec2 pos; float left, next; Cause cause; Magick kind = Magick::MeteorStorm; }; // a magick that stays at a place for a while
struct Meteor { u8 owner; vec2 pos; float fall; Cause cause; };

struct DeathInfo { u8 victim, killer; bool reflected, fell = false; Cause cause = {}; }; // reflected: never punished as a team kill

class World {
public:
    World(const GameData& gd, const Arena& arena, u32 seed = 1);

    u8 addActor(u8 team, bool dummy, u8 slot = kNoActor, MagickSet magicks = kAllMagicks); // slot: ask for a specific id
    void setMagicks(u8 id, MagickSet magicks);
    void removeActor(u8 id);
    bool leave(u8 id); // takes a wizard off the field. True if that was a kill for the last enemy: then the body stays for a moment
    u8 addRival(u8 slot, MagickSet magicks); // the same with a wizard
    u8 addFoe(Foe kind, FoePower power = {}, u8 slot = kNoActor, Element aspect = Element::None); // one of the places of the dummies. Whoever calls it also gives it inputs
    void spawn(u8 id, const Spawn& at);
    void crumble(u8 id); // falls apart without anybody's doing
    float maxHealth(u8 id) const; // the only place that knows
    void clearSpells();
    void refresh(u8 id); // training: full health, no effects, nothing to wait for
    void setCooldowns(bool on);

    // Runs one input for one wizard. Call zero or more times per tick, then step() once.
    void applyInput(u8 id, const InputCmd& in);
    void step();

    // Everything a spell can do to one wizard. Public so the rules can be tested directly.
    struct Payload {
        std::array<float, kElementCount> mag{};
        float frost = 1; // how much of a single hit it is for whoever is Wet. Shards are one only all together
    };
    Payload payload(const ElementSet& s) const;
    void hit(u8 victim, u8 attacker, const Payload& p, float scale, vec2 dir, float knockScale, float dt = 0);
    void damage(u8 victim, u8 attacker, float amount);
    static constexpr float kBodyStays = 2.5f; // seconds, long enough for the way a wizard dies
    void heal(u8 id, float amount);

    std::vector<Obb> solidWalls() const;
    // Nobody's: part of a special wave
    void layMine(vec2 at, const ElementSet& spell, float seconds);
    void dropMeteor(vec2 at, float fall);

    const GameData& gd;
    const Arena& arena;
    u32 tick = 0;
    bool teams = false;         // players with the same team number are allies
    bool capture = false;       // the points of the map are in play
    float sight = 0;            // nobody sees further than this, 0 = as far as the picture shows
    bool friendlyPhase = false; // true while nobody may take damage (countdown)
    std::array<Actor, kMaxActors> actors;
    std::array<Brain, kMaxDummies> brains; // of the dummies
    Habits habits;                         // what they do
    std::vector<Projectile> projectiles;
    std::vector<Structure> structures;
    std::vector<Storm> storms;
    std::vector<Meteor> meteors;
    std::vector<GameEvent> events; // taken and cleared by the caller after each step
    std::vector<DeathInfo> deaths; // same
    MatchStats* stats = nullptr;   // counts along if set

private:
    float resistance(u8 id, Element e) const { // share of the damage. If there is any, its effects do nothing either
        const float champion = actors[id].aspect == e ? gd.night.endless.championResistance : 0.f;
        return std::max(champion, gd.wardShare(actors[id].resistMask, e));
    }
    std::vector<Structure> m_bombs; // of champions that fell in this step
    bool m_crumbling = false;
    GameEvent& emit(EventType t, u8 actor, vec2 pos);
    void onCast(u8 id, const CastEvent& c, u32 viewTick);
    void castLightning(u8 id, const CastEvent& c, u32 viewTick);
    void castStructure(u8 id, const CastEvent& c);
    void castSelf(u8 id, const CastEvent& c);
    void castMagick(u8 id, const CastEvent& c);
    void nullify(vec2 pos);
    void sustain(u8 id);
    u8 beamCredit(u8 caster, u8 mirrorOwner, u8 victim) const;
    void stepProjectiles();
    bool fly(Projectile& p, u32 seen); // one tick, past the others where they were at the tick "seen". False if it ended
    void stepStructures();
    void carryBarriers();
    float girth(u8 id) const { return gd.wizard.radius * actors[id].size; }
    void stepStorms();
    void stepStorm(Storm& s);
    bool sheltered(u8 id) const; // stands in a Sanctuary of their own side
    void stepActor(u8 id);
    void stepDummy(u8 id);
    void blast(vec2 pos, float radius, u8 owner, const Payload& p, float scale, float knock, bool hitOwner);
    void emitHit(u8 victim, u8 attacker, float amount, vec2 dir, float push, const ElementSet& elems, u8 flags);
    void flushDamage(u8 id);
    void rememberHit(u8 victim, u8 attacker);
    void forget(u8 id); // everything of this wizard that is still around
    void damageStructure(Structure& s, float amount);
    void damageStructure(Structure& s, const Payload& p, float scale); // stone withstands stone better than anything else, and Water not at all
    void removeDeadStructures();
    void explodeMine(const Structure& s);
    void burstWalls(const std::vector<Structure>& pieces); // that broke at the same moment
    void freeze(u8 id, u8 attacker);
    void countHit(u8 victim, u8 attacker);
    float might(u8 victim, u8 attacker) const { return victim < kMaxPlayers && attacker < kMaxActors && actors[attacker].foe != Foe::None ? actors[attacker].power.damage : 1.f; } // among themselves they stay as they are
    bool friends(u8 a, u8 b) const { return a == b || (teams && a < kMaxActors && b < kMaxActors && actors[a].team == actors[b].team); }
    void kill(u8 victim, u8 killer, u8 flags = 0);
    float payloadDamage(const Payload& p) const;
    vec2 seenPos(u8 target, u32 viewTick) const;
    // First thing in the way of a ray: arena, solid wall (returned in wall).
    float blockDistance(vec2 from, vec2 dir, float range, int* wall) const; // for sprays: walls and barriers
    void putOut(Structure& s, const ElementSet& spray);
    void weaken(Structure& s, const ElementSet& spray);
    bool canReach(vec2 a, vec2 b) const;

    std::mt19937 m_rng;
    std::array<u32, kMaxActors> m_viewTick{};
    u16 m_nextId = 1;
    bool m_noCooldowns = false;
    bool m_reflected = false; // the damage being dealt comes from a reflected beam
    bool m_burning = false;   // from flames on the victim. Only told to the players
    bool m_bomb = false;   // the hit comes from a fallen champion
    Cause m_cause;            // and from this cast
    u32 m_casts = 0;
};

} // namespace wz
