// Parts of the client that work without a window, a graphics card or a sound device
#include "test.hpp"
#include "advice.hpp"
#include "json_util.hpp"
#include "maplook.hpp"
#include "pacer.hpp"
#include "voices.hpp"
#include <chrono>

using namespace wz;

static const std::vector<float> kSecond(48000, 0.f);
static Voice voice(float loud, double pos = 0) {
    Voice v{&kSecond, pos};
    v.left = v.right = loud;
    return v;
}
TEST(voices_a_loud_sound_replaces_the_faintest_one) {
    std::vector<Voice> v;
    for (size_t i = 0; i < kMaxVoices; ++i) CHECK(addVoice(v, voice(i == 20 ? 0.05f : 0.5f)));
    CHECK(addVoice(v, voice(0.4f)));
    CHECK(v.size() == kMaxVoices && v[20].left == 0.4f);
    CHECK(!addVoice(v, voice(0.1f))); // nothing fainter is left
    CHECK(v.size() == kMaxVoices);
}
TEST(voices_a_sound_that_is_almost_over_goes_first) {
    std::vector<Voice> v;
    for (size_t i = 0; i < kMaxVoices; ++i) addVoice(v, voice(0.5f, i == 7 ? 47000 : 100));
    CHECK(addVoice(v, voice(0.3f)));
    CHECK(v[7].left == 0.3f && v[7].pos == 0);
}
TEST(voices_loops_and_own_feedback_always_stay) {
    std::vector<Voice> v;
    for (size_t i = 0; i < kMaxVoices; ++i) {
        Voice a = voice(i == 5 ? 1.f : 0.01f, 40000);
        if (i % 2) a.key = int(i);
        else a.own = true;
        if (i == 5) a.key = -1;
        addVoice(v, a);
    }
    Voice loop = voice(0.02f), own = voice(0.02f);
    loop.key = 900;
    own.own = true;
    CHECK(addVoice(v, loop)); // the only one that may go is a loud bang in the world
    CHECK(v[5].key == 900);
    CHECK(!addVoice(v, own) && !addVoice(v, voice(1)));
    for (size_t i = 0; i < kMaxVoices; ++i) CHECK(v[i].keeps());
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

// ---- the maps in memory
namespace {
struct Workshop { // MapLooks without a graphics card
    json all = parseJson(readTextFile(std::string(WZ_DATA_DIR) + "/effects/arenas.json"), "arenas.json");
    int sent = 0;
    MapLooks looks{[](const std::string&) { return Bounds{{-1, 0, -1}, {1, 2, 1}}; }, [this](const GroundPicture& g, const MapMeshes&) { sent += g.w > 0; return nullptr; }};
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
    CHECK(advise([](int) { return 0.7f; }) == PresetAdvice::High);
    CHECK(advise([](int) { return 6.8f; }) == PresetAdvice::High);
    CHECK(advise([](int) { return 9.f; }) == PresetAdvice::Medium);
    CHECK(advise([](int) { return 20.f; }) == PresetAdvice::Low);
}
TEST(advice_ignores_a_slow_beginning_and_single_slow_frames) {
    CHECK(advise([](int i) { return i < 25 || i % 3 == 0 ? 40.f : 2.f; }) == PresetAdvice::High);
}
TEST(advice_needs_a_card_that_can_measure) { CHECK(!advise([](int) { return 0.f; })); }
