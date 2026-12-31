// A player nobody plays. Like the Brain of a training dummy it only answers with inputs, so every rule holds for it too.
// It is fair by construction: all it learns about others comes from Eyes, as late as its reaction time and only from the
// part of the map that a player in its place would have on the screen.
#pragma once
#include "nav.hpp"
#include "view.hpp"
#include "world.hpp"
#include <optional>

namespace wz {

// What there is to see at one moment, for everyone. Kept for a while, so that each bot can look at it as late as it should.
struct Sight {
    struct Wizard {
        bool here = false; // alive
        u8 team = 0;
        vec2 pos{0}, vel{0};
        float facing = 0, health = 0, castTime = 0, frost = 0;
        u16 resist = 0;
        bool wet = false, frozen = false, chilled = false, burning = false, safe = false; // safe: just returned, nothing can hurt them
        CastState cast = CastState::None;
        ElementSet queue, spell;
    };
    struct Thing { StructureKind kind; ElementSet spell; Obb box; u8 owner; bool breaking; }; // breaking: a wall that is about to
    struct Shot { u16 id; u8 owner; vec2 pos, vel; float radius; };
    struct Zone { Magick kind; vec2 pos; float radius; u8 owner; }; // a magick that stays, or a meteor about to land
    u32 tick = 0;
    std::array<Wizard, kMaxActors> wizards;
    std::vector<Thing> things;
    std::vector<Shot> shots;
    std::vector<Zone> zones;
};

class Eyes {
public:
    static constexpr int kKept = 128; // ticks: longer than the slowest reaction
    void look(const World& w);        // once per tick, after the world has moved
    void clear() { m_count = 0; }
    const Sight* ago(int ticks) const { return m_count == 0 ? nullptr : &m_sights[size_t((m_count - 1 - std::clamp(ticks, 0, std::min(m_count, kKept) - 1)) % kKept)]; }

private:
    std::vector<Sight> m_sights = std::vector<Sight>(kKept);
    int m_count = 0;
};

struct BotNews { // what the interface tells every player, wherever they are
    Mode mode{};
    std::span<const PointState> points;
    float safeRadius = 0; // 0 = no circle
    vec2 safeCenter{0};
    float roundTime = 0;
    int score[2] = {0, 0}, scoreToWin = 0; // of the teams. 0 = nothing to win
    float timeLeft = 0;
};

// Whether a player whose wizard is at "from" has this place on the screen
bool onScreen(vec2 from, vec2 place, float margin = 0);
MagickSet botMagicks(u32 seed, int slots); // a mix that a bot can use

class Bot {
public:
    Bot() = default;
    Bot(BotLevel level, u32 seed) : m_level(level), m_rng(seed * 2654435761u + 7) {}
    BotLevel level() const { return m_level; }
    InputCmd think(const World& w, const Eyes& eyes, const NavGrid& nav, u8 self, const BotNews& news); // once per tick, alive or not

    // For tests
    int casts = 0;

private:
    enum class Step : u8 { Think, Press, Aim, Hold };
    struct Plan {
        std::array<Element, 2 * kQueueSize> keys{};
        int n = 0;
        ElementSet spell;
        u8 button = 0;
        float hold = 0;             // how long the button stays down
        u8 target = kNoActor;       // whom it is for
        std::optional<vec2> place;  // or where
        bool friendly = false;      // a healing beam
        float flight = 0;           // how fast it flies, 0 = at once
        float value = 0;
    };
    struct Known { bool known = false; Sight::Wizard w; u32 tick = 0; };
    struct Scene { // everything one moment of thinking needs
        const World& w;
        const NavGrid& nav;
        const Sight& s;
        const BotNews& news;
        const GameData::BotSkill& skill;
        u8 self;
        const Actor& me;
        vec2 pos;
    };

    float random(float from, float to);
    bool chance(float p) { return random(0, 1) < p; }
    void reset();
    void remember(const Scene& c);
    bool allies(const Scene& c) const { return c.w.teams || c.me.rival; } // in practice all bots are on one side
    bool hostile(const Scene& c, u8 id) const;
    vec2 guess(const Scene& c, u8 id, float ahead = 0) const; // where they are by now
    bool inSight(const Scene& c, u8 id) const;                // seen as late as anything can be seen
    void watchOut(const Scene& c);
    u8 pickTarget(const Scene& c);
    bool clear(const Scene& c, vec2 from, vec2 to) const;     // for a spell
    bool friendInWay(const Scene& c, vec2 to, float width) const;
    bool wouldHitFriend(const Scene& c, const Plan& p, vec2 at) const;
    // Spells
    void choose(const Scene& c);
    void consider(const Scene& c, Plan p, float amount, float time, Plan& best);
    void attacks(const Scene& c, Plan& best);
    void magicks(const Scene& c, Plan& best);
    void help(const Scene& c, Plan& best);
    void protect(const Scene& c, Plan& best);                 // against what is happening to them: wards, water and fire, barriers, walls
    void notice(const Scene& c);                              // what is being cast at them, and what it does
    float cover(const Scene& c) const;                        // how much they want to be out of sight, 0..1
    float shelter(const Scene& c, const ElementSet& wall, u8 from) const; // share of the free lines to them that a wall here would close
    float healing(const Scene& c, float health) const;        // what healing oneself is worth with this much health
    bool barrierBetween(const Scene& c, vec2 to) const;       // stops sprays and sends beams back
    bool beamHits(const Scene& c) const;                      // as seen, so as late as everything else
    bool letGo(const Scene& c) const;                         // of a beam: something else matters more now
    float harm(const Scene& c, const ElementSet& s, const Sight::Wizard& t, bool clever, float scale) const;
    void act(const Scene& c, InputCmd& in);
    vec2 aimAt(const Scene& c);
    void drop(InputCmd& in, float pause);
    // Walking
    void walk(const Scene& c, InputCmd& in);
    void weigh(const Scene& c);                               // Capture: which point, and whether to go in, wait outside or pull back
    void choosePoint(const Scene& c);
    bool mustRisk(const Scene& c) const;                      // the match is nearly lost: no time to be careful
    float oddsAt(const Scene& c, int point) const;            // how much stronger the enemies there would be, in wizards
    std::optional<vec2> outside(const Scene& c, int point, bool retreat); // a place to fight from, or to recover
    bool leaving(const Scene& c) const;                       // pulling back, and not there yet
    std::optional<vec2> objective(const Scene& c, float& within) const;
    vec2 fightingPlace(const Scene& c, std::optional<vec2> stay, float within);
    void go(const Scene& c, vec2 to);

    BotLevel m_level = BotLevel::None;
    u32 m_rng = 1;
    bool m_alive = false;
    std::array<Known, kMaxActors> m_known;
    std::vector<NavGrid::Avoid> m_danger;
    std::vector<Obb> m_walls;
    u8 m_target = kNoActor;
    float m_targetTime = 0;

    Step m_step = Step::Think;
    Plan m_plan;
    int m_pressed = 0;
    float m_time = 0, m_pause = 0.4f, m_error = 0, m_drift = 0;

    vec2 m_dodge{0};
    float m_dodging = 0;
    bool m_dodgeShot = false; // a rock or shard, not a beam
    std::array<u32, 8> m_judged{}; // the last things it decided about whether to dodge: several can come at once
    u32 m_nextJudged = 0;
    float m_beamed = 0;       // hit by a beam
    vec2 m_beamFrom{0};       // and from where
    float m_crossed = 0;      // by several, from more than one side
    float m_sprayed = 0;      // hit by a spray
    float m_sprayHarm = 0;    // and what it takes per second
    std::array<float, kElementCount> m_cast{}; // what enemies in sight have cast lately, by element. Fades
    float m_lost = 0, m_health = 0;            // health lost lately, which fades too, and the health a tick ago
    float m_walled = 0;                        // seconds until they think of another wall
    float m_missed = 0; // how long the own beam has been seen to hit nothing

    std::vector<vec2> m_way;
    vec2 m_goal{0};
    float m_goalTime = 0, m_pathTime = 0;
    float m_stuck = 0, m_free = 0, m_idle = 0;
    vec2 m_last{0}, m_stood{0};
    float m_distance = 7;
    int m_side = 1;
    std::optional<vec2> m_roam;
    int m_point = -1;
    float m_pointTime = 0;
    enum class Care : u8 { None, Wait, Retreat };
    Care m_care = Care::None; // about m_point
    vec2 m_place{0};          // where they wait or pull back to
    float m_careTime = 0, m_carePause = 0;
    bool m_careful = false;   // rolled for each choice of a point
    int m_shunned = -1;       // a point they have given up on
    float m_shunTime = 0;
    struct Held { float hold = 0; bool taken = false; }; // taken: moves towards the enemy, so somebody is there
    std::vector<Held> m_held; // what the interface has shown of each point
};

} // namespace wz
