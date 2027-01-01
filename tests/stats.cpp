// What is counted during a match, the files made of it and their summary.
#include "dicebot.hpp"
#include "local.hpp"
#include "net/session.hpp"
#include "summary.hpp"
#include "test.hpp"
#include <random>
using namespace wz;
namespace fs = std::filesystem;
using enum Element;

static SpellKey key(Way way, std::initializer_list<Element> e, Magick m = Magick::None) {
    Cause c;
    c.way = way;
    c.magick = m;
    c.spell = spell(e);
    return SpellKey(c);
}

// Two teams of two on open ground, already fighting, everyone far away from each other until they are placed
struct Field {
    Match m;
    u32 seq = 0;
    explicit Field(const char* map = "sunken_courtyard", Mode mode = Mode::TeamDeathmatch) : m(testData(), loadMap(map), mode, {}, {{0, 0}, {1, 1}, {2, 0}, {3, 1}}, 1) {
        run(testData().countdown + 0.1f);
        for (u8 i = 0; i < 4; ++i) m.world.actors[i].protect = 0;
    }
    void run(float seconds) {
        for (int i = 0; i < int(seconds * kTickRate); ++i) {
            ++seq;
            for (u8 k = 0; k < 4; ++k) { // nobody does anything, but pushes still carry them
                InputCmd in;
                in.seq = seq;
                in.viewTick = m.world.tick;
                in.aim = m.world.actors[k].core.pos + dirFromAngle(m.world.actors[k].core.facing);
                m.applyInput(k, in);
            }
            m.tick();
        }
    }
    void place(u8 id, vec2 p) {
        m.world.actors[id].core.pos = p;
        m.world.actors[id].history.fill(p);
    }
    void cast(u8 id, std::initializer_list<Element> e, u8 button, vec2 aim, int ticks = 2) { // holds the button, then lets go
        m.world.actors[id].core.queue = spell(e);
        m.world.actors[id].core.cooldown = 0;
        for (int i = -12; i <= ticks; ++i) { // turns there first
            InputCmd in;
            in.seq = ++seq;
            in.viewTick = m.world.tick;
            in.aim = aim;
            in.buttons = i >= 0 && i < ticks ? button : 0;
            m.applyInput(id, in);
            m.tick();
        }
    }
    SpellStats& of(SpellKey k) { return m.record.spells[k]; }
};

TEST(stats_a_spell_gets_what_it_did) {
    Field f;
    vec2 a = f.m.world.actors[0].core.pos, dir = dirFromAngle(f.m.world.actors[0].core.facing);
    f.place(1, a + dir * 3.f);
    f.cast(0, {Arcane, Fire}, BtnCast, a + dir * 9.f, 30);
    const SpellStats& s = f.of(key(Way::Forward, {Fire, Arcane})); // in any order
    CHECK(s.casts == 1 && s.hits == 1 && s.damage > 1 && s.kills == 0 && s.friendHits == 0);
    const float before = s.damage;
    f.run(1); // it goes on burning
    CHECK(s.damage > before + 0.5f);
    f.m.world.actors[1].health = 0.1f;
    f.run(0.5f);
    CHECK(s.kills == 1 && s.casts == 1);
    CHECK(f.m.record.player(0)->kills == 1 && f.m.record.player(1)->deaths == 1 && f.m.record.player(0)->casts == 1);
    CHECK(f.m.record.spells.size() == 1);
}
TEST(stats_friends_and_oneself_are_kept_apart) {
    Field f;
    vec2 a = f.m.world.actors[0].core.pos, dir = dirFromAngle(f.m.world.actors[0].core.facing);
    f.place(2, a + dir * 2.f);
    f.cast(0, {Fire, Fire}, BtnCast, a + dir * 9.f, 20);
    const SpellStats& s = f.of(key(Way::Forward, {Fire, Fire}));
    CHECK(s.hits == 0 && s.friendHits == 1 && s.damage == 0 && s.friendDamage > 1);
    f.run(1);
    f.cast(0, {Shield, Earth, Arcane}, BtnCast, a + dir * 9.f);
    f.m.world.actors[0].health = 1;
    for (Structure& w : f.m.world.structures) w.health = 0; // a wall that bursts
    f.run(0.1f);
    const SpellStats& own = f.of(key(Way::Forward, {Shield, Earth, Arcane}));
    CHECK(own.selfHits == 1 && own.selfKills == 1 && own.kills == 0 && own.selfDamage <= 1.01f); // no more than there was to take
    CHECK(f.m.record.player(0)->selfKills == 1);
}
TEST(stats_mines_meteors_and_walls_remember_who_cast_them) {
    Field f;
    vec2 a = f.m.world.actors[0].core.pos, dir = dirFromAngle(f.m.world.actors[0].core.facing);
    f.cast(0, {Shield, Arcane}, BtnCast, a + dir * 5.f);
    REQUIRE(!f.m.world.structures.empty());
    f.run(2);
    f.cast(0, {Life}, BtnSelf, a); // something else in between, which does not set them off
    f.place(1, f.m.world.structures[0].box.pos);
    f.run(0.2f);
    CHECK(f.of(key(Way::Forward, {Shield, Arcane})).hits == 1 && f.of(key(Way::Forward, {Shield, Arcane})).damage > 5);
    f.m.world.actors[1].health = 100000;
    f.place(1, a + dir * 6.f);
    f.cast(0, {Fire, Fire, Earth}, BtnMagick, a + dir * 6.f);
    f.run(8);
    const SpellStats& storm = f.of(key(Way::Magick, {Fire, Fire, Earth}, Magick::MeteorStorm));
    CHECK(storm.casts == 1 && storm.damage > 0 && storm.hits <= 1); // many meteors, one cast
}
TEST(stats_a_push_over_the_edge_is_a_kill_of_that_spell) {
    Field f("shattered_span");
    const Arena& arena = f.m.arena;
    REQUIRE(!arena.gaps.empty());
    Actor& v = f.m.world.actors[1];
    // Walk from the middle of a gap to its edge, then throw the wizard back in
    vec2 gap = arena.gaps[0].zone.box.pos, edge = gap;
    vec2 dir{0, 1};
    for (int side = 0; side < 4; ++side) {
        dir = dirFromAngle(kPi / 2 * float(side));
        for (edge = gap; arena.blocked(edge, 0.7f) && glm::length(edge - gap) < 20;) edge += dir * 0.1f;
        if (!arena.blocked(edge, 0.7f)) break;
    }
    REQUIRE(!arena.blocked(edge, 0.7f));
    f.place(1, edge);
    f.place(0, edge + dir * 1.8f);
    f.cast(0, {Water, Water}, BtnSelf, gap);
    v.core.push = -dir * 18.f;
    f.run(0.5f);
    CHECK(!v.core.alive);
    CHECK(f.of(key(Way::Self, {Water, Water})).kills == 1);
    CHECK(f.m.record.player(0)->pushed == 1 && f.m.record.player(1)->falls == 0);
    f.m.world.actors[3].core.push = {0, 0};
    f.place(3, edge);
    f.m.world.actors[3].core.push = -dir * 18.f; // nobody's fault
    f.run(0.5f);
    CHECK(f.m.record.player(3)->falls == 1 && f.m.record.player(3)->selfKills == 1);
}
TEST(stats_know_whose_barrier_sent_a_beam_back) {
    Field f;
    vec2 a = f.m.world.actors[0].core.pos, dir = dirFromAngle(f.m.world.actors[0].core.facing);
    f.place(1, a + dir * 6.f);
    f.m.world.actors[1].core.facing = angleOf(-dir);
    f.cast(1, {Shield}, BtnCast, a);
    REQUIRE(f.m.world.structures.size() == 5);
    f.m.world.actors[0].health = 1;
    f.cast(0, {Arcane, Arcane}, BtnCast, a + dir * 9.f, 30);
    const SpellStats& s = f.of(key(Way::Forward, {Arcane, Arcane}));
    CHECK(s.selfKills == 1 && s.reflectedKills == 1 && s.kills == 0); // the rules: their own beam
    CHECK(f.m.record.player(1)->reflectedKills == 1 && f.m.record.player(1)->reflectedDamage > 0 && f.m.record.player(1)->kills == 0);
    CHECK(f.m.record.player(0)->reflectedKills == 0 && f.m.record.player(0)->selfKills == 1);
}

static std::vector<Match::Entrant> eight() {
    std::vector<Match::Entrant> e;
    for (u8 i = 0; i < 8; ++i) e.push_back({i, u8(i % 2)});
    return e;
}
static void fight(Match& m, std::vector<DiceBot>& bots, int ticks) {
    for (u32 t = 1; t <= u32(ticks) && m.phase != Phase::MatchEnd; ++t) {
        for (u8 i = 0; i < 8; ++i) {
            const Actor& a = m.world.actors[i];
            vec2 enemy{0};
            float best = 1e9f;
            for (const Actor& o : m.world.actors)
                if (float d = glm::length(o.core.pos - a.core.pos); o.used && o.core.alive && &o != &a && d < best) best = d, enemy = o.core.pos;
            InputCmd in = bots[i].next(a.core.pos, m.arena.points.empty() ? vec2(0) : m.arena.points[i % m.arena.points.size()], enemy);
            in.seq = t;
            in.viewTick = m.world.tick;
            m.applyInput(i, in);
        }
        m.tick();
        m.world.events.clear();
    }
}
static std::vector<DiceBot> eightBots(u32 seed) {
    std::vector<DiceBot> b;
    for (u32 i = 0; i < 8; ++i) b.emplace_back(seed + i);
    return b;
}

TEST(stats_counting_never_changes_the_game) {
    for (Mode mode : {Mode::TeamDeathmatch, Mode::LastWizardStanding, Mode::Capture}) {
        Match with(testData(), loadMap("ember_rift"), mode, {}, eight(), 3), without(testData(), loadMap("ember_rift"), mode, {}, eight(), 3);
        without.world.stats = nullptr;
        auto x = eightBots(20), y = eightBots(20);
        for (int i = 0; i < 100; ++i) {
            fight(with, x, 60);
            fight(without, y, 60);
            REQUIRE(encode(makeSnapshot(with, 0)) == encode(makeSnapshot(without, 0)));
        }
        CHECK(with.record.spells.size() > 10 && without.record.spells.empty());
    }
}
TEST(stats_add_up) {
    for (Mode mode : {Mode::TeamDeathmatch, Mode::LastWizardStanding, Mode::Capture}) {
        Match m(testData(), loadMap("ember_rift"), mode, {1000, 100, 100, 10000}, eight(), 9);
        auto bots = eightBots(50);
        fight(m, bots, 90 * kTickRate);
        SpellStats all;
        for (auto& [k, s] : m.record.spells) {
            all.casts += s.casts, all.hits += s.hits, all.friendHits += s.friendHits, all.damage += s.damage, all.kills += s.kills;
            CHECK(s.hits + s.friendHits <= s.casts * 7 && s.selfHits <= s.casts);
            CHECK(k.way == Way::Magick ? spellGroup(k) == std::string(magickName(k.magick)) : std::find(std::begin(kSpellGroups), std::end(kSpellGroups), spellGroup(k)) != std::end(kSpellGroups));
        }
        int casts = 0, hits = 0, kills = 0, deaths = 0, died = 0;
        float damage = 0;
        for (const PlayerRecord& p : m.record.players) {
            casts += p.casts, hits += p.hits, kills += p.kills, deaths += p.deaths, damage += p.damage;
            CHECK(p.kills == m.stats[p.slot].kills && p.deaths == m.stats[p.slot].deaths && p.longestLife <= p.seconds + 0.01f);
            float bySpell = 0;
            for (auto& [k, amount] : p.damageBy) bySpell += amount;
            CHECK(std::abs(bySpell - p.damage) < 0.5f);
        }
        for (auto& s : m.stats) died += s.deaths;
        CHECK(casts == all.casts && casts > 100 && hits == all.hits && deaths == died);
        CHECK(all.kills <= kills && std::abs(damage - all.damage) < 1);
        if (mode == Mode::Capture) CHECK(std::abs(m.record.points[0].held[0] + m.record.points[1].held[0] + m.record.points[2].held[0] - float(m.teamScore[0])) < 1.1f);
        if (mode != Mode::LastWizardStanding) CHECK(!isTeamMode(mode) || all.friendHits > 0);
    }
}
TEST(stats_someone_who_returns_goes_on_and_someone_new_starts_over) {
    Field f;
    f.m.record.player(0)->casts = 7;
    f.m.leaveField(0);
    f.run(1);
    f.m.returnPlayer(0);
    CHECK(f.m.record.player(0)->casts == 7 && f.m.record.players.size() == 4);
    f.m.removePlayer(0);
    CHECK(!f.m.record.player(0));
    f.m.addPlayer(0, 1);
    REQUIRE(f.m.record.player(0));
    CHECK(f.m.record.player(0)->casts == 0 && f.m.record.players.size() == 5 && f.m.record.players[0].casts == 7);
    for (int i = 0; i < 1000; ++i) f.m.removePlayer(0), f.m.addPlayer(0, 1); // coming and going for ever
    CHECK(f.m.record.players.size() <= 200);
    f.run(1);
}
TEST(stats_nothing_is_counted_in_the_sandbox) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::Sandbox, {}, {{0, 0}}, 1);
    CHECK(!m.world.stats);
    for (int i = 0; i < 200; ++i) m.tick();
    CHECK(m.record.players.size() == 1 && m.record.spells.empty() && m.record.seconds == 0);
}

// ---------------------------------------------------------------- files

struct TempFolder {
    fs::path path = fs::temp_directory_path() / ("wizzwar_test_" + std::to_string(std::random_device{}()));
    ~TempFolder() { std::error_code ec; fs::remove_all(path, ec); }
    std::vector<fs::path> files() const {
        std::vector<fs::path> v;
        std::error_code ec;
        for (auto& f : fs::directory_iterator(path, ec)) v.push_back(f.path());
        std::sort(v.begin(), v.end());
        return v;
    }
};
static MatchReport report(Mode mode, u8 winner, MatchEnd end) {
    Match m(testData(), loadMap("ember_rift"), mode, {}, eight(), 9);
    auto bots = eightBots(50);
    fight(m, bots, 20 * kTickRate);
    MatchReport r;
    r.stats = m.record;
    r.stats.end = end;
    r.mode = mode;
    r.map = "ember_rift";
    r.winner = winner;
    r.started = 1767225600; // 1 January 2026
    return r;
}

TEST(stats_file_has_everything_that_balancing_needs) {
    json j = toJson(report(Mode::Capture, 1, MatchEnd::Time));
    CHECK(j["mode"] == "capture" && j["map"] == "ember_rift" && j["modifiers"].is_array() && j["modifiers"].empty() && j["end"] == "time" && j["early"] == false);
    CHECK(j["started"] == "2026-01-01T00:00:00Z" && j["seconds"].get<double>() > 10 && j["result"]["winner"] == "red" && !j["game"].get<std::string>().empty());
    CHECK(j["players"].size() == 8 && j["players"][1]["team"] == "red" && j["points"].size() == 3 && j["points"][2]["name"] == "C");
    REQUIRE(j["spells"].size() > 3);
    for (const char* k : {"cast", "group", "casts", "hits", "damage", "kills", "selfKills", "elements"}) CHECK(j["spells"][0].contains(k));
    j = toJson(report(Mode::LastWizardStanding, 4, MatchEnd::PlayersLeft));
    CHECK(j["result"]["winner"] == 5 && j["early"] == true && !j.contains("points") && !j["players"][0].contains("team"));
}
TEST(stats_log_writes_one_file_per_match) {
    TempFolder t;
    {
        MatchLog log(t.path / "deep/er");
        log.add(report(Mode::TeamDeathmatch, 0, MatchEnd::Score));
        log.add(report(Mode::TeamDeathmatch, 0, MatchEnd::Score)); // in the same second
        log.finish();
    }
    int n = 0;
    for (auto& f : fs::directory_iterator(t.path / "deep/er")) {
        ++n;
        CHECK(f.path().extension() == ".json" && parseJson(readTextFile(f.path()), "x")["mode"] == "tdm");
    }
    CHECK(n == 2);
}
TEST(stats_log_survives_a_folder_that_cannot_be_written) {
    TempFolder t;
    fs::create_directories(t.path);
    std::ofstream(t.path / "file") << "not a folder";
    MatchLog log(t.path / "file");
    auto start = std::chrono::steady_clock::now();
    MatchReport r = report(Mode::TeamDeathmatch, 0, MatchEnd::Score);
    start = std::chrono::steady_clock::now();
    for (int i = 0; i < 50; ++i) log.add(r);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(50));
    log.finish();
    CHECK(t.files().size() == 1);
}

// A server with players on it. Returns when "until" is met
static void serve(Server& s, std::vector<std::unique_ptr<Session>>& c, float seconds, const std::function<bool()>& until) {
    static double now = 0;
    for (int i = 0; i < int(seconds * 60); ++i) {
        s.pump(1);
        s.tick();
        now += 1.0 / 60;
        for (auto& x : c) x->update(now);
        if (until()) return;
    }
    throw std::runtime_error("took too long");
}
static std::vector<std::unique_ptr<Session>> join(Server& s, int n) {
    std::vector<std::unique_ptr<Session>> c;
    for (int i = 0; i < n; ++i) c.push_back(std::make_unique<Session>()), c.back()->connect("127.0.0.1", s.port(), "Secretname", "", false);
    serve(s, c, 20, [&] { return std::all_of(c.begin(), c.end(), [&](auto& x) { return x->state == Session::State::Lobby && int(x->roster.players.size()) == n; }); });
    for (auto& x : c) x->setReady(true);
    serve(s, c, 20, [&] { return s.match() && (s.match()->phase == Phase::Playing || s.match()->mode == Mode::Sandbox); });
    return c;
}
static ServerConfig logging(const TempFolder& t, const char* mode) {
    ServerConfig c;
    c.port = 0;
    c.mode = mode;
    c.rotation = {"sunken_courtyard"};
    c.matchLog = t.path;
    return c;
}
TEST(net_stats_server_records_matches_without_names) {
    TempFolder t;
    ServerConfig cfg = logging(t, "tdm");
    cfg.limits.killsToWin = 1;
    {
        Server s(cfg, WZ_DATA_DIR);
        auto c = join(s, 2);
        for (int i = 0; i < 30; ++i) serve(s, c, 1, [] { return true; });
        s.match()->world.actors[1].protect = 0;
        s.match()->world.damage(1, 0, 9999);
        serve(s, c, 20, [&] { return !s.match(); }); // back in the lobby
    }
    auto files = t.files();
    REQUIRE(files.size() == 1);
    std::string text = readTextFile(files[0]);
    json j = parseJson(text, "x");
    CHECK(j["end"] == "score" && j["early"] == false && j["result"]["winner"].is_string());
    CHECK(text.find("Secret") == std::string::npos && text.find("127.0") == std::string::npos);
}
TEST(net_stats_early_ends_are_marked) {
    TempFolder t;
    {
        Server s(logging(t, "lws"), WZ_DATA_DIR);
        auto c = join(s, 2);
        serve(s, c, 1, [&] { return s.match()->record.seconds > 0.2f; });
        c[1]->disconnect();
        serve(s, c, 20, [&] { return s.match()->phase == Phase::MatchEnd; });
        serve(s, c, 1, [] { return true; });
    }
    REQUIRE(t.files().size() == 1); // not once more when the server closes
    json j = parseJson(readTextFile(t.files()[0]), "x");
    CHECK(j["end"] == "players left" && j["early"] == true);
    TempFolder u;
    {
        Server s(logging(u, "tdm"), WZ_DATA_DIR);
        auto c = join(s, 2);
        serve(s, c, 1, [&] { return s.match()->record.seconds > 0.2f; });
    } // stopped in the middle of the match
    REQUIRE(u.files().size() == 1);
    j = parseJson(readTextFile(u.files()[0]), "x");
    CHECK(j["end"] == "shutdown" && j["early"] == true && j["result"]["winner"].is_null());
}
TEST(net_stats_practice_leaves_no_file) {
    TempFolder t;
    {
        ServerConfig practice = logging(t, "map");
        practice.training.emplace();
        Server s(practice, WZ_DATA_DIR);
        auto c = join(s, 1);
        for (int i = 0; i < 60; ++i) serve(s, c, 1, [] { return true; });
    }
    CHECK(!fs::exists(t.path));
}
TEST(settings_of_a_server_are_on_by_default_and_can_be_switched_off) { // statistics, records, and the vote on the bots
    TempFolder t;
    fs::create_directories(t.path);
    auto with = [&](const char* more) {
        std::ofstream(t.path / "s.json") << R"({"port": 1, "maxPlayers": 8, "mapRotation": ["x"])" << more << "}";
        return loadServerConfig(t.path / "s.json");
    };
    for (const ServerConfig& c : {loadServerConfig(fs::path(WZ_DATA_DIR) / "server.json"), with("")}) CHECK(c.matchLog == "matches" && c.nightRecords == "records/nights.json" && c.voteBots && c.watchers == kMaxWatchers && (c.sides == std::array<BotChoice, 2>{})); // ours, and a file from before
    const ServerConfig off = with(R"(, "matchLog": "", "nightRecords": "", "voteBots": false, "watchers": 0, "blueBots": 3, "redBots": 2, "redStrength": "hard")");
    CHECK(off.matchLog.empty() && off.nightRecords.empty() && !off.voteBots && off.watchers == 0 && (off.sides == std::array<BotChoice, 2>{{{3, BotLevel::None}, {2, BotLevel::Hard}}}));
    for (const char* wrong : {R"(, "blueBots": 8)", R"(, "redBots": -1)", R"(, "redStrength": "strong")", R"(, "blueStrength": 2)"}) {
        bool refused = false;
        try { with(wrong); } catch (const std::exception&) { refused = true; }
        CHECK(refused);
    }
}

// ---------------------------------------------------------------- summary

static json small(const char* map, const char* winner, int kills, int selfKills, bool early = false, const char* balance = "aa") {
    json spells = {{{"cast", "forward"}, {"group", "Beam"}, {"elements", {"fire", "arcane"}}, {"casts", 10}, {"hits", 5}, {"damage", 100}, {"kills", kills}, {"friendKills", 0}, {"selfKills", selfKills}, {"reflectedKills", 0}},
                   {{"cast", "self"}, {"group", "On oneself"}, {"elements", {"life"}}, {"casts", 30}, {"hits", 0}, {"damage", 0}, {"kills", 0}, {"friendKills", 0}, {"selfKills", 0}, {"reflectedKills", 0}}};
    return {{"format", 1}, {"map", map}, {"mode", "tdm"}, {"balance", balance}, {"started", "2026-03-04T20:00:00Z"}, {"early", early}, {"seconds", 600}, {"spells", spells},
            {"players", {{{"deaths", kills + selfKills}, {"selfKills", selfKills}, {"friendKills", 0}}}}, {"result", {{"winner", winner}}}};
}
static std::string printed(const Summary& s) {
    std::ostringstream o;
    s.print(o);
    return o.str();
}
TEST(stats_summary_adds_up_and_says_on_how_many_matches) {
    Summary s({});
    s.add(small("a_map", "blue", 3, 1));
    s.add(small("a_map", "red", 3, 1));
    s.add(small("b_map", "blue", 0, 0));
    s.add(small("a_map", "blue", 50, 0, true)); // ended early
    std::string t = printed(s);
    auto has = [&](const char* x) { return t.find(x) != std::string::npos; };
    CHECK(s.matches() == 3 && has("3 matches, 30 minutes") && has("1 more ended early") && has("few matches"));
    CHECK(has("Fire Arcane") && has("Life, on oneself") && has("Self-kills: 2 of 8 deaths (25.0 %)") && !has("balance files changed"));
    CHECK(t.find("Life, on oneself") < t.find("Fire Arcane")); // most used first
    CHECK(has("a_map") && has("b_map") && has("Frost Nova")); // magicks also if nobody cast them
    CHECK(t.find("Life, on oneself", t.find("Highest share")) == std::string::npos); // no kills, not in that list
    Summary early({.early = true});
    early.add(small("a_map", "blue", 50, 0, true));
    CHECK(early.matches() == 1);
}
TEST(stats_summary_options_and_strange_files) {
    Summary s({.map = "a_map", .since = "2026-01-01", .groups = true});
    s.add(small("a_map", "blue", 3, 1));
    s.add(small("a_map", "blue", 3, 1, false, "bb"));
    s.add(small("b_map", "blue", 3, 1));
    std::string t = printed(s);
    CHECK(s.matches() == 2 && t.find("balance files changed") != std::string::npos && t.find("Lightning") != std::string::npos); // also what nobody uses
    std::vector<json> strange{json(), json::array(), json{{"format", 2}}, json{{"format", 1}}, small("a_map", "blue", 3, 1)};
    strange.back()["spells"][1].erase("casts");
    for (const char* time : {"", "yesterday", "2026-03-04", "2026-03-04T20:00:00", "2026-03-04T20:00:00Zz"}) strange.push_back(small("a_map", "blue", 3, 1)), strange.back()["started"] = time;
    size_t refused = 0;
    for (const json& j : strange) try { s.add(j); } catch (const std::exception&) { ++refused; }
    CHECK(refused == strange.size() && s.matches() == 2 && printed(s) == t);
    CHECK(printed(Summary({})).find("0 matches") == 0);
}
TEST(stats_summary_reads_real_files) {
    Summary s({});
    for (Mode m : {Mode::TeamDeathmatch, Mode::LastWizardStanding, Mode::Capture}) s.add(toJson(report(m, 1, MatchEnd::Score)));
    CHECK(s.matches() == 3 && printed(s).find("capture") != std::string::npos);
}
#ifndef _WIN32
TEST(stats_days_are_those_of_this_computer) {
    const char* old = std::getenv("TZ");
    const std::string before = old ? old : "";
    setenv("TZ", "XYZ-5", 1); // five hours before UTC
    tzset();
    json late = small("a_map", "blue", 3, 1);
    late["started"] = "2026-03-04T20:00:00Z"; // one o'clock in the morning here
    Summary s({.since = "2026-03-05"}), next({.since = "2026-03-06"});
    s.add(late), next.add(late);
    const std::string t = printed(s);
    old ? setenv("TZ", before.c_str(), 1) : unsetenv("TZ");
    tzset();
    CHECK(s.matches() == 1 && next.matches() == 0 && t.find("2026-03-05 to 2026-03-05") != std::string::npos);
}
#endif
