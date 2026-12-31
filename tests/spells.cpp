#include <array>
#include "test.hpp"
#include "match.hpp"
#include "protocol.hpp"
#include "world.hpp"
using namespace wz;
using enum Element;

static Arena emptyArena() {
    Arena a;
    a.half = {40, 40};
    return a;
}

// A small stage: wizard 0 at the origin looking towards +x, more wizards wherever needed.
struct Stage {
    Arena arena;
    World w;
    u32 seq = 0;
    explicit Stage(Arena a = emptyArena()) : arena(std::move(a)), w(testData(), arena) { add({0, 0}); }
    u8 add(vec2 pos, u8 team = 0) {
        u8 id = w.addActor(team, false);
        w.spawn(id, {pos, 0});
        w.actors[id].protect = 0;
        return id;
    }
    void tick(u8 buttons = 0, vec2 aim = {20, 0}, std::initializer_list<Element> keys = {}) {
        InputCmd in;
        in.seq = ++seq;
        in.viewTick = w.tick;
        in.aim = aim;
        in.buttons = buttons;
        for (Element e : keys) in.presses[in.pressCount++] = e;
        w.applyInput(0, in);
        for (u8 i = 1; i < kMaxPlayers; ++i) { // everyone else stands still, but can be pushed
            InputCmd idle;
            idle.aim = w.actors[i].core.pos;
            w.applyInput(i, idle);
        }
        w.step();
    }
    void run(float seconds, u8 buttons = 0, vec2 aim = {20, 0}) {
        for (int i = 0; i < int(seconds * kTickRate + 0.5f); ++i) tick(buttons, aim);
    }
    void queue(std::initializer_list<Element> keys) { tick(0, {20, 0}, keys); }
    Actor& a(u8 id) { return w.actors[id]; }
};
static float hp() { return testData().wizard.health; }

TEST(rock_hits_and_charge_adds_damage_and_knockback) {
    float loss[2], moved[2];
    for (int charged = 0; charged < 2; ++charged) {
        Stage s;
        u8 t = s.add({8, 0});
        s.queue({Earth});
        s.run(charged ? 1.2f : 0.05f, BtnCast);
        CHECK(s.a(0).core.cast == CastState::Charging);
        s.run(1.0f);
        loss[charged] = hp() - s.a(t).health;
        moved[charged] = s.a(t).core.pos.x - 8;
    }
    CHECK(loss[0] > 5);
    CHECK(loss[1] > loss[0] * 1.5f);
    CHECK(moved[0] < 0.1f);
    CHECK(moved[1] > 1.0f);
}
TEST(ice_is_a_spread_that_hits_harder_up_close) {
    float loss[2];
    for (int far = 0; far < 2; ++far) {
        Stage s;
        u8 t = s.add({far ? 9.f : 2.f, 0});
        s.queue({Water, Cold});
        s.run(0.05f, BtnCast);
        CHECK(s.w.projectiles.empty());
        s.tick();
        CHECK(int(s.w.projectiles.size()) >= testData().shards.count - 1);
        s.run(1);
        loss[far] = hp() - s.a(t).health;
    }
    CHECK(loss[0] > loss[1]);
    CHECK(loss[1] > 0);
}
TEST(ice_with_other_elements_is_no_stronger_than_the_hardest_rock) { // each of the five shards carries the others: lightning and arcane once took 106
    const GameData& gd = testData();
    auto most = [&](std::initializer_list<Element> keys, float charge) { // right in front of the victim, so that all of them hit
        Stage s;
        const u8 t = s.add({1.7f, 0});
        s.a(t).health = 1000;
        s.queue(keys);
        s.run(charge, BtnCast);
        s.run(0.5f);
        return 1000 - s.a(t).health;
    };
    const float rock = most({Earth, Earth, Earth}, gd.rock.chargeTime + 0.1f), full = gd.shards.chargeTime + 0.1f;
    const float ice = most({Water, Cold, Lightning, Arcane}, full), plain = most({Water, Cold}, full), tap = most({Water, Cold, Lightning, Arcane}, 0.03f);
    std::printf("    rock %.0f, ice with lightning and arcane %.0f (tapped %.0f), only ice %.0f\n", rock, ice, tap, plain);
    CHECK(ice > plain * 1.3f && ice < rock * 1.15f && tap < ice * 0.5f);
}
TEST(other_elements_in_ice_do_the_same_however_many_shards_there_are) {
    const GameData& gd = testData();
    for (Element e : {Lightning, Arcane, Cold, Fire}) {
        float extra[2];
        for (int ice = 1; ice <= 2; ++ice) {
            float loss[2];
            for (int with = 0; with < 2; ++with) {
                Stage s;
                const u8 t = s.add({1.6f, 0});
                s.tick();
                for (int i = 0; i < ice; ++i) s.a(0).core.queue.add(Ice);
                if (with) s.a(0).core.queue.add(e);
                s.a(t).health = 1000;
                s.run(gd.shards.chargeTime + 0.1f, BtnCast);
                for (int i = 0; i < 20; ++i) s.tick(), s.a(t).burn = 0;
                loss[with] = 1000 - s.a(t).health;
            }
            extra[ice - 1] = loss[1] - loss[0];
        }
        CHECK(extra[0] > 5 && std::abs(extra[0] - extra[1]) < 0.5f);
    }
}
TEST(ice_never_breaks_a_wall_and_nobody_behind_it_is_hurt) {
    for (int volley = 0; volley < 2; ++volley) {
        Stage s;
        const u8 t = s.add({6, 0});
        const float full = testData().solidWall.health;
        s.w.structures.push_back({99, 1, StructureKind::SolidWall, {}, {{4, 0}, kPi / 2, {2.3f, 0.4f}}, full, 100});
        for (int i = 0; i < 3; ++i) {
            if (volley) s.queue({Water, Cold, Lightning, Arcane});
            else s.queue({Water, Cold, Water, Cold, Water, Cold});
            s.run(testData().shards.chargeTime + 0.1f, BtnCast);
            s.run(1);
        }
        REQUIRE(s.w.structures.size() == 1);
        CHECK(s.w.structures[0].health == full && s.a(t).health == hp());
    }
}
TEST(beam_is_sustained_and_stopped_by_barriers) {
    Stage s;
    u8 t = s.add({8, 0}), behind = s.add({12, 0});
    s.queue({Arcane});
    s.run(1, BtnCast);
    CHECK(hp() - s.a(t).health > 10);
    CHECK(s.a(behind).health == hp()); // the first target blocks it
    s.w.structures.push_back({99, 1, StructureKind::Barrier, {}, {{4, 0}, kPi / 2, {2, 0.2f}}, 1000, 10});
    float before = s.a(t).health;
    s.run(0.5f, BtnCast);
    CHECK(s.a(t).health == before);
    CHECK(s.w.structures[0].health < 1000);
}
static void barrier(World& w, vec2 pos, float angle, u8 owner, float half = 2) {
    w.structures.push_back({u16(200 + w.structures.size()), owner, StructureKind::Barrier, {}, {pos, angle, {half, 0.18f}}, 1000, 30});
}
static float legLength(const std::vector<BeamLeg>& p) {
    float l = 0;
    for (const BeamLeg& g : p) l += glm::length(g.to - g.from);
    return l;
}
TEST(beam_reflects_by_angle_and_keeps_its_total_length) {
    const GameData& gd = testData();
    Arena arena = emptyArena();
    std::vector<BeamWall> walls{{{{5, 0}, kPi / 4, {2, 0.18f}}, true, 3}}; // turned by 45 degrees: sends +x to +z
    auto path = traceBeam({0, 0}, {1, 0}, 0, gd, arena, walls, {});
    CHECK(path.size() == 2);
    CHECK(path[0].bounces && path[0].wall == 0 && path[0].mirrorOwner == kNoActor);
    CHECK(path[1].mirrorOwner == 3 && !path[1].bounces);
    vec2 out = glm::normalize(path[1].to - path[1].from);
    CHECK(std::abs(out.x) < 1e-3f && out.y > 0.999f);
    CHECK(std::abs(legLength(path) - gd.beam.range) < 0.01f);
    walls[0].mirror = false; // elemental walls only stop it
    CHECK(traceBeam({0, 0}, {1, 0}, 0, gd, arena, walls, {}).size() == 1);
}
TEST(beam_reflects_three_times_at_most) {
    std::vector<BeamWall> walls{{{{0, 2}, 0, {30, 0.18f}}, true, 1}, {{{0, -2}, 0, {30, 0.18f}}, true, 1}}; // a corridor of barriers
    auto path = traceBeam({0, 0}, glm::normalize(vec2(1, 2)), 0, testData(), emptyArena(), walls, {});
    CHECK(int(path.size()) == testData().beam.maxReflections + 1);
    CHECK(!path.back().bounces && path.back().wall >= 0);
}
TEST(reflected_beam_hits_around_the_corner_and_counts_for_the_barrier) {
    Stage s;
    u8 v = s.add({5, 6}, 1), owner = s.add({-10, 0}, 0);
    barrier(s.w, {5, 0}, kPi / 4, owner);
    s.queue({Arcane, Fire});
    s.run(0.5f, BtnCast);
    CHECK(s.a(v).health < hp() - 5);
    CHECK(s.a(v).burn > 0); // keeps its elements
    CHECK(s.a(v).lastHitBy == owner);
    CHECK(s.w.structures[0].health < 1000); // still wears the barrier down
}
TEST(life_beam_reflects_and_heals) {
    Stage s;
    u8 v = s.add({5, 6}, 1);
    s.a(v).health = 40;
    barrier(s.w, {5, 0}, kPi / 4, 0);
    s.queue({Life});
    s.run(0.5f, BtnCast);
    CHECK(s.a(v).health > 42);
}
TEST(own_reflected_beam_hits_the_caster_as_a_self_kill) {
    Stage s;
    u8 owner = s.add({-10, 5}, 1);
    barrier(s.w, {4, 0}, kPi / 2, owner);
    s.a(0).health = 1;
    s.queue({Arcane});
    s.run(0.5f, BtnCast);
    CHECK(!s.a(0).core.alive);
    CHECK(s.w.deaths.size() == 1 && s.w.deaths[0].killer == 0);
}
TEST(credit_for_reflected_beams) {
    // caster 0; the barrier belongs to the victim, to an ally of the victim, or to an ally of both
    struct Case { u8 victimTeam, ownerTeam; bool ownBarrier; u8 killer; };
    for (Case c : {Case{1, 1, true, 0}, Case{1, 1, false, 0}, Case{1, 0, false, 2}, Case{0, 1, false, 2}, Case{0, 0, false, 0}}) {
        Stage s;
        s.w.teams = true;
        u8 v = s.add({5, 6}, c.victimTeam), owner = s.add({-10, 0}, c.ownerTeam);
        barrier(s.w, {5, 0}, kPi / 4, c.ownBarrier ? v : owner);
        s.a(v).health = 1;
        s.queue({Arcane});
        s.run(0.5f, BtnCast);
        CHECK(s.w.deaths.size() == 1);
        CHECK(s.w.deaths[0].killer == c.killer && s.w.deaths[0].reflected);
    }
}
TEST(beam_ends_after_its_maximum_duration) {
    Stage s;
    s.queue({Arcane});
    s.run(testData().beam.maxDuration + 0.1f, BtnCast);
    CHECK(s.a(0).core.cast == CastState::None);
}
TEST(life_beam_heals_others) {
    Stage s;
    u8 t = s.add({6, 0}, 1);
    s.a(t).health = 40;
    s.queue({Life});
    s.run(1, BtnCast);
    CHECK(s.a(t).health > 50);
}
TEST(lightning_jumps_and_hurts_wet_targets_more) {
    Stage s;
    u8 a = s.add({6, 0}), b = s.add({9, 3}), c = s.add({6, -20});
    s.queue({Lightning});
    s.tick(BtnCast);
    float dry = hp() - s.a(a).health;
    CHECK(dry > 5);
    CHECK(s.a(b).health < hp());
    CHECK(s.a(b).health > s.a(a).health); // weaker after the jump
    CHECK(s.a(c).health == hp());
    s.run(testData().lightning.cooldown);
    s.a(a).health = hp();
    s.a(a).wet = 5;
    s.queue({Lightning});
    s.tick(BtnCast);
    CHECK(hp() - s.a(a).health > dry * 1.3f);
}
TEST(your_own_lightning_hurts_you_like_any_other_element) {
    for (u8 button : {BtnCast, BtnSelf}) {
        float lost[2];
        for (int wet = 0; wet < 2; ++wet) {
            Stage s;
            u8 t = s.add({1.5f, 0});
            s.a(0).wet = wet ? 5.f : 0.f;
            s.queue({Lightning, Lightning});
            s.tick(button);
            lost[wet] = hp() - s.a(0).health;
            CHECK(s.a(t).health < hp());
        }
        CHECK(lost[0] == 0 && lost[1] == 0); // starts at their own body
    }
    Stage wall;
    wall.queue({Shield, Lightning});
    wall.tick(BtnCast);
    wall.run(1.5f, BtnMove);
    CHECK(wall.a(0).health < hp());
    float back[2];
    for (int with = 0; with < 2; ++with) { // the lightning in a beam that comes back
        Stage s;
        barrier(s.w, {4, 0}, kPi / 2, 0);
        if (with) s.queue({Arcane, Lightning});
        else s.queue({Arcane});
        s.run(0.5f, BtnCast);
        back[with] = hp() - s.a(0).health;
    }
    CHECK(back[0] > 1 && back[1] > back[0] * 1.5f);
}
TEST(spells_cannot_be_repeated_too_fast) {
    const auto& gd = testData();
    struct { std::initializer_list<Element> keys; u8 button; float pause; } cases[] = {
        {{Lightning}, BtnCast, gd.lightning.cooldown}, {{Shield}, BtnCast, gd.castCooldown}, {{Water}, BtnSelf, gd.self.cooldown}};
    for (auto& c : cases) {
        Stage s;
        int casts = 0;
        for (int i = 0; i < 600; ++i) { // ten seconds of hammering the button
            s.w.events.clear();
            s.w.structures.clear();
            bool type = s.a(0).core.queue.empty() && s.a(0).core.castWant <= 0;
            s.tick(i % 2 ? c.button : u8(0), {20, 0}, type ? c.keys : std::initializer_list<Element>{});
            for (const GameEvent& e : s.w.events) casts += e.type == EventType::Cast;
        }
        CHECK(casts <= int(10 / c.pause) + 1);
        CHECK(casts >= int(10 / (c.pause + 0.1f)));
    }
}
TEST(sprays_apply_statuses_and_only_reach_a_short_cone) {
    Stage s;
    u8 t = s.add({4, 0}), far = s.add({12, 0}), side = s.add({0, 4});
    s.queue({Fire});
    s.run(0.3f, BtnCast);
    CHECK(s.a(t).burn > 0);
    CHECK(s.a(far).health == hp());
    CHECK(s.a(side).health == hp());
    s.run(0.4f);
    float before = s.a(t).health;
    s.run(1);
    CHECK(s.a(t).health < before); // still burning
    s.queue({Water});
    float x = s.a(t).core.pos.x;
    s.run(0.5f, BtnCast);
    CHECK(s.a(t).burn == 0);
    CHECK(s.a(t).wet > 0);
    CHECK(s.a(t).core.pos.x > x + 0.3f); // pushed back
}
TEST(frost_builds_up_on_the_wet_until_they_freeze) {
    const auto& f = testData().frozen;
    auto hit = [](Stage& s, u8 t, Element e, float dt = 0) { s.w.hit(t, 0, s.w.payload(spell({e})), 0.1f, {1, 0}, 0, dt); };
    { // a spray: not at once, but after a while. Whoever leaves in time gets away
        Stage s;
        const u8 t = s.add({4, 0});
        s.a(t).wet = 7;
        s.queue({Cold});
        s.run(f.buildUp * 0.7f, BtnCast);
        CHECK(s.a(t).core.freeze == 0 && s.a(t).core.chill > 0 && s.a(t).frost > 0.5f && s.a(t).frost < 0.9f);
        Stage away = s;
        away.run(f.thaw - 0.2f);
        CHECK(away.a(t).frost > 0.5f); // stays for a moment
        away.run(0.3f);
        CHECK(away.a(t).frost == 0 && away.a(t).core.freeze == 0 && away.a(t).wet > 0);
        s.run(f.buildUp * 0.3f + 0.1f, BtnCast);
        CHECK(s.a(t).core.freeze > 0 && s.a(t).frost == 0);
    }
    for (float pause : {1.4f, 2.5f}) { // the second hit freezes, if it comes soon
        Stage s;
        const u8 t = s.add({4, 0});
        s.a(t).wet = 7;
        hit(s, t, Cold);
        CHECK(s.a(t).core.freeze == 0 && s.a(t).frost == f.hitShare);
        s.run(pause);
        hit(s, t, Cold);
        CHECK((s.a(t).core.freeze > 0) == (pause < f.thaw));
    }
    for (int how = 0; how < 3; ++how) { // Fire on oneself, Fire from others, and a ward against Cold
        Stage s;
        s.a(0).wet = 7;
        hit(s, 0, Cold);
        if (how == 0) s.queue({Fire}), s.tick(BtnSelf);
        else if (how == 1) hit(s, 0, Fire);
        else s.queue({Shield, Cold}), s.tick(BtnSelf);
        if (how < 2) CHECK(s.a(0).frost == 0);
        hit(s, 0, Cold);
        CHECK(s.a(0).core.freeze == 0);
    }
    Stage dry; // nothing builds up on the dry
    for (int i = 0; i < 100; ++i) hit(dry, 0, Cold, kDt), dry.tick();
    CHECK(dry.a(0).frost == 0 && dry.a(0).core.freeze == 0 && dry.a(0).core.chill > 0);
}
// Freezes wizard t, three units in front of wizard 0. how: 0 = a spray of Cold on the wet, 1 = Frost Nova, 2 = a Cold mine
static void freezeBy(Stage& s, u8 t, int how) {
    s.a(t).core.pos = {3, 0};
    s.a(t).wet = 7;
    if (how == 0) {
        s.a(t).frost = 0.99f, s.a(t).thaw = 1;
        s.w.hit(t, 0, s.w.payload(spell({Cold})), 0.1f, {1, 0}, 0, kDt);
    } else if (how == 1) {
        s.a(0).core.queue = testData().magickElements[size_t(Magick::FrostNova)];
        s.a(0).core.cooldown = 0;
        s.a(0).core.magickCd = {};
        s.tick(BtnMagick);
    } else {
        s.w.structures.push_back({99, 0, StructureKind::Mine, spell({Arcane, Cold}), {{3, 0}, 0, {0.3f, 0.3f}}, 0, 10, 5});
        s.tick();
    }
}
TEST(everything_that_freezes_does_it_by_the_same_rules) {
    const auto& f = testData().frozen;
    for (int first = 0; first < 3; ++first) {
        Stage s;
        const u8 t = s.add({3, 0});
        s.tick();
        freezeBy(s, t, first);
        CHECK(s.a(t).core.freeze > f.duration - 0.1f);
        CHECK(s.a(t).wet == 0 && s.a(t).frost == 0 && s.a(t).core.chill == 0); // nothing stays behind
        s.a(t).health = 1000;
        for (int next = 0; next < 3; ++next)
            for (bool late : {false, true}) {
                Stage again = s;
                again.run(f.duration + f.immunity + (late ? 0.1f : -0.2f));
                CHECK(again.a(t).core.freeze == 0);
                freezeBy(again, t, next);
                CHECK((again.a(t).core.freeze > 0) == late);
            }
    }
}
TEST(ice_with_cold_needs_a_second_cast_to_freeze) { // all shards of a cast are one hit, like a rock
    const GameData& gd = testData();
    for (int ice = 1; ice <= 2; ++ice) {
        Stage s;
        const u8 t = s.add({1.6f, 0});
        s.tick();
        for (int n = 0; n < 2; ++n) {
            for (int i = 0; i < ice; ++i) s.a(0).core.queue.add(Ice);
            s.a(0).core.queue.add(Cold);
            s.a(t).wet = 7;
            s.a(t).health = 1000;
            s.run(0.1f, BtnCast);
            s.run(gd.castCooldown + 0.1f);
            CHECK((s.a(t).core.freeze > 0) == (n == 1));
            if (n == 0) CHECK(std::abs(s.a(t).frost - gd.frozen.hitShare) < 0.01f);
        }
    }
}
TEST(cold_on_wet_freezes_briefly_then_immune) {
    Stage s;
    u8 t = s.add({4, 0});
    s.a(t).wet = 5;
    s.queue({Cold});
    s.run(testData().frozen.buildUp + 0.05f, BtnCast);
    CHECK(s.a(t).core.freeze > 0);
    CHECK(s.a(t).wet == 0);
    s.run(testData().frozen.duration + 0.1f);
    CHECK(s.a(t).core.freeze == 0);
    s.a(t).wet = 5;
    s.run(0.5f);
    s.queue({Cold});
    s.run(testData().frozen.buildUp + 0.1f, BtnCast);
    CHECK(s.a(t).core.freeze == 0);
    CHECK(s.a(t).core.chill > 0);
}
TEST(fire_and_cold_on_oneself_help_like_those_of_others) {
    for (Element e : {Fire, Cold, Water})
        for (bool own : {false, true}) {
            Stage s;
            s.tick();
            s.a(0).core.chill = 3;
            s.a(0).burn = e == Fire ? 0.f : 3.f;
            if (own) s.a(0).core.queue = spell({e}), s.tick(BtnSelf);
            else s.w.hit(0, kNoActor, s.w.payload(spell({e})), 0.1f, {1, 0}, 0);
            CHECK((s.a(0).core.chill == 0) == (e == Fire));
            if (e != Fire) CHECK(s.a(0).burn == 0);
            if (own) CHECK(s.a(0).burn == 0 && s.a(0).wet == 0 && s.a(0).health == hp()); // and no harm
        }
}
TEST(fire_dries_wet_targets_instead_of_burning_them) {
    Stage s;
    u8 t = s.add({4, 0});
    s.a(t).wet = 5;
    auto p = s.w.payload(spell({Fire}));
    s.w.hit(t, 0, p, 1, {1, 0}, 0);
    CHECK(s.a(t).wet == 0);
    CHECK(s.a(t).burn == 0);
    s.w.hit(t, 0, p, 1, {1, 0}, 0);
    CHECK(s.a(t).burn > 0);
}
TEST(chilled_and_frozen_wizards_are_slower) {
    float dist[3];
    for (int i = 0; i < 3; ++i) {
        Stage s;
        if (i == 1) s.a(0).core.chill = 10;
        if (i == 2) s.a(0).core.freeze = 10;
        s.run(1, BtnMove);
        dist[i] = s.a(0).core.pos.x;
    }
    CHECK(std::abs(dist[0] - testData().wizard.moveSpeed) < 0.4f);
    CHECK(dist[1] < dist[0] * 0.7f);
    CHECK(dist[2] == 0);
}
TEST(self_cast_bursts_all_around_but_not_over_the_caster) {
    Stage s;
    u8 a = s.add({3, 0}), b = s.add({-3, 0}), c = s.add({0, 9});
    s.queue({Fire});
    s.tick(BtnSelf);
    CHECK(s.a(a).health < hp());
    CHECK(s.a(b).health < hp());
    CHECK(s.a(c).health == hp());
    CHECK(s.a(0).health == hp());
}
TEST(self_cast_never_hurts_and_heals_only_the_caster) {
    const GameData& gd = testData();
    for (int life = 1; life <= 3; ++life) {
        Stage s;
        const u8 t = s.add({1.5f, 0});
        s.a(0).health = s.a(t).health = 30;
        for (int i = 0; i < life; ++i) s.queue({Life});
        s.tick(BtnSelf);
        CHECK(std::abs(s.a(0).health - 30 - gd.elements[int(Life)].heal * gd.stack(life)) < 0.01f);
        CHECK(s.a(t).health == 30);
    }
    Stage mixed;
    const u8 near_ = mixed.add({1.5f, 0});
    mixed.a(0).health = mixed.a(near_).health = 30;
    mixed.queue({Life, Fire});
    mixed.tick(BtnSelf);
    CHECK(mixed.a(0).health > 35 && mixed.a(0).burn == 0 && mixed.a(near_).health < 30 && mixed.a(near_).burn > 0);
}
TEST(self_cast_water_and_cold_put_out_the_fire_and_fire_dries) {
    for (auto keys : {std::initializer_list<Element>{Water}, {Fire}, {Life, Water}, {Life, Fire}, {Cold}}) {
        const bool out = std::count(keys.begin(), keys.end(), Water) + std::count(keys.begin(), keys.end(), Cold), fire = std::count(keys.begin(), keys.end(), Fire);
        Stage s;
        s.a(0).burn = 4, s.a(0).wet = 6;
        s.queue(keys);
        s.tick(BtnSelf);
        CHECK((s.a(0).burn == 0) == out);
        CHECK((s.a(0).wet == 0) == fire);
        Stage clean; // and neither leaves anything behind
        clean.queue(keys);
        clean.tick(BtnSelf);
        CHECK(clean.a(0).burn == 0 && clean.a(0).wet == 0 && clean.a(0).core.chill == 0 && clean.a(0).health == hp());
    }
}
TEST(self_cast_reaches_as_far_with_every_element) {
    for (auto spell : {std::initializer_list<Element>{Fire}, {Earth, Earth}, {Arcane, Fire}, {Water, Fire}, {Water, Cold}, {Lightning, Arcane}, {Water}}) {
        Stage s;
        u8 t = s.add({3, 0}), out = s.add({0, testData().area.radius + testData().wizard.radius + 0.3f});
        s.queue(spell);
        s.tick(BtnSelf);
        CHECK(s.a(t).health < hp() - 1 && s.a(0).health == hp() && s.a(out).health == hp());
    }
}
TEST(self_casts_with_shield_do_not_burst) {
    Stage s;
    u8 t = s.add({1.5f, 0});
    s.queue({Shield, Fire});
    s.tick(BtnSelf);
    CHECK(s.a(t).health == hp() && s.a(t).burn == 0);
    CHECK(s.a(0).resistMask != 0);
}
TEST(walls_stop_the_self_burst) {
    Stage s;
    u8 t = s.add({2, 0});
    s.w.structures.push_back({99, 0, StructureKind::SolidWall, {}, {{1, 0}, kPi / 2, {2, 0.05f}}, 1000, 30});
    s.queue({Fire});
    s.tick(BtnSelf);
    CHECK(s.a(t).health == hp());
}
TEST(self_shield_with_an_element_grants_resistance) {
    Stage s;
    u8 t = s.add({4, 0});
    s.queue({Shield, Fire});
    s.tick(BtnSelf);
    CHECK(s.w.structures.empty());
    CHECK(s.a(0).resistMask == 1 << int(Fire));
    auto fire = s.w.payload(spell({Fire})), arcane = s.w.payload(spell({Arcane}));
    s.w.hit(0, t, fire, 1, {1, 0}, 0);
    float fireLoss = hp() - s.a(0).health;
    CHECK(std::abs(fireLoss - testData().elements[int(Fire)].damage * (1 - testData().ward.resistance)) < 0.01f);
    CHECK(s.a(0).burn == 0);
    s.w.hit(0, t, arcane, 1, {1, 0}, 0);
    CHECK(std::abs(hp() - fireLoss - testData().elements[int(Arcane)].damage - s.a(0).health) < 0.01f);
}
TEST(shields_on_oneself_are_stronger_with_the_same_element_twice) {
    const GameData& gd = testData();
    const float half = gd.ward.resistance, full = gd.ward.resistanceTwice;
    CHECK(half < full && full < 1); // nobody is safe from anything
    struct { std::initializer_list<Element> keys; std::vector<std::pair<Element, float>> against; } wards[] = {
        {{Shield, Fire}, {{Fire, half}}},
        {{Shield, Fire, Fire}, {{Fire, full}}},
        {{Shield, Arcane, Earth}, {{Arcane, half}, {Earth, half}}},
        {{Shield, Lightning, Lightning}, {{Lightning, full}}},
        {{Shield, Water}, {{Water, half}, {Steam, half}, {Ice, half}}},
        {{Shield, Water, Water}, {{Water, full}, {Steam, half}, {Ice, half}}},
        {{Shield, Cold}, {{Cold, half}, {Ice, half}}},
        {{Shield, Cold, Cold}, {{Cold, full}, {Ice, half}}},
        {{Shield, Water, Fire}, {{Steam, full}, {Water, half}, {Fire, half}}},
        {{Shield, Water, Cold}, {{Ice, full}, {Water, half}, {Cold, half}}},
        {{Shield, Life, Fire}, {{Fire, half}}},
        {{Shield, Life, Life}, {}},
    };
    for (auto& w : wards) {
        Stage s;
        s.queue(w.keys);
        s.tick(BtnSelf);
        CHECK(s.w.structures.empty());
        for (Element e : {Water, Cold, Lightning, Arcane, Earth, Fire, Steam, Ice}) {
            auto it = std::find_if(w.against.begin(), w.against.end(), [&](auto& a) { return a.first == e; });
            const float share = it == w.against.end() ? 0.f : it->second;
            Actor& a = s.a(0);
            a.wet = a.burn = a.core.chill = 0, a.health = hp();
            s.w.hit(0, kNoActor, s.w.payload(spell({e})), 1, {1, 0}, 0);
            CHECK(std::abs(hp() - a.health - gd.elements[size_t(e)].damage * (1 - share)) < 0.01f);
            const bool left = a.wet > 0 || a.burn > 0 || a.core.chill > 0; // and nothing of it stays on them
            CHECK(left == (share <= 0 && (e == Water || e == Steam || e == Cold || e == Ice || e == Fire)));
        }
        SnapshotMsg m; // the others see which one it is
        ActorState state;
        state.resistMask = s.a(0).resistMask;
        m.actors.push_back(state);
        const auto d = encode(m);
        const auto back = decode<SnapshotMsg>(d.data(), d.size());
        REQUIRE(back && back->actors.size() == 1);
        CHECK(back->actors[0].resistMask == s.a(0).resistMask);
    }
}
TEST(plain_shield_on_oneself_is_a_barrier_all_around) {
    const GameData& gd = testData();
    Stage s;
    s.queue({Shield});
    s.tick(BtnSelf);
    CHECK(s.w.structures.size() == 8);
    for (const Structure& x : s.w.structures) CHECK(x.kind == StructureKind::Barrier && std::abs(glm::length(x.box.pos) - gd.barriers.circleRadius) < 0.01f);
    for (int k = 0; k < 24; ++k) { // no beam gets in from anywhere
        Stage b;
        b.queue({Shield});
        b.tick(BtnSelf);
        const vec2 from = dirFromAngle(float(k) * kPi / 12) * 7.f;
        const u8 foe = b.add(from, 1);
        b.a(foe).core.queue = spell({Arcane});
        b.a(foe).core.castHeld = false;
        InputCmd in;
        in.buttons = BtnCast;
        for (int i = 0; i < 90; ++i) {
            in.seq = u32(i + 1);
            b.a(foe).core.facing = angleOf(-from);
            in.aim = {0, 0};
            b.w.applyInput(foe, in);
            b.w.step();
        }
        CHECK(b.a(0).health == hp() && b.a(foe).core.castSeq > 0);
    }
}
TEST(structures_block_movement_and_break) {
    Stage s;
    s.queue({Shield, Earth});
    s.tick(BtnCast);
    CHECK(s.w.structures.size() == 5);
    s.run(1.5f, BtnMove);
    CHECK(s.a(0).core.pos.x < testData().solidWall.radius);
    s.w.structures = {s.w.structures[2]}; // the one in the middle
    s.w.structures[0].health = 5;
    s.queue({Earth});
    s.run(1, BtnCast);
    s.run(0.5f);
    CHECK(s.w.structures.empty());
}
TEST(barriers_stop_beams_and_sprays_and_nothing_else) {
    {
        Stage s;
        s.queue({Shield});
        s.tick(BtnCast);
        CHECK(s.w.structures.size() == 5 && s.w.structures[0].kind == StructureKind::Barrier);
        s.run(1.5f, BtnMove);
        CHECK(s.a(0).core.pos.x > testData().barrier.radius + 3);
    }
    {
        Stage s; // the circle does not hold anyone either
        s.queue({Shield});
        s.tick(BtnSelf);
        s.run(1.5f, BtnMove, {-20, 3});
        CHECK(glm::length(s.a(0).core.pos) > testData().barriers.circleRadius + 3);
    }
    struct { std::initializer_list<Element> keys; u8 button; bool passes; } cases[] = {
        {{Fire}, BtnCast, false}, {{Water, Fire}, BtnCast, false}, {{Lightning}, BtnCast, true}, {{Fire}, BtnSelf, true}, {{Arcane}, BtnCast, false}};
    for (auto& c : cases)
        for (u8 owner : {u8(0), u8(1)}) { // one's own as well
            Stage s;
            u8 t = s.add({4, 0});
            barrier(s.w, {2, 0}, kPi / 2, owner);
            s.queue(c.keys);
            s.run(0.3f, c.button);
            CHECK((s.a(t).health < hp()) == c.passes);
        }
}
TEST(sprays_wear_barriers_down_and_only_reach_past_their_ends) {
    const GameData& gd = testData();
    auto holds = [&](std::initializer_list<Element> keys) { // seconds until somebody behind a real one is hurt
        Stage s;
        const u8 t = s.add({4.2f, 0});
        s.w.structures.push_back({99, t, StructureKind::Barrier, {}, {{2, 0}, kPi / 2, {3, 0.18f}}, gd.barrier.health, 30});
        s.queue(keys);
        float time = 0;
        for (; time < gd.spray.maxDuration - 0.1f && s.a(t).health >= hp(); time += kDt) s.tick(BtnCast);
        return time;
    };
    const float strong = holds({Water, Fire, Water, Fire, Fire}), fire = holds({Fire, Fire, Fire});
    CHECK(strong > 1.3f && strong < 2.2f && fire > strong && fire < 2.6f);
    CHECK(holds({Fire}) > gd.spray.maxDuration - 0.2f);
    Stage s; // next to it there is no cover
    const u8 t = s.add({4, 0});
    barrier(s.w, {2, 3}, kPi / 2, t);
    s.queue({Fire});
    s.run(0.3f, BtnCast);
    CHECK(s.a(t).health < hp());
}
static Structure hotWall(vec2 at, std::initializer_list<Element> keys, u8 owner = 0, float life = 30, u32 cast = 7) {
    Structure w{};
    w.id = 99, w.owner = owner, w.kind = StructureKind::SolidWall, w.spell = spell(keys), w.box = {at, kPi / 2, {1, 0.4f}}, w.health = 100, w.life = life;
    w.cause.id = cast, w.cause.by = owner, w.cause.spell = spell(keys);
    return w;
}
TEST(elements_in_a_solid_wall_burst_out_when_it_breaks) {
    const GameData& gd = testData();
    const float r = gd.wizard.radius;
    for (bool expires : {false, true}) {
        Stage s;
        const u8 t = s.add({5.1f, 0}, 1), out = s.add({4 + 0.4f + r + gd.breaking.radius + 0.1f, 0}, 1);
        s.a(0).core.pos = {2.9f, 0};
        s.w.structures.push_back(hotWall({4, 0}, {Earth, Fire}, 0, expires ? 1.5f : 30));
        s.run(1);
        CHECK(s.a(t).health == hp() && s.a(t).burn == 0); // nothing while it stands
        s.w.events.clear();
        if (!expires) s.w.structures[0].health = 0;
        s.run(expires ? 0.6f : 0.05f);
        CHECK(s.w.structures.empty());
        CHECK(s.a(t).burn > 0 && s.a(t).health < hp() - 10 && s.a(0).burn > 0 && s.a(0).health < hp() - 10); // its owner too
        CHECK(s.a(out).health == hp() && s.a(out).burn == 0);
        CHECK(std::any_of(s.w.events.begin(), s.w.events.end(), [](const GameEvent& e) { return e.type == EventType::StructureBreak && e.flags & BreakBursts; }));
    }
    { // heals friend, enemy and oneself alike
        Stage s;
        const u8 t = s.add({5.1f, 0}, 1);
        s.a(0).core.pos = {2.9f, 0};
        s.a(0).health = s.a(t).health = 20;
        s.w.structures.push_back(hotWall({4, 0}, {Earth, Life}, 0, 0.05f));
        s.run(0.2f);
        CHECK(std::abs(s.a(t).health - 20 - gd.elements[int(Life)].heal) < 0.01f && s.a(0).health == s.a(t).health);
    }
    { // many pieces at once are one blow
        float loss[2];
        for (int n : {1, 3}) {
            Stage s;
            const u8 t = s.add({5.5f, 0}, 1);
            s.a(0).core.pos = {-20, 0};
            for (int i = 0; i < n; ++i) s.w.structures.push_back(hotWall({4, float(i) * 1.1f}, {Earth, Lightning}, 0, 0.05f));
            s.run(0.2f);
            loss[n > 1] = hp() - s.a(t).health;
        }
        CHECK(loss[0] > 10 && loss[0] == loss[1]);
    }
    { // plain stone and ice just fall apart
        for (auto keys : {std::initializer_list<Element>{Earth}, {Ice}, {Earth, Ice}}) {
            Stage s;
            s.a(0).core.pos = {2.9f, 0};
            s.w.structures.push_back(hotWall({4, 0}, keys));
            s.w.structures[0].health = 0;
            s.run(0.1f);
            CHECK(s.w.structures.empty() && s.a(0).health == hp() && s.a(0).core.chill == 0);
        }
    }
    { // and nothing bursts that is replaced
        Stage s;
        s.queue({Shield, Earth, Fire});
        s.tick(BtnCast);
        s.run(1);
        s.queue({Shield});
        s.tick(BtnCast);
        s.run(0.2f);
        CHECK(s.w.structures.size() == 5 && s.a(0).health == hp() && s.a(0).burn == 0);
    }
    Stage chain; // one can set off the next one
    chain.a(0).core.pos = {-20, 0};
    chain.w.structures.push_back(hotWall({4, 0}, {Earth, Fire}, 0, 0.05f, 7));
    chain.w.structures.push_back(hotWall({5.5f, 0}, {Earth, Arcane}, 0, 30, 8));
    chain.w.structures[1].health = 1;
    chain.run(0.2f);
    CHECK(chain.w.structures.empty());
}
TEST(only_rocks_are_hard_on_stone_and_barriers_outlast_a_beam) {
    const GameData& gd = testData();
    auto left = [&](StructureKind kind, std::initializer_list<Element> keys, float hold) { // share of its health
        Stage s;
        const bool stone = kind == StructureKind::SolidWall;
        const float full = gd.structure(kind).health;
        s.w.structures.push_back({99, 1, kind, {}, {{4, 0}, stone ? kPi / 2 : kPi / 2 - 0.4f, {2.3f, 0.3f}}, full, 100});
        s.queue(keys);
        s.run(hold, BtnCast);
        s.run(1);
        return s.w.structures.empty() ? 0.f : s.w.structures[0].health / full;
    };
    constexpr auto Wall = StructureKind::SolidWall, Mirror = StructureKind::Barrier;
    CHECK(left(Wall, {Arcane, Arcane, Arcane}, 1.2f) == 0);
    CHECK(left(Wall, {Arcane}, 2.4f) == 0);
    CHECK(left(Wall, {Fire, Fire, Fire}, 1.2f) == 0);
    CHECK(left(Wall, {Earth, Earth, Earth}, gd.rock.chargeTime + 0.1f) > 0.3f); // the hardest rock there is
    CHECK(left(Mirror, {Arcane, Arcane, Arcane}, gd.beam.maxDuration) > 0.1f);
}
TEST(healing_outlasts_a_weak_beam_but_no_strong_one) {
    const GameData& gd = testData();
    struct { std::initializer_list<Element> keys; float worst; } attacks[] = {{{Arcane}, 61}, {{Arcane, Fire}, 24}, {{Arcane, Arcane, Arcane}, 9}}; // the first one may be outlasted for ever
    struct How { const char* name; std::vector<std::vector<Element>> spells; u8 button; bool steps; }; // steps: onto the mines
    const How ways[] = {{"Life", {{Life}}, BtnSelf, false}, {"Life x2", {{Life, Life}}, BtnSelf, false}, {"Life x3", {{Life, Life, Life}}, BtnSelf, false},
                        {"heal shield and Life x3", {{Shield, Life, Life}, {Life, Life, Life}, {Life, Life, Life}, {Life, Life, Life}, {Life, Life, Life}}, BtnSelf, false},
                        {"heal shield alone", {{Shield, Life, Life}}, BtnSelf, false},
                        {"Life walls", {{Shield, Earth, Life}}, BtnCast, false}, {"Life mines", {{Shield, Life}}, BtnCast, true}, {"Life mines x2", {{Shield, Life, Life}}, BtnCast, true}};
    for (auto& attack : attacks) // the caster holds a beam, the victim heals as often as it can
        for (const How& how : ways) {
            Stage s;
            const u8 v = s.add({5, 0}, 1);
            float t = 0;
            size_t next = 0;
            int typed = 0;
            for (; t < 60 && s.a(v).core.alive; t += kDt) {
                const auto p = s.w.payload(spell(attack.keys));
                s.w.hit(v, 0, p, gd.beam.damageScale, {1, 0}, 0, kDt);
                InputCmd in;
                in.seq = u32(t / kDt) + 1000;
                const auto& keys = how.spells[next % how.spells.size()];
                in.aim = s.a(v).core.pos + dirFromAngle(t * 2) * 3.f; // in turns to all sides, where the mines are
                if (how.steps) in.buttons = BtnMove;
                const int step = int(t / kDt) % 6; // ten keys per second
                if (step == 0 && typed < int(keys.size())) in.presses[in.pressCount++] = keys[size_t(typed++)];
                else if (step == 3 && typed == int(keys.size())) in.buttons |= how.button;
                const u32 before = s.a(v).core.castSeq;
                s.w.applyInput(v, in);
                if (s.a(v).core.castSeq != before) ++next, typed = 0;
                s.w.step();
            }
            if (t >= attack.worst) std::printf("    %s lasts %.0f s against Arcane %d\n", how.name, t, int(attack.keys.size()));
            if (!how.steps) CHECK(t < attack.worst); // five mines heal five times at once: whoever keeps stepping on them outlasts any beam
            CHECK(next > 0);
        }
    // A beam of Life that comes back heals like any other
    Stage s;
    barrier(s.w, {4, 0}, kPi / 2, 0);
    s.a(0).health = 10;
    s.queue({Life});
    s.run(1, BtnCast);
    CHECK(s.a(0).health > 14 && std::abs(s.a(0).health - 10 - gd.elements[int(Life)].heal * gd.beam.healScale) < 1.5f);
    // Healing again and again is worth the same every time, and as much as from somebody else
    float worth[2];
    for (float& w : worth) {
        s.run(2);
        s.a(0).health = 20;
        s.queue({Life, Life, Life});
        s.tick(BtnSelf);
        w = s.a(0).health - 20;
    }
    CHECK(worth[0] == worth[1]);
    s.a(0).health = 20;
    s.w.hit(0, s.add({5, 5}), s.w.payload(spell({Life})), 1, {1, 0}, 0);
    CHECK(std::abs(s.a(0).health - 20 - gd.elements[int(Life)].heal) < 0.1f);
}
TEST(heal_shield_heals_bit_by_bit) {
    const auto& gd = testData();
    float healed[2];
    for (int two = 0; two < 2; ++two) {
        Stage s;
        u8 t = s.add({9, 9});
        s.a(0).health = 20;
        if (two) s.queue({Shield, Life, Life});
        else s.queue({Shield, Life});
        s.tick(BtnSelf);
        CHECK(s.a(0).health < 21); // not at once
        s.w.damage(0, t, 5);
        CHECK(s.a(0).health < 16);
        s.run(gd.ward.healDuration / 2);
        float half = s.a(0).health - 15;
        s.run(gd.ward.healDuration / 2 + 1);
        healed[two] = s.a(0).health - 15;
        CHECK(std::abs(half - healed[two] / 2) < 1);
        CHECK(s.a(0).regenTime == 0);
    }
    CHECK(std::abs(healed[0] - gd.elements[int(Life)].heal * gd.ward.healPerSecondScale * gd.ward.healDuration) < 0.5f && healed[0] > 12);
    CHECK(healed[1] > healed[0] * 1.6f);

    Stage both; // a third element still gives its resistance
    both.a(0).health = 50;
    both.queue({Shield, Life, Fire});
    both.tick(BtnSelf);
    both.run(1);
    CHECK(both.a(0).resistMask == 1 << int(Fire));
    CHECK(both.a(0).health > 51.5f);
    both.w.damage(0, kNoActor, 500);
    CHECK(!both.a(0).core.alive && both.a(0).regenTime == 0);
}
TEST(beams_need_about_two_and_a_half_seconds_and_heal_as_much_as_ever) {
    auto seconds = [](std::initializer_list<Element> keys, float wet) {
        Stage s;
        u8 t = s.add({8, 0});
        s.queue(keys);
        for (int i = 1; i < 60 * 9; ++i) {
            if (s.a(0).core.cast == CastState::None && i > 20) s.queue(keys);
            if (wet > 0) s.a(t).wet = wet;
            s.tick(BtnCast);
            if (!s.a(t).core.alive) return float(i) / kTickRate;
        }
        return 9.f;
    };
    float three = seconds({Arcane, Arcane, Arcane}, 0), dry = seconds({Arcane, Arcane, Lightning}, 0), wet = seconds({Arcane, Arcane, Lightning}, 5);
    std::printf("    Arcane x3 %.1f s, Arcane x2 + Lightning %.1f s, on a wet wizard %.1f s\n", three, dry, wet);
    CHECK(three > 2.3f && three < 2.8f);
    CHECK(dry > 2.1f && wet < dry * 0.9f);
    const auto& gd = testData();
    Stage s;
    u8 t = s.add({8, 0});
    s.a(t).health = 10;
    s.queue({Life, Life});
    s.run(1, BtnCast);
    CHECK(std::abs(s.a(t).health - 10 - gd.elements[int(Life)].heal * gd.stack(2) * gd.beam.healScale) < 1.5f);
}
TEST(walls_are_cut_to_fit_between_obstacles) {
    const GameData& gd = testData();
    Arena a = emptyArena();
    Obstacle o;
    o.box = {{4, 0}, 0, {2, 9}}; // a building right of the caster, its front at x = 2
    a.obstacles.push_back(o);
    auto length = [](const StructurePlan& p) {
        float l = 0;
        for (const Obb& b : p.boxes) l += b.half.x * 2;
        return l;
    };
    auto fits = [&](const StructurePlan& p) {
        for (const Obb& b : p.boxes) {
            CHECK(b.half.x >= 0.29f);
            for (float t : {-1.f, 0.f, 1.f}) CHECK((b.pos + dirFromAngle(b.angle) * b.half.x * t).x <= 2.001f);
        }
    };
    const StructurePlan circle = planStructure(spell({Shield}), {0, 0}, 0, true, gd, a), whole = planStructure(spell({Shield}), {-20, 0}, 0, true, gd, a);
    fits(circle);
    CHECK(length(circle) > length(whole) * 0.6f && length(circle) < length(whole) * 0.95f);
    const StructurePlan front = planStructure(spell({Shield, Earth}), {0, 0}, 0, false, gd, a), free = planStructure(spell({Shield, Earth}), {0, 0}, kPi, false, gd, a); // would stand inside: comes closer instead
    fits(front);
    REQUIRE(front.boxes.size() == 5 && free.boxes.size() == 5);
    CHECK(front.boxes[2].pos.x < 2 && front.boxes[2].pos.x > 1);
    CHECK(std::abs(glm::length(free.boxes[2].pos) - gd.solidWall.radius) < 0.01f); // free ground
}
TEST(clearing_forgets_everything_that_is_not_cast_yet) {
    Stage s;
    s.queue({Fire, Earth});
    CHECK(s.a(0).core.queue.n == 2);
    s.tick(BtnClear);
    CHECK(s.a(0).core.queue.empty());
    s.queue({Fire, Fire});
    s.tick(BtnClear, {20, 0}, {Cold}); // cleared and typed at once
    CHECK(s.a(0).core.queue.n == 1 && s.a(0).core.queue.has(Cold));
    // A cast that waits for its turn, and what was typed after it
    s.a(0).core.cooldown = 0.2f;
    s.tick(BtnSelf);
    CHECK(s.a(0).core.castWant > 0);
    s.queue({Water});
    CHECK(s.a(0).core.laterCount == 1);
    s.tick(BtnClear);
    CHECK(s.a(0).core.castWant == 0 && s.a(0).core.laterCount == 0 && s.a(0).core.queue.empty());
    s.w.events.clear();
    s.run(0.5f);
    for (const GameEvent& e : s.w.events) CHECK(e.type != EventType::Cast);
    // A beam goes on
    s.queue({Arcane});
    s.run(0.2f, BtnCast);
    s.tick(BtnCast, {20, 0}, {Fire});
    s.tick(BtnCast | BtnClear);
    CHECK(s.a(0).core.cast == CastState::Beam && s.a(0).core.queue.empty());
    InputCmd in; // also during the countdown
    in.buttons = BtnClear | BtnCast;
    maskInput(in, Phase::Countdown);
    CHECK(in.buttons == BtnClear);
}
TEST(rings_look_the_same_to_everyone_in_every_direction) { // a wall's angle once got lost on the way when facing some directions
    Arena a = emptyArena();
    for (ElementSet e : {spell({Shield}), spell({Shield, Earth}), spell({Shield, Fire}), spell({Shield, Arcane})})
        for (bool ring : {true, false})
            for (int i = -180; i <= 180; i += 5)
                for (const Obb& b : planStructure(e, {0, 0}, float(i) * kPi / 180, ring, testData(), a).boxes) {
                    SnapshotMsg m;
                    m.structures.push_back({1, 0, StructureKind::Barrier, {}, b});
                    auto d = encode(m);
                    auto back = decode<SnapshotMsg>(d.data(), d.size());
                    REQUIRE(back && back->structures.size() == 1);
                    CHECK(std::abs(wrapAngle(back->structures[0].box.angle - b.angle)) < 0.001f);
                }
}
TEST(walls_and_mines_stand_in_a_half_circle_towards_the_cursor) {
    const GameData& gd = testData();
    for (auto keys : {std::initializer_list<Element>{Shield}, {Shield, Earth}, {Shield, Water, Cold}, {Shield, Fire}, {Shield, Arcane}, {Shield, Life, Cold}})
        for (int k = 0; k < 8; ++k) {
            Stage s;
            const vec2 to = dirFromAngle(float(k) * kPi / 4 + 0.1f);
            s.a(0).core.facing = angleOf(to);
            s.tick(0, to * 9.f, keys);
            s.tick(BtnCast, to * 9.f);
            CHECK(s.w.structures.size() == 5);
            const float want = gd.structure(shieldStructure(s.w.structures[0].cause.spell)).radius;
            float widest = 0;
            for (const Structure& x : s.w.structures) {
                CHECK(std::abs(glm::length(x.box.pos) - want) < 0.01f);
                const float off = std::abs(wrapAngle(angleOf(x.box.pos) - angleOf(to)));
                CHECK(off < kPi / 2);
                widest = std::max(widest, off);
            }
            CHECK(widest > 1.1f);
            s.run(1.5f, BtnMove, -to * 20.f); // the way back is free
            CHECK(glm::length(s.a(0).core.pos) > 5 && s.a(0).health == hp());
        }
    // A beam from the front goes back to whoever sent it
    Stage s;
    s.queue({Shield});
    s.tick(BtnCast);
    const u8 foe = s.add({8, 0}, 1);
    s.a(foe).core.facing = kPi;
    s.a(foe).core.queue = spell({Arcane});
    s.a(foe).core.castHeld = false;
    InputCmd in;
    in.buttons = BtnCast, in.aim = {0, 0};
    for (int i = 0; i < 60; ++i) in.seq = u32(i + 1), s.w.applyInput(foe, in), s.w.step();
    CHECK(s.a(0).health == hp() && s.a(foe).health < hp() - 5);
}
TEST(only_the_newest_shield_of_a_wizard_stands) {
    Stage s;
    u8 other = s.add({0, 9});
    auto count = [&](u8 owner, StructureKind k) { return std::count_if(s.w.structures.begin(), s.w.structures.end(), [&](auto& x) { return x.owner == owner && x.kind == k; }); };
    s.w.structures.push_back({900, other, StructureKind::Barrier, {}, {{0, 12}, 0, {1, 0.2f}}, 50, 60});
    s.queue({Shield, Arcane});
    s.tick(BtnCast);
    s.run(1);
    auto mines = count(0, StructureKind::Mine);
    CHECK(mines > 0);
    s.queue({Shield, Earth});
    s.tick(BtnCast);
    s.run(1.2f);
    CHECK(count(0, StructureKind::SolidWall) == 5); // all its pieces are one shield
    s.queue({Shield, Fire});
    s.tick(BtnCast);
    CHECK(count(0, StructureKind::SolidWall) == 0 && count(0, StructureKind::StormWall) == 5);
    s.run(1);
    s.queue({Shield});
    s.tick(BtnCast);
    CHECK(count(0, StructureKind::StormWall) == 0 && count(0, StructureKind::Barrier) == 5);
    s.run(1.2f);
    s.queue({Shield});
    s.tick(BtnSelf); // the circle too
    CHECK(count(0, StructureKind::Barrier) == 8);
    s.run(1.2f);
    s.queue({Shield, Earth});
    s.tick(BtnCast);
    CHECK(count(0, StructureKind::Barrier) == 0 && count(0, StructureKind::SolidWall) == 5);
    CHECK(count(0, StructureKind::Mine) == mines); // mines are no shields
    s.run(1);
    s.a(0).health = hp();
    s.w.events.clear();
    s.queue({Shield, Life});
    s.tick(BtnCast); // but there is only one set of them either, and the old ones do not go off
    CHECK(count(0, StructureKind::Mine) == testData().mines.count && count(0, StructureKind::SolidWall) == 5);
    CHECK(std::all_of(s.w.structures.begin(), s.w.structures.end(), [](auto& x) { return x.kind != StructureKind::Mine || x.spell.has(Life); }));
    CHECK(std::none_of(s.w.events.begin(), s.w.events.end(), [](const GameEvent& e) { return e.type == EventType::MineBlast; }));
    CHECK(count(other, StructureKind::Barrier) == 1); // nor are those of the others
}
TEST(rocks_hurt_frozen_wizards_more) {
    auto hurt = [](std::initializer_list<Element> e, bool frozen) {
        Stage s;
        u8 t = s.add({4, 0});
        if (frozen) s.a(t).core.freeze = 1;
        float before = s.a(t).health;
        s.w.hit(t, 0, s.w.payload(spell(e)), 0.5f, {1, 0}, 0);
        return before - s.a(t).health;
    };
    float k = testData().frozen.earthMultiplier;
    CHECK(k > 1.2f);
    CHECK(testData().elements[int(Earth)].damage * testData().stack(3) * testData().rock.damageScaleMax * k < hp()); // no single rock is the end of somebody in full health
    CHECK(std::abs(hurt({Earth}, true) - k * hurt({Earth}, false)) < 0.01f);
    CHECK(std::abs(hurt({Arcane}, true) - hurt({Arcane}, false)) < 0.01f);
    CHECK(std::abs(hurt({Earth, Fire}, true) - hurt({Earth, Fire}, false) - (k - 1) * hurt({Earth}, false)) < 0.01f); // even if the fire melts the ice
}
TEST(storm_wall_lets_wizards_through_but_hurts) {
    Stage s;
    s.queue({Shield, Fire});
    s.tick(BtnCast);
    s.run(1.5f, BtnMove);
    CHECK(s.a(0).core.pos.x > 6);
    CHECK(s.a(0).health < hp()); // your own wall hurts too
}
TEST(mines_arm_then_explode_even_for_their_owner) {
    Stage s;
    s.queue({Shield, Arcane});
    s.tick(BtnCast);
    size_t n = s.w.structures.size();
    CHECK(int(n) == testData().mines.count);
    s.run(1);
    CHECK(s.w.structures.size() == n);
    s.run(0.7f, BtnMove);
    CHECK(s.w.structures.size() < n);
    CHECK(s.a(0).health < hp());
}
TEST(sprays_set_off_the_mines_of_others) {
    struct { u8 owner; int between; vec2 at; bool gone; } cases[] = { // between: 1 a wall, 2 a barrier
        {1, 0, {4.5f, 0}, true}, {1, 0, {4.5f, 1}, true}, {0, 0, {4.5f, 0}, false}, {1, 1, {4.5f, 0}, false}, {1, 2, {4.5f, 0}, false}, {1, 0, {4.5f, 4}, false}, {1, 0, {-4.5f, 0}, false}, {1, 0, {12, 0}, false}};
    for (auto& c : cases)
        for (Element e : {Fire, Water, Cold}) {
            Stage s;
            s.add({30, 30}, 1);
            s.w.structures.push_back({90, c.owner, StructureKind::Mine, spell({Arcane}), {c.at, 0, {0.3f, 0.3f}}, testData().mine.health, 20});
            if (c.between == 1) s.w.structures.push_back({91, 1, StructureKind::SolidWall, {}, {{2, 0}, kPi / 2, {3, 0.2f}}, 1e5f, 30});
            if (c.between == 2) barrier(s.w, {2, 0}, kPi / 2, 1, 3);
            s.queue({e});
            s.run(0.5f, BtnCast);
            CHECK(std::none_of(s.w.structures.begin(), s.w.structures.end(), [](const Structure& t) { return t.kind == StructureKind::Mine; }) == c.gone);
            CHECK(s.a(0).health == hp()); // from far enough away it hurts nobody
        }
}
TEST(sprays_and_rain_put_out_what_others_have_left) {
    const std::vector<std::pair<Element, Element>> ends = {{Water, Fire}, {Cold, Fire}, {Fire, Cold}, {Fire, Water}, {Water, Lightning}, {Cold, Steam}};
    auto left = [&](std::initializer_list<Element> spray, StructureKind kind, ElementSet what, u8 owner, float seconds, int between = 0) {
        Stage s;
        s.add({30, 30}, 1);
        const bool ground = kind == StructureKind::Field;
        s.w.structures.push_back({90, owner, kind, what, {{4.5f, 0}, ground ? 0 : kPi / 2, ground ? vec2(1.7f) : vec2(1.2f, 0.55f)}, 1, 20});
        if (between) barrier(s.w, {2, 0}, kPi / 2, 1, 3);
        s.queue(spray);
        s.run(seconds, BtnCast);
        return std::any_of(s.w.structures.begin(), s.w.structures.end(), [&](const Structure& t) { return t.kind == kind; });
    };
    for (Element spray : {Water, Cold, Fire})
        for (Element what : {Water, Cold, Lightning, Fire, Steam})
            for (u8 owner : {u8(0), u8(1)}) {
                const bool ended = std::find(ends.begin(), ends.end(), std::pair(spray, what)) != ends.end();
                CHECK(putsOut(spray, what) == ended);
                CHECK(left({spray}, StructureKind::StormWall, spell({what}), owner, testData().spray.putOutTime + 0.1f) != ended);
                if (what == Fire || what == Steam) CHECK(left({spray}, StructureKind::Field, spell({Arcane, what}), owner, testData().spray.putOutTime + 0.1f) != ended);
            }
    CHECK(left({Water}, StructureKind::StormWall, spell({Fire}), 1, testData().spray.putOutTime * 0.7f)); // it takes a moment
    CHECK(!left({Water, Water, Water}, StructureKind::StormWall, spell({Fire}), 1, testData().spray.putOutTime * 0.7f)); // and less with more of it
    CHECK(!left({Water}, StructureKind::StormWall, spell({Cold, Lightning}), 1, testData().spray.putOutTime + 0.1f)); // one of its elements is enough
    CHECK(left({Water}, StructureKind::StormWall, spell({Fire}), 1, 1, 1)); // not through a barrier

    Stage s;
    s.add({30, 30}, 1);
    for (Element e : {Fire, Lightning, Cold}) s.w.structures.push_back({u16(90 + int(e)), 1, StructureKind::StormWall, spell({e}), {{3, 0}, 0, {1, 0.5f}}, 1, 20});
    s.w.structures.push_back({80, 1, StructureKind::Field, spell({Arcane, Fire}), {{4, 0}, 0, {1.7f, 1.7f}}, 1, 20});
    s.w.structures.push_back({81, 1, StructureKind::Field, spell({Arcane, Fire}), {{4 + testData().rain.radius + 2, 0}, 0, {1.7f, 1.7f}}, 1, 20});
    s.w.storms.push_back({1, {4, 0}, 3, 0, {}, Magick::Rain});
    s.run(testData().spray.putOutTime + 0.1f);
    CHECK(s.w.structures.size() == 2 && s.w.structures[0].spell.has(Cold) && s.w.structures[1].id == 81);
}
TEST(walls_of_ice_do_not_mind_cold_and_water) {
    auto lost = [](ElementSet wall, std::initializer_list<Element> keys, u8 button = BtnCast) {
        Stage s;
        s.w.structures.push_back({99, 1, StructureKind::SolidWall, wall, {{3, 0}, kPi / 2, {3, 0.4f}}, 1000, 100});
        s.queue(keys);
        s.run(button == BtnCast ? 1.f : kDt, button);
        s.run(0.5f);
        return 1000 - s.w.structures.at(0).health;
    };
    const ElementSet ice = spell({Ice}), stone = spell({Earth});
    for (std::initializer_list<Element> keys : {std::initializer_list<Element>{Cold}, {Water}, {Cold, Cold, Cold}}) CHECK(lost(ice, keys) == 0 && lost(stone, keys) > 1);
    CHECK(lost(ice, {Water, Cold}, BtnSelf) == 0 && lost(stone, {Water, Cold}, BtnSelf) > 1);
    CHECK(lost(ice, {Fire}) == lost(stone, {Fire}) && lost(ice, {Fire}) > 1);
    CHECK(lost(ice, {Arcane, Cold}) == lost(ice, {Arcane}) && lost(ice, {Arcane}) > 1);
    CHECK(lost(spell({Ice, Earth}), {Cold}) == 0);
}
TEST(teleport_respects_range_walls_and_cooldown) {
    Arena a = emptyArena();
    Obstacle o;
    o.box = {{6, 0}, 0, {2.2f, 3}};
    a.obstacles.push_back(o);
    Stage s(a);
    s.queue({Lightning, Lightning, Arcane});
    s.tick(BtnMagick, {6.5f, 0}); // aimed inside the box
    CHECK(s.a(0).core.pos.x > 2);
    CHECK(!s.arena.blocked(s.a(0).core.pos, 0.59f));
    s.run(1);
    vec2 before = s.a(0).core.pos;
    s.queue({Lightning, Lightning, Arcane});
    s.tick(BtnMagick, {-30, 0});
    CHECK(glm::length(s.a(0).core.pos - before) < 0.5f); // still cooling down
    CHECK(s.a(0).core.queue.n == 3);
    s.run(testData().magickCooldown[int(Magick::Teleport)]);
    s.tick(BtnMagick, {-30, 0});
    CHECK(std::abs(before.x - testData().teleportRange - s.a(0).core.pos.x) < 0.5f);
}
TEST(haste_meteor_and_nova) {
    {
        Stage s;
        s.queue({Lightning, Arcane, Fire});
        s.tick(BtnMagick);
        s.run(1, BtnMove);
        CHECK(s.a(0).core.pos.x > testData().wizard.moveSpeed * 1.3f);
    }
    {
        Stage s;
        u8 t = s.add({10, 0});
        s.queue({Fire, Fire, Earth});
        s.tick(BtnMagick, {10, 0});
        s.run(5);
        CHECK(s.a(t).health < hp());
        CHECK(s.w.storms.empty() && s.w.meteors.empty());
    }
    {
        Stage s;
        u8 t = s.add({4, 0});
        s.queue({Cold, Cold, Arcane});
        s.tick(BtnMagick);
        CHECK(s.a(t).core.freeze > 0);
        CHECK(s.a(t).health < hp());
        CHECK(s.a(0).core.freeze == 0);
    }
}
// ---------------------------------------------------------------- the newer magicks

static void cast(Stage& s, Magick m, vec2 aim = {20, 0}) {
    s.a(0).core.queue = testData().magickElements[size_t(m)];
    s.a(0).core.cooldown = 0;
    s.tick(BtnMagick, aim);
}
static int structures(const Stage& s, StructureKind k) { return int(std::count_if(s.w.structures.begin(), s.w.structures.end(), [&](const Structure& x) { return x.kind == k; })); }

TEST(magicks_only_those_taken_along_can_be_cast) {
    Stage s;
    s.w.setMagicks(0, magickBit(Magick::Haste));
    CastEvent fail;
    const Arena open = emptyArena();
    PlayerCore p = s.a(0).core;
    p.queue = testData().magickElements[size_t(Magick::FrostNova)];
    InputCmd in;
    in.buttons = BtnMagick;
    in.aim = {5, 0};
    std::vector<CastEvent> out;
    stepCore(p, in, {testData(), open, {}, {}}, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].kind == CastKind::Fail && out[0].fail == CastFail::NotTaken && out[0].magick == Magick::FrostNova);
    CHECK(p.queue.n == 3 && p.magickCd[size_t(Magick::FrostNova)] == 0); // nothing is lost
    cast(s, Magick::Haste);
    CHECK(s.a(0).core.haste > 0);
    // Every life starts with the same ones
    s.w.spawn(0, {{0, 0}, 0});
    CHECK(s.a(0).core.magicks == magickBit(Magick::Haste));
}
TEST(swap_trades_places_and_needs_somebody) {
    Stage s;
    u8 t = s.add({8, 0}, 1), other = s.add({8, 9}, 1);
    s.a(0).core.queue = testData().magickElements[size_t(Magick::Swap)];
    s.tick(BtnMagick, {-10, 0}); // nobody there
    CHECK(s.a(0).core.queue.n == 3 && s.a(0).core.magickCd[size_t(Magick::Swap)] == 0);
    CHECK(glm::length(s.a(0).core.pos) < 0.5f);
    s.run(0.5f);
    const vec2 mine = s.a(0).core.pos, theirs = s.a(t).core.pos, third = s.a(other).core.pos;
    s.tick(BtnMagick, theirs + vec2(1, 1));
    s.tick();
    CHECK(glm::length(s.a(0).core.pos - theirs) < 0.1f && glm::length(s.a(t).core.pos - mine) < 0.1f);
    CHECK(glm::length(s.a(other).core.pos - third) < 0.01f);
    CHECK(s.a(0).core.magickCd[size_t(Magick::Swap)] > 0 && s.a(t).lastHitBy == 0 && s.a(t).health == hp());
    Stage far;
    u8 f = far.add({testData().swap.range + 1, 0}, 1);
    cast(far, Magick::Swap, far.a(f).core.pos);
    CHECK(glm::length(far.a(0).core.pos) < 0.5f); // out of reach
}
TEST(thunderbolt_strikes_after_a_moment_and_wet_wizards_hardest) {
    float loss[2];
    for (int wet = 0; wet < 2; ++wet) {
        Stage s;
        u8 t = s.add({9, 0}, 1), beside = s.add({9, testData().thunderbolt.radius + 1.5f}, 1);
        if (wet) s.a(t).wet = 5;
        cast(s, Magick::Thunderbolt, {9, 0});
        s.run(testData().thunderbolt.delay - 0.1f);
        CHECK(s.a(t).health == hp()); // time to get away
        s.run(0.2f);
        loss[wet] = hp() - s.a(t).health;
        CHECK(s.a(beside).health == hp() && s.w.storms.empty());
    }
    CHECK(loss[0] > 20 && loss[1] > loss[0] * 1.4f);
    Stage own;
    cast(own, Magick::Thunderbolt, {0.5f, 0});
    own.run(1);
    CHECK(own.a(0).health < hp() - 20);
}
TEST(rain_then_blizzard_freezes) {
    Stage s;
    u8 t = s.add({9, 0}, 1), out = s.add({9, 12}, 1);
    s.a(t).burn = 3;
    cast(s, Magick::Rain, {9, 0});
    s.run(0.2f);
    CHECK(s.a(t).wet > 0 && s.a(t).burn == 0 && s.a(t).health == hp() && s.a(out).wet == 0);
    cast(s, Magick::Blizzard, {9, 0});
    s.run(0.1f);
    CHECK(s.a(t).core.freeze == 0 && s.a(t).frost > 0);
    s.run(testData().frozen.buildUp);
    CHECK(s.a(t).core.freeze > 0);
    s.run(testData().blizzard.duration);
    CHECK(s.a(t).health < hp() - 10 && s.a(t).core.chill > 0 && s.a(out).health == hp());
    s.run(testData().rain.duration);
    CHECK(s.w.storms.empty());
}
TEST(vortex_pulls_in_and_bursts) {
    Stage s;
    u8 t = s.add({12, 0}, 1), out = s.add({9, 10}, 1);
    const vec2 there = s.a(out).core.pos;
    cast(s, Magick::Vortex, {9, 0});
    s.run(testData().vortex.duration * 0.8f);
    CHECK(glm::length(s.a(t).core.pos - vec2(9, 0)) < 1.5f && s.a(t).health == hp());
    CHECK(glm::length(s.a(t).core.push) < testData().wizard.fallPush); // carries nobody over an edge
    s.run(1);
    CHECK(s.a(t).health < hp() && s.a(out).core.pos == there && s.w.storms.empty());
}
TEST(earthquake_goes_through_walls_and_breaks_them) {
    Arena a = emptyArena();
    Obstacle o;
    o.box = {{2, 0}, 0, {0.3f, 3}};
    a.obstacles.push_back(o);
    Stage s(a);
    u8 t = s.add({4, 0}, 1), out = s.add({0, testData().earthquake.radius + 2}, 1);
    barrier(s.w, {0, 3}, 0, t);
    s.w.structures.push_back({98, t, StructureKind::SolidWall, {}, {{0, -3}, 0, {2, 0.2f}}, 1000, 30});
    s.w.structures.push_back({97, t, StructureKind::StormWall, {}, {{-3, 0}, 0, {0.2f, 2}}, 1000, 30});
    cast(s, Magick::Earthquake);
    s.run(0.6f);
    CHECK(s.a(t).health < hp() && s.a(t).core.pos.x > 5);
    CHECK(s.a(0).health == hp() && s.a(out).health == hp() && s.w.structures.empty());
}
TEST(sanctuary_heals_and_shelters_only_its_own_side) {
    Stage s;
    s.w.teams = true;
    u8 friendly = s.add({1.5f, 0}), enemy = s.add({-1.5f, 0}, 1);
    for (u8 i : {u8(0), friendly, enemy}) s.a(i).health = 40;
    s.a(friendly).burn = 4;
    cast(s, Magick::Sanctuary);
    s.run(2);
    CHECK(s.a(0).health > 55 && s.a(friendly).health > 55 && s.a(friendly).burn == 0);
    CHECK(s.a(enemy).health == 40);
    // A Frost Nova of the enemy right beside them
    s.w.setMagicks(enemy, kAllMagicks);
    s.a(enemy).core.queue = testData().magickElements[size_t(Magick::FrostNova)];
    InputCmd in;
    in.buttons = BtnMagick;
    in.aim = {5, 0};
    s.w.events.clear();
    s.w.applyInput(enemy, in);
    CHECK(s.a(enemy).core.magickCd[size_t(Magick::FrostNova)] > 0);
    CHECK(s.a(0).core.freeze == 0 && s.a(friendly).core.freeze == 0 && s.a(friendly).core.chill == 0);
    CHECK(std::none_of(s.w.events.begin(), s.w.events.end(), [](const GameEvent& e) { return e.type == EventType::Freeze; }));
    s.run(testData().sanctuary.duration);
    CHECK(s.w.storms.empty());
}
TEST(sanctuary_keeps_friends_in_place) {
    float moved[2];
    for (int with = 0; with < 2; ++with) {
        Stage s;
        u8 rock = s.add({-6, 0}, 1);
        s.a(0).core.facing = 0;
        if (with) cast(s, Magick::Sanctuary);
        s.a(rock).core.queue = testData().magickElements[size_t(Magick::Earthquake)];
        InputCmd in;
        in.buttons = BtnMagick;
        in.aim = {0, 0};
        s.w.applyInput(rock, in);
        s.run(0.5f, 0, {20, 0});
        moved[with] = glm::length(s.a(0).core.pos);
    }
    CHECK(moved[0] > 1 && moved[1] < 0.05f);
}
TEST(nullify_ends_all_magic_around_the_caster) {
    Stage s;
    u8 t = s.add({4, 0}, 1), out = s.add({0, testData().nullify.radius + 3}, 1);
    barrier(s.w, {3, 3}, 0, t);
    barrier(s.w, {25, 0}, 0, t);
    ElementSet mine;
    mine.add(Shield), mine.add(Arcane);
    s.w.structures.push_back({97, t, StructureKind::Mine, mine, {{0, -3}, 0, {0.3f, 0.3f}}, 10, 30});
    cast(s, Magick::Blizzard, {4, 0});
    for (u8 i : {t, out}) s.a(i).burn = 3, s.a(i).core.haste = 3;
    s.a(0).wet = 5, s.a(0).core.chill = 3;
    const float before = s.a(t).health;
    cast(s, Magick::Nullify);
    CHECK(s.w.storms.empty() && structures(s, StructureKind::Mine) == 0 && structures(s, StructureKind::Barrier) == 1);
    CHECK(s.a(t).burn == 0 && s.a(t).core.haste == 0 && s.a(0).wet == 0 && s.a(0).core.chill == 0);
    CHECK(s.a(out).burn > 0 && s.a(out).core.haste > 0);
    s.run(1);
    CHECK(s.a(t).health > before - 1); // the mine did not go off
}
TEST(walls_stop_area_damage) {
    Arena a = emptyArena();
    Obstacle o;
    o.box = {{2, 0}, 0, {0.3f, 3}};
    a.obstacles.push_back(o);
    Stage s(a);
    u8 t = s.add({4, 0});
    s.queue({Fire});
    s.tick(BtnSelf);
    CHECK(s.a(t).health == hp());
}
TEST(fast_projectiles_do_not_tunnel_through_thin_walls) {
    Stage s;
    u8 t = s.add({12, 0});
    s.w.structures.push_back({99, 1, StructureKind::SolidWall, {}, {{6, 0}, kPi / 2, {3, 0.05f}}, 10000, 100});
    s.queue({Earth});
    s.run(1.5f, BtnCast);
    s.run(1);
    CHECK(s.a(t).health == hp());
}
// Player 1 runs along x = 8 at full speed, and player 0 throws a stone straight at x = 8, y = 0 with a picture that is "late" ticks old.
// Returns how much it takes. off: where the runner is on that picture when it gets there
static float lateThrow(int late, float off, std::initializer_list<Element> keys = {Earth}, u32 view = ~0u) {
    Stage s;
    const u8 t = s.add({8, -30});
    const float speed = testData().wizard.moveSpeed;
    s.queue(keys);
    s.run(testData().rock.chargeTime + 0.1f, BtnCast);
    const float flight = (8 - 0.9f - 1.05f) / testData().rock.speedMax;
    auto at = [&](u32 tick) { return vec2(8, off - speed * flight + speed * kDt * (float(tick) - float(s.w.tick))); };
    const u32 now = s.w.tick, seen = now - u32(late);
    const vec2 base = at(now); // where they are on the picture, moved on to now
    auto place = [&](u32 tick) { return base + vec2(0, speed * kDt * (float(tick) - float(seen))); };
    Actor& a = s.a(t);
    for (u32 k = now >= 31 ? now - 31 : 0; k <= now; ++k) a.history[k % a.history.size()] = place(k);
    a.core.pos = place(now);
    InputCmd in;
    in.seq = 5000;
    in.viewTick = view == ~0u ? seen : view;
    in.aim = {20, 0};
    s.w.applyInput(0, in); // lets go
    for (int i = 0; i < 60; ++i) {
        s.w.step();
        a.core.pos = place(s.w.tick);
    }
    return hp() - a.health;
}
TEST(rocks_hit_where_the_thrower_saw_the_target) {
    const float full = lateThrow(0, 0);
    CHECK(full > 20);
    for (int late : {0, 3, 7, 11, 15})
        for (float off : {-1.6f, -0.7f, 0.f, 0.7f, 1.6f}) {
            const bool hit = lateThrow(late, off) > 0;
            if (hit != (std::abs(off) < 1)) std::printf("    %d ticks late, %.1f m off: %s\n", late, double(off), hit ? "hit" : "missed");
            CHECK(hit == (std::abs(off) < 1));
        }
    CHECK(lateThrow(25, 0) == 0 && lateThrow(15, 0, {Earth}, 0) == full); // not for any price: a quarter of a second at most
}
TEST(rocks_tell_whether_the_target_is_protected) {
    for (int safe = 0; safe < 2; ++safe) {
        Stage s;
        const u8 t = s.add({6, 0});
        s.queue({Earth});
        s.run(0.1f, BtnCast);
        s.a(t).protect = safe ? 5.f : 0.f;
        s.w.events.clear();
        s.run(1);
        int impacts = 0;
        for (const GameEvent& e : s.w.events)
            if (e.type == EventType::Impact) {
                ++impacts;
                CHECK(e.other == t && (e.flags & ImpactProtected) == safe);
            }
        CHECK(impacts == 1 && (s.a(t).health == hp()) == bool(safe));
    }
}
TEST(projectiles_fly_through_barriers) {
    for (auto spell : {std::initializer_list<Element>{Earth}, {Water, Cold}}) {
        Stage s;
        u8 t = s.add({6, 0});
        s.w.structures.push_back({99, t, StructureKind::Barrier, {}, {{4, 0}, kPi / 2, {3, 0.18f}}, 55, 100});
        s.queue(spell);
        s.run(1.2f, BtnCast);
        s.run(1);
        CHECK(s.a(t).health < hp());
        CHECK(s.w.structures.size() == 1 && s.w.structures[0].health == 55);
    }
}
TEST(fire_and_water_sprays_reach_further_than_cold) {
    const auto& gd = testData();
    for (auto [e, reaches] : {std::pair{Fire, true}, {Water, true}, {Cold, false}}) {
        Stage s;
        u8 t = s.add({(gd.spray.range + gd.spray.fireWaterRange) / 2 + 0.35f, 0});
        s.queue({e});
        s.run(0.5f, BtnCast);
        CHECK((s.a(t).burn > 0 || s.a(t).wet > 0 || s.a(t).core.chill > 0) == reaches);
    }
}

// One sharp mine of wizard 0, four units in front of them
static void mine(Stage& s, std::initializer_list<Element> keys) {
    ElementSet e;
    for (Element k : keys) e.add(k);
    s.w.structures.push_back({99, 0, StructureKind::Mine, e, {{4, 0}, 0, {0.3f, 0.3f}}, 1, 10, 5});
}
static int fields(const World& w) {
    return int(std::count_if(w.structures.begin(), w.structures.end(), [](auto& s) { return s.kind == StructureKind::Field; }));
}
TEST(fire_and_steam_mines_leave_something_behind) {
    for (Element e : {Fire, Steam}) {
        Stage s;
        mine(s, {Arcane, e});
        u8 t = s.add({4.5f, 0}, 1);
        s.tick();
        CHECK(fields(s.w) == 1);
        float after = s.a(t).health;
        s.run(1);
        CHECK(s.a(t).health < after - 3);
        CHECK(e == Steam ? s.a(t).wet > 0 : s.a(t).burn > 0);
        s.run(testData().mineType(spell({e})).fieldDuration);
        CHECK(fields(s.w) == 0);
    }
}
TEST(water_mines_throw_and_cold_mines_freeze) {
    float moved[3];
    int n = 0;
    for (Element e : {Arcane, Water, Cold}) {
        Stage s;
        mine(s, {Arcane, e});
        u8 t = s.add({4.6f, 0}, 1);
        s.tick();
        CHECK((s.a(t).core.freeze > 0) == (e == Cold));
        s.run(1);
        moved[n++] = s.a(t).core.pos.x - 4.6f;
    }
    CHECK(moved[1] > 2);
    CHECK(moved[0] < 0.1f && moved[2] < 0.1f);
}
TEST(lightning_mines_strike_the_nearest_from_afar) {
    Stage s;
    mine(s, {Arcane, Lightning});
    s.run(0.5f);
    CHECK(s.w.structures.size() == 1); // its owner is too far away to set it off
    u8 near_ = s.add({6, 0}, 1), a = s.add({4, 3.5f}, 1), b = s.add({4, -3.6f}, 1), hidden = s.add({4, 20}, 1);
    s.tick();
    CHECK(s.w.structures.empty());
    CHECK(s.a(near_).health < hp() && s.a(a).health < hp() && s.a(b).health < hp());
    CHECK(s.a(0).health == hp() && s.a(hidden).health == hp()); // three only, and not that far

    Stage own;
    mine(own, {Arcane, Lightning});
    own.a(0).core.pos = {4, 0.2f};
    own.tick();
    CHECK(own.w.structures.empty() && own.a(0).health < hp());
}
TEST(all_mines_that_hurt_break_walls_and_set_off_the_mines_of_others) {
    for (Element e : {Arcane, Fire, Steam, Water, Cold, Lightning}) {
        Stage s;
        s.add({30, 30}, 1);
        mine(s, {Arcane, e});
        s.w.structures[0].health = 0;
        s.w.structures.push_back({98, 1, StructureKind::SolidWall, {}, {{4, 1.5f}, 0, {1, 0.4f}}, 1000, 100});
        for (u8 owner : {0, 1}) s.w.structures.push_back({u16(96 + owner), owner, StructureKind::Mine, spell({Arcane}), {{owner ? 5.5f : 2.5f, 0}, 0, {0.3f, 0.3f}}, 1, 10});
        for (Structure& x : s.w.structures) if (x.id == 97) x.spell = spell({Life}); // does no harm of its own
        s.tick();
        auto find = [&](u32 id) { return std::find_if(s.w.structures.begin(), s.w.structures.end(), [&](const Structure& x) { return x.id == id; }); };
        REQUIRE(find(98) != s.w.structures.end());
        CHECK(find(98)->health < 1000 - 5);
        CHECK(find(97) == s.w.structures.end()); // of the other one
        CHECK(find(96) != s.w.structures.end()); // its owner's stay
    }
}
TEST(all_mines_are_sharp_after_the_same_time_and_none_waits_for_another) {
    const GameData& gd = testData();
    for (Element e : {Arcane, Life, Fire, Steam, Water, Cold, Lightning}) {
        Stage s;
        mine(s, {Arcane, e});
        if (e == Life) s.w.structures[0].spell = spell({Life});
        s.w.structures[0].age = 0;
        s.a(s.add({4, 0}, 1)).health = 50;
        s.run(gd.mines.armTime - 0.05f);
        CHECK(s.w.structures.size() == 1);
        s.run(0.1f);
        CHECK(std::none_of(s.w.structures.begin(), s.w.structures.end(), [](auto& x) { return x.kind == StructureKind::Mine; }));
    }
    Stage s; // several at once heal several times
    for (int i = 0; i < 3; ++i) mine(s, {Life}), s.w.structures.back().id = u32(99 + i);
    const u8 t = s.add({4, 0}, 1);
    s.a(t).health = 10;
    s.tick();
    CHECK(s.w.structures.empty() && std::abs(s.a(t).health - 10 - 3 * gd.elements[int(Life)].heal) < 0.01f);
}
TEST(life_mines_heal_everyone) {
    for (u8 team : {0, 1}) {
        Stage s;
        s.w.teams = true;
        mine(s, {Life});
        u8 t = s.add({4.3f, 0}, team);
        s.run(0.5f);
        CHECK(s.w.structures.size() == 1); // not wasted on the healthy
        s.a(t).health = 50;
        s.tick();
        CHECK(s.w.structures.empty() && s.a(t).health > 55);

        Stage f;
        f.w.teams = true;
        mine(f, {Life, Fire});
        t = f.add({4.3f, 0}, team);
        f.tick(); // the healthy set this one off as well
        CHECK(f.a(t).health < hp() && f.a(t).burn > 0 && fields(f.w) == 1);
    }
}

// ---------------------------------------------------------------- the same for friend, enemy and oneself

// What someone loses who has been hit by a spell of wizard 0: 0 = the caster, 1 = a friend, 2 = an enemy
using Losses = std::array<float, 3>;
template <class F> static Losses losses(F&& run) {
    Losses l;
    for (int who = 0; who < 3; ++who) {
        Stage s;
        s.w.teams = true;
        const u8 id = who ? s.add({-20, 5}, u8(who - 1)) : u8(0);
        s.a(id).health = 80; // healing counts too
        run(s, id);
        l[size_t(who)] = 80 - s.a(id).health;
    }
    return l;
}
static bool same(float a, float b) { return std::abs(a - b) < 0.01f; }
static void place(Stage& s, u8 id, vec2 at) {
    if (id) s.a(0).core.pos = {-20, -5}; // the caster is somewhere else
    s.a(id).core.pos = at;
}
static ElementSet elements(std::initializer_list<Element> keys) {
    ElementSet e;
    for (Element k : keys) e.add(k);
    return e;
}

TEST(what_you_place_treats_everyone_alike) {
    auto check = [](const Losses& l) { CHECK(!same(l[0], 0) && same(l[0], l[1]) && same(l[1], l[2])); }; // healing too
    struct Placed { StructureKind kind; std::initializer_list<Element> keys; };
    for (const Placed& p : {Placed{StructureKind::StormWall, {Water}}, {StructureKind::StormWall, {Fire}}, {StructureKind::StormWall, {Cold}}, {StructureKind::StormWall, {Lightning}}, {StructureKind::StormWall, {Steam}},
                            {StructureKind::StormWall, {Lightning, Fire}}, {StructureKind::SolidWall, {Earth, Fire}}, {StructureKind::SolidWall, {Earth, Arcane}}, {StructureKind::SolidWall, {Earth, Life}},
                            {StructureKind::SolidWall, {Ice, Lightning}}, {StructureKind::Mine, {Arcane}}, {StructureKind::Mine, {Arcane, Fire}}, {StructureKind::Mine, {Arcane, Water}}, {StructureKind::Mine, {Arcane, Cold}},
                            {StructureKind::Mine, {Arcane, Steam}}, {StructureKind::Mine, {Arcane, Lightning}}, {StructureKind::Mine, {Life}}, {StructureKind::Mine, {Life, Fire}}, {StructureKind::Mine, {Life, Water}},
                            {StructureKind::Mine, {Life, Cold}}, {StructureKind::Mine, {Life, Steam}}, {StructureKind::Mine, {Life, Lightning}}})
        for (float seconds : {0.05f, 1.5f}) // the hit, and what stays on the ground
            check(losses([&](Stage& s, u8 id) {
                const float side = p.kind == StructureKind::SolidWall ? 1.2f : 0.3f;
                s.w.structures.push_back({99, 0, p.kind, elements(p.keys), {{4, 0}, 0, {1, 0.3f}}, p.kind == StructureKind::SolidWall ? 0.f : 1.f, 10, 5}); // a wall that breaks now
                place(s, id, {4, side});
                s.run(seconds);
            }));
    for (Magick m : {Magick::Thunderbolt, Magick::Blizzard, Magick::Vortex, Magick::MeteorStorm})
        check(losses([&](Stage& s, u8 id) {
            cast(s, m, {9, 0});
            place(s, id, {9, 0.1f});
            if (m == Magick::MeteorStorm) s.w.storms.clear(), s.w.meteors.push_back({0, {9, 0}, 0.05f, {}}); // one, not at random
            s.run(3);
        }));
    check(losses([&](Stage& s, u8 id) { // a rock bursts at a wall
        s.w.structures.push_back({99, 0, StructureKind::SolidWall, {}, {{5, 0}, kPi / 2, {1, 0.2f}}, 1000, 30});
        s.queue({Earth, Fire});
        s.tick(BtnCast);
        s.tick();
        CHECK(s.w.projectiles.size() == 1);
        place(s, id, {4, 1.5f});
        s.run(1);
    }));
}
TEST(life_heals_everyone_by_the_same_amount_in_every_spell) {
    const GameData& gd = testData();
    for (int life = 1; life <= 2; ++life) {
        const float want = gd.elements[int(Life)].heal * gd.stack(life);
        auto check = [&](const char* name, float health) {
            if (std::abs(health - 20 - want) > 0.05f) std::printf("    %s with %d Life heals %g, not %g\n", name, life, double(health - 20), double(want));
            CHECK(std::abs(health - 20 - want) <= 0.05f);
        };
        auto with = [&](std::initializer_list<Element> keys) { ElementSet e = elements(keys); for (int i = 0; i < life; ++i) e.add(Life); return e; };
        for (int who = 0; who < 3; ++who) // oneself, a friend, an enemy
            for (float off : {0.1f, 1.9f}) { // in the middle and at the rim
                for (StructureKind kind : {StructureKind::Mine, StructureKind::SolidWall}) {
                    Stage s;
                    s.w.teams = true;
                    const u8 id = who ? s.add({-20, 5}, u8(who - 1)) : u8(0);
                    s.a(id).health = 20;
                    const bool mine = kind == StructureKind::Mine;
                    s.w.structures.push_back({99, 0, kind, mine ? with({}) : with({Earth}), {{4, 0}, 0, {0.3f, 0.3f}}, 0, 10, 5});
                    place(s, id, {4, mine ? off : off + 0.7f});
                    s.run(0.05f);
                    check(mine ? "a mine" : "a wall", s.a(id).health);
                }
                Stage s; // a rock that bursts, however short it was held
                const u8 id = who ? s.add({-20, 5}, u8(who - 1)) : u8(0);
                s.w.teams = true;
                s.w.structures.push_back({99, 0, StructureKind::SolidWall, {}, {{5, 0}, kPi / 2, {1, 0.2f}}, 1000, 30});
                if (life > 1) s.queue({Earth, Life, Life});
                else s.queue({Earth, Life});
                s.run(off < 1 ? 0.03f : 1.f, BtnCast);
                s.tick();
                place(s, id, {4, 1.2f});
                s.a(id).health = 20;
                s.run(1);
                check("a rock", s.a(id).health);
            }
        Stage self;
        self.a(0).health = 20;
        self.w.actors[0].core.queue = with({});
        self.tick(BtnSelf);
        check("a cast on oneself", self.a(0).health);
        Stage shield;
        shield.a(0).health = 20;
        shield.w.actors[0].core.queue = with({Shield});
        shield.tick(BtnSelf);
        shield.run(gd.ward.healDuration + 1);
        check("a heal shield", shield.a(0).health);
    }
    for (int ice = 1; ice <= 2; ++ice) { // all shards together, however many there are
        Stage s;
        const u8 t = s.add({1.6f, 0}, 1);
        s.tick(); // whoever has just come has to let go of the button first
        for (int i = 0; i < ice; ++i) s.a(0).core.queue.add(Ice);
        s.a(0).core.queue.add(Life);
        const float harm = gd.elements[int(Ice)].damage * gd.shards.damageScaleMax * float(gd.shardCount(ice));
        s.run(gd.shards.chargeTime + 0.1f, BtnCast);
        s.a(t).health = 70;
        s.run(0.5f);
        const float healed = s.a(t).health - 70 + harm;
        if (std::abs(healed - gd.elements[int(Life)].heal) >= 0.5f) std::printf("    %d shards heal %g\n", gd.shardCount(ice), double(healed));
        CHECK(std::abs(healed - gd.elements[int(Life)].heal) < 0.5f);
    }
}
TEST(what_starts_at_your_body_spares_only_you) {
    auto check = [](const Losses& l) { CHECK(l[0] == 0 && !same(l[1], 0) && same(l[1], l[2])); };
    for (auto keys : {std::initializer_list<Element>{Water}, {Fire}, {Cold}, {Lightning}, {Arcane}, {Life}, {Earth}, {Water, Fire}, {Water, Cold}, {Earth, Fire}, {Arcane, Lightning}})
        for (u8 button : {BtnCast, BtnSelf}) {
            if (button == BtnSelf && *keys.begin() == Life) continue; // that is for the caster alone
            check(losses([&](Stage& s, u8 id) {
                if (id) s.a(id).core.pos = {3.5f, 0};
                s.queue(keys);
                s.run(0.3f, button);
                s.run(0.5f);
            }));
        }
    for (Magick m : {Magick::FrostNova, Magick::Earthquake})
        check(losses([&](Stage& s, u8 id) {
            if (id) s.a(id).core.pos = {3.5f, 0};
            cast(s, m);
            s.run(0.2f);
        }));
}
TEST(shields_never_hurt_a_caster_who_stands_still) {
    for (auto keys : {std::initializer_list<Element>{Shield}, {Shield, Fire}, {Shield, Lightning}, {Shield, Cold, Lightning}, {Shield, Water}, {Shield, Earth, Fire}, {Shield, Water, Cold}, {Shield, Arcane}, {Shield, Arcane, Lightning}, {Shield, Arcane, Fire}, {Shield, Life, Lightning}, {Shield, Life}})
    {
        Stage s;
        s.queue(keys);
        s.tick(BtnCast);
        CHECK(!s.w.structures.empty());
        s.run(5);
        CHECK(!s.w.structures.empty() && s.a(0).health == hp() && s.a(0).burn == 0 && s.a(0).wet == 0);
    }
}

TEST(self_cast_during_cooldown_is_remembered) {
    PlayerCore p;
    p.alive = true;
    p.cooldown = 0.15f;
    Arena arena = emptyArena();
    std::vector<Obb> none;
    StepEnv env{testData(), arena, none, {}};
    std::vector<CastEvent> out;
    InputCmd in;
    in.aim = {5, 0};
    in.presses[in.pressCount++] = Element::Fire;
    in.buttons = BtnSelf; // pressed for a single tick, too early
    stepCore(p, in, env, out);
    CHECK(out.empty());
    for (int i = 0; i < 12; ++i) stepCore(p, InputCmd{.aim = {5, 0}}, env, out);
    CHECK(out.size() == 1 && out[0].kind == CastKind::Self);
}

static std::vector<GameEvent> hitsOn(World& w, u8 id) {
    std::vector<GameEvent> v;
    for (const GameEvent& e : w.events)
        if (e.type == EventType::Hit && e.actor == id) v.push_back(e);
    return v;
}

TEST(hit_events_describe_single_and_sustained_hits) {
    Stage s;
    u8 t = s.add({6, 0});
    s.queue({Earth, Earth, Earth});
    s.run(1.2f, BtnCast);
    s.w.events.clear();
    s.run(0.6f);
    auto h = hitsOn(s.w, t);
    REQUIRE(h.size() == 1);
    CHECK(h[0].other == 0 && !(h[0].flags & (HitSustained | HitLethal)));
    CHECK(h[0].pos2.x > 0.99f && h[0].a > 0 && h[0].elems.has(Earth));
    CHECK(std::abs(float(h[0].value) / 10 - (hp() - s.a(t).health)) < 0.2f);

    Stage f;
    t = f.add({3, 0});
    f.queue({Fire, Fire, Fire});
    f.w.events.clear();
    f.run(1.0f, BtnCast);
    h = hitsOn(f.w, t);
    CHECK(h.size() >= 4 && h.size() <= 6); // a few summaries per second, not one per tick
    for (const GameEvent& e : h) CHECK((e.flags & HitSustained) && e.elems.has(Fire));
}
TEST(lethal_hit_comes_before_the_death) {
    Stage s;
    u8 t = s.add({6, 0});
    s.a(t).health = 5;
    s.queue({Earth});
    s.run(0.05f, BtnCast);
    s.w.events.clear();
    s.run(1.0f);
    int hit = -1, death = -1;
    for (int i = 0; i < int(s.w.events.size()); ++i) {
        const GameEvent& e = s.w.events[size_t(i)];
        if (e.type == EventType::Hit && (e.flags & HitLethal)) hit = i;
        if (e.type == EventType::Death) death = i;
    }
    CHECK(hit >= 0 && death > hit);
}

TEST(a_death_after_a_reflected_beam_does_not_mark_later_hits) {
    Stage s;
    u8 victim = s.add({20, 0}, 1), mate = s.add({5, 0});
    Actor& v = s.a(victim);
    v.lastHitBy = 0;
    v.lastHitAge = 0;
    v.lastHitReflected = true;
    s.w.damage(victim, kNoActor, 1000); // the circle finishes them
    REQUIRE(s.w.deaths.size() == 1);
    CHECK(s.w.deaths[0].killer == 0 && s.w.deaths[0].reflected);
    s.w.deaths.clear();
    s.a(mate).health = 1;
    s.queue({Earth});
    s.run(0.05f, BtnCast);
    s.run(1);
    REQUIRE(s.w.deaths.size() == 1);
    CHECK(!s.w.deaths[0].reflected);
}
