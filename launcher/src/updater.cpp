#include "updater.hpp"
#include <format>

namespace wz::launcher {

namespace {
struct Stopped {}; // the window was closed
struct Refused : std::runtime_error { using std::runtime_error::runtime_error; };
constexpr std::uint64_t kMostText = 8u << 20, kMostPackage = 1u << 30;

std::string sentence(std::string s) {
    if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
    if (!s.empty() && s.back() != '.') s += '.';
    return s;
}
std::string files(size_t n) { return n == 1 ? "1 file" : std::format("{} files", n); }
} // namespace

Updater::Updater(std::filesystem::path root, std::string api, Get get, std::function<bool(const std::filesystem::path&)> running)
    : m_game(std::move(root)), m_api(std::move(api)), m_get(std::move(get)), m_running(std::move(running)) {
    m_state.kind = State::Ready;
}
Updater::~Updater() {
    m_stop = true;
    if (m_thread.joinable()) m_thread.join();
}

State Updater::state() const {
    std::lock_guard lock(m_mutex);
    return m_state;
}
void Updater::set(const std::function<void(State&)>& change) {
    std::lock_guard lock(m_mutex);
    change(m_state);
}
Progress Updater::progress() {
    return [this](std::uint64_t done, std::uint64_t total) {
        if (m_stop) throw Stopped();
        set([&](State& s) { s.done = done, s.total = total; });
    };
}

void Updater::work(State::Kind first, void (Updater::*job)()) {
    if (state().busy()) return;
    if (m_thread.joinable()) m_thread.join();
    set([&](State& s) { s.kind = first, s.done = s.total = 0, s.message.clear(), s.more.clear(), s.differences.clear(), s.next.reset(); });
    m_thread = std::thread([this, job] {
        auto end = [&](State::Kind kind, const std::string& message, const std::string& more = {}) {
            const auto have = m_game.installed();
            set([&](State& s) {
                s.kind = kind, s.message = message, s.more = more;
                s.version = have ? std::optional(have->version) : std::nullopt;
                if (have) s.notes = have->notes, s.next.reset();
            });
        };
        try {
            (this->*job)();
        } catch (const Stopped&) {
            end(State::Ready, "");
        } catch (const NoConnection& e) {
            end(State::Offline, "No connection to GitHub.", e.what());
        } catch (const Refused& e) {
            end(State::Offline, "GitHub does not answer as it should.", e.what());
        } catch (const std::exception& e) {
            end(State::Failed, sentence(e.what()));
        }
    });
}
void Updater::update() { work(State::Looking, &Updater::doUpdate); }
void Updater::check() { work(State::Checking, &Updater::doCheck); }
void Updater::repair() { work(State::Looking, &Updater::doRepair); }
void Updater::enough() {
    set([](State& s) {
        if (s.kind == State::Different) s.kind = State::Ready, s.differences.clear();
    });
}

Release Updater::ask(const std::string& what) {
    const Answer a = m_get(m_api + what, kMostText, [this](std::uint64_t) {
        if (m_stop) throw Stopped();
    });
    if (m_stop) throw Stopped();
    if (a.status != 200) throw Refused(a.status == 403 || a.status == 429 ? "Too many questions from your network. It works again within an hour." : std::format("It says {}.", a.status));
    return parseRelease(a.body);
}

void Updater::install(const Release& r, bool repair) {
    if (m_package.empty() || m_packageUrl != r.url) {
        m_package.clear();
        set([&](State& s) { s.kind = State::Downloading, s.next = r.version, s.done = 0, s.total = r.size; });
        const Progress p = progress();
        Answer a = m_get(r.url, kMostPackage, [&](std::uint64_t n) { p(n, r.size); });
        if (a.status != 200) throw Refused(std::format("It says {} instead of sending the game.", a.status));
        m_package = std::move(a.body), m_packageUrl = r.url;
    }
    if (m_running(m_game.folder())) throw std::runtime_error(std::format("Wizzwar is still running. Close it, then try again to {} {}", repair ? "repair" : "get", toText(r.version)));
    set([&](State& s) { s.kind = State::Installing, s.next = r.version, s.done = 0, s.total = 0; });
    Game::Result result;
    try {
        result = m_game.install(r, m_package, repair, progress());
    } catch (...) {
        m_package.clear(); // perhaps it is the reason
        m_game.recover();
        throw;
    }
    std::string().swap(m_package);
    const auto have = m_game.installed();
    set([&](State& s) {
        s.kind = State::Ready;
        const std::string v = toText(r.version);
        s.message = repair ? "Wizzwar " + v + " is repaired." : s.version ? "Updated to " + v + "." : "Wizzwar " + v + " is installed.";
        s.version = r.version;
        if (have) s.notes = have->notes;
        if (!result.setAside.empty()) s.more = "Your changed files are now in " + toUtf8(result.aside);
        else if (!result.kept.empty()) s.more = std::format("{} that you changed {} still in use. If something does not work, choose Repair.", files(result.kept.size()), result.kept.size() == 1 ? "is" : "are");
    });
}

void Updater::doUpdate() {
    m_game.recover();
    const auto have = m_game.installed();
    set([&](State& s) {
        s.version = have ? std::optional(have->version) : std::nullopt;
        if (have) s.notes = have->notes;
    });
    const Release r = ask("/latest");
    if (have && r.version <= have->version) {
        set([&](State& s) {
            s.kind = State::Ready, s.message = "You have the newest version.";
            if (r.version == have->version) s.notes = r.notes; // somebody may have corrected them
        });
        return;
    }
    set([&](State& s) { s.notes = r.notes, s.next = r.version; });
    if (r.url.empty()) {
        const std::string wait = std::format("Version {} is out, but not yet for your computer. Try again a little later.", toText(r.version));
        if (!have) throw std::runtime_error(wait);
        set([&](State& s) { s.kind = State::Ready, s.message = wait; });
        return;
    }
    install(r, false);
}

void Updater::doCheck() {
    const auto differences = m_game.check(progress());
    const auto have = m_game.installed();
    set([&](State& s) {
        s.kind = differences.empty() ? State::Ready : State::Different;
        s.differences = differences;
        if (have) s.message = std::format("All {} are as they should be.", files(have->files.size()));
    });
}

void Updater::doRepair() {
    const auto have = m_game.installed();
    if (!have) return doUpdate();
    const Release r = ask("/tags/v" + toText(have->version));
    if (r.url.empty() || r.version != have->version) throw std::runtime_error(std::format("version {} can no longer be downloaded", toText(have->version)));
    install(r, true);
}

} // namespace wz::launcher
