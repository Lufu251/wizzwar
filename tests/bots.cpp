// Fills a server with players who fight on their own, for measurements and long test runs.
//   wizzwar_bots HOST:PORT COUNT [SECONDS] [churn]
// churn: they also leave, vanish without a goodbye and come back at random moments.
#include "bot.hpp"
#include "log.hpp"
#include "net/session.hpp"
#include <cstring>
#include <thread>
using namespace wz;

struct Player {
    std::unique_ptr<Session> session = std::make_unique<Session>();
    std::unique_ptr<Bot> bot;
    int match = 0;
    double back = 0; // when it joins again
};

int main(int argc, char** argv) {
    if (argc < 3) return std::puts("wizzwar_bots HOST:PORT COUNT [SECONDS] [churn]"), 2;
    std::string host = argv[1];
    int port = kDefaultPort, count = std::clamp(std::atoi(argv[2]), 1, kMaxPlayers);
    if (size_t c = host.rfind(':'); c != std::string::npos) port = std::atoi(host.c_str() + c + 1), host.resize(c);
    double seconds = argc > 3 ? std::atof(argv[3]) : 1e9;
    bool churn = argc > 4 && !std::strcmp(argv[4], "churn");
    enet_initialize();
    {
        std::vector<Player> players(static_cast<size_t>(count));
        std::mt19937 rng(9);
        int joined = 0, matches = 0, lost = 0, came = 0;
        using Clock = std::chrono::steady_clock;
        auto start = Clock::now();
        for (long tick = 0;; ++tick) {
            std::this_thread::sleep_until(start + std::chrono::microseconds(tick * 1000000 / kTickRate));
            double now = double(tick) / kTickRate;
            if (now > seconds) break;
            for (size_t i = 0; i < players.size(); ++i) {
                Player& p = players[i];
                Session& s = *p.session;
                auto before = s.state;
                s.update(now);
                if (before == Session::State::Lost && s.state == Session::State::Match) ++came;
                s.takeEvents();
                s.takeRejectedCasts();
                if (s.state == Session::State::Offline && now >= p.back) {
                    s.connect(host, u16(port), "Bot " + std::to_string(i + 1), "", churn); // a simulated connection can be cut
                    s.lag->latencyMs = s.lag->jitterMs = 0;
                    s.lag->loss = 0;
                    ++joined;
                    p.back = now + 3;
                } else if (s.state == Session::State::Lobby) {
                    if (const RosterEntry* me = s.player(s.slot); me && !me->ready && tick % 30 == 0) s.setReady(true);
                } else if (s.state == Session::State::Match && s.arena) {
                    if (s.matchCounter != p.match) {
                        p.match = s.matchCounter;
                        p.bot = std::make_unique<Bot>(u32(p.match * 100 + int(i)));
                        matches += i == 0;
                    }
                    vec2 enemy{0}, self = s.self.pos;
                    float best = 1e9f;
                    const RosterEntry* me = s.player(s.slot);
                    for (const ActorState& a : s.view(1).actors) {
                        const RosterEntry* o = s.player(a.id);
                        if (a.id == s.slot || !(a.status & StAlive) || (isTeamMode(s.matchInfo.mode) && me && o && o->team == me->team)) continue;
                        if (float d = glm::length(a.pos - self); d < best) best = d, enemy = a.pos;
                    }
                    s.step(p.bot->next(self, best < 1e8f ? (self + enemy) * 0.5f : vec2(0), enemy));
                }
                if (churn && s.state != Session::State::Offline && s.state != Session::State::Lost && rng() % 900 == 0) {
                    if (rng() % 2) s.disconnect(), p.back = now + double(rng() % 4);
                    else s.lag->loss = 1, ++lost, p.back = now + 9 + double(rng() % 6); // the cable is out
                }
                if (churn && s.lag->loss > 0 && now > p.back) s.lag->loss = 0;
            }
            if (tick % (60 * kTickRate) == 0 && tick) logInfo("bots: {} matches, {} joins, {} lost, {} came back", matches, joined, lost, came);
        }
        logInfo("bots: {} matches, {} joins, {} lost, {} came back", matches, joined, lost, came);
    }
    enet_deinitialize();
}
