// The dead of The Long Night. Like bots they only answer with inputs, so their spells are the spells of a wizard and hurt their own side too.
// What makes them different from players: each kind does one thing, and shows the elements for it long before the spell comes.
#pragma once
#include "nav.hpp"
#include "world.hpp"
#include <optional>
#include <utility>

namespace wz {

struct FoeNews { // what the rules tell all of them
    int others = 0;     // enemies that are up or on their way, without this one
    int room = 0;       // how many more could rise now
    int wizards = 1;
    int phases = 3;     // how many a Lich may go through
    bool fighting = true;
};

class FoeMind {
public:
    FoeMind() = default;
    explicit FoeMind(u32 seed) : m_rng(seed * 2654435761u + 5) { m_pause = random(0.3f, 1); }
    InputCmd think(const World& w, const NavGrid& nav, u8 self, const FoeNews& news); // once per tick
    int called() { return std::exchange(m_called, 0); }          // so many shall rise around the Lich
    bool newPhase() { return std::exchange(m_newPhase, false); } // the Lich has just got angrier
    u8 state() const { return u8((m_stage == Stage::Raise ? FoeRaising : 0) | (m_broken > 0 ? FoeBroken : 0) | (m_phase > 1 ? FoePhase2 : 0) | (m_phase > 2 ? FoePhase3 : 0) | (m_stage == Stage::Show && m_act.burst && m_pressed > 0 ? FoeBursting : 0)); }

    // For tests
    float shown = 0; // how long the elements of the last spell were to be seen before it came

private:
    enum class Stage : u8 { Idle, Show, Hold, Raise };
    struct Act {
        std::array<Element, kQueueSize> keys{};
        int n = 0;
        ElementSet spell;
        u8 button = BtnCast;
        float hold = 0.04f, flight = 0; // flight: how fast it flies, 0 = at once
        float warning = 1;
        std::optional<vec2> place;      // where it goes. Otherwise at the target
        bool free = false;              // needs no free line
        bool burst = false;             // goes off around itself: the players see how far
        u8 mate = kNoActor;             // one of its own that it helps
    };
    struct Scene { const World& w; const NavGrid& nav; const FoeNews& news; u8 self; const Actor& me; vec2 pos; const GameData::FoeData& kind; };

    float random(float from, float to);
    u8 pickTarget(const Scene& c);
    vec2 seen(const Scene& c, int ticks) const; // where the target was
    vec2 moving(const Scene& c) const;          // how the target has walked lately
    vec2 aimAt(const Scene& c) const;           // where it is going to be
    bool wizard(const Scene& c, u8 id) const { const Actor& a = c.w.actors[id]; return a.used && a.core.alive && !a.left; }
    bool clear(const Scene& c, vec2 from, vec2 to) const;
    bool partner(const Scene& c) const;
    void begin(std::initializer_list<Element> keys, u8 button, float hold, float warning);
    void decide(const Scene& c);
    void beginMagick(const Scene& c, Magick m, float warning);
    void decideLich(const Scene& c);
    void sidestep(const Scene& c);              // the Lich: out of the way of a rock that is about to come
    void act(const Scene& c, InputCmd& in);
    void drop(InputCmd& in, float pause);
    vec2 place(const Scene& c);
    vec2 away(const Scene& c, float most) const; // the place within reach that is furthest from every wizard
    void walk(const Scene& c, InputCmd& in);
    void raise(const Scene& c);

    u32 m_rng = 1;
    u8 m_target = kNoActor;
    float m_targetTime = 0;
    Stage m_stage = Stage::Idle;
    Act m_act;
    int m_pressed = 0;
    float m_time = 0, m_pause = 0.6f;
    vec2 m_aim{0};
    std::vector<Obb> m_walls;
    std::vector<Obb> m_shields; // and barriers: what stops a spray
    std::vector<NavGrid::Avoid> m_danger;
    std::vector<vec2> m_way;
    vec2 m_goal{0}, m_last{0};
    float m_goalTime = 0, m_stuck = 0;
    float m_flee = 0;             // Sapper: seconds left of running away
    float m_barrier = 0;          // Bulwark: until a new one can be raised
    float m_raisePause = 4, m_broken = 0, m_before = 0, m_worst = 0; // Lich
    float m_barrierPause = 0, m_burstPause = 0, m_sidestep = 0;
    enum class Answer : u8 { None, Burst, Leave, Close, Meteors, Blizzard, Vortex, Bolt, Rock, Barrier, Quake };
    Answer m_last1 = Answer::None, m_last2 = Answer::None; // its last two answers: nobody can count on a third one
    float m_blind = 0; // since something stands between it and its target
    int m_phase = 1, m_called = 0;
    bool m_newPhase = false;
};

// All of them together: who thinks, who is on the way up
class Foes {
public:
    struct Rising { Foe kind; vec2 pos; float left; FoePower power; bool raised = false; Element aspect = Element::None; bool stays = false; };

    explicit Foes(u32 seed) : m_rng(seed) {}
    void clear() { rising.clear(); }
    void rise(World& w, const Rising& r); // the ground glows first
    void step(World& w, const NavGrid& nav, bool fighting, int wizards, int phases); // once per tick, before the world moves
    void add(u8 id) { m_minds[size_t(id - kMaxPlayers)] = FoeMind(u32(m_rng())); } // after World::spawn()
    static void makeChampion(const GameData& gd, Rising& r, std::mt19937& rng); // with some element
    static int up(const World& w);                    // alive
    int room(const World& w) const;                   // free places, those on their way counted
    const FoeMind& mind(u8 id) const { return m_minds[size_t(id - kMaxPlayers)]; }

    std::vector<Rising> rising;
    // What a Lich calls. The night makes it worse the longer it lasts
    std::vector<Foe> calls{Foe::Thrower, Foe::Thrower, Foe::Frostbinder, Foe::Sapper};
    FoePower power;
    bool callsChampions = false; // one each time

private:
    std::array<FoeMind, kMaxDummies> m_minds;
    std::mt19937 m_rng;
};

} // namespace wz
