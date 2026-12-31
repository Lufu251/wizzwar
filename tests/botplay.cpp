// The bots: whether they are fair, whether they can play, and how strong they are. Matches run without a picture and as fast as they can.
#include "bot.hpp"
#include "match.hpp"
#include "protocol.hpp"
#include "test.hpp"
#include <bit>
#include <chrono>
#include <filesystem>
#include <map>
using namespace wz;

struct Result { int winner = -1; float seconds = 0; int falls = 0, deaths = 0, casts = 0; float stuck = 0, walled = 0; MatchEnd end{}; int score[2] = {0, 0}; int friendKills = 0, kills = 0; float tickMs = 0; };

// teams of these strengths, places dealt out in turns
static Result play(const std::string& map, Mode mode, std::vector<BotLevel> bots, u32 seed, MatchLimits limits = {}, bool swap = false) {
    static std::map<std::string, Arena> maps;
    if (!maps.contains(map)) maps[map] = loadMap(map);
    std::vector<Match::Entrant> who;
    for (size_t i = 0; i < bots.size(); ++i) who.push_back({u8(i), u8((i + swap) % 2), botMagicks(seed * 31 + u32(i), testData().magickSlots), bots[i]});
    Match m(testData(), maps[map], mode, limits, who, seed);
    m.botsAlone = true;
    Result r;
    std::array<vec2, kMaxPlayers> from{};
    std::array<float, kMaxPlayers> still{}, open{}; // on the same spot: at all, and without a wall close by
    long ticks = 0;
    const auto start = std::chrono::steady_clock::now();
    while (m.phase != Phase::MatchEnd && ticks < 60 * 60 * 40) {
        m.tick();
        m.world.events.clear();
        ++ticks;
        if (m.phase != Phase::Playing) { still = open = {}; continue; }
        for (size_t i = 0; i < bots.size(); ++i) {
            const Actor& a = m.world.actors[i];
            bool onPoint = false;
            for (vec2 p : m.arena.points) onPoint |= mode == Mode::Capture && glm::length(p - a.core.pos) < 4;
            if (!a.core.alive || a.core.freeze > 0 || glm::length(a.core.pos - from[i]) > 1 || onPoint) from[i] = a.core.pos, still[i] = open[i] = 0;
            else {
                const bool wall = std::any_of(m.world.structures.begin(), m.world.structures.end(), [&](const Structure& t) { return t.kind == StructureKind::SolidWall && distanceTo(t.box, a.core.pos) < 3; });
                r.walled = std::max(r.walled, still[i] += kDt);
                if (!wall) r.stuck = std::max(r.stuck, open[i] += kDt);
            }
        }
    }
    r.tickMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count() / float(ticks);
    r.winner = m.winner == kNoActor ? -1 : int(m.winner);
    r.seconds = m.record.seconds;
    r.end = m.record.end;
    for (const PlayerRecord& p : m.record.players) r.falls += p.falls, r.deaths += p.deaths, r.casts += p.casts, r.friendKills += p.friendKills, r.kills += p.kills;
    r.score[0] = m.teamScore[0], r.score[1] = m.teamScore[1];
    return r;
}

static float strength(BotLevel a, BotLevel b, int rounds) { // share of the duels that a wins
    int won = 0, over = 0;
    const char* maps[] = {"pumpkin_hollow", "sunken_courtyard"};
    for (int i = 0; i < rounds; ++i) {
        const Result r = play(maps[i % 2], Mode::LastWizardStanding, i % 4 < 2 ? std::vector{a, b} : std::vector{b, a}, u32(i + 1), {0, 0, 1, 0});
        if (r.winner < 0) continue;
        ++over;
        won += (r.winner == 0) == (i % 4 < 2);
    }
    std::printf("    %s against %s: %d of %d duels\n", botLevelName(a), botLevelName(b), won, over);
    return float(won) / float(std::max(over, 1));
}
TEST(bots_hard_beats_normal) { CHECK(strength(BotLevel::Hard, BotLevel::Normal, 100) >= 0.65f); }
TEST(bots_normal_beats_easy) { CHECK(strength(BotLevel::Normal, BotLevel::Easy, 100) >= 0.65f); }

// WZ_MATCHES=20 plays more than the usual three
static void everyMode(const std::string& id, Mode mode, int n) {
    if (const char* more = std::getenv("WZ_MATCHES")) n = std::max(1, std::atoi(more));
    const auto N = BotLevel::Normal;
    Result all;
    int timeouts = 0;
    for (int i = 0; i < n; ++i) {
        const Result r = play(id, mode, std::vector(size_t(loadMap(id).maxPlayers), N), u32(i + 5)); // as many as the map is made for
        all.seconds += r.seconds / float(n), all.falls += r.falls, all.deaths += r.deaths, all.casts += r.casts, all.friendKills += r.friendKills, all.kills += r.kills;
        all.stuck = std::max(all.stuck, r.stuck), all.walled = std::max(all.walled, r.walled), all.tickMs = std::max(all.tickMs, r.tickMs);
        timeouts += r.end == MatchEnd::Time;
        CHECK(r.end == MatchEnd::Score || r.end == MatchEnd::Time);
    }
    std::printf("    %-20s %-22s %4.0f s, %d by time, deaths %d, kills %d (friends %d), falls %d, casts %d, still %.1f s (%.1f with walls), tick %.3f ms\n", id.c_str(), modeTitle(mode), all.seconds, timeouts, all.deaths, all.kills, all.friendKills, all.falls, all.casts, all.stuck, all.walled, all.tickMs);
    CHECK(timeouts * 2 <= n);
    CHECK(all.stuck < 6);
    CHECK(all.walled < testData().solidWall.duration + 3); // whoever is walled in, like a player, waits until the walls are gone
}
static std::vector<std::string> mapNames() {
    if (const char* one = std::getenv("WZ_MAP")) return {one};
    std::vector<std::string> v;
    for (const auto& f : std::filesystem::directory_iterator(std::string(WZ_DATA_DIR) + "/maps")) v.push_back(f.path().stem().string());
    std::sort(v.begin(), v.end());
    return v;
}
static std::vector<std::string> oneOrAll() { // The Long Night has a map and tests of its own
    std::vector<std::string> v = mapNames();
    std::erase_if(v, [](const std::string& id) { return isNight(loadMap(id).defaultMode); });
    return v;
}
TEST(maps_bots_finish_team_deathmatch) { for (auto& m : oneOrAll()) everyMode(m, Mode::TeamDeathmatch, 3); }
TEST(maps_bots_finish_last_wizard_standing) { for (auto& m : oneOrAll()) everyMode(m, Mode::LastWizardStanding, 3); }
TEST(maps_bots_finish_capture) { for (auto& m : oneOrAll()) everyMode(m, Mode::Capture, 3); }

TEST(bots_win_capture_from_both_sides) { // they once spread over the points in the order of the map file, which helped one team
    int blue = 0;
    for (int i = 0; i < 60; ++i) blue += play("frostmere", Mode::Capture, std::vector(6, BotLevel::Hard), u32(i + 100)).winner == 0;
    std::printf("    blue wins %d of 60\n", blue);
    CHECK(blue > 15 && blue < 45);
}

// ---------------------------------------------------------------- fair

// One bot and others who only stand there, on an open map. The bot really plays: its spells and steps count
// Rules in which Life heals another share of what it does
inline const GameData& healShare(float share) {
    static std::map<float, GameData> all;
    GameData& g = all.try_emplace(share, testData()).first->second;
    g.elements[size_t(Element::Life)].heal = testData().elements[size_t(Element::Life)].heal * share;
    return g;
}
struct Watched {
    Arena arena;
    NavGrid nav{arena};
    World w;
    Eyes eyes;
    Bot bot;
    std::vector<InputCmd> said;
    bool walking = false;
    std::vector<Element> again; // what the others cast at the bot, over and over
    std::vector<std::pair<u32, ElementSet>> onSelf, walls, barriers; // what the bot has done for its protection, and when
    BotNews news{Mode::TeamDeathmatch, {}, 0, {0, 0}, 0};
    std::vector<PointState> points; // of Capture
    explicit Watched(BotLevel level, u32 seed, bool teams = true, const GameData& gd = testData(), const char* map = "frostmere") : arena(loadMap(map)), w(gd, arena, 3), bot(level, seed) {
        w.teams = teams;
        w.addActor(0, false, 0, kAllMagicks);
        w.spawn(0, {{-6, 0}, 0});
    }
    u8 add(u8 team, vec2 at) {
        const u8 id = w.addActor(team, false);
        w.spawn(id, {at, 0});
        w.actors[id].protect = 0;
        return id;
    }
    void capture(std::vector<PointState> all) { // the points stay as they are, whoever stands on them
        points = std::move(all);
        news.mode = Mode::Capture, news.points = points, news.scoreToWin = 100, news.timeLeft = 300;
    }
    bool on(size_t point) const { return glm::length(w.actors[0].core.pos - arena.points[point]) < w.gd.capture.radius; }
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            said.push_back(bot.think(w, eyes, nav, 0, news));
            w.applyInput(0, said.back());
            for (u8 k = 1; k < kMaxPlayers; ++k) { // the others stand still, but can be pushed, or walk to and fro
                if (!w.actors[k].used) continue;
                InputCmd idle;
                idle.aim = w.actors[k].core.pos;
                if (walking) idle.aim.y += w.tick / 40 % 2 ? 5.f : -5.f, idle.buttons = BtnMove;
                if (const PlayerCore& o = w.actors[k].core; !again.empty()) {
                    idle.aim = w.actors[0].core.pos;
                    if (o.cast != CastState::None) idle.buttons = o.cast == CastState::Charging && o.castTime > 0.9f ? 0 : BtnCast;
                    else if (o.queue.n >= int(again.size())) idle.buttons = o.cooldown <= 0.02f ? BtnCast : 0;
                    else if (w.tick % 6 == 0) idle.presses[idle.pressCount++] = again[size_t(o.queue.n)];
                }
                w.applyInput(k, idle);
            }
            w.step();
            for (const GameEvent& e : w.events) {
                if (e.type != EventType::Cast || e.actor != 0) continue;
                if (CastKind(e.value) == CastKind::Self && e.elems.count(Element::Shield) == e.elems.n) barriers.push_back({w.tick, e.elems}); // all around
                else if (CastKind(e.value) == CastKind::Self) onSelf.push_back({w.tick, e.elems});
                if (CastKind(e.value) == CastKind::Structure) (shieldStructure(e.elems) == StructureKind::Barrier ? barriers : walls).push_back({w.tick, e.elems});
            }
            w.events.clear();
            eyes.look(w);
        }
    }
};
static size_t sameFor(const std::vector<InputCmd>& a, const std::vector<InputCmd>& b) {
    size_t i = 0;
    while (i < a.size() && i < b.size() && a[i].aim == b[i].aim && a[i].buttons == b[i].buttons && a[i].pressCount == b[i].pressCount && std::equal(a[i].presses, a[i].presses + a[i].pressCount, b[i].presses)) ++i;
    return i;
}

TEST(bots_know_nothing_about_what_is_off_the_screen) {
    const glm::vec3 view = groundInView(kCameraDistance);
    for (BotLevel l : {BotLevel::Easy, BotLevel::Normal, BotLevel::Hard})
        for (u32 seed = 1; seed <= 5; ++seed) {
            Watched a(l, seed), b(l, seed);
            const u8 far = a.add(1, {-6 + view.x + 5, 3});
            b.add(1, {-6 + view.x + 5, 3});
            a.w.actors[0].health = b.w.actors[0].health = 50;
            b.w.actors[far].health = 5; // hurt, about to cast, and in another place
            b.w.actors[far].core.pos.y = -3;
            b.w.actors[far].core.queue = spell({Element::Arcane, Element::Arcane});
            a.run(75), b.run(75); // not yet long enough to walk there
            CHECK(sameFor(a.said, b.said) == a.said.size());
        }
}
TEST(bots_never_react_before_their_reaction_time) {
    for (BotLevel l : {BotLevel::Easy, BotLevel::Normal, BotLevel::Hard}) {
        const size_t late = size_t(std::lround(testData().bots[size_t(l)].reaction * kTickRate));
        size_t noticed = 0;
        for (u32 seed = 1; seed <= 8; ++seed) {
            Watched a(l, seed), b(l, seed);
            const u8 other = a.add(1, {4, 0});
            b.add(1, {4, 0});
            a.w.actors[other].health = b.w.actors[other].health = 10000; // still there afterwards
            a.run(200), b.run(200);
            CHECK(sameFor(a.said, b.said) == 200);
            const vec2 self = b.w.actors[0].core.pos;
            b.w.actors[other].core.pos = glm::length(self - vec2(0, 6)) > 5 ? vec2(0, 6) : vec2(0, -6); // suddenly somewhere else. Their body does not touch the bot, which would push it
            a.run(150), b.run(150);
            const size_t same = sameFor(a.said, b.said);
            CHECK(same >= 200 + late);
            noticed += same < 200 + late + 100;
        }
        CHECK(noticed >= 6);
    }
}
TEST(bots_never_know_early_what_is_cast_at_them) {
    const size_t late = size_t(std::lround(testData().bots[size_t(BotLevel::Hard)].reaction * kTickRate));
    size_t noticed = 0;
    for (u32 seed = 1; seed <= 20; ++seed) {
        Watched a(BotLevel::Hard, seed), b(BotLevel::Hard, seed);
        const u8 foe = a.add(1, {4, 0});
        b.add(1, {4, 0});
        a.w.actors[foe].health = b.w.actors[foe].health = 10000;
        a.run(200), b.run(200);
        b.w.actors[foe].core.queue = spell({Element::Fire, Element::Fire}); // they get ready, and that is all
        a.run(240), b.run(240);
        const size_t same = sameFor(a.said, b.said);
        CHECK(same >= 200 + late);
        noticed += same < 440;
    }
    CHECK(noticed >= 5);
}
TEST(bots_are_wizards_like_all_others) {
    const Arena arena = loadMap("pumpkin_hollow");
    Match m(testData(), arena, Mode::TeamDeathmatch, {}, {{0, 0}, {1, 1, kDefaultMagicks, BotLevel::Easy}, {2, 0, kDefaultMagicks, BotLevel::Hard}}, 1);
    for (int i = 0; i < 300; ++i) m.tick();
    for (u8 i = 0; i < 3; ++i) CHECK(!m.world.actors[i].dummy && m.world.actors[i].health <= testData().wizard.health && !m.world.actors[i].core.noCooldowns);
    CHECK(m.botLevel(0) == BotLevel::None && m.botLevel(1) == BotLevel::Easy && m.botLevel(2) == BotLevel::Hard);
    for (u32 seed = 0; seed < 50; ++seed) CHECK(std::popcount(botMagicks(seed, testData().magickSlots)) == testData().magickSlots && !hasMagick(botMagicks(seed, testData().magickSlots), Magick::Teleport)); // which no bot casts
}
TEST(bots_take_care_of_their_friends) {
    for (BotLevel l : {BotLevel::Normal, BotLevel::Hard}) {
        float friends = 0, enemies = 0;
        for (u32 seed = 1; seed <= 60; ++seed) { // a single unlucky one can hold half of it
            Watched g(l, seed);
            MatchStats stats;
            stats.join(0, 0);
            g.w.stats = &stats;
            const u8 pal = g.add(0, {-2, 0}), foe = g.add(1, {3, 0}); // the friend stands right in the line
            for (int i = 0; i < 20; ++i) {
                g.run(60);
                for (u8 k : {pal, foe}) if (!g.w.actors[k].core.alive) g.w.spawn(k, {k == pal ? vec2(-2, 0) : vec2(3, 0), 0});
            }
            friends += stats.players[0].friendDamage, enemies += stats.players[0].damage;
        }
        std::printf("    %s: %.0f damage to enemies, %.0f to friends\n", botLevelName(l), enemies, friends);
        CHECK(enemies > 6000 && friends < enemies * 0.08f);
    }
}
// Calls then(g, foe) half a second into a beam at somebody who walks to and fro (who stands gets a rock), and says how long the bot held it from there on
template <class F> static std::vector<float> beams(BotLevel level, int wanted, F then, const GameData& gd = testData()) {
    std::vector<float> all;
    for (u32 seed = 1; seed <= 1500 && int(all.size()) < wanted; ++seed) {
        Watched g(level, seed, true, gd);
        const u8 foe = g.add(1, {5, 0});
        g.w.actors[foe].health = 10000;
        g.walking = true;
        auto beaming = [&] { return g.w.actors[0].core.cast == CastState::Beam; };
        for (int i = 0; i < 600 && !beaming(); ++i) g.run(1);
        if (!beaming()) continue;
        g.run(kTickRate / 2);
        if (!beaming()) continue;
        then(g, foe);
        int held = 0;
        while (beaming()) g.run(1), ++held;
        all.push_back(float(held) * kDt);
    }
    REQUIRE(int(all.size()) == wanted);
    return all;
}
static float middle(std::vector<float> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; }

TEST(bots_hold_a_beam_only_as_long_as_it_is_worth_it) {
    const GameData& gd = testData();
    for (BotLevel l : {BotLevel::Easy, BotLevel::Normal, BotLevel::Hard}) {
        const GameData::BotSkill& skill = gd.bots[size_t(l)];
        const float hits = middle(beams(l, 20, [](Watched&, u8) {}));
        const float gone = middle(beams(l, 20, [](Watched& g, u8 foe) { g.w.actors[foe].core.pos = {-2, 8}; })); // seconds to turn there
        int healed = 0;
        const float hurt = middle(beams(l, 20, [](Watched& g, u8) { g.w.actors[0].health = 20; }, healShare(1)));
        for (u32 seed = 1; seed <= 20; ++seed) { // and does something about it
            Watched g(l, seed);
            g.w.actors[g.add(1, {5, 0})].health = 10000;
            g.w.actors[0].health = 20;
            g.run(4 * kTickRate);
            healed += g.w.actors[0].health > 25;
        }
        const float useless = middle(beams(l, 20, [](Watched& g, u8) { g.w.actors[0].health = 20; }, healShare(0)));
        std::printf("    %s goes on for %.1f s, %.1f if they are gone, %.1f when hurt and healing is worth a lot, %.1f if it is of no use. Heals %d of 20 times\n", botLevelName(l), hits, gone, hurt, useless, healed);
        if (l != BotLevel::Easy) CHECK(hits > 2.7f); // those miss too often
        CHECK(gone < hits && gone < 2.1f && hurt < skill.reaction + 0.1f && useless > hurt + 0.4f);
        CHECK(healed >= (l == BotLevel::Easy ? 5 : 12));
    }
}
TEST(bots_let_go_of_a_beam_to_step_out_of_the_way) {
    int away[4]{};
    for (BotLevel l : {BotLevel::Normal, BotLevel::Hard}) { // Easy ones often miss, and end it for that
        for (float t : beams(l, 30, [](Watched& g, u8 foe) { // a slow rock from ten metres
                 Projectile p{};
                 const vec2 to = dirFromAngle(g.w.actors[0].core.facing);
                 p.id = 500, p.owner = foe, p.pos = g.w.actors[0].core.pos + to * 10.f, p.vel = to * -9.f;
                 p.radius = 0.45f, p.life = 2;
                 g.w.projectiles.push_back(p);
             })) away[int(l)] += t < 1.2f;
        std::printf("    %s: %d of 30\n", botLevelName(l), away[int(l)]);
    }
    CHECK(away[2] >= 7 && away[2] < 23 && away[3] >= 20);
}
// ---------------------------------------------------------------- what is happening to them

// Runs one bot against somebody who casts the same all the time, and counts how often then(g) is true at the end
template <class F> static int stubborn(BotLevel l, std::vector<Element> again, float health, float burn, float seconds, F then) {
    int n = 0;
    for (u32 seed = 1; seed <= 40; ++seed) {
        Watched g(l, seed);
        const u8 foe = g.add(1, {1, 0});
        g.run(45); // has seen them
        g.again = again;
        g.w.actors[0].health = health, g.w.actors[0].protect = 0;
        g.w.actors[0].burn = burn, g.w.actors[0].burnSource = foe;
        g.onSelf.clear(), g.walls.clear(), g.barriers.clear();
        for (int i = 0; i < int(seconds * kTickRate) && g.w.actors[0].core.alive; ++i) g.w.actors[foe].health = testData().wizard.health, g.run(1); // like any other, but never beaten
        n += then(g);
    }
    return n;
}
static bool put(const Watched& g, Element e, bool shield) { return std::any_of(g.onSelf.begin(), g.onSelf.end(), [&](auto& c) { return c.second.has(e) && c.second.has(Element::Shield) == shield; }); }

TEST(bots_answer_what_is_cast_at_them) {
    using enum Element;
    const int beam = stubborn(BotLevel::Hard, {Arcane, Arcane}, 100, 0, 8, [](Watched& g) { return !g.barriers.empty() || put(g, Arcane, true); });
    const int fire = stubborn(BotLevel::Hard, {Fire, Earth}, 100, 0, 10, [](Watched& g) { return put(g, Fire, true) || put(g, Earth, true) || put(g, Water, false); });
    const int easy = stubborn(BotLevel::Easy, {Arcane, Arcane}, 100, 0, 8, [](Watched& g) { return !g.barriers.empty() || put(g, Arcane, true) || !g.walls.empty(); });
    std::printf("    of 40: a beam %d, hot rocks %d, Easy ones %d\n", beam, fire, easy);
    CHECK(beam >= 34 && fire >= 12 && easy <= 12);
}
TEST(bots_raise_a_barrier_against_sprays) {
    using enum Element;
    auto up = [](Watched& g) { return !g.barriers.empty(); };
    const int hard = stubborn(BotLevel::Hard, {Fire, Fire, Fire}, 100, 0, 8, up), easy = stubborn(BotLevel::Easy, {Fire, Fire, Fire}, 100, 0, 8, up), rocks = stubborn(BotLevel::Hard, {Earth}, 100, 0, 8, up);
    std::printf("    of 40: Hard %d, Easy %d, against rocks %d\n", hard, easy, rocks);
    CHECK(hard >= 20 && easy < hard && rocks <= 2);
}
TEST(bots_do_not_spray_into_a_barrier) {
    GameData gd = testData();
    gd.spray.damageScale *= 5; // as it is they hardly ever spray. Now nothing is better
    int sprays[2]{}, wasted = 0;
    for (int behind = 0; behind < 2; ++behind)
        for (u32 seed = 1; seed <= 40; ++seed) {
            Watched g(BotLevel::Hard, seed, true, gd);
            const u8 foe = g.add(1, {-2.5f, 0});
            if (behind) g.w.structures.push_back({900, foe, StructureKind::Barrier, {}, {{-3.6f, 0}, kPi / 2, {30, 0.18f}}, 1e6f, 1e6f});
            for (int i = 0; i < 10 * kTickRate; ++i) {
                g.w.actors[0].health = g.w.actors[foe].health = testData().wizard.health;
                const CastState before = g.w.actors[0].core.cast;
                g.run(1);
                const PlayerCore& me = g.w.actors[0].core;
                if (me.cast == CastState::Spray && before != CastState::Spray) ++sprays[behind];
                if (behind && me.cast == CastState::Spray && me.pos.x < -3.6f && me.castTime > 0.5f) ++wasted;
            }
        }
    std::printf("    sprays in 40 x 10 s: %d, with a barrier in between %d\n", sprays[0], sprays[1]);
    CHECK(sprays[0] >= 20 && sprays[1] <= sprays[0] / 5 && wasted == 0);
}
TEST(bots_put_out_the_fire) {
    using enum Element;
    // Longer than fire burns, so that there is time for it between two spells
    auto wet = [](Watched& g) { return put(g, Water, false); };
    const int normal = stubborn(BotLevel::Normal, {}, 60, 8, 5, wet), hard = stubborn(BotLevel::Hard, {}, 60, 8, 5, wet), easy = stubborn(BotLevel::Easy, {}, 60, 8, 5, wet);
    const int fine = stubborn(BotLevel::Hard, {}, 60, 0, 5, wet);
    std::printf("    of 40: Normal %d, Hard %d, Easy %d, not burning %d\n", normal, hard, easy, fine);
    CHECK(normal >= 6 && hard >= 12 && easy < normal && fine == 0);
}
TEST(bots_dry_themselves_when_it_matters) {
    using enum Element;
    int dried[2][2]{};
    for (int hard = 0; hard < 2; ++hard)
        for (int bolts = 0; bolts < 2; ++bolts)
            for (u32 seed = 1; seed <= 40; ++seed) {
                Watched g(hard ? BotLevel::Hard : BotLevel::Easy, seed);
                const u8 foe = g.add(1, {1, 0});
                g.run(45);
                if (bolts) g.again = {Lightning};
                g.w.actors[0].protect = 0;
                for (int i = 0; i < 6 * kTickRate && g.w.actors[0].core.alive; ++i) g.w.actors[foe].health = testData().wizard.health, g.w.actors[0].wet = 6, g.run(1);
                dried[hard][bolts] += put(g, Fire, false);
            }
    std::printf("    of 40: Hard %d against lightning, %d otherwise, Easy %d\n", dried[1][1], dried[1][0], dried[0][1]);
    CHECK(dried[1][1] >= 8 && dried[1][0] == 0 && dried[0][1] < dried[1][1]);
}
TEST(bots_raise_a_wall_when_hurt_and_heal_behind_it) {
    using enum Element;
    const std::vector<Element> bolts{Lightning}; // hurts steadily. A big rock would be the end of them before the spell they are at is done
    auto wall = [](Watched& g) { return !g.walls.empty(); };
    int healed = 0;
    const int hard = stubborn(BotLevel::Hard, bolts, 40, 0, 10, [&](Watched& g) {
        if (g.walls.empty()) return false;
        healed += std::any_of(g.onSelf.begin(), g.onSelf.end(), [&](auto& c) { return c.first > g.walls[0].first && c.second.has(Life); });
        return true;
    });
    const int normal = stubborn(BotLevel::Normal, bolts, 40, 0, 10, wall), easy = stubborn(BotLevel::Easy, bolts, 40, 0, 10, wall);
    const int fine = stubborn(BotLevel::Hard, {}, 100, 0, 6, wall) + stubborn(BotLevel::Easy, {}, 100, 0, 6, wall);
    int soon = 0;
    stubborn(BotLevel::Hard, bolts, 40, 0, 20, [&](Watched& g) {
        for (size_t i = 1; i < g.walls.size(); ++i) soon += g.walls[i].first - g.walls[i - 1].first < 7 * kTickRate;
        return true;
    });
    std::printf("    of 40: Hard %d, %d of them heal afterwards, Normal %d, Easy %d, in good health %d. Too soon after the last one %d\n", hard, healed, normal, easy, fine, soon);
    CHECK(hard >= 16 && healed * 10 >= hard * 6 && normal >= 3 && normal < hard && easy < normal && fine == 0 && soon == 0);
}
TEST(bots_do_not_raise_a_wall_where_there_is_cover) {
    int open = 0, covered = 0;
    for (bool hidden : {false, true})
        for (u32 seed = 1; seed <= 40; ++seed) {
            Watched g(BotLevel::Hard, seed, true, healShare(0));
            const u8 foe = g.add(1, {1, 0});
            Structure t{};
            t.id = 900, t.owner = foe, t.kind = StructureKind::SolidWall, t.spell = spell({Element::Earth}), t.box = {{-3, 0}, kPi / 2, {4, 0.4f}}, t.health = 10000, t.life = 60;
            if (hidden) g.w.structures.push_back(t);
            g.w.actors[0].health = 25;
            g.w.actors[foe].health = 10000;
            g.run(2 * kTickRate);
            (hidden ? covered : open) += !g.walls.empty();
        }
    std::printf("    of 40: in the open %d, behind a wall %d\n", open, covered);
    CHECK(open >= 16 && covered * 4 <= open);
}

// ---------------------------------------------------------------- points full of enemies

static const PointState kTheirs{1, 1, false};
// Alone on a map with a single point, and three enemies who hold it and cannot be beaten
struct Siege : Watched {
    std::vector<u8> foes;
    explicit Siege(u32 seed, vec2 at, float apart = 2.4f) : Watched(BotLevel::Hard, seed, true, testData(), "moonwell") {
        w.spawn(0, {at, 0});
        capture({kTheirs});
        for (int i = 0; i < 3; ++i) foes.push_back(add(1, dirFromAngle(2 * kPi * float(i) / 3) * apart)), w.actors[foes.back()].health = 10000;
    }
    int inside(int ticks) { // for how many of them the bot is in the circle
        int n = 0;
        for (int i = 0; i < ticks; ++i) run(1), n += on(0);
        return n;
    }
};
TEST(bots_prefer_a_free_point_to_one_full_of_enemies) {
    int free = 0, held = 0;
    for (u32 seed = 1; seed <= 40; ++seed) {
        const size_t full = seed % 2;
        Watched g(BotLevel::Hard, seed);
        g.arena.points = {{2, 6}, {2, -6}};
        g.capture({kTheirs, kTheirs});
        for (int i = 0; i < 3; ++i) g.w.actors[g.add(1, g.arena.points[full] + dirFromAngle(2 * kPi * float(i) / 3) * 2.f)].health = 10000;
        bool there = false, wrong = false;
        for (int i = 0; i < 5 * kTickRate; ++i) g.run(1), there |= g.on(1 - full), wrong |= g.on(full);
        free += there, held += wrong;
    }
    std::printf("    of 40: %d on the free one, %d on the other\n", free, held);
    CHECK(free >= 34 && held <= 4);
}
TEST(bots_fight_from_outside_until_the_odds_are_even) {
    int outside = 0, cast = 0, entered = 0;
    for (u32 seed = 1; seed <= 40; ++seed) {
        Siege g(seed, {-9, 0});
        outside += g.inside(15 * kTickRate) == 0;
        cast += g.bot.casts >= 5;
        for (u8 id : g.foes) g.w.removeActor(id);
        entered += g.inside(8 * kTickRate) > 0;
    }
    std::printf("    of 40: %d stay outside, %d cast from there, %d step in when the enemies are gone\n", outside, cast, entered);
    CHECK(outside >= 34 && cast >= 36 && entered >= 38);
}
TEST(bots_leave_a_point_where_they_are_outnumbered) {
    int left = 0;
    for (u32 seed = 1; seed <= 40; ++seed) {
        Siege g(seed, {-2.4f, 0}, 5);
        g.run(3 * kTickRate);
        left += !g.on(0);
    }
    std::printf("    of 40: %d\n", left);
    CHECK(left >= 34);
}
TEST(bots_take_the_risk_when_the_match_is_nearly_lost) {
    int score = 0, time = 0;
    for (u32 seed = 1; seed <= 40; ++seed)
        for (bool late : {false, true}) {
            Siege g(seed, {-9, 0});
            g.news.score[0] = 10, g.news.score[1] = late ? 40 : 90;
            if (late) g.news.timeLeft = 20;
            (late ? time : score) += g.inside(8 * kTickRate) > 0;
        }
    std::printf("    of 40: %d because of the score, %d because of the time\n", score, time);
    CHECK(score >= 36 && time >= 36);
}
TEST(bots_do_not_know_of_enemies_on_a_point_that_they_cannot_see) {
    for (BotLevel l : {BotLevel::Easy, BotLevel::Normal, BotLevel::Hard})
        for (u32 seed = 1; seed <= 5; ++seed) {
            Watched a(l, seed), b(l, seed);
            for (Watched* g : {&a, &b}) {
                g->w.spawn(0, {{-20, 5}, 0});
                g->capture({{}, {}, {}});
                for (int i = 0; i < 3; ++i) g->add(1, (g == &a ? g->arena.points[2] : vec2(17, 14)) + dirFromAngle(2 * kPi * float(i) / 3) * 2.f);
            }
            a.run(90), b.run(90);
            CHECK(sameFor(a.said, b.said) == 90);
        }
}

TEST(bots_a_person_takes_over_the_wizard_as_it_is) {
    const Arena arena = loadMap("pumpkin_hollow");
    Match m(testData(), arena, Mode::TeamDeathmatch, {}, {{0, 0}, {1, 1, kDefaultMagicks, BotLevel::Normal}}, 1);
    while (m.phase != Phase::Playing) m.tick();
    m.stats[1] = {3, 2, 0};
    m.world.actors[1].health = 40;
    const vec2 at = m.world.actors[1].core.pos;
    m.takeOver(1, BotLevel::None, magickBit(Magick::Haste));
    const Actor& a = m.world.actors[1];
    CHECK(a.core.pos == at && a.health == 40 && a.team == 1 && m.stats[1].kills == 3 && m.stats[1].deaths == 2);
    CHECK(a.protect == Match::kTakeOverProtection && a.core.magicks == magickBit(Magick::Haste) && m.botLevel(1) == BotLevel::None);
    for (int i = 0; i < 60; ++i) m.tick();
    CHECK(a.core.pos == at); // nobody moves it any more
    m.takeOver(1, BotLevel::Hard, kDefaultMagicks);
    for (int i = 0; i < 120; ++i) m.tick();
    CHECK(glm::length(a.core.pos - at) > 1 && m.stats[1].kills == 3);
    CHECK(m.record.players.size() == 4 && m.record.players[1].bot == BotLevel::Normal && m.record.players[2].bot == BotLevel::None && m.record.players[3].bot == BotLevel::Hard);
    // Down: it waits like the bot would have
    m.world.actors[1].protect = 0;
    m.world.damage(1, 0, 1000);
    m.tick();
    m.takeOver(1, BotLevel::None, kDefaultMagicks);
    CHECK(!a.core.alive);
    for (int i = 0; i < int(testData().tdm.respawnDelay * 60) + 5; ++i) m.tick();
    CHECK(a.core.alive);
}
TEST(bots_do_not_keep_a_match_going_without_people) {
    const Arena arena = loadMap("pumpkin_hollow");
    for (Mode mode : {Mode::TeamDeathmatch, Mode::LastWizardStanding, Mode::Capture}) {
        Match m(testData(), arena, mode, {}, {{0, 0}, {1, 1, kDefaultMagicks, BotLevel::Easy}, {2, 0, kDefaultMagicks, BotLevel::Easy}}, 1);
        for (int i = 0; i < 400; ++i) m.tick();
        CHECK(!m.finished());
        m.takeOver(0, BotLevel::Easy, kDefaultMagicks);
        m.tick();
        CHECK(m.finished());
    }
}
TEST(bots_do_not_let_people_wait_for_the_end_of_a_round) {
    const Arena arena = loadMap("harvest_vale");
    Match m(testData(), arena, Mode::LastWizardStanding, {}, {{0, 0}, {1, 1, kDefaultMagicks, BotLevel::Easy}, {2, 0, kDefaultMagicks, BotLevel::Easy}}, 1);
    while (m.phase != Phase::Playing) m.tick();
    for (int i = 0; i < 120; ++i) m.tick();
    m.world.damage(0, kNoActor, 1000);
    int ticks = 0;
    while (m.phase == Phase::Playing && ticks < 60 * 60) m.tick(), ++ticks;
    CHECK(ticks < 60 * 25);
}

// ---------------------------------------------------------------- practice

static TrainingOptions rivals(int n, BotLevel level) {
    TrainingOptions o;
    o.dummies = n;
    o.bot = level;
    return o;
}
TEST(bots_in_practice_are_wizards_too) {
    const Arena arena = loadMap("pumpkin_hollow");
    Match m(testData(), arena, Mode::Sandbox, {}, {{0, 0}}, 1);
    TrainingOptions o = rivals(3, BotLevel::Easy);
    o.cooldowns = false; // for the player only
    m.setTraining(o);
    m.tick();
    for (u8 id = 8; id < 11; ++id) {
        const Actor& a = m.world.actors[id];
        CHECK(a.used && a.rival && a.core.alive && a.health == testData().wizard.health && a.protect > 0 && !a.core.noCooldowns);
        CHECK(std::popcount(a.magicks) == testData().magickSlots);
    }
    CHECK(!m.world.actors[11].used && m.world.actors[0].core.noCooldowns);
    for (const ActorState& a : makeSnapshot(m, 1).actors) CHECK(!(a.status & StDummy)); // that is how the players know
    m.world.actors[8].health = 40; // nothing makes them well again by itself, unlike a dummy
    m.world.actors[8].magicks = 0;
    m.setTraining(o); // nothing new
    CHECK(m.world.actors[8].health == 40);
    m.setTraining(rivals(3, BotLevel::Hard)); // another strength: others come
    CHECK(m.world.actors[8].rival && m.world.actors[8].health == testData().wizard.health);
    o = rivals(2, BotLevel::Hard);
    o.foe = Foe::Bulwark;
    m.setTraining(o);
    CHECK(!m.world.actors[8].rival && m.world.actors[8].foe == Foe::Bulwark);
    m.setTraining(rivals(2, BotLevel::None));
    const vec2 at = m.world.actors[8].core.pos;
    for (int i = 0; i < 300; ++i) m.tick();
    CHECK(!m.world.actors[8].rival && m.world.actors[8].foe == Foe::None && glm::length(m.world.actors[8].core.pos - at) < 0.1f); // dummies stand still again
}
TEST(bots_in_practice_fight_the_player_and_come_back) {
    const Arena arena = loadMap("pumpkin_hollow");
    for (BotLevel l : {BotLevel::Easy, BotLevel::Normal, BotLevel::Hard}) {
        float me = 0, each = 0;
        constexpr u32 kFights = 8; // a single one says little
        for (u32 seed = 1; seed <= kFights; ++seed) {
            Match m(testData(), arena, Mode::Sandbox, {}, {{0, 0}}, seed);
            m.setTraining(rivals(3, l));
            for (int i = 0; i < 60 * kTickRate; ++i) {
                m.world.actors[0].health = 100;
                for (u8 id = 8; id < 11; ++id) m.world.actors[id].health = 100;
                m.tick();
                for (const GameEvent& e : m.world.events)
                    if (e.type == EventType::Hit && e.other >= 8 && e.other < 11 && e.other != e.actor) (e.actor == 0 ? me : each) += float(e.value) / 10;
                m.world.events.clear();
            }
            if (seed < kFights) continue;
            std::printf("    %s: %.0f damage to the player, %.0f to each other\n", botLevelName(l), me / kFights, each / kFights);
            CHECK(me > 900 * kFights && each < me * 0.4f); // they crowd around somebody who only stands there
            Actor& a = m.world.actors[9];
            a.protect = 0;
            m.world.damage(9, 0, 1000);
            CHECK(!a.core.alive);
            for (int i = 0; i < int((testData().sandbox.dummyRespawnDelay + 0.2f) * kTickRate); ++i) m.world.actors[0].health = 100, m.tick();
            CHECK(a.core.alive && a.rival && a.protect > 0);
            m.resetTraining(true);
            CHECK(a.core.alive && a.health == testData().wizard.health);
        }
    }
}
TEST(maps_bots_in_practice_find_the_player) {
    for (const std::string& map : mapNames())
        for (BotLevel l : {BotLevel::Easy, BotLevel::Hard}) {
            Match m(testData(), loadMap(map), Mode::Sandbox, {}, {{0, 0}}, 3);
            m.setTraining(rivals(1, l));
            float hurt = 0, first = -1;
            for (int i = 0; i < 60 * kTickRate; ++i) {
                m.world.actors[0].health = 100;
                m.tick();
                for (const GameEvent& e : m.world.events)
                    if (e.type == EventType::Hit && e.actor == 0 && e.other == 8) hurt += float(e.value) / 10, first = first < 0 ? float(i) * kDt : first;
                m.world.events.clear();
            }
            if (first < 0 || first > 20) std::printf("    %s, %s: first hit after %.0f s\n", map.c_str(), botLevelName(l), first);
            CHECK(hurt > 20);
        }
}
