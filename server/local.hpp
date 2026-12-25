// A server for the player of this program only: runs in its own thread and cannot be reached from other computers.
#pragma once
#include "server.hpp"
#include <thread>

namespace wz {

class LocalServer {
public:
    // Throws std::runtime_error with a readable message if the map or the balance data is damaged.
    LocalServer(const std::filesystem::path& dataDir, const std::string& map, const TrainingOptions& options);
    ~LocalServer(); // disconnect first, or the client has to find out by itself
    LocalServer(const LocalServer&) = delete;
    u16 port() const { return m_port; }
    const std::string& password() const { return m_password; } // new every time, so that no other program on this computer gets in

private:
    std::string m_password;
    Server m_server;
    u16 m_port;
    std::atomic<bool> m_stop{false};
    std::thread m_thread;
};

} // namespace wz
