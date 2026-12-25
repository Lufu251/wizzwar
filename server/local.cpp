#include "local.hpp"
#include "log.hpp"
#include <random>

namespace wz {

static std::string randomPassword() {
    std::random_device rd;
    return std::format("{:08x}{:08x}{:08x}{:08x}", rd(), rd(), rd(), rd());
}
static ServerConfig trainingConfig(const std::string& password, const std::string& map, const TrainingOptions& options) {
    ServerConfig c;
    c.name = "Training";
    c.port = 0; // any free one
    c.password = password;
    c.maxPlayers = 1;
    c.rotation = {map};
    c.voting = false;
    c.localOnly = true;
    c.reconnectSeconds = 0;
    c.training = options;
    return c;
}

LocalServer::LocalServer(const std::filesystem::path& dataDir, const std::string& map, const TrainingOptions& options)
    : m_password(randomPassword()), m_server(trainingConfig(m_password, map, options), dataDir), m_port(m_server.port()) {
    m_thread = std::thread([this] {
        try {
            m_server.run(m_stop);
        } catch (const std::exception& e) {
            logInfo("training server: {}", e.what()); // the client notices that nobody answers any more
        }
    });
}

LocalServer::~LocalServer() {
    m_stop = true;
    m_thread.join();
}

} // namespace wz
