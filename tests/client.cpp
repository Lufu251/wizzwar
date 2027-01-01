// Parts of the client that work without a window, a graphics card or a sound device
#include "test.hpp"
#include "advice.hpp"
#include "conductor.hpp"
#include "hostfile.hpp"
#include "lookfile.hpp"
#include "loudness.hpp"
#include "parallel.hpp"
#include "maplook.hpp"
#include "pacer.hpp"
#include "recent.hpp"
#include "spectator.hpp"
#include "trail.hpp"
#include "voices.hpp"
#include "protocol.hpp"
#include <chrono>
#include <set>

using namespace wz;

static const std::vector<float> kSecond(48000, 0.f);
static Voice voice(float loud, double pos = 0) {
    Voice v{&kSecond, pos};
    v.left = v.right = loud;
    return v;
}
TEST(voices_the_least_important_sound_makes_room) {
    auto full = [](auto special) { // all places taken, one of them by something special
        std::vector<Voice> v;
        for (size_t i = 0; i < kMaxVoices; ++i) CHECK(addVoice(v, special(i)));
        return v;
    };
    std::vector<Voice> v = full([](size_t i) { return voice(i == 20 ? 0.05f : 0.5f); }); // the faintest one
    CHECK(addVoice(v, voice(0.4f)));
    CHECK(v.size() == kMaxVoices && v[20].left == 0.4f);
    CHECK(!addVoice(v, voice(0.1f)) && v.size() == kMaxVoices); // nothing fainter is left
    v = full([](size_t i) { return voice(0.5f, i == 7 ? 47000 : 100); }); // one that is almost over
    CHECK(addVoice(v, voice(0.3f)));
    CHECK(v[7].left == 0.3f && v[7].pos == 0);
    v = full([](size_t i) { // loops and own feedback always stay: the only one that may go is a loud bang in the world
        Voice a = voice(i == 5 ? 1.f : 0.01f, 40000);
        if (i % 2) a.key = i == 5 ? -1 : int(i);
        else a.own = true;
        return a;
    });
    Voice loop = voice(0.02f), own = voice(0.02f);
    loop.key = 900;
    own.own = true;
    CHECK(addVoice(v, loop) && v[5].key == 900);
    CHECK(!addVoice(v, own) && !addVoice(v, voice(1)));
    for (const Voice& x : v) CHECK(x.keeps());
}
TEST(every_sound_in_the_effects_has_a_volume) {
    const std::filesystem::path data = WZ_DATA_DIR;
    const json known = parseJson(readTextFile(data / "effects/effects.json"), "effects.json").at("sound");
    int found = 0;
    for (const char* file : {"fx.cpp", "fx_elements.cpp", "fx_spells.cpp"}) {
        const std::string code = readTextFile(data / "../client/src" / file);
        for (const char* call : {" sound(", " soundLoop("})
            for (size_t at = code.find(call); at != std::string::npos; at = code.find(call, at + 1)) { // all names in quotes before the first Sound::
                const std::string names = code.substr(at, std::min(code.find(';', at), code.find("Sound::", at)) - at);
                for (size_t open = names.find('"'); open != std::string::npos;) {
                    const size_t close = names.find('"', open + 1);
                    const std::string id = names.substr(open + 1, close - open - 1);
                    CHECK(known.contains(id) && known[id].at("volume").get<float>() > 0 && known[id].at("vary").get<float>() >= 0);
                    if (!known.contains(id)) std::printf("    no entry for %s\n", id.c_str());
                    ++found;
                    open = names.find('"', close + 1);
                }
            }
    }
    CHECK(found > 50); // otherwise the search is broken
}
TEST(no_sound_is_much_louder_than_others_of_its_kind) {
    const json volumes = parseJson(readTextFile(std::filesystem::path(WZ_DATA_DIR) / "effects/effects.json"), "effects.json").at("sound");
    const std::vector<Cue>& all = cues();
    std::vector<double> loud(all.size());
    for (const Cue& c : all) REQUIRE(volumes.contains(c.name));
    parallel(all.size(), [&](size_t i) { loud[i] = heard(all[i], volumes[all[i].name].at("volume").get<float>(), synth(all[i].sound)); });
    double middles[size_t(Group::Count)];
    for (size_t g = 0; g < size_t(Group::Count); ++g) {
        std::vector<double> x;
        for (size_t i = 0; i < all.size(); ++i)
            if (size_t(all[i].group) == g && !all[i].quiet) x.push_back(loud[i]);
        std::sort(x.begin(), x.end());
        middles[g] = x[x.size() / 2];
        for (size_t i = 0; i < all.size(); ++i) {
            if (size_t(all[i].group) != g) continue;
            const double off = loud[i] - middles[g];
            if (off > 3 || (off < -6 && !all[i].quiet)) std::printf("    %s (%d) is %.1f LU off\n", all[i].name, int(all[i].sound), off);
            CHECK(off <= 3 && (off >= -6 || all[i].quiet));
        }
    }
    // The order of the groups: what matters is louder than what only accompanies
    auto middle = [&](Group g) { return middles[size_t(g)]; };
    CHECK(middle(Group::Big) > middle(Group::Cast) + 3 && middle(Group::Cast) > middle(Group::Around) + 10 && middle(Group::Feedback) > middle(Group::Interface) + 3);
    for (const auto& [name, entry] : volumes.items()) { // a new sound has to be added to cues(), so that it is measured too
        if (!entry.is_object()) continue;
        const bool measured = std::any_of(all.begin(), all.end(), [&](const Cue& c) { return name == c.name; });
        if (!measured) std::printf("    %s is not measured\n", name.c_str());
        CHECK(measured);
    }
}
TEST(frame_limit_is_met_although_every_wait_takes_too_long) {
    FramePacer p;
    double now = 5;
    p.wait(now, 144);
    const double start = now;
    for (int i = 0; i < 1440; ++i) {
        now += 0.002;                      // the work of a frame
        now += p.wait(now, 144) + 0.00007; // the system wakes us up late
    }
    CHECK(std::abs(1440 / (now - start) - 144) < 0.05);
}
TEST(frame_limit_does_not_race_after_a_long_frame) {
    FramePacer p;
    double now = 1;
    now += p.wait(now, 100);
    now += 0.35; // a map was loaded
    CHECK(p.wait(now, 100) == 0);
    for (int i = 0; i < 5; ++i) {
        now += 0.001;
        double w = p.wait(now, 100);
        CHECK(std::abs(w - 0.009) < 1e-6);
        now += w;
    }
}
TEST(frame_limit_can_change_at_any_time) {
    FramePacer p;
    double now = 1;
    for (int limit : {30, 240, 0, 60, 30, 0, 144}) {
        for (int i = 0; i < 3; ++i) {
            double w = p.wait(now, limit);
            CHECK(w >= 0 && w <= (limit ? 1.0 / limit + 1e-9 : 0));
            now += w + 0.0005;
        }
    }
    CHECK(p.wait(0, 60) <= 1.0 / 60 + 1e-9); // also when the clock starts again
}
TEST(whole_numbers_from_edited_files_stay_in_range) {
    CHECK(wholeNumber(json::parse("240")) == 240 && wholeNumber(json::parse("-3")) == -3 && wholeNumber(json::parse("59.9")) == 59);
    CHECK(wholeNumber(json::parse("1e300")) == std::numeric_limits<int>::max() && wholeNumber(json::parse("-1e30")) == std::numeric_limits<int>::min());
    CHECK(wholeNumber(json::parse("99999999999")) == std::numeric_limits<int>::max());
    for (const char* no : {"\"5\"", "null", "[1]", "{}"}) {
        bool threw = false;
        try { wholeNumber(json::parse(no)); } catch (const std::exception&) { threw = true; }
        CHECK(threw);
    }
}

// ---- what the wizards wear
TEST(looks_every_combination_survives_the_way_through_the_network) {
    CHECK(packLook(WizardLook{}) == 1 && kLookCodes == 64 && packLook({kHats - 1, kRobes - 1, kStaffs - 1}) == kLookCodes);
    std::set<u16> codes;
    for (int h = 0; h < kHats; ++h)
        for (int r = 0; r < kRobes; ++r)
            for (int s = 0; s < kStaffs; ++s) {
                const WizardLook l{h, r, s};
                const u16 code = packLook(l);
                CHECK(validLook(code) && code > 0 && unpackLook(code, 3) == l && readLook({{"look", writeLook(l)}}) == l);
                codes.insert(code);
            }
    CHECK(codes.size() == kHats * kRobes * kStaffs);
}
TEST(looks_from_old_and_edited_settings) {
    CHECK(!readLook(json::parse(R"({"name": "Old"})")) && !readLook(json::parse(R"({"look": 3})")) && !readLook(json::parse(R"({"look": {"hat": 1}})")) && !readLook(json::parse(R"({"look": {"hat": "x", "robe": 1, "staff": 1}})")));
    CHECK(readLook(json::parse(R"({"look": {"hat": 99, "emblem": -4, "robe": 1.7, "staff": 1e30}})")) == (WizardLook{kHats - 1, 1, kStaffs - 1})); // the emblem is from 2.12.0 or before
}
TEST(looks_without_a_choice_differ_within_every_group) {
    for (u16 code : {u16(0), u16(kLookCodes + 1), u16(0xffff)}) CHECK(unpackLook(code, 5) == lookOfPlace(5)); // nor do broken ones hurt
    for (int a = 0; a < kMaxPlayers; ++a)
        for (int b = a + 1; b < kMaxPlayers; ++b) {
            const WizardLook x = lookOfPlace(a), y = lookOfPlace(b);
            CHECK(x != y);
            if (b < 4) CHECK(x.hat != y.hat && x.robe != y.robe && x.staff != y.staff);
        }
}

// ---- the last game for friends
TEST(host_settings_are_kept_without_the_password) {
    HostSetup s;
    s.port = 4000;
    HostSetup& m = s;
    m.name = "Ours", m.password = "moon", m.places = 6, m.watchers = 1, m.voting = false, m.voteBots = false, m.botPlaces = 5, m.bots = BotLevel::Hard, m.teamBots = true, m.sides = {{{0, BotLevel::Easy}, {7, BotLevel::Hard}}}, m.mode = u8(Mode::Capture), m.maps = {"a", "b"}, m.fitMaps = false;
    m.kills = 3, m.score = 4, m.rounds = 5, m.seconds = 600, m.countdown = 0, m.reconnect = 0, m.nights = false, m.matchLog = true;
    const json j = {{"host", writeHost(s)}};
    CHECK(j.dump().find("moon") == std::string::npos);
    const auto r = readHost(j);
    REQUIRE(r);
    m.password.clear();
    CHECK(r->port == 4000 && *r == m);
}
TEST(host_settings_from_old_and_edited_files) {
    const auto old = readHost(json::parse(R"({"host": {"name": "Old", "port": 27501, "places": 6, "bots": 3, "strength": 3, "mode": 3, "map": "frostmere", "voteBots": false, "records": false}})")); // 2.12.0
    REQUIRE(old);
    HostSetup m;
    m.name = "Old", m.port = 27501, m.places = 6, m.voteBots = false, m.botPlaces = 3, m.bots = BotLevel::Hard, m.mode = u8(Mode::Capture), m.maps = {"frostmere"}, m.nights = false;
    CHECK(old->port == 27501 && *old == m);
    const auto odd = readHost(json::parse(R"({"host": {"places": 99, "watchers": -3, "mode": 77, "kills": 1e30, "countdown": 300, "blueBots": 40, "redBots": -1, "blueStrength": 0, "redStrength": 9, "maps": [1, "x", null]}})"));
    REQUIRE(odd);
    CHECK(odd->places == kMaxPlayers && odd->kills == HostSetup::kMostKills && odd->countdown == HostSetup::kMostCountdown && odd->watchers == 0 && !odd->teamBots && (odd->sides == std::array<BotChoice, 2>{{{7, BotLevel::Easy}, {0, BotLevel::Hard}}}) && odd->maps == std::vector<std::string>{"x"});
    CHECK(!readHost(json::parse(R"({})")) && !readHost(json::parse(R"({"host": 3})")) && !readHost(json::parse(R"({"host": {"places": "x"}})")));
}

// ---- the maps in memory
namespace {
struct Workshop { // MapLooks without a graphics card
    json all = parseJson(readTextFile(std::string(WZ_DATA_DIR) + "/effects/arenas.json"), "arenas.json");
    int sent = 0;
    MapLooks looks{[](const std::string&) { return Bounds{{-1, 0, -1}, {1, 2, 1}}; }, [this](const GroundPicture& g, const MapMeshes&) { return [this, some = g.w > 0] { sent += some; return nullptr; }; }};
    static Arena map(const std::string& id) { return parseArena(id, readTextFile(std::string(WZ_DATA_DIR) + "/maps/" + id + ".json")); }
    std::shared_ptr<const MapLook> get(const Arena& a, bool wait = true, float plants = 0.3f) { return looks.get(a, all[a.id], plants, wait); }
    void prepare(const Arena& a) { looks.prepare(a, all[a.id], 0.3f); }
};
void nap() { std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
} // namespace
TEST(maplook_is_made_without_making_anyone_wait) {
    Workshop w;
    Arena a = Workshop::map("frostmere");
    auto start = std::chrono::steady_clock::now();
    CHECK(!w.get(a, false));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(60));
    std::shared_ptr<const MapLook> l;
    for (int i = 0; i < 10000 && !l; ++i) nap(), l = w.get(a, false);
    REQUIRE(l);
    CHECK(l->ground && !l->dressing.pieces.empty() && !l->foliage.empty() && l->mood.weather == Weather::Snow);
    CHECK(w.get(a, false) == l && w.sent == 1); // the second time at once
    CHECK(w.get(Workshop::map("frostmere"), false) == l); // the same file, read again
}
TEST(maplook_the_last_three_and_the_menu_stay) {
    Workshop w;
    w.looks.always = "pumpkin_hollow";
    std::vector<Arena> m;
    for (const char* id : {"pumpkin_hollow", "frostmere", "sunken_courtyard", "sunken_ruins", "shattered_span"}) m.push_back(Workshop::map(id)), w.get(m.back());
    CHECK(w.sent == 5);
    for (size_t i : {0u, 2u, 3u, 4u}) CHECK(w.get(m[i], false));
    CHECK(w.sent == 5);
    CHECK(!w.get(m[1], false)); // the oldest one is gone
}
TEST(maplook_the_map_to_show_goes_first) {
    Workshop w;
    Arena later = Workshop::map("sunken_ruins"), other = Workshop::map("sunken_courtyard"), now = Workshop::map("frostmere");
    w.prepare(later);
    w.prepare(other); // the vote changed
    std::shared_ptr<const MapLook> l;
    for (int i = 0; i < 10000 && !l; ++i) l = w.get(now, false), w.prepare(later), nap(); // must not stop each other for ever
    CHECK(l && w.sent == 1);
    for (int i = 0; i < 10000 && w.sent < 2; ++i) w.prepare(later), nap();
    CHECK(w.get(later, false));
}
TEST(maplook_the_next_map_is_made_although_the_last_one_was_never_shown) {
    Workshop w;
    Arena shown = Workshop::map("frostmere"), left = Workshop::map("sunken_ruins"), next = Workshop::map("sunken_courtyard");
    w.get(shown);
    w.get(left, false); // began, but then we went back to the map that is there already
    for (int i = 0; i < 10000 && w.sent < 2; ++i) w.looks.nothingToShow(), w.prepare(next), nap();
    CHECK(w.get(next, false));
}
TEST(ground_every_hole_has_its_own_filling) {
    Arena a = Workshop::map("sunken_courtyard");
    a.gaps = {{{false, {{-10, 0}, 0, {3, 3}}}, GapFill::Lava}, {{false, {{10, 0}, 0, {3, 3}}}, GapFill::Void}, {{true, {{0, 10}, 0, {2, 2}}}, GapFill::Water}};
    const json none;
    const Ground g(a, none);
    CHECK(g.mixed() && g.depth() > 2 && g.depth({-10, 0}) < 1 && g.depth({10, 0}) > 2 && g.depth({0, 10}) < 1);
    CHECK(g.fill({-9, 1}) == GapFill::Lava && g.fill({9, 1}) == GapFill::Void && g.fill({0, 9}) == GapFill::Water);
    for (GapFill f : {GapFill::Lava, GapFill::Void, GapFill::Water}) { // below its own holes, and not below the others
        std::vector<Vertex> v;
        std::vector<uint32_t> idx;
        g.surface(f, v, idx);
        REQUIRE(!v.empty());
        for (size_t i = 0; i < v.size(); i += 4) {
            const glm::vec3 m = (v[i].pos + v[i + 2].pos) * 0.5f;
            CHECK(g.fill({m.x, m.z}) == f);
        }
    }
    a.gaps.pop_back(), a.gaps.pop_back();
    const Ground same(a, none);
    CHECK(!same.mixed() && same.depth() < 1);
}
TEST(maplook_a_new_version_replaces_the_old_one) {
    Workshop w;
    Arena a = Workshop::map("frostmere");
    auto few = w.get(a, true, 0.3f), many = w.get(a, true, 1);
    CHECK(few != many && few->foliage.size() <= many->foliage.size() && few->ground->depth() == many->ground->depth()); // still usable by whoever shows it
    w.all["frostmere"]["exposure_note"] = 1;
    CHECK(w.get(a, true, 1) != many);
    Arena b = a;
    ++b.checksum; // the server's own version of the map
    CHECK(!w.get(b, false, 1));
}
TEST(maplook_a_mistake_in_arenas_json_still_gives_a_map) {
    Workshop w;
    Arena a = Workshop::map("frostmere");
    w.all["frostmere"]["paint"] = json::array({{{"layer", "chocolate"}}});
    auto l = w.get(a);
    CHECK(l && l->ground && l->foliage.empty() && w.sent == 1);
}
TEST(maplook_closing_the_game_does_not_wait_for_a_map) {
    Arena a = Workshop::map("harvest_vale");
    auto w = std::make_unique<Workshop>();
    w->get(a, false);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    w.reset();
}

// ---- which preset suits this computer
static std::optional<PresetAdvice::Answer> advise(const std::function<float(int)>& time) {
    PresetAdvice a;
    std::optional<PresetAdvice::Answer> r;
    int answers = 0;
    for (int i = 0; i < 1000; ++i)
        if (auto x = a.frame(time(i))) r = x, ++answers;
    CHECK(answers <= 1);
    return r;
}
TEST(advice_follows_the_speed_of_the_card) {
    struct { std::function<float(int)> time; std::optional<PresetAdvice::Answer> preset; } cases[] = {
        {[](int) { return 0.7f; }, PresetAdvice::High}, {[](int) { return 6.8f; }, PresetAdvice::High}, {[](int) { return 9.f; }, PresetAdvice::Medium}, {[](int) { return 20.f; }, PresetAdvice::Low},
        {[](int i) { return i < 25 || i % 3 == 0 ? 40.f : 2.f; }, PresetAdvice::High}, // a slow beginning and single slow frames do not count
        {[](int) { return 0.f; }, {}}}; // a card that cannot measure
    for (auto& c : cases) CHECK(advise(c.time) == c.preset);
}

// ---------------------------------------------------------------- watching others

struct Watch {
    Spectator s;
    WorldView v;
    explicit Watch(int n) {
        v.phase = Phase::Playing;
        for (int i = 0; i < n; ++i) {
            ActorState a;
            a.id = u8(i);
            a.status = StAlive;
            a.pos = {float(i) * 5, 0};
            v.actors.push_back(a);
        }
    }
    void fall(u8 id) { v.actors[id].status = 0; }
    void run(float seconds, bool next = false, bool previous = false, Mode m = Mode::LastWizardStanding) {
        for (float t = 0; t < seconds; t += 0.05f) s.update(v, 2, m, next, previous, 0.05f);
    }
    void click(bool next) {
        run(0.05f, next, !next);
        run(0.05f);
    }
};
TEST(spectator_only_works_for_those_who_are_out_of_the_round) {
    Watch w(4);
    w.run(2, true);
    CHECK(!w.s.on() && w.s.watching() == kNoActor);
    w.fall(2);
    w.run(2, false, false, Mode::TeamDeathmatch);
    CHECK(!w.s.on()); // back in a few seconds anyway
    w.run(0.1f);
    CHECK(w.s.on() && w.s.watching() == kNoActor && w.s.place() == vec2(10, 0)); // first where we fell
    w.run(Spectator::kPause);
    CHECK(w.s.watching() == 1 || w.s.watching() == 3);
    w.v.phase = Phase::RoundEnd;
    w.run(0.1f);
    CHECK(w.s.on());
    w.v.phase = Phase::Countdown;
    w.v.actors[2].status = StAlive;
    w.run(0.1f);
    CHECK(!w.s.on());
}
TEST(spectator_of_a_match_without_an_own_wizard) {
    Watch w(3);
    auto run = [&](float seconds, Mode m, bool next = false) {
        for (float t = 0; t < seconds; t += 0.05f) w.s.update(w.v, kFirstWatcher, m, next, false, 0.05f);
    };
    w.v.phase = Phase::Countdown;
    run(0.05f, Mode::TeamDeathmatch);
    CHECK(w.s.on() && w.s.watching() == 0); // at once
    run(0.05f, Mode::TeamDeathmatch, true);
    REQUIRE(w.s.watching() == 1);
    w.v.phase = Phase::Playing;
    w.fall(1);
    run(3, Mode::TeamDeathmatch);
    CHECK(w.s.watching() == 1); // is back in a moment
    run(3, Mode::LastWizardStanding);
    CHECK(w.s.watching() != 1);
    w.v.phase = Phase::MatchEnd;
    run(0.1f, Mode::LastWizardStanding);
    CHECK(w.s.on());
}
TEST(spectator_buttons_go_through_the_living) {
    Watch w(6);
    w.fall(2);
    w.fall(4);
    w.run(0.1f);
    std::vector<int> seen;
    for (int i = 0; i < 5; ++i) w.click(true), seen.push_back(w.s.watching());
    CHECK((seen == std::vector<int>{0, 1, 3, 5, 0}));
    seen.clear();
    for (int i = 0; i < 5; ++i) w.click(false), seen.push_back(w.s.watching());
    CHECK((seen == std::vector<int>{5, 3, 1, 0, 5}));
    w.run(1, true); // held: only one step
    CHECK(w.s.watching() == 0);
}
TEST(spectator_moves_on_when_somebody_falls_or_leaves) {
    Watch w(5);
    w.fall(2);
    w.run(0.1f);
    w.click(true);
    REQUIRE(w.s.watching() == 0);
    w.fall(0);
    w.run(0.5f);
    CHECK(w.s.watching() == 0 && w.s.place() == vec2(0, 0));
    w.run(1);
    CHECK(w.s.watching() == 1); // the nearest
    w.v.actors.erase(w.v.actors.begin() + 1); // left the game
    w.run(0.5f);
    CHECK(w.s.place() == vec2(5, 0));
    w.run(1);
    CHECK(w.s.watching() == 3);
    w.v.actors.pop_back();
    w.v.actors.pop_back(); // nobody is left
    w.run(3, true);
    CHECK(w.s.on());
}

// ---------------------------------------------------------------- which music plays

namespace {
struct Fight {
    Conductor c;
    Conductor::Stage s;
    WorldView v;
    Fight(Mode mode, int goal, int wizards) {
        s = {.mode = mode, .goal = goal, .safeRadius = 20, .match = 1, .slot = 2, .team = 1};
        v.phase = Phase::Playing;
        v.round = 1;
        v.timer = 600;
        v.safeRadius = mode == Mode::LastWizardStanding ? 20.f : 0.f;
        for (int i = 0; i < wizards; ++i) {
            ActorState a;
            a.id = u8(i);
            a.status = StAlive;
            v.actors.push_back(a);
        }
    }
    int level() {
        const Conductor::Choice x = c.match(v, s);
        return x.mood == Tune::Match ? x.level : -1;
    }
    Tune mood() { return c.match(v, s).mood; }
};
} // namespace
TEST(conductor_a_team_match_gets_more_intense_towards_its_end) {
    Fight f(Mode::TeamDeathmatch, 25, 8);
    f.v.phase = Phase::Countdown;
    f.v.timer = 3;
    CHECK(f.level() == 0); // these are not the last seconds
    f.v.phase = Phase::Playing;
    f.v.timer = 600;
    CHECK(f.level() == 0);
    f.v.teamScore[0] = 5;
    CHECK(f.level() == 1);
    f.v.teamScore[0] = 22;
    CHECK(f.level() == 2);
    f.v.teamScore[0] = 21; // a team kill
    CHECK(f.level() == 2);
    f.s.match = 2; // the next match
    f.v.teamScore[0] = 0;
    CHECK(f.level() == 0);
    f.v.timer = 440;
    CHECK(f.level() == 1);
    f.v.timer = 30;
    CHECK(f.level() == 2);
}
TEST(conductor_last_wizard_standing_starts_again_with_every_round) {
    Fight f(Mode::LastWizardStanding, 5, 6);
    CHECK(f.level() == 0);
    f.v.actors[0].status = f.v.actors[1].status = 0;
    CHECK(f.level() == 1);
    f.v.actors[3].status = f.v.actors[4].status = 0;
    CHECK(f.level() == 2); // a duel
    f.v.phase = Phase::RoundEnd;
    f.v.winner = 2;
    f.s.best = 1;
    CHECK(f.mood() == Tune::Match); // only the round is over
    f.v.phase = Phase::Countdown;
    f.v.round = 2;
    for (ActorState& a : f.v.actors) a.status = StAlive;
    CHECK(f.level() == 0);
    f.v.phase = Phase::Playing;
    CHECK(f.level() == 0);
    f.v.safeRadius = 19;
    CHECK(f.level() == 2); // the circle closes
    Fight two(Mode::LastWizardStanding, 5, 2); // otherwise it would be the highest level all the time
    CHECK(two.level() == 1);
}
TEST(conductor_the_night_breathes_and_the_lich_has_its_own_tune) {
    Fight f(Mode::LongNight, 0, 3);
    using C = Conductor::Choice;
    auto now = [&] { return f.c.match(f.v, f.s); };
    f.v.phase = Phase::Countdown;
    CHECK((now() == C{Tune::Night, 0}));
    f.v.phase = Phase::Playing;
    CHECK((now() == C{Tune::Night, 1}));
    f.v.actors[1].status = f.v.actors[2].status = 0;
    CHECK((now() == C{Tune::Night, 2})); // everything depends on one
    f.v.phase = Phase::RoundEnd;
    for (ActorState& a : f.v.actors) a.status = StAlive;
    CHECK((now() == C{Tune::Night, 0}));
    f.v.phase = Phase::Playing;
    f.v.round = 2;
    CHECK((now() == C{Tune::Night, 1}));
    ActorState lich;
    lich.id = 8;
    lich.foe = Foe::Lich;
    lich.status = StAlive;
    f.v.actors.push_back(lich);
    CHECK((now() == C{Tune::Lich, 1}));
    f.v.actors[3].state = FoePhase2;
    CHECK((now() == C{Tune::Lich, 2}));
    f.v.actors.pop_back();
    CHECK((now() == C{Tune::Lich, 2})); // until the wave is over
    f.v.round = 3;
    CHECK((now() == C{Tune::Night, 1}));
    f.v.round = 9;
    f.v.twist = Twist::Horde;
    CHECK((now() == C{Tune::Night, 2})); // a special wave
    f.v.twist = Twist::None;
    f.v.round = 10;
    CHECK((now() == C{Tune::Night, 1}));
    f.v.phase = Phase::MatchEnd; // it always ends. What counts is how far it went
    f.v.winner = 1;
    CHECK((now() == C{Tune::Lost, 0}));
    f.s.proud = true;
    CHECK((now() == C{Tune::Won, 0}));
}
TEST(conductor_plays_an_ending_when_the_match_is_decided) {
    Fight f(Mode::LastWizardStanding, 5, 4);
    f.v.phase = Phase::RoundEnd;
    f.v.winner = 2;
    f.s.best = 5;
    CHECK(f.mood() == Tune::Won);
    f.v.phase = Phase::MatchEnd;
    CHECK(f.mood() == Tune::Won);
    f.v.winner = 1;
    CHECK(f.mood() == Tune::Lost);
    Fight t(Mode::Capture, 150, 4);
    t.v.phase = Phase::MatchEnd;
    t.v.winner = 1; // our team, not our number
    CHECK(t.mood() == Tune::Won);
    t.v.winner = 0;
    CHECK(t.mood() == Tune::Lost);
    t.v.winner = kNoActor;
    CHECK(t.mood() == Tune::Won); // a draw is no defeat
    CHECK(t.c.menu().mood == Tune::Calm);
    Fight training(Mode::Sandbox, 0, 8);
    training.v.timer = 0;
    CHECK(training.level() == 0);
}

// ---------------------------------------------------------------- the music itself

TEST(music_makes_room_for_loud_sounds_and_comes_back) {
    MakeRoom r;
    for (int i = 0; i < 100; ++i) CHECK(r.run(0.05f, 0.01f) == 1); // wind and water do not count
    float v = 1;
    for (int i = 0; i < 15; ++i) v = r.run(1, 0.01f);
    CHECK(v < 0.5f && v > 0.4f);
    CHECK(r.run(0, 0.01f) < 0.55f); // no pumping between two hits
    for (int i = 0; i < 200; ++i) v = r.run(0, 0.01f);
    CHECK(v == 1);
}
TEST(music_goes_through_all_moods_without_clicks_or_overload) {
    Music m(3);
    std::vector<float> out(960);
    m.play(Tune::Calm);
    m.render(out.data(), 480, 1);
    CHECK(std::all_of(out.begin(), out.end(), [](float x) { return x == 0; })); // no notes yet
    m.prepare();
    CHECK(m.ready() && m.memory() < 40'000'000);
    float last = 0, loudest = 0, step = 0;
    auto run = [&](Tune mood, int level, float seconds) { // returns the loudness
        m.play(mood, level);
        double sum = 0;
        const int blocks = int(seconds * 100);
        for (int i = 0; i < blocks; ++i) {
            std::fill(out.begin(), out.end(), 0.f);
            m.render(out.data(), 480, 1);
            for (size_t k = 0; k < out.size(); k += 2) {
                CHECK(std::isfinite(out[k]) && std::isfinite(out[k + 1]));
                step = std::max(step, std::abs(out[k] - last));
                last = out[k];
                loudest = std::max({loudest, std::abs(out[k]), std::abs(out[k + 1])});
                sum += double(out[k] * out[k]);
            }
        }
        return std::sqrt(sum / (blocks * 480));
    };
    const double calm = run(Tune::Calm, 0, 12), quiet = run(Tune::Match, 0, 12), fight = run(Tune::Match, 2, 12);
    CHECK(calm > 0.005 && quiet > 0.005 && fight > quiet);
    const double pause = run(Tune::Night, 0, 12), night = run(Tune::Night, 1, 12), lich = run(Tune::Lich, 2, 14);
    CHECK(pause > 0.005 && night > pause && lich > night * 0.8);
    run(Tune::Won, 0, 10);
    CHECK(run(Tune::Won, 0, 3) < calm * 0.5); // the ending does not start again
    CHECK(run(Tune::Calm, 0, 6) > 0.004);     // back in the lobby
    run(Tune::Lost, 0, 3);
    run(Tune::Silent, 0, 5);
    CHECK(run(Tune::Silent, 0, 1) < 1e-4);
    CHECK(loudest < 1.5f && step < 0.4f);
}

TEST(menus_go_back_one_step_at_a_time_and_never_in_circles) {
    using enum Screen;
    for (auto way : {std::vector<Screen>{}, {Learn, Training, Magicks, Spellbook}, {Learn, Tutorial}, {Play, Maps}, {Friends, Host, Maps}, {Friends, Connect}}) {
        Trail t;
        for (Screen s : way) t.open(s);
        for (; !way.empty(); way.pop_back()) {
            CHECK(t.now() == way.back());
            CHECK(t.back());
        }
        CHECK(t.now() == Main && !t.back());
    }
    Trail t;
    for (Screen s : {Training, Magicks, Spellbook, Magicks}) t.open(s); // the last one is open already
    CHECK(t.now() == Magicks);
    CHECK(t.back() && t.now() == Training);
    t.open(Settings);
    t.open(Main);
    CHECK(t.now() == Main && !t.back());
    t.open(Settings);
    t.home();
    CHECK(t.now() == Main && !t.back());
}
TEST(recent_servers_the_newest_is_first) {
    std::vector<RecentServer> list;
    for (int i = 0; i < 7; ++i) rememberServer(list, {"Server " + std::to_string(i), "host" + std::to_string(i), 27500});
    CHECK(list.size() == kRecentServers && list[0].address == "host6" && list.back().address == "host2");
    rememberServer(list, {"New name", "host3", 27500}); // known already: comes to the front with its new name
    CHECK(list.size() == kRecentServers && list[0].name == "New name" && list[1].address == "host6");
    CHECK(std::count_if(list.begin(), list.end(), [](const RecentServer& r) { return r.address == "host3"; }) == 1);
    rememberServer(list, {"Another port", "host3", 27501}); // another server on the same computer
    CHECK(list[0].port == 27501 && list[1].port == 27500);
    const auto before = list;
    rememberServer(list, {"", "", 27500});
    rememberServer(list, {"x", "host", 0});
    rememberServer(list, {"x", "host", 70000});
    CHECK(list == before);
}
