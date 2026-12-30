// What the launcher does while the window stays responsive: look for a new version, install it, check and repair. No window code, so the tests can check it.
#pragma once
#include "install.hpp"
#include "web.hpp"
#include <atomic>
#include <mutex>
#include <thread>

namespace wz::launcher {

struct State {
    enum Kind {
        Looking,     // for a new version
        Downloading, // `next`
        Installing,  // the only time when nobody may play
        Ready,
        Offline,     // no answer from GitHub
        Failed,
        Checking,    // all files
        Different    // some files are not as they should be: repair?
    } kind = Looking;
    std::string message; // for Ready, Offline and Failed
    std::string more;    // a second, quieter line
    std::uint64_t done = 0, total = 0;
    std::optional<Version> version, next; // what is installed, what is coming
    std::string notes;                    // Markdown. Of the one that is coming, otherwise of the installed one
    std::vector<Game::Difference> differences;
    bool busy() const { return kind == Looking || kind == Downloading || kind == Installing || kind == Checking; }
    bool canPlay() const { return version && kind != Installing; }
};

class Updater {
public:
    using Get = std::function<Answer(const std::string& url, std::uint64_t most, const std::function<void(std::uint64_t)>& got)>;
    // api: where the releases are. running: whether a program out of this folder is running
    Updater(std::filesystem::path root, std::string api, Get get, std::function<bool(const std::filesystem::path&)> running);
    ~Updater(); // stops at the next possible moment

    void update(); // each of them is over when state() is no longer busy. While it is, they do nothing
    void check();
    void repair();
    void enough(); // of the list of differences: leave them
    State state() const;
    const Game& game() const { return m_game; }

private:
    void work(State::Kind first, void (Updater::*job)());
    void doUpdate();
    void doCheck();
    void doRepair();
    Release ask(const std::string& what);
    void install(const Release& r, bool repair);
    void set(const std::function<void(State&)>& change);
    Progress progress(); // passes it on to the state

    Game m_game;
    std::string m_api;
    Get m_get;
    std::function<bool(const std::filesystem::path&)> m_running;
    mutable std::mutex m_mutex;
    State m_state;
    std::atomic<bool> m_stop = false;
    std::string m_package, m_packageUrl; // stays, so that trying again does not download it again
    std::thread m_thread;
};

} // namespace wz::launcher
