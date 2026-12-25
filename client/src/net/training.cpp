#include "training.hpp"
#include "log.hpp"

namespace wz {

void Training::start(const std::string& id, const std::string& playerName) {
    stop();
    m_session.disconnect(); // from any other server too
    error.clear();
    map = id;
    m_ready = false;
    try {
        m_server = std::make_unique<LocalServer>(m_dataDir, id, options);
    } catch (const std::exception& e) {
        error = std::string("The training could not start: ") + e.what();
        logInfo("{}", error);
        return;
    }
    m_session.connect("127.0.0.1", m_server->port(), playerName, m_server->password(), false, true);
}

void Training::stop() {
    if (!m_server) return;
    m_session.disconnect();
    m_server.reset();
}

void Training::update() {
    if (!m_server) return;
    if (m_session.state == Session::State::Lobby && !m_ready) { // nobody else to wait for
        m_ready = true;
        m_session.setReady(true);
    }
    if (m_session.state == Session::State::Offline) {
        error = m_session.error.empty() ? "The training has ended." : "The training has ended: " + m_session.error;
        m_session.error.clear();
        m_server.reset();
    }
}

void Training::apply(bool reset) {
    options.dummies = glm::clamp(options.dummies, 0, kMaxDummies);
    if (m_server && m_session.state == Session::State::Match) m_session.training(options, reset);
}

std::vector<std::string> Training::maps() const {
    std::vector<std::string> v;
    std::error_code ec; // no such folder: no maps
    for (const auto& f : std::filesystem::directory_iterator(m_dataDir / "maps", ec))
        if (f.path().extension() == ".json") v.push_back(f.path().stem().string());
    std::sort(v.begin(), v.end());
    return v;
}

} // namespace wz
