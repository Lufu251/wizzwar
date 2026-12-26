// Practice without a network: a server inside this program, joined like any other one.
#pragma once
#include "local.hpp"
#include "session.hpp"

namespace wz {

class Training {
public:
    Training(Session& session, std::filesystem::path dataDir) : m_session(session), m_dataDir(std::move(dataDir)) {}
    ~Training() { stop(); }

    void start(const std::string& map, const std::string& playerName); // also to change the map. Afterwards either active() or error is set
    void stop();
    void update(); // every frame, after Session::update
    void apply(int reset = 0); // tells the server about changed options. reset: see Session::training

    bool active() const { return m_server != nullptr; } // from start to stop, also while it still connects
    std::vector<std::string> maps() const;              // ids of all map files, sorted
    TrainingOptions options;                            // kept when the map changes
    std::string map, error;

private:
    Session& m_session;
    std::filesystem::path m_dataDir;
    std::unique_ptr<LocalServer> m_server;
    bool m_ready = false;
};

} // namespace wz
