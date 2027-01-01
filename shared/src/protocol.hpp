// Everything that goes over the wire.
#pragma once
#include "looks.hpp"
#include "awards.hpp"
#include "bytes.hpp"
#include "core.hpp"
#include "match.hpp"
#include <optional>

namespace wz {

constexpr u32 kProtocolVersion = 24; // bump on any change to this file, PlayerCore or stepCore
constexpr u16 kDefaultPort = 27500;
constexpr u32 kLocalTimeout = 60000; // ms. Training: nothing gets lost within one computer, but a window can hang for a while when it is dragged

// ENet channels
constexpr u8 kChControl = 0; // reliable
constexpr u8 kChState = 1;   // unreliable: inputs and snapshots
constexpr u8 kChEvents = 2;  // reliable: game events
constexpr int kChannels = 3;

constexpr u32 kGoodbye = 0x57495a5a; // sent with the disconnect by whoever leaves on purpose. After a timeout ENet reports 0
constexpr double kMaxSilence = 8;    // seconds without any sign of life: then the connection counts as lost
constexpr u32 kEnetTimeout = 20000;  // ms, for ENet's own limit. It only looks at packets without an answer, so with a short limit it ends connections that work again
constexpr int kMaxReconnectSeconds = 600;
constexpr const char* kWrongPassword = "Wrong password.";

// Proves that somebody is the player who lost the connection. All zeros = none
struct Token {
    std::array<u64, 2> v{};
    explicit operator bool() const { return v[0] || v[1]; }
    bool operator==(const Token&) const = default;
};

// Who watches has a number of their own, which is never that of a wizard or an enemy
constexpr int kMaxWatchers = 4;
constexpr u8 kFirstWatcher = kMaxActors;
constexpr bool isWatcher(int slot) { return slot >= kFirstWatcher && slot < kFirstWatcher + kMaxWatchers; }
template <class A> void serializeSlot(A& a, u8& slot) { // of anybody who is connected
    a.raw(slot);
    if constexpr (A::reading) if (slot >= kMaxPlayers && !isWatcher(slot)) a.fail();
}

constexpr size_t kMaxName = 16, kMaxPassword = 64, kMaxServerName = 32, kMaxClientPacket = 1200;
constexpr int kMaxInputsPerPacket = 12;

enum class Msg : u8 { Hello, SetTeam, SetReady, Vote, Watch, Inputs, Reject, Welcome, Roster, MatchStart, Snapshot, Events, Training, Shuffle, Awards, Magicks, Signal, Kick, Records, BotVote, Count }; // Hello and Reject keep their numbers, so that other versions can be told why they do not fit

// ---- client to server

template <class A> void serializeLook(A& a, u16& look) {
    a.raw(look);
    if constexpr (A::reading) if (!validLook(look)) a.fail();
}

struct HelloMsg {
    static constexpr Msg kId = Msg::Hello;
    u32 version = kProtocolVersion; // must stay the first field forever
    std::string name, password;
    Token token; // to take a reserved place again
    MagickSet magicks = kDefaultMagicks; // like MagicksMsg, for those who get straight into a running match
    Token hostKey; // proves that this server was started by the game of this player
    u16 look = 0;  // see looks.hpp
    template <class A> void serialize(A& a) { a.raw(version); a.str(name, 64); a.str(password, kMaxPassword); a.raw(token.v[0]); a.raw(token.v[1]); a.raw(magicks); a.raw(hostKey.v[0]); a.raw(hostKey.v[1]); serializeLook(a, look); }
};
struct SetTeamMsg {
    static constexpr Msg kId = Msg::SetTeam;
    u8 team = 0;
    template <class A> void serialize(A& a) { a.en(team, 2); }
};
struct WatchMsg { // from the players to those who only watch, or back. In a running match it counts at once
    static constexpr Msg kId = Msg::Watch;
    u8 on = 1;
    template <class A> void serialize(A& a) { a.en(on, 2); }
};
constexpr u8 kJoinMatch = 2, kToLobby = 3;
struct SetReadyMsg {
    static constexpr Msg kId = Msg::SetReady;
    // During the results: 1 = ready for the next match already. Once everyone has said something, the results are over.
    // kJoinMatch: into the running match, and nothing if it is over by now. kToLobby: seen enough of the results, but not ready
    u8 ready = 0;
    template <class A> void serialize(A& a) { a.en(ready, 4); }
};
struct MagicksMsg { // what this player takes along: from the next match on, in the sandbox at once. The server takes no more than there are slots. The look counts at once
    static constexpr Msg kId = Msg::Magicks;
    MagickSet magicks = 0;
    u16 look = 0;
    template <class A> void serialize(A& a) { a.raw(magicks); serializeLook(a, look); }
};
struct ShuffleMsg { // mixes the teams in the lobby
    static constexpr Msg kId = Msg::Shuffle;
    template <class A> void serialize(A&) {}
};
constexpr u8 kNoVote = 0xff;
struct VoteMsg { // for the next match, replaces the previous vote of this player
    static constexpr Msg kId = Msg::Vote;
    std::string map;   // empty = no vote
    u8 mode = kNoVote; // Mode
    u8 rematch = 0;    // the card for the last map and mode, not the map alone
    template <class A> void serialize(A& a) { a.str(map, 64); a.raw(mode); a.en(rematch, 2); }
};
inline const char* modeKey(u8 mode) { return mode == u8(Mode::TeamDeathmatch) ? "tdm" : mode == u8(Mode::LastWizardStanding) ? "lws" : mode == u8(Mode::Capture) ? "capture" : mode == u8(Mode::LongNight) ? "night" : "map"; } // as in server.json
inline u8 modeFromKey(const std::string& key) { // kNoVote: the one of the map
    for (int m = 1; m < kModeCount; ++m)
        if (key == modeKey(u8(m))) return u8(m);
    return kNoVote;
}
enum class BotGroup : u8 { Blue, Red, All, Count }; // All: in the modes without teams
constexpr size_t kBotGroups = size_t(BotGroup::Count);
struct BotChoice { // for one group
    u8 bots = kNoVote;               // how many, kNoVote = no opinion
    BotLevel level = BotLevel::None; // how strong, same with None
    template <class A> void serialize(A& a) { a.raw(bots); a.en(level, int(BotLevel::Count)); if constexpr (A::reading) if (bots != kNoVote && bots >= kMaxPlayers) a.fail(); }
    bool operator==(const BotChoice&) const = default;
};
struct BotVoteMsg { // the bots of one group in the next matches. Stays until this player says something else or leaves
    static constexpr Msg kId = Msg::BotVote;
    BotGroup group = BotGroup::All;
    BotChoice choice;
    template <class A> void serialize(A& a) { a.en(group, int(BotGroup::Count)); choice.serialize(a); }
};
struct PlaySetup { // a match against bots, without other people
    int wizards = 6;            // with the player. Only where there are no sides to choose
    BotLevel bots = BotLevel::Normal; // those against us
    u8 mode = u8(Mode::TeamDeathmatch);
    std::string map;            // empty = another one every time
    int friends = 2, foes = 3;  // bots on each side: the blue one, with the player, and the red one
    BotLevel friendLevel = BotLevel::Normal;
    bool watch = false;         // the player only watches

    bool sides() const { return mode == u8(Mode::TeamDeathmatch) || mode == u8(Mode::Capture); }
    int least() const { return mode == u8(Mode::LongNight) ? 1 : 2; } // nobody needs a bot for the night
    void fit() { // no more wizards than there is room for, and somebody on each side
        const int me = !watch;
        wizards = std::clamp(wizards, least(), kMaxPlayers);
        friends = std::clamp(friends, 1 - me, kMaxPlayers - 1 - me);
        foes = std::clamp(foes, 1, kMaxPlayers - me - friends);
    }
    bool operator==(const PlaySetup&) const = default;
};
struct KickMsg { // only from the player whose game runs this server: somebody has to go
    static constexpr Msg kId = Msg::Kick;
    u8 slot = 0;
    template <class A> void serialize(A& a) { serializeSlot(a, slot); }
};
struct HostSetup { // a game that friends can join: what stands in server.json for a server program. Stays as it is while the game is open
    std::string name, password;
    int port = kDefaultPort;
    u8 places = kMaxPlayers, watchers = kMaxWatchers;
    bool voting = true;         // on the next map and mode
    bool voteBots = true;       // and on the bots
    u8 botPlaces = 4;           // bots fill up to this many, 0 = no bots
    BotLevel bots = BotLevel::Normal;
    bool teamBots = false;      // in modes with two teams: what follows, instead of filling them up evenly
    std::array<BotChoice, 2> sides{{{2, BotLevel::Normal}, {3, BotLevel::Normal}}}; // blue and red
    u8 mode = kNoVote;          // Mode, kNoVote = by vote
    std::vector<std::string> maps; // the rotation, empty = all there are
    bool fitMaps = true;        // skip those that are too small or too large
    u16 kills = 0, score = 0, rounds = 0, seconds = 0; // to win, and the longest match. 0 = as in the balance data
    u8 countdown = 30;
    u16 reconnect = 60;         // seconds
    bool nights = true, matchLog = false; // keep the best nights, and statistics
    static constexpr int kMostKills = 1000, kMostScore = 10000, kMostRounds = 100, kMostSeconds = 36000, kMostCountdown = 60; // as in server.json
    bool operator==(const HostSetup&) const = default;
};
struct TrainingMsg { // only for the training that a player started themselves
    static constexpr Msg kId = Msg::Training;
    u8 dummies = 0;
    DummyMode mode{};
    u8 cooldowns = 1, reset = 0; // reset 2: also the spells
    DummySpell spell{};
    u8 comeBack = 1;
    Foe foe = Foe::None;
    BotLevel bot = BotLevel::None;
    template <class A> void serialize(A& a) {
        a.en(foe, kFoeCount);
        a.en(bot, int(BotLevel::Count));
        a.en(dummies, kMaxDummies + 1);
        a.en(mode, int(DummyMode::Count));
        a.en(cooldowns, 2);
        a.en(reset, 3);
        a.en(spell, int(DummySpell::Count));
        a.en(comeBack, 2);
    }
};
struct InputsMsg { // the newest inputs, oldest first; repeats unacknowledged ones so a lost packet costs nothing
    static constexpr Msg kId = Msg::Inputs;
    u8 matchId = 0;
    std::vector<InputCmd> cmds;
    template <class A> void serialize(A& a) {
        a.raw(matchId);
        a.size(cmds, kMaxInputsPerPacket);
        for (InputCmd& c : cmds) {
            a.raw(c.seq);
            a.raw(c.viewTick);
            a.quant(c.aim.x, 256);
            a.quant(c.aim.y, 256);
            a.en(c.buttons, 32);
            a.en(c.pressCount, kMaxPressesPerInput + 1);
            for (int i = 0; i < c.pressCount; ++i) a.en(c.presses[i], kBasicElementCount);
        }
    }
};

// What wizards can tell each other without a chat. Pings mark a place for the own team, emotes appear next to the wizard for everyone
enum class Signal : u8 { Look, Danger, Help, Attack, Defend, Hello, Thanks, Sorry, WellPlayed, Laugh, NeedHelp, Count };
constexpr int kPings = 5, kEmotes = int(Signal::Count) - kPings;
constexpr bool isPing(Signal s) { return int(s) < kPings; }
constexpr float kSignalBurst = 3, kSignalsPerSecond = 0.5f; // a few at once, then one every other second
struct SignalMsg { // both ways. The server fills in who it is and leaves out whom it does not concern
    static constexpr Msg kId = Msg::Signal;
    u8 matchId = 0, slot = 0;
    Signal kind{};
    vec2 pos{0}; // of a ping
    template <class A> void serialize(A& a) {
        a.raw(matchId);
        a.en(slot, kMaxPlayers);
        a.en(kind, int(Signal::Count));
        a.quant(pos.x, 256);
        a.quant(pos.y, 256);
    }
};

// ---- server to client

struct RejectMsg {
    static constexpr Msg kId = Msg::Reject;
    u32 version = kProtocolVersion;
    std::string reason;
    template <class A> void serialize(A& a) { a.raw(version); a.str(reason, 256); }
};
struct WelcomeMsg {
    static constexpr Msg kId = Msg::Welcome;
    u8 slot = 0;
    Token token;               // for coming back after a lost connection. None if this server does not reserve places
    u16 reconnectSeconds = 0;  // how long it does
    std::string serverName;
    std::string balance; // merged balance JSON
    struct MapInfo { std::string id; u64 checksum = 0; };
    std::vector<MapInfo> maps; // the rotation, to compare with our own files
    template <class A> void serialize(A& a) {
        serializeSlot(a, slot);
        a.raw(token.v[0]);
        a.raw(token.v[1]);
        a.raw(reconnectSeconds);
        if constexpr (A::reading) if (reconnectSeconds > kMaxReconnectSeconds) a.fail();
        a.str(serverName, 64);
        a.str(balance, 128 * 1024);
        a.size(maps, 64);
        for (MapInfo& m : maps) { a.str(m.id, 64); a.raw(m.checksum); }
    }
};
struct RosterEntry {
    u8 slot = 0;
    std::string name;
    u8 team = 0, ready = 0;
    u16 ping = 0;
    i16 kills = 0, deaths = 0, score = 0;
    u8 mapVote = kNoVote, modeVote = kNoVote; // index into candidates, Mode
    u16 lostFor = 0; // the connection is lost: seconds until the place is free again
    u8 playing = 0;  // in the running match. The others wait in the lobby
    BotLevel bot = BotLevel::None;
    u16 look = 0; // see looks.hpp
    std::array<BotChoice, kBotGroups> botVotes; // which bots they want
    template <class A> void serialize(A& a) {
        serializeSlot(a, slot);
        a.str(name, 64);
        a.en(team, 2);
        a.en(ready, 2);
        a.raw(ping); a.raw(kills); a.raw(deaths); a.raw(score);
        a.raw(mapVote); a.raw(modeVote); a.raw(lostFor);
        a.en(playing, 2);
        a.en(bot, int(BotLevel::Count));
        serializeLook(a, look);
        for (BotChoice& b : botVotes) b.serialize(a);
    }
};
struct MapChoice { // a map that can be voted for
    std::string id, title;
    u8 least = 1, most = 8;
    MapSize size = MapSize::Duel;
    u8 rematch = 0; // the last match once more, with its mode
    Mode mode = Mode::TeamDeathmatch; // of the rematch
};
constexpr u16 kNoCountdown = 0xffff;
constexpr u8 kNoTeam = 0xff, kNoShuffle = 0xff;
struct RosterMsg { // lobby and scoreboard
    static constexpr Msg kId = Msg::Roster;
    u8 inMatch = 0; // a match is running, with or without us
    Mode mode = Mode::TeamDeathmatch;
    std::string mapTitle, notice, mapId;
    u8 maxPlayers = 8, mapMin = 1, mapMax = 8;
    MapSize mapSize = MapSize::Duel;
    std::vector<MapChoice> candidates; // empty = no vote on the map
    u8 modeVote = 0;                   // the mode can be voted on
    u8 nights = 0;                     // there is a map for The Long Night
    u16 startsIn = kNoCountdown;       // lobby: milliseconds until the match starts. 0 = only waits for a team
    u8 countdown = 0;                  // how many seconds that takes once more than half are ready. 0 = only when everyone is
    u8 rematch = 0;                    // the next match is the rematch, not only the same map
    u8 waitFor = kNoTeam;              // team without a ready wizard
    u8 shuffleIn = kNoShuffle;         // seconds until the teams can be mixed (again), kNoShuffle = not at all
    i16 teamScore[2]{};                // of the running match, for those in the lobby
    u16 timeLeft = 0;                  // same, in seconds
    u8 round = 0;                      // same
    u8 botPlaces = 0;                  // bots fill up to this many places, 0 = no bots
    u8 voteBots = 0;                   // the bots can be voted on: how many, and how strong
    std::array<BotChoice, kBotGroups> bots; // what counts, by vote or as the host wants. kNoVote = they fill up. The strength is always known
    u8 host = kNoActor;                // slot of the player whose game runs this server
    u8 watchPlaces = 0;                // how many may watch
    std::vector<RosterEntry> players;  // with the bots
    std::vector<RosterEntry> watchers; // whoever only watches. "playing": the match that is running
    template <class A> void serialize(A& a) {
        a.en(inMatch, 2);
        a.en(mode, kModeCount);
        a.str(mapTitle, 64);
        a.str(notice, 200);
        a.raw(maxPlayers);
        a.str(mapId, 64);
        a.raw(mapMin);
        a.raw(mapMax);
        a.en(mapSize, 3);
        a.size(candidates, 64);
        for (MapChoice& m : candidates) {
            a.str(m.id, 64);
            a.str(m.title, 64);
            a.raw(m.least);
            a.raw(m.most);
            a.en(m.size, 3);
            a.en(m.rematch, 2);
            a.en(m.mode, kModeCount);
        }
        a.en(modeVote, 2);
        a.en(nights, 2);
        a.raw(startsIn);
        a.raw(countdown);
        a.en(rematch, 2);
        a.raw(waitFor);
        a.raw(shuffleIn);
        a.raw(teamScore[0]);
        a.raw(teamScore[1]);
        a.raw(timeLeft);
        a.raw(round);
        a.en(botPlaces, kMaxPlayers + 1);
        a.en(voteBots, 2);
        for (BotChoice& b : bots) b.serialize(a);
        a.raw(host);
        a.en(watchPlaces, kMaxWatchers + 1);
        a.size(players, kMaxPlayers);
        for (RosterEntry& p : players) p.serialize(a);
        a.size(watchers, kMaxWatchers);
        for (RosterEntry& p : watchers) p.serialize(a);
        if constexpr (A::reading) // nobody in the wrong list
            if (std::any_of(players.begin(), players.end(), [](const RosterEntry& p) { return isWatcher(p.slot); }) || std::any_of(watchers.begin(), watchers.end(), [](const RosterEntry& p) { return !isWatcher(p.slot); })) a.fail();
    }
};
struct MatchStartMsg {
    static constexpr Msg kId = Msg::MatchStart;
    u8 matchId = 0, slot = 0; // slot: whoever takes over from a bot gets its place
    Mode mode = Mode::Sandbox;
    std::string mapId, mapJson, balance;
    u64 mapSum = 0;
    u16 killsToWin = 0, roundsToWin = 0, scoreToWin = 0;
    template <class A> void serialize(A& a) {
        a.raw(matchId);
        serializeSlot(a, slot);
        a.en(mode, kModeCount);
        a.str(mapId, 64);
        a.str(mapJson, 512 * 1024);
        a.raw(mapSum);
        a.str(balance, 128 * 1024);
        a.raw(killsToWin);
        a.raw(roundsToWin);
        a.raw(scoreToWin);
    }
};

enum StatusBits : u8 { StWet = 1, StBurning = 2, StChilled = 4, StFrozen = 8, StHaste = 16, StProtected = 32, StAlive = 64, StDummy = 128 }; // StDummy: also the enemies of The Long Night, but not the bots of practice

template <class A> void serializeElements(A& a, ElementSet& s) { // 3 x 4 bits
    u16 bits = 0;
    if constexpr (!A::reading)
        for (int i = 0; i < kQueueSize; ++i) bits |= u16((i < s.n ? int(s.e[i]) : 15) << (4 * i));
    a.raw(bits);
    if constexpr (A::reading) {
        s.clear();
        for (int i = 0; i < kQueueSize; ++i)
            if (int v = bits >> (4 * i) & 15; v < kElementCount) s.add(Element(v));
    }
}
template <class A> void serializePos(A& a, vec2& v) { a.quant(v.x, 256); a.quant(v.y, 256); }
template <class A> void serializeAngle(A& a, float& v) { // any number of turns: only the direction counts
    if constexpr (!A::reading) v = wrapAngle(v);
    a.quant(v, 32767 / 7.f);
}

struct ActorState {
    u8 id = 0, status = 0;
    vec2 pos{0};
    float facing = 0, health = 0;
    ElementSet queue, spell;
    CastState cast = CastState::None;
    float castTime = 0;
    u8 frost = 0;       // on the wet, 255 = about to freeze
    u16 resistMask = 0; // one bit per element. Life: a heal shield is at work
    Foe foe = Foe::None;
    float most = 0;     // enemies: their full health. It has no limit, so what they have left is sent as a share of it
    u8 state = 0;       // enemies: FoeState
    Element aspect = Element::None; // enemies: a champion of this element
    template <class A> void serialize(A& a) {
        a.en(foe, kFoeCount);
        if (foe != Foe::None) {
            u16 share = most > 0 ? u16(std::min(65535.f, std::ceil(glm::clamp(health / most, 0.f, 1.f) * 65535))) : u16(0);
            a.f32(most), a.raw(share), a.raw(state), a.raw(aspect);
            if constexpr (A::reading) {
                health = most * float(share) / 65535;
                if (aspect != Element::None && int(aspect) >= kElementCount) a.fail();
            }
        }
        a.en(id, kMaxActors);
        a.raw(status);
        serializePos(a, pos);
        serializeAngle(a, facing);
        if (foe == Foe::None) a.quant(health, 100);
        serializeElements(a, queue);
        serializeElements(a, spell);
        a.en(cast, 4);
        a.quant(castTime, 256);
        a.raw(frost);
        a.raw(resistMask);
    }
};
struct ProjectileState {
    u16 id = 0;
    u8 owner = 0;
    ProjectileKind kind{};
    ElementSet spell;
    vec2 pos{0}, vel{0};
    u32 castSeq = 0;
    u8 index = 0;
    template <class A> void serialize(A& a) {
        a.raw(id);
        a.en(owner, kMaxActors);
        a.en(kind, 2);
        serializeElements(a, spell);
        serializePos(a, pos);
        serializePos(a, vel);
        a.raw(castSeq);
        a.raw(index);
    }
};
struct StructureState {
    u16 id = 0;
    u8 owner = 0; // kNoActor: laid by nobody
    StructureKind kind{};
    ElementSet spell;
    Obb box;
    float health = 1; // 0..1
    float age = 0;
    u32 castSeq = 0;
    u8 index = 0;
    template <class A> void serialize(A& a) {
        a.raw(id);
        a.raw(owner);
        if constexpr (A::reading) if (owner >= kMaxActors && owner != kNoActor) a.fail();
        a.en(kind, int(StructureKind::Count));
        a.raw(castSeq);
        a.raw(index);
        serializeElements(a, spell);
        serializePos(a, box.pos);
        serializeAngle(a, box.angle);
        serializePos(a, box.half);
        a.quant(health, 1000);
        a.quant(age, 100);
    }
};

struct OwnTimes { // seconds left of what is on our wizard. Haste, chill and freeze are part of PlayerCore
    float wet = 0, burn = 0, resist = 0, regen = 0, protect = 0;
    template <class A> void serialize(A& a) {
        for (float* v : {&wet, &burn, &resist, &regen, &protect}) a.quant(*v, 100);
    }
};

struct SnapshotMsg {
    static constexpr Msg kId = Msg::Snapshot;
    u8 matchId = 0;
    u32 tick = 0;
    Phase phase{};
    float timer = 0, safeRadius = 0;
    u8 round = 0, winner = kNoActor;
    u8 foesLeft = 0; // The Long Night
    Twist twist{};   // what is special about this wave, or in the pause about the next one
    u16 felled = 0;  // enemies defeated so far
    u8 group = 0;    // the most wizards that were in this night at the same time
    i16 teamScore[2]{};
    u32 ackSeq = 0;  // last input of the receiving client that is included in this state
    PlayerCore self; // exact state for prediction
    OwnTimes times;
    float respawnIn = 0;
    std::vector<ActorState> actors;
    std::vector<ProjectileState> projectiles;
    std::vector<StructureState> structures;
    std::vector<PointState> points; // like arena.points

    template <class A> void serialize(A& a) {
        a.raw(matchId);
        a.raw(tick);
        a.en(phase, 5);
        a.f32(timer);
        a.f32(safeRadius);
        a.raw(round);
        a.raw(winner);
        a.raw(foesLeft);
        a.en(twist, int(Twist::Count));
        a.raw(felled);
        a.en(group, kMaxPlayers + 1);
        a.raw(teamScore[0]);
        a.raw(teamScore[1]);
        a.raw(ackSeq);
        a.f32(self.pos.x); a.f32(self.pos.y);
        a.f32(self.vel.x); a.f32(self.vel.y);
        a.f32(self.push.x); a.f32(self.push.y);
        a.f32(self.facing);
        serializeElements(a, self.queue);
        a.en(self.cast, 4);
        serializeElements(a, self.spell);
        a.f32(self.castTime);
        a.f32(self.castWant);
        a.raw(self.wantButton);
        a.en(self.laterCount, kMaxLaterElements + 1);
        for (int i = 0; i < self.laterCount; ++i) a.en(self.later[i], kBasicElementCount);
        a.en(self.castHeld, 2);
        a.f32(self.cooldown);
        a.en(self.noCooldowns, 2);
        a.raw(self.magicks);
        for (int i = 0; i < kMagickCount; ++i)
            if (hasMagick(self.magicks, Magick(i))) a.f32(self.magickCd[size_t(i)]);
        a.f32(self.haste); a.f32(self.chill); a.f32(self.freeze);
        a.raw(self.castSeq);
        a.en(self.alive, 2);
        times.serialize(a);
        a.f32(respawnIn);
        a.size(actors, kMaxActors);
        for (auto& x : actors) x.serialize(a);
        a.size(projectiles, 400);
        for (auto& x : projectiles) x.serialize(a);
        a.size(structures, 200);
        for (auto& x : structures) x.serialize(a);
        a.size(points, kMaxPoints);
        for (PointState& p : points) {
            a.raw(p.owner);
            if constexpr (A::reading) if (p.owner > 1 && p.owner != kNoActor) a.fail();
            a.quant(p.hold, 10000);
            a.en(p.contested, 2);
        }
    }
};

struct EventsMsg {
    static constexpr Msg kId = Msg::Events;
    u8 matchId = 0;
    std::vector<GameEvent> events;
    template <class A> void serialize(A& a) {
        a.raw(matchId);
        a.size(events, 1000);
        for (GameEvent& e : events) {
            a.en(e.type, int(EventType::Count));
            a.raw(e.tick);
            a.raw(e.actor);
            a.raw(e.other);
            if constexpr (A::reading) {
                if (e.actor >= kMaxActors && e.actor != kNoActor) a.fail();
                if (e.other >= kMaxActors && e.other != kNoActor) a.fail();
            }
            serializePos(a, e.pos);
            serializePos(a, e.pos2);
            a.quant(e.a, 256);
            serializeElements(a, e.elems);
            a.raw(e.value);
            a.raw(e.castSeq);
            a.raw(e.flags);
        }
    }
};

struct AwardsMsg { // at the end of a match: what was remarkable, and what everyone did
    static constexpr Msg kId = Msg::Awards;
    u8 matchId = 0;
    std::vector<Award> awards;
    std::vector<MatchLine> lines;
    u16 seconds = 0; // of fighting
    template <class A> void serialize(A& a) {
        a.raw(matchId);
        a.raw(seconds);
        a.size(awards, kMaxAwards);
        for (Award& w : awards) {
            a.en(w.slot, kMaxPlayers);
            a.en(w.kind, int(AwardKind::Count));
            a.raw(w.value);
        }
        a.size(lines, kMaxPlayers);
        for (MatchLine& l : lines) {
            a.en(l.slot, kMaxPlayers);
            for (u16* v : {&l.damage, &l.friendDamage, &l.healed, &l.casts, &l.hits, &l.freezes, &l.onPoint, &l.longestLife, &l.best, &l.bestDamage}) a.raw(*v);
            serializeElements(a, l.bestElements);
        }
    }
};

struct NightRecord { // how far a group got in The Long Night
    u16 wave = 0, felled = 0, seconds = 0; // the wave they reached, and the enemies they have defeated
    u8 bots = 0;
    std::string date;               // 2026-12-31
    std::vector<std::string> names; // the people
    bool beats(const NightRecord& o) const { return wave != o.wave ? wave > o.wave : felled > o.felled; }
};
constexpr int kNightsKept = 5;
constexpr u8 kNoPlace = 0xff;
struct RecordsMsg { // the best nights of this server: after the Welcome, and after every night
    static constexpr Msg kId = Msg::Records;
    u8 on = 0;                                             // it keeps them
    u8 wizards = 0, place = kNoPlace;                      // the night that is just over: how many took part, and where it is on their list
    std::array<std::vector<NightRecord>, kMaxPlayers> best; // [size of the group - 1], the best one first
    template <class A> void serialize(A& a) {
        a.en(on, 2);
        a.en(wizards, kMaxPlayers + 1);
        a.raw(place);
        for (auto& list : best) {
            a.size(list, kNightsKept);
            for (NightRecord& r : list) {
                a.raw(r.wave); a.raw(r.felled); a.raw(r.seconds); a.raw(r.bots);
                a.str(r.date, 10);
                a.size(r.names, kMaxPlayers);
                for (std::string& n : r.names) a.str(n, 64);
            }
        }
    }
};

// ---- packing

template <class M> std::vector<u8> encode(M m) { // by value: writing clamps oversized containers
    Writer w;
    u8 id = u8(M::kId);
    w.raw(id);
    m.serialize(w);
    return std::move(w.data);
}
// Empty if the packet is truncated, oversized or contains invalid values.
template <class M> std::optional<M> decode(const u8* data, size_t n) {
    if (n < 1 || data[0] != u8(M::kId)) return {};
    Reader r(data + 1, n - 1);
    M m;
    m.serialize(r);
    if (!r.done()) return {};
    return m;
}

// The version field of a Hello from any protocol version.
inline std::optional<u32> helloVersion(const u8* data, size_t n) {
    if (n < 5 || data[0] != u8(Msg::Hello)) return {};
    u32 v;
    std::memcpy(&v, data + 1, 4);
    return v;
}

// Printable name of at most "most" bytes, never empty.
std::string cleanName(const std::string& s, size_t most = kMaxName);

SnapshotMsg makeSnapshot(const Match& m, u8 matchId);                                // shared part
void personalize(SnapshotMsg& s, const Match& m, u8 slot, u32 ackSeq);               // per client part. Empty for whoever watches

} // namespace wz
