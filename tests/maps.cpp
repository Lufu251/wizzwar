// Rules that every map in data/maps has to follow, so that a new map can be judged before anybody plays it.
#include "bot.hpp"
#include "core.hpp"
#include "dressing.hpp"
#include "ground.hpp"
#include "match.hpp"
#include "nav.hpp"
#include "test.hpp"
#include <filesystem>
using namespace wz;

// WZ_MAP=name checks a single map, to try out a new one quickly
static std::vector<std::string> allMaps() {
    std::vector<std::string> v;
    if (const char* one = std::getenv("WZ_MAP")) return {one};
    for (const auto& f : std::filesystem::directory_iterator(std::string(WZ_DATA_DIR) + "/maps"))
        if (f.path().extension() == ".json") v.push_back(f.path().stem().string());
    std::sort(v.begin(), v.end());
    return v;
}

// Rules for two sides do not fit the maps of The Long Night: all wizards start together, and the dead come from the graves.
// They have rules of their own at the end of this file.
static std::vector<std::string> mapsForTwoSides() {
    std::vector<std::string> v = allMaps();
    std::erase_if(v, [](const std::string& id) { return isNight(loadMap(id).defaultMode); });
    return v;
}
static std::vector<std::string> mapsForTheNight() {
    std::vector<std::string> v = allMaps();
    std::erase_if(v, [](const std::string& id) { return !isNight(loadMap(id).defaultMode); });
    return v;
}

using Walk = NavGrid; // the same grid that the bots walk on

// Like flood, but only answers what can be reached: much faster
static std::vector<char> reach(const Walk& g, int from, vec2 closed, float r) {
    std::vector<char> seen(g.open.size());
    std::vector<int> todo{from};
    while (!todo.empty()) {
        int c = todo.back();
        todo.pop_back();
        if (seen[size_t(c)] || !g.open[size_t(c)] || glm::length(g.at(c) - closed) < r) continue;
        seen[size_t(c)] = 1;
        int x = c % g.w, y = c / g.w;
        if (x > 0) todo.push_back(c - 1);
        if (x + 1 < g.w) todo.push_back(c + 1);
        if (y > 0) todo.push_back(c - g.w);
        if (y + 1 < g.h) todo.push_back(c + g.w);
    }
    return seen;
}

// What makes a map feel the way it does, in numbers
struct Character { float cross, open, density, cover, sight, gaps, area; };
static Character measure(const Arena& a) {
    Character c{};
    Walk g(a);
    std::vector<int> west;
    for (int y = 0; y < g.h; ++y) // the first free column
        for (int x = 0; x < 4; ++x)
            if (g.open[size_t(y * g.w + x)]) { west.push_back(y * g.w + x); break; }
    if (a.round) west = {g.cell({-a.radius + 1, 0})};
    auto d = g.flood(west);
    float best = 1e9f;
    for (int i = 0; i < g.w * g.h; ++i)
        if (d[size_t(i)] >= 0 && g.at(i).x > a.half.x - 1.3f) best = std::min(best, d[size_t(i)]);
    c.cross = best / testData().wizard.moveSpeed; // seconds from side to side
    int inside = 0, tall = 0, gap = 0, seen = 0;
    double sight = 0;
    for (int i = 0; i < g.w * g.h; i += 2) {
        vec2 p = g.at(i);
        float r = a.round ? a.radius - glm::length(p) : std::min(a.half.x - std::abs(p.x), a.half.y - std::abs(p.y));
        if (r < 0) continue;
        ++inside;
        tall += a.hitsTall(p, 0.01f);
        gap += a.overGap(p);
        for (const Obstacle& o : a.obstacles) r = std::min(r, o.isCircle ? glm::length(p - o.box.pos) - o.radius : distanceTo(o.box, p));
        c.open = std::max(c.open, r); // radius of the largest circle without any obstacle
        if (i % 10 == 0 && g.open[size_t(i)])
            for (int k = 0; k < 24; ++k) sight += double(a.raycast(p, dirFromAngle(2 * kPi * float(k) / 24), 100)), ++seen;
    }
    float area = a.round ? kPi * a.radius * a.radius : 4 * a.half.x * a.half.y;
    c.density = 100 * float(std::count_if(a.obstacles.begin(), a.obstacles.end(), [](const Obstacle& o) { return !o.gap; })) / area; // per 100 square units
    c.cover = float(tall) / float(inside);
    c.gaps = float(gap) / float(inside);
    c.sight = float(sight / std::max(seen, 1));
    c.area = area;
    return c;
}
struct Plan { const char* id; float crossMin, crossMax, open, density; }; // seconds, at least, at most
static constexpr Plan kPlans[] = {
    {"sunken_courtyard", 7.5f, 9.5f, 7.5f, 0.9f},   {"pumpkin_hollow", 6, 8, 7.5f, 1.0f},
    {"moonwell", 5, 7, 7.5f, 0.35f},                {"ruined_chapel", 7, 9.5f, 4, 2.0f}, // the gravestones count as obstacles
    {"sunken_ruins", 8.2f, 10.5f, 4.5f, 0.9f},      {"overgrown_monastery", 8.2f, 11, 4.5f, 1.3f},
    {"shattered_span", 9, 12, 6, 0.9f},             {"frostmere", 7.5f, 10, 13, 0.6f},
    {"crystal_cavern", 13, 17, 7.5f, 0.6f},         {"forgotten_citadel", 13, 17, 7.5f, 0.6f},
    {"ember_rift", 13, 17, 7.5f, 0.6f},             {"harvest_vale", 12.5f, 16, 12, 0.5f},
};
TEST(maps_keep_the_character_they_were_planned_with) {
    for (const std::string& id : allMaps()) {
        Character c = measure(loadMap(id));
        std::printf("    %-20s %4.1f s across, open circle %4.1f, %.2f obstacles per 100, %4.1f %% cover, %4.1f %% gaps, sight %4.1f\n", id.c_str(), c.cross, c.open, c.density, c.cover * 100, c.gaps * 100, c.sight);
        for (const Plan& p : kPlans)
            if (id == p.id) CHECK(c.cross > p.crossMin && c.cross < p.crossMax && c.open >= p.open && c.density <= p.density);
    }
}
TEST(all_maps_differ_clearly_from_each_other) { // those one can choose between: maps of the night are never on offer with the others
    std::vector<std::pair<std::string, Character>> all;
    std::vector<bool> night;
    for (const std::string& id : allMaps()) all.push_back({id, measure(loadMap(id))}), night.push_back(isNight(loadMap(id).defaultMode));
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            if (night[i] != night[j]) continue;
            const Character &a = all[i].second, &b = all[j].second;
            int ways = 0;
            auto differs = [&](float x, float y, float least) { ways += std::abs(x - y) > std::max(0.25f * std::max(x, y), least); };
            differs(a.open, b.open, 1);
            differs(a.density, b.density, 0.1f);
            differs(a.cover, b.cover, 0.02f);
            differs(a.sight, b.sight, 2);
            differs(a.gaps, b.gaps, 0.03f);
            differs(a.area, b.area, 0);
            if (ways < 2) std::printf("    %s and %s are too much alike\n", all[i].first.c_str(), all[j].first.c_str());
            CHECK(ways >= 2);
        }
}
TEST(maps_have_no_unreachable_places_or_dead_ends) {
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        Walk g(a);
        int start = g.cell(a.teamSpawns[0][0].pos), total = 0, lost = 0;
        auto all = g.flood({start});
        for (size_t i = 0; i < all.size(); ++i) total += g.open[i], lost += g.open[i] && all[i] < 0;
        CHECK(lost * 200 < total);
        // Close every spot of the map in turn. If a large piece gets cut off, that piece has only one exit.
        int from = g.cell(a.teamSpawns[0][0].pos), other = g.cell(a.teamSpawns[1][0].pos);
        for (float y = -a.half.y + 1; y < a.half.y; y += 1.5f)
            for (float x = -a.half.x + 1; x < a.half.x; x += 1.5f) {
                vec2 plug{x, y};
                bool nearFrom = glm::length(g.at(from) - plug) < 2.5f;
                auto d = reach(g, nearFrom ? other : from, plug, 1.9f);
                int cut = 0;
                for (size_t i = 0; i < d.size(); ++i) cut += all[i] >= 0 && !d[i] && glm::length(g.at(int(i)) - plug) >= 1.9f;
                float area = float(cut) * Walk::kCell * Walk::kCell;
                if (area > 5) std::printf("    %s: closing %.1f %.1f cuts off %.0f square units\n", id.c_str(), x, y, area);
                CHECK(area <= 5);
            }
    }
}
TEST(maps_have_no_spot_that_is_safe_from_all_sides) {
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        Walk g(a);
        double sum = 0;
        int n = 0;
        float longest = 0;
        for (int i = 0; i < g.w * g.h; i += 3) {
            if (!g.open[size_t(i)]) continue;
            vec2 p = g.at(i);
            // Directions from which a spell could come from at least 6 units away
            int dirs = 0;
            for (int k = 0; k < 48; ++k) {
                float d = a.raycast(p, dirFromAngle(2 * kPi * float(k) / 48), 90);
                dirs += d > 6;
                sum += double(d);
                ++n;
                longest = std::max(longest, d);
            }
            if (dirs < 10) std::printf("    %s: %.1f %.1f is open to only %d of 48 directions\n", id.c_str(), p.x, p.y, dirs);
            CHECK(dirs >= 10);
        }
        std::printf("    %s: average sight %.1f, longest %.1f\n", id.c_str(), sum / n, longest);
    }
}
TEST(maps_have_spawns_that_are_protected_and_apart) {
    for (const std::string& id : mapsForTwoSides()) {
        Arena a = loadMap(id);
        const bool small = a.size == MapSize::Duel; // too small to hide everyone
        for (const Spawn& s : a.teamSpawns[0])
            for (const Spawn& t : a.teamSpawns[1]) {
                bool seen = !small && a.lineOfSight(s.pos, t.pos);
                if (seen) std::printf("    %s: spawn %.1f %.1f sees enemy spawn %.1f %.1f\n", id.c_str(), s.pos.x, s.pos.y, t.pos.x, t.pos.y);
                CHECK(!seen && glm::length(s.pos - t.pos) > (small ? 25 : 45));
            }
        for (size_t i = 0; i < a.ffaSpawns.size(); ++i)
            for (size_t j = 0; j < i; ++j) {
                float d = glm::length(a.ffaSpawns[i].pos - a.ffaSpawns[j].pos);
                bool ok = small ? d > 8 : d > 15 && (d > 17 + 2 || !a.lineOfSight(a.ffaSpawns[i].pos, a.ffaSpawns[j].pos)); // beyond the reach of a beam, or behind cover
                if (!ok) std::printf("    %s: starting places %.1f %.1f and %.1f %.1f are %.1f apart\n", id.c_str(), a.ffaSpawns[i].pos.x, a.ffaSpawns[i].pos.y, a.ffaSpawns[j].pos.x, a.ffaSpawns[j].pos.y, d);
                CHECK(ok);
            }
    }
}
TEST(maps_are_the_same_for_both_teams) {
    for (const std::string& id : mapsForTwoSides()) {
        Arena a = loadMap(id);
        for (const Obstacle& o : a.obstacles) { // everything has its counterpart on the other side
            vec2 p = -o.box.pos;
            CHECK(std::any_of(a.obstacles.begin(), a.obstacles.end(), [&](const Obstacle& q) { return glm::length(q.box.pos - p) < 0.01f && glm::length(q.box.half - o.box.half) < 0.01f && q.low == o.low && q.gap == o.gap; }));
        }
        CHECK(a.obstacles.size() > (id == "moonwell" || id == "frostmere" ? 2 : 10)); // these two are open on purpose
        for (const Spawn& s : a.teamSpawns[0]) CHECK(std::any_of(a.teamSpawns[1].begin(), a.teamSpawns[1].end(), [&](const Spawn& t) { return glm::length(t.pos + s.pos) < 0.01f; }));
        for (vec2 p : a.points) CHECK(std::any_of(a.points.begin(), a.points.end(), [&](vec2 q) { return glm::length(p + q) < 0.01f; }));
    }
}
TEST(maps_have_points_that_can_be_fought_over) {
    for (const std::string& id : mapsForTwoSides()) {
        Arena a = loadMap(id);
        CHECK(a.points.size() == (a.size == MapSize::Duel ? 1u : 3u));
        float r = testData().capture.radius;
        for (size_t i = 0; i < a.points.size(); ++i) {
            int free = 0, all = 0, ways = 0, rim = 0;
            for (float y = -r; y <= r; y += 0.5f)
                for (float x = -r; x <= r; x += 0.5f)
                    if (x * x + y * y < r * r) ++all, free += !a.blocked(a.points[i] + vec2(x, y), 0.3f);
            bool before = false; // open stretches of the rim, wide enough for a wizard
            for (int k = 0; k <= 72; ++k) {
                bool open = !a.blocked(a.points[i] + dirFromAngle(2 * kPi * float(k) / 72) * (r + 0.8f), 0.6f);
                ways += k > 0 && open && !before;
                rim += open;
                before = open;
            }
            if (rim > 36) ways = std::max(ways, 2); // open on most sides
            if (free < 0.75f * float(all) || ways < 2) std::printf("    %s: point %zu has %d of %d places free and %d ways in\n", id.c_str(), i, free, all, ways);
            CHECK(free >= 0.75f * float(all));
            for (size_t j = 0; j < i; ++j) CHECK(glm::length(a.points[i] - a.points[j]) > 3 * r);
        }
    }
}
TEST(maps_let_the_circle_end_on_free_ground) {
    for (const std::string& id : mapsForTwoSides()) {
        Arena a = loadMap(id);
        for (int round = 1; round <= 5; ++round) {
            CHECK(!a.blocked(a.safeCenter(0, round), 1.5f));
            CHECK(glm::length(a.safeCenter(a.safeRadius, round)) < 1e-4f);
        }
        for (const auto& s : a.ffaSpawns) CHECK(glm::length(s.pos) < a.safeRadius);
        Match m(testData(), a, Mode::LastWizardStanding, {0, 0, 1}, {{0, 0}, {1, 1}}, 1);
        while (m.phase != Phase::Playing) m.tick();
        m.roundTime = testData().lws.shrinkStart + testData().lws.shrinkDuration * 0.97f;
        m.world.actors[0].core.pos = a.safeCenter(a.safeRadius * 0.03f, 1);
        m.world.actors[1].core.pos = a.ffaSpawns[0].pos;
        m.world.actors[0].protect = m.world.actors[1].protect = 0;
        m.tick();
        CHECK(m.world.actors[0].health == testData().wizard.health && m.world.actors[1].health < testData().wizard.health);
    }
}
TEST(maps_show_where_they_end) {
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        int open = 0;
        for (int i = 0; i < 360; ++i) { // just outside, all around, there must be something to see
            vec2 d = dirFromAngle(float(i) * kPi / 180);
            vec2 p = a.round ? d * (a.radius + 0.5f) : d * std::min((a.half.x + 0.5f) / std::max(std::abs(d.x), 1e-4f), (a.half.y + 0.5f) / std::max(std::abs(d.y), 1e-4f));
            open += std::none_of(a.blocks.begin(), a.blocks.end(), [&](const Block& b) { return !b.solid && b.height >= 0.5f && distanceTo(b.box, p) <= 0.01f; });
        }
        if (open) std::printf("    %s: %d of 360 directions have no visible edge\n", id.c_str(), open);
        CHECK(open == 0);
    }
}
TEST(maps_work_in_all_modes) {
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        const std::vector<Mode> modes = isNight(a.defaultMode) ? std::vector{Mode::LongNight, Mode::Sandbox} : std::vector{Mode::TeamDeathmatch, Mode::LastWizardStanding, Mode::Capture, Mode::Sandbox};
        for (Mode mode : modes) {
            Match m(testData(), a, mode, {}, {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {4, 0}, {5, 1}, {6, 0}, {7, 1}}, 5);
            for (int i = 0; i < 300; ++i) m.tick();
            for (int i = 0; i < 8; ++i) CHECK(m.world.actors[size_t(i)].core.alive);
        }
    }
}
TEST(shallow_water_makes_wet_and_puts_out_fires) {
    Arena a;
    a.half = {20, 20};
    a.water.push_back({false, {{5, 0}, 0, {2, 2}}});
    World w(testData(), a);
    u8 in = w.addActor(0, false), out = w.addActor(1, false);
    w.spawn(in, {{5, 1}, 0});
    w.spawn(out, {{0, 0}, 0});
    w.actors[in].burn = w.actors[out].burn = 3;
    w.step();
    CHECK(w.actors[in].wet > 5 && w.actors[in].burn == 0);
    CHECK(w.actors[out].wet == 0 && w.actors[out].burn > 0);
}
TEST(map_checksum_notices_changes_but_not_line_endings) {
    CHECK(mapChecksum("{\n1}") == mapChecksum("{\r\n1}"));
    CHECK(mapChecksum("{1}") != mapChecksum("{2}"));
}
TEST(maps_have_ways_between_all_spawns_and_points) {
    for (const std::string& id : allMaps()) {
        const Arena a = loadMap(id);
        const Walk g(a);
        std::vector<vec2> places = a.points;
        for (vec2& p : places)
            if (a.blocked(p, 0.6f)) p = g.at(g.openCell(p)); // something stands on it: right next to that
        for (const auto& team : a.teamSpawns)
            for (const Spawn& s : team) places.push_back(s.pos);
        for (const Spawn& s : a.ffaSpawns) places.push_back(s.pos);
        for (vec2 grave : a.graves) places.push_back(grave);
        if (!a.graves.empty()) places.push_back(a.altar);
        for (vec2 from : places)
            for (vec2 to : places) {
                if (glm::length(from - to) < 1) continue;
                const std::vector<vec2> way = g.path(from, to);
                REQUIRE(!way.empty());
                CHECK(glm::length(way.back() - to) < 1);
                vec2 at = from;
                for (vec2 corner : way) {
                    const int steps = int(glm::length(corner - at) / 0.1f) + 1;
                    for (int i = 0; i <= steps; ++i) {
                        const vec2 p = glm::mix(at, corner, float(i) / float(steps));
                        CHECK(!a.blocked(p, 0.3f));
                        CHECK(!a.overGap(p));
                    }
                    at = corner;
                }
            }
    }
}
TEST(ways_go_around_walls_and_dangers) {
    const Arena a = loadMap("frostmere");
    const Walk g(a);
    const vec2 from{-6, 0}, to{6, 0};
    REQUIRE(g.straight(from, to));
    const Obb wall{{0, 0}, 0, {0.4f, 2}};
    const NavGrid::Avoid fire{{0, 0}, 2, 20};
    for (bool isWall : {true, false}) {
        const std::vector<vec2> way = isWall ? g.path(from, to, {}, {&wall, 1}) : g.path(from, to, {&fire, 1});
        REQUIRE(way.size() >= 2);
        vec2 at = from;
        for (vec2 corner : way) {
            for (int i = 0; i <= 100; ++i) CHECK(glm::length(glm::mix(at, corner, float(i) / 100)) > (isWall ? 0.4f : 1.5f));
            at = corner;
        }
    }
}
TEST(maps_can_be_walked_without_getting_stuck) {
    const GameData& gd = testData();
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        Walk g(a);
        std::mt19937 r(7);
        std::uniform_real_distribution<float> u(-1, 1);
        int n = 0, stuck = 0;
        for (int k = 0; k < 4000 && n < 500; ++k) {
            vec2 from = vec2(u(r), u(r)) * a.half, to = vec2(u(r), u(r)) * a.half;
            float d = glm::length(from - to);
            if (a.blocked(from, 0.62f) || a.blocked(to, 0.62f) || d < 4 || d > 20) continue;
            float way = g.flood({g.cell(from)})[size_t(g.cell(to))]; // the grid only knows eight directions, so it overestimates by up to 8 %
            if (way < 0 || way > d * 1.08f + 0.8f) continue;         // the player has to walk around something large: their decision
            PlayerCore p;
            p.alive = true;
            p.pos = from;
            bool there = false;
            std::vector<CastEvent> none;
            for (int i = 0; i < 360 && !there; ++i) {
                InputCmd in;
                in.seq = u32(i);
                in.aim = to;
                in.buttons = BtnMove;
                stepCore(p, in, {gd, a, {}, {}}, none);
                there = glm::length(p.pos - to) < 1;
                CHECK(!a.blocked(p.pos, 0.55f)); // never inside anything
            }
            ++n;
            if (!there) ++stuck, std::printf("    %s: %.1f %.1f to %.1f %.1f stops at %.1f %.1f\n", id.c_str(), from.x, from.y, to.x, to.y, p.pos.x, p.pos.y);
        }
        std::printf("    %s: %d of %d walks got stuck\n", id.c_str(), stuck, n);
        CHECK(stuck * 15 < n); // what is left walks straight at the middle of a wall
    }
}
TEST(maps_walls_never_stand_in_the_wrong_place) {
    using enum Element;
    const GameData& gd = testData();
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        std::mt19937 r(5);
        std::uniform_real_distribution<float> u(-1, 1);
        int casts = 0, cut = 0, none = 0, wrong = 0, held = 0;
        for (int k = 0; k < 20000 && casts < 1200; ++k) {
            vec2 at = vec2(u(r), u(r)) * a.half;
            if (a.blocked(at, gd.wizard.radius)) continue;
            const bool ring = casts % 2, solid = !ring && casts % 4 < 2; // only barriers stand all around
            StructurePlan plan = planStructure(solid ? spell({Shield, Earth}) : spell({Shield}), at, u(r) * kPi, ring, gd, a);
            ++casts;
            none += plan.boxes.empty();
            CHECK(plan.boxes.size() <= 16); // the client numbers the pieces of a cast
            float length = 0;
            for (const Obb& b : plan.boxes) {
                length += b.half.x * 2;
                for (float t = -1; t <= 1; t += 0.1f) {
                    vec2 p = b.pos + dirFromAngle(b.angle) * b.half.x * t * 0.999f, q = p;
                    a.clampInside(q, 0);
                    wrong += glm::length(p - q) > 0.06f || a.overGap(p) || (solid ? a.blocked(p, 0) : a.hitsTall(p, 0)) || !a.lineOfSight(at, p);
                }
            }
            cut += length < (ring ? 15.f : 6.f);
            if (solid) { // whoever cast it is not caught in the stone
                PlayerCore p;
                p.alive = true;
                p.pos = at;
                std::vector<CastEvent> none_;
                for (int i = 0; i < 10; ++i) stepCore(p, InputCmd{.aim = at}, {gd, a, plan.boxes, {}}, none_);
                held += glm::length(p.pos - at) > 0.35f;
            }
        }
        std::printf("    %s: %d casts, %d shortened, %d without any room, %d shoved their caster, %d places wrong\n", id.c_str(), casts, cut, none, held, wrong);
        CHECK(casts >= 600);
        CHECK(wrong <= 3); // walls are fitted in steps of 5 cm: one may graze a corner
        CHECK(held == 0);
        CHECK(none * 50 < casts);
    }
}
TEST(maps_have_no_gaps_that_only_look_passable) {
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        auto dist = [](const Obstacle& o, vec2 p) { return o.isCircle ? glm::length(p - o.box.pos) - o.radius : distanceTo(o.box, p); };
        auto nearest = [](const Obstacle& o, vec2 p) {
            if (o.isCircle) return o.box.pos + glm::normalize(p - o.box.pos + vec2(1e-6f, 0)) * o.radius;
            vec2 l = toLocal(o.box, p);
            return o.box.pos + dirToWorld(o.box, glm::clamp(l, -o.box.half, o.box.half));
        };
        for (size_t i = 0; i < a.obstacles.size(); ++i) {
            const Obstacle& o = a.obstacles[i];
            std::vector<vec2> rim;
            for (int k = 0; k < 200; ++k) {
                if (o.isCircle) { rim.push_back(o.box.pos + dirFromAngle(2 * kPi * float(k) / 200) * o.radius); continue; }
                float t = float(k % 50) / 49 * 2 - 1, side = k / 50 % 2 ? 1.f : -1.f;
                rim.push_back(o.box.pos + dirToWorld(o.box, (k < 100 ? vec2(t, side) : vec2(side, t)) * o.box.half));
            }
            auto report = [&](float gap, vec2 at) {
                bool bad = gap > 0.05f && gap < 1.6f;
                if (bad) std::printf("    %s: gap of %.2f at %.1f %.1f\n", id.c_str(), gap, at.x, at.y);
                CHECK(!bad);
            };
            for (size_t j = 0; j < a.obstacles.size(); ++j) {
                if (i == j) continue;
                float best = 99;
                vec2 at{0};
                for (vec2 p : rim)
                    if (float d = dist(a.obstacles[j], p); d < best) best = d, at = p;
                if (best < 1.6f && a.blocked(at + (nearest(a.obstacles[j], at) - at) * 0.5f, 0.02f)) continue; // filled by a third one
                report(best, at);
            }
            float best = 99;
            for (vec2 p : rim) best = std::min({best, a.half.x - std::abs(p.x), a.half.y - std::abs(p.y)});
            report(best, o.box.pos);
        }
    }
}
TEST(maps_have_art_that_stays_inside_the_collision) {
    auto looks = nlohmann::json::parse(readTextFile(std::string(WZ_DATA_DIR) + "/effects/arenas.json"), nullptr, true, true);
    std::vector<std::vector<Vertex>> shapes(size_t(Shape::Count));
    for (size_t k = 0; k < shapes.size(); ++k) {
        std::vector<uint32_t> idx;
        if (Shape(k) != Shape::Rock && Shape(k) != Shape::Blob) makeShape(Shape(k), shapes[k], idx);
        else
            for (int i = 0; i < 24; ++i)
                for (float y : {-0.7f, 0.f, 0.7f}) shapes[k].push_back({glm::vec3(std::cos(float(i) * 0.262f), y, std::sin(float(i) * 0.262f)) * glm::vec3(std::sqrt(1 - y * y), 1, std::sqrt(1 - y * y)), {}, {}});
    }
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        REQUIRE(looks.contains(id));
        for (const Block& b : a.blocks) CHECK(looks[id]["styles"].contains(b.solid ? b.kind : "border")); // nothing left without a look
        looks[id].erase("surround"); // behind the edge
        Dressing d = dress(a, looks[id], [](const std::string&) { return Bounds{{-1, 0, -1}, {1, 2, 1}}; }, Ground(a, looks[id]));
        float worst = 0;
        size_t solid = 0;
        for (const Piece& p : d.pieces) {
            for (const Vertex& v : p.model.empty() ? shapes[size_t(p.shape)] : shapes[0]) {
                glm::vec3 w(p.m * glm::vec4(p.model.empty() ? v.pos : v.pos * glm::vec3(1, 2, 1), 1));
                if (!p.prop) { // loose things: never as high as cover. Landmarks stand behind the edge
                    if (a.round ? glm::length(vec2(p.m[3].x, p.m[3].z)) > a.radius + 1 : std::abs(p.m[3].x) > a.half.x + 1 || std::abs(p.m[3].z) > a.half.y + 1) continue;
                    CHECK(w.y < 0.45f);
                    continue;
                }
                if (w.y > 2 || w.y < 0.2f || std::abs(w.x) > a.half.x || std::abs(w.z) > a.half.y || (a.round && glm::length(vec2(w.x, w.z)) > a.radius)) continue; // over the heads, or part of the outer wall
                float out = a.round ? a.radius - glm::length(vec2(w.x, w.z)) : std::min(a.half.x - std::abs(w.x), a.half.y - std::abs(w.z)); // the outer wall is solid as well
                for (const Obstacle& o : a.obstacles) { // the box that stands in for a round model has corners
                    float corner = p.model.empty() ? 0 : o.isCircle ? 0.1f + 0.42f * o.radius : 0.1f;
                    out = std::min(out, (o.isCircle ? glm::length(vec2(w.x, w.z) - o.box.pos) - o.radius : distanceTo(o.box, {w.x, w.z})) - corner);
                }
                if (out > 0.25f && out > worst) std::printf("    %s: shape %d at %.1f %.1f %.1f sticks out by %.2f\n", id.c_str(), int(p.shape), w.x, w.y, w.z, out);
                worst = std::max(worst, out);
            }
            solid += p.prop;
        }
        std::printf("    %s: %zu pieces, %zu of them solid, sticking out by %.2f at most\n", id.c_str(), d.pieces.size(), solid, worst);
        CHECK(worst < 0.25f);
    }
}

// What is painted has to say the truth about where one can stand.
TEST(maps_paint_holes_exactly_where_the_rules_have_them) {
    auto looks = nlohmann::json::parse(readTextFile(std::string(WZ_DATA_DIR) + "/effects/arenas.json"), nullptr, true, true);
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        Ground g(a, looks[id]);
        CHECK(g.hasGaps() == !a.gaps.empty());
        int wrong = 0, holes = 0;
        for (float x = -a.half.x + 0.3f; x < a.half.x; x += 0.23f)
            for (float z = -a.half.y + 0.3f; z < a.half.y; z += 0.23f) {
                vec2 p{x, z};
                if (g.outside(p) > -0.3f) continue;
                bool hole = a.overGap(p);
                holes += hole;
                if (float d = g.gap(p); std::abs(d) > 0.15f && (d < 0) != hole) ++wrong; // the edge itself may be a little uneven
            }
        if (wrong) std::printf("    %s: %d places look different from what they are\n", id.c_str(), wrong);
        CHECK(wrong <= 3); // walls are fitted in steps of 5 cm: one may graze a corner
        CHECK((holes > 0) == !a.gaps.empty());
    }
}
TEST(maps_have_plants_that_hide_nobody) {
    auto looks = nlohmann::json::parse(readTextFile(std::string(WZ_DATA_DIR) + "/effects/arenas.json"), nullptr, true, true);
    for (const std::string& id : allMaps()) {
        Arena a = loadMap(id);
        size_t triangles = 0;
        float highest = 0, onPoints = 0;
        int overHoles = 0;
        for (const Patch& p : Ground(a, looks[id]).foliage(1)) {
            triangles += p.idx.size() / 3;
            for (const Vertex& v : p.v) {
                highest = std::max(highest, v.pos.y);
                if (v.pos.y < 0.05f) overHoles += a.overGap({v.pos.x, v.pos.z}) && a.overGap(vec2(v.pos.x, v.pos.z) * 1.004f);
                for (vec2 c : a.points)
                    if (glm::length(vec2(v.pos.x, v.pos.z) - c) < 3) onPoints = std::max(onPoints, v.pos.y);
            }
        }
        std::printf("    %s: %zu triangles of plants, up to %.2f high, %.2f on the points\n", id.c_str(), triangles, highest, onPoints);
        CHECK(triangles > 0);
        CHECK(highest < 0.75f);
        CHECK(onPoints < 0.5f);
        CHECK(overHoles == 0);
    }
}

// ---------------------------------------------------------------- the maps of The Long Night

TEST(maps_of_the_night_let_the_dead_come_from_all_sides) {
    for (const std::string& id : mapsForTheNight()) {
        const Arena a = loadMap(id);
        const Walk g(a);
        CHECK(a.graves.size() >= 8 && a.minPlayers == 1 && a.maxPlayers == 8);
        for (vec2 p : a.graves) CHECK(!a.blocked(p, testData().wizard.radius * testData().foe(Foe::Bulwark).size + 0.1f));
        CHECK(!a.blocked(a.altar, testData().wizard.radius * testData().foe(Foe::Lich).size + 0.5f));
        for (const Spawn& s : a.teamSpawns[0]) {
            CHECK(glm::length(s.pos - a.altar) > 15);
            for (vec2 p : a.graves) CHECK(glm::length(s.pos - p) > 5);
        }
        // Wherever wizards stand: graves lie in at least three of four directions around them or they are at the very edge, and every grave has a way there
        int spots = 0;
        for (float y = -a.half.y + 1.5f; y < a.half.y - 1; y += 3)
            for (float x = -a.half.x + 1.5f; x < a.half.x - 1; x += 3) {
                const vec2 p{x, y};
                if (a.blocked(p, 0.6f)) continue;
                ++spots;
                const auto d = g.flood({g.cell(p)});
                bool side[4]{};
                for (vec2 q : a.graves) {
                    const float far = d[size_t(g.openCell(q))];
                    CHECK(far >= 0 && far < 75);
                    side[(q.x > x ? 1 : 0) + (q.y > y ? 2 : 0)] = true;
                }
                CHECK(side[0] + side[1] + side[2] + side[3] >= (glm::length(p / a.half) > 0.9f ? 1 : 2));
            }
        CHECK(spots > 60);
    }
}
// A bot that never moves away from its place, everywhere in turn. That must not work better than walking around
TEST(maps_of_the_night_have_no_corner_to_win_from) {
    for (const std::string& id : mapsForTheNight()) {
        const Arena a = loadMap(id);
        const NavGrid nav(a);
        auto play = [&](const vec2* spot, u32 seed) { // the wave it reaches
            Match m(testData(), a, Mode::LongNight, {}, {{0, 0, botMagicks(seed * 31, testData().magickSlots)}}, seed);
            Eyes eyes;
            Bot bot{BotLevel::Normal, seed};
            if (spot) m.world.actors[0].core.pos = *spot;
            for (u32 i = 1; i < 20 * 60 * kTickRate && m.phase != Phase::MatchEnd; ++i) {
                eyes.look(m.world);
                BotNews news;
                news.mode = Mode::LongNight;
                InputCmd in = bot.think(m.world, eyes, nav, 0, news);
                if (spot) in.buttons &= u8(~BtnMove);
                in.seq = i;
                m.world.applyInput(0, in);
                m.tick();
                m.world.events.clear();
            }
            CHECK(m.phase == Phase::MatchEnd);
            return m.round;
        };
        float walking = 0, standing = 0, best = 0;
        for (u32 s = 1; s <= 160; ++s) walking += float(play(nullptr, s)) / 160; // a night can end early or late: with 32 of them this is off by half a wave
        int spots = 0;
        for (float y = -a.half.y + 1.2f; y < a.half.y; y += 5.2f)
            for (float x = -a.half.x + 1.2f; x < a.half.x; x += 6) {
                const vec2 spot = nav.at(nav.openCell({x, y}));
                if (a.blocked(spot, testData().wizard.radius)) continue; // the bell tower
                float wave = 0;
                for (u32 s = 1; s <= 4; ++s) wave += float(play(&spot, s)) / 4;
                if (wave > walking + 1) std::printf("    %s: whoever stands at %.1f %.1f reaches wave %.1f\n", id.c_str(), spot.x, spot.y, wave);
                CHECK(wave <= walking + 1);
                standing += wave, best = std::max(best, wave), ++spots;
            }
        standing /= float(spots);
        std::printf("    %s: walking reaches wave %.1f, standing %.1f on average and %.1f at the best of %d places\n", id.c_str(), walking, standing, best, spots);
        CHECK(standing < walking * 0.8f); // measured over 1600 nights in 2.9.0: 0.72. So few as here are off by up to 0.05
    }
}
