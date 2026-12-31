// The part of a wizard that the client predicts: movement, element queue and cast timing.
// Client and server run exactly this code on the same inputs.
#pragma once
#include "arena.hpp"
#include "elements.hpp"
#include "gamedata.hpp"
#include <span>
#include <vector>
#include <algorithm>

namespace wz {

enum InputButtons : u8 {
    BtnMove = 1,     // held: walk towards the aim point
    BtnCast = 2,     // held: forward cast
    BtnArea = 4,     // pulse
    BtnSelf = 8,     // pulse
    BtnMagick = 16,  // pulse
    BtnClear = 32,   // pulse: empties the queue
};
constexpr int kMaxPressesPerInput = 4;

struct InputCmd {
    u32 seq = 0;
    u32 viewTick = 0; // the server tick the player was looking at; used for lag compensation
    vec2 aim{0};      // world position of the cursor
    u8 buttons = 0;
    u8 pressCount = 0;
    Element presses[kMaxPressesPerInput]{};
};

constexpr int kMaxLaterElements = 6;

enum class CastState : u8 { None, Charging, Beam, Spray };

struct PlayerCore {
    vec2 pos{0};
    vec2 vel{0};  // walking
    vec2 push{0}; // knockback velocity
    float facing = 0;
    ElementSet queue;
    CastState cast = CastState::None;
    ElementSet spell; // what is being charged or sustained
    float castTime = 0;
    float castWant = 0; // remembers a cast made slightly too early (seconds left)
    u8 wantButton = 0;  // which one: BtnCast, BtnArea, BtnSelf or BtnMagick
    u8 laterCount = 0;  // elements pressed while a cast is waiting belong to the spell after it
    Element later[kMaxLaterElements]{};
    bool castHeld = false;
    float cooldown = 0;
    MagickSet magicks = kAllMagicks; // the ones this wizard has taken along
    std::array<float, kMagickCount> magickCd{};
    bool noCooldowns = false; // training only. Charging and the longest time of a beam or spray stay
    float haste = 0, chill = 0, freeze = 0; // seconds left
    u32 castSeq = 0;
    bool alive = false;
    bool fell = false; // was knocked over the edge of a gap; the server ends it in the same tick
};

enum class CastKind : u8 { Projectile, Lightning, Structure, SustainStart, SustainEnd, Area, Self, Magick, Fail }; // Fail: only feedback for the player who pressed the button
enum class CastFail : u8 { TooEarly, EmptyQueue, NoMagick, MagickCooldown, NotTaken, NoTarget }; // NotTaken: a magick that was left at home

struct CastEvent {
    CastKind kind;
    ElementSet spell;
    float charge = 0; // 0..1
    vec2 pos{0};
    float facing = 0;
    vec2 target{0}; // magicks: where it lands. Swap: where the other wizard stood, who is now at pos
    Magick magick = Magick::None;
    u32 seq = 0;
    CastFail fail{};
};

struct StepEnv {
    const GameData& gd;
    const Arena& arena;
    std::span<const Obb> walls;   // solid spell walls. Barriers do not stop anyone
    std::span<const vec2> others; // wizards to bump into
    float speed = 1, turn = 1;    // shares of what a wizard has. Only enemies differ
};

// Advances one tick and appends anything that was cast.
void stepCore(PlayerCore& p, const InputCmd& in, const StepEnv& env, std::vector<CastEvent>& out);

// Counts down haste/chill/freeze. The server does this once per world tick, the client once per input.
void tickCoreStatus(PlayerCore& p);

float moveSpeedScale(const PlayerCore& p, const GameData& gd);

// After a Swap: the wizard who stood at its target is where the caster was.
void applySwap(std::vector<vec2>& others, const CastEvent& c);

// Direction of each projectile in a cast; the client uses this to predict its own.
struct Shot { vec2 pos, vel; float radius, life, damageScale; ProjectileKind kind; };
std::vector<Shot> projectileShots(const CastEvent& c, const GameData& gd);

// Where the pieces of a wall or minefield stand. Walls are cut to fit between the obstacles, mines are left out where there is no room.
struct StructurePlan { StructureKind kind; ElementSet spell; std::vector<Obb> boxes; }; // spell: without Shield
// A half circle towards "facing", or a barrier all around. capture: no mines on the points
StructurePlan planStructure(const ElementSet& spell, vec2 pos, float facing, bool circle, const GameData& gd, const Arena& arena, bool capture = false);
inline bool raisesCircle(const CastEvent& c) { return c.kind == CastKind::Self && !c.spell.empty() && withoutShield(c.spell).empty(); } // a plain Shield on oneself

// Nothing solid between two points. A wall that touches "a" does not count.
bool pathClear(vec2 a, vec2 b, const Arena& arena, std::span<const Obb> walls);

// The path of a beam. Pure Shield barriers reflect it like a mirror, everything else stops it.
struct BeamWall { Obb box; bool mirror; u8 owner; };
struct BeamTarget { u8 id; vec2 pos; float size = 1; }; // size: share of a wizard's
struct BeamLeg {
    vec2 from, to;
    u8 target = kNoActor;     // the wizard it ends on
    int wall = -1;            // the wall it ends on, walls[wall]
    bool bounces = false;     // another leg follows
    u8 mirrorOwner = kNoActor; // whose barrier it came from, kNoActor for the first leg
};
// targets: everyone, including the caster, who can only be hit after a reflection.
std::vector<BeamLeg> traceBeam(vec2 from, vec2 dir, u8 caster, const GameData& gd, const Arena& arena, std::span<const BeamWall> walls, std::span<const BeamTarget> targets);

// The path of a lightning cast through the wizards it can reach.
struct LightningTarget { u8 id; vec2 pos; float size = 1; };

// One tick of the flight of a rock or shard, the same for the server and for the picture of the thrower
struct Flight { float dist; bool stop = false; int wall = -1; u8 victim = kNoActor; }; // dist: how far it gets
Flight flyOn(vec2 pos, vec2 vel, float radius, const GameData& gd, const Arena& arena, std::span<const Obb> walls, std::span<const LightningTarget> targets);

struct LightningBolt { vec2 from, to; u8 target; int wall; float scale; }; // target kNoActor: fizzled, into walls[wall] if that is >= 0
std::vector<LightningBolt> planLightning(const CastEvent& c, const GameData& gd, const Arena& arena, std::span<const Obb> walls, std::span<const LightningTarget> targets);

} // namespace wz
