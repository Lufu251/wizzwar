// A server in this program, in its own thread: for the player alone, where no other computer can reach it, or open for friends.
#pragma once
#include "server.hpp"
#include <thread>

namespace wz {

class LocalServer {
public:
    // Throws std::runtime_error with a readable message if the map or the balance data is damaged.
    LocalServer(const std::filesystem::path& dataDir, const std::string& map, const TrainingOptions& options); // practice
    LocalServer(const std::filesystem::path& dataDir, const PlaySetup& setup);                                // a match against bots
    LocalServer(const std::filesystem::path& dataDir, const HostSetup& setup, const std::filesystem::path& nights = {}, const std::filesystem::path& matches = {}); // open for others. Full paths: the file for the best nights, the folder for statistics
    ~LocalServer(); // tells everyone who is still there. Disconnect first, or the client has to find out by itself
    LocalServer(const LocalServer&) = delete;
    u16 port() const { return m_port; }
    Token hostKey() const { return m_hostKey; }
    const std::string& password() const { return m_password; } // alone: new every time, so that no other program on this computer gets in

private:
    LocalServer(const std::filesystem::path& dataDir, ServerConfig config);
    std::string m_password;
    bool m_open;
    Token m_hostKey;
    Server m_server;
    u16 m_port;
    std::atomic<bool> m_stop{false};
    std::thread m_thread;
};

} // namespace wz
