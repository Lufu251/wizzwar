// Game mode rules on top of the World: rounds, scores, respawns, the shrinking circle.
#pragma once
#include "world.hpp"
#include <algorithm>

namespace wz {

struct MatchLimits { int killsToWin = 0; float timeLimit = 0; int roundsToWin = 0; int scoreToWin = 0; }; // 0 = from the balance data

struct TrainingOptions { // what a player can choose in training
    int dummies = 5;
    DummyMode mode = DummyMode::Stand;
    bool cooldowns = true;
    DummySpell spell = DummySpell::Mixed;
    bool comeBack = true; // whether a defeated dummy returns after a moment
};

struct PlayerStats { int kills = 0, deaths = 0, score = 0; }; // score = round wins in Last Wizard Standing

struct PointState { // a place to hold in Capture
    u8 owner = kNoActor;    // team
    float hold = 0;         // -1 = held by team 0, 1 = held by team 1
    bool contested = false; // both teams are in the circle: nothing moves
};

class Match {
public:
    struct Entrant { u8 slot; u8 team; MagickSet magicks = kAllMagicks; };
    Match(const GameData& gd, const Arena& arena, Mode mode, const MatchLimits& limits, const std::vector<Entrant>& players, u32 seed);
    Match(const Match&) = delete;

    void addPlayer(u8 slot, u8 team, MagickSet magicks = kAllMagicks); // joined while the match is running
    void leaveField(u8 slot);         // lost the connection: the wizard goes, the place with score and team stays reserved
    void returnPlayer(u8 slot);       // back on the reserved place
    void removePlayer(u8 slot);       // gives up the place, reserved or not
    bool isReserved(u8 slot) const { return m_reserved[slot].on; }
    void applyInput(u8 slot, InputCmd in);
    void tick();

    // Sandbox only
    void setTraining(const TrainingOptions& o);
    void resetTraining(bool spells = false); // health, cooldowns and dummies. spells: also everything that flies, burns or stands around

    float respawnDelay() const;
    bool finished() const { return m_finished; } // back to the lobby
    void finish() { m_finished = true; }

    const GameData gd;
    const Arena arena;
    const Mode mode;
    World world;
    Phase phase = Phase::Countdown;
    float timer = 0;        // seconds left in this phase, or time left in a team match
    float roundTime = 0;    // seconds since the round started
    float safeRadius = 0;   // 0 = no limit in this mode
    int round = 1;
    int teamScore[2] = {0, 0};
    std::vector<PointState> points; // like arena.points, only in Capture
    u8 winner = kNoActor;   // team or slot, depending on mode; kNoActor = draw
    std::array<PlayerStats, kMaxActors> stats{};
    MatchStats record; // everything that is counted for awards and balancing. Nothing in the sandbox

    int killsToWin, roundsToWin, scoreToWin;
    float timeLimit;

private:
    void enter(u8 slot, u8 team, MagickSet magicks);
    void takeOff(u8 slot);
    void startRound();
    void endMatch(MatchEnd why);
    void countTime();
    void respawn(u8 id);
    Spawn pickSpawn(u8 id);
    void findDummyPlaces();
    void scoreDeaths();
    void stepPoints();
    int playersOnTeam(int team) const; // reserved places included
    int playerCount() const;           // only those who are connected
    int reservedCount() const { return int(std::count_if(m_reserved.begin(), m_reserved.end(), [](const Reserved& r) { return r.on; })); }
    struct Reserved { bool on = false; u8 team = 0; MagickSet magicks = 0; };
    std::array<Reserved, kMaxPlayers> m_reserved{};
    std::mt19937 m_rng;
    bool m_finished = false;
    std::vector<Spawn> m_dummyPlaces;
    bool m_comeBack = true; // the dummies
    float m_held[2] = {0, 0}; // score in Capture with fractions
};

// Movement and casting are locked during the countdown and after the match. Client prediction uses this too.
void maskInput(InputCmd& in, Phase phase);

} // namespace wz
