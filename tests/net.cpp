#include "net/session.hpp"
#include "server.hpp"
#include "test.hpp"
#include <random>
#include <thread>
using namespace wz;

static ServerConfig config(const char* mode = "map") {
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

TEST(net_join_lobby_and_sandbox) {
    Net n(config());
    Session& a = n.add("Ada");
    REQUIRE(n.until(3, [&] { return a.state == S::Lobby && a.roster.players.size() == 1; }));
    CHECK(a.roster.players[0].name == "Ada");
    a.setReady(true);
    REQUIRE(n.until(3, [&] { return a.state == S::Match && a.self.alive; }));
    CHECK(a.matchInfo.mode == Mode::Sandbox);
    // A second player ends the sandbox and brings everyone to the lobby
    Session& b = n.add("Ada");
    REQUIRE(n.until(3, [&] { return a.state == S::Lobby && b.state == S::Lobby && a.roster.players.size() == 2; }));
    CHECK(a.roster.players[1].name == "Ada (2)");
    CHECK(a.roster.players[0].team != a.roster.players[1].team);
    b.disconnect();
    REQUIRE(n.until(3, [&] { return a.roster.players.size() == 1; }));
}
TEST(net_password_full_server_and_version) {
    ServerConfig c = config();
    c.password = "hunter2";
    c.maxPlayers = 1;
    Net n(c);
    Session &wrong = n.add("X", "nope"), &none = n.add("Y");
    REQUIRE(n.until(4, [&] { return !wrong.error.empty() && wrong.state == S::Offline && none.state == S::Offline; }));
    CHECK(wrong.error == "Wrong password.");
    CHECK(none.error.find("password") != std::string::npos);
    Session& ok = n.add("Z", "hunter2");
    REQUIRE(n.until(3, [&] { return ok.state == S::Lobby; }));
    Session& late = n.add("W", "hunter2");
    REQUIRE(n.until(3, [&] { return late.state == S::Offline; }));
    CHECK(late.error == "The server is full.");
    HelloMsg h;
    h.version = 999;
    auto d = encode(h);
    CHECK(helloVersion(d.data(), d.size()) == 999u);
}
TEST(net_server_gone_is_reported) {
    Session s;
    s.connect("127.0.0.1", 9, "A", "", false);
    double t = 0;
    for (int i = 0; i < 1000 && s.state != S::Offline; ++i) {
        s.update(t += 0.02);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(s.state == S::Offline && !s.error.empty());
}

// Drives a wizard around with casts and checks how far the prediction is off.
static void playTest(int lagMs, float loss, float maxAverageError, const char* map = "sunken_courtyard", vec2 around = {-20, 8}, bool ring = false) {
    ServerConfig cfg = config("tdm");
    cfg.rotation = {map};
    Net n(cfg);
    Session &a = n.add("A", "", lagMs, loss), &b = n.add("B", "", lagMs, loss);
    REQUIRE(n.until(5, [&] { return a.state == S::Lobby && b.state == S::Lobby; }));
    a.setReady(true);
    b.setReady(true);
    REQUIRE(n.until(8, [&] { return a.state == S::Match && b.state == S::Match && a.view(1).phase == Phase::Playing; }));
    double sum = 0;
    float worst = 0;
    int samples = 0, casts = 0, t = 0, jumps = 0;
    vec2 last = a.self.pos;
    n.run(8, [&] {
        InputCmd in;
        in.aim = around + vec2(6 * std::cos(t * 0.02f), 6 * std::sin(t * 0.03f));
        in.buttons = BtnMove;
        if (ring) { // locks itself up in stone and keeps running against it
            if (t % 90 == 10) in.presses[in.pressCount++] = Element::Shield, in.presses[in.pressCount++] = Element::Earth;
            if (t % 90 == 20) in.buttons |= BtnArea;
        } else {
            if (t % 90 == 10) in.presses[in.pressCount++] = Element::Earth;
            if (t % 90 > 20 && t % 90 < 60) in.buttons |= BtnCast;
        }
        ++t;
        casts += int(a.step(in).size());
        InputCmd idle;
        b.step(idle);
        float e = a.stats().correction;
        sum += e;
        worst = std::max(worst, e);
        ++samples;
        if (glm::length(a.self.pos - last) > 0.5f) ++jumps;
        last = a.self.pos;
        return false;
    });
    std::printf("    %d ms / %.0f%% loss: average correction %.4f, worst %.3f, jumps %d, ping %d, pending %d\n", lagMs, loss * 100, sum / samples, worst, jumps, a.stats().ping,
                a.stats().pending);
    CHECK(sum / samples < maxAverageError);
    CHECK(jumps == 0);
    CHECK(casts >= 4);
    CHECK(n.server.match() && glm::length(n.server.match()->world.actors[a.slot].core.pos - a.self.pos) < 2.5f);
    // B sees A move
    for (const ActorState& s : b.view(1).actors)
        if (s.id == a.slot) CHECK(glm::length(s.pos - a.self.pos) < 5);
    // The server ran everything the client sent
    CHECK(a.stats().pending < 12 + lagMs / 8);
}
TEST(net_prediction_on_ice) { playTest(100, 0.02f, 0.01f, "frostmere", {-14, 2}); }
TEST(net_prediction_at_the_edge_of_a_chasm) { playTest(100, 0.02f, 0.01f, "shattered_span", {-12, 9}); }
TEST(net_prediction_inside_a_ring_of_walls) { playTest(100, 0.02f, 0.03f, "sunken_courtyard", {-20, 8}, true); }
TEST(net_prediction_on_a_perfect_line) { playTest(-1, 0, 0.005f); }
TEST(net_prediction_at_100ms_and_2_percent_loss) { playTest(100, 0.02f, 0.03f); }
TEST(net_prediction_at_200ms_and_10_percent_loss) { playTest(200, 0.10f, 0.15f); }

TEST(net_speed_hack_gains_nothing) {
    Net n(config("tdm"));
    Session &a = n.add("A"), &b = n.add("B");
    REQUIRE(n.until(3, [&] { return a.state == S::Lobby && b.state == S::Lobby; }));
    a.setReady(true);
    b.setReady(true);
    REQUIRE(n.until(8, [&] { return a.state == S::Match && a.view(1).phase == Phase::Playing; }));
    vec2 start = n.server.match()->world.actors[a.slot].core.pos;
    vec2 aim = {start.x > 0 ? 25 : -25, 13};
    float path = 0;
    vec2 last = start;
    n.run(1, [&] {
        InputCmd in;
        in.aim = aim;
        in.buttons = BtnMove;
        for (int i = 0; i < 4; ++i) a.step(in); // four times real time
        vec2 p = n.server.match()->world.actors[a.slot].core.pos;
        path += glm::length(p - last);
        last = p;
        return false;
    });
    CHECK(path < testData().wizard.moveSpeed * 1.25f);
}
TEST(net_garbage_is_survived) {
    std::mt19937 rng(7);
    // Decoders must reject or accept random and truncated input without misbehaving
    WelcomeMsg w;
    w.balance = "abc";
    SnapshotMsg snap;
    snap.actors.resize(3);
    auto good = encode(snap);
    for (size_t cut = 0; cut < good.size(); ++cut) CHECK(!decode<SnapshotMsg>(good.data(), cut));
    CHECK(decode<SnapshotMsg>(good.data(), good.size()));
    for (int i = 0; i < 20000; ++i) {
        std::vector<u8> d(rng() % 200 + 1);
        for (u8& b : d) b = u8(rng());
        d[0] = u8(Msg::Snapshot); decode<SnapshotMsg>(d.data(), d.size());
        d[0] = u8(Msg::Inputs); decode<InputsMsg>(d.data(), d.size());
        d[0] = u8(Msg::Events); decode<EventsMsg>(d.data(), d.size());
        d[0] = u8(Msg::Hello); decode<HelloMsg>(d.data(), d.size());
        d[0] = u8(Msg::Roster); decode<RosterMsg>(d.data(), d.size());
    }
    // A rude client gets kicked, everyone else plays on
    Net n(config());
    Session& ok = n.add("Good");
    ENetHost* host = enet_host_create(nullptr, 1, kChannels, 0, 0);
    ENetAddress addr{};
    enet_address_set_host_ip(&addr, "127.0.0.1");
    addr.port = n.server.port();
    ENetPeer* peer = enet_host_connect(host, &addr, kChannels, 0);
    bool kicked = false, connected = false;
    n.run(4, [&] {
        ENetEvent ev;
        while (enet_host_service(host, &ev, 0) > 0) {
            if (ev.type == ENET_EVENT_TYPE_CONNECT) connected = true;
            if (ev.type == ENET_EVENT_TYPE_DISCONNECT) kicked = true;
            if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
        }
        if (connected && !kicked) {
            u8 junk[64];
            for (u8& b : junk) b = u8(rng());
            enet_peer_send(peer, u8(rng() % kChannels), enet_packet_create(junk, sizeof junk, 0));
        }
        return kicked;
    });
    CHECK(kicked);
    CHECK(ok.state == S::Lobby);
    enet_host_destroy(host);
}
TEST(names_are_cleaned) {
    CHECK(cleanName("  Bob\n\t ") == "Bob");
    CHECK(cleanName("\x01\x02") == "Wizard");
    CHECK(cleanName(std::string(100, 'x')).size() == kMaxName);
    CHECK(cleanName("Zo\xC3\xAB") == "Zo\xC3\xAB");
    CHECK(cleanName("a\xC3") == "a");
}
TEST(net_rotation_fits_the_number_of_players_and_clients_know_the_maps) {
    ServerConfig c = config();
    c.rotation = {"sunken_ruins", "sunken_courtyard", "forgotten_citadel"};
    c.maxPlayers = 8;
    Net n(c);
    std::vector<Session*> all;
    auto join = [&](size_t count, const std::string& expected) {
        while (all.size() < count) all.push_back(&n.add("P" + std::to_string(all.size())));
        REQUIRE(n.until(4, [&] { return all[0]->roster.players.size() == count && all[0]->roster.mapId == expected; }));
    };
    join(2, "sunken_courtyard");
    join(5, "sunken_ruins");
    join(7, "forgotten_citadel");
    CHECK(all[0]->roster.mapSize == MapSize::Large && all[0]->roster.mapMin == 6 && all[0]->roster.mapMax == 8);
    REQUIRE(all[0]->serverMaps.size() == 3);
    for (const auto& m : all[0]->serverMaps) CHECK(m.checksum == mapChecksum(readTextFile(std::string(WZ_DATA_DIR) + "/maps/" + m.id + ".json")));
    for (Session* s : all) s->setReady(true);
    REQUIRE(n.until(6, [&] { return std::all_of(all.begin(), all.end(), [](Session* s) { return s->state == S::Match && s->self.alive; }); }));
    CHECK(all[6]->matchInfo.mapId == "forgotten_citadel");
}

// ---------------------------------------------------------------- voting

struct Lobby : Net {
    std::vector<Session*> all;
    Lobby(ServerConfig c, size_t players) : Net(c) { join(players); }
    void join(size_t count) {
        while (all.size() < count) { // one after the other, so that all[n] is player n
            all.push_back(&add("P" + std::to_string(all.size())));
            REQUIRE(until(4, [&] { return first().players.size() == all.size() && all.back()->state == S::Lobby; }));
        }
    }
    const RosterMsg& first() const { return all[0]->roster; }
    bool shows(const std::string& map, Mode mode) {
        return until(2, [&] { return first().mapId == map && first().mode == mode; });
    }
    std::vector<std::string> offered() const {
        std::vector<std::string> v;
        for (const MapChoice& m : first().candidates) v.push_back(m.id);
        return v;
    }
};
static ServerConfig votes(std::vector<std::string> maps, const char* mode = "map") {
    ServerConfig c = config(mode);
    c.rotation = std::move(maps);
    return c;
}
constexpr u8 kTdm = u8(Mode::TeamDeathmatch), kLws = u8(Mode::LastWizardStanding), kCap = u8(Mode::Capture);

TEST(net_votes_decide_map_and_mode) {
    Lobby l(votes({"sunken_courtyard", "pumpkin_hollow", "frostmere", "sunken_ruins"}), 4);
    CHECK((l.offered() == std::vector<std::string>{"sunken_courtyard", "pumpkin_hollow", "frostmere", "sunken_ruins"}));
    CHECK(l.shows("sunken_courtyard", Mode::TeamDeathmatch)); // nobody voted: the rotation and the mode of the map
    l.all[0]->vote("frostmere", kNoVote);
    CHECK(l.shows("frostmere", Mode::LastWizardStanding));
    l.all[1]->vote("pumpkin_hollow", kCap);
    CHECK(l.shows("pumpkin_hollow", Mode::Capture)); // a tie goes to the one that is listed first
    l.all[2]->vote("frostmere", kLws);
    l.all[3]->vote("frostmere", kLws);
    CHECK(l.shows("frostmere", Mode::LastWizardStanding));
    CHECK(l.first().players[1].mapVote == 1 && l.first().players[1].modeVote == kCap); // everyone sees who wants what
    l.all[2]->vote("pumpkin_hollow", kCap); // changed their mind
    l.all[3]->vote("", kNoVote);
    CHECK(l.shows("pumpkin_hollow", Mode::Capture));
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(4, [&] { return std::all_of(l.all.begin(), l.all.end(), [](Session* s) { return s->state == S::Match; }); }));
    CHECK(l.all[3]->matchInfo.mapId == "pumpkin_hollow" && l.all[3]->matchInfo.mode == Mode::Capture && l.all[3]->matchInfo.scoreToWin == testData().capture.scoreToWinOnePoint);
    REQUIRE(l.until(2, [&] { return !l.all[0]->view(1).points.empty(); }));
    // After the match: new votes, and not the same map again
    l.server.match()->finish();
    REQUIRE(l.until(3, [&] { return l.all[0]->state == S::Lobby && !l.first().inMatch; }));
    auto o = l.offered();
    CHECK(o.size() == 3 && std::find(o.begin(), o.end(), "pumpkin_hollow") == o.end());
    for (const RosterEntry& p : l.first().players) CHECK(p.mapVote == kNoVote && p.modeVote == kNoVote && !p.ready);
}
TEST(net_votes_follow_the_number_of_players) {
    Lobby l(votes({"sunken_courtyard", "frostmere", "ember_rift", "harvest_vale"}), 1);
    CHECK(l.offered().size() == 4); // alone: any map to practise on
    l.join(5);
    CHECK((l.offered() == std::vector<std::string>{"frostmere", "sunken_courtyard", "ember_rift"})); // one fits, the closest two are added
    l.all[1]->vote("sunken_courtyard", kTdm);
    l.all[2]->vote("frostmere", kLws);
    l.all[3]->vote("frostmere", kLws);
    CHECK(l.shows("frostmere", Mode::LastWizardStanding));
    l.join(7);
    CHECK((l.offered() == std::vector<std::string>{"ember_rift", "harvest_vale", "frostmere"}));
    CHECK(l.first().players[1].mapVote == kNoVote && l.first().players[2].mapVote == 2); // the vote for a map that is gone is gone too
    l.all[2]->disconnect();
    l.all[3]->disconnect();
    REQUIRE(l.until(3, [&] { return l.first().players.size() == 5; }));
    CHECK(l.shows("frostmere", Mode::TeamDeathmatch)); // whoever leaves takes their vote along
}
TEST(net_votes_can_be_limited_or_switched_off) {
    {
        Lobby l(votes({"sunken_courtyard", "pumpkin_hollow"}, "lws"), 2);
        CHECK(!l.first().modeVote);
        l.all[0]->vote("pumpkin_hollow", kCap);
        CHECK(l.shows("pumpkin_hollow", Mode::LastWizardStanding)); // only the map
        CHECK(l.first().players[0].modeVote == kNoVote);
    }
    ServerConfig c = votes({"sunken_courtyard", "pumpkin_hollow"});
    c.voting = false;
    Lobby l(c, 2);
    CHECK(l.first().candidates.empty() && !l.first().modeVote);
    l.all[0]->vote("pumpkin_hollow", kCap);
    l.run(0.5f, [] { return false; });
    CHECK(l.first().mapId == "sunken_courtyard" && l.first().mode == Mode::TeamDeathmatch);
}
TEST(net_votes_that_make_no_sense_do_no_harm) {
    Lobby l(votes({"sunken_courtyard", "pumpkin_hollow"}), 2);
    l.all[0]->vote("no_such_map", kNoVote);
    l.run(0.3f, [] { return false; });
    CHECK(l.first().mapId == "sunken_courtyard" && l.first().players.size() == 2);
    for (int i = 0; i < 400; ++i) l.all[0]->vote("pumpkin_hollow", kCap); // a flood gets that player thrown out, nobody else
    REQUIRE(l.until(4, [&] { return l.all[0]->state == S::Offline; }));
    CHECK(l.all[1]->state == S::Lobby);
    l.all[1]->vote("pumpkin_hollow", 77); // not a mode: counts as an invalid packet
    REQUIRE(l.until(2, [&] { return l.all[1]->roster.players.size() == 1; }));
    CHECK(l.all[1]->state == S::Lobby && l.all[1]->roster.players[0].modeVote == kNoVote);
}
