// Fills a server with players who fight on their own, for measurements and long test runs.
//   wizzwar_bots HOST:PORT COUNT [SECONDS] [churn] [lazy]
// churn: they also leave, vanish without a goodbye and come back at random moments.
// lazy: they are often not ready, vote, mix the teams and join the running match later.
#include "dicebot.hpp"
#include "log.hpp"
#include "net/session.hpp"
#include <cstring>
#include <thread>
using namespace wz;

struct Player {
    std::unique_ptr<Session> session = std::make_unique<Session>();
    std::unique_ptr<DiceBot> bot;
    int match = 0;
    double back = 0; // when it joins again
};

int main(int argc, char** argv) {
    if (argc < 3) return std::puts("wizzwar_bots HOST:PORT COUNT [SECONDS] [churn] [lazy]"), 2;
    std::string host = argv[1];
    int port = kDefaultPort, count = std::clamp(std::atoi(argv[2]), 1, kMaxPlayers);
    if (size_t c = host.rfind(':'); c != std::string::npos) port = std::atoi(host.c_str() + c + 1), host.resize(c);
    double seconds = argc > 3 ? std::atof(argv[3]) : 1e9;
    bool churn = false, lazy = false;
    for (int i = 4; i < argc; ++i) churn |= !std::strcmp(argv[i], "churn"), lazy |= !std::strcmp(argv[i], "lazy");
    enet_initialize();
    {
        std::vector<Player> players(static_cast<size_t>(count));
        std::mt19937 rng(9);
        int joined = 0, later = 0, matches = 0, lost = 0, came = 0;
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
                    s.setMagicks(MagickSet(rng())); // the server takes as many as there are slots
                    s.connect(host, u16(port), "Bot " + std::to_string(i + 1), "", churn); // a simulated connection can be cut
                    s.lag->latencyMs = s.lag->jitterMs = 0;
                    s.lag->loss = 0;
                    ++joined;
                    p.back = now + 3;
                } else if (s.state == Session::State::Lobby && lazy) {
                    if (rng() % 120) continue;
                    if (s.roster.inMatch) {
                        if (rng() % 3 == 0) s.joinMatch(), ++later;
                    } else if (const auto& c = s.roster.candidates; rng() % 4 == 0) s.shuffleTeams();
                    else if (rng() % 3 == 0 && !c.empty()) {
                        const MapChoice& m = c[rng() % c.size()];
                        s.vote(m.id, rng() % 2 ? kNoVote : u8(1 + rng() % (kModeCount - 1)), m.rematch);
                    } else s.setReady(rng() % 5 != 0);
                } else if (s.state == Session::State::Lobby) {
                    if (const RosterEntry* me = s.player(s.slot); me && !me->ready && tick % 30 == 0) s.setReady(true);
                } else if (s.state == Session::State::Match && s.arena) {
                    if (s.matchCounter != p.match) {
                        p.match = s.matchCounter;
                        p.bot = std::make_unique<DiceBot>(u32(p.match * 100 + int(i)));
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
            if (tick % (60 * kTickRate) == 0 && tick) logInfo("bots: {} matches, {} joins, {} lost, {} came back, {} joined later", matches, joined, lost, came, later);
        }
        logInfo("bots: {} matches, {} joins, {} lost, {} came back, {} joined later", matches, joined, lost, came, later);
    }
    enet_deinitialize();
}
