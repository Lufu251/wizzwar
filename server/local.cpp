#include "local.hpp"
#include "log.hpp"
#include <algorithm>
#include <random>

namespace wz {

static std::string randomPassword() {
    std::random_device rd;
    return std::format("{:08x}{:08x}{:08x}{:08x}", rd(), rd(), rd(), rd());
}
// Nobody else can get in, and nothing is kept
static ServerConfig privateConfig(const char* name) {
    ServerConfig c;
    c.name = name;
    c.port = 0; // any free one
    c.password = randomPassword();
    c.voting = false;
    c.localOnly = true;
    c.reconnectSeconds = 0;
    std::random_device rd;
    c.hostKey = {{u64(rd()) << 32 | rd(), u64(rd()) << 32 | rd() | 1}};
    return c;
}
static ServerConfig trainingConfig(const std::string& map, const TrainingOptions& options) {
    ServerConfig c = privateConfig("Training");
    c.maxPlayers = 1;
    c.rotation = {map};
    c.training = options;
    return c;
}

static ServerConfig playConfig(const std::filesystem::path& dataDir, const PlaySetup& s) {
    ServerConfig c = privateConfig("You and bots");
    const bool night = s.mode == u8(Mode::LongNight);
    if (night) c.name = "The Long Night";
    c.maxPlayers = c.botPlaces = std::clamp(s.wizards, night ? 1 : 2, kMaxPlayers); // nobody needs a bot for the night
    c.bots = s.bots;
    c.onlyBots = s.watch;
    c.watchers = s.watch;
    if (s.sides()) {
        PlaySetup x = s;
        if (s.duel) x.friends = s.watch, x.foes = 1;
        x.fit();
        c.sides = {{{x.friends, x.friendLevel}, {x.foes, x.bots}}};
        c.maxPlayers = c.botPlaces = !s.watch + x.friends + x.foes;
    }
    c.patient = true;
    c.mode = modeKey(s.mode);
    c.map = s.map;
    if (s.duel) {
        c.name = "Duel";
        c.limits = {.killsToWin = kDuelKills, .timeLimit = kDuelTime, .respawnDelay = kDuelPause};
        if (c.map.empty()) { // any that is small enough, and the same one for a rematch
            std::vector<std::string> small;
            for (const std::string& id : mapFiles(dataDir)) try {
                if (const Arena a = parseArena(id, readTextFile(dataDir / "maps" / (id + ".json"))); a.minPlayers <= 2 && !isNight(a.defaultMode)) small.push_back(id);
            } catch (const std::exception&) {} // damaged: another one
            if (!small.empty()) c.map = small[std::random_device{}() % small.size()];
        }
    }
    if (!c.map.empty()) c.rotation = {c.map};
    else {
        c.rotation = mapFiles(dataDir); // another one every time, as far as they fit the number of wizards
        std::shuffle(c.rotation.begin(), c.rotation.end(), std::mt19937(std::random_device{}()));
    }
    return c;
}

static ServerConfig hostConfig(const std::filesystem::path& dataDir, const HostSetup& s, const std::filesystem::path& records) {
    ServerConfig c;
    if (s.records) c.nightRecords = records;
    c.voteBots = s.play.voteBots;
    c.hostKey = privateConfig("").hostKey;
    c.name = s.name.empty() ? "Wizzwar" : s.name;
    c.password = s.password.substr(0, kMaxPassword);
    c.port = u16(s.port);
    c.maxPlayers = std::clamp(s.places, 2, kMaxPlayers);
    c.watchers = kMaxWatchers;
    c.botPlaces = s.play.places;
    c.bots = s.play.bots;
    c.mode = modeKey(s.play.mode);
    c.map = s.play.map;
    c.rotation = mapFiles(dataDir);
    return c;
}

LocalServer::LocalServer(const std::filesystem::path& dataDir, const HostSetup& setup, const std::filesystem::path& records) : LocalServer(dataDir, hostConfig(dataDir, setup, records)) {}
LocalServer::LocalServer(const std::filesystem::path& dataDir, const std::string& map, const TrainingOptions& options) : LocalServer(dataDir, trainingConfig(map, options)) {}
LocalServer::LocalServer(const std::filesystem::path& dataDir, const PlaySetup& setup) : LocalServer(dataDir, playConfig(dataDir, setup)) {}
LocalServer::LocalServer(const std::filesystem::path& dataDir, ServerConfig config)
    : m_password(config.password), m_open(!config.localOnly), m_hostKey(config.hostKey), m_server(std::move(config), dataDir), m_port(m_server.port()) {
    m_thread = std::thread([this] {
        try {
            m_server.run(m_stop);
            if (m_open) m_server.shutdown("The host has ended the game.");
        } catch (const std::exception& e) {
            logInfo("server in this program: {}", e.what()); // the client notices that nobody answers any more
        }
    });
}

LocalServer::~LocalServer() {
    m_stop = true;
    m_thread.join();
}

} // namespace wz
