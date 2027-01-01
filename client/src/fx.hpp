// Short-lived visual effects: particles, flying chunks, marks on the ground, flashes, lightning, floating numbers.
// fx.cpp: events and general parts. fx_spells.cpp: Fire spray, Earth projectile, impacts. fx_elements.cpp: all other elements and forms. fx_mines.cpp: mines.
#pragma once
#include "audio.hpp"
#include "core.hpp"
#include "gfx/renderer.hpp"
#include "protocol.hpp"
#include "tuning.hpp"
#include "world.hpp"
#include <map>
#include <random>

namespace wz {

class Ground;
enum class Weather : u8; // see maplook.hpp

glm::vec3 elementColor(Element e);      // bright, for effects and UI
glm::vec3 lightColor(Element e);        // of the light it gives off
Element deathElement(const ElementSet& s);
inline glm::vec3 at(vec2 p, float y) { return {p.x, y, p.y}; }

enum ParticleShape : uint32_t { ShapeGlow = 100, ShapeCloud = 101, ShapeSpark = 102, ShapeFlash = 103, ShapeMist = 104, ShapeRune = 105 }; // below 100: an Element

struct Particle {
    glm::vec3 pos, vel{0};
    glm::vec3 color{1};
    float life = 1, age = 0;
    float size = 0.2f, endSize = 0.05f;
    float gravity = 0, drag = 0;
    float rotation = 0, spin = 0, stretch = 1, additive = 0.85f, alpha = 1;
    uint32_t shape = ShapeGlow;
    float lit = 0, seed = 0;
    u32 tag = 0; // cast it belongs to
};

// A small low-poly piece that flies: stone and ice bounce, flames burn out, leaves flutter, golden plates spin away.
struct Chunk {
    enum Kind : u8 { Stone, Flame, Drop, Leaf, Panel, Shard } kind = Stone;
    glm::vec3 pos, vel{0}, axis{0, 1, 0};
    float angle = 0, spin = 0, size = 0.1f, life = 1, age = 0, gravity = 0, drag = 0;
    glm::vec3 color{0.4f, 0.3f, 0.2f};
    float heat = 0;
    u32 tag = 0;
};

struct FloatText { glm::vec3 pos; float age = 0, total = 0; float value; bool heal, mine; u8 actor; bool guarded = false; }; // guarded: a word instead of the number, they cannot be hurt yet

// How strongly a hit is shown; the numbers come from data/effects.
enum class HitLevel { Light, Medium, Heavy, Lethal };
struct Reaction { HitLevel level; float flash, flinch, stop, trauma, kick, thump, duck, chips, dust; };
struct CastView { u8 actor; CastKind kind; ElementSet spell; float charge; Magick magick; }; // actor kNoActor = ourselves
struct HitView { u8 victim, attacker; vec2 dir; Reaction r; ElementSet elems; bool sustained; };

class Fx {
public:
    Fx(Audio& audio, const GameData*& gd, const Tuning& tune) : tune(tune), m_audio(audio), m_gd(gd) {}
    void clear();
    void onEvent(const GameEvent& e, u8 me);
    void onOwnCast(const CastEvent& c); // immediate feedback for our own spells
    void cancel(u32 castSeq);           // the server refused this cast: remove what is left of it
    void update(float dt);
    void build(SceneFrame& f, float time);

    // Continuous emitters, called every frame while active. "amount" keeps the rate independent of the frame rate.
    void elementSpray(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float castTime, float dt);
    void beamPath(SceneFrame& f, u8 actor, const std::vector<BeamLeg>& path, glm::vec3 staff, const ElementSet& s, float castTime, float dt);
    void iceCharge(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float k, float dt);
    void iceFly(SceneFrame& f, const ProjectileState& p, float dt);
    void structure(SceneFrame& f, const StructureState& s, float dt);
    void selfShields(SceneFrame& f, u8 actor, vec2 pos, u16 mask, float dt); // resistances and the heal shield, one bit per element
    struct Grave { vec2 pos; float age, life; glm::vec3 color{0.30f, 1.0f, 0.55f}; };
    std::vector<Grave> graves; // where somebody is about to climb out
    void drawGraves(SceneFrame& f, float dt);
    void drawMeteors(SceneFrame& f, float dt);
    void hasteTrail(SceneFrame& f, u8 actor, vec2 pos, bool on, float dt);
    void crystal(SceneFrame& f, glm::vec3 pos, glm::vec3 dir, float length, float width, glm::vec3 glow, float turn) const;
    void trail(glm::vec3 pos, const ElementSet& s, float dt, bool rock);
    void status(SceneFrame& f, vec2 pos, u8 bits, float dt);
    void emit(Element e, glm::vec3 pos, glm::vec3 vel, float size, float life);
    void scatter(Element e, glm::vec3 pos, vec2 dir, int count, float speed, float size, float life);
    void smoke(glm::vec3 pos, glm::vec3 color, int count, float speed, float size, float life, float alpha = 0.55f);
    void ripple(vec2 pos, float strength); // something fell into the water. Nothing happens on land
    void ring(vec2 pos, float radius, glm::vec3 color, float life = 0.45f);

    // Fire spray and Earth projectile, stage by stage
    void fireSpray(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float castTime, float dt);
    void fireEnd(vec2 from, float facing);
    void earthCharge(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float k, float dt);
    void earthRelease(vec2 from, float facing, const ElementSet& s, float charge);
    void earthFly(SceneFrame& f, const ProjectileState& p, float charge, float dt);
    void earthImpact(vec2 pos, vec2 dir, const ElementSet& s, float charge);
    void boulder(SceneFrame& f, glm::vec3 pos, glm::vec3 axis, float angle, float size, const ElementSet& s, float heat) const;
    void deathDust(vec2 pos, Element by, float progress, float dt); // the same for the other elements
    void deathByFire(vec2 pos, float progress, float dt); // called while the body burns away
    void flame(SceneFrame& f, glm::vec3 pos, float size, float dt); // torches and burning wizards

    void fell(vec2 pos, GapFill into, float height); // where a falling body meets the surface
    void mist(vec2 around, float rate, float alpha, float dt);       // low banks of mist that take on the colour of spells
    void motes(vec2 around, float rate, glm::vec3 color, float dt); // dust in the air
    void weather(Weather w, vec2 around, float rate, glm::vec3 color, float dt);

    // Impact
    Reaction reaction(const GameEvent& hit) const;
    void addTrauma(vec2 pos, float amount);
    void addKick(vec2 pos, vec2 dir, float amount);
    void dust(vec2 pos, int count, float speed, float size, float life = 0.9f);
    void flash(glm::vec3 pos, glm::vec3 color, float power, float radius, float life);
    void light(SceneFrame& f, glm::vec3 pos, glm::vec3 color, float power, float radius, float importance = 1, bool shadow = true) const;
    void sound(const char* name, Sound s, vec2 pos, float volume = 1, float pitch = 1);
    void soundLoop(const char* name, Sound s, int key, vec2 pos, float volume = 1, float pitch = 1);

    std::vector<HitView> hits; // new since the last frame; the scene lets the wizards react to them
    std::vector<CastView> casts; // new since the last frame; the scene gives the wizards the matching gesture
    std::map<u8, ElementSet> killedBy;
    std::map<u8, GapFill> fallen; // who was just pushed over an edge, and into what
    u32 wizards = (1u << kMaxPlayers) - 1; // one bit for each. All others fall apart like a skeleton
    bool isWizard(u8 id) const { return id < kMaxActors && (wizards >> id & 1); }
    struct FallingMeteor { vec2 pos; float left, total; };
    std::vector<FallingMeteor> meteors;
    std::vector<FloatText> texts;

    // Set by the scene
    struct { uint32_t rock = 0, crystal = 0, blob = 0; } prims;
    vec2 focus{0};
    const Arena* arena = nullptr;
    const Ground* ground = nullptr; // knows the exact shape of the holes
    std::vector<Obb> walls, barriers;
    float amount = 1;     // decorative particles, from the graphics settings
    float flashScale = 1; // from the settings
    float trauma = 0;     // 0..1
    glm::vec3 kick{0}, kickVel{0};
    float time = 0;
    const Tuning& tune;

private:
    void areaBurst(vec2 pos, const ElementSet& s, float radius);
    void self(vec2 pos, const ElementSet& s);
    void beam(SceneFrame& f, u8 actor, vec2 from, vec2 to, glm::vec3 staff, const ElementSet& s, float castTime, float dt, bool touching, bool inAir, int leg, float start); // touching: ends on something, inAir: ends because that is its range
    void beamBounce(SceneFrame& f, u8 actor, int leg, vec2 pos, vec2 in, vec2 out, const ElementSet& s, float castTime, float dt);
    void magick(Magick m, vec2 from, vec2 to);
    void castSound(CastKind k, const ElementSet& s, vec2 pos, float charge);
    void castStart(CastKind k, const ElementSet& s, vec2 pos, float facing, float charge);
    void hitEffects(const GameEvent& e, u8 me);
    // fx_elements.cpp
    void burst(Element e, vec2 pos, float radius, float power);
    void groundMark(Element e, vec2 pos, float size);
    void hitSound(Element e, vec2 pos, float volume);
    void areaSound(Element e, vec2 pos);
    void ember(glm::vec3 pos, vec2 dir, float speed);
    void rune(vec2 pos, float size, float life, glm::vec3 color, float pattern = 10);
    void sigil(Element e, vec2 pos, float radius, float life); // the sign of an element, out to where it ends
    void warp(glm::vec3 pos, float radius, float strength, float life);
    void column(vec2 pos, float width, float height, glm::vec3 color, float life);
    void spike(bool ice, vec2 pos, vec2 lean, float height, float life, float delay = 0);
    void strike(glm::vec3 a, glm::vec3 b, glm::vec3 color, float width, float delay);
    void arc(SceneFrame& f, glm::vec3 a, glm::vec3 b, glm::vec3 color, float width, uint32_t seed, float power, bool branches) const;
    void stream(SceneFrame& f, Element e, glm::vec3 a, glm::vec3 b, float phase, float alpha); // pieces of an element that travel along a beam
    void coneSheets(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, float range, float grow, float pattern, glm::vec4 color, int layers) const;
    void iceRelease(vec2 from, float facing, const ElementSet& s, float charge);
    void iceImpact(vec2 pos, vec2 dir, const ElementSet& s);
    void lightningBolt(vec2 from, vec2 to, const ElementSet& s, float shine = 1);
    void meteorHit(vec2 pos, float radius);
    struct Storm;
    void drawStorm(SceneFrame& f, const Storm& s, int key, float dt);
    void magickHit(Magick m, vec2 pos, float radius);
    // fx_mines.cpp
    struct Blast { Element type; bool life; vec2 pos; float radius, share, age; int stage; }; // share: less light and shake for each when several go off together
    void mine(SceneFrame& f, const StructureState& s, float grow, float dt);
    void mineBlast(vec2 pos, const ElementSet& s, float radius);
    void blastStage(const Blast& b, int stage);
    void stepBlasts(float dt);
    void drawBlasts(SceneFrame& f) const;
    void structureBreak(vec2 pos, StructureKind kind, const ElementSet& s, bool bursts, bool putOut);
    void drawChunk(SceneFrame& f, const Chunk& c, float t) const;
    void updateShapes(float dt);
    void drawShapes(SceneFrame& f) const;
    void add(Particle p);
    void chunk(Chunk c);
    void chips(glm::vec3 pos, vec2 dir, int count, float speed, float size, float heat);
    void bones(vec2 pos, vec2 dir); // a skeleton falls apart
    void mark(int pattern, vec2 pos, float size, float life, float heat);
    float reach(vec2 from, vec2 dir, float range, bool spray = true) const; // until the first wall, for sprays also the first barrier
    float hole(vec2 p) const;           // distance to the nearest hole in the ground, negative inside
    bool fallsIn(vec2 pos, float radius) const { return hole(pos) < -radius * 0.5f; } // a meteor that misses the edge of a hole
    float floorAt(glm::vec3 p) const;   // height at which something falling at p stops: the ground, or the bottom of a hole
    int count(float perSecond, float dt);
    float rnd(float a = 0, float b = 1) { return std::uniform_real_distribution<float>(a, b)(m_rng); }

    struct Bolt { glm::vec3 from, to, color; float width, age; uint32_t seed; u32 tag; };
    struct Rune { vec2 pos; float size, life, age; glm::vec3 color; float pattern; u32 tag; };
    struct Warp { glm::vec3 pos; float radius, strength, life, age; u32 tag; };
    struct Column { vec2 pos; float width, height, life, age; glm::vec3 color; u32 tag; };
    struct Spike { bool ice; vec2 pos, lean; float height, life, age, turn; u32 tag; };
    std::pair<float, float> stormSize(Magick m) const;
    void running(Magick m, vec2 pos, float left);
    struct Storm { Magick kind; vec2 pos; float radius, life, age; u32 tag; };
    struct StructureLook { float health = 1, seen = 0, struck = -10, where = 0; bool marked = false; };
    struct Ring { vec2 pos; float radius, age, life; glm::vec3 color; u32 tag; };
    struct Mark { int pattern; vec2 pos; float size, angle, seed, life, age, heat; u32 tag; };
    struct Flash { glm::vec3 pos, color; float radius, life, age; u32 tag; };

    Audio& m_audio;
    const GameData*& m_gd;
    std::vector<Particle> m_particles;
    std::vector<Chunk> m_chunks;
    std::vector<Bolt> m_bolts;
    std::vector<Ring> m_rings;
    std::vector<glm::vec4> m_ripples; // x, z, age, strength
    std::vector<Mark> m_marks;
    std::vector<Flash> m_flashes;
    std::vector<Rune> m_runes;
    std::vector<Warp> m_warps;
    std::vector<Column> m_columns;
    std::vector<Spike> m_spikes;
    std::vector<Storm> m_storms;
    std::vector<Blast> m_blasts;
    std::vector<std::pair<vec2, float>> m_wallBursts; // where and when pieces of walls burst lately
    std::map<u32, StructureLook> m_structures;
    std::map<u8, std::vector<glm::vec3>> m_trails; // x, z, age
    vec2 m_lastImpact{0};
    float m_lastImpactAt = -10;
    struct Touch { vec2 pos; float at; };
    std::map<u8, vec2> m_blow; // direction of the hit that killed
    std::map<int, Touch> m_bounces; // where beams come off barriers, by actor and leg
    float m_markStay = 1; // shortens the life of new marks on the ground
    std::map<u8, float> m_scorchTimer, m_charge;
    std::map<int, float> m_sprayTimer;
    u32 m_tag = 0; // given to everything that is created
    std::mt19937 m_rng{11};
};

// Geometry helpers for coloured, glowing surfaces. pattern: see fx.frag
constexpr float kSigil = 32, kSwapSign = 42, kTeleportSign = 43; // + Element: its sign on the ground
constexpr float kLying = 64; // added to the pattern: lies on the ground and is not drawn over holes
void fxQuad(SceneFrame& f, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, float pattern, glm::vec2 uvA, glm::vec2 uvC, glm::vec4 color);
void fxRibbon(SceneFrame& f, glm::vec3 a, glm::vec3 b, float width, float pattern, glm::vec4 color, float u0 = 0, float u1 = 1);
void fxTail(SceneFrame& f, glm::vec3 a, glm::vec3 b, float width, float pattern, glm::vec4 color, float u0, float u1); // a ribbon that gets thinner and fades out
// Both lie on the ground. whole: also drawn over holes, for what belongs to a wizard and has to stay readable at an edge.
void fxRing(SceneFrame& f, vec2 center, float inner, float outer, float pattern, glm::vec4 color, float y = 0.06f, bool whole = false);
void fxDecal(SceneFrame& f, vec2 center, float size, float angle, float pattern, glm::vec4 color, float y = 0.05f);

} // namespace wz
