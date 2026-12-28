// One JSON file per match, written by a thread of its own: a slow or full disk never holds up the game.
#pragma once
#include "json_util.hpp"
#include "stats.hpp"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace wz {

struct MatchReport { // all that a file is made of. No names and no addresses
    MatchStats stats;
    Mode mode{};
    std::string map;
    u64 mapSum = 0, balanceSum = 0;
    int teamScore[2]{}, rounds = 0;
    u8 winner = kNoActor;    // team or place, as in Match
    bool shutdown = false;   // the server was stopped in the middle of it
    std::time_t started = 0;
};
json toJson(const MatchReport& r);
std::string timeText(std::time_t t, const char* format, bool utc); // like strftime

class MatchLog {
public:
    explicit MatchLog(std::filesystem::path folder) : m_folder(std::move(folder)) {}
    ~MatchLog(); // writes what is left
    MatchLog(const MatchLog&) = delete;
    void add(MatchReport r); // returns at once
    void finish();           // waits until everything is written

private:
    void work();
    void write(const MatchReport& r);
    const std::filesystem::path m_folder;
    std::mutex m_mutex;
    std::condition_variable m_wake, m_idle;
    std::deque<MatchReport> m_waiting;
    bool m_stop = false, m_busy = false;
    std::thread m_thread; // starts with the first match
};

} // namespace wz
