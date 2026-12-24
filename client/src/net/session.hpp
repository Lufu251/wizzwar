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
    std::vector<PointState> points;
};

struct NetStats { int ping = 0; float loss = 0; float correction = 0; int pending = 0; };

class Session {
public:
    enum class State { Offline, Connecting, Joining, Lobby, Match };

    Session();
    ~Session();
    Session(const Session&) = delete;

    void connect(const std::string& host, u16 port, const std::string& name, const std::string& password, bool simulateLag);
    void disconnect();
    void update(double now); // call every frame, before step()

    // Runs one 60 Hz input step: predicts it locally and sends it.
    // Fills in seq and viewTick. Returns the casts this caused, for immediate feedback.
    std::vector<CastEvent> step(InputCmd in);

    void setTeam(int team);
    void setReady(bool ready);
    void vote(const std::string& map, u8 mode); // map: id or empty, mode: Mode or kNoVote
    void leaveSandbox();

    WorldView view(float alpha) const;     // alpha = progress towards the next input step, 0..1
    std::vector<GameEvent> takeEvents();   // events whose time has come
    std::vector<u32> takeRejectedCasts();  // castSeq of our own casts that the server did not accept

    State state = State::Offline;
    std::string error; // why we are offline, empty after a normal disconnect
    u8 slot = 0;
    std::string serverName;
    RosterMsg roster;
    std::unique_ptr<GameData> gd;
    std::unique_ptr<Arena> arena; // set while in a match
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
    const RosterEntry* player(u8 slot) const;

private:
    void openConnection(const ENetAddress& addr);
    void onPacket(const u8* data, size_t n);
    void onSnapshot(SnapshotMsg&& s);
    void onMatchStart(MatchStartMsg&& m);
    void fail(const std::string& why);
    void close();
    void stepGhosts();
    void predictStructure(const CastEvent& c, u32 inputSeq);
    void predictLightning(const CastEvent& c);
    std::vector<vec2> otherWizards() const;
    u32 newestShield(u32 before = ~0u) const; // cast that raised our newest unconfirmed shield, 0 = none
    std::vector<Obb> walls(u32 before = ~0u) const; // solid ones: only beams care about barriers
    double renderTick() const;
    template <class M> void send(const M& m, u8 channel, bool reliable);

    ENetHost* m_host = nullptr;
    ENetPeer* m_peer = nullptr;
    std::unique_ptr<LagProxy> m_proxy;
    struct Resolved { ENetAddress addr{}; std::unique_ptr<LagProxy> proxy; std::string error; };
    std::future<Resolved> m_resolving;
    std::string m_name, m_password;
    double m_now = 0, m_connectStart = 0;
    double m_clockOffset = 0; // server tick = now * 60 + offset
    bool m_haveClock = false;
    u32 m_seq = 0;
    std::deque<InputCmd> m_pending;
    std::deque<SnapshotMsg> m_snaps; // oldest first
    std::vector<GameEvent> m_events; // waiting for their tick
    struct Predicted { u32 castSeq, inputSeq; };
    std::vector<Predicted> m_predicted; // casts the server has not judged yet
    std::vector<u32> m_rejected;
    std::vector<std::pair<u32, u8>> m_shownImpacts; // our projectiles that already burst on a wall here
    std::vector<u32> m_shownBolts;                  // our lightning casts that were already drawn here
    std::map<u32, double> m_wallBorn;               // castSeq of our own walls: when they appeared on this screen
    PlayerCore m_prevSelf;
    vec2 m_smooth{0}; // remaining visual correction
    float m_lastCorrection = 0;
};

} // namespace wz
