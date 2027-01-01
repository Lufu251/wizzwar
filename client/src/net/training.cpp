#include "training.hpp"
#include "log.hpp"

namespace wz {

void Training::begin(const std::string& playerName, const std::function<std::unique_ptr<LocalServer>()>& make) {
    stop();
    m_session.disconnect(); // from any other server too
    error.clear();
    m_ready = false;
    try {
        m_server = make();
    } catch (const std::exception& e) {
        failed = m_kind;
        error = std::string(m_kind == Kind::Host ? "The game could not be opened. " : "This could not start: ") + e.what();
        logInfo("{}", error);
        return;
    }
    m_session.connect("127.0.0.1", m_server->port(), playerName, m_server->password(), false, true, m_server->hostKey());
}
void Training::start(const std::string& id, const std::string& playerName) {
    map = id;
    m_kind = Kind::Practice;
    begin(playerName, [&] { return std::make_unique<LocalServer>(m_dataDir, id, options); });
}
void Training::play(const PlaySetup& setup, const std::string& playerName) {
    map = setup.map;
    m_kind = Kind::Bots;
    night = setup.mode == u8(Mode::LongNight);
    begin(playerName, [&] { return std::make_unique<LocalServer>(m_dataDir, setup); });
}

std::string Training::gameName(const HostSetup& setup, const std::string& playerName) { return setup.name.empty() ? cleanName(playerName) + "'s game" : setup.name; }

void Training::host(const HostSetup& setup, const std::string& playerName) {
    map.clear();
    m_kind = Kind::Host;
    begin(playerName, [&] {
        HostSetup s = setup;
        s.name = gameName(setup, playerName);
        return std::make_unique<LocalServer>(m_dataDir, s, records, matches);
    });
}

void Training::stop() {
    if (!m_server) return;
    m_session.disconnect();
    m_server.reset();
}

void Training::update() {
    if (!m_server) return;
    if (m_session.state == Session::State::Lobby && !m_ready && !hosting()) { // nobody else to wait for
        m_ready = true;
        m_session.setReady(true);
    }
    if (m_session.state == Session::State::Offline) {
        failed = m_kind;
        error = std::string(m_kind == Kind::Host ? "Your game has ended" : m_kind == Kind::Bots ? "The match has ended" : "The practice has ended") + (m_session.error.empty() ? "." : ": " + m_session.error);
        m_session.error.clear();
        m_server.reset();
    }
}

void Training::apply(int reset) {
    options.dummies = glm::clamp(options.dummies, 0, kMaxDummies);
    if (m_server && m_session.state == Session::State::Match) m_session.training(options, reset);
}

std::vector<std::string> Training::maps() const { return mapFiles(m_dataDir); }

} // namespace wz
