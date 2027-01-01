// How the controls respond: movement, sliding along walls, casts pressed too early.
#include "test.hpp"
#include "camera.hpp"
#include "world.hpp"
#include <functional>
#include <glm/gtc/matrix_transform.hpp>
#include <random>
using namespace wz;
using enum Element;

namespace {
struct Walker {
    Arena arena;
    std::vector<Obb> walls;
    PlayerCore p;
    std::vector<CastEvent> casts; // of the last step
    Walker() {
        arena.half = {90, 90};
        p.alive = true;
    }
    void step(u8 buttons = 0, vec2 aim = {20, 0}, std::initializer_list<Element> keys = {}) {
        InputCmd in;
        in.aim = aim;
        in.buttons = buttons;
        for (Element e : keys) in.presses[in.pressCount++] = e;
        casts.clear();
        stepCore(p, in, {testData(), arena, walls, {}}, casts);
        tickCoreStatus(p);
    }
    // Runs up to "ticks" steps and returns the first cast or failure
    std::optional<CastEvent> next(int ticks, u8 buttons = 0) {
        for (int i = 0; i < ticks; ++i) {
            step(buttons);
            if (!casts.empty()) return casts[0];
        }
        return {};
    }
    void box(vec2 pos, vec2 half) {
        Obstacle o;
        o.box = {pos, 0, half};
        arena.obstacles.push_back(o);
    }
};
int ticks(float seconds) { return int(seconds * kTickRate + 0.5f); }
}

TEST(walking_starts_quickly_and_stops_short) {
    const auto& w = testData().wizard;
    Walker x;
    x.step(BtnMove);
    CHECK(glm::length(x.p.vel) > 0.5f && glm::length(x.p.vel) < w.moveSpeed * 0.5f);
    for (int i = 0; i < ticks(w.accelTime); ++i) x.step(BtnMove);
    CHECK(std::abs(glm::length(x.p.vel) - w.moveSpeed) < 0.01f); // the top speed is what it always was
    vec2 at = x.p.pos;
    for (int i = 0; i < ticks(w.stopTime) + 1; ++i) x.step();
    CHECK(glm::length(x.p.vel) == 0);
    CHECK(glm::length(x.p.pos - at) < 0.3f);
}
TEST(running_wizards_turn_around_in_time_to_put_a_wall_behind_them) {
    auto turned = [](u8 button, std::initializer_list<Element> keys, float seconds) { // how far, after the cursor jumped behind the wizard
        Walker x;
        x.step(0, {20, 0}, keys);
        for (int i = 0; i < 30; ++i) x.step(BtnMove | button);
        const float before = x.p.facing;
        for (int i = 0; i < ticks(seconds); ++i) x.step(BtnMove | button, x.p.pos + vec2(-8, 0.1f));
        return std::abs(wrapAngle(x.p.facing - before));
    };
    CHECK(turned(0, {}, 0.14f) > 3.1f);
    CHECK(turned(0, {Shield, Earth}, 0.14f) > 3.1f); // with the elements ready as well
    CHECK(turned(BtnCast, {Earth}, 0.14f) < 2.4f);   // but not while a rock is being charged
}
TEST(walking_ends_calmly_at_the_cursor) {
    Walker x;
    float furthest = 0;
    for (int i = 0; i < 120; ++i) {
        x.step(BtnMove, {4, 0});
        furthest = std::max(furthest, x.p.pos.x);
    }
    CHECK(furthest <= 4.001f && furthest > 3.8f);
    CHECK(glm::length(x.p.vel) < 0.01f);
}
TEST(wizards_slide_along_walls) {
    const float speed = testData().wizard.moveSpeed;
    for (float deg : {80.f, 60.f, 45.f, 30.f}) {
        Walker x;
        x.box({5, 0}, {0.5f, 60});
        x.p.pos = {3.9f, -20};
        vec2 d = dirFromAngle(deg * kPi / 180);
        for (int i = 0; i < 20; ++i) x.step(BtnMove, x.p.pos + d * 8.f);
        vec2 from = x.p.pos;
        for (int i = 0; i < 60; ++i) x.step(BtnMove, x.p.pos + d * 8.f);
        float v = glm::length(x.p.pos - from);
        CHECK(v > speed * std::min(0.98f, std::sin(deg * kPi / 180) * 1.3f));
        CHECK(v < speed * 1.01f);
        CHECK(x.p.pos.x < 3.95f);
    }
}
TEST(small_cover_is_walked_around_but_long_walls_are_not) {
    Walker x;
    x.box({5, 0}, {0.8f, 0.8f});
    for (int i = 0; i < ticks(3); ++i) x.step(BtnMove, {10, 0});
    CHECK(glm::length(x.p.pos - vec2(10, 0)) < 0.5f);
    Walker pillar;
    Obstacle o;
    o.isCircle = true, o.radius = 0.95f, o.box = {{5, 0}, 0, {0.95f, 0.95f}};
    pillar.arena.obstacles.push_back(o);
    for (int i = 0; i < ticks(3); ++i) pillar.step(BtnMove, {10, 0});
    CHECK(glm::length(pillar.p.pos - vec2(10, 0)) < 0.5f);
    Walker wall;
    wall.box({5, 0}, {0.5f, 12});
    for (int i = 0; i < ticks(3); ++i) wall.step(BtnMove, {10, 0});
    CHECK(std::abs(wall.p.pos.y) < 0.1f && wall.p.pos.x < 4);
    Walker corner; // an L: stops, no shaking
    corner.box({5, 0}, {0.4f, 4});
    corner.box({0, 4.4f}, {5.4f, 0.4f});
    for (int i = 0; i < ticks(2); ++i) corner.step(BtnMove, {9, 9});
    vec2 at = corner.p.pos;
    float moved = 0;
    for (int i = 0; i < 60; ++i) {
        vec2 b = corner.p.pos;
        corner.step(BtnMove, {9, 9});
        moved += glm::length(corner.p.pos - b);
    }
    CHECK(glm::length(at - corner.p.pos) < 0.05f && moved < 0.3f);
}
// Walks towards the cursor among spell walls. The last part of the way must be calm: no trembling on the spot.
struct Tremble { int shaking = 0, inside = 0, cases = 0; };
static Tremble walkAmong(const std::function<void(Walker&, std::mt19937&)>& build) {
    Tremble r;
    std::mt19937 rnd(11);
    std::uniform_real_distribution<float> u(0, 1);
    for (int n = 0; n < 400; ++n) {
        Walker x;
        build(x, rnd);
        vec2 aim = dirFromAngle(u(rnd) * 2 * kPi) * (2 + 12 * u(rnd));
        for (int i = 0; i < 80; ++i) x.step(BtnMove, aim);
        float path = 0, swing = 0;
        const vec2 start = x.p.pos;
        int turns = 0;
        vec2 last{0};
        for (int i = 0; i < 40; ++i) {
            vec2 b = x.p.pos;
            x.step(BtnMove, aim);
            vec2 d = x.p.pos - b;
            path += glm::length(d);
            swing = std::max(swing, glm::length(x.p.pos - start));
            turns += glm::dot(d, last) < -1e-7f;
            last = d;
        }
        ++r.cases;
        if (turns > 5 && path > 0.1f && swing > 0.03f) ++r.shaking; // less than 3 cm nobody sees
        if (x.arena.blocked(x.p.pos, 0.55f)) ++r.inside;
    }
    return r;
}
TEST(walls_never_make_a_wizard_tremble) {
    const GameData& gd = testData();
    using Rnd = std::mt19937;
    auto u = [](Rnd& r, float a, float b) { return std::uniform_real_distribution<float>(a, b)(r); };
    auto cast = [&](Walker& x, vec2 at, float facing) {
        for (const Obb& b : planStructure(spell({Shield, Earth}), at, facing, false, gd, x.arena).boxes) x.walls.push_back(b);
    };
    auto obstacle = [&](Walker& x, Rnd& r) { // somewhere close, but not on the wizard
        float d = u(r, 0.65f, 2.5f), a = u(r, 0, 6.28f);
        vec2 half{u(r, 0.8f, 3), u(r, 0.8f, 3)};
        Obstacle o;
        o.box = {dirFromAngle(a) * (d + half.x), a, half};
        x.arena.obstacles.push_back(o);
    };
    auto ringAt = [&](Walker& x, Rnd& r, vec2 at) { // as it was before walls were fitted to their surroundings: the worst case
        const auto& w = gd.solidWall;
        const float radius = 3;
        float turn = u(r, 0, 6.28f);
        for (int i = 0; i < 8; ++i) {
            float a = turn + float(i) * kPi / 4;
            x.walls.push_back({at + dirFromAngle(a) * radius, a + kPi / 2, {radius * std::tan(kPi / 8) * 0.98f, w.halfThickness}});
        }
    };
    const std::pair<const char*, std::function<void(Walker&, Rnd&)>> setups[] = {
        {"one wall", [&](Walker& x, Rnd& r) { cast(x, {0, 0}, u(r, 0, 6.28f)); }},
        {"wall beside an obstacle", [&](Walker& x, Rnd& r) { obstacle(x, r); cast(x, {0, 0}, u(r, 0, 6.28f)); }},
        {"walls of two wizards all around", [&](Walker& x, Rnd& r) { const float to = u(r, 0, 6.28f); cast(x, {0, 0}, to), cast(x, {0, 0}, to + kPi); }},
        {"the same beside an obstacle", [&](Walker& x, Rnd& r) { obstacle(x, r); const float to = u(r, 0, 6.28f); cast(x, {0, 0}, to), cast(x, {0, 0}, to + kPi); }},
        {"ring through an obstacle", [&](Walker& x, Rnd& r) { obstacle(x, r); ringAt(x, r, {0, 0}); }},
        {"ring raised on a wizard", [&](Walker& x, Rnd& r) { ringAt(x, r, {u(r, -3.2f, 3.2f), u(r, -3.2f, 3.2f)}); }},
        {"ring raised on a wizard beside an obstacle", [&](Walker& x, Rnd& r) { obstacle(x, r); ringAt(x, r, {u(r, -3.2f, 3.2f), u(r, -3.2f, 3.2f)}); }},
        {"three walls of three wizards", [&](Walker& x, Rnd& r) { for (int i = 0; i < 3; ++i) cast(x, {0, 0}, u(r, 0, 6.28f)); }},
        {"three walls criss-cross", [&](Walker& x, Rnd& r) { for (int i = 0; i < 3; ++i) x.walls.push_back({{u(r, -2.5f, 2.5f), u(r, -2.5f, 2.5f)}, u(r, 0, 6.28f), {2.3f, 0.4f}}); }},
    };
    for (auto& [name, build] : setups) {
        Tremble t = walkAmong(build);
        std::printf("    %s: %d of %d shake, %d inside an obstacle\n", name, t.shaking, t.cases, t.inside);
        CHECK(t.shaking == 0);
        CHECK(t.inside == 0);
    }
}
TEST(casts_pressed_shortly_before_the_end_of_an_action_are_carried_out) {
    const auto& gd = testData();
    struct { u8 button; float recovery; } first[] = {{BtnCast, gd.castCooldown}, {BtnSelf, gd.self.cooldown}};
    for (auto [button, recovery] : first)
        for (int early = 1; early <= ticks(recovery) - 2; ++early) {
            Walker x;
            x.step(0, {20, 0}, {Lightning});
            x.step(button);
            CHECK(x.casts.size() == 1);
            x.step(0, {20, 0}, {Fire});
            for (int i = 2; i < ticks(recovery) - early; ++i) x.step();
            x.step(BtnSelf);
            auto c = !x.casts.empty() ? std::optional(x.casts[0]) : x.next(60);
            REQUIRE(c.has_value()); // carried out or refused, but never silently lost
            if (early <= ticks(gd.wizard.inputBuffer) - 1) CHECK(c->kind == CastKind::Self && c->spell.count(Fire) == 1);
            if (early > ticks(gd.wizard.inputBuffer) + 1) CHECK(c->kind == CastKind::Fail && c->fail == CastFail::TooEarly && x.p.queue.n == 1);
        }
}
TEST(casts_wait_for_the_end_of_a_freeze) {
    struct { float freeze; int held; bool waits; } cases[] = {{0.15f, 1, true}, {1, 1, false}, {1, 50, true}}; // pressed shortly before its end, far too early, and held for as long as it takes
    for (auto& c : cases) {
        const u8 button = c.held > 1 ? BtnCast : BtnSelf;
        Walker x;
        x.step(0, {20, 0}, {Fire});
        x.p.freeze = c.freeze;
        for (int i = 0; i < c.held; ++i) {
            x.step(button);
            CHECK(x.casts.empty() == c.waits);
        }
        if (!c.waits) {
            CHECK(x.casts.size() == 1 && x.casts[0].kind == CastKind::Fail && x.p.queue.n == 1); // the elements stay
            continue;
        }
        const auto cast = x.next(30, c.held > 1 ? button : u8(0));
        CHECK(cast && cast->kind == (c.held > 1 ? CastKind::SustainStart : CastKind::Self));
    }
}
TEST(elements_pressed_after_an_early_cast_belong_to_the_next_spell) {
    Walker x;
    x.step(0, {20, 0}, {Lightning});
    x.step(BtnCast);
    for (int i = 0; i < ticks(testData().castCooldown) - 13; ++i) x.step();
    x.step(0, {20, 0}, {Fire});
    x.step(BtnSelf);
    x.step(0, {20, 0}, {Earth, Earth});
    auto c = x.next(30);
    REQUIRE(c.has_value());
    CHECK(c->kind == CastKind::Self && c->spell.n == 1 && c->spell.has(Fire));
    CHECK(x.p.queue.n == 2 && x.p.queue.count(Earth) == 2);
}
TEST(failed_casts_say_why_and_keep_the_elements) {
    Walker x;
    x.step(BtnSelf);
    CHECK(x.casts.size() == 1 && x.casts[0].fail == CastFail::EmptyQueue);
    x.step(0, {20, 0}, {Fire});
    x.step(BtnMagick);
    CHECK(x.casts.size() == 1 && x.casts[0].fail == CastFail::NoMagick);
    x.step(0, {20, 0}, {Lightning, Arcane});
    x.p.magickCd[int(Magick::Haste)] = 5;
    x.step(BtnMagick);
    CHECK(x.casts.size() == 1 && x.casts[0].fail == CastFail::MagickCooldown && x.casts[0].magick == Magick::Haste);
    CHECK(x.p.queue.n == 3);
    x.p.magickCd[int(Magick::Haste)] = 0.1f; // nearly ready: waits for it
    x.step(BtnMagick);
    auto c = x.next(20);
    CHECK(c && c->kind == CastKind::Magick);
    // The server ignores failures: no event, and spawn protection stays
    Arena a;
    a.half = {40, 40};
    World w(testData(), a);
    u8 id = w.addActor(0, false);
    w.spawn(id, {{0, 0}, 0});
    w.events.clear();
    InputCmd in;
    in.buttons = BtnSelf;
    w.applyInput(id, in);
    CHECK(w.events.empty() && w.actors[id].protect > 0);
}

// ---------------------------------------------------------------- camera

TEST(camera_leans_towards_the_cursor_without_overshooting) {
    CameraRig c;
    float height = 2 * std::tan(21 * kPi / 180) * kCameraDistance, last = 0;
    for (int i = 0; i < 240; ++i) {
        c.update(1 / 60.f, {0, 0}, {1, 0}, 1, {0, 0});
        CHECK(c.focus().x >= last - 1e-5f); // never swings back
        last = c.focus().x;
    }
    CHECK(std::abs(last - 0.15f * height) < 0.01f);
    CameraRig still, half;
    for (int i = 0; i < 120; ++i) still.update(1 / 60.f, {0, 0}, {0.1f, 0.1f}, 1, {0, 0}), half.update(1 / 60.f, {0, 0}, {1, 0}, 0.5f, {0, 0});
    CHECK(glm::length(still.focus()) < 1e-4f); // dead zone
    CHECK(std::abs(half.focus().x - last / 2) < 0.01f);
}
TEST(camera_moves_the_same_at_every_frame_rate) {
    auto run = [](int fps) {
        CameraRig c;
        for (int i = 0; i < fps / 5; ++i) c.update(1.f / float(fps), {3, 2}, {0.5f, -0.8f}, 1, {28, 18});
        return c.focus();
    };
    CHECK(glm::length(run(30) - run(240)) < 0.002f);
    CHECK(glm::length(run(60) - run(1000)) < 0.002f);
}
TEST(camera_stays_on_the_map_and_keeps_the_wizard_in_view) {
    for (vec2 half : {vec2(28, 18), vec2(23, 23), vec2(46, 35)})
        for (float distance : {16.f, kCameraDistance, 34.f})
            for (vec2 at : {vec2(-1, -1), vec2(1, 1), vec2(1, -1), vec2(0, 0), vec2(0, 1)})
                for (vec2 cursor : {vec2(-1.7f, 1), vec2(1.7f, -1), vec2(0, 0)}) {
                    CameraRig c;
                    c.wantedDistance = distance;
                    vec2 wizard = at * (half - 0.6f);
                    for (int i = 0; i < 200; ++i) c.update(1 / 60.f, wizard, cursor, 1, half);
                    glm::vec3 view = groundInView(distance);
                    vec2 d = wizard - c.focus();
                    CHECK(std::abs(d.x) < view.x - 2 && d.y > -view.y + 2 && d.y < view.z - 1.5f);
                    if (view.x < half.x) CHECK(std::abs(c.focus().x) + view.x < half.x + 4.1f);
                }
}
TEST(every_screen_shows_the_same_frame) {
    for (glm::vec2 s : {glm::vec2(1920, 1080), glm::vec2(2560, 1080), glm::vec2(1024, 768), glm::vec2(1920, 1200)}) {
        glm::vec4 f = commonFrame(s);
        CHECK(std::abs(f.z / f.w - 16.f / 9) < 1e-3f && f.x >= -1e-3f && f.y >= -1e-3f);
        float perPixel = std::tan(cameraFov(s.x / s.y) / 2) / (s.y / 2); // slope per pixel
        CHECK(std::abs(perPixel * f.w / 2 - std::tan(21 * kPi / 180)) < 1e-4f);
    }
}
TEST(nothing_on_the_screen_is_left_out) { // scenery, plants and lights must be there before they come into view
    for (float aspect : {4.f / 3, 16.f / 10, 16.f / 9, 21.f / 9, 32.f / 9})
        for (float d : {16.f, kCameraDistance, 34.f}) {
            glm::vec3 focus{5, kLookHeight, -3}, eye = focus + glm::vec3(0, std::sin(kCameraPitch), std::cos(kCameraPitch)) * d;
            glm::mat4 m = glm::perspective(cameraFov(aspect), aspect, 2.f, 220.f) * glm::lookAt(eye, focus, {0, 1, 0});
            ViewSides sides(m);
            float far_ = farthestGround(d, aspect), seen = 0;
            int left = 0;
            for (float z = -80; z <= 80; z += 0.5f)
                for (float x = -100; x <= 100; x += 0.5f) {
                    glm::vec3 p{x, 0, z};
                    glm::vec4 c = m * glm::vec4(p, 1);
                    if (c.w > 0 && std::abs(c.x) <= c.w && std::abs(c.y) <= c.w) {
                        CHECK(sides.sees(p, 0));
                        CHECK(sides.sees(p + glm::vec3(1.9f, 0, 0), 2) && sides.sees(p - glm::vec3(0, 0, 1.9f), 2)); // the edge of something bigger
                        CHECK(sides.sees(p + glm::vec3(30, 20, -30), p, 0)); // something high up far away whose shadow falls here
                        seen = std::max(seen, glm::length(vec2(p.x - focus.x, p.z - focus.z)));
                    } else left += !sides.sees(p, 1);
                }
            CHECK(left > 1000); // and it does leave things out
            CHECK(seen <= far_ + 0.01f && seen > far_ - 1.5f); // shadows reach into the corners
        }
}
