// Spell gallery: fires any spell at any strength on repeat in a private copy of the sandbox, with slow motion and a free camera.
// It runs the real simulation inside the client, so what you see is what a server would do. F4 opens and closes it.
#pragma once
#include "dicebot.hpp"
#include "match.hpp"
#include "scene.hpp"
#include "settings.hpp"

union SDL_Event;

namespace wz {

class Gallery {
public:
    // What to show instead of single spells. For scripted pictures
    struct Show {
        enum Kind { Spells, Fight, Match, Stage } kind = Spells; // Fight: eight bots that cast anything, Match: real bots, Stage: wizards who follow the cues
        u32 seed = 1;
        Mode mode = Mode::TeamDeathmatch;
        int wizards = kMaxPlayers;
    };
    struct Cue { u8 who = 0; float from = 0, until = 0; u8 button = 0; vec2 aim{0}; ElementSet spell; }; // seconds since the start
    Gallery(const GameData& gd, const Arena& arena, Scene& scene, const Show& show);

    void handle(const SDL_Event& e, bool uiWantsMouse, bool uiWantsKeyboard);
    void update(float dt); // real time; the simulation gets dt * speed
    void draw(float dt, float shakeScale);
    void panel(Tuning& tune, const FrameTimes& times);

    // Also set by scripted runs
    enum Cast { Forward, SelfCast, MagickCast };
    ElementSet spell;
    int cast = Forward;
    float strength = 1;   // charge of projectiles, or how long sprays and beams are held (up to 3 s)
    float speed = 1, pause = 1.1f, distance = 5;
    bool paused = false, lethal = false, freeCamera = false, running = false;
    bool close = false;
    bool mirror = false;      // a barrier in the way that sends beams to the first dummy
    bool empty = false;    // nobody around, for pictures of the maps
    bool shields = false;  // shows every shield on oneself instead of the training
    bool victory = false;     // our wizard celebrates
    int walls = 0;            // scripted: stone walls in a circle around the target
    int look = 0;             // the place in the game, which gives hat, emblem, robe, staff and colour
    float turn = 0;           // of our wizard, in degrees, to see it from all sides
    std::optional<WizardLook> wear; // another look with the same colour
    float circle = 0;         // preview of the shrinking circle, 0 = off
    std::string otherArena;   // set when the player picks another arena
    std::vector<PointState> points; // shown as in Capture
    std::vector<Cue> cues;
    std::optional<vec2> watch; // the camera looks here instead of at our wizard
    int follow = 0;            // or at this one
    void restart();
    void push(vec2 from, vec2 speed); // scripted: throws the first dummy
    void skip(float seconds);                // a match goes on without being drawn
    void put(u8 who, vec2 at, float health); // on the stage
    void look_at(vec2 at, float height, float pitch) { freeCamera = true; m_camera = {{at.x, height, at.y}, -kPi / 2, pitch}; } // scripted overviews
    std::vector<std::string> maps; // names of all map files

    const Arena& arena() const { return m_match.arena; }

private:
    void step();
    void stepFight();
    void stepStage();
    WorldView view() const;

    Scene& m_scene;
    const Show m_show;
    Match m_match;
    std::vector<DiceBot> m_bots;
    std::vector<RosterEntry> m_fighters;
    std::array<bool, kMaxPlayers> m_down{};
    vec2 m_ring{0}; // the middle of the fight
    SnapshotMsg m_before, m_now;
    float m_acc = 0, m_time = 0; // seconds into the current repetition
    float m_hold = 0;
    bool m_pressed = false, m_released = false;
    u32 m_seq = 0;
    u8 m_target = kNoActor;
    float m_moved = 0;
    FreeCamera m_camera;
    bool m_looking = false;
    bool m_keys[6]{};
};

} // namespace wz
