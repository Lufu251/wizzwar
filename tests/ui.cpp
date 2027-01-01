// The interface without a window: where things go, whether they can be read, what they say
#include "test.hpp"
#include "damage.hpp"
#include "effects.hpp"
#include "hudlayout.hpp"
#include "keys.hpp"
#include "match.hpp"
#include "mixture.hpp"
#include "news.hpp"
#include "wheel.hpp"
#include <map>
#include <random>
#include <set>
using namespace wz;
using enum Element;

// ---------------------------------------------------------------- layout

struct Screen { float w, h; };
static constexpr Screen kScreens[] = {{1920, 1080}, {1280, 720}, {2560, 1440}, {3840, 2160}, {1920, 1200}, {2560, 1080}, {3440, 1440}, {1280, 1024}, {1024, 768}, {800, 500}, {800, 1200}};
static constexpr float kSizes[] = {0.6f, 0.8f, 1, 1.3f, 1.6f};

template <class F> static void everyLayout(F&& f) {
    for (Screen s : kScreens)
        for (float size : kSizes)
            for (int magicks : {0, 3, 5, kMagickCount})
                for (int below = 0; below < 7; ++below) // up to three points, everybody with rounds, everybody in the night, the same with the Lich
                    for (bool keys : {true, false}) {
                        const float scale = std::max(std::min(s.h / 1080, s.w / 1500) * size, 0.4f); // as in Ui::begin
                        HudWants w{magicks, keys, below < 4 ? below : 0, below >= 4, below == 4, below == 6};
                        f(HudLayout({s.w, s.h}, scale, w), s, w, size);
                    }
}

TEST(hud_fits_on_every_screen) {
    int bad = 0;
    everyLayout([&](const HudLayout& l, Screen s, const HudWants& w, float size) {
        // Nothing leaves the screen or overlaps
        std::vector<Box> all = l.zones();
        all.push_back(l.news);
        all.push_back(l.banner);
        for (const Box& b : all) bad += b.x0 < -0.5f || b.y0 < -0.5f || b.x1 > s.w + 0.5f || b.y1 > s.h + 0.5f;
        if (l.death.overlaps(l.magicks) || l.lesson.empty()) std::printf("    %gx%g at %g, %d magicks: death or lesson\n", double(s.w), double(s.h), double(size), w.magicks);
        bad += l.death.overlaps(l.magicks) || l.lesson.overlaps(l.queue) || l.lesson.overlaps(l.keys) || l.lesson.overlaps(l.feed);
        if (w.magicks > 5) return; // more than that is a rule nobody has made yet
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t k = i + 1; k < all.size(); ++k)
                if (all[i].overlaps(all[k])) {
                    if (++bad < 6) std::printf("    %gx%g at %g: %zu (%g %g %g %g) and %zu (%g %g %g %g)\n", double(s.w), double(s.h), double(size), i, double(all[i].x0), double(all[i].y0), double(all[i].x1), double(all[i].y1), k, double(all[k].x0), double(all[k].y0), double(all[k].x1), double(all[k].y1));
                }
        // Around the wizard, who is near the middle, there is never anything that stays
        const glm::vec2 c = l.frame.middle();
        const Box fight{c.x - l.frame.width() * 0.25f, c.y - l.frame.height() * 0.11f, c.x + l.frame.width() * 0.25f, c.y + l.frame.height() * 0.14f};
        for (const Box& b : l.zones()) CHECK(!b.overlaps(fight));
        // Arrows at the edge never lie on other things
        const float r = 22 * l.scale;
        for (int i = 0; i < 72; ++i) {
            const float a = 2 * kPi * float(i) / 72;
            const glm::vec2 dir{std::cos(a), std::sin(a)}, p = l.atEdge(dir * 3.f, r);
            CHECK(l.frame.holds(p));
            for (const Box& b : l.taken()) CHECK(!b.holds(p));
            CHECK(glm::dot(glm::normalize(p - l.frame.middle()), dir) > 0.999f); // still points the right way
        }
        // There is room for the effects that occur
        if (w.magicks > 3) return;
        const auto harm = l.cells(l.harm, 2, true), help = l.cells(l.help, 4, false);
        CHECK(harm.at.size() == 2);
        CHECK(help.at.size() >= (l.scale * 1920 / l.frame.width() > 1.31f ? 3u : 4u));
        if (!l.compact) CHECK(harm.names && l.cells(l.help, 2, false).names);
        for (const auto& e : {harm, help})
            for (size_t i = 0; i < e.at.size(); ++i) {
                for (size_t k = i + 1; k < e.at.size(); ++k) CHECK(!e.at[i].overlaps(e.at[k]));
                for (const Box& z : {l.queue, l.health, l.magicks, l.keys, l.hint}) CHECK(!e.at[i].overlaps(z));
            }
    });
    CHECK(bad == 0);
}
// A line that breaks at one scale and not at the next one made the lobby jump between two sizes in every picture
TEST(panels_find_a_size_and_keep_it) {
    std::mt19937 rng(5);
    for (int round = 0; round < 2000; ++round) {
        PanelFit fit;
        const float most = std::uniform_real_distribution(0.5f, 2.f)(rng), room = std::uniform_real_distribution(400.f, 1400.f)(rng);
        float need = 0;
        for (int content = 0; content < 4; ++content) {
            const float height = room / most * std::uniform_real_distribution(0.8f, 1.5f)(rng);
            const uint32_t seed = rng();
            auto lines = [&](float scale) { return float((seed ^ uint32_t(scale * 100 + 0.5f) * 2654435761u) >> 30) * 24; }; // up to three lines more, by no rule
            float before = 0;
            int changes = 0;
            for (int picture = 0; picture < 400; ++picture) {
                const float scale = fit.next(most, need, room);
                CHECK(scale > 0 && scale <= most);
                if (picture > 100) changes += scale != before;
                before = scale;
                need = height + lines(scale);
            }
            CHECK(changes == 0);
            CHECK(need * before <= room + 0.01f);
        }
        const float same = fit.next(most, need, room);
        fit.next(most, 100, room); // nearly empty
        CHECK(fit.next(most, 100, room) == most);
        CHECK(same <= most);
        fit.reset(); // opened again, with the height of last time
        fit.next(most, 3 * room / most, room);
        CHECK(fit.next(most, 100, room) == most);
    }
}
TEST(lobby_has_a_line_for_everybody) {
    for (int blue = 0; blue <= kMaxPlayers; ++blue)
        for (int red = 0; blue + red <= kMaxPlayers; ++red) {
            const auto lines = teamLines(blue, red);
            CHECK(lines[0] >= blue && lines[1] >= red);
            CHECK(lines[0] + lines[1] == kMaxPlayers); // what is below them stays where it is
        }
    CHECK(teamLines(1, 0) == (std::array{4, 4}));
    CHECK(teamLines(7, 1) == (std::array{7, 1}));
}
TEST(hud_text_is_never_small_and_keeps_growing_with_the_setting) {
    CHECK(look::small >= 20);
    float before = 0;
    for (float size : kSizes) {
        const HudLayout l({1920, 1080}, size, {});
        CHECK(l.scale > before && std::abs(l.scale - size) < 0.001f);
        before = l.scale;
    }
}

// ---------------------------------------------------------------- colours

TEST(colours_can_be_read_on_every_map) {
    using namespace look;
    for (Colour ground : {rgba(255, 255, 255), rgba(0, 0, 0), rgba(230, 240, 255), rgba(214, 120, 40), rgba(120, 170, 80)}) { // snow, night, ice, roofs, grass
        for (Colour under : {plate, plateSoft}) {
            const Colour back = over(under, ground);
            for (Colour t : {white, bright, soft, gold, good, warn, bad, strange, team(0).text, team(1).text}) CHECK(contrast(t, back) >= 4.5f);
            for (Colour e : element) CHECK(contrast(e, back) >= 3);
        }
    }
    for (Colour under : {night, ink, panel, card, raised}) {
        for (Colour t : {white, bright, soft, gold, good, warn, bad}) CHECK(contrast(t, under) >= 4.5f);
        for (Colour e : element) CHECK(contrast(e, under) >= 3);
    }
    for (Colour under : {panel, card}) CHECK(contrast(quiet, under) >= 4.5f);
    CHECK(contrast(onGold, gold) >= 7);
    for (const TeamColours& c : teamColours)
        for (const Team& t : c.team) {
            CHECK(contrast(white, t.fill) >= 4.5f);
            for (Colour under : {panel, card, over(plateSoft, white)}) CHECK(contrast(t.text, under) >= 4.5f);
        }
}
// How a colour looks to somebody with a colour blindness (Machado and others, 2009), linear light
static glm::vec3 seenBy(int kind, glm::vec3 c) {
    static const float m[3][9] = {{0.152286f, 1.052583f, -0.204868f, 0.114503f, 0.786281f, 0.099216f, -0.003882f, -0.048116f, 1.051998f},   // protanopia
                                  {0.367322f, 0.860646f, -0.227968f, 0.280085f, 0.672501f, 0.047413f, -0.011820f, 0.042940f, 0.968881f},    // deuteranopia
                                  {1.255528f, -0.076749f, -0.178779f, -0.078411f, 0.930809f, 0.147602f, 0.004733f, 0.691367f, 0.303900f}};  // tritanopia
    const float* k = m[kind];
    return glm::clamp(glm::vec3(k[0] * c.r + k[1] * c.g + k[2] * c.b, k[3] * c.r + k[4] * c.g + k[5] * c.b, k[6] * c.r + k[7] * c.g + k[8] * c.b), glm::vec3(0), glm::vec3(1));
}
static glm::vec3 lab(glm::vec3 c) {
    const glm::vec3 xyz{(0.4124f * c.r + 0.3576f * c.g + 0.1805f * c.b) / 0.9505f, 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b, (0.0193f * c.r + 0.1192f * c.g + 0.9505f * c.b) / 1.089f};
    auto f = [](float t) { return t > 0.008856f ? std::cbrt(t) : 7.787f * t + 16.f / 116; };
    return {116 * f(xyz.y) - 16, 500 * (f(xyz.x) - f(xyz.y)), 200 * (f(xyz.y) - f(xyz.z))};
}
TEST(colours_of_the_teams_stay_apart_for_the_colour_blind) {
    auto apart = [](int set, int kind) {
        const look::Team* t = look::teamColours[size_t(set)].team;
        float least = 1000;
        for (glm::vec3 a : t[0].robe)
            for (glm::vec3 b : t[1].robe) least = std::min(least, glm::distance(lab(seenBy(kind, a)), lab(seenBy(kind, b))));
        return least;
    };
    for (int kind : {0, 1}) CHECK(apart(1, kind) > 60); // blue and orange, for the most common kinds
    CHECK(apart(0, 2) > 60);                            // blue and red already works for the rare third kind
    for (glm::vec3 a : look::teamColours[2].team[0].robe) // purple and yellow: without any colour at all
        for (glm::vec3 b : look::teamColours[2].team[1].robe) CHECK(lab(b).x - lab(a).x > 40);
}

TEST(colours_of_the_elements_stay_apart) {
    auto linear = [](look::Colour c) {
        glm::vec3 v;
        for (int i = 0; i < 3; ++i) {
            const float x = float(c >> (8 * i) & 255) / 255;
            v[i] = x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
        }
        return v;
    };
    float least = 1000, blind = 1000;
    for (int a = 0; a < kElementCount; ++a)
        for (int b = a + 1; b < kElementCount; ++b) {
            const glm::vec3 x = linear(look::element[a]), y = linear(look::element[b]);
            const float d = glm::distance(lab(x), lab(y));
            if (d < 30) std::printf("    %s and %s: %.0f\n", elementName(Element(a)), elementName(Element(b)), double(d));
            least = std::min(least, d);
            blind = std::min({blind, glm::distance(lab(seenBy(0, x)), lab(seenBy(0, y))), glm::distance(lab(seenBy(1, x)), lab(seenBy(1, y)))});
        }
    CHECK(least > 30); // 2 can just be seen side by side
    CHECK(blind > 11); // here the shape has to help: every element has its own
}

TEST(red_is_always_the_enemy) {
    const look::Team* t = look::teamColours[0].team; // blue, red
    for (int own : {0, 1}) {
        look::ownTeam = own;
        CHECK(look::team(own).fill == t[0].fill && look::team(1 - own).fill == t[1].fill);
        CHECK(look::teamTitle(own) == "Your team" && look::teamTitle(1 - own) == "Enemy team");
    }
    look::ownTeam = -1; // in the lobby the teams keep their names and colours
    CHECK(look::team(0).fill == t[0].fill && look::team(1).fill == t[1].fill && look::teamTitle(1) == "Red team");
    for (int own = 0; own < kMaxPlayers; ++own) { // everyone for themselves: we are blue, and nobody shares a colour
        look::ownSlot = own;
        CHECK(look::colourPlace(own) == 0);
        std::set<int> all;
        for (int s = 0; s < kMaxPlayers; ++s) all.insert(look::colourPlace(s));
        CHECK(all.size() == size_t(kMaxPlayers) && *all.rbegin() == kMaxPlayers - 1);
    }
    look::ownSlot = -1;
}

// ---------------------------------------------------------------- messages

TEST(news_never_replace_each_other) {
    std::mt19937 rng(5);
    for (int round = 0; round < 30; ++round) {
        Lane lane(1 + rng() % 3, 1);
        const int count = 12;
        std::map<std::string, float> seen;
        int told = 0;
        for (float t = 0; t < 60; t += 1 / 60.f) {
            if (told < count && rng() % 12 == 0) {
                News n{"m" + std::to_string(told++)};
                n.weight = int(rng() % 3);
                lane.tell(n);
            }
            lane.update(1 / 60.f);
            for (const News& n : lane.shown())
                if (n.leaving < 0) seen[n.text] += 1 / 60.f;
        }
        CHECK(seen.size() == size_t(count) && lane.shown().empty() && lane.waiting() == 0);
        for (const auto& [text, time] : seen) CHECK(time > 0.95f);
    }
}
TEST(news_with_the_same_key_change_their_words) {
    Lane lane(1, 1);
    News a{"30 seconds"};
    a.key = "time";
    lane.tell(a);
    lane.tell(News{"Point A is ours"});
    lane.update(0.5f);
    a.text = "29 seconds";
    lane.tell(a);
    REQUIRE(lane.shown().size() == 1);
    CHECK(lane.shown()[0].text == "29 seconds" && lane.shown()[0].age <= 0.5f && lane.waiting() == 1);
    News important{"The match is over"};
    important.weight = 5;
    lane.tell(important);
    lane.forget("time");
    for (int i = 0; i < 30; ++i) lane.update(1 / 60.f);
    REQUIRE(lane.shown().size() == 1);
    CHECK(lane.shown()[0].text == "The match is over"); // before the older one
}

// ---------------------------------------------------------------- the wheel behind a key

TEST(wheel_a_short_press_and_a_choice) {
    Wheel w(5);
    const float dt = 1 / 60.f;
    CHECK(!w.update(dt, false, false, {0, 0}, 50));
    auto c = w.update(dt, true, false, {10, 10}, 50); // down and up again within one picture
    CHECK(c && c->tap);
    CHECK(!w.update(dt, true, true, {10, 10}, 50) && !w.visible());
    for (int i = 0; i < 20; ++i) CHECK(!w.update(dt, false, true, {10, 10}, 50));
    CHECK(w.visible());
    for (int item = 0; item < 5; ++item) {
        const glm::vec2 at = glm::vec2(10, 10) + Wheel::direction(item, 5) * 80.f;
        w.update(dt, false, true, at, 50);
        CHECK(w.item() == item);
    }
    c = w.update(dt, false, false, glm::vec2(10, 10) + Wheel::direction(2, 5) * 80.f, 50);
    CHECK(c && !c->tap && c->item == 2 && !w.held());
    // Back in the middle: nothing happens
    w.update(dt, true, true, {0, 0}, 50);
    for (int i = 0; i < 20; ++i) w.update(dt, false, true, {0, 0}, 50);
    c = w.update(dt, false, false, {5, 0}, 50);
    CHECK(c && !c->tap && c->item == -1);
    // A quick flick is a choice too
    w.update(dt, true, true, {0, 0}, 50);
    c = w.update(dt, false, false, {0, -90}, 50);
    CHECK(c && c->item == 0);
    w.update(dt, true, true, {0, 0}, 50);
    w.cancel();
    CHECK(!w.update(dt, false, false, {0, 0}, 50));
}

// ---------------------------------------------------------------- what is on us, and what hurt us

// A wizard at the origin, others where they are needed, and what their player would see
struct Field {
    Arena arena;
    World w;
    Effects effects;
    DamageLog log;
    GameEvent death;
    u32 seq = 0;
    std::array<InputCmd, kMaxPlayers> hold{};
    static Arena empty() { Arena a; a.half = {40, 40}; return a; }
    explicit Field(Arena a = empty()) : arena(std::move(a)), w(testData(), arena) { add({0, 0}); }
    u8 add(vec2 pos, u8 team = 0) {
        const u8 id = w.addActor(team, false);
        w.spawn(id, {pos, angleOf(vec2(0.001f, 0) - pos)}); // looks at the middle
        w.actors[id].protect = 0;
        hold[id].aim = {0, 0};
        return id;
    }
    void step() {
        for (u8 i = 0; i < kMaxPlayers; ++i) {
            if (!w.actors[i].used) continue;
            hold[i].seq = ++seq;
            hold[i].viewTick = w.tick;
            w.applyInput(i, hold[i]);
            hold[i].pressCount = 0;
            hold[i].buttons &= BtnCast;
        }
        const bool burning = w.actors[0].burn > 0;
        w.step();
        for (const GameEvent& e : w.events) {
            log.onEvent(e, 0, burning, false);
            if (e.type == EventType::Death && e.actor == 0) death = e;
        }
        w.events.clear();
        w.deaths.clear();
        log.update(kDt);
        const Actor& a = w.actors[0];
        effects.update(a.core, {a.wet, a.burn, a.resistMask ? a.resistTime : 0, a.regenTime, a.protect}, u16(a.resistMask | (a.regenTime > 0 ? 1 << int(Life) : 0)));
    }
    void run(float seconds) {
        for (int i = 0; i < int(seconds * kTickRate + 0.5f); ++i) step();
    }
    void cast(u8 who, std::initializer_list<Element> e, u8 button, vec2 aim, float holdFor = 0) {
        hold[who].aim = aim;
        run(0.25f); // turns there
        for (Element x : e) hold[who].presses[hold[who].pressCount++] = x;
        step();
        hold[who].buttons = button;
        step();
        if (holdFor > 0) run(holdFor);
        hold[who].buttons = 0;
        run(0.1f);
    }
    DeathStory story() const { return deathStory(death, 0, [](u8 id) { return "P" + std::to_string(id); }, false, false); }
};

TEST(effects_count_down_like_on_the_server) {
    Field f;
    f.w.actors[0].protect = 1;
    f.step();
    CHECK(f.effects.find(Effect::Kind::Safe));
    f.run(1.1f);
    CHECK(f.effects.all().empty());
    f.cast(0, {Shield, Fire}, BtnSelf, {5, 0});
    const Effect* resist = f.effects.find(Effect::Kind::Resist);
    REQUIRE(resist);
    CHECK(resist->mask == 1 << int(Fire));
    CHECK(guardOf(resist->mask, Fire) == Guard::Half);
    CHECK(resist->left > testData().ward.resistanceDuration - 0.3f && std::abs(resist->full - testData().ward.resistanceDuration) < 0.1f);
    f.run(testData().ward.resistanceDuration / 2);
    resist = f.effects.find(Effect::Kind::Resist);
    CHECK(resist && std::abs(resist->left / resist->full - 0.5f) < 0.06f);
    f.cast(0, {Shield, Life}, BtnSelf, {5, 0});
    CHECK(f.effects.find(Effect::Kind::Healing));
    // Bad things from somebody else
    Field g;
    const u8 foe = g.add({4, 0}, 1);
    g.cast(foe, {Water}, BtnCast, {0, 0}, 0.2f);
    const Effect* wet = g.effects.find(Effect::Kind::Wet);
    REQUIRE(wet);
    CHECK(std::abs(wet->full - testData().wet.duration) < 0.1f && !helps(wet->kind));
    g.run(0.7f);
    g.cast(foe, {Cold}, BtnCast, {0, 0}, 0.1f);
    CHECK(!g.effects.find(Effect::Kind::Frozen) && g.effects.find(Effect::Kind::Wet) && g.effects.find(Effect::Kind::Chilled)); // it only builds up
    g.w.actors[0].frost = 0.99f;
    g.run(0.7f);
    g.cast(foe, {Cold}, BtnCast, {0, 0}, 0.1f);
    CHECK(g.effects.find(Effect::Kind::Frozen) && !g.effects.find(Effect::Kind::Wet) && !g.effects.find(Effect::Kind::Chilled));
    g.w.actors[0].core.alive = false;
    g.step();
    CHECK(g.effects.all().empty());
}
TEST(effects_all_have_words) {
    for (int i = 0; i < kEffects; ++i) CHECK(*effectName(Effect::Kind(i)) && *effectText(Effect::Kind(i)));
}

TEST(damage_arcs_point_at_the_attacker) {
    for (vec2 from : {vec2(6, 0), vec2(-6, 0), vec2(0, 6), vec2(-4, -4)})
        for (bool rock : {true, false}) {
            Field f;
            const u8 foe = f.add(from, 1);
            if (rock) f.cast(foe, {Earth}, BtnCast, {0, 0});
            else f.cast(foe, {Arcane}, BtnCast, {0, 0}, 0.4f);
            if (rock) f.run(0.4f);
            REQUIRE(!f.log.arcs().empty());
            CHECK(f.log.arcs().size() == 1); // a beam is one arc, not one per hit
            CHECK(std::abs(wrapAngle(f.log.arcs()[0].angle - angleOf(from))) < 0.3f);
            CHECK(f.log.arcs()[0].element == (rock ? Earth : Arcane) && f.log.arcs()[0].amount > 3);
            f.run(2);
            CHECK(f.log.arcs().empty());
        }
}
TEST(damage_what_we_do_to_ourselves_draws_no_arc) {
    Field f;
    f.cast(0, {Shield, Arcane}, BtnCast, {5, 0});
    f.run(1);
    f.w.actors[0].core.pos = f.w.structures[size_t(testData().mines.count / 2)].box.pos; // onto their own mine
    f.run(0.2f);
    CHECK(f.w.actors[0].health < 100 && f.log.arcs().empty() && f.log.story(3).size() == 1);
}
TEST(damage_story_adds_up_to_what_was_lost) {
    Field f;
    const u8 a = f.add({5, 0}, 1), b = f.add({-5, 0}, 1);
    f.cast(a, {Fire}, BtnCast, {0, 0}, 0.3f);
    f.run(1);
    f.cast(b, {Earth}, BtnCast, {0, 0});
    f.run(0.7f);
    float told = 0;
    for (const Blow& x : f.log.story(10)) told += x.amount;
    const float lost = testData().wizard.health - f.w.actors[0].health;
    CHECK(lost > 15 && std::abs(told - lost) < 2);
    const auto s = f.log.story(10);
    CHECK(std::any_of(s.begin(), s.end(), [&](const Blow& x) { return x.way == Blow::Way::Burning && x.by == a; }));
    CHECK(std::any_of(s.begin(), s.end(), [&](const Blow& x) { return x.way == Blow::Way::Spell && x.by == b && x.elems.has(Earth); }));
    CHECK(f.log.story(1).size() == 1);
}

TEST(death_names_the_spell_in_every_case) {
    struct { std::initializer_list<Element> e; u8 button; const char* name; float hold; } const cases[] = {
        {{Earth}, BtnCast, "Rock", 0}, {{Arcane}, BtnCast, "Beam", 0.5f}, {{Lightning}, BtnCast, "Lightning", 0}, {{Water}, BtnCast, "Spray", 0.8f},
        {{Water, Cold}, BtnCast, "Ice shards", 0}, {{Lightning}, BtnSelf, "Burst", 0}, {{Shield, Lightning}, BtnCast, "Storm wall", 0}};
    for (const auto& c : cases) {
        Field f;
        const u8 foe = f.add({2.8f, 0}, 1);
        f.w.actors[0].health = 1;
        f.cast(foe, c.e, c.button, {0, 0}, c.hold);
        f.run(1);
        REQUIRE(f.death.type == EventType::Death);
        const DeathStory s = f.story();
        CHECK(s.who == "P1" && !s.own && !s.tip.empty());
        const bool right = s.how == std::string("defeated you with ") + c.name;
        if (!right) std::printf("    %s: %s\n", c.name, s.how.c_str());
        CHECK(right);
    }
}
TEST(death_says_who_or_what_it_was) {
    struct Case { const char *how, *who; std::function<void(Field&)> dies; int flags = 0, not_ = 0; }; // who: "" = nobody else
    const Case cases[] = {
        {"burned you down with Spray", "P1", [](Field& f) { // flames that go on after the hit
             f.cast(f.add({4, 0}, 1), {Fire}, BtnCast, {0, 0}, 0.1f);
             f.w.actors[0].health = 3;
             f.run(2);
         }, DeathBurned},
        {"You burned to death", "", [](Field& f) { f.w.actors[0].burn = 4, f.w.actors[0].health = 1, f.run(2); }, DeathBurned, DeathOutside | DeathOwn}, // whoever lit them has left long ago
        {"defeated you with Arcane mine", "P1", [](Field& f) {
             f.cast(f.add({5, 0}, 1), {Shield, Arcane}, BtnCast, {0, 0});
             f.run(1);
             f.w.actors[0].health = 1;
             f.w.actors[0].core.pos = {2.4f, 0};
             f.run(0.5f);
         }},
        {"defeated you with Thunderbolt", "P1", [](Field& f) {
             f.w.actors[0].health = 1;
             f.cast(f.add({5, 0}, 1), {Lightning, Lightning, Lightning}, BtnMagick, {0, 0});
             f.run(1.2f);
         }},
        {"You burned in your own fire", "", [](Field& f) { // from a wall that burst
             f.w.actors[0].health = 75; // the five pieces take 65 of it
             f.cast(0, {Shield, Earth, Fire}, BtnCast, {5, 0});
             for (Structure& s : f.w.structures) s.health = 0;
             f.run(3);
             CHECK(f.death.other == 0);
         }},
        {"hurt you with Beam, your own spell did the rest", "P1", [](Field& f) {
             f.cast(f.add({5, 0}, 1), {Arcane}, BtnCast, {0, 0}, 0.2f);
             f.cast(0, {Shield, Earth, Arcane}, BtnCast, {5, 0});
             f.w.actors[0].health = 1;
             for (Structure& s : f.w.structures) s.health = 0;
             f.run(0.1f);
         }, DeathOwn},
        {"You fell over the edge", "", [](Field& f) { f.w.actors[0].core.fell = true, f.step(); }},
        {"pushed you over the edge with Beam", "P1", [](Field& f) {
             f.cast(f.add({5, 0}, 1), {Arcane}, BtnCast, {0, 0}, 0.1f);
             f.w.actors[0].core.fell = true;
             f.step();
         }},
        {"The shrinking circle got you", "", [](Field& f) {
             f.w.damage(0, kNoActor, 200);
             for (const GameEvent& e : f.w.events)
                 if (e.type == EventType::Death) f.death = e;
         }, DeathOutside},
        // What belongs to nobody
        {"A falling star hit you", "", [](Field& f) { f.w.actors[0].health = 1, f.w.dropMeteor({0, 0}, 0.2f), f.run(0.5f); }},
        {"You stepped on a Freezing mine", "", [](Field& f) { f.w.actors[0].health = 1, f.w.layMine({0, 0}, spell({Shield, Cold, Arcane}), 60), f.run(2); }},
        {"blew up beside you", nullptr, [](Field& f) {
             f.w.actors[0].health = 1;
             const u8 champion = f.w.addFoe(Foe::Thrower, 1, kNoActor, Fire);
             REQUIRE(champion != kNoActor);
             f.w.spawn(champion, {{1, 0}, 0});
             f.w.actors[champion].protect = 0;
             f.w.damage(champion, kNoActor, 9999);
             f.run(testData().night.endless.championFuse + 0.3f);
             CHECK(f.story().tip.find("ring") != std::string::npos);
         }},
        {"You stood where a champion fell", "", [](Field& f) {
             const u8 champion = f.w.addFoe(Foe::Thrower, 1, kNoActor, Steam);
             REQUIRE(champion != kNoActor);
             f.w.spawn(champion, {{12, 0}, 0});
             f.w.actors[champion].protect = 0;
             f.w.damage(champion, kNoActor, 9999);
             f.run(testData().night.endless.championFuse + 0.3f);
             f.w.actors[0].health = 1, f.w.actors[0].core.pos = {12, 0};
             f.run(1);
         }},
    };
    for (const Case& c : cases) {
        Arena a = Field::empty();
        a.gaps.push_back({{true, {{-4, 0}, 0, {2, 2}}}, GapFill::Void});
        Field f(a);
        c.dies(f);
        REQUIRE(f.death.type == EventType::Death);
        const DeathStory s = f.story();
        const bool right = s.how == c.how && !s.tip.empty() && (!c.who || (s.own == !*c.who && (s.own || s.who == c.who))) && (f.death.flags & c.flags) == c.flags && !(f.death.flags & c.not_);
        if (!right) std::printf("    %s: %s, own %d, flags %d\n", c.how, s.how.c_str(), s.own, f.death.flags);
        CHECK(right);
    }
}
TEST(death_nonsense_from_the_network_is_harmless) {
    std::mt19937 rng(3);
    for (int i = 0; i < 20000; ++i) {
        GameEvent e;
        e.type = EventType::Death;
        e.other = u8(rng() % 3 ? rng() % kMaxActors : kNoActor);
        e.value = u16(rng());
        e.flags = u8(rng());
        for (int k = int(rng() % 4); k > 0; --k) e.elems.add(Element(rng() % kElementCount));
        const DeathStory s = deathStory(e, 0, [](u8) { return std::string("x"); }, rng() % 2, rng() % 2);
        CHECK(!s.how.empty());
    }
}

// ---------------------------------------------------------------- the numbers in the spellbook

static float lost(std::initializer_list<Element> e, u8 button, float distance, float hold, float wait, float* healed = nullptr) {
    Field f;
    const u8 caster = f.add({distance, 0}, 0);
    f.w.teams = true;
    f.w.actors[0].health = healed ? 50 : 100;
    f.cast(caster, e, button, {0, 0}, hold);
    f.run(wait);
    if (healed) *healed = f.w.actors[0].health - 50;
    return 100 - f.w.actors[0].health;
}
TEST(mixture_numbers_match_the_real_spells) {
    const GameData& gd = testData();
    auto near = [](float a, float b, float room) {
        if (std::abs(a - b) <= room) return true;
        std::printf("    %g is not %g\n", double(a), double(b));
        return false;
    };
    ElementSet s = spell({Earth, Earth});
    CHECK(near(castForward(s, gd).damageMost, lost({Earth, Earth}, BtnCast, 6, 1.3f, 0.6f), 1));
    CHECK(near(castForward(s, gd).damage, lost({Earth, Earth}, BtnCast, 6, 0, 0.8f), 1.5f));
    s = spell({Lightning, Arcane}); // a beam with lightning in it
    CHECK(castForward(s, gd).sustained && near(castForward(s, gd).damage, lost({Lightning, Arcane}, BtnCast, 6, 1, 0), 3.5f));
    s = spell({Lightning, Lightning});
    CHECK(near(castForward(s, gd).damage, lost({Lightning, Lightning}, BtnCast, 5, 0, 0.1f), 0.5f));
    s = spell({Cold, Cold});
    CHECK(near(castForward(s, gd).damage, lost({Cold, Cold}, BtnCast, 5, 1, 0), 2.5f));
    s = spell({Arcane, Cold});
    const float rim = 1 - 0.5f * (1.2f - gd.wizard.radius) / gd.area.radius; // a little less than in the middle
    CHECK(near(castOnSelf(s, gd).damageMost * rim, lost({Arcane, Cold}, BtnSelf, 1.2f, 0, 0.1f), 1.5f));
    s = spell({Steam, Arcane});
    CHECK(near(castOnSelf(s, gd).damageMost * rim, lost({Water, Fire, Arcane}, BtnSelf, 1.2f, 0, 0.1f), 1.5f));
    float healed = 0;
    lost({Life, Life}, BtnCast, 6, 1, 0, &healed);
    CHECK(near(castForward(spell({Life, Life}), gd).healing, healed, 4));
    s = spell({Ice, Life}); // shards hurt and heal at once
    lost({Water, Cold, Life}, BtnCast, 1.6f, 1.3f, 0.6f, &healed);
    CHECK(castForward(s, gd).healing > 0 && near(castForward(s, gd).healing - castForward(s, gd).damageMost, healed, 1.5f));
    { // on oneself
        Field f;
        f.w.actors[0].health = 20;
        f.cast(0, {Life, Life}, BtnSelf, {5, 0});
        CHECK(near(castOnSelf(spell({Life, Life}), gd).healing, f.w.actors[0].health - 20, 0.6f));
        const Outcome bolt = castOnSelf(spell({Cold, Lightning, Life}), gd);
        CHECK(near(bolt.damageMost * rim, lost({Cold, Lightning, Life}, BtnSelf, 1.2f, 0, 0.1f), 1.5f));
        Field g;
        g.w.actors[0].health = 20;
        g.cast(0, {Cold, Lightning, Life}, BtnSelf, {5, 0});
        CHECK(near(bolt.healing, g.w.actors[0].health - 20, 0.6f));
        Field h;
        h.w.actors[0].health = 20;
        h.cast(0, {Shield, Life}, BtnSelf, {5, 0});
        const float before = h.w.actors[0].health;
        h.run(2);
        CHECK(near(castOnSelf(spell({Shield, Life}), gd).healing, (h.w.actors[0].health - before) / 2, 0.5f));
    }
    { // a wall that bursts: right beside it, so a little less than most
        for (Element e : {Lightning, Life}) {
            Field f;
            f.w.actors[0].health = 50;
            f.w.actors[0].core.pos = {-0.7f, 0};
            f.w.structures.push_back({99, 5, StructureKind::SolidWall, spell({Earth, e}), {{0.4f, 0}, kPi / 2, {1, 0.4f}}, 0, 5});
            f.run(0.1f);
            const Outcome o = castForward(spell({Shield, Earth, e}), gd);
            CHECK(near(e == Life ? o.healing : -o.damage, f.w.actors[0].health - 50, 3) && std::abs(f.w.actors[0].health - 50) > 5);
        }
    }
    { // a storm wall and a mine
        const float a = lost({Shield, Lightning}, BtnCast, gd.stormWall.radius, 0, 1);
        CHECK(near(castForward(spell({Shield, Lightning}), gd).damage, a, 3));
    }
}
TEST(mixture_every_mix_says_something) {
    const GameData& gd = testData();
    int mixes = 0, magicks = 0;
    for (int a = 0; a < 8; ++a)
        for (int b = -1; b < 8; ++b)
            for (int c = -1; c < 8; ++c) {
                ElementSet s;
                pushElement(s, Element(a));
                if (b >= 0) pushElement(s, Element(b));
                if (c >= 0) pushElement(s, Element(c));
                if (s.empty()) continue;
                ++mixes;
                magicks += gd.findMagick(s) != Magick::None;
                for (const Outcome& o : {castForward(s, gd), castOnSelf(s, gd)}) {
                    if (o.facts.empty()) std::printf("    %s: nothing\n", o.name.c_str());
                    CHECK(o.shape != SpellShape::None && !o.name.empty() && !o.facts.empty() && o.facts.size() <= 5);
                    for (const std::string& f : o.facts) CHECK(!f.empty() && f.size() < 60);
                }
                if (gd.findMagick(s) != Magick::None) {
                    const auto near = magicksWith(s, gd);
                    CHECK(std::find(near.begin(), near.end(), gd.findMagick(s)) != near.end());
                }
            }
    CHECK(mixes > 500 && magicks >= kMagickCount);
    CHECK(castForward({}, gd).shape == SpellShape::None && magicksWith({}, gd).size() == size_t(kMagickCount));
    for (int i = 0; i < kMagickCount; ++i) CHECK(*magickText(Magick(i)) && magickFacts(Magick(i), gd).size() >= 2);
}

// ---------------------------------------------------------------- keys

TEST(keys_a_new_action_never_takes_a_key_that_is_in_use) {
    Bindings keys;
    std::array<bool, kActionCount> stored{};
    for (int i = 0; i < kActionCount; ++i) keys[size_t(i)] = {false, 10 + i};
    for (int i = 0; i < int(Action::Ping); ++i) stored[size_t(i)] = true; // settings of 1.4
    Bindings same = keys;
    avoidClashes(same, stored);
    CHECK(same == keys);
    keys[size_t(Action::Water)] = keys[size_t(Action::Ping)]; // the player casts water with G
    const Bindings before = keys;
    avoidClashes(keys, stored);
    CHECK(keys[size_t(Action::Ping)].code == 0 && keys[size_t(Action::Water)] == before[size_t(Action::Water)] && keys[size_t(Action::Emote)] == before[size_t(Action::Emote)]);
    // Two that the player has set to the same key on purpose stay
    stored.fill(true);
    keys[0] = keys[1];
    const Bindings chosen = keys;
    avoidClashes(keys, stored);
    CHECK(keys == chosen);
}
TEST(keys_short_names) {
    for (auto [longer, shorter] : {std::pair{"Left mouse", "LMB"}, {"Right mouse", "RMB"}, {"Middle mouse", "MMB"}, {"Mouse 4", "M4"}, {"Left Shift", "L Shift"}, {"Keypad 7", "Num 7"}, {"Q", "Q"}, {"PageUp", "PgUp"}, {"", ""}}) CHECK(shortKey(longer) == shorter);
}
