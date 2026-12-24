// Version 4: chasms, ice and the Capture mode.
#include "match.hpp"
#include "protocol.hpp"
#include "test.hpp"
using namespace wz;
using enum Element;

static Obstacle hole(vec2 pos, vec2 half) {
    Obstacle o;
    o.box = {pos, 0, half};
    o.low = o.gap = true;
    return o;
}
// A chasm from x = 5 to x = 15
static Arena canyon() {
    Arena a;
    a.half = {40, 40};
    a.gaps.push_back({{false, {{10, 0}, 0, {5, 40}}}, GapFill::Void});
    a.obstacles.push_back(hole({10, 0}, {5, 40}));
    return a;
}
static void idle(World& w, int ticks) {
    for (int i = 0; i < ticks; ++i) {
        for (u8 k = 0; k < kMaxPlayers; ++k)
            if (w.actors[k].used) {
                InputCmd in;
                in.aim = w.actors[k].core.pos + vec2(5, 0);
                w.applyInput(k, in);
            }
        w.step();
    }
}

TEST(walking_never_falls_into_a_chasm) {
    Arena a = canyon();
    World w(testData(), a);
    u8 id = w.addActor(0, false);
    for (float z = -20; z < 20; z += 3.7f) {
        w.spawn(id, {{0, z}, 0});
        w.actors[id].core.haste = 100;
        for (int i = 0; i < 200; ++i) {
            InputCmd in;
            in.aim = {30, z + 4 * std::sin(float(i) * 0.1f)};
            in.buttons = BtnMove;
            w.applyInput(id, in);
            w.step();
        }
        CHECK(w.actors[id].core.alive && w.actors[id].core.pos.x < 5 - 0.55f);
    }
}
TEST(other_wizards_and_new_walls_cannot_shove_anyone_into_a_chasm) {
    Arena a = canyon();
    World w(testData(), a);
    u8 id = w.addActor(0, false), other = w.addActor(1, false);
    w.spawn(id, {{4.4f, 0}, 0});
    w.spawn(other, {{3, 0}, 0});
    for (int i = 0; i < 200; ++i) {
        InputCmd in;
        in.aim = {30, 0};
        in.buttons = BtnMove;
        w.applyInput(other, in);
        in.buttons = 0;
        w.applyInput(id, in);
        if (i == 60) w.structures.push_back({900, other, StructureKind::SolidWall, {}, {{3.9f, 0}, kPi / 2, {2.4f, 0.4f}}, 500, 5});
        w.step();
    }
    CHECK(w.actors[id].core.alive);
}
TEST(a_strong_push_carries_over_the_edge_and_the_pusher_gets_the_kill) {
    Arena a = canyon();
    const auto& gd = testData();
    for (bool strong : {false, true}) {
        World w(gd, a);
        w.teams = true;
        u8 id = w.addActor(0, false), by = w.addActor(1, false);
        w.spawn(id, {{4.2f, 0}, 0});
        w.spawn(by, {{-10, 0}, 0});
        w.actors[id].protect = 0;
        w.actors[id].ward = 200; // a ward saves nobody from falling
        w.actors[id].wardTime = 100;
        float wanted = strong ? 12.f : gd.wizard.fallPush - 0.3f;
        w.hit(id, by, w.payload(spell({Earth})), 0.1f, {1, 0}, wanted / gd.elements[int(Earth)].knockback);
        w.events.clear();
        idle(w, 60);
        CHECK(w.actors[id].core.alive == !strong);
        if (!strong) continue;
        REQUIRE(w.deaths.size() == 1);
        CHECK(w.deaths[0].victim == id && w.deaths[0].killer == by);
        bool told = false;
        for (const GameEvent& e : w.events) told = told || (e.type == EventType::Death && e.actor == id && e.other == by && (e.flags & DeathFell));
        CHECK(told);
        w.spawn(id, {{0, 0}, 0});
        idle(w, 5);
        CHECK(w.actors[id].core.alive && !w.actors[id].core.fell);
    }
}
TEST(nobody_falls_from_the_same_push_away_from_the_edge) {
    Arena a = canyon();
    const auto& gd = testData();
    float danger = 0;
    for (float x = 4.4f; x > -5; x -= 0.1f) { // how close to the edge the strongest possible push is deadly
        World w(gd, a);
        u8 id = w.addActor(0, false);
        w.spawn(id, {{x, 0}, 0});
        w.actors[id].core.push = {gd.wizard.maxKnockback, 0};
        idle(w, 60);
        if (!w.actors[id].core.alive) danger = 5 - x;
    }
    std::printf("    the strongest push is deadly up to %.1f units from the edge\n", danger);
    CHECK(danger > 1.5f && danger < 4);
}
TEST(spells_and_teleport_cross_a_chasm) {
    Arena a = canyon();
    CHECK(a.lineOfSight({0, 0}, {20, 0}) && a.raycast({0, 0}, {1, 0}, 30) == 30);
    a.gaps[0].zone.box = {{7, 0}, 0, {2, 40}};
    a.obstacles[0] = hole({7, 0}, {2, 40});
    PlayerCore p;
    p.alive = true;
    p.pos = {2, 0};
    InputCmd in;
    in.aim = {30, 0};
    std::vector<CastEvent> casts;
    for (int i = 0; i < 3; ++i) {
        const ElementSet& e = testData().magickElements[int(Magick::Teleport)];
        p.queue = e;
        in.buttons = i == 1 ? u8(BtnMagick) : u8(0);
        stepCore(p, in, {testData(), a, {}, {}}, casts);
    }
    CHECK(p.pos.x > 9.5f && !p.fell);
}
TEST(ice_is_slippery) {
    Arena a;
    a.half = {60, 60};
    auto run = [&](bool ice) { // how far a wizard slides after letting go, and after a push
        a.ice.clear();
        if (ice) a.ice.push_back({true, {{0, 0}, 0, {50, 50}}});
        PlayerCore p;
        p.alive = true;
        std::vector<CastEvent> none;
        InputCmd in;
        in.aim = {50, 0};
        in.buttons = BtnMove;
        for (int i = 0; i < 90; ++i) stepCore(p, in, {testData(), a, {}, {}}, none);
        CHECK(std::abs(glm::length(p.vel) - testData().wizard.moveSpeed) < 0.01f); // no faster than elsewhere
        in.buttons = 0;
        float from = p.pos.x;
        for (int i = 0; i < 90; ++i) stepCore(p, in, {testData(), a, {}, {}}, none);
        float slid = p.pos.x - from;
        p.push = {10, 0};
        from = p.pos.x;
        for (int i = 0; i < 200; ++i) stepCore(p, in, {testData(), a, {}, {}}, none);
        return vec2(slid, p.pos.x - from);
    };
    vec2 land = run(false), ice = run(true);
    std::printf("    sliding on: %.2f on land, %.2f on ice. Pushed: %.2f and %.2f\n", land.x, ice.x, land.y, ice.y);
    CHECK(ice.x > 3 * land.x && ice.x < 2.5f && ice.y > 1.4f * land.y);
}

// ---------------------------------------------------------------- Capture

static Arena field(int points = 3) {
    Arena a;
    a.half = {40, 30};
    if (points == 3) a.points = {{-20, 0}, {0, 0}, {20, 0}};
    else a.points = {{0, 0}};
    for (int i = 0; i < 4; ++i) a.teamSpawns[0].push_back({{-35, float(i) * 3}, 0}), a.teamSpawns[1].push_back({{35, float(i) * 3}, kPi});
    a.sandboxSpawns = a.dummySpawns = a.ffaSpawns = a.teamSpawns[0];
    return a;
}
static void run(Match& m, float seconds) {
    for (int i = 0; i < int(seconds * kTickRate + 0.5f) && !m.finished(); ++i) m.tick();
}
static void put(Match& m, u8 id, vec2 at) {
    m.world.actors[id].core.pos = at;
    m.world.actors[id].protect = 0;
}
struct Game : Match {
    Game(int points = 3, MatchLimits lim = {}) : Match(testData(), field(points), Mode::Capture, lim, {{0, 0}, {1, 1}, {2, 0}, {3, 1}}, 1) {
        run(*this, gd.countdown + 0.1f);
        REQUIRE(phase == Phase::Playing);
    }
};
TEST(points_are_taken_faster_together_and_give_score) {
    const auto& c = testData().capture;
    for (int n : {1, 2}) {
        Game m;
        for (int i = 0; i < n; ++i) put(m, u8(i * 2), {0, float(i)});
        float t = n > 1 ? c.timeTogether : c.time;
        run(m, t - 0.2f);
        CHECK(m.points[1].owner == kNoActor && m.teamScore[0] == 0);
        run(m, 0.4f);
        CHECK(m.points[1].owner == 0 && m.points[0].owner == kNoActor);
        put(m, 0, {-30, 20}), put(m, 2, {-30, 25});
        run(m, 10);
        CHECK(m.points[1].owner == 0 && m.teamScore[0] == 10 && m.teamScore[1] == 0); // stays ours without anybody there
        int taken = 0;
        for (const GameEvent& e : m.world.events) taken += e.type == EventType::PointTaken && e.value == 1 && e.flags == 0;
        CHECK(taken == 1);
    }
}
TEST(an_enemy_point_becomes_neutral_first) {
    const auto& c = testData().capture;
    Game m;
    put(m, 0, {0, 0});
    run(m, c.time + 0.1f);
    REQUIRE(m.points[1].owner == 0);
    put(m, 0, {-30, 20});
    put(m, 1, {0, 0});
    run(m, c.time / c.neutralizeScale - 0.2f);
    CHECK(m.points[1].owner == 0);
    run(m, 0.4f);
    CHECK(m.points[1].owner == kNoActor);
    int before = m.teamScore[0];
    run(m, c.time - 0.4f);
    CHECK(m.points[1].owner == kNoActor && m.teamScore[0] == before);
    run(m, 0.6f);
    CHECK(m.points[1].owner == 1);
}
TEST(contested_points_stand_still_and_empty_ones_fall_back) {
    const auto& c = testData().capture;
    Game m;
    put(m, 0, {0, 0});
    run(m, c.time / 2);
    float half = m.points[1].hold;
    CHECK(half < -0.4f && half > -0.6f);
    put(m, 1, {1, 0});
    run(m, 5);
    CHECK(m.points[1].contested && std::abs(m.points[1].hold - half) < 0.02f);
    put(m, 0, {-30, 20}), put(m, 1, {30, 20});
    run(m, c.decayTime * 0.25f);
    CHECK(!m.points[1].contested && m.points[1].hold > half + 0.2f && m.points[1].hold < 0);
    run(m, c.decayTime);
    CHECK(m.points[1].hold == 0);
}
TEST(dead_frozen_and_protected_wizards_hold_nothing) {
    Game m;
    auto after = [&] { m.points[1] = {}; m.tick(); return m.points[1].hold; };
    put(m, 0, {0, 0});
    CHECK(after() < 0);
    m.world.actors[0].protect = 1;
    CHECK(after() == 0);
    m.world.actors[0].protect = 0;
    m.world.actors[0].core.freeze = 1;
    CHECK(after() == 0);
    m.world.actors[0].core.freeze = 0;
    CHECK(after() < 0);
    m.world.damage(0, 1, 9999);
    CHECK(after() == 0);
    CHECK(m.teamScore[0] == 0 && m.teamScore[1] == 0 && m.stats[1].kills == 1); // kills count for the table only
}
TEST(capture_ends_by_score_or_time) {
    Game m(3, {0, 0, 0, 20});
    for (u8 i = 0; i < 3; ++i) m.points[i] = {1, 1, false};
    run(m, 6.5f);
    CHECK(m.phase == Phase::Playing && m.teamScore[1] >= 18);
    run(m, 1);
    CHECK(m.phase == Phase::MatchEnd && m.winner == 1);
    Game t(3, {0, 5, 0, 0});
    t.points[0] = {0, -1, false};
    run(t, 5.2f);
    CHECK(t.phase == Phase::MatchEnd && t.winner == 0);
    Game draw(3, {0, 2, 0, 0});
    run(draw, 2.2f);
    CHECK(draw.phase == Phase::MatchEnd && draw.winner == kNoActor);
    CHECK(Game(1).scoreToWin == testData().capture.scoreToWinOnePoint && Game(3).scoreToWin == testData().capture.scoreToWin);
}
TEST(no_mines_on_the_points_in_capture) {
    Arena a = field();
    ElementSet s = spell({Shield, Arcane});
    auto onPoint = [&](bool capture) {
        int n = 0;
        for (const Obb& b : planStructure(s, {-3, 0}, 0, true, testData(), a, capture).boxes) n += glm::length(b.pos) < testData().capture.radius;
        return n;
    };
    CHECK(onPoint(false) > 0 && onPoint(true) == 0);
    CHECK(planStructure(spell({Shield}), {-3, 0}, 0, false, testData(), a, true).boxes.size() == planStructure(spell({Shield}), {-3, 0}, 0, false, testData(), a).boxes.size()); // walls may stand there
}
TEST(points_and_votes_survive_the_wire) {
    Game m;
    m.points[0] = {0, -1, false};
    m.points[1] = {kNoActor, 0.4f, true};
    m.points[2] = {1, 0.75f, false};
    auto d = encode(makeSnapshot(m, 3));
    auto s = decode<SnapshotMsg>(d.data(), d.size());
    REQUIRE(s && s->points.size() == 3);
    CHECK(s->points[0].owner == 0 && s->points[1].owner == kNoActor && s->points[1].contested && std::abs(s->points[2].hold - 0.75f) < 0.001f);
    d[d.size() - 1] = 9; // "contested" is yes or no
    CHECK(!decode<SnapshotMsg>(d.data(), d.size()));
    RosterMsg r;
    r.mode = Mode::Capture;
    r.modeVote = 1;
    r.candidates = {{"a", "A", 1, 4, MapSize::Duel}, {"b", "B", 6, 8, MapSize::Large}};
    r.players.resize(2);
    r.players[1].mapVote = 1;
    r.players[1].modeVote = u8(Mode::Capture);
    d = encode(r);
    auto q = decode<RosterMsg>(d.data(), d.size());
    REQUIRE(q && q->candidates.size() == 2 && q->players.size() == 2);
    CHECK(q->candidates[1].title == "B" && q->candidates[1].most == 8 && q->players[1].mapVote == 1 && q->players[0].mapVote == kNoVote && q->mode == Mode::Capture);
}
