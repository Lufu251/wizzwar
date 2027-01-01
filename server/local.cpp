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
    c.maxPlayers = c.botPlaces = std::clamp(s.wizards, s.least(), kMaxPlayers);
    c.bots = s.bots;
    c.onlyBots = s.watch;
    c.watchers = s.watch;
    if (s.sides()) {
        PlaySetup x = s;
        x.fit();
        c.sides = {{{u8(x.friends), x.friendLevel}, {u8(x.foes), x.bots}}};
        c.maxPlayers = c.botPlaces = !s.watch + x.friends + x.foes;
    }
    c.patient = true;
    c.mode = modeKey(s.mode);
    if (!s.map.empty()) c.rotation = {s.map};
    else {
        c.rotation = mapFiles(dataDir); // another one every time, as far as they fit the number of wizards
        std::shuffle(c.rotation.begin(), c.rotation.end(), std::mt19937(std::random_device{}()));
    }
    return c;
}

static ServerConfig hostConfig(const std::filesystem::path& dataDir, const HostSetup& s, const std::filesystem::path& nights, const std::filesystem::path& matches) {
    ServerConfig c;
    if (!s.name.empty()) c.name = s.name;
    c.password = s.password.substr(0, kMaxPassword);
    c.port = u16(s.port);
    c.maxPlayers = std::clamp<int>(s.places, 2, kMaxPlayers);
    c.watchers = std::min<int>(s.watchers, kMaxWatchers);
    c.voting = s.voting;
    c.voteBots = s.voteBots;
    c.botPlaces = s.botPlaces;
    c.bots = s.bots;
    if (s.teamBots) c.sides = s.sides;
    c.mode = modeKey(s.mode);
    c.fitPlayers = s.fitMaps;
    c.limits = {.killsToWin = s.kills, .timeLimit = float(s.seconds), .roundsToWin = s.rounds, .scoreToWin = s.score};
    c.lobbyCountdown = s.countdown;
    c.reconnectSeconds = s.reconnect;
    if (s.nights) c.nightRecords = nights;
    if (s.matchLog) c.matchLog = matches;
    c.hostKey = privateConfig("").hostKey;
    // There is always one to play on, whatever was chosen: the night needs a map of its own, and no other mode can use that
    const std::vector<std::string> all = mapFiles(dataDir);
    auto suits = [&](const std::string& id) { return isNight(parseArena(id, readTextFile(dataDir / "maps" / (id + ".json"))).defaultMode) == (s.mode == u8(Mode::LongNight)); };
    for (const std::string& id : all)
        if (s.maps.empty() || std::find(s.maps.begin(), s.maps.end(), id) != s.maps.end()) c.rotation.push_back(id);
    if (std::none_of(c.rotation.begin(), c.rotation.end(), suits)) std::copy_if(all.begin(), all.end(), std::back_inserter(c.rotation), suits);
    return c;
}

LocalServer::LocalServer(const std::filesystem::path& dataDir, const HostSetup& setup, const std::filesystem::path& nights, const std::filesystem::path& matches) : LocalServer(dataDir, hostConfig(dataDir, setup, nights, matches)) {}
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
