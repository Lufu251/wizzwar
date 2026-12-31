// Training: the server inside the client, its rules, and the dummies.
#include "net/training.hpp"
#include "test.hpp"
#include "tutorial.hpp"
#include <set>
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
// The player only stands there: that is enough for a loss, the results and a rematch
TEST(net_duel_is_a_real_match_up_to_the_rematch) {
    Practice p;
    p.training.play({2, BotLevel::Hard, u8(Mode::TeamDeathmatch), "", true}, "Ada");
    REQUIRE(p.until(8, [&] { return p.session.state == S::Match && p.session.view(1).phase == Phase::Playing; }));
    CHECK(p.training.duel && p.training.playing() && !p.training.practising());
    CHECK(p.session.matchInfo.mode == Mode::TeamDeathmatch && p.session.matchInfo.killsToWin == kDuelKills);
    CHECK(p.session.roster.players.size() == 2 && p.session.roster.players[0].team != p.session.roster.players[1].team);
    CHECK(p.session.view(1).timer > kDuelTime - 5 && p.session.view(1).timer <= kDuelTime);
    CHECK(p.session.arena->minPlayers <= 2);
    const std::string map = p.session.matchInfo.mapId;
    float longest = 0;
    const bool over = p.until(110, [&] {
        const WorldView v = p.session.view(1);
        longest = std::max(longest, v.respawnIn);
        return v.phase == Phase::MatchEnd;
    });
    REQUIRE(over);
    const WorldView end = p.session.view(1);
    CHECK(std::max(end.teamScore[0], end.teamScore[1]) == kDuelKills && end.winner != p.session.player(p.session.slot)->team);
    CHECK(longest > kDuelPause - 0.3f && longest <= kDuelPause + 0.01f);
    REQUIRE(p.until(2, [&] { return !p.session.lines.empty(); }));
    p.session.setReady(true); // "Rematch"
    REQUIRE(p.until(8, [&] { return p.session.state == S::Match && p.session.view(1).phase == Phase::Playing; }));
    CHECK(p.session.matchInfo.mapId == map && p.session.view(1).teamScore[0] == 0 && p.session.view(1).teamScore[1] == 0);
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
    // The system lists a thread for a moment after it has ended
    auto settle = [] {
        long n = threads();
        for (int same = 0; same < 10; ++same) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if (const long now = threads(); now != n) n = now, same = 0;
        }
        return n;
    };
    std::thread([] {}).join(); // the thread checker starts one of its own with the first thread
    Practice p;
    const long before = settle(), open = sockets();
    for (int i = 0; i < 20; ++i) {
        p.training.start("sunken_courtyard", "Ada");
        if (i % 4) REQUIRE(p.until(3, [&] { return p.plays(); })); // every fourth time it is stopped while it still connects
        if (i % 2) p.training.stop(); // otherwise the next start replaces it
    }
    p.training.stop();
    CHECK(sockets() == open);
    CHECK(settle() == before);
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
    p.session.setMagicks(magickBit(Magick::Haste));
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
TEST(dummies_walk_on_beside_walls_that_were_raised_around_them) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::Sandbox, {}, {{0, 0}}, 1);
    m.setTraining({1, DummyMode::Walk, false});
    Actor &me = m.world.actors[0], &d = m.world.actors[kMaxPlayers];
    for (int round = 0; round < 6; ++round) {
        me.core.pos = d.core.pos + vec2(-1.2f, 0);
        InputCmd in;
        in.aim = me.core.pos + vec2(3, 0);
        m.applyInput(0, in);
        in.buttons = BtnCast;
        in.presses[in.pressCount++] = Element::Shield, in.presses[in.pressCount++] = Element::Earth;
        m.applyInput(0, in); // stone all along one side of both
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
    t.spell = DummySpell::Lightning;
    t.comeBack = 0;
    auto good = encode(t);
    REQUIRE(decode<TrainingMsg>(good.data(), good.size()));
    CHECK(decode<TrainingMsg>(good.data(), good.size())->mode == DummyMode::Barrier);
    CHECK(decode<TrainingMsg>(good.data(), good.size())->spell == DummySpell::Lightning && !decode<TrainingMsg>(good.data(), good.size())->comeBack);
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

// ---------------------------------------------------------------- dummies that fight

namespace {
struct Duel { // a player and dummies on the ground of the tutorial
    Match m{testData(), loadMap("pumpkin_hollow"), Mode::Sandbox, {}, {{0, 0}}, 1};
    Actor& me = m.world.actors[0];
    Actor& d = m.world.actors[kMaxPlayers];
    std::array<float, kMaxActors> shown{}; // how long the elements have been above the head
    int casts = 0, together = 0;           // by dummies; ticks in which more than one was at it
    float shortest = 100;                  // warning
    float hurt = 0;                        // the player, by dummies
    u32 seq = 0;
    Duel(int n, DummyMode mode, DummySpell spell = DummySpell::Mixed) { m.setTraining({n, mode, true, spell}); }
    void tick(InputCmd in = {}) {
        in.seq = ++seq;
        in.viewTick = m.world.tick;
        if (!(in.buttons & BtnMove) && in.aim == vec2(0)) in.aim = me.core.pos;
        m.applyInput(0, in);
        m.tick();
        for (const GameEvent& e : m.world.events) {
            const bool starts = e.type == EventType::Cast && CastKind(e.value) != CastKind::SustainEnd;
            if (starts && e.actor >= kMaxPlayers && e.actor < kMaxActors) ++casts, shortest = std::min(shortest, shown[e.actor]);
            if (e.type == EventType::Damage && e.actor == 0 && e.other >= kMaxPlayers) hurt += float(e.value) / 10;
        }
        int busy = 0;
        for (u8 i = kMaxPlayers; i < kMaxActors; ++i) {
            const Actor& a = m.world.actors[i];
            const bool on = a.used && a.core.alive && (a.core.queue.n > 0 || a.core.cast != CastState::None);
            shown[i] = a.used && a.core.alive && a.core.queue.n > 0 ? shown[i] + kDt : a.core.cast == CastState::Charging ? shown[i] : 0;
            busy += on;
        }
        together += busy > 1;
        m.world.events.clear();
    }
};
} // namespace

TEST(dummies_cast_what_they_are_told_and_show_it_beforehand) {
    for (DummySpell spell : {DummySpell::Beam, DummySpell::Rock, DummySpell::Spray, DummySpell::Lightning, DummySpell::Mixed}) {
        Duel f(1, DummyMode::Cast, spell);
        f.me.core.pos = f.d.core.pos + vec2(-5, 0);
        for (int t = 0; t < 60 * 40; ++t) {
            f.me.health = 100;
            f.tick();
        }
        std::printf("    spell %d: %d casts, shortest warning %.2f s, %.0f damage each\n", int(spell), f.casts, f.shortest, f.hurt / float(f.casts));
        CHECK(f.casts >= 7 && f.casts <= 14);
        CHECK(f.shortest > 0.95f && f.shortest < 2);
        CHECK(f.hurt / float(f.casts) > 5 && f.hurt / float(f.casts) < 45);
    }
}
TEST(dummies_wait_until_the_player_is_in_sight_and_reach) {
    Duel f(1, DummyMode::Cast, DummySpell::Spray);
    f.me.core.pos = f.d.core.pos + vec2(-12, 0);
    for (int t = 0; t < 60 * 8; ++t) f.tick();
    CHECK(f.casts == 0);
    f.me.core.pos = f.d.core.pos + vec2(-5, 0);
    for (int t = 0; t < 60 * 4; ++t) f.tick();
    CHECK(f.casts >= 1);
    Duel g(1, DummyMode::Cast, DummySpell::Rock);
    g.me.core.pos = vec2(20, 0); // behind the graves
    REQUIRE(!pathClear(g.d.core.pos, g.me.core.pos, g.m.arena, {}) || glm::length(g.d.core.pos - g.me.core.pos) > 14);
    for (int t = 0; t < 60 * 6; ++t) g.tick();
    CHECK(g.casts == 0);
}
TEST(dummies_miss_a_player_who_keeps_moving) {
    float hurt[2];
    for (bool moving : {false, true}) {
        Duel f(1, DummyMode::Cast, DummySpell::Rock);
        f.me.core.pos = f.d.core.pos + vec2(-7, 0);
        const vec2 mid = f.me.core.pos;
        for (int t = 0; t < 60 * 60; ++t) {
            f.me.health = 100;
            InputCmd in;
            if (moving) in.buttons = BtnMove, in.aim = mid + vec2(0, t / 90 % 2 ? 5 : -5);
            f.tick(in);
        }
        hurt[moving] = f.hurt / float(f.casts);
    }
    std::printf("    standing %.1f, moving %.1f per rock\n", hurt[0], hurt[1]);
    CHECK(hurt[1] < hurt[0] * 0.35f);
}
TEST(dummies_can_be_hit_with_their_own_beam) {
    Duel f(1, DummyMode::Cast, DummySpell::Beam);
    f.me.core.pos = f.d.core.pos + vec2(-6, 0);
    float own = 0;
    for (int t = 0; t < 60 * 20; ++t) {
        InputCmd in;
        in.aim = f.d.core.pos;
        if (f.d.core.queue.n > 0 && f.shown[kMaxPlayers] > 0.5f && f.m.world.structures.empty()) { // sees it coming
            if (f.me.core.queue.n == 0) in.presses[in.pressCount++] = Element::Shield;
            else in.buttons = BtnCast;
        }
        const float before = f.d.health;
        f.tick(in);
        own += std::max(0.f, before - f.d.health);
    }
    std::printf("    %.0f damage to itself, %.0f to the player\n", own, f.hurt);
    CHECK(own > 30 && f.hurt < own / 2);
}
TEST(dummies_stay_down_if_they_should) {
    Duel f(2, DummyMode::Stand);
    TrainingOptions o{2, DummyMode::Fight, true};
    o.comeBack = false;
    f.m.setTraining(o);
    f.tick();
    f.m.world.damage(kMaxPlayers, 0, 9999);
    for (int t = 0; t < 60 * 10; ++t) f.tick();
    CHECK(!f.d.core.alive && f.d.used && f.m.world.actors[kMaxPlayers + 1].core.alive);
    f.m.world.actors[kMaxPlayers + 1].health = 40;
    f.m.world.actors[kMaxPlayers + 1].sinceHit = 100;
    f.tick();
    CHECK(f.m.world.actors[kMaxPlayers + 1].health <= 40); // in a fight nobody heals by themselves
    f.m.world.meteors.push_back({0, {0, 0}, 5, {}});
    f.m.resetTraining(true);
    CHECK(f.d.core.alive && f.m.world.meteors.empty());
}
TEST(maps_fighters_move_around_and_stay_on_the_ground) {
    for (const std::string& map : allMaps()) {
        Match m(testData(), loadMap(map), Mode::Sandbox, {}, {{0, 0}}, 1);
        m.setTraining({3, DummyMode::Fight, true});
        std::array<float, 3> walked{};
        int casts = 0;
        for (int t = 0; t < 60 * 120; ++t) {
            for (Actor& a : m.world.actors) a.health = 100;
            std::array<vec2, 3> before;
            for (size_t i = 0; i < 3; ++i) before[i] = m.world.actors[kMaxPlayers + i].core.pos;
            m.tick();
            for (size_t i = 0; i < 3; ++i) {
                const PlayerCore& c = m.world.actors[kMaxPlayers + i].core;
                if (c.alive) walked[i] += std::min(1.f, glm::length(c.pos - before[i]));
                CHECK(!m.arena.overGap(c.pos) || glm::length(c.push) > 1 || !c.alive);
            }
            for (const GameEvent& e : m.world.events) casts += e.type == EventType::Cast && CastKind(e.value) != CastKind::SustainEnd;
            m.world.events.clear();
        }
        std::printf("    %s: %.0f %.0f %.0f m, %d casts\n", map.c_str(), walked[0], walked[1], walked[2], casts);
        for (float x : walked) CHECK(x > 60);
        CHECK(casts > 20);
    }
}
// Throws a rock at the nearest dummy every three seconds, aims badly and never dodges
TEST(dummies_a_clumsy_beginner_wins_the_last_fight) {
    int deaths = 0, longest = 0;
    float sum = 0;
    for (u32 seed = 1; seed <= 12; ++seed) {
        Duel f(3, DummyMode::Fight);
        TrainingOptions o{3, DummyMode::Fight, true};
        o.comeBack = false;
        f.m.setTraining(o);
        f.m.world.tick = seed * 1000; // other decisions every time
        f.m.resetTraining(true);
        std::mt19937 rng(seed);
        int t = 0, died = 0;
        vec2 off{0};
        auto left = [&] { return std::count_if(f.m.world.actors.begin() + kMaxPlayers, f.m.world.actors.end(), [](const Actor& a) { return a.used && a.core.alive; }); };
        bool alive = true;
        for (; t < 60 * 240 && left(); ++t) {
            const Actor* aim = nullptr;
            for (u8 i = kMaxPlayers; i < kMaxActors; ++i)
                if (const Actor& a = f.m.world.actors[i]; a.used && a.core.alive && (!aim || glm::length(a.core.pos - f.me.core.pos) < glm::length(aim->core.pos - f.me.core.pos))) aim = &a;
            InputCmd in;
            const int beat = t % 180;
            if (beat == 0) off = dirFromAngle(float(rng() % 628) / 100) * 0.9f;
            in.aim = aim->history[(f.m.world.tick - std::min(f.m.world.tick, 15u)) % aim->history.size()] + off;
            if (beat == 20) in.presses[in.pressCount++] = Element::Earth;
            if (beat >= 60 && beat < 90) in.buttons = BtnCast;
            if (beat > 100) in.buttons = BtnMove;
            f.tick(in);
            if (alive && !f.me.core.alive) ++died;
            alive = f.me.core.alive;
        }
        CHECK(!left());
        deaths += died;
        longest = std::max(longest, t / 60);
        sum += float(t) / 60;
        CHECK(f.together < 30); // they take turns
    }
    std::printf("    %.0f s on average, at most %d s, %.1f deaths per fight\n", sum / 12, longest, float(deaths) / 12);
    CHECK(longest < 150 && deaths <= 18); // and that without ever stepping aside
}

// ---------------------------------------------------------------- the tutorial, played over a real connection

namespace {
struct Pupil : Practice {
    Tutorial tut;
    int input = 0, deaths = 0;
    double sent = 0;
    bool alive = true;
    const ActorState* dummy(const WorldView& v) const {
        const ActorState* best = nullptr;
        for (const ActorState& a : v.actors)
            if (a.status & StDummy && a.status & StAlive && (!best || glm::length(a.pos - session.self.pos) < glm::length(best->pos - session.self.pos))) best = &a;
        return best;
    }
    // One picture: like the game, but the inputs come from "f"
    void play(const std::function<void(InputCmd&, const WorldView&)>& f) {
        frame();
        WorldView v = session.view(1);
        for (const GameEvent& e : session.takeEvents()) {
            tut.onEvent(e, session);
            deaths += e.type == EventType::Death && e.actor == session.slot;
        }
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count(), dt = std::min(0.1, now - last);
        last = now;
        tut.update(training, session, v, float(dt));
        tut.travel(training);
        if (session.state != S::Match) return;
        for (acc += dt; acc >= double(kDt); acc -= double(kDt)) {
            InputCmd in;
            in.aim = session.self.pos + vec2(1, 0);
            f(in, v);
            ElementSet q = session.self.queue;
            for (int i = 0; i < in.pressCount; ++i) {
                const ElementSet before = q;
                pushElement(q, in.presses[i]);
                tut.onElements(before, q);
            }
            session.step(in);
            ++input;
        }
    }
    double last = 0, acc = 0;
    bool untilStep(int step, float seconds, const std::function<void(InputCmd&, const WorldView&)>& f) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (tut.on() && tut.step() < step && std::chrono::steady_clock::now() < end) play(f);
        return tut.step() == step;
    }
};
void press(InputCmd& in, std::initializer_list<Element> e) {
    for (Element x : e) in.presses[in.pressCount++] = x;
}
} // namespace

TEST(net_tutorial_can_be_played_the_basics) {
    using enum Element;
    Pupil p;
    p.tut.start(p.training, "Ada");
    REQUIRE(p.tut.on() && p.training.active() && p.tut.step() == 0);
    int t = 0;
    auto at = [&](const WorldView& v) { const ActorState* d = p.dummy(v); return d ? d->pos : p.session.self.pos + vec2(1, 0); };
    REQUIRE(p.untilStep(1, 20, [&](InputCmd& in, const WorldView&) { // walk
        if (p.tut.marker()) in.aim = *p.tut.marker(), in.buttons = BtnMove;
    }));
    REQUIRE(p.untilStep(2, 20, [&](InputCmd& in, const WorldView& v) { // a rock, then a mix
        in.aim = at(v);
        const int beat = ++t % 120;
        if (beat == 1 && p.tut.task() == 0) press(in, {Earth});
        if (beat == 1 && p.tut.task() == 1) press(in, {Fire, Arcane});
        if (beat > 10 && beat < 50) in.buttons = BtnCast;
    }));
    REQUIRE(p.untilStep(3, 20, [&](InputCmd& in, const WorldView&) {
        const int beat = ++t % 100;
        if (beat == 1) in.buttons = BtnClear, press(in, {p.tut.task() ? Life : Fire});
        if (beat == 10) in.buttons = p.tut.task() ? BtnSelf : BtnArea;
    }));
    REQUIRE(p.untilStep(4, 20, [&](InputCmd& in, const WorldView& v) {
        in.aim = at(v);
        const int beat = ++t % 100;
        if (beat == 1) in.buttons = BtnClear;
        if (beat == 5) press(in, {p.tut.task() ? Fire : Water});
        if (beat == 15) press(in, {Cold});
        if (beat > 25 && beat < 40) in.buttons = BtnCast;
    }));
    REQUIRE(p.untilStep(5, 25, [&](InputCmd& in, const WorldView& v) {
        in.aim = at(v);
        const int beat = ++t % 100;
        if (glm::length(in.aim - p.session.self.pos) > 5) in.buttons = BtnMove;
        if (beat == 1) press(in, {p.tut.task() ? Lightning : Water});
        if (beat > 10 && beat < 60) in.buttons |= BtnCast;
    }));
    CHECK(p.tut.learned() == 0x1F);
}
TEST(net_tutorial_can_be_played_shields_and_friends) {
    using enum Element;
    Pupil p;
    p.tut.start(p.training, "Ada", int(Tutorial::Step::Reflect));
    int t = 0;
    auto at = [&](const WorldView& v) { const ActorState* d = p.dummy(v); return d ? d->pos : p.session.self.pos + vec2(1, 0); };
    REQUIRE(p.untilStep(6, 40, [&](InputCmd& in, const WorldView& v) { // raises a barrier whenever the elements are to be seen
        in.aim = at(v);
        const ActorState* d = p.dummy(v);
        ++t;
        if (p.tut.task() == 0 || (d && d->queue.n > 0)) {
            if (p.session.self.queue.empty() && t % 30 == 0) press(in, {Shield});
            if (t % 30 == 10) in.buttons = BtnCast;
        }
    }));
    REQUIRE(p.untilStep(7, 40, [&](InputCmd& in, const WorldView& v) { // the same with a wall
        in.aim = at(v);
        const ActorState* d = p.dummy(v);
        ++t;
        if (p.tut.task() == 0 || (d && d->queue.n > 0)) {
            if (p.session.self.queue.empty() && t % 30 == 0) press(in, {Shield, Earth});
            if (t % 30 == 10) in.buttons = BtnCast;
        }
    }));
    REQUIRE(p.untilStep(8, 40, [&](InputCmd& in, const WorldView& v) { // mines around the place where the dummy walks
        in.aim = at(v);
        const int beat = ++t % 240;
        if (glm::length(in.aim - p.session.self.pos) > 5) in.buttons = BtnMove;
        if (beat == 1) in.buttons |= BtnClear, press(in, {Shield, Arcane});
        if (beat == 10) in.buttons |= BtnCast;
    }));
    REQUIRE(p.untilStep(9, 30, [&](InputCmd& in, const WorldView& v) { // the other one, then the friend
        const ActorState* d = p.tut.target(v, p.session.self.pos);
        if (!d) return;
        CHECK(p.tut.friendly(d->id) == (p.tut.task() == 1));
        in.aim = d->pos;
        const int beat = ++t % 100;
        if (beat == 1) in.buttons = BtnClear, press(in, {p.tut.task() ? Life : Earth});
        if (p.tut.task() == 1 && glm::length(d->pos - p.session.self.pos) > 3) in.buttons |= BtnMove;
        if (beat > 10 && beat < 50) in.buttons |= BtnCast;
    }));
    CHECK(p.tut.learned() == 0x1E0);
}
TEST(net_tutorial_can_be_played_to_the_end) {
    using enum Element;
    Pupil p;
    p.training.options = {7, DummyMode::Walk, false};
    p.tut.start(p.training, "Ada", int(Tutorial::Step::Magick));
    int t = 0;
    auto at = [&](const WorldView& v) { const ActorState* d = p.dummy(v); return d ? d->pos : p.session.self.pos + vec2(1, 0); };
    REQUIRE(p.untilStep(10, 20, [&](InputCmd& in, const WorldView&) {
        const int beat = ++t % 100;
        if (beat == 1) in.buttons = BtnClear, press(in, {Fire, Fire, Earth});
        if (beat == 10) in.buttons = BtnMagick;
    }));
    REQUIRE(p.untilStep(11, 30, [&](InputCmd& in, const WorldView& v) { // on another map, from the far side of the bridge into the chasm
        in.aim = at(v);
        if (!p.dummy(v)) return;
        const vec2 stand{-9.5f, 1.4f};
        if (p.session.self.cast == CastState::None && glm::length(p.session.self.pos - stand) > 0.8f) return void((in.aim = stand, in.buttons = BtnMove));
        const int beat = ++t % 100;
        if (beat == 1) press(in, {Water});
        if (beat > 10 && beat < 90) in.buttons |= BtnCast;
    }));
    CHECK(p.tut.step() == 11 && !p.tut.finished() && p.training.map == "ruined_chapel");
    REQUIRE(p.untilStep(12, 60, [&](InputCmd& in, const WorldView& v) { // the fight. The first rocks miss on purpose, so that the player falls too
        const ActorState* d = p.dummy(v);
        if (!d) return;
        in.aim = d->pos;
        const int beat = ++t % 75;
        if (beat == 1) press(in, {Earth, Fire, Fire});
        if (beat > 5 && beat < 35) in.buttons = BtnCast;
    }));
    CHECK(p.tut.finished() && p.session.state == S::Match);
    CHECK(p.tut.learned() == 0xE00);
    std::printf("    %.0f s, %d falls\n", double(p.input) / 60, p.deaths);
    for (int i = 0; i < 100; ++i) p.play([](InputCmd&, const WorldView&) {});
    CHECK(!p.dummy(p.session.view(1))); // nobody disturbs the end
    p.tut.leave(p.training);
    CHECK(p.training.options.dummies == 7 && p.training.options.mode == DummyMode::Walk && !p.training.options.cooldowns); // what was chosen for the training
}
TEST(net_tutorial_dying_skipping_and_repeating) {
    Pupil p;
    p.tut.start(p.training, "Ada");
    auto idle = [](InputCmd&, const WorldView&) {};
    auto run = [&](float s) { for (auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(s); std::chrono::steady_clock::now() < end;) p.play(idle); };
    REQUIRE(p.until(5, [&] { return p.plays(); }));
    run(0.3f);
    CHECK(p.tut.hint() == nullptr);
    while (p.tut.step() < int(Tutorial::Step::Reflect)) p.tut.skip();
    run(1);
    CHECK(p.tut.step() == int(Tutorial::Step::Reflect) && p.training.options.mode == DummyMode::Cast && p.training.options.spell == DummySpell::Beam);
    // Somebody who does nothing at all falls, comes back, and is still in the same step. By then there is a hint
    p.until(45, [&] { p.play(idle); return p.deaths > 0 && p.tut.hint(); });
    CHECK(p.deaths > 0 && p.tut.step() == int(Tutorial::Step::Reflect) && p.tut.task() == 0 && p.tut.hint());
    CHECK(p.until(4, [&] { p.play(idle); return p.session.self.alive; }));
    p.tut.repeat();
    run(1);
    CHECK(p.tut.step() == int(Tutorial::Step::Reflect) && !p.tut.hint() && p.session.self.alive);
    while (p.tut.step() < int(Tutorial::Step::Fight)) p.tut.skip();
    run(3);
    CHECK(p.tut.step() == int(Tutorial::Step::Fight) && p.tut.count() == 0); // the ones from the step before do not count
    p.tut.skip();
    CHECK(p.tut.learned() == 0); // skipped is not done
    CHECK(p.tut.finished() && !p.tut.praise() && !p.tut.marker() && p.tut.tasks().empty());
    p.tut.skip();
    CHECK(p.tut.finished());
    // The server is gone: the tutorial too
    p.training.stop();
    p.tut.update(p.training, p.session, {}, 0.01f);
    CHECK(!p.tut.on());
}
TEST(tutorial_every_text_names_real_keys_and_every_place_can_be_reached) {
    Session session;
    Training training{session, WZ_DATA_DIR};
    Tutorial t;
    t.start(training, "Ada");
    REQUIRE(t.on());
    Arena a = loadMap(t.map());
    CHECK(a.dummySpawns.size() >= 3);
    CHECK(t.marker() && !a.blocked(*t.marker(), 1.2f) && a.lineOfSight(a.sandboxSpawns[0].pos, *t.marker()));
    const std::set<std::string> keys = {"move", "cast", "area", "self", "magick", "clear"};
    for (int i = 0; i < Tutorial::kSteps; ++i, t.skip()) {
        CHECK(!t.tasks().empty() && t.title()[0]);
        for (const Tutorial::Task& x : t.tasks())
            for (std::string s : {std::string(x.text), std::string(x.hint)}) {
                CHECK(s.size() > 15 && s.size() < (s == x.text ? 60u : 90u)); // one short sentence
                for (size_t b = 0; (b = s.find('{', b)) != std::string::npos; ++b) {
                    const size_t e = s.find('}', b);
                    REQUIRE(e != std::string::npos);
                    const std::string name = s.substr(b + 1, e - b - 1);
                    CHECK(keys.count(name) || int(elementFromName(name)) < kBasicElementCount);
                }
            }
    }
    CHECK(t.finished());
    // One can be started alone, and the keys to press follow what is in the queue
    using enum Element;
    t.start(training, "Ada", int(Tutorial::Step::Cast));
    CHECK(t.step() == int(Tutorial::Step::Cast) && t.prompt({}) == "{earth}");
    ElementSet q;
    pushElement(q, Earth);
    CHECK(t.prompt(q) == "Hold {cast}");
    pushElement(q, Fire);
    CHECK(t.prompt(q) == "{clear}");
    t.start(training, "Ada", int(Tutorial::Step::Mix));
    q = {};
    pushElement(q, Cold);
    CHECK(t.prompt(q) == "{water}");
    pushElement(q, Water);
    CHECK(t.prompt(q) == "{cast}");
    t.start(training, "Ada", int(Tutorial::Step::Fight));
    CHECK(training.map == "ruined_chapel");
}
