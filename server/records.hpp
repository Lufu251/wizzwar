// The best nights of a server, one list per size of the group. In one small file, written by a thread of its own like the match log.
#pragma once
#include "json_util.hpp"
#include "protocol.hpp"
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace wz {

class NightBook {
public:
    using Lists = decltype(RecordsMsg::best);
    explicit NightBook(std::filesystem::path file); // a damaged file is set aside, and the lists begin again
    ~NightBook();                                   // writes what is left
    NightBook(const NightBook&) = delete;
    int add(int wizards, NightRecord r);            // its place from 0, or -1. The same group is on a list only once, with its best night. Returns at once
    const Lists& best() const { return m_best; }
    void finish();                                  // waits until everything is written

private:
    void read();
    void work();
    const std::filesystem::path m_file;
    Lists m_best;
    std::mutex m_mutex;
    std::condition_variable m_wake, m_idle;
    std::optional<std::string> m_waiting; // the newest text. Older ones do not matter any more
    bool m_stop = false, m_busy = false, m_writes = true;
    std::thread m_thread; // starts with the first record
};

} // namespace wz
