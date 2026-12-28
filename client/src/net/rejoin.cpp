#include "rejoin.hpp"
#include "json_util.hpp"
#include "log.hpp"
#include <fstream>

namespace wz {
namespace fs = std::filesystem;

// The time of the file is the last sign of life. While a match runs it is renewed this often
static constexpr double kRenew = 2;

void RejoinFile::update(const Session& s, double now) {
    if (m_file.empty()) return;
    using S = Session::State;
    if (s.state == S::Match && s.place.token && s.matchInfo.mode != Mode::Sandbox) {
        if (!m_mine || !(s.place.token == m_written)) write(s.place);
        else if (now - m_touched > kRenew) {
            std::error_code ec;
            fs::last_write_time(m_file, fs::file_time_type::clock::now(), ec);
        } else return;
        m_touched = now;
    } else if (s.state == S::Lost) {
        m_mine = true; // also one that this program found
    } else if (m_mine && (s.state == S::Lobby || s.state == S::Match || (s.state == S::Offline && !s.wantsPassword))) {
        remove(); // nothing to come back to: the match is over, or it was a goodbye
    }
}

void RejoinFile::write(const Place& p) {
    std::error_code ec;
    fs::remove(m_file, ec);
    { std::ofstream create(m_file); }
    fs::permissions(m_file, fs::perms::owner_read | fs::perms::owner_write, ec); // before anything is in it
    json j = {{"address", p.host}, {"port", p.port}, {"name", p.name}, {"seconds", p.seconds}, {"password", p.password}, {"token", {p.token.v[0], p.token.v[1]}}};
    std::ofstream f(m_file);
    f << j.dump(2, ' ', false, json::error_handler_t::replace) << "\n";
    if (!f) logInfo("cannot save {}", m_file.string());
    m_written = p.token;
    m_mine = true;
}

void RejoinFile::remove() {
    std::error_code ec;
    if (!m_file.empty()) fs::remove(m_file, ec);
    m_mine = false;
    m_written = {};
}

std::optional<RejoinFile::Found> RejoinFile::find() {
    std::error_code ec;
    if (m_file.empty() || !fs::exists(m_file, ec)) return {};
    auto time = fs::last_write_time(m_file, ec);
    if (ec) return {};
    const double age = std::chrono::duration<double>(fs::file_time_type::clock::now() - time).count();
    if (age >= 0 && age < 2 * kRenew) return {}; // another window of the game may be playing this match
    try {
        json j = parseJson(readTextFile(m_file), m_file.string());
        Found r;
        r.place.host = j.at("address").get<std::string>();
        r.place.name = j.at("name").get<std::string>();
        r.place.port = u16(std::clamp(wholeNumber(j.at("port")), 0, 65535));
        r.place.password = j.at("password").get<bool>();
        r.place.seconds = std::clamp(wholeNumber(j.at("seconds")), 0, kMaxReconnectSeconds);
        r.place.token.v = {j.at("token").at(0).get<u64>(), j.at("token").at(1).get<u64>()};
        r.secondsLeft = r.place.seconds + kMaxSilence - age; // only after this long the server takes the place for lost
        if (age >= 0 && r.secondsLeft > 0 && r.place.token) return r;
    } catch (const std::exception& e) {
        logInfo("{}", e.what());
    }
    remove(); // too late or damaged
    return {};
}

} // namespace wz
