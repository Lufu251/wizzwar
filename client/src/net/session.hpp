// Connection to a server: lobby state, prediction of the local wizard, interpolation of everyone else.
// Has no rendering or input code, so the tests run it headless.
#pragma once
#include "lagproxy.hpp"
#include "protocol.hpp"
#include <deque>
#include <enet/enet.h>
#include <future>
#include <map>
#include <memory>
#include <optional>

namespace wz {

inline constexpr double kInterpTicks = 6; // other wizards are drawn 100 ms in the past

struct Ghost { // a projectile of ours, shown before the server confirms it
    u32 castSeq;
    u8 index;
    ProjectileKind kind;
    ElementSet spell;
    vec2 pos, vel;
    float radius, life;
    bool hidden = false;      // has hit something and waits for the server's verdict
    float hiddenFor = 0;
    bool atWizard = false;    // it hit a wizard: stays visible against them for a moment
    u8 victim = kNoActor;     // which one
    u8 missed = kNoActor;     // the server says that it did not hit this one
};

struct GhostWall { // a wall or mine of ours, shown at once and kept in step with our own clock
    u32 castSeq, inputSeq;
    StructureState look;
    double born;
};

struct WorldView { // what to draw this frame
    std::vector<ActorState> actors;
    std::vector<ProjectileState> projectiles;
    std::vector<StructureState> structures;
    Phase phase = Phase::Lobby;
    float timer = 0, safeRadius = 0, respawnIn = 0;
    int round = 0, teamScore[2]{};
    u8 winner = kNoActor;
    int foesLeft = 0, felled = 0; // The Long Night
    int group = 0;                // same: the most wizards that were in it at the same time
    Twist twist{};
    std::vector<PointState> points;
};

struct NetStats { int ping = 0; float loss = 0; float correction = 0; int pending = 0; };

struct Place { // what it takes to come back to a match after a lost connection
    std::string host, name;
    u16 port = 0;
    Token token;
    int seconds = 0;       // how long the server reserves it
    bool password = false; // the server wants one. It is never stored
};

class Session {
public:
    enum class State { Offline, Connecting, Joining, Lobby, Match, Lost }; // Lost: the last picture stays, and it keeps trying to come back

    Session();
    ~Session();
    Session(const Session&) = delete;

    void connect(const std::string& host, u16 port, const std::string& name, const std::string& password, bool simulateLag, bool local = false, Token hostKey = {}); // local: a server in this program. hostKey: shows it that we started it
    void comeBack(const Place& p, const std::string& password, double secondsLeft); // for after a crash
    void disconnect(); // on purpose: a reserved place is given up
    void update(double now); // call every frame, before step()

    // Runs one 60 Hz input step: predicts it locally and sends it.
    // Fills in seq and viewTick. Returns the casts this caused, for immediate feedback.
    std::vector<CastEvent> step(InputCmd in);

    void setTeam(int team);
    void setReady(bool ready);       // during the results: for the next match already
    void toLobby();                  // seen enough of the results
    void kick(u8 slot);              // same
    void setup(const SetupMsg& m);   // what is played next. Only for whoever started the server
    void joinMatch(); // from the lobby into the running match
    void watch(bool on);      // only watch from now on, or play again. In a running match too
    bool watching() const { return isWatcher(slot); } // no wizard is ours, and nothing that we press counts
    const RosterEntry* me() const; // in the list of the players or of those who watch
    void shuffleTeams();
    void voteBots(u8 bots, BotLevel level = BotLevel::None); // both together. kNoVote and None = no opinion
    void vote(const std::string& map, u8 mode, bool rematch = false); // map: id or empty, mode: Mode or kNoVote
    void setLook(u16 code) { m_look = code; } // see looks.hpp. The others see it at once
    void setMagicks(MagickSet m) { m_magicks = m; } // to take along: from the next match on, in the sandbox at once. The server hears of it in update()
    void leaveSandbox();
    void training(const TrainingOptions& o, int reset = 0); // 1: health, cooldowns and dummies, 2: also the spells

    WorldView view(float alpha) const;     // alpha = progress towards the next input step, 0..1
    std::vector<GameEvent> takeEvents();   // events whose time has come
    std::vector<u32> takeRejectedCasts();  // castSeq of our own casts that the server did not accept

    State state = State::Offline;
    std::string error; // why we are offline, empty after a normal disconnect
    Place place;       // has a token while there is something to come back to
    double secondsLeft() const { return std::max(0.0, m_deadline - m_now); } // while Lost
    bool wrongPassword = false; // that is why we are offline
    bool wantsPassword = false; // the same, or none was given
    u8 slot = 0;
    std::string serverName;
    RosterMsg roster;
    RecordsMsg records; // the best nights of this server, if it keeps them
    std::optional<double> startsIn() const { return m_startsAt < 0 ? std::nullopt : std::optional(std::max(0.0, m_startsAt - m_now)); } // seconds, while the lobby counts down
    std::vector<Award> awards;    // at the end of a match
    std::vector<MatchLine> lines; // same: what everyone did
    int fought = 0;               // same: seconds
    OwnTimes times() const { return m_snaps.empty() ? OwnTimes{} : m_snaps.back().times; } // of what is on our wizard
    void signal(Signal kind, vec2 pos = {0, 0});  // to the others, or only to the team
    std::vector<SignalMsg> takeSignals();         // from everyone, us included
    std::unique_ptr<GameData> rules; // the balance of this server, from the lobby on. For the interface
    std::unique_ptr<GameData> gd;    // of the match
    std::shared_ptr<Arena> arena; // set while in a match. The picture holds on to it until it shows something else
    MatchStartMsg matchInfo;      // the JSON fields are cleared after use
    int matchCounter = 0;         // changes whenever a new match starts
    PlayerCore self;              // predicted
    std::vector<Ghost> ghosts;
    std::vector<GhostWall> ghostWalls;
    u32 newestTick() const { return m_snaps.empty() ? 0 : m_snaps.back().tick; }
    GameEvent lastDeath;           // the newest one, also if it is not shown yet
    std::vector<WelcomeMsg::MapInfo> serverMaps; // its rotation
    double presentationLag = 0;   // seconds; slow motion shows the world this much later
    std::shared_ptr<LagSettings> lag = std::make_shared<LagSettings>();
    NetStats stats() const;
    const RosterEntry* player(u8 slot) const; // nobody who only watches
    const RosterEntry* known(u8 slot) const; // also those who have just left: their last moments are still on the screen
    std::vector<RosterEntry> everyone;       // the same as a list
    int connected() const { return int(std::count_if(roster.players.begin(), roster.players.end(), [&](const RosterEntry& p) { return p.lostFor == 0 && (!roster.inMatch || p.playing); })); } // while a match runs: only those in it

private:
    void startConnection();
    void openConnection(const ENetAddress& addr);
    void finishLeaving();
    void hangUp(); // ends the connection, keeps what is on the screen
    void lose();
    void onPacket(const u8* data, size_t n);
    void onSnapshot(SnapshotMsg&& s);
    void onMatchStart(MatchStartMsg&& m);
    void fail(const std::string& why);
    void close();
    void stepGhosts();
    void flyGhost(Ghost& g, const std::vector<Obb>& walls, const std::vector<LightningTarget>& others);
    void resumeGhosts(const SnapshotMsg& snap); // those that the server lets fly on
    void watchIncoming();
    // Rocks and shards of others. The server lets them start a little ahead, and tells how they ended as soon as it knows. On the
    // screen each one leaves the hand and flies all the way, and its burst waits for it
    struct Flying {
        ProjectileState look;
        u32 tick;             // of the first snapshot that had it
        vec2 hand, dir;       // where it came from
        float flown;          // metres from there at that tick
        double start = 0;     // when it is first drawn, in server ticks
        float ahead = 0;      // how far it had flown by then: it catches up on that
        float end = -1;       // how far it got, once that is known
        bool onUs = false;    // it hit us
        float atUs = 0;       // nearUs(), as long as we stand
        double gone = 1e18;   // the server no longer has it, whatever became of it
        bool burst = false;   // that has been shown
        double touched = -1;  // when it reached us on this screen: waits there for the server
        float at = 0;
    };
    std::vector<Flying> m_flying;
    Flying* flying(u8 owner, u32 castSeq, int index);
    void takeOff(ProjectileState look, u32 tick, const SnapshotMsg& snap);
    float endOf(const Flying& f) const;
    float drawnAt(const Flying& f, double tick) const; // metres from the hand
    struct Ended { u8 owner, index; u32 castSeq, tick; };
    std::vector<Ended> m_ended; // ours: burst already, but the snapshots on the screen still have them
    float m_lead = 0;           // ticks from the newest state of the server to the one that our next input meets
    float nearUs(vec2 hand, vec2 dir) const; // 0..1: whether something on this line comes at us
    double drawnTick(float atUs) const { return renderTick() + double(atUs) * (kInterpTicks + double(m_lead)); }
    void drawFlying(WorldView& v, const SnapshotMsg& a) const;
    void onImpact(const GameEvent& e);
    void predictStructure(const CastEvent& c, u32 inputSeq);
    void predictLightning(const CastEvent& c);
    std::vector<vec2> otherWizards() const; // as the server has last seen them
    // The cast that raised our newest unconfirmed walls (or laid the newest mines), 0 = none. They replace the set before, as on the server
    u32 newestSet(bool mines, u32 before = ~0u) const;
    std::vector<Obb> walls(u32 before = ~0u) const; // solid ones: only beams care about barriers
    double renderTick() const;
    template <class M> void send(const M& m, u8 channel, bool reliable);

    ENetHost* m_host = nullptr;
    ENetPeer* m_peer = nullptr;
    std::unique_ptr<LagProxy> m_proxy;
    struct Leaving { ENetHost* host; std::unique_ptr<LagProxy> proxy; std::chrono::steady_clock::time_point until; };
    std::vector<Leaving> m_leaving; // earlier connections whose goodbye is still on its way
    struct Resolved { ENetAddress addr{}; std::unique_ptr<LagProxy> proxy; std::string error; };
    std::future<Resolved> m_resolving;
    std::string m_name, m_password;
    bool m_local = false, m_simulateLag = false;
    Token m_hostKey;
    std::string m_address;
    u16 m_port = 0;
    ENetAddress m_resolved{}; // port 0 = not looked up yet
    double m_heardAt = 0, m_deadline = 0, m_tryAt = 0;
    u32 m_heardPackets = 0; // of this connection, see update()
    bool m_welcome = false; // while Lost: the server has taken us back, the match follows
    double m_now = 0, m_connectStart = 0, m_startsAt = -1;
    double m_clockOffset = 0; // server tick = now * 60 + offset
    bool m_haveClock = false;
    u32 m_seq = 0;
    std::deque<InputCmd> m_pending;
    std::deque<SnapshotMsg> m_snaps; // oldest first
    std::vector<GameEvent> m_events; // waiting for their tick
    std::vector<SignalMsg> m_signals;
    struct Predicted { u32 castSeq, inputSeq; };
    std::vector<Predicted> m_predicted; // casts the server has not judged yet
    std::vector<u32> m_rejected;
    std::vector<std::pair<u32, u8>> m_shownImpacts; // our projectiles that already burst on a wall here
    std::vector<u32> m_shownBolts;                  // our lightning casts that were already drawn here
    std::map<u32, double> m_wallBorn;               // castSeq of our own walls: when they appeared on this screen
    PlayerCore m_prevSelf;
    u16 m_look = 0, m_knownLook = 0;
    MagickSet m_magicks = kDefaultMagicks, m_knownMagicks = 0; // what the player wants, and what the server knows
    std::vector<vec2> m_others; // where the other wizards stand for the prediction: after our own Swap already at their new place
    vec2 m_smooth{0}; // remaining visual correction
    float m_lastCorrection = 0;
};

} // namespace wz
