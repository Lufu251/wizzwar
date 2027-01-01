// Bots on a real server: they fill places, make room for people, and go on for those who leave.
#include "net.hpp"
#include "net/training.hpp"
#include "summary.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>

static ServerConfig withBots(int places, const char* mode = "tdm", int maxPlayers = 8) {
    ServerConfig c = votes({"pumpkin_hollow"}, mode);
    c.botPlaces = places;
    c.maxPlayers = maxPlayers;
    c.lobbyCountdown = 0;
    return c;
}
static int bots(const Session& s, int team = -1) {
    return int(std::count_if(s.roster.players.begin(), s.roster.players.end(), [&](const RosterEntry& p) { return p.bot != BotLevel::None && (team < 0 || p.team == team); }));
}
static bool strong(const Session& s, BotLevel level) { // all bots in the list
    return bots(s) > 0 && std::all_of(s.roster.players.begin(), s.roster.players.end(), [&](const RosterEntry& p) { return p.bot == BotLevel::None || p.bot == level; });
}
static u8 voted(const Session& s, BotGroup g) { return s.roster.bots[size_t(g)].bots; }
static void each(Session& s, u8 number, BotLevel level = BotLevel::None) { for (BotGroup g : {BotGroup::Blue, BotGroup::Red}) s.voteBots(g, number, level); } // the same for both teams
static bool sides(const Session& s, int blue, int red) { return bots(s, 0) == blue && bots(s, 1) == red; }
static bool fights(Lobby& l, float seconds = 8) {
    for (Session* s : l.all) s->setReady(true);
    return l.until(seconds, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing && std::all_of(l.all.begin(), l.all.end(), [](Session* s) { return s->state == S::Match; }); });
}
static Match& match(Lobby& l) { return *const_cast<Match*>(l.server.match()); }

TEST(net_bots_fill_the_lobby_and_make_room) {
    Lobby l(withBots(4), 1);
    REQUIRE(l.until(2, [&] { return bots(*l.all[0]) == 3; }));
    CHECK(l.first().botPlaces == 4 && bots(*l.all[0], 0) == 1 && bots(*l.all[0], 1) == 2 && l.first().host == kNoActor);
    l.all[0]->setTeam(1); // the bots make the teams even again
    REQUIRE(l.until(2, [&] { return bots(*l.all[0], 0) == 2 && bots(*l.all[0], 1) == 1; }));
    for (int n = 2; n <= 5; ++n) {
        l.all.push_back(&l.add("Q" + std::to_string(n)));
        REQUIRE(l.until(3, [&] { return l.all.back()->state == S::Lobby && bots(*l.all[0]) == std::max(0, 4 - n) && int(l.first().players.size()) == std::max(4, n); }));
    }
    l.all[4]->disconnect(), l.all[3]->disconnect();
    REQUIRE(l.until(3, [&] { return bots(*l.all[0]) == 1; }));
}
TEST(net_bots_never_keep_people_out) {
    Lobby l(withBots(4, "tdm", 4), 1);
    REQUIRE(l.until(2, [&] { return bots(*l.all[0]) == 3; }));
    for (int n = 2; n <= 4; ++n) {
        l.all.push_back(&l.add("Q" + std::to_string(n)));
        REQUIRE(l.until(3, [&] { return l.all.back()->state == S::Lobby; }));
    }
    CHECK(l.until(2, [&] { return bots(*l.all[0]) == 0; }));
    Session& late = l.add("Late");
    REQUIRE(l.until(3, [&] { return late.state == S::Offline; }));
    CHECK(late.error == "The server is full.");
}
TEST(net_bots_one_player_gets_a_real_match) {
    for (const char* mode : {"tdm", "lws", "capture"}) {
        Lobby l(withBots(6, mode), 1);
        REQUIRE(fights(l));
        const Match& m = match(l);
        CHECK(m.mode != Mode::Sandbox && std::string(modeKey(u8(m.mode))) == mode);
        int here = 0;
        for (int i = 0; i < kMaxPlayers; ++i) here += m.world.actors[size_t(i)].used;
        CHECK(here == 6 && bots(*l.all[0]) == 5);
    }
}
TEST(net_bots_a_friend_takes_over_in_every_mode) {
    for (const char* mode : {"tdm", "lws", "capture"})
        for (bool down : {false, true}) {
            Lobby l(withBots(4, mode), 1);
            REQUIRE(fights(l));
            Match& m = match(l);
            const u8 mine = l.all[0]->slot, myTeam = l.all[0]->player(mine)->team;
            for (u8 i = 0; i < kMaxPlayers; ++i)
                if (m.botLevel(i) != BotLevel::None) {
                    m.stats[i].kills = 3 + i;
                    if (down) m.world.actors[i].protect = 0, m.world.damage(i, kNoActor, 1000);
                }
            l.until(0.1f, [] { return false; });
            Session& friendly = l.add("Friend");
            REQUIRE(l.until(3, [&] { return friendly.state == S::Match; }));
            const u8 slot = friendly.slot;
            CHECK(slot != mine && m.botLevel(slot) == BotLevel::None && m.stats[slot].kills >= 3);
            CHECK(!isTeamMode(m.mode) || m.world.actors[slot].team != myTeam); // two people: one on each side
            REQUIRE(l.until(2, [&] { return bots(*l.all[0]) == 2 && l.all[0]->player(slot) && l.all[0]->player(slot)->name == "Friend"; }));
            if (!down) {
                REQUIRE(l.until(2, [&] { return friendly.self.alive; }));
                CHECK(glm::length(friendly.self.pos - m.world.actors[slot].core.pos) < 2);
            } else if (m.mode == Mode::LastWizardStanding) CHECK(!m.world.actors[slot].core.alive);
        }
}
TEST(net_bots_go_on_for_those_who_leave) {
    Lobby l(withBots(4), 2);
    REQUIRE(fights(l));
    Match& m = match(l);
    const u8 slot = l.all[1]->slot;
    m.stats[slot].kills = 5;
    const vec2 at = m.world.actors[slot].core.pos;
    l.all[1]->disconnect();
    REQUIRE(l.until(3, [&] { return bots(*l.all[0]) == 3; }));
    CHECK(m.world.actors[slot].used && m.botLevel(slot) == BotLevel::Normal && m.stats[slot].kills == 5);
    CHECK(l.until(5, [&] { return glm::length(m.world.actors[slot].core.pos - at) > 2; }));
    CHECK(l.server.match() == &m); // one person is enough
    l.all[0]->disconnect();
    REQUIRE(l.until(3, [&] { return !l.server.match(); })); // but nobody is too few
}
TEST(net_bots_stand_in_while_the_connection_is_lost) {
    ServerConfig c = withBots(4);
    c.reconnectSeconds = 30;
    Lobby l(c, 1);
    l.all.push_back(&l.add("P1", "", 0)); // over the proxy, so that the cable can be cut
    REQUIRE(l.until(3, [&] { return l.all[1]->state == S::Lobby; }));
    REQUIRE(fights(l));
    Match& m = match(l);
    const u8 slot = l.all[1]->slot;
    m.stats[slot].kills = 4;
    const Place place = l.all[1]->place;
    l.all[1]->lag->loss = 1;
    REQUIRE(l.until(12, [&] { return m.botLevel(slot) != BotLevel::None; }));
    CHECK(l.until(2, [&] { return l.all[0]->player(slot) && l.all[0]->player(slot)->lostFor > 0; }));
    Session& newcomer = l.add("New"); // does not get the place that is reserved
    REQUIRE(l.until(3, [&] { return newcomer.state == S::Match; }));
    CHECK(newcomer.slot != slot);
    Session& back = l.comeBack(place);
    REQUIRE(l.until(4, [&] { return back.state == S::Match; }));
    CHECK(back.slot == slot && m.botLevel(slot) == BotLevel::None && m.stats[slot].kills >= 4);
}
TEST(net_bots_from_the_lobby_into_the_match) {
    ServerConfig c = withBots(4);
    c.lobbyCountdown = 1;
    Lobby l(c, 3);
    l.all[0]->setReady(true), l.all[1]->setReady(true);
    REQUIRE(l.until(5, [&] { return l.all[0]->state == S::Match && l.all[2]->roster.inMatch; }));
    const Match& m = match(l);
    CHECK(l.all[2]->state == S::Lobby && bots(*l.all[0]) == 1);
    l.all[2]->joinMatch();
    REQUIRE(l.until(3, [&] { return l.all[2]->state == S::Match; }));
    int here = 0, brains = 0;
    for (u8 i = 0; i < kMaxPlayers; ++i) here += m.world.actors[i].used, brains += m.botLevel(i) != BotLevel::None;
    CHECK(here >= 3 && here <= 4 && brains == here - 3);
    CHECK(l.until(2, [&] { return l.all[2]->player(l.all[2]->slot) && l.all[2]->player(l.all[2]->slot)->name == "P2" && l.all[2]->player(l.all[2]->slot)->playing; }));
}
TEST(net_results_end_as_soon_as_everybody_wants_to_go_on) {
    Lobby l(withBots(4), 2);
    REQUIRE(fights(l));
    auto over = [&] {
        Match& m = match(l);
        m.teamScore[0] = 1000;
        return l.until(3, [&] { return l.all[0]->view(1).phase == Phase::MatchEnd && l.all[1]->view(1).phase == Phase::MatchEnd; });
    };
    REQUIRE(over());
    l.all[0]->setReady(true);
    CHECK(!l.until(1, [&] { return l.all[0]->state == S::Lobby; }));
    CHECK(l.all[1]->player(l.all[0]->slot)->ready);
    const int before = l.all[0]->matchCounter;
    l.all[1]->setReady(true);
    REQUIRE(l.until(3, [&] { return l.all[0]->matchCounter > before && l.all[1]->state == S::Match; })); // straight into the next one
    REQUIRE(l.until(6, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing; }));
    REQUIRE(over());
    l.all[0]->setReady(true);
    l.all[1]->toLobby();
    REQUIRE(l.until(2, [&] { return l.all[0]->state == S::Lobby && l.all[1]->state == S::Lobby; }));
    REQUIRE(l.until(1, [&] { return l.all[0]->player(l.all[0]->slot)->ready; }));
    CHECK(!l.all[0]->player(l.all[1]->slot)->ready);
}
TEST(net_bots_against_oneself_from_the_menu) {
    Session s;
    Training t(s, WZ_DATA_DIR);
    const auto begin = std::chrono::steady_clock::now();
    auto until = [&](float seconds, const std::function<bool()>& f) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            s.update(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
            t.update();
            if (f()) return true;
        }
        return false;
    };
    for (const PlaySetup& p : {PlaySetup{.wizards = 2, .bots = BotLevel::Easy, .map = "sunken_courtyard", .friends = 0, .foes = 1}, PlaySetup{8, BotLevel::Hard, u8(Mode::LastWizardStanding), ""}, PlaySetup{5, BotLevel::Normal, u8(Mode::LastWizardStanding), "ember_rift"}}) {
        t.play(p, "Ada");
        REQUIRE(t.playing() && !t.practising());
        REQUIRE(until(5, [&] { return s.state == S::Match && s.self.alive; }));
        CHECK(int(s.roster.players.size()) == p.wizards && bots(s) == p.wizards - 1);
        CHECK((p.map.empty() || s.matchInfo.mapId == p.map) && u8(s.matchInfo.mode) == p.mode);
        if (p.map.empty()) CHECK(loadMap(s.matchInfo.mapId).maxPlayers >= 8);
        t.stop();
        CHECK(!t.active() && s.state == S::Offline);
    }
    t.play({2, BotLevel::Easy, u8(Mode::LastWizardStanding), "no_such_map"}, "Ada");
    CHECK(!t.active() && !t.error.empty() && t.failed == Training::Kind::Bots);
}
TEST(net_match_log_marks_bots) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("wz_bots_" + std::to_string(std::random_device{}()));
    {
        ServerConfig c = withBots(4);
        c.matchLog = dir;
        Lobby l(c, 1);
        REQUIRE(fights(l));
        l.until(1, [] { return false; });
        match(l).teamScore[1] = 1000;
        REQUIRE(l.until(3, [&] { return l.all[0]->view(1).phase == Phase::MatchEnd; }));
        l.server.shutdown("done");
    }
    int files = 0;
    for (const auto& f : fs::directory_iterator(dir)) {
        const json j = parseJson(readTextFile(f.path()), "log");
        ++files;
        CHECK(j.at("bots") == 3 && j.at("players").size() == 4);
        CHECK(std::count_if(j["players"].begin(), j["players"].end(), [](const json& p) { return p.value("bot", "") == "normal"; }) == 3);
        Summary people({}), all({.bots = true});
        people.add(j), all.add(j);
        CHECK(people.matches() == 0 && all.matches() == 1);
        std::ostringstream out;
        people.print(out);
        CHECK(out.str().find("--bots") != std::string::npos);
    }
    CHECK(files == 1);
    fs::remove_all(dir);
}
TEST(net_bots_voted_for_while_a_place_is_reserved) {
    ServerConfig c = withBots(0);
    c.reconnectSeconds = 3;
    c.hostKey = {{5, 7}};
    Net n(c);
    Session& host = *n.clients.emplace_back(std::make_unique<Session>());
    host.connect("127.0.0.1", n.server.port(), "Host", "", false, false, c.hostKey);
    REQUIRE(n.until(3, [&] { return host.state == S::Lobby; }));
    Session &ben = n.add("Ben", "", 0), &cem = n.add("Cem");
    REQUIRE(n.until(4, [&] { return ben.state == S::Lobby && cem.state == S::Lobby; }));
    for (auto& s : n.clients) s->setReady(true);
    REQUIRE(n.until(8, [&] { return n.server.match() && n.server.match()->phase == Phase::Playing && ben.state == S::Match; }));
    const u8 slot = ben.slot;
    ben.lag->loss = 1;
    REQUIRE(n.until(float(kMaxSilence) + 3, [&] { return n.server.match()->isReserved(slot); }));
    each(host, 3);
    REQUIRE(n.until(6, [&] { return !n.server.match()->isReserved(slot); }));
    n.run(1, [] { return false; });
    const RosterEntry* e = host.player(slot);
    CHECK(!e || !e->playing || n.server.match()->world.actors[slot].used); // nobody is in the list without a wizard
    Session& late = n.add("Late");
    REQUIRE(n.until(4, [&] { return late.state == S::Match; }));
    CHECK(n.until(testData().tdm.respawnDelay + 3, [&] { return n.server.match()->world.actors[late.slot].core.alive; }));
}

// ---------------------------------------------------------------- the players vote on them

TEST(net_bots_the_votes_decide_how_many) {
    Lobby l(withBots(6, "lws"), 3);
    REQUIRE(l.until(2, [&] { return bots(*l.all[0]) == 3; }));
    CHECK(l.first().voteBots && voted(*l.all[0], BotGroup::All) == kNoVote);
    auto show = [&](int n) { return l.until(2, [&] { return bots(*l.all[0]) == n && voted(*l.all[0], BotGroup::All) == n; }); };
    l.all[0]->voteBots(BotGroup::All, 0);
    CHECK(show(0)); // one vote is enough against none
    l.all[1]->voteBots(BotGroup::All, 5);
    l.until(0.3f, [] { return false; });
    CHECK(bots(*l.all[0]) == 0); // a tie: fewer
    l.all[2]->voteBots(BotGroup::All, 5);
    CHECK(show(5));
    CHECK(l.first().players.size() == 8);
    l.all.push_back(&l.add("Late")); // people always get in
    REQUIRE(l.until(3, [&] { return l.all.back()->state == S::Lobby && bots(*l.all[0]) == 4 && l.first().players.size() == 8; }));
    for (Session* s : l.all) s->voteBots(BotGroup::All, kNoVote);
    CHECK(l.until(2, [&] { return bots(*l.all[0]) == 2 && voted(*l.all[0], BotGroup::All) == kNoVote; })); // filled up to six again
}
TEST(net_bots_the_votes_decide_how_strong) {
    ServerConfig c = withBots(6, "lws");
    c.bots = BotLevel::Normal;
    Lobby l(c, 3);
    auto show = [&](BotLevel level) { return l.until(2, [&] { return strong(*l.all[0], level); }); };
    REQUIRE(show(BotLevel::Normal));
    l.all[0]->voteBots(BotGroup::All, kNoVote, BotLevel::Hard);
    CHECK(show(BotLevel::Hard)); // one vote is enough against none
    CHECK(voted(*l.all[0], BotGroup::All) == kNoVote && bots(*l.all[0]) == 3); // and says nothing about how many
    l.all[1]->voteBots(BotGroup::All, kNoVote, BotLevel::Easy);
    CHECK(show(BotLevel::Easy)); // a tie: the easier ones
    l.all[2]->voteBots(BotGroup::All, 4, BotLevel::Hard);
    CHECK(show(BotLevel::Hard) && bots(*l.all[0]) == 4);
    l.all[2]->voteBots(BotGroup::All, 2, BotLevel::Hard); // the number alone
    CHECK(l.until(2, [&] { return bots(*l.all[0]) == 2; }) && show(BotLevel::Hard));
    CHECK(l.first().players[2].botVotes[2].level == BotLevel::Hard && l.first().players[2].botVotes[2].bots == 2 && l.first().players[1].botVotes[2].level == BotLevel::Easy);
    REQUIRE(fights(l));
    int found = 0;
    for (u8 i = 0; i < kMaxPlayers; ++i)
        found += match(l).botLevel(i) == BotLevel::Hard;
    CHECK(found == 2);
    match(l).finish();
    REQUIRE(l.until(3, [&] { return l.all[0]->state == S::Lobby && l.all[1]->state == S::Lobby && l.all[2]->state == S::Lobby; }));
    CHECK(show(BotLevel::Hard)); // also for the next match
    l.all[2]->disconnect(); // and their vote has gone with them
    REQUIRE(l.until(3, [&] { return l.server.playerCount() == 2; }));
    CHECK(show(BotLevel::Easy));
    for (int i = 0; i < 2; ++i) l.all[size_t(i)]->voteBots(BotGroup::All, kNoVote);
    CHECK(show(BotLevel::Normal));
}
TEST(net_bots_who_step_in_are_as_strong_as_the_others) {
    ServerConfig c = withBots(5);
    c.bots = BotLevel::Normal;
    Lobby l(c, 3);
    for (Session* s : l.all) each(*s, 1, BotLevel::Hard);
    REQUIRE(l.until(2, [&] { return strong(*l.all[0], BotLevel::Hard) && bots(*l.all[0]) == 2; }));
    REQUIRE(fights(l));
    for (Session* s : l.all) each(*s, 1, BotLevel::Easy); // counts for the next match
    l.until(0.3f, [] { return false; });
    const u8 left = l.all[2]->slot;
    l.all[2]->disconnect();
    REQUIRE(l.until(3, [&] { return match(l).botLevel(left) != BotLevel::None; }));
    CHECK(match(l).botLevel(left) == BotLevel::Hard && strong(*l.all[0], BotLevel::Hard));
    match(l).finish();
    CHECK(l.until(4, [&] { return l.all[0]->state == S::Lobby && strong(*l.all[0], BotLevel::Easy); }));
}
TEST(net_bots_voted_away_stay_away) {
    Lobby l(withBots(6), 2);
    each(*l.all[0], 0);
    REQUIRE(l.until(2, [&] { return bots(*l.all[0]) == 0; }));
    REQUIRE(fights(l));
    match(l).finish();
    REQUIRE(l.until(3, [&] { return l.all[0]->state == S::Lobby && l.all[1]->state == S::Lobby; }));
    l.until(0.3f, [] { return false; });
    CHECK(bots(*l.all[0]) == 0); // also for the next match
    REQUIRE(fights(l));
    l.all[0]->disconnect(); // nobody goes on for them, and the vote has gone with them
    REQUIRE(l.until(3, [&] { return l.server.playerCount() == 1; }));
    CHECK(match(l).botLevel(l.all[1]->slot == 0 ? 1 : 0) == BotLevel::None);
}
TEST(net_bots_go_on_for_others_after_a_vote_for_them) {
    Lobby l(withBots(0), 2);
    each(*l.all[0], 1);
    REQUIRE(l.until(2, [&] { return bots(*l.all[0]) == 2; }));
    REQUIRE(fights(l));
    const u8 left = l.all[1]->slot;
    l.all[1]->disconnect();
    CHECK(l.until(3, [&] { return match(l).botLevel(left) != BotLevel::None; }));
}
TEST(net_bots_no_vote_where_it_is_off) {
    for (bool voting : {true, false}) {
        ServerConfig c = withBots(4);
        c.voting = voting;
        c.voteBots = !voting;
        Lobby l(c, 1);
        REQUIRE(l.until(2, [&] { return bots(*l.all[0]) == 3; }));
        each(*l.all[0], 0, BotLevel::Hard);
        l.until(0.4f, [] { return false; });
        CHECK(strong(*l.all[0], c.bots) && bots(*l.all[0]) == 3 && !l.first().voteBots && l.all[0]->state == S::Lobby);
    }
}

// ---------------------------------------------------------------- each team has its own

TEST(bots_per_team) {
    struct Case { std::array<int, 2> people, wanted; int fill, places; std::array<int, 2> bots; };
    for (const Case& c : {Case{{1, 0}, {-1, -1}, 4, 8, {1, 2}}, Case{{3, 0}, {-1, -1}, 4, 8, {0, 1}}, Case{{3, 3}, {-1, -1}, 4, 8, {0, 0}}, Case{{1, 0}, {-1, -1}, 8, 4, {1, 2}}, Case{{1, 1}, {-1, -1}, 0, 8, {0, 0}}, // they fill up
                          Case{{0, 0}, {3, 2}, 4, 8, {3, 2}}, Case{{1, 0}, {3, 2}, 4, 8, {3, 2}}, Case{{2, 1}, {3, 2}, 4, 8, {3, 2}}, Case{{3, 0}, {0, 4}, 4, 8, {0, 4}}, Case{{1, 1}, {0, 0}, 4, 8, {0, 0}}, // as wanted
                          Case{{1, 0}, {3, -1}, 4, 8, {3, 4}}, Case{{1, 0}, {-1, 3}, 4, 8, {2, 3}}, Case{{1, 0}, {0, -1}, 4, 8, {0, 1}}, Case{{3, 0}, {-1, 1}, 4, 8, {0, 1}}, Case{{0, 0}, {-1, 2}, 0, 8, {2, 2}}, // one is made equal
                          Case{{0, 0}, {5, 5}, 4, 8, {4, 4}}, Case{{0, 0}, {7, 1}, 4, 8, {7, 1}}, Case{{0, 0}, {7, 2}, 4, 8, {6, 2}}, Case{{6, 0}, {0, 7}, 4, 8, {0, 2}}, Case{{4, 4}, {3, 2}, 4, 8, {0, 0}}, Case{{7, 0}, {3, 3}, 4, 8, {0, 1}}, Case{{1, 0}, {3, 3}, 4, 4, {1, 2}}}) { // no room for all
        const auto n = botsPerTeam(c.people, c.wanted, c.fill, c.places);
        if (!(n == c.bots)) std::printf("    people %d %d, wanted %d %d: %d %d\n", c.people[0], c.people[1], c.wanted[0], c.wanted[1], n[0], n[1]);
        CHECK(n == c.bots);
    }
    int wrong = 0; // whatever is wanted, they fit
    for (int i = 0; i < 9 * 9 * 9 * 9 * 8; ++i) {
        const std::array<int, 2> people{i % 9, i / 9 % 9}, wanted{i / 81 % 9 - 1, i / 729 % 9 - 1};
        const int places = i / 6561 + 1, all = people[0] + people[1];
        if (all > places) continue;
        const auto n = botsPerTeam(people, wanted, 4, places);
        wrong += n[0] < 0 || n[1] < 0 || all + n[0] + n[1] > places || (wanted[0] >= 0 && n[0] > wanted[0]) || (wanted[1] >= 0 && n[1] > wanted[1]);
        wrong += wanted[0] >= 0 && wanted[1] >= 0 && all + wanted[0] + wanted[1] <= places && n != wanted;
    }
    CHECK(wrong == 0);
}
TEST(net_bots_each_team_votes_for_its_own) {
    ServerConfig c = withBots(4, "map");
    c.watchers = kMaxWatchers;
    Lobby l(c, 3);
    Session &a = *l.all[0], &b = *l.all[1], &w = *l.all[2];
    for (Session* s : l.all) s->vote("", u8(Mode::TeamDeathmatch));
    w.watch(true);
    REQUIRE(l.until(3, [&] { return w.watching() && a.roster.mode == Mode::TeamDeathmatch && sides(a, 1, 1); }));
    a.voteBots(BotGroup::Blue, 3, BotLevel::Normal);
    CHECK(l.until(2, [&] { return sides(a, 3, 3); }) && voted(a, BotGroup::Red) == kNoVote); // the others get as many
    a.voteBots(BotGroup::Red, 2, BotLevel::Hard);
    REQUIRE(l.until(2, [&] { return sides(a, 3, 2); }));
    auto strength = [&](int team, BotLevel level) { return std::all_of(a.roster.players.begin(), a.roster.players.end(), [&](const RosterEntry& p) { return p.bot == BotLevel::None || p.team != team || p.bot == level; }); };
    CHECK(strength(0, BotLevel::Normal) && strength(1, BotLevel::Hard));
    std::vector<std::string> names;
    for (const RosterEntry& p : a.roster.players) if (p.team == 0 && p.bot != BotLevel::None) names.push_back(p.name);
    b.voteBots(BotGroup::Red, 1, BotLevel::Easy); // a tie: fewer, and easier
    CHECK(l.until(2, [&] { return sides(a, 3, 1) && strength(1, BotLevel::Easy); }) && strength(0, BotLevel::Normal));
    w.voteBots(BotGroup::Red, 2, BotLevel::Hard); // those who watch have a vote too
    CHECK(l.until(2, [&] { return sides(a, 3, 2) && strength(1, BotLevel::Hard); }));
    CHECK((a.roster.watchers[0].botVotes[1] == BotChoice{2, BotLevel::Hard}) && a.roster.watchers[0].botVotes[0] == BotChoice{});
    for (const RosterEntry& p : a.roster.players) if (p.team == 0 && p.bot != BotLevel::None) CHECK(std::find(names.begin(), names.end(), p.name) != names.end()); // the blue ones are still the same
    a.setTeam(b.me()->team); // people choose, and the bots stay
    CHECK(l.until(2, [&] { return a.me()->team == b.me()->team; }) && sides(a, 3, 2));
    Session& d = l.add("Dora");
    REQUIRE(l.until(3, [&] { return d.state == S::Lobby && d.me() && a.roster.players.size() == 8; }));
    CHECK(sides(a, 3, 2));
    l.add("Emil"); // no room for all: the larger team gives one up
    REQUIRE(l.until(3, [&] { return bots(a) == 4 && a.roster.players.size() == 8; }));
    for (Session* s : l.all) s->vote("", u8(Mode::LastWizardStanding)); // without teams another vote counts
    REQUIRE(l.until(2, [&] { return a.roster.mode == Mode::LastWizardStanding; }));
    CHECK(l.until(2, [&] { return bots(a) == 0; }) && voted(a, BotGroup::All) == kNoVote); // four people are there already
    a.voteBots(BotGroup::All, 1, BotLevel::Easy);
    CHECK(l.until(2, [&] { return bots(a) == 1 && strong(a, BotLevel::Easy); }));
    for (Session* s : l.all) s->vote("", u8(Mode::Capture));
    CHECK(l.until(2, [&] { return a.roster.mode == Mode::Capture && bots(a) == 4 && strength(1, BotLevel::Hard); })); // and the one for the teams is still there
    for (Session* s : l.all) each(*s, kNoVote);
    CHECK(l.until(2, [&] { return voted(a, BotGroup::Blue) == kNoVote && voted(a, BotGroup::Red) == kNoVote && bots(a) == 0; }));
}
TEST(net_bots_three_against_two_while_all_watch) {
    ServerConfig c = withBots(4);
    c.watchers = kMaxWatchers;
    Lobby l(c, 2);
    Session &a = *l.all[0], &b = *l.all[1];
    a.watch(true), b.watch(true);
    REQUIRE(l.until(2, [&] { return a.watching() && b.watching(); }));
    a.voteBots(BotGroup::Blue, 3, BotLevel::Normal), a.voteBots(BotGroup::Red, 2, BotLevel::Hard);
    REQUIRE(l.until(2, [&] { return sides(a, 3, 2); }));
    a.setReady(true), b.setReady(true);
    REQUIRE(l.until(8, [&] { return l.server.match() && a.state == S::Match && b.state == S::Match; }));
    const Match& m = match(l);
    auto count = [&](int team, BotLevel level) { int n = 0; for (u8 i = 0; i < kMaxPlayers; ++i) n += m.world.actors[i].used && !m.world.actors[i].left && m.world.actors[i].team == team && m.botLevel(i) == level; return n; };
    CHECK(count(0, BotLevel::Normal) == 3 && count(1, BotLevel::Hard) == 2 && count(0, BotLevel::Hard) == 0);
    b.watch(false); // over one of the bots, so that it stays three against two
    REQUIRE(l.until(3, [&] { return !b.watching() && b.me(); }));
    const int side = b.me()->team;
    const BotLevel level = side ? BotLevel::Hard : BotLevel::Normal;
    CHECK(count(0, BotLevel::Normal) == 3 - !side && count(1, BotLevel::Hard) == 2 - side && count(side, BotLevel::None) == 1);
    b.watch(true); // a bot of that team goes on
    REQUIRE(l.until(3, [&] { return b.watching() && count(side, BotLevel::None) == 0; }));
    CHECK(count(side, level) == (side ? 2 : 3) && count(1 - side, level) == 0);
    match(l).finish();
    REQUIRE(l.until(4, [&] { return a.state == S::Lobby && b.state == S::Lobby; }));
    CHECK(sides(a, 3, 2)); // the votes stay
}
TEST(net_bots_per_team_from_the_settings) {
    for (bool voting : {true, false}) {
        ServerConfig c = withBots(4);
        c.voteBots = voting;
        c.sides = {{{3, BotLevel::None}, {2, BotLevel::Hard}}};
        c.bots = BotLevel::Easy;
        Lobby l(c, 1);
        Session& a = *l.all[0];
        REQUIRE(l.until(2, [&] { return sides(a, 3, 2); }));
        for (const RosterEntry& p : a.roster.players) CHECK(p.bot == BotLevel::None || p.bot == (p.team ? BotLevel::Hard : BotLevel::Easy));
        CHECK(a.me()->team == 1); // the smaller one
        a.voteBots(BotGroup::Blue, 1);
        CHECK(l.until(0.5f, [&] { return sides(a, 1, 2); }) == voting);
    }
}
TEST(net_bots_as_many_as_possible_leave_people_even) {
    ServerConfig c = withBots(4);
    c.sides = {{{5, BotLevel::Easy}, {5, BotLevel::Hard}}};
    Lobby l(c, 1);
    for (int n = 2; n <= 6; ++n) {
        l.all.push_back(&l.add("Q" + std::to_string(n)));
        REQUIRE(l.until(3, [&] { return l.all.back()->state == S::Lobby && int(l.first().players.size()) == 8 && bots(*l.all[0]) == 8 - n; }));
        int people[2] = {0, 0}, all[2] = {0, 0};
        for (const RosterEntry& p : l.first().players) ++all[p.team], people[p.team] += p.bot == BotLevel::None;
        CHECK(std::abs(people[0] - people[1]) <= 1 && all[0] == 4);
    }
}
TEST(net_bots_the_lobby_comes_to_rest_whatever_is_voted) { // the map decides the mode, the mode decides the bots, and how many wizards there are decides the map
    std::vector<std::string> maps = loadServerConfig(std::string(WZ_DATA_DIR) + "/server.json").rotation;
    std::vector<std::unique_ptr<Lobby>> lobbies; // one for each place in the rotation, all at the same time
    for (size_t i = 0; i < maps.size(); ++i) {
        lobbies.push_back(std::make_unique<Lobby>(votes(maps), 1));
        std::rotate(maps.begin(), maps.begin() + 1, maps.end());
    }
    auto wait = [&](int ticks, auto&& each) {
        for (auto& l : lobbies) l->start = Net::Clock::now() - std::chrono::microseconds(l->ticks * 1000000 / kTickRate); // the others have been waiting
        for (int i = 0; i < ticks; ++i)
            for (auto& l : lobbies) l->until(1.5f / kTickRate, [&] { each(*l); return false; });
    };
    int restless = 0;
    for (u8 blue : {kNoVote, u8(0), u8(3), u8(7)})
        for (u8 red : {kNoVote, u8(0), u8(3), u8(4)})
            for (u8 all : {kNoVote, u8(0), u8(7)}) {
                for (auto& l : lobbies) l->all[0]->voteBots(BotGroup::Blue, blue), l->all[0]->voteBots(BotGroup::Red, red), l->all[0]->voteBots(BotGroup::All, all);
                wait(8, [](Lobby&) {});
                std::vector<RosterMsg> was;
                for (auto& l : lobbies) was.push_back(l->first());
                std::vector<bool> moved(lobbies.size());
                size_t at = 0;
                wait(8, [&](Lobby& l) {
                    const RosterMsg &a = was[at % was.size()], &b = l.first();
                    if (a.mapId != b.mapId || a.mode != b.mode || a.players.size() != b.players.size()) moved[at % was.size()] = true;
                    ++at;
                });
                for (size_t i = 0; i < moved.size(); ++i)
                    if (moved[i] && ++restless <= 5) std::printf("    from place %zu in the rotation: blue %d, red %d, all %d\n", i, blue, red, all);
            }
    if (restless) std::printf("    %d times\n", restless);
    CHECK(restless == 0);
}
