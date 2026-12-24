// Game mode rules on top of the World: rounds, scores, respawns, the shrinking circle.
#pragma once
#include "world.hpp"

namespace wz {

struct MatchLimits { int killsToWin = 0; float timeLimit = 0; int roundsToWin = 0; int scoreToWin = 0; }; // 0 = from the balance data

struct PlayerStats { int kills = 0, deaths = 0, score = 0; }; // score = round wins in Last Wizard Standing

struct PointState { // a place to hold in Capture
    u8 owner = kNoActor;    // team
    float hold = 0;         // -1 = held by team 0, 1 = held by team 1
    bool contested = false; // both teams are in the circle: nothing moves
};

class Match {
public:
    struct Entrant { u8 slot; u8 team; };
    Match(const GameData& gd, const Arena& arena, Mode mode, const MatchLimits& limits, const std::vector<Entrant>& players, u32 seed);
    Match(const Match&) = delete;

    void addPlayer(u8 slot, u8 team); // joined while the match is running
    void removePlayer(u8 slot);
    void applyInput(u8 slot, InputCmd in);
    void tick();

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

    int killsToWin, roundsToWin, scoreToWin;
    float timeLimit;

private:
    void startRound();
    void endMatch();
    void respawn(u8 id);
    Spawn pickSpawn(u8 id);
    void scoreDeaths();
    void stepPoints();
    int playersOnTeam(int team) const;
    int playerCount() const;
    std::mt19937 m_rng;
    bool m_finished = false;
    float m_held[2] = {0, 0}; // score in Capture with fractions
};

// Movement and casting are locked during the countdown and after the match. Client prediction uses this too.
void maskInput(InputCmd& in, Phase phase);

} // namespace wz
