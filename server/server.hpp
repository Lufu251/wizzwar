#pragma once
#include "protocol.hpp"
#include <chrono>
#include <deque>
#include <enet/enet.h>
#include <filesystem>
#include <memory>

namespace wz {

struct ServerConfig {
    std::string name = "Wizzwar server";
    u16 port = kDefaultPort;
    std::string password;
    int maxPlayers = 8;
    std::string mode = "map"; // map, tdm, lws, capture
    std::vector<std::string> rotation;
    bool voting = true;     // players choose the map and, unless "mode" forces one, the mode
    bool fitPlayers = true; // skip maps that are too small or too large for the number of players
    MatchLimits limits;
};
ServerConfig loadServerConfig(const std::filesystem::path& file);

class Server {
public:
    // Throws std::runtime_error if the data is invalid or the port is taken.
    Server(ServerConfig cfg, std::filesystem::path dataDir);
    ~Server();
    Server(const Server&) = delete;

    void pump(int waitMs); // handle network traffic
    void tick();           // one 60 Hz step
    void shutdown(const std::string& reason);

    // For tests
    Match* match() { return m_match.get(); }
    u16 port() const { return m_host->address.port; }
    int playerCount() const;

private:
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
        int slot = -1; // -1 until the Hello was accepted
        std::string name;
        u8 team = 0;
        bool ready = false;
        std::string mapVote;    // id, empty = none
        u8 modeVote = kNoVote;
        std::deque<InputCmd> inputs;
        u32 newestSeq = 0, ackSeq = 0;
        float budget = 0; // inputs this client may still run; grows by one per tick
        int starved = 0;  // ticks without any input
        vec2 lastAim{0};
        Bucket control{20, 10, 20}, state{60, 130, 60};
        int strikes = 0;
    };

    void onPacket(Client& c, const u8* data, size_t n);
    void onHello(Client& c, const u8* data, size_t n);
    void onDisconnect(Client& c);
    void reject(Client& c, const std::string& reason);
    void strike(Client& c, int amount, const char* why);
    Client* bySlot(int slot);
    u8 smallerTeam() const;
    template <class M> void send(Client& c, const M& m, u8 channel, bool reliable);
    template <class M> void broadcast(const M& m);
    void sendRoster();
    void sendMatchStart(Client& c);
    void lobbyTick();
    bool fits(const Arena& a, int players) const { return players >= a.minPlayers && players <= a.maxPlayers; }
    void pickMap(); // the map with the most votes, or the next one in the rotation that fits the number of players
    void findCandidates();
    Mode nextMode() const; // by votes, the server settings or the map; for two or more players
    void startMatch();
    void endMatch();
    void loadData();
    void runInputs(Client& c);
    void sendState();

    ServerConfig m_cfg;
    std::filesystem::path m_dataDir;
    ENetHost* m_host = nullptr;
    std::vector<Client> m_clients; // index = peer index
    std::string m_balance;
    GameData m_gd{};
    struct Map { std::string json; Arena arena; u64 checksum; };
    std::vector<Map> m_maps;
    size_t m_mapIndex = 0, m_nextMap = 0; // shown in the lobby or played; where the rotation goes on
    std::vector<size_t> m_candidates;     // maps to vote on, in the order of the rotation
    int m_candidatesFor = -1;             // number of players they were chosen for
    std::string m_lastMap;                // just played, not offered again
    std::unique_ptr<Match> m_match;
    u8 m_matchId = 0;
    u32 m_tick = 0;
    double m_now = 0;
    std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();
    std::vector<GameEvent> m_events;
    std::string m_notice;
    bool m_rosterDirty = true;
    u32 m_seed;
};

} // namespace wz
