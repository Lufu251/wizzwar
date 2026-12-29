// The best nights: their order, the file they are kept in, and what a server tells about them.
#include "find.hpp"
#include "net.hpp"
#include "records.hpp"
#include <filesystem>
#include <fstream>
namespace fs = std::filesystem;

namespace {
struct Folder {
    fs::path path = fs::temp_directory_path() / ("wizzwar_records_" + std::to_string(std::random_device{}()));
    Folder() { fs::create_directories(path); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    fs::path file() const { return path / "night_records.json"; }
};
NightRecord night(int wave, int felled, std::vector<std::string> names, int bots = 0) {
    NightRecord r;
    r.wave = u16(wave);
    r.felled = u16(felled);
    r.seconds = 300;
    r.bots = u8(bots);
    r.date = "2026-12-31";
    r.names = std::move(names);
    return r;
}
} // namespace

TEST(records_the_wave_counts_first_and_then_the_enemies) {
    Folder t;
    NightBook b(t.file());
    CHECK(b.add(2, night(7, 50, {"Ada", "Ben"})) == 0);
    CHECK(b.add(2, night(7, 60, {"Cem", "Dora"})) == 0);
    CHECK(b.add(2, night(9, 10, {"Eli", "Finn"})) == 0);
    CHECK(b.add(2, night(7, 60, {"Gwen", "Hal"})) == 2); // whoever was there first stays in front
    CHECK(b.add(2, night(3, 5, {"Ida", "Jo"})) == 4);
    CHECK(b.add(2, night(2, 5, {"Kim", "Lea"})) == -1);  // the list is full
    CHECK(b.add(2, night(8, 1, {"Kim", "Lea"})) == 1);
    CHECK(b.best()[1].size() == size_t(kNightsKept) && b.best()[1][0].names[0] == "Eli" && b.best()[1].back().wave == 7);
    CHECK(b.best()[0].empty() && b.best()[2].empty()); // every size of the group has its own
    CHECK(b.add(0, night(8, 1, {"Kim"})) == -1 && b.add(9, night(8, 1, {"Kim"})) == -1 && b.add(1, night(8, 1, {})) == -1);
}
TEST(records_a_group_is_there_once_with_its_best_night) {
    Folder t;
    NightBook b(t.file());
    CHECK(b.add(3, night(5, 40, {"Ada", "Ben"}, 1)) == 0);
    CHECK(b.add(3, night(4, 90, {"Ben", "Ada"}, 1)) == -1);
    CHECK(b.add(3, night(5, 41, {"Ben", "Ada"}, 1)) == 0);
    CHECK(b.best()[2].size() == 1 && b.best()[2][0].felled == 41);
    CHECK(b.add(3, night(5, 10, {"Ada", "Ben", "Cem"})) == 1); // with a friend instead of a bot it is another one
}
TEST(records_stay_after_a_restart) {
    Folder t;
    {
        NightBook b(t.path / "new" / "night_records.json"); // makes its folder
        b.add(1, night(12, 88, {"\"Zo\xc3\xab\" \\ <b>"}));
        b.add(8, night(65535, 65535, {"Ada", "Ben"}, 6));
    }
    NightBook b(t.path / "new" / "night_records.json");
    REQUIRE(b.best()[0].size() == 1 && b.best()[7].size() == 1);
    CHECK(b.best()[0][0].wave == 12 && b.best()[0][0].names[0] == cleanName("\"Zo\xc3\xab\" \\ <b>") && b.best()[0][0].date == "2026-12-31");
    CHECK(b.best()[7][0].wave == 65535 && b.best()[7][0].bots == 6 && b.best()[7][0].names.size() == 2);
    CHECK(!fs::exists(t.path / "new" / "night_records.json.part"));
}
TEST(records_a_damaged_file_is_set_aside) {
    for (const char* text : {"", "{", "[]", "{\"format\": 2, \"nights\": {}}", "{\"format\": 1}", "{\"format\": 1, \"nights\": {\"1\": 5}}", "{\"format\": 1, \"nights\": {\"2\": [{\"wave\": -3}]}}", "{\"format\": 1, \"nights\": {\"2\": [{\"wave\": 3, \"defeated\": 1, \"seconds\": 1, \"bots\": 0, \"names\": [7]}]}}"}) {
        Folder t;
        for (int round = 0; round < 2; ++round) { // the second one must not replace the first
            std::ofstream(t.file(), std::ios::binary) << text;
            NightBook b(t.file());
            for (const auto& l : b.best()) CHECK(l.empty());
            CHECK(b.add(1, night(2, 3, {"Ada"})) == 0);
            b.finish();
            CHECK(fs::exists(t.file()));
        }
        CHECK(readTextFile(t.path / "night_records.json.damaged") == text && readTextFile(t.path / "night_records.json.damaged2") == text);
        CHECK(NightBook(t.file()).best()[0].size() == 1);
    }
}
TEST(records_fit_into_a_packet_and_bad_ones_are_refused) {
    RecordsMsg m;
    m.on = 1;
    for (auto& l : m.best)
        for (int i = 0; i < kNightsKept; ++i) l.push_back(night(70 - i, 900, std::vector<std::string>(8, "Sixteen letters!")));
    const std::vector<u8> bytes = encode(m);
    const auto r = decode<RecordsMsg>(bytes.data(), bytes.size());
    REQUIRE(r);
    CHECK(r->best[7][4].names[7] == "Sixteen letters!" && r->best[7][4].wave == 66 && r->place == kNoPlace);
    for (size_t n = 0; n < bytes.size(); n += 7) CHECK(!decode<RecordsMsg>(bytes.data(), n));
}
static bool lose(Lobby& l) { // everybody falls
    Match& m = *const_cast<Match*>(l.server.match());
    for (u8 i = 0; i < kMaxPlayers; ++i)
        if (m.world.actors[i].used) m.world.actors[i].protect = 0, m.world.damage(i, kNoActor, 1000);
    return l.until(3, [&] { return m.phase == Phase::MatchEnd; });
}
TEST(net_records_a_night_gets_onto_the_list_of_the_server) {
    Folder t;
    ServerConfig c = votes({"ruined_chapel"}, "night");
    c.nightRecords = t.file(); // a full path
    c.botPlaces = 3;
    c.lobbyCountdown = 0;
    {
        Lobby l(c, 2);
        REQUIRE(l.until(2, [&] { return l.all[0]->records.on && l.all[0]->records.best[2].empty(); }));
        for (Session* s : l.all) s->setReady(true);
        REQUIRE(l.until(8, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing && l.all[1]->state == S::Match; }));
        REQUIRE(l.until(2, [&] { return l.all[0]->view(1).group == 3; }));
        l.server.match()->round = 4; // nobody wants to wait that long. Both have then been there for one of four waves
        l.until(0.2f, [] { return false; });
        l.server.match()->round = 1;
        l.server.match()->felled = 23;
        REQUIRE(lose(l));
        REQUIRE(l.until(2, [&] { return l.all[0]->records.place == 0 && l.all[1]->records.place == 0; }));
        const auto& list = l.all[1]->records.best[2];
        REQUIRE(list.size() == 1);
        CHECK(l.all[1]->records.wizards == 3 && list[0].wave == 1 && list[0].felled == 23 && list[0].bots == 1);
        CHECK(list[0].names == (std::vector<std::string>{"P0", "P1"}));
    }
    ServerConfig off = c;
    off.nightRecords.clear();
    Lobby without(off, 1), again(c, 1); // a new server knows it, and one that keeps nothing says so
    REQUIRE(again.until(2, [&] { return again.all[0]->records.on != 0; }));
    CHECK(again.all[0]->records.best[2].size() == 1 && again.all[0]->records.place == kNoPlace && !without.all[0]->records.on);
}
TEST(net_records_nobody_gets_on_the_list_for_a_short_visit) {
    Folder t;
    ServerConfig c = votes({"ruined_chapel"}, "night");
    c.nightRecords = t.file();
    c.lobbyCountdown = 0;
    Lobby l(c, 1);
    l.all[0]->setReady(true);
    REQUIRE(l.until(8, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing; }));
    auto wave = [&](int n) { l.server.match()->round = n; l.until(0.1f, [] { return false; }); };
    for (int n = 2; n <= 5; ++n) wave(n);
    l.all.push_back(&l.add("Late"));
    REQUIRE(l.until(4, [&] { return l.all[1]->state == S::Match; }));
    wave(6);
    REQUIRE(lose(l));
    REQUIRE(l.until(2, [&] { return l.all[0]->records.place == 0; }));
    CHECK(l.all[0]->records.wizards == 1); // the group counts when a wave begins
    const auto& list = l.all[0]->records.best[0];
    CHECK(list.size() == 1 && list[0].wave == 6 && list[0].names == std::vector<std::string>{"P0"});
}
TEST(records_can_be_switched_off_in_the_settings) {
    Folder t;
    CHECK(loadServerConfig(fs::path(WZ_DATA_DIR) / "server.json").nightRecords == "records/nights.json" && loadServerConfig(fs::path(WZ_DATA_DIR) / "server.json").voteBots);
    std::ofstream(t.path / "s.json") << R"({"port": 1, "maxPlayers": 8, "mapRotation": ["x"], "nightRecords": "", "voteBots": false})";
    CHECK(loadServerConfig(t.path / "s.json").nightRecords.empty() && !loadServerConfig(t.path / "s.json").voteBots);
}
