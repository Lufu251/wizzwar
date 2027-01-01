#pragma once
#include "matchlog.hpp"
#include "protocol.hpp"
#include "records.hpp"
#include <optional>
#include <atomic>
#include <chrono>
#include <deque>
#include <enet/enet.h>
#include <filesystem>
#include <map>
#include <memory>
#include <random>

namespace wz {

struct ServerConfig {
    std::string name = "Wizzwar server";
    u16 port = kDefaultPort;
    std::string password;
    int maxPlayers = 8;
    std::string mode = "map"; // map, tdm, lws, capture, night
    std::vector<std::string> rotation;
    bool voting = true;     // players choose the map and, unless "mode" forces one, the mode
    bool fitPlayers = true; // skip maps that are too small or too large for the number of players
    MatchLimits limits;
    float reconnectSeconds = 60; // how long the place of a player with a lost connection is reserved, 0 = not at all
    float lobbyCountdown = 30;   // seconds, once more than half of the players are ready. 0 = the match waits for everyone
    int botPlaces = 0;           // bots fill up to this many places, 0 = no bots
    bool voteBots = true;        // the players choose how many bots there are and how strong. Only together with "voting"
    BotLevel bots = BotLevel::Normal;
    std::array<BotChoice, 2> sides;   // with two teams: so many bots for blue and for red, and how strong. What is left out follows from the values above
    int watchers = 0;            // places for those who only watch, next to those of the players
    std::filesystem::path matchLog; // folder for one file per match, empty = none
    std::filesystem::path nightRecords; // file with the best nights and the names of the players, empty = none
    // Not in the settings file, only for the training that a client starts for its own player:
    bool localOnly = false;                  // cannot be reached from other computers
    std::optional<TrainingOptions> training; // the player may change the sandbox
    Token hostKey;                           // whoever knows it has started this server. None on a server program
    bool patient = false;                    // the results stay until the player goes on
    bool onlyBots = false;                   // whoever comes can only watch
};
ServerConfig loadServerConfig(const std::filesystem::path& file);

// How many bots each team gets. wanted: -1 = as many as make the teams equal. If that holds for both, they fill up to so many wizards.
// Never more than there are places, and people always have theirs: the larger team gives up a bot first
std::array<int, 2> botsPerTeam(std::array<int, 2> people, std::array<int, 2> wanted, int fillTo, int places);

std::vector<std::string> mapFiles(const std::filesystem::path& dataDir); // ids, sorted

class Server {
public:
    // Throws std::runtime_error if the data is invalid or the port is taken.
    Server(ServerConfig cfg, std::filesystem::path dataDir);
    ~Server();
    Server(const Server&) = delete;

    void pump(int waitMs); // handle network traffic
    void tick();           // one 60 Hz step
    void run(const std::atomic<bool>& stop); // pump and tick in real time until told to stop
    void shutdown(const std::string& reason);

    // For tests
    Match* match() { return m_match.get(); }
    u16 port() const { return m_host->address.port; }
    int playerCount() const; // who is connected and plays

private:
    struct Map { std::string json; Arena arena; u64 checksum; };
    struct Bucket { // token bucket rate limiter
        float tokens, rate, burst;
        bool take(double now) {
            tokens = std::min(burst, tokens + float(now - last) * rate);
            last = now;
            if (tokens < 1) return false;
            tokens -= 1;
            return true;
        }
        double last = 0;
    };
    struct Client {
        ENetPeer* peer = nullptr;
        double connectedAt = 0;
        double heardAt = 0;    // when the player last gave a sign of life
        u32 receiveTime = 0;   // the same in the time of ENet, to notice changes
        int slot = -1; // -1 until the Hello was accepted
        bool ready = false;
        bool host = false;
        u8 next = 0;            // during the results: 0 = still looks at them, 1 = ready for the next match, kToLobby
        std::string mapVote;    // id, empty = none
        u8 modeVote = kNoVote;
        std::array<BotChoice, kBotGroups> botVotes; // stay for all matches
        bool rematch = false;   // mapVote means the card for the rematch
        bool late = false;      // came while the countdown was running: cannot stop it
        std::deque<InputCmd> inputs;
        u32 newestSeq = 0, ackSeq = 0;
        float budget = 0; // inputs this client may still run; grows by one per tick
        int starved = 0;  // ticks without any input
        int queued = 0;   // ticks with inputs that have to wait
        vec2 lastAim{0};
        Bucket control{20, 10, 20}, state{600, 130, 600}, signals{kSignalBurst, kSignalsPerSecond, kSignalBurst};
        int strikes = 0;
        double struckAt = 0;
    };

    struct Seat { // what stays while the connection is lost
        bool used = false;
        BotLevel bot = BotLevel::None; // nobody sits here
        bool standIn = false; // a bot plays for somebody who may still come back
        std::string name;
        u8 team = 0;
        Token token;
        Token before;      // the one used to come back. Works until the new connection has proved itself, in case that one is lost right away
        bool playing = false; // has a wizard in the match that is running or was the last one
        MagickSet magicks = 0; // chosen for the next match. The one that runs has its own copy
        u16 look = 0;
        double until = 0;  // > 0: nobody is connected, and at this time the place is free again
    };

    void onPacket(Client& c, const u8* data, size_t n);
    void onHello(Client& c, const u8* data, size_t n);
    void onReturn(Client& c, int slot, const Token& token);
    void welcome(Client& c);
    void onDisconnect(Client& c, bool onPurpose);
    void freeSeat(int slot);
    Seat& seatAt(int slot) { return isWatcher(slot) ? m_stands[size_t(slot - kFirstWatcher)] : m_seats[size_t(slot)]; }
    Seat& seat(const Client& c) { return seatAt(c.slot); }
    bool follows(const Client& c) { return c.slot >= 0 && (isWatcher(c.slot) || seat(c).playing); } // sees the running match
    bool anyone() const;      // is connected, to play or to watch
    int openPlace() const;    // where somebody new can play, -1 = full
    int openStand() const;    // same, where they can watch
    void sit(Client& c, int slot, Seat s);
    void watch(Client& c, bool on);
    bool showTime() const;    // nobody plays, and there are enough bots for those who watch
    Token newToken() const;
    void reject(Client& c, const std::string& reason);
    void strike(Client& c, int amount, const char* why);
    Client* bySlot(int slot);
    u8 smallerTeam() const;
    void joinMatch(Client& c);
    void takeOver(Client& c); // the wizard of a bot, on the same place
    BotChoice wanted(BotGroup group) const; // by votes or the settings. kNoVote = nobody has said how many
    std::array<int, 2> botsWanted(Mode mode) const; // in the lobby, for each team, with the people who are there
    int wizardsIn(Mode mode) const; // how many there would be with the bots
    bool chosen() const;      // somebody has said how many bots the next match has, so they do not only fill up
    std::optional<u8> peoplesSide() const; // in the lobby: all people are here, where no bots are wanted, and the other side has only bots
    int people() const;       // places that are theirs, connected or not
    int filled() const;       // with bots
    int openBot() const;      // the best one to take over in the running match, -1 = none. Never one of those whom all people fight together
    void seatBot(int slot, u8 team);
    void dealBots();          // in the lobby: as many as are wanted, and on their sides
    void kick(int slot);
    static int onForeign(ENetHost* host, ENetEvent*); // packets that are no connection: somebody looks for games
    void answer();
    void clearInputs(Client& c);
    void passOn(Client& c, SignalMsg m);
    void shuffleTeams(Client& by);
    int shuffleIn() const; // seconds, kNoShuffle = not now
    bool votedFor(const Client& c, size_t map, bool rematch) const { return c.slot >= 0 && c.mapVote == m_maps[map].arena.id && c.rematch == rematch; }
    template <class M> void send(Client& c, const M& m, u8 channel, bool reliable);
    template <class M> void broadcast(const M& m);
    void sendRoster();
    void sendMatchStart(Client& c);
    void sendStorms(Client& c); // those that are running already
    void lobbyTick();
    void sendAwards(Client* only = nullptr);
    bool fits(const Arena& a, int players) const { return players >= a.minPlayers && players <= a.maxPlayers; }
    void pickMap(); // the map with the most votes, or the next one in the rotation that fits the number of players
    void findCandidates();
    bool hasNight() const { return std::any_of(m_maps.begin(), m_maps.end(), [](const Map& m) { return isNight(m.arena.defaultMode); }); }
    u8 votedMode() const;       // Mode, or kNoVote
    bool nightNext() const { return m_cfg.mode == "night" || (m_cfg.mode == "map" && hasNight() && votedMode() == u8(Mode::LongNight)); } // it has maps of its own
    bool suits(const Map& m) const { return isNight(m.arena.defaultMode) == nightNext(); }
    u8 teamIn(const Seat& s) const { return m_match && isNight(m_match->mode) ? u8(0) : s.team; } // in the running match
    Mode modeOn(const Arena& a) const; // if that map is next
    Mode nextMode() const; // by votes, the server settings or the map; for two or more players
    void startMatch();
    void endMatch();
    void recordMatch(bool shutdown);
    void recordNight();
    void countWave();          // who is there in this wave of the night
    void sendRecords(Client& c);
    void loadData();
    void runInputs(Client& c);
    void sendState();

    ServerConfig m_cfg;
    std::filesystem::path m_dataDir;
    ENetHost* m_host = nullptr;
    std::vector<Client> m_clients; // index = peer index
    std::array<Seat, kMaxPlayers> m_seats;
    std::array<Seat, kMaxWatchers> m_stands; // of those who only watch
    double m_matchOver = -1000; // when the last real match ended
    std::string m_balance;
    GameData m_gd{};
    std::vector<Map> m_maps;
    size_t m_mapIndex = 0, m_nextMap = 0; // shown in the lobby or played; where the rotation goes on
    std::vector<size_t> m_candidates;     // maps to vote on, in the order of the rotation
    std::pair<u8, std::array<int, kModeCount>> m_candidatesFor{}; // the mode everybody plays, kNoVote = the one of each map, and how many wizards there are in each
    std::string m_lastMap;                // just played, only offered again as a rematch
    Mode m_lastMode{};
    bool m_canRematch = false;            // there was a match, and somebody who knows it is still here
    size_t m_rematchMap = 0;
    bool m_offersRematch = false, m_rematch = false; // it is among the candidates; it is what the votes say
    double m_startsAt = 0;                // end of the countdown in the lobby, 0 = none is running
    u8 m_waitFor = kNoTeam;
    double m_shuffledAt = -1000;
    std::array<BotLevel, 2> m_botLevels{BotLevel::Normal, BotLevel::Normal}; // on each side. During a match it stays as it is
    std::optional<u8> m_together; // the running match: the side of all people, if they fight together against bots
    int m_fill = 0; // the running match: bots go on for those who leave until there are fewer wizards than this, 0 = without bots
    std::vector<Award> m_awards;
    std::vector<MatchLine> m_lines;
    std::unique_ptr<Match> m_match;
    u8 m_matchId = 0;
    u32 m_tick = 0;
    Bucket m_answers{10, 10, 30};
    u32 m_id = std::random_device{}();
    double m_now = 0;
    std::unique_ptr<MatchLog> m_log;
    std::time_t m_matchStarted = 0;
    bool m_recorded = false; // this match is already in the log
    std::unique_ptr<NightBook> m_nights;
    std::map<std::string, int> m_nightWaves; // of the running night: by name, in how many waves somebody was there
    int m_countedWave = 0;
    bool m_nightRecorded = false;
    u8 m_nightWizards = 0, m_nightPlace = kNoPlace; // of the last one, see RecordsMsg
    std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();
    std::vector<GameEvent> m_events;
    std::string m_notice;
    bool m_rosterDirty = true;
    u32 m_seed;
};

} // namespace wz
