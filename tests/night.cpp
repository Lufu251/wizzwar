// The Long Night: its enemies and their answers, the Lich, the waves, and the same on a real server.
#include "net.hpp"
#include "net/training.hpp"
#include "nav.hpp"
#include <map>
#include <set>

namespace {

Arena field() { // nothing in the way
    Arena a;
    a.half = {30, 30};
    a.graves = std::vector<vec2>(8, vec2(20, 20));
    return a;
}

// One wizard and some enemies. The wizard does what the test says
struct Fight {
    Arena arena;
    World w;
    NavGrid nav;
    Foes foes{7};
    u8 me;
    u32 seq = 0;
    int phases = 3;
    std::map<EventType, int> seen;
    std::vector<GameEvent> last;
    std::function<InputCmd(Fight&)> play = [](Fight& f) { return f.idle(); };
    bool immortal = true;
    float lost = 0; // health

    explicit Fight(Arena a, vec2 at = {0, 0}) : arena(std::move(a)), w(testData(), arena, 3), nav(arena) {
        w.teams = true;
        me = w.addActor(0, false);
        w.spawn(me, {at, 0});
        w.actors[me].protect = 0;
    }
    u8 add(Foe f, vec2 at, float strength = 1) {
        const u8 id = w.addFoe(f, strength);
        REQUIRE(id != kNoActor);
        w.spawn(id, {at, angleOf(pos() - at)});
        foes.add(id);
        return id;
    }
    Actor& self() { return w.actors[me]; }
    vec2 pos() { return self().core.pos; }
    InputCmd idle() {
        InputCmd in;
        in.aim = pos() + dirFromAngle(self().core.facing) * 3.f;
        return in;
    }
    InputCmd walk(vec2 to) {
        InputCmd in;
        in.aim = to;
        in.buttons = BtnMove;
        return in;
    }
    void step() {
        foes.step(w, nav, true, 1, phases);
        InputCmd in = play(*this);
        in.seq = ++seq;
        in.viewTick = w.tick;
        w.applyInput(me, in);
        const float before = self().health;
        w.step();
        lost += std::max(0.f, before - self().health);
        if (immortal && self().core.alive) self().health = 1000; // several blows at once are not the end either
        last = w.events;
        for (const GameEvent& e : w.events) ++seen[e.type];
        w.events.clear();
        w.deaths.clear();
    }
    template <class F> bool until(float seconds, F&& f) {
        for (int i = 0; i < int(seconds * kTickRate); ++i) {
            step();
            if (f()) return true;
        }
        return false;
    }
    void run(float seconds) { until(seconds, [] { return false; }); }
};
constexpr Foe kAll[] = {Foe::Thrower, Foe::Frostbinder, Foe::Bulwark, Foe::Sapper, Foe::Mender, Foe::Rusher, Foe::Lich};
static_assert(std::size(kAll) == size_t(kFoeCount) - 1);

struct NightRun { bool over = false; int wave = 0, most = 0, felled = 0; float seconds = 0; std::vector<float> waves; };
NightRun night(int wizards, BotLevel level, u32 seed, const std::function<void(Match&)>& check = {}) {
    static const Arena chapel = loadMap("ruined_chapel");
    std::vector<Match::Entrant> who;
    for (int i = 0; i < wizards; ++i) who.push_back({u8(i), u8(i % 2), botMagicks(seed * 31 + u32(i), testData().magickSlots), level});
    Match m(testData(), chapel, Mode::LongNight, {}, who, seed);
    m.botsAlone = true;
    NightRun r;
    Phase before = m.phase;
    for (long k = 0; k < 60 * 60 * 90 && m.phase != Phase::MatchEnd; ++k) {
        const float fought = m.roundTime;
        m.tick();
        if (before == Phase::Playing && m.phase != before) r.waves.push_back(fought);
        before = m.phase;
        int here = 0;
        for (int i = kMaxPlayers; i < kMaxActors; ++i) here += m.world.actors[size_t(i)].used;
        r.most = std::max(r.most, here);
        if (check) check(m);
        m.world.events.clear();
    }
    r.over = m.phase == Phase::MatchEnd, r.felled = m.felled, r.wave = m.round, r.seconds = m.record.seconds;
    return r;
}

} // namespace

// ---------------------------------------------------------------- enemies

TEST(night_every_enemy_has_its_own_health_speed_and_size) {
    const GameData& gd = testData();
    for (Foe f : kAll) {
        Fight x(field());
        const u8 id = x.add(f, {8, 0}, 1.5f);
        const Actor& a = x.w.actors[id];
        CHECK(a.dummy && id >= kMaxPlayers && a.team == 1);
        CHECK(std::abs(a.health - gd.foe(f).health * 1.5f) < 0.01f && x.w.maxHealth(id) == a.health && a.size == gd.foe(f).size);
        x.w.actors[id].health = 5;
        x.w.heal(id, 5000);
        CHECK(x.w.actors[id].health == x.w.maxHealth(id));
    }
    CHECK(gd.foe(Foe::None).speed == 1 && gd.foe(Foe::None).turn == 1 && gd.foe(Foe::None).size == 1);
}
TEST(night_large_enemies_are_easier_to_hit) {
    for (bool large : {true, false}) { // a rock that just passes a wizard
        const Arena open = field();
        World w(testData(), open);
        const u8 me = w.addActor(0, false), id = w.addFoe(large ? Foe::Lich : Foe::Sapper);
        w.spawn(me, {{0, 0}, 0});
        w.spawn(id, {{6, 1.15f}, kPi});
        for (int i = 0; i < 100; ++i) {
            InputCmd in;
            in.seq = u32(i + 1);
            in.aim = {10, 0};
            if (i == 0) in.presses[in.pressCount++] = Element::Earth;
            if (i > 0 && i < 40) in.buttons = BtnCast;
            w.applyInput(me, in);
            w.step();
        }
        CHECK((w.actors[id].health < w.maxHealth(id)) == large);
    }
}
TEST(night_the_health_of_a_lich_fits_into_a_snapshot) {
    const Arena a = loadMap("ruined_chapel");
    Match m(testData(), a, Mode::LongNight, {}, {{0, 0}}, 1);
    const float strength = Night::lichStrength(testData(), 8) * 50; // very late in the night
    const u8 id = m.world.addFoe(Foe::Lich, strength, kNoActor, Element::Fire);
    m.world.spawn(id, {a.altar, 0});
    m.world.actors[id].health -= 12.5f;
    m.world.actors[id].state = FoeRaising;
    m.foesLeft = 7;
    m.felled = 1234;
    const auto bytes = encode(makeSnapshot(m, 1));
    m.world.actors[id].health = m.world.maxHealth(id); // and a full one is full
    const auto full = encode(makeSnapshot(m, 1));
    m.world.actors[id].health -= 12.5f;
    const auto f = decode<SnapshotMsg>(full.data(), full.size()), s = decode<SnapshotMsg>(bytes.data(), bytes.size());
    REQUIRE(s && f);
    CHECK(f->actors.back().foe == Foe::Lich && f->actors.back().health == f->actors.back().most);
    CHECK(s->foesLeft == 7 && s->felled == 1234);
    for (const ActorState& o : s->actors) {
        if (o.id != id) {
            CHECK(o.foe == Foe::None && o.health == 100);
            continue;
        }
        CHECK(o.foe == Foe::Lich && o.state == FoeRaising && o.aspect == Element::Fire && o.most == m.world.maxHealth(id) && std::abs(o.health / o.most - m.world.actors[id].health / o.most) < 0.0001f && o.most > 100000);
    }
}
TEST(night_nobody_casts_without_a_warning) {
    for (Foe f : kAll) {
        Fight x(field());
        const u8 id = x.add(f, {9, 0});
        x.play = [](Fight& f) { return f.walk(dirFromAngle(float(f.w.tick) * 0.012f) * 6.f); };
        ElementSet shown;
        float since = 0;
        int casts = 0;
        CastState cast{};
        for (int i = 0; i < 60 * kTickRate; ++i) {
            const ElementSet q = x.w.actors[id].core.queue;
            if (q == shown) since += kDt;
            else shown = q, since = 0;
            x.w.actors[id].health = x.w.maxHealth(id) * (i < 1200 ? 1.f : i < 2400 ? 0.6f : 0.3f); // every phase of the Lich
            x.step();
            for (const GameEvent& e : x.last) {
                if (e.type != EventType::Cast || e.actor != id || CastKind(e.value) == CastKind::SustainEnd || CastKind(e.value) == CastKind::Projectile) continue;
                ++casts;
                const bool short_ = CastKind(e.value) == CastKind::Structure ? f == Foe::Bulwark || f == Foe::Lich : e.elems == testData().magickElements[size_t(Magick::Teleport)];
                if (since < (short_ ? 0.25f : 0.5f)) std::printf("    %s shows %d elements for only %.2f s\n", foeName(f), e.elems.n, since);
                CHECK(since >= (short_ ? 0.25f : 0.5f));
            }
            const bool starts = cast != CastState::Charging && x.w.actors[id].core.cast == CastState::Charging;
            cast = x.w.actors[id].core.cast;
            if (!starts) continue;
            ++casts;
            CHECK(since >= 0.5f);
        }
        if (casts < 5) std::printf("    %s cast only %d times\n", foeName(f), casts);
        CHECK(casts >= 5);
    }
}
TEST(night_every_attack_can_be_avoided) {
    // What each of them takes from somebody who only stands there or runs on, and at most which share of that from somebody who reacts to it
    using Play = std::function<InputCmd(Fight&, u8)>;
    const Play stand = [](Fight& f, u8) { return f.idle(); };
    auto away = [](Fight& f, u8 id) { const vec2 d = f.pos() - f.w.actors[id].core.pos; return d / std::max(0.1f, glm::length(d)); };
    auto around = [](int turn) { // always at the same distance, and back again every "turn" ticks
        return [turn, dir = 1.f](Fight& f, u8) mutable {
            if (turn && f.w.tick % u32(turn) == 0) dir = -dir;
            return f.walk(dirFromAngle(angleOf(f.pos()) + 0.25f * dir) * 9.f);
        };
    };
    const Play aside = [walks = 0, side = 1.f, away](Fight& f, u8 id) mutable { // when the rock is almost ready, for two thirds of a second
        const PlayerCore& t = f.w.actors[id].core;
        if (walks == 0 && t.cast == CastState::Charging && t.castTime > testData().rock.chargeTime - 0.32f) walks = 40, side = -side;
        if (walks == 0) return f.idle();
        --walks;
        const vec2 d = -away(f, id);
        return f.walk(f.pos() + vec2(-d.y, d.x) * 5.f * side);
    };
    const Play close = [](Fight& f, u8 id) { const vec2 t = f.w.actors[id].core.pos; return glm::length(t - f.pos()) > 2 ? f.walk(t) : f.idle(); };
    const Play leave = [away](Fight& f, u8 id) { return f.w.actors[id].state & FoeBursting ? f.walk(f.pos() + away(f, id) * 5.f) : f.idle(); };
    struct { const char* name; Foe foe; vec2 at, me; bool fixed; float seconds; Play naive; float least; std::vector<std::tuple<const char*, Play, float>> better; } cases[] = {
        {"a Thrower against somebody who stands", Foe::Thrower, {10, 0}, {0, 0}, false, 40, stand, 150, {{"stepping aside", aside, 0.35f}, {"staying close", close, 0.6f}}},
        {"a Thrower against somebody who runs on", Foe::Thrower, {0, 0}, {9, 0}, true, 60, around(0), 250, {{"in a zigzag", around(22), 0.7f}}},
        {"a Rusher against somebody who waits", Foe::Rusher, {12, 0}, {0, 0}, false, 30, stand, 80, {{"walking away", leave, 0.25f}}},
    };
    for (auto& c : cases) {
        auto lost = [&](Play play) {
            Fight x(field(), c.me);
            const u8 id = x.add(c.foe, c.at);
            x.play = [&, id](Fight& f) { return play(f, id); };
            for (int i = 0; i < int(c.seconds * kTickRate); ++i) {
                x.step();
                if (c.fixed) x.w.actors[id].core.pos = c.at;
            }
            CHECK(x.w.actors[id].core.alive);
            return x.lost;
        };
        const float all = lost(c.naive);
        std::printf("    %.0f s with %s: %.0f", double(c.seconds), c.name, double(all));
        CHECK(all > c.least);
        for (auto& [name, play, share] : c.better) {
            const float less = lost(play);
            std::printf(", %s %.0f", name, double(less));
            CHECK(less < all * share);
        }
        std::printf("\n");
    }
}
TEST(night_frostbinders_freeze_the_wet_and_fire_prevents_it) {
    int frozen[3];
    float first[3];
    for (int how = 0; how < 3; ++how) { // one against somebody who stands, a pair, one against somebody who dries themselves with Fire
        Fight x(field());
        x.add(Foe::Frostbinder, {5, 0});
        if (how == 1) x.add(Foe::Frostbinder, {4, 3});
        x.play = [how](Fight& f) {
            InputCmd in = f.idle();
            if (how != 2 || f.self().wet <= 0) return in;
            if (f.self().core.queue.empty()) in.presses[in.pressCount++] = Element::Fire;
            else in.buttons = BtnSelf;
            return in;
        };
        first[how] = 99;
        for (int i = 0; i < 40 * kTickRate; ++i) {
            x.step();
            if (x.seen[EventType::Freeze] && first[how] > 98) first[how] = float(i) * kDt;
        }
        frozen[how] = x.seen[EventType::Freeze];
    }
    std::printf("    frozen in 40 s: %d by one (first after %.1f s), %d by a pair (%.1f s), %d with Fire at hand\n", frozen[0], first[0], frozen[1], first[1], frozen[2]);
    CHECK(frozen[0] >= 2 && frozen[1] > frozen[0] && frozen[2] <= frozen[0] / 3);
}
TEST(night_frostbinders_do_not_spray_into_barriers) {
    int sprays[2]{};
    for (int behind = 0; behind < 2; ++behind) {
        Fight x(field());
        x.add(Foe::Frostbinder, {5, 0});
        x.play = [&](Fight& f) {
            if (behind) { // all around, always
                std::erase_if(f.w.structures, [](const Structure& s) { return s.kind == StructureKind::Barrier; });
                for (int i = 0; i < 8; ++i) f.w.structures.push_back({u16(900 + i), f.me, StructureKind::Barrier, {}, {f.pos() + dirFromAngle(float(i) * kPi / 4) * 2.6f, float(i) * kPi / 4 + kPi / 2, {1.2f, 0.18f}}, 55, 7});
            }
            return f.idle();
        };
        CastState before = CastState::None;
        for (int i = 0; i < 3 * kTickRate; ++i) { // later it comes closer and steps through
            x.step();
            for (u8 k = kMaxPlayers; k < kMaxActors; ++k)
                if (const PlayerCore& o = x.w.actors[k].core; x.w.actors[k].used) sprays[behind] += o.cast == CastState::Spray && before != CastState::Spray, before = o.cast;
        }
    }
    CHECK(sprays[0] > 0 && sprays[1] == 0);
}
TEST(night_bulwarks_send_beams_back_but_not_rocks_and_are_slow_to_turn) {
    auto attack = [](Element e, bool behind) { // what they lose and what we lose
        Fight x(field());
        const u8 id = x.add(Foe::Bulwark, {9, 0});
        const bool up = x.until(4, [&] { return std::any_of(x.w.structures.begin(), x.w.structures.end(), [](const Structure& s) { return s.carried; }); });
        CHECK(up);
        if (behind) { // around it, faster than it turns
            const float gap = 5;
            const bool there = x.until(6, [&] {
                const Actor& b = x.w.actors[id];
                const vec2 d = x.pos() - b.core.pos;
                x.play = [&, id](Fight& f) {
                    const vec2 out = f.pos() - f.w.actors[id].core.pos;
                    return f.walk(f.w.actors[id].core.pos + dirFromAngle(angleOf(out) + 0.8f) * 4.f);
                };
                return glm::length(d) < gap && std::abs(wrapAngle(angleOf(d) - b.core.facing)) > 1.9f;
            });
            CHECK(there);
        }
        const float before = x.w.actors[id].health;
        x.lost = 0;
        bool pressed = false;
        int t = 0;
        x.play = [&](Fight& f) {
            InputCmd in;
            in.aim = f.w.actors[id].core.pos;
            if (!pressed) in.presses[in.pressCount++] = e, pressed = true;
            else if (++t < 80) in.buttons = BtnCast;
            return in;
        };
        x.run(1.8f);
        return std::pair{before - x.w.actors[id].health, x.lost};
    };
    const auto front = attack(Element::Arcane, false), rock = attack(Element::Earth, false), back = attack(Element::Arcane, true);
    std::printf("    beam from the front: they lose %.0f, we %.0f. Rock: %.0f. Beam from behind: %.0f\n", front.first, front.second, rock.first, back.first);
    CHECK(front.first < 1 && front.second > 1);
    CHECK(rock.first > 10);
    CHECK(back.first > 3);
}
TEST(night_the_barrier_of_a_bulwark_walks_along_and_goes_with_it) {
    Fight x(field());
    const u8 id = x.add(Foe::Bulwark, {16, 0});
    REQUIRE(x.until(4, [&] { return !x.w.structures.empty(); }));
    const float from = x.w.structures[0].box.pos.x;
    x.run(2);
    REQUIRE(x.w.structures.size() == 1);
    CHECK(from - x.w.structures[0].box.pos.x > 2);
    CHECK(std::abs(glm::length(x.w.structures[0].box.pos - x.w.actors[id].core.pos) - 1.25f) < 0.2f);
    x.w.crumble(id);
    x.run(0.2f);
    CHECK(x.w.structures.empty());
}
TEST(night_sappers_lay_mines_and_run) {
    Fight x(field());
    const u8 id = x.add(Foe::Sapper, {7, 0});
    auto mines = [&] { return std::count_if(x.w.structures.begin(), x.w.structures.end(), [&](const Structure& s) { return s.kind == StructureKind::Mine && s.owner == id; }); };
    REQUIRE(x.until(6, [&] { return mines() >= 3; }));
    const float before = glm::length(x.w.actors[id].core.pos - x.pos());
    x.run(2);
    CHECK(glm::length(x.w.actors[id].core.pos - x.pos()) > before + 3);
    CHECK(mines() >= 3 && x.lost == 0); // nobody has walked into them
    bool pressed = false;
    int t = 0;
    vec2 at{0}; // the closest one
    float closest = 1e9f;
    for (const Structure& s : x.w.structures)
        if (s.kind == StructureKind::Mine && glm::length(s.box.pos - x.pos()) < closest) at = s.box.pos, closest = glm::length(at - x.pos());
    CHECK(closest > testData().mineType(spell({Element::Shield, Element::Arcane})).triggerRadius);
    x.play = [&](Fight& f) { // from afar
        InputCmd in;
        in.aim = at;
        if (closest > testData().area.radius - 0.5f) in.buttons = BtnMove;
        else if (!pressed) in.presses[in.pressCount++] = Element::Earth, pressed = true; // a blast around oneself reaches further than a mine does
        else if (++t < 10) in.buttons = BtnSelf;
        closest = glm::length(at - f.pos());
        return in;
    };
    x.run(1.2f);
    CHECK(x.seen[EventType::MineBlast] >= 1);
}

// ---------------------------------------------------------------- the Lich

TEST(night_the_lich_raises_others_unless_it_is_hurt) {
    for (bool hurt : {false, true}) {
        Fight x(field(), {-9, 0});
        const u8 id = x.add(Foe::Lich, {9, 0});
        REQUIRE(x.until(30, [&] { return (x.w.actors[id].state & FoeRaising) != 0; }));
        const vec2 at = x.w.actors[id].core.pos;
        x.run(0.8f);
        CHECK(glm::length(x.w.actors[id].core.pos - at) < 0.7f); // stands still
        if (hurt) x.w.damage(id, x.me, x.w.maxHealth(id) * 0.13f);
        x.run(testData().night.raiseTime);
        CHECK((x.seen[EventType::Rising] > 0) == !hurt);
        if (hurt) continue;
        x.run(testData().night.rise + 0.5f);
        CHECK(Foes::up(x.w) == 1 + testData().night.raise.one);
    }
}
TEST(night_the_lich_gets_angrier_as_often_as_the_wave_says) {
    for (int phases : {1, 2, 3}) {
        Fight x(field());
        x.phases = phases;
        const u8 id = x.add(Foe::Lich, {8, 0});
        std::set<Magick> used;
        for (float share : {1.f, 0.6f, 0.3f}) {
            for (int i = 0; i < 40 * kTickRate; ++i) {
                x.w.actors[id].health = x.w.maxHealth(id) * share;
                x.step();
                for (const GameEvent& e : x.last)
                    if (e.type == EventType::MagickCast && e.actor == id) used.insert(Magick(e.value));
            }
            CHECK(used.contains(Magick::Blizzard) == (share < 0.7f && phases >= 2));
            CHECK(used.contains(Magick::Vortex) == (share < 0.35f && phases >= 3));
        }
        CHECK(x.seen[EventType::FoePhase] == phases - 1);
        CHECK(used.contains(Magick::Teleport));
    }
}
TEST(night_the_lich_cannot_be_thrown_over_an_edge) {
    Arena a = field();
    a.gaps.push_back({{true, {{0, 0}, 0, {3, 3}}}, GapFill::Void});
    Obstacle o;
    o.isCircle = o.low = o.gap = true;
    o.radius = 3;
    o.box = {{0, 0}, 0, {3, 3}};
    a.obstacles.push_back(o);
    for (Foe f : {Foe::Lich, Foe::Thrower}) {
        World w(testData(), a);
        const u8 id = w.addFoe(f);
        w.spawn(id, {{4, 0}, 0});
        w.actors[id].core.push = {-18, 0};
        for (int i = 0; i < 60; ++i) {
            InputCmd in;
            in.aim = w.actors[id].core.pos + vec2(1, 0);
            w.applyInput(id, in);
            w.step();
        }
        CHECK(w.actors[id].core.alive == (f == Foe::Lich));
    }
}
TEST(night_what_a_lich_has_raised_falls_with_it) {
    const Arena a = loadMap("ruined_chapel");
    Match m(testData(), a, Mode::LongNight, {}, {{0, 0}}, 1);
    m.round = 5; // the wave of the Lich
    while (m.phase != Phase::Playing) m.tick();
    auto lich = [&]() -> Actor* {
        for (Actor& x : m.world.actors)
            if (x.used && x.core.alive && x.foe == Foe::Lich) return &x;
        return nullptr;
    };
    auto raised = [&] { return std::count_if(m.world.actors.begin(), m.world.actors.end(), [](const Actor& x) { return x.used && x.core.alive && x.raised; }); };
    for (int i = 0; i < 40 * kTickRate && raised() == 0; ++i) m.world.actors[0].protect = 1, m.tick();
    REQUIRE(lich() && raised() > 0 && m.phase == Phase::Playing);
    lich()->health = 1;
    m.world.damage(u8(lich() - m.world.actors.data()), 0, 5);
    m.tick();
    m.tick();
    CHECK(raised() == 0 && m.phase == Phase::RoundEnd);
}

// ---------------------------------------------------------------- the waves

TEST(night_there_are_never_more_than_eight_and_the_group_decides_how_many_come) {
    const auto& n = testData().night;
    CHECK(n.waves.size() == 10 && n.waves[4].foes[size_t(Foe::Lich)].one == 1 && n.waves[9].foes[size_t(Foe::Lich)].one == 1 && n.waves[4].phases == 1 && n.waves[9].phases == 3);
    int before = 0;
    for (int wizards : {1, 2, 4, 8}) {
        int all = 0;
        for (const auto& w : n.waves)
            for (const auto& h : w.foes) all += h.with(wizards);
        CHECK(all > before);
        before = all;
    }
    for (int wizards : {1, 3, 8}) {
        int most = 0, last = 0;
        const NightRun r = night(wizards, BotLevel::Normal, u32(wizards), [&](Match& m) {
            int up = Foes::up(m.world);
            most = std::max(most, up);
            if (m.phase == Phase::Playing && m.roundTime < 0.1f) last = m.foesLeft;
            if (m.phase == Phase::Playing) CHECK(m.foesLeft >= up && m.foesLeft <= 2 * std::max(last, 1) + 8); // the restless dead get up once more
            if (m.phase == Phase::RoundEnd) CHECK(m.foesLeft == 0 && up == 0);
        });
        CHECK(r.over && r.most <= kMaxDummies && most <= kMaxDummies);
        if (wizards == 8) CHECK(most >= 6);
    }
}
TEST(night_the_fallen_return_with_full_health_when_the_wave_is_over) {
    const Arena a = loadMap("ruined_chapel");
    Match m(testData(), a, Mode::LongNight, {}, {{0, 0}, {1, 1}}, 4);
    while (m.phase != Phase::Playing) m.tick();
    CHECK(m.world.actors[1].team == 0 && m.round == 1 && m.foesLeft == testData().night.waves[0].foes[1].with(2));
    m.world.actors[0].protect = m.world.actors[1].protect = 0;
    m.world.damage(1, kNoActor, 1000);
    m.world.actors[0].health = 40;
    for (int i = 0; i < 5 * kTickRate; ++i) m.world.actors[0].protect = 1, m.tick();
    CHECK(!m.world.actors[1].core.alive && m.phase == Phase::Playing); // nobody returns while it is fought
    m.addPlayer(2, 1);                                                  // whoever joins now waits too
    CHECK(!m.world.actors[2].core.alive && m.world.actors[2].team == 0);
    for (int i = 0; i < 120 * kTickRate && m.phase == Phase::Playing; ++i) {
        for (u8 k = kMaxPlayers; k < kMaxActors; ++k) m.world.damage(k, 0, 1000);
        m.world.actors[0].protect = 1;
        m.tick();
    }
    REQUIRE(m.phase == Phase::RoundEnd);
    CHECK(m.timer > testData().night.pause - 0.1f && m.world.friendlyPhase);
    for (u8 k = 0; k < 3; ++k) CHECK(m.world.actors[k].core.alive && m.world.actors[k].health == 100);
    m.addPlayer(3, 0); // in the pause nobody has to wait
    CHECK(m.world.actors[3].core.alive);
    while (m.phase == Phase::RoundEnd) m.tick();
    CHECK(m.round == 2 && m.phase == Phase::Playing && !m.world.friendlyPhase);
}
TEST(night_it_ends_when_all_are_down_and_goes_on_after_the_last_wave_that_is_written_down) {
    const Arena a = loadMap("ruined_chapel");
    {
        Match m(testData(), a, Mode::LongNight, {}, {{0, 0}, {1, 0}}, 2);
        while (m.phase != Phase::Playing) m.tick();
        m.world.actors[0].protect = m.world.actors[1].protect = 0;
        m.world.damage(0, kNoActor, 1000);
        m.tick();
        CHECK(m.phase == Phase::Playing);
        m.leaveField(1); // the connection of the last one standing is lost
        m.tick();
        CHECK(m.phase == Phase::MatchEnd && m.winner == 1 && m.record.end == MatchEnd::Score && m.round == 1);
    }
    Match m(testData(), a, Mode::LongNight, {}, {{0, 0}}, 2);
    m.round = 10;
    while (m.phase != Phase::Playing) m.tick();
    std::set<Twist> twists;
    for (int i = 0; i < 400 * 60 * kTickRate && m.round < 40; ++i) { // whoever climbs out falls at once
        for (u8 k = kMaxPlayers; k < kMaxActors; ++k) m.world.damage(k, 0, 1e9f);
        m.world.actors[0].protect = 1;
        const Phase before = m.phase;
        m.tick();
        if (m.phase == Phase::RoundEnd) {
            m.timer = 0;
            CHECK(m.world.sight == 0 && m.foesLeft == 0);
            CHECK(std::none_of(m.world.structures.begin(), m.world.structures.end(), [](const Structure& s) { return s.owner == kNoActor || s.kind == StructureKind::Bomb; }));
        }
        if (before == Phase::RoundEnd && m.phase == Phase::Playing) twists.insert(m.twist());
        m.world.events.clear();
    }
    CHECK(m.round == 40 && m.phase != Phase::MatchEnd && m.felled > 200);
    CHECK(int(twists.size()) == int(Twist::Count)); // every kind, and waves without one
}
TEST(night_it_only_gets_harder_and_warnings_stay_readable) {
    const GameData& gd = testData();
    for (int wizards : {1, 4, 8}) {
        NightWave before = Night::waveAt(gd, 10, wizards);
        for (int wave = 11; wave < 80; ++wave) {
            const NightWave v = Night::waveAt(gd, wave, wizards);
            CHECK(v.power.health > before.power.health && v.power.damage > before.power.damage && v.power.speed >= before.power.speed && v.power.pause <= before.power.pause && v.atOnce >= before.atOnce);
            CHECK(v.all() >= 1 && v.all() <= gd.night.endless.most && v.atOnce <= kMaxDummies && v.power.warning >= gd.night.endless.warningLeast);
            CHECK((v.foes[size_t(Foe::Lich)] > 0) == Night::lichComes(gd, wave) && Night::lichComes(gd, wave) == (wave % 5 == 0));
            before = v;
        }
        CHECK(Night::waveAt(gd, 33, wizards).all() > Night::waveAt(gd, 13, wizards).all() || Night::waveAt(gd, 13, wizards).all() == gd.night.endless.most);
    }
    // Special waves: every kind once before one comes again, never with a Lich, never two of a kind in a row
    for (u32 seed = 1; seed < 40; ++seed) {
        const Night n(seed);
        std::vector<Twist> all;
        for (int wave = 1; wave < 100; ++wave)
            if (const Twist t = n.twist(gd, wave); t != Twist::None) {
                CHECK(wave >= gd.night.twists.from && !Night::lichComes(gd, wave));
                all.push_back(t);
            }
        REQUIRE(all.size() >= 25);
        CHECK(std::set<Twist>(all.begin(), all.begin() + 5).size() == 5 && std::set<Twist>(all.begin() + 5, all.begin() + 10).size() == 5);
        for (size_t i = 1; i < all.size(); ++i) CHECK(all[i] != all[i - 1]);
    }
    // At the strongest: whatever they cast can still be read
    Fight x(field());
    for (Foe f : {Foe::Thrower, Foe::Rusher, Foe::Frostbinder}) {
        const u8 id = x.add(f, {6, float(int(f)) * 2 - 4});
        x.w.actors[id].power.warning = 0.6f;
    }
    x.run(20);
    for (u8 id = kMaxPlayers; id < kMaxPlayers + 3; ++id) CHECK(x.foes.mind(id).shown >= 0.49f);
}
TEST(night_every_group_reaches_some_waves_and_falls_in_the_end) {
    for (int wizards : {1, 2, 4, 8}) {
        float waves[3]{}, longest = 0, wave = 0;
        for (BotLevel l : {BotLevel::Easy, BotLevel::Normal, BotLevel::Hard})
            for (u32 seed = 1; seed <= 6; ++seed) {
                const NightRun r = night(wizards, l, seed * 7);
                CHECK(r.over && r.felled > 0);
                waves[int(l) - 1] += float(r.wave) / 6;
                longest = std::max(longest, r.seconds);
                for (float s : r.waves) wave = std::max(wave, s);
            }
        std::printf("    %d wizards: wave reached %.1f easy, %.1f normal, %.1f hard. Longest night %.0f s, longest wave %.0f s\n", wizards, waves[0], waves[1], waves[2], longest, wave);
        CHECK(waves[0] >= 2.5f && waves[0] < waves[2] && waves[2] >= 7 && waves[2] < 40);
    }
}

// ---------------------------------------------------------------- champions, helpers, and how they aim

TEST(night_a_champion_is_stronger_and_blows_up_when_it_falls) {
    const GameData& gd = testData();
    for (Element e : {Element::Fire, Element::Cold, Element::Lightning, Element::Arcane, Element::Steam}) {
        Fight x(field());
        const u8 id = x.w.addFoe(Foe::Thrower, gd.night.endless.championHealth, kNoActor, e), other = x.w.addFoe(Foe::Thrower);
        x.w.spawn(id, {{3, 0}, 0});
        x.w.spawn(other, {{12, 0}, 0});
        CHECK(x.w.actors[id].size > x.w.actors[other].size);
        World::Payload p;
        p.mag[size_t(e)] = 1;
        x.w.hit(id, x.me, p, 1, {1, 0}, 0);
        x.w.hit(other, x.me, p, 1, {1, 0}, 0);
        CHECK(x.w.maxHealth(id) - x.w.actors[id].health < 0.5f * (x.w.maxHealth(other) - x.w.actors[other].health)); // its own element hardly harms it
        x.w.actors[id].core.pos = {1, 0};
        x.w.removeActor(other);
        x.w.damage(id, x.me, 1e6f);
        x.lost = 0;
        x.run(gd.night.endless.championFuse * 0.7f);
        CHECK(x.lost == 0 && std::any_of(x.w.structures.begin(), x.w.structures.end(), [](const Structure& s) { return s.kind == StructureKind::Bomb; })); // time to run
        x.run(gd.night.endless.championFuse * 0.5f);
        CHECK(x.lost > 0 && x.seen[EventType::MineBlast] == 1);
    }
    Fight x(field()); // one that just crumbles does not
    const u8 id = x.w.addFoe(Foe::Thrower, 1, kNoActor, Element::Fire);
    x.w.spawn(id, {{1, 0}, 0});
    x.w.crumble(id);
    x.run(2);
    CHECK(x.seen[EventType::MineBlast] == 0);
}
TEST(night_the_ground_burns_on_after_the_body_of_a_champion_is_gone) {
    const GameData& gd = testData();
    const Arena a = loadMap("ruined_chapel");
    for (Element e : {Element::Fire, Element::Steam}) {
        Match m(gd, a, Mode::LongNight, {}, {{0, 0}}, 4);
        while (m.phase != Phase::Playing) m.tick();
        const u8 id = m.world.addFoe(Foe::Thrower, 1, kNoActor, e);
        REQUIRE(id != kNoActor);
        m.world.spawn(id, {a.graves[0], 0});
        m.world.actors[id].protect = 0;
        m.world.damage(id, 0, 1e6f);
        auto run = [&](float seconds) {
            for (int i = 0; i < int(seconds * kTickRate); ++i) m.world.actors[0].protect = 1, m.tick();
            REQUIRE(m.phase == Phase::Playing);
            return std::count_if(m.world.structures.begin(), m.world.structures.end(), [](const Structure& s) { return s.kind == StructureKind::Field; });
        };
        ElementSet spell;
        spell.add(Element::Arcane), spell.add(e);
        const float lasts = gd.mineType(spell).fieldDuration;
        CHECK(run(gd.night.endless.championFuse + 0.2f) == 1);
        CHECK(run(lasts - 0.6f) == 1);
        CHECK(run(0.8f) == 0);
    }
}
TEST(night_their_blows_get_harder_but_not_against_each_other) {
    auto rock = [](u8 victimSlot, float damage) {
        Fight x(field());
        const u8 by = x.add(Foe::Thrower, {5, 0}), friend_ = x.add(Foe::Thrower, {5, 5});
        x.w.actors[by].power.damage = damage;
        const u8 id = victimSlot ? friend_ : x.me;
        const float before = x.w.actors[id].health;
        World::Payload p;
        p.mag[size_t(Element::Arcane)] = 1;
        x.w.hit(id, by, p, 1, {1, 0}, 0);
        return before - x.w.actors[id].health;
    };
    CHECK(std::abs(rock(0, 2) - 2 * rock(0, 1)) < 0.01f && rock(0, 1) > 5);
    CHECK(std::abs(rock(1, 2) - rock(1, 1)) < 0.01f);
}
TEST(night_menders_heal_the_others_until_something_stops_the_beam) {
    float healed[2];
    for (bool wall : {false, true}) {
        Fight x(field(), {-12, 0});
        x.add(Foe::Mender, {8, 0});
        const u8 hurt = x.w.addFoe(Foe::Bulwark); // without a mind of its own
        x.w.spawn(hurt, {{2, 0}, kPi});
        x.w.actors[hurt].health = 20;
        if (wall) x.w.structures.push_back({900, x.me, StructureKind::SolidWall, spell({Element::Earth}), {{4, 0}, kPi / 2, {2.3f, 0.4f}}, 1e9f, 1000});
        x.run(6);
        healed[wall] = x.w.actors[hurt].health - 20;
        if (wall) continue;
        x.run(30);
        CHECK(x.w.actors[hurt].health > 0.85f * x.w.maxHealth(hurt));
    }
    std::printf("    healed in 6 s: %.0f, behind a wall %.0f\n", healed[0], healed[1]);
    CHECK(healed[0] > 25);
}
TEST(night_the_lich_answers_what_the_wizards_do) {
    auto casts = [](std::vector<vec2> at, float seconds, float share, bool beam, const std::function<void(Fight&, u8)>& prepare = {}) { // what it casts in that time
        Fight x(field(), at[0]);
        x.phases = 3;
        const u8 id = x.w.addFoe(Foe::Lich, 40);
        x.w.spawn(id, {{0, 0}, 0});
        x.foes.add(id);
        x.w.actors[id].protect = 0;
        for (size_t i = 1; i < at.size(); ++i) {
            const u8 o = x.w.addActor(0, false);
            x.w.spawn(o, {at[i], 0});
        }
        if (prepare) prepare(x, id);
        std::map<std::string, int> all;
        x.play = [&, beam](Fight& f) {
            InputCmd in;
            in.aim = f.w.actors[id].core.pos;
            if (!beam) return in;
            if (f.self().core.cast == CastState::None && f.self().core.queue.empty()) in.presses[in.pressCount++] = Element::Arcane;
            else in.buttons = BtnCast;
            return in;
        };
        for (int i = 0; i < int(seconds * kTickRate); ++i) {
            x.w.actors[id].health = x.w.maxHealth(id) * share;
            for (u8 k = 0; k < at.size(); ++k) x.w.actors[k].health = 1000, x.w.actors[k].core.pos = at[k], x.w.actors[k].core.freeze = 0;
            if (at.size() > 1) x.w.actors[id].core.pos = {0, 0}; // stays among them
            x.step();
            for (const GameEvent& e : x.last) {
                if (e.actor != id) continue;
                if (e.type == EventType::MagickCast) ++all[std::string("magick ") + std::to_string(int(e.value))];
                if (e.type == EventType::Cast && CastKind(e.value) == CastKind::Self) ++all["burst"];
                if (e.type == EventType::Cast && CastKind(e.value) == CastKind::Structure) ++all["barrier"];
            }
        }
        return all;
    };
    auto of = [](Magick m) { return std::string("magick ") + std::to_string(int(m)); };
    auto count = [&](const std::map<std::string, int>& a, std::initializer_list<std::string> names) {
        int n = 0;
        for (const auto& s : names) if (auto it = a.find(s); it != a.end()) n += it->second;
        return n;
    };
    const auto crowd = casts({{2.5f, 0}, {-2.5f, 0.5f}, {0, 2.6f}}, 25, 1, false), alone = casts({{8, 0}}, 25, 1, false);
    const int bursts = count(crowd, {"burst", of(Magick::Earthquake), of(Magick::FrostNova)});
    std::printf("    in 25 s: %d bursts among three wizards, %d with one far away\n", bursts, count(alone, {"burst", of(Magick::Earthquake)}));
    CHECK(bursts >= 2 && count(alone, {"burst"}) == 0);
    const auto away = casts({{9, -1}, {9.5f, 0.5f}, {9, 1.5f}}, 30, 0.6f, false);
    CHECK(count(away, {of(Magick::MeteorStorm), of(Magick::Blizzard)}) >= 2);
    CHECK(count(casts({{8, 0}}, 20, 1, true), {"barrier"}) >= 1 && count(alone, {"barrier"}) == 0);
}

// ---------------------------------------------------------------- practice

TEST(night_every_enemy_can_be_placed_in_practice) {
    const Arena a = loadMap("sunken_courtyard");
    Match m(testData(), a, Mode::Sandbox, {}, {{0, 0}}, 1);
    TrainingOptions o;
    o.dummies = 2;
    auto count = [&](Foe f) { return std::count_if(m.world.actors.begin() + kMaxPlayers, m.world.actors.end(), [&](const Actor& x) { return x.used && x.foe == f; }); };
    for (Foe f : {Foe::Thrower, Foe::Frostbinder, Foe::Bulwark, Foe::Sapper, Foe::Mender, Foe::Rusher, Foe::Lich, Foe::None}) {
        o.foe = f;
        m.setTraining(o);
        CHECK(count(f) == 2 && Foes::up(m.world) == 2);
        int casts = 0;
        m.world.events.clear();
        for (int i = 0; i < 25 * kTickRate; ++i) {
            m.world.actors[0].health = 100;
            m.tick();
            for (const GameEvent& e : m.world.events) casts += e.type == EventType::Cast && e.actor >= kMaxPlayers;
            m.world.events.clear();
        }
        if ((casts > 0) != (f != Foe::None)) std::printf("    %s cast %d times\n", foeName(f), casts);
        CHECK((casts > 0) == (f != Foe::None));
        m.world.damage(8, 0, 1e6f);
        for (int i = 0; i < int((testData().sandbox.dummyRespawnDelay + 0.5f) * kTickRate); ++i) m.world.actors[0].health = 100, m.tick();
        CHECK(m.world.actors[8].core.alive); // comes back
        m.resetTraining(true);
        CHECK(Foes::up(m.world) == 2); // nothing that was raised is left
    }
}

TEST(night_the_next_lich_in_practice_starts_from_the_beginning) {
    const Arena a = loadMap("sunken_courtyard");
    Match m(testData(), a, Mode::Sandbox, {}, {{0, 0}}, 1);
    TrainingOptions o;
    o.dummies = 1;
    o.foe = Foe::Lich;
    m.setTraining(o);
    auto run = [&](float seconds) {
        for (int i = 0; i < int(seconds * kTickRate); ++i) m.world.actors[0].health = 100, m.tick();
    };
    m.world.actors[8].health = m.world.maxHealth(8) * 0.2f;
    run(1);
    CHECK(m.world.actors[8].state & (FoePhase2 | FoePhase3));
    m.world.actors[8].protect = 0;
    m.world.damage(8, 0, 1e6f);
    CHECK(!m.world.actors[8].core.alive);
    run(testData().sandbox.dummyRespawnDelay + 1);
    CHECK(m.world.actors[8].core.alive && !(m.world.actors[8].state & (FoePhase2 | FoePhase3)));
}

// ---------------------------------------------------------------- on a server

TEST(net_night_one_wizard_is_enough) {
    Lobby l(votes({"sunken_courtyard", "ruined_chapel"}, "night"), 1);
    CHECK(l.shows("ruined_chapel", Mode::LongNight) && l.first().nights);
    l.all[0]->setReady(true);
    REQUIRE(l.until(6, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing && l.all[0]->view(1).foesLeft > 0; }));
    CHECK(l.all[0]->matchInfo.mode == Mode::LongNight && l.server.match()->mode == Mode::LongNight);
    REQUIRE(l.until(6, [&] { const WorldView v = l.all[0]->view(1); return std::any_of(v.actors.begin(), v.actors.end(), [](const ActorState& a) { return a.foe == Foe::Thrower && a.most > 0; }); }));
    Match& m = *l.server.match();
    m.world.actors[0].protect = 0;
    m.world.damage(0, kNoActor, 1000);
    REQUIRE(l.until(3, [&] { return l.all[0]->view(1).phase == Phase::MatchEnd && !l.all[0]->lines.empty(); }));
    CHECK(l.all[0]->view(1).winner == 1 && l.all[0]->fought > 0);
    l.all[0]->setReady(true); // once more
    REQUIRE(l.until(8, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing && l.all[0]->view(1).round == 1; }));
    CHECK(l.server.match()->mode == Mode::LongNight);
}
TEST(net_night_is_voted_for_and_brings_its_own_map) {
    Lobby l(votes({"ruined_chapel", "sunken_courtyard", "pumpkin_hollow", "moonwell"}), 2);
    auto offers = [&](const char* id) { const auto v = l.offered(); return std::find(v.begin(), v.end(), id) != v.end(); };
    REQUIRE(l.until(2, [&] { return offers("pumpkin_hollow"); }));
    CHECK(!offers("ruined_chapel") && l.first().nights);
    l.all[0]->vote("", u8(Mode::LongNight));
    REQUIRE(l.until(2, [&] { return offers("ruined_chapel") && l.first().candidates.size() == 1; }));
    CHECK(l.shows("ruined_chapel", Mode::LongNight));
    l.all[0]->vote("", kTdm);
    REQUIRE(l.until(2, [&] { return !offers("ruined_chapel") && offers("moonwell"); }));
    l.all[0]->vote("", u8(Mode::LongNight));
    REQUIRE(l.shows("ruined_chapel", Mode::LongNight));
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(8, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing; }));
    CHECK(l.first().players[0].team == l.first().players[1].team); // on the same side, whatever they were before
    REQUIRE(l.until(2, [&] { return l.first().inMatch != 0; }));
    CHECK(l.first().players[0].team == 0 && l.first().players[1].team == 0);
    Session& late = l.add("Late"); // comes in and waits for the end of the wave
    REQUIRE(l.until(4, [&] { return late.state == S::Match; }));
    CHECK(!l.server.match()->world.actors[late.slot].core.alive && l.server.match()->world.actors[late.slot].team == 0);
    // Lost, and everybody tries again: it stays the night, although modes are voted for here
    for (u8 i = 0; i < kMaxPlayers; ++i)
        if (l.server.match()->world.actors[i].used) l.server.match()->world.actors[i].protect = 0, l.server.match()->world.damage(i, kNoActor, 1000);
    REQUIRE(l.until(3, [&] { return l.first().inMatch && l.all[0]->view(1).phase == Phase::MatchEnd; }));
    const u32 before = l.all[0]->matchInfo.matchId;
    late.setReady(true);
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(10, [&] { return l.server.match() && l.all[0]->matchInfo.matchId != before && l.server.match()->phase == Phase::Playing; }));
    CHECK(l.server.match()->mode == Mode::LongNight);
}
TEST(net_night_bots_help_and_friends_take_over) {
    ServerConfig c = votes({"ruined_chapel"}, "night");
    c.botPlaces = 3;
    Lobby l(c, 1);
    l.all[0]->setReady(true);
    REQUIRE(l.until(8, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing; }));
    const Match& m = *l.server.match();
    int bots = 0;
    for (u8 i = 0; i < kMaxPlayers; ++i) bots += m.botLevel(i) != BotLevel::None && m.world.actors[i].team == 0;
    CHECK(bots == 2);
    Session& friend_ = l.add("Friend");
    REQUIRE(l.until(4, [&] { return friend_.state == S::Match; }));
    CHECK(m.world.actors[friend_.slot].used && m.botLevel(friend_.slot) == BotLevel::None);
}
TEST(night_a_server_without_a_map_for_it_says_so) {
    std::string error;
    try {
        Server s(votes({"sunken_courtyard"}, "night"), WZ_DATA_DIR);
    } catch (const std::exception& e) {
        error = e.what();
    }
    CHECK(error.find("ruined_chapel") != std::string::npos);
}
TEST(net_night_starts_from_the_menu_alone_or_with_bots) {
    for (int wizards : {1, 4}) {
        Session s;
        Training t(s, WZ_DATA_DIR);
        t.play({wizards, BotLevel::Easy, u8(Mode::LongNight), ""}, "Me");
        const auto from = std::chrono::steady_clock::now();
        auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(); };
        while (seconds() < 8 && !(s.state == S::Match && s.view(1).foesLeft > 0)) {
            s.update(seconds());
            t.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        REQUIRE(s.state == S::Match);
        CHECK(s.matchInfo.mode == Mode::LongNight && s.matchInfo.mapId == "ruined_chapel" && int(s.roster.players.size()) == wizards);
        t.stop();
    }
}
