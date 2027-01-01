// Game mode rules on top of the World: rounds, scores, respawns, the shrinking circle.
#pragma once
#include "bot.hpp"
#include "night.hpp"
#include "world.hpp"
#include <algorithm>
#include <memory>

namespace wz {

struct MatchLimits { int killsToWin = 0; float timeLimit = 0; int roundsToWin = 0; int scoreToWin = 0; float respawnDelay = 0; }; // 0 = from the balance data

struct TrainingOptions { // what a player can choose in training
    int dummies = 5;
    DummyMode mode = DummyMode::Stand;
    bool cooldowns = true;
    DummySpell spell = DummySpell::Mixed;
    bool comeBack = true; // whether a defeated dummy returns after a moment
    Foe foe = Foe::None;  // enemies of The Long Night instead. They do what they always do
    BotLevel bot = BotLevel::None; // or bots, as in a match. Only without a foe
};

struct PlayerStats { int kills = 0, deaths = 0, score = 0; }; // score = round wins in Last Wizard Standing

class Match {
public:
    struct Entrant { u8 slot; u8 team; MagickSet magicks = kAllMagicks; BotLevel bot = BotLevel::None; };
    Match(const GameData& gd, const Arena& arena, Mode mode, const MatchLimits& limits, const std::vector<Entrant>& players, u32 seed);
    Match(const Match&) = delete;

    void addPlayer(u8 slot, u8 team, MagickSet magicks = kAllMagicks); // joined while the match is running
    void leaveField(u8 slot);         // lost the connection: the wizard goes, the place with score and team stays reserved
    void returnPlayer(u8 slot);       // back on the reserved place
    void removePlayer(u8 slot);       // gives up the place, reserved or not
    // Somebody else plays this wizard from now on, a person or a bot: same place, team, score and health. A person gets a moment to look around
    void takeOver(u8 slot, BotLevel by, MagickSet magicks);
    BotLevel botLevel(u8 slot) const { return slot < kMaxPlayers && m_crew ? m_crew->bots[slot].level() : BotLevel::None; }
    static constexpr float kTakeOverProtection = 2; // seconds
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
    int round = 1;          // The Long Night: the wave
    int foesLeft = 0;       // The Long Night: enemies of this wave that are not defeated yet
    int felled = 0;         // The Long Night: and those that are, of all waves
    int group = 0;          // The Long Night: the most wizards that were in it at the same time, bots included
    Twist twist() const;    // The Long Night: what is special about this wave, or in the pause about the next one
    int teamScore[2] = {0, 0};
    std::vector<PointState> points; // like arena.points, only in Capture
    u8 winner = kNoActor;   // team or slot, depending on mode; kNoActor = draw
    std::array<PlayerStats, kMaxActors> stats{};
    MatchStats record; // everything that is counted for awards and balancing. Nothing in the sandbox

    int peopleCount() const;           // without bots
    bool botsAlone = false; // goes on when only bots are left, for tests and measurements

    int killsToWin, roundsToWin, scoreToWin;
    float timeLimit, respawnTime;

private:
    struct Crew { // only if there are bots or enemies
        Crew(const Arena& a, u32 seed) : nav(a), foes(seed), night(seed + 1) {}
        NavGrid nav;
        Foes foes;
        Night night;
        Eyes eyes;
        std::array<Bot, kMaxActors> bots; // the last ones only in practice
    };
    void setBot(u8 slot, BotLevel level);
    Crew& crew();
    void runBots();
    void runFoes();
    void stepNight();
    void beginWave();
    void breathe();            // the wave is over: everyone is well again, and the fallen return
    int standing() const;      // wizards of The Long Night who are not down
    bool onlyBotsFight() const; // people are in the match, but all of them are out of this round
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
    int playerCount() const;           // only those who are connected, and bots
    int reservedCount() const { return int(std::count_if(m_reserved.begin(), m_reserved.end(), [](const Reserved& r) { return r.on; })); }
    struct Reserved { bool on = false; u8 team = 0; MagickSet magicks = 0; };
    std::array<Reserved, kMaxPlayers> m_reserved{};
    std::unique_ptr<Crew> m_crew;
    std::mt19937 m_rng;
    bool m_finished = false;
    std::vector<Spawn> m_dummyPlaces;
    bool m_comeBack = true; // the dummies
    Foe m_foe = Foe::None;  // what they are
    BotLevel m_rivals = BotLevel::None;
    float m_held[2] = {0, 0}; // score in Capture with fractions
};

// Movement and casting are locked during the countdown and after the match. Client prediction uses this too.
void maskInput(InputCmd& in, Phase phase);

} // namespace wz
