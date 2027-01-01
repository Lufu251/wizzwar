// Playing on a server inside this program, joined like any other one: practice, a match against bots, or a game that friends join.
#pragma once
#include "local.hpp"
#include "session.hpp"
#include <functional>

namespace wz {

class Training {
public:
    Training(Session& session, std::filesystem::path dataDir) : m_session(session), m_dataDir(std::move(dataDir)) {}
    ~Training() { stop(); }

    void start(const std::string& map, const std::string& playerName); // also to change the map. Afterwards either active() or error is set
    void play(const PlaySetup& setup, const std::string& playerName);   // a match against bots
    void host(const HostSetup& setup, const std::string& playerName);   // open for others
    void stop();
    void update(); // every frame, after Session::update
    void apply(int reset = 0); // tells the server about changed options. reset: see Session::training

    bool active() const { return m_server != nullptr; } // from start to stop, also while it still connects
    enum class Kind { Practice, Bots, Host };
    bool playing() const { return active() && m_kind == Kind::Bots; } // against bots
    bool practising() const { return active() && m_kind == Kind::Practice; }
    bool hosting() const { return active() && m_kind == Kind::Host; }
    std::vector<std::string> maps() const;              // ids of all map files, sorted
    std::filesystem::path records;                      // file for the best nights of a game that friends join, empty = none
    std::filesystem::path matches;                      // folder for its statistics, same
    static std::string gameName(const HostSetup& setup, const std::string& playerName); // one without a name is called after the player
    TrainingOptions options;                            // kept when the map changes
    std::string map, error;
    Kind failed = Kind::Practice; // what the error is about
    bool night = false;           // the last match against bots was The Long Night
    u16 port() const { return m_server ? m_server->port() : u16(0); }

private:
    Session& m_session;
    std::filesystem::path m_dataDir;
    std::unique_ptr<LocalServer> m_server;
    void begin(const std::string& playerName, const std::function<std::unique_ptr<LocalServer>()>& make);
    bool m_ready = false;
    Kind m_kind = Kind::Practice;
};

} // namespace wz
