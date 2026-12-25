// Training: the server inside the client, its rules, and the dummies.
#include "net/training.hpp"
#include "test.hpp"
#include <filesystem>
#include <fstream>
#include <random>
#include <thread>
using namespace wz;
using S = Session::State;
namespace fs = std::filesystem;

static std::vector<std::string> allMaps() {
    if (const char* one = std::getenv("WZ_MAP")) return {one};
    Session s;
    return Training(s, WZ_DATA_DIR).maps();
}

// A client in real time, with the server in its own thread as in the game
struct Practice {
    Session session;
    Training training{session, WZ_DATA_DIR};
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    void frame() {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        session.update(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
        training.update();
    }
    bool until(float seconds, const std::function<bool()>& f) {
        auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < end) {
            frame();
            if (f()) return true;
        }
        return false;
    }
    bool plays() const { return session.state == S::Match && session.self.alive; }
};

TEST(net_training_starts_on_every_map) {
    Practice p;
    REQUIRE(!allMaps().empty());
    for (const std::string& map : allMaps()) {
        p.training.start(map, "Ada");
        CHECK(p.training.error.empty());
        auto t = std::chrono::steady_clock::now();
        REQUIRE(p.until(5, [&] { return p.plays(); }));
        CHECK(std::chrono::steady_clock::now() - t < std::chrono::seconds(2));
        CHECK(p.session.matchInfo.mapId == map && p.session.matchInfo.mode == Mode::Sandbox);
        CHECK(p.session.player(p.session.slot)->name == "Ada");
    }
    p.training.stop();
    CHECK(p.session.state == S::Offline && p.session.error.empty() && !p.training.active());
}
#ifdef __linux__
static long threads() { return std::distance(fs::directory_iterator("/proc/self/task"), {}); }
static long sockets() {
    return std::count_if(fs::directory_iterator("/proc/self/fd"), {}, [](const fs::directory_entry& e) {
        std::error_code ec;
        return fs::read_symlink(e.path(), ec).string().starts_with("socket:");
    });
}
TEST(net_training_leaves_nothing_behind) {
    std::thread([] {}).join(); // the thread checker starts one of its own with the first thread
    Practice p;
    const long before = threads(), open = sockets();
    for (int i = 0; i < 20; ++i) {
        p.training.start("sunken_courtyard", "Ada");
        if (i % 4) REQUIRE(p.until(3, [&] { return p.plays(); })); // every fourth time it is stopped while it still connects
        if (i % 2) p.training.stop(); // otherwise the next start replaces it
    }
    p.training.stop();
    CHECK(threads() == before && sockets() == open);
}
#endif
TEST(net_training_can_only_be_reached_from_this_computer) {
    LocalServer s(WZ_DATA_DIR, "sunken_courtyard", {});
    ServerConfig c;
    c.port = 0;
    c.rotation = {"sunken_courtyard"};
    Server open(c, WZ_DATA_DIR);
    // Knock at an address of this computer that is not 127.0.0.1. All of 127.x.x.x leads here on Linux, and a closed door is reported there
    [[maybe_unused]] auto closed = [](const char* host, u16 port) {
        ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
        ENetAddress a{};
        enet_address_set_host_ip(&a, host);
        a.port = port;
        enet_socket_connect(socket, &a);
        char byte = 0;
        ENetBuffer b{};
        b.data = &byte;
        b.dataLength = 1;
        bool refused = false;
        for (int i = 0; i < 5; ++i) {
            refused |= enet_socket_send(socket, nullptr, &b, 1) < 0;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        enet_socket_destroy(socket);
        return refused;
    };
#ifdef __linux__
    CHECK(!closed("127.0.0.1", s.port()) && closed("127.0.0.2", s.port()));
    CHECK(!closed("127.0.0.1", open.port()) && !closed("127.0.0.2", open.port())); // an ordinary server listens everywhere
#endif
    // Another program on this computer does not know the password
    Session other;
    other.connect("127.0.0.1", s.port(), "Eve", "guess", false);
    double t = 0;
    for (int i = 0; i < 300 && other.state != S::Offline; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        other.update(t += 0.01);
    }
    CHECK(other.error == "Wrong password.");
}
TEST(training_reports_damaged_files) {
    fs::path dir = fs::temp_directory_path() / ("wizzwar_test_" + std::to_string(std::random_device{}()));
    struct Cleanup { fs::path p; ~Cleanup() { fs::remove_all(p); } } cleanup{dir};
    fs::copy(WZ_DATA_DIR, dir, fs::copy_options::recursive);
    std::ofstream(dir / "maps/frostmere.json") << "{ \"title\": ";
    Session s;
    Training t(s, dir);
    t.start("frostmere", "Ada");
    CHECK(!t.active() && t.error.find("frostmere") != std::string::npos && s.state == S::Offline);
    t.start("sunken_courtyard", "Ada"); // one damaged map does not spoil the others
    CHECK(t.active() && t.error.empty());
    t.stop();
    t.start("no_such_map", "Ada");
    CHECK(!t.active() && !t.error.empty());
    std::ofstream(dir / "balance/forms.json") << "nonsense";
    t.start("sunken_courtyard", "Ada");
    CHECK(!t.active() && !t.error.empty());
    fs::remove_all(dir / "maps");
    CHECK(t.maps().empty());
}
TEST(net_training_messages_need_a_training_server) {
    ServerConfig c;
    c.port = 0;
    c.rotation = {"sunken_courtyard"};
    Server server(c, WZ_DATA_DIR);
    Session s;
    s.connect("127.0.0.1", server.port(), "Ada", "", false);
    double now = 0;
    auto run = [&](float seconds, const std::function<bool()>& f) {
        for (int i = 0; i < int(seconds * 60); ++i) {
            server.pump(0);
            server.tick();
            s.update(now += 1 / 60.0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (f()) return true;
        }
        return false;
    };
    REQUIRE(run(5, [&] { return s.state == S::Lobby; }));
    s.setReady(true);
    REQUIRE(run(5, [&] { return s.state == S::Match && s.self.alive; }));
    TrainingOptions o;
    o.dummies = 8;
    o.cooldowns = false;
    s.training(o, true);
    run(0.5f, [] { return false; });
    REQUIRE(server.match());
    CHECK(!s.self.noCooldowns && std::count_if(server.match()->world.actors.begin(), server.match()->world.actors.end(), [](const Actor& a) { return a.dummy; }) == testData().sandbox.dummies);
    for (int i = 0; i < 6; ++i) s.training(o, true); // counts as rubbish, so whoever insists is thrown out
    CHECK(run(3, [&] { return s.state == S::Offline; }));
}
TEST(net_training_without_cooldowns_rejects_no_cast) {
    Practice p;
    p.training.options.cooldowns = false;
    p.training.options.dummies = 0;
    p.training.start("sunken_courtyard", "Ada");
    REQUIRE(p.until(5, [&] { return p.plays(); }));
    CHECK(p.session.self.noCooldowns);
    const ElementSet haste = testData().magickElements[size_t(Magick::Haste)];
    int casts = 0, magicks = 0, fails = 0, rejected = 0, t = 0;
    auto next = std::chrono::steady_clock::now();
    for (; t < 60 * 6; ++t) { // haste, an area and a self cast every 4 ticks each, far quicker than any pause allows
        std::this_thread::sleep_until(next += std::chrono::microseconds(1000000 / 60));
        p.frame();
        InputCmd in;
        in.aim = p.session.self.pos + vec2(3, 1);
        int k = t % 12;
        if (k == 0) for (int i = 0; i < haste.n; ++i) in.presses[in.pressCount++] = haste.e[size_t(i)];
        if (k == 1) in.buttons |= BtnMagick;
        if (k == 4 || k == 8) in.presses[in.pressCount++] = Element::Water;
        if (k == 5) in.buttons |= BtnArea;
        if (k == 9) in.buttons |= BtnSelf;
        for (const CastEvent& c : p.session.step(in)) {
            ++casts;
            magicks += c.kind == CastKind::Magick;
            fails += c.kind == CastKind::Fail;
        }
        rejected += int(p.session.takeRejectedCasts().size());
    }
    CHECK(magicks == 30 && casts == 90 && fails == 0 && rejected == 0);
    // Back on, while playing
    p.training.options.cooldowns = true;
    p.training.apply();
    REQUIRE(p.until(2, [&] { p.session.step({}); return !p.session.self.noCooldowns; }));
}
TEST(cooldowns_off_keep_charging_and_the_longest_beam) {
    Arena arena;
    arena.half = {30, 30};
    for (bool off : {false, true}) {
        PlayerCore p;
        p.alive = true;
        p.noCooldowns = off;
        std::vector<CastEvent> out;
        auto step = [&](u8 buttons, std::initializer_list<Element> press = {}) {
            InputCmd in;
            in.aim = p.pos + vec2(5, 0);
            in.buttons = buttons;
            for (Element e : press) in.presses[in.pressCount++] = e;
            stepCore(p, in, {testData(), arena, {}, {}}, out);
        };
        step(0, {Element::Arcane});
        int ticks = 0;
        for (step(BtnCast); p.cast == CastState::Beam && ticks < 6000; ++ticks) step(BtnCast);
        CHECK(std::abs(float(ticks) * kDt - testData().beam.maxDuration) < 0.05f);
        for (int i = 0; i < 120; ++i) step(0);
        out.clear();
        step(0, {Element::Earth});
        for (int i = 0; i < 30; ++i) step(BtnCast);
        step(0);
        REQUIRE(out.size() == 1);
        CHECK(std::abs(out[0].charge - 30 * kDt / testData().rock.chargeTime) < 0.03f);
        CHECK((p.cooldown > 0) == !off);
    }
}

// ---------------------------------------------------------------- dummies

static int dummies(const Match& m) {
    return int(std::count_if(m.world.actors.begin(), m.world.actors.end(), [](const Actor& a) { return a.used && a.dummy; }));
}
TEST(maps_have_room_for_every_dummy) {
    for (const std::string& map : allMaps()) {
        Match m(testData(), loadMap(map), Mode::Sandbox, {}, {{0, 0}}, 1);
        CHECK(dummies(m) == testData().sandbox.dummies); // as before
        for (int n : {8, 0, 3, 8}) {
            m.setTraining({n, DummyMode::Stand, true});
            CHECK(dummies(m) == n);
        }
        for (const Actor& a : m.world.actors) {
            if (!a.used) continue;
            CHECK(a.core.alive && !m.arena.blocked(a.core.pos, 0.6f));
            for (const Actor& b : m.world.actors)
                if (b.used && &a != &b) CHECK(glm::length(a.core.pos - b.core.pos) > 1.5f);
        }
    }
}
TEST(maps_dummies_walk_and_never_get_stuck) {
    for (const std::string& map : allMaps()) {
        Match m(testData(), loadMap(map), Mode::Sandbox, {}, {{0, 0}}, 1);
        m.setTraining({8, DummyMode::Walk, true});
        std::array<vec2, kMaxActors> last{};
        std::array<float, kMaxActors> still{}, walked{};
        std::array<vec2, kMaxActors> lo, hi;
        lo.fill(vec2(1000)), hi.fill(vec2(-1000));
        for (u8 i = kMaxPlayers; i < kMaxActors; ++i) last[i] = m.world.actors[i].core.pos;
        std::mt19937 rng(3);
        float longest = 0;
        for (int t = 0; t < 60 * 180; ++t) {
            // Now and then the player shoves them somewhere else or puts walls around them
            if (t % 600 == 599)
                for (u8 i = kMaxPlayers; i < kMaxActors; ++i)
                    if (m.world.actors[i].core.alive) m.world.actors[i].core.push = dirFromAngle(float(rng() % 628) / 100) * (t < 60 * 90 ? 4.f : 15.f);
            m.tick();
            if (t < 60 * 90)
                for (u8 i = kMaxPlayers; i < kMaxActors; ++i) CHECK(m.world.actors[i].core.alive); // nobody walks into a gap by themselves
            for (u8 i = kMaxPlayers; i < kMaxActors; ++i) {
                const PlayerCore& c = m.world.actors[i].core;
                if (!c.alive) { last[i] = c.pos, still[i] = 0; continue; }
                CHECK(!m.arena.overGap(c.pos) || glm::length(c.push) > 1);
                float step = glm::length(c.pos - last[i]);
                last[i] = c.pos;
                walked[i] += step;
                still[i] = step > 0.01f ? 0 : still[i] + kDt;
                longest = std::max(longest, still[i]);
            }
        }
        std::printf("    %s: longest pause %.2f s\n", map.c_str(), longest);
        CHECK(longest < 1.5f);
        for (u8 i = kMaxPlayers; i < kMaxActors; ++i) CHECK(walked[i] > 300); // of more than 1000 at full speed
    }
}
TEST(dummies_walk_on_between_walls_that_were_raised_around_them) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::Sandbox, {}, {{0, 0}}, 1);
    m.setTraining({1, DummyMode::Walk, false});
    Actor &me = m.world.actors[0], &d = m.world.actors[kMaxPlayers];
    for (int round = 0; round < 6; ++round) {
        me.core.pos = d.core.pos + vec2(-1.2f, 0);
        InputCmd in;
        in.aim = me.core.pos + vec2(3, 0);
        m.applyInput(0, in);
        in.buttons = BtnArea;
        in.presses[in.pressCount++] = Element::Shield, in.presses[in.pressCount++] = Element::Earth;
        m.applyInput(0, in); // a ring of stone around both
        m.tick();
        float walked = 0;
        for (int t = 0; t < 60 * 14; ++t) {
            vec2 before = d.core.pos;
            m.tick();
            if (t > 60 * 12) walked += glm::length(d.core.pos - before); // the walls are gone by now
        }
        CHECK(walked > 5);
    }
}
TEST(dummies_raise_barriers_towards_the_player) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::Sandbox, {}, {{0, 0}}, 1);
    m.setTraining({8, DummyMode::Barrier, true});
    std::array<int, kMaxActors> casts{};
    for (int t = 0; t < 60 * 30; ++t) {
        m.tick();
        if (t == 60) // the first ones come at once
            for (u8 i = kMaxPlayers; i < kMaxActors; ++i) CHECK(std::any_of(m.world.structures.begin(), m.world.structures.end(), [&](const Structure& s) { return s.owner == i; }));
        for (const GameEvent& e : m.world.events) casts[e.actor < kMaxActors ? e.actor : 0] += e.type == EventType::Cast;
        m.world.events.clear();
    }
    for (u8 i = kMaxPlayers; i < kMaxActors; ++i) {
        CHECK(casts[i] >= 4 && casts[i] <= 7);
        CHECK(m.world.actors[i].core.alive);
    }
    for (const Structure& s : m.world.structures) {
        const vec2 dummy = m.world.actors[s.owner].core.pos, me = m.world.actors[0].core.pos;
        CHECK(s.kind == StructureKind::Barrier && glm::length(s.box.pos - me) < glm::length(dummy - me));
    }
    CHECK(!m.world.structures.empty());
}
TEST(training_reset_and_options) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::Sandbox, {}, {{0, 0}}, 1);
    for (int i = 0; i < 120; ++i) m.tick();
    Actor &me = m.world.actors[0], &d = m.world.actors[kMaxPlayers], &e = m.world.actors[kMaxPlayers + 1];
    vec2 home = d.core.pos;
    m.world.damage(0, kNoActor, 60);
    me.core.cooldown = 1;
    me.core.magickCd.fill(5);
    me.core.freeze = 2;
    d.core.pos += vec2(1, 1);
    m.world.damage(kMaxPlayers, 0, 50);
    m.world.damage(kMaxPlayers + 1, 0, 9999);
    vec2 mine = me.core.pos;
    m.resetTraining();
    CHECK(me.health == testData().wizard.health && me.core.cooldown == 0 && me.core.magickCd[0] == 0 && me.core.freeze == 0 && me.core.pos == mine);
    CHECK(d.health == testData().sandbox.dummyHealth && d.core.pos == home && e.core.alive);
    m.world.damage(0, kNoActor, 9999);
    CHECK(!me.core.alive);
    m.resetTraining();
    CHECK(me.core.alive);
    m.setTraining({2, DummyMode::Stand, false});
    m.world.damage(0, kNoActor, 9999);
    for (int i = 0; i < 60 * 4; ++i) m.tick();
    CHECK(me.core.alive && me.core.noCooldowns); // stays off after a respawn
}
TEST(training_messages_are_checked) {
    TrainingMsg t;
    t.dummies = 8;
    t.mode = DummyMode::Barrier;
    auto good = encode(t);
    REQUIRE(decode<TrainingMsg>(good.data(), good.size()));
    CHECK(decode<TrainingMsg>(good.data(), good.size())->mode == DummyMode::Barrier);
    for (size_t cut = 0; cut < good.size(); ++cut) CHECK(!decode<TrainingMsg>(good.data(), cut));
    for (size_t i = 1; i < good.size(); ++i) { // every value has a limit
        auto bad = good;
        bad[i] = 9;
        CHECK(!decode<TrainingMsg>(bad.data(), bad.size()));
    }
    good.push_back(0);
    CHECK(!decode<TrainingMsg>(good.data(), good.size()));
    CHECK(u8(Msg::Hello) == 0 && u8(Msg::Reject) == 6); // other versions rely on these two
}
