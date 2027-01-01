// Sides of one's own choice against bots, and people who only watch.
#include "net.hpp"
#include "net/training.hpp"

static int onSide(const Session& s, int team, BotLevel level) {
    return int(std::count_if(s.roster.players.begin(), s.roster.players.end(), [&](const RosterEntry& p) { return p.team == team && p.bot == level; }));
}
static ServerConfig duel(int watchers = 2, int bots = 0) {
    ServerConfig c = votes({"sunken_courtyard"}, "tdm");
    c.maxPlayers = 2;
    c.watchers = watchers;
    c.botPlaces = bots;
    c.lobbyCountdown = 0;
    return c;
}
static bool playing(const Session& s) { return s.state == S::Match && s.view(1).phase == Phase::Playing; }

TEST(play_setups_always_fit) {
    for (bool watch : {false, true})
        for (int friends = -3; friends < 12; ++friends)
            for (int foes = -3; foes < 12; ++foes) {
                PlaySetup s;
                s.watch = watch, s.friends = friends, s.foes = foes;
                s.fit();
                CHECK(s.friends >= watch && s.foes >= 1 && !watch + s.friends + s.foes <= kMaxPlayers);
                const bool fine = friends >= watch && foes >= 1 && !watch + friends + foes <= kMaxPlayers;
                if (fine) CHECK(s.friends == friends && s.foes == foes);
            }
}
TEST(net_sides_are_as_they_were_chosen) {
    Session s;
    Training t(s, WZ_DATA_DIR);
    const auto begin = std::chrono::steady_clock::now();
    auto until = [&](float seconds, const std::function<bool()>& f) {
        for (const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds); std::chrono::steady_clock::now() < end;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            s.update(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
            t.update();
            if (f()) return true;
        }
        return false;
    };
    const std::string map = "pumpkin_hollow";
    using enum BotLevel;
    for (const PlaySetup& p : {PlaySetup{.bots = Easy, .map = map, .friends = 0, .foes = 4}, PlaySetup{.bots = Easy, .mode = kCap, .map = map, .friends = 3, .foes = 2, .friendLevel = Hard}, PlaySetup{.bots = Hard, .map = map, .friends = 2, .foes = 5, .friendLevel = Easy, .watch = true},
                               PlaySetup{.bots = Hard, .map = map, .duel = true, .friends = 5, .foes = 2, .friendLevel = Easy, .watch = true}, PlaySetup{.bots = Normal, .map = map, .duel = true, .friends = 5, .foes = 2}, PlaySetup{.wizards = 5, .mode = kLws, .map = map, .watch = true}}) {
        t.play(p, "Ada");
        REQUIRE(until(5, [&] { return s.state == S::Match && s.newestTick() > 0; }));
        REQUIRE(until(2, [&] { return s.roster.inMatch != 0; }));
        CHECK(s.watching() == p.watch && s.self.alive != p.watch && int(s.roster.watchers.size()) == p.watch);
        CHECK((s.player(s.slot) == nullptr) == p.watch && s.me() && s.me()->name == "Ada");
        if (p.mode == kLws) CHECK(s.roster.players.size() == 5 && onSide(s, 0, Normal) + onSide(s, 1, Normal) == 5);
        else {
            const int friends = p.duel ? p.watch : p.friends, foes = p.duel ? 1 : p.foes;
            CHECK(int(s.roster.players.size()) == !p.watch + friends + foes && onSide(s, 0, p.friendLevel) == friends && onSide(s, 1, p.bots) == foes);
        }
        CHECK(s.matchInfo.killsToWin == (p.duel ? kDuelKills : s.gd->tdm.killsToWin));
        if (p.watch) { // it goes on without anybody who plays
            REQUIRE(until(6, [&] { return s.view(1).phase == Phase::Playing; }));
            const u32 tick = s.newestTick();
            CHECK(until(2, [&] { return s.newestTick() > tick + 30; }) && s.state == S::Match && int(s.view(1).actors.size()) == int(s.roster.players.size()));
        }
        t.stop();
    }
}
TEST(net_who_finds_no_place_watches) {
    Lobby l(duel(1), 2);
    Session &a = *l.all[0], &b = *l.all[1], &c = l.add("Cem");
    REQUIRE(l.until(3, [&] { return c.state == S::Lobby && a.roster.watchers.size() == 1; }));
    CHECK(c.watching() && a.roster.watchers[0].name == "Cem" && a.roster.players.size() == 2 && a.roster.watchPlaces == 1);
    Session& d = l.add("Dora"); // no more room, not even there
    REQUIRE(l.until(3, [&] { return d.state == S::Offline; }));
    CHECK(d.error == "The server is full.");
    a.setReady(true), b.setReady(true); // nobody waits for Cem
    REQUIRE(l.until(8, [&] { return playing(a) && playing(b) && playing(c); }));
    const Match& m = *l.server.match();
    CHECK(m.mode == Mode::TeamDeathmatch && !c.self.alive && c.newestTick() > 0 && c.view(1).actors.size() == 2);
    InputCmd in;
    in.buttons = BtnMove;
    CHECK(c.step(in).empty());
    c.signal(Signal::Laugh), a.signal(Signal::Hello);
    std::vector<SignalMsg> got, none;
    l.until(1, [&] {
        for (const SignalMsg& s : c.takeSignals()) got.push_back(s);
        for (const SignalMsg& s : a.takeSignals())
            if (s.slot != a.slot) none.push_back(s);
        return false;
    });
    CHECK(got.size() == 1 && got[0].kind == Signal::Hello && none.empty());
    const_cast<Match&>(m).teamScore[0] = 1000;
    REQUIRE(l.until(3, [&] { return c.view(1).phase == Phase::MatchEnd && c.lines.size() == 2; }));
    a.setReady(true), b.setReady(true);
    const int before = c.matchCounter;
    CHECK(l.until(4, [&] { return c.matchCounter > before; }));
}
TEST(net_watching_and_playing_by_turns) {
    Lobby l(duel(), 2);
    Session &a = *l.all[0], &b = *l.all[1];
    b.watch(true);
    REQUIRE(l.until(2, [&] { return b.watching() && a.roster.players.size() == 1 && a.roster.watchers.size() == 1 && b.me(); }));
    b.setTeam(1); // means nothing there
    b.watch(false);
    REQUIRE(l.until(2, [&] { return !b.watching() && a.roster.players.size() == 2 && a.roster.watchers.empty(); }));
    a.setReady(true), b.setReady(true);
    REQUIRE(l.until(8, [&] { return playing(a) && playing(b); }));
    b.watch(true); // leaves a alone: that is the end of the match
    CHECK(l.until(3, [&] { return b.watching() && b.state == S::Match && b.view(1).phase == Phase::MatchEnd; }));
}
TEST(net_watching_in_the_middle_of_a_match_with_bots) {
    ServerConfig c = duel(2, 4);
    c.maxPlayers = 4;
    Lobby l(c, 2);
    Session &a = *l.all[0], &b = *l.all[1];
    a.setReady(true), b.setReady(true);
    REQUIRE(l.until(8, [&] { return playing(a) && playing(b); }));
    const Match* m = l.server.match();
    const u8 was = b.slot;
    b.watch(true);
    REQUIRE(l.until(2, [&] { return b.watching() && b.state == S::Match && b.newestTick() > 0; }));
    CHECK(m->world.actors[was].used && m->botLevel(was) != BotLevel::None && b.place.token);
    a.watch(true); // now only bots are left, and they go on
    REQUIRE(l.until(2, [&] { return a.watching() && a.newestTick() > 0; }));
    const u32 tick = a.newestTick();
    CHECK(l.until(2, [&] { return a.newestTick() > tick + 40; }) && l.server.match() == m && a.view(1).phase == Phase::Playing);
    a.watch(false); // over one of them
    REQUIRE(l.until(3, [&] { return !a.watching() && a.state == S::Match && a.self.alive; }));
    CHECK(l.server.match() == m && m->botLevel(a.slot) == BotLevel::None && l.server.playerCount() == 1);
    a.disconnect();
    REQUIRE(l.until(3, [&] { return b.roster.players.size() == 4 && onSide(b, 0, BotLevel::Normal) + onSide(b, 1, BotLevel::Normal) == 4; }));
    CHECK(l.server.match() == m);
    b.disconnect();
    CHECK(l.until(3, [&] { return !l.server.match(); })); // for nobody
}
TEST(net_whoever_watches_starts_the_bots) {
    ServerConfig c = duel(2, 4);
    c.maxPlayers = 4;
    Lobby l(c, 1);
    Session& a = *l.all[0];
    a.watch(true);
    REQUIRE(l.until(2, [&] { return a.watching() && a.roster.players.size() == 4; }));
    CHECK(!l.until(0.5f, [&] { return l.server.match() != nullptr; }));
    a.setReady(true);
    REQUIRE(l.until(8, [&] { return playing(a); }));
    const_cast<Match*>(l.server.match())->teamScore[1] = 1000;
    REQUIRE(l.until(3, [&] { return a.view(1).phase == Phase::MatchEnd; }));
    a.toLobby();
    CHECK(l.until(2, [&] { return a.state == S::Lobby && a.watching(); }));
}
TEST(net_who_watches_comes_back_after_a_lost_connection) {
    ServerConfig c = duel();
    c.reconnectSeconds = 30;
    Lobby l(c, 2);
    Session &a = *l.all[0], &b = *l.all[1], &w = l.add("Cem", "", 0);
    REQUIRE(l.until(3, [&] { return w.state == S::Lobby && w.watching(); }));
    a.setReady(true), b.setReady(true);
    REQUIRE(l.until(8, [&] { return playing(a) && playing(w); }));
    const Place place = w.place;
    w.lag->loss = 1;
    REQUIRE(l.until(12, [&] { return a.roster.watchers.size() == 1 && a.roster.watchers[0].lostFor > 0; }));
    Session& back = l.comeBack(place);
    REQUIRE(l.until(4, [&] { return playing(back); }));
    CHECK(back.watching() && l.until(2, [&] { return a.roster.watchers.size() == 1 && !a.roster.watchers[0].lostFor; }));
}
