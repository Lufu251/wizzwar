// A real server and real clients within one test.
#pragma once
#include "net/session.hpp"
#include "server.hpp"
#include "test.hpp"
#include <thread>
using namespace wz;

inline ServerConfig config(const char* mode = "map") {
    ServerConfig c;
    c.port = 0; // any free port
    c.mode = mode;
    c.rotation = {"sunken_courtyard"};
    return c;
}

// Runs a real server and real clients over loopback in real time.
struct Net {
    Server server;
    std::vector<std::unique_ptr<Session>> clients;
    using Clock = std::chrono::steady_clock;
    Clock::time_point start = Clock::now();
    long ticks = 0;

    explicit Net(ServerConfig c) : server(c, WZ_DATA_DIR) {}
    Session& add(const std::string& name, const std::string& pw = "", int lagMs = -1, float loss = 0) {
        auto& s = *clients.emplace_back(std::make_unique<Session>());
        s.lag->latencyMs = std::max(0, lagMs);
        s.lag->jitterMs = lagMs > 0 ? 8 : 0;
        s.lag->loss = loss;
        s.connect("127.0.0.1", server.port(), name, pw, lagMs >= 0);
        return s;
    }
    Session& comeBack(const Place& p, const std::string& pw = "", double seconds = 20) { // like a game that was started again
        auto& s = *clients.emplace_back(std::make_unique<Session>());
        s.comeBack(p, pw, seconds);
        return s;
    }
    template <class F> bool run(float seconds, F&& perTick) { // stops early when perTick returns true
        long end = ticks + long(seconds * kTickRate);
        while (ticks < end) {
            std::this_thread::sleep_until(start + std::chrono::microseconds(ticks * 1000000 / kTickRate));
            ++ticks;
            server.pump(0);
            server.tick();
            double now = std::chrono::duration<double>(Clock::now() - start).count();
            for (auto& c : clients) c->update(now);
            if (perTick()) return true;
        }
        return false;
    }
    bool until(float seconds, const std::function<bool()>& f) { return run(seconds, f); }
};
using S = Session::State;

struct Lobby : Net {
    std::vector<Session*> all;
    Lobby(ServerConfig c, size_t players) : Net(c) { join(players); }
    void join(size_t count) {
        while (all.size() < count) { // one after the other, so that all[n] is player n
            all.push_back(&add("P" + std::to_string(all.size())));
            REQUIRE(until(4, [&] { return size_t(std::count_if(first().players.begin(), first().players.end(), [](const RosterEntry& p) { return p.bot == BotLevel::None; })) == all.size() && all.back()->state == S::Lobby; }));
        }
    }
    const RosterMsg& first() const { return all[0]->roster; }
    bool shows(const std::string& map, Mode mode) {
        return until(2, [&] { return first().mapId == map && first().mode == mode; });
    }
    std::vector<std::string> offered() const {
        std::vector<std::string> v;
        for (const MapChoice& m : first().candidates)
            if (!m.rematch) v.push_back(m.id);
        return v;
    }
};
inline ServerConfig votes(std::vector<std::string> maps, const char* mode = "map") {
    ServerConfig c = config(mode);
    c.rotation = std::move(maps);
    return c;
}
constexpr u8 kTdm = u8(Mode::TeamDeathmatch), kLws = u8(Mode::LastWizardStanding), kCap = u8(Mode::Capture);
