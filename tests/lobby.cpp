// The lobby between two matches: countdown, joining a running match, mixing teams, rematch. And the awards.
#include "net.hpp"
#include "conductor.hpp"
#include <bit>
#include <random>
#include <set>

static ServerConfig counting(float seconds, const char* mode = "tdm") {
    ServerConfig c = votes({"sunken_courtyard", "pumpkin_hollow", "frostmere"}, mode);
    c.lobbyCountdown = seconds;
    return c;
}
static void wait(Net& n, float seconds) { n.run(seconds, [] { return false; }); }
static const RosterEntry& entry(Lobby& l, size_t i) { return *l.all[i]->player(l.all[i]->slot); }
static bool counts(Lobby& l, bool on) {
    return l.until(1, [&] { return (l.first().startsIn != kNoCountdown) == on; });
}

TEST(net_countdown_starts_with_more_than_half_and_leaves_the_others_in_the_lobby) {
    Lobby l(counting(1.5f), 4);
    l.all[0]->setReady(true);
    l.all[1]->setReady(true);
    wait(l, 0.4f);
    CHECK(l.first().startsIn == kNoCountdown); // exactly half
    l.all[2]->setReady(true);
    REQUIRE(counts(l, true));
    CHECK(l.all[3]->startsIn().has_value() && *l.all[3]->startsIn() > 0.8 && *l.all[3]->startsIn() < 1.5001); // now + 1.5 - now can be a hair more than 1.5
    REQUIRE(l.until(3, [&] { return l.all[0]->state == S::Match && l.all[1]->state == S::Match && l.all[2]->state == S::Match; }));
    REQUIRE(l.until(1, [&] { return l.all[3]->roster.inMatch; }));
    CHECK(l.all[3]->state == S::Lobby && !entry(l, 3).playing && entry(l, 0).playing && !l.all[3]->startsIn());
    CHECK(!l.server.match()->world.actors[l.all[3]->slot].used);
    // The score can be seen from the lobby
    REQUIRE(l.until(5, [&] { return l.server.match()->phase == Phase::Playing; }));
    l.server.match()->teamScore[1] = 7;
    REQUIRE(l.until(2, [&] { return l.all[3]->roster.teamScore[1] == 7 && l.all[3]->roster.timeLeft > 500; }));
    // The way in: to the smaller team, and only once
    int n[2] = {0, 0};
    for (size_t i = 0; i < 3; ++i) ++n[entry(l, i).team];
    l.all[3]->joinMatch();
    l.all[3]->joinMatch();
    REQUIRE(l.until(2, [&] { return l.all[3]->state == S::Match; }));
    CHECK(l.server.match()->world.actors[l.all[3]->slot].team == (n[1] < n[0] ? 1 : 0));
    CHECK(l.until(testData().tdm.respawnDelay + 1, [&] { return l.all[3]->self.alive; }));
    // Afterwards everyone is back together, and nobody is ready
    l.server.match()->finish();
    REQUIRE(l.until(3, [&] { return std::all_of(l.all.begin(), l.all.end(), [](Session* s) { return s->state == S::Lobby; }); }));
    for (const RosterEntry& p : l.first().players) CHECK(!p.ready && !p.playing);
}
TEST(net_countdown_stops_only_when_ready_players_change_their_mind) {
    Lobby l(counting(20), 3);
    l.all[0]->setReady(true);
    l.all[1]->setReady(true);
    REQUIRE(counts(l, true));
    wait(l, 1);
    l.join(8); // five newcomers who are not ready
    wait(l, 0.2f);
    REQUIRE(l.all[0]->startsIn().has_value());
    const double left = *l.all[0]->startsIn();
    CHECK(left < 19);
    l.all[7]->disconnect();
    l.all[2]->disconnect(); // was there from the start, but not ready
    wait(l, 0.3f);
    CHECK(l.first().startsIn != kNoCountdown);
    l.all[1]->setReady(false);
    REQUIRE(counts(l, false));
    l.all[1]->setReady(true); // 2 of 6 now: the newcomers count
    wait(l, 0.4f);
    CHECK(l.first().startsIn == kNoCountdown);
    l.all[3]->setReady(true);
    l.all[4]->setReady(true);
    REQUIRE(counts(l, true));
    CHECK(l.first().startsIn > 19000); // from the full time
    l.all[3]->disconnect();
    l.all[4]->disconnect();
    REQUIRE(l.until(2, [&] { return l.first().players.size() == 4; }));
    CHECK(counts(l, false)); // 2 of 4
}
TEST(net_countdown_survives_a_lost_connection_and_can_be_switched_off) {
    {
        Lobby l(counting(0), 3);
        l.all[0]->setReady(true);
        l.all[1]->setReady(true);
        wait(l, 1);
        CHECK(l.first().startsIn == kNoCountdown && !l.server.match()); // waits for everyone
        l.all[2]->setReady(true);
        CHECK(l.until(1, [&] { return l.server.match() != nullptr; })); // and then at once
    }
    Net n(counting(60));
    std::vector<Session*> s;
    for (int i = 0; i < 3; ++i) s.push_back(&n.add("P" + std::to_string(i), "", 0));
    REQUIRE(n.until(8, [&] { return s[0]->roster.players.size() == 3; }));
    s[0]->setReady(true);
    s[1]->setReady(true);
    REQUIRE(n.until(2, [&] { return s[0]->startsIn().has_value(); }));
    s[1]->lag->loss = 1; // a cable is pulled in the lobby: no place is kept there
    REQUIRE(n.until(12, [&] { return s[0]->roster.players.size() == 2; }));
    REQUIRE(n.until(1, [&] { return !s[0]->startsIn(); }));
    CHECK(!n.server.match());
}
TEST(net_countdown_waits_for_a_team_without_a_ready_wizard) {
    Lobby l(counting(0.5f), 3);
    for (Session* s : l.all) s->setTeam(0);
    REQUIRE(l.until(2, [&] { return std::all_of(l.first().players.begin(), l.first().players.end(), [](auto& p) { return p.team == 0; }); }));
    l.all[0]->setReady(true);
    l.all[1]->setReady(true);
    REQUIRE(l.until(2, [&] { return l.first().startsIn == 0; }));
    CHECK(l.first().waitFor == 1 && !l.server.match());
    wait(l, 0.5f);
    CHECK(!l.server.match());
    l.all[1]->setTeam(1); // stays ready
    CHECK(l.until(1, [&] { return l.all[1]->state == S::Match && l.all[0]->state == S::Match; }));
    CHECK(l.all[2]->state == S::Lobby);
}
TEST(net_everyone_ready_needs_no_countdown) {
    Lobby l(counting(60, "lws"), 2);
    l.all[0]->setReady(true);
    wait(l, 0.3f);
    CHECK(l.first().startsIn == kNoCountdown);
    l.all[1]->setReady(true);
    CHECK(l.until(1, [&] { return l.all[0]->state == S::Match; }));
}
TEST(net_waiting_players_neither_hold_a_match_nor_a_place) {
    Lobby l(counting(0.3f), 4);
    for (int i = 0; i < 3; ++i) l.all[size_t(i)]->setReady(true);
    REQUIRE(l.until(6, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing && l.all[3]->roster.inMatch; }));
    l.all[3]->disconnect();
    REQUIRE(l.until(1, [&] { return l.first().players.size() == 3; }));
    Session& late = l.add("Late");
    CHECK(l.until(2, [&] { return late.state == S::Match; })); // a new connection goes straight in, as before
}
TEST(net_the_match_ends_when_only_waiting_players_are_left) {
    Lobby l(counting(0.3f), 3);
    l.all[1]->setReady(true);
    l.all[2]->setReady(true);
    REQUIRE(l.until(3, [&] { return l.all[1]->state == S::Match && l.first().inMatch; }));
    l.all[1]->disconnect();
    l.all[2]->disconnect();
    REQUIRE(l.until(2, [&] { return !l.server.match() && !l.first().inMatch; }));
    CHECK(l.all[0]->state == S::Lobby && l.first().candidates.size() == 3); // the map that was left, too: alone everything can be practised
}

// ---------------------------------------------------------------- teams

static std::vector<int> teamsOf(const RosterMsg& r) {
    std::vector<int> t;
    for (const RosterEntry& p : r.players) t.push_back(p.team);
    return t;
}
TEST(net_shuffle_makes_even_teams_and_keeps_everyone_ready) {
    Lobby l(counting(0), 7);
    l.all[0]->setReady(true);
    l.all[2]->setReady(true);
    l.all[4]->setReady(true); // these three are together in one team
    REQUIRE(l.until(2, [&] { return l.first().shuffleIn == 0 && l.first().players[4].ready; }));
    auto before = teamsOf(l.first());
    l.all[1]->shuffleTeams();
    REQUIRE(l.until(2, [&] { return l.first().notice == "P1 mixed the teams"; }));
    auto after = teamsOf(l.first());
    int all = 0, ready = 0;
    for (const RosterEntry& p : l.first().players) all += p.team ? 1 : -1, ready += p.ready ? (p.team ? 1 : -1) : 0;
    CHECK(std::abs(all) == 1 && std::abs(ready) == 1);
    CHECK(l.first().players[0].ready && l.first().players[2].ready && l.first().players[4].ready);
    int same = 0;
    for (size_t i = 0; i < 7; ++i) same += before[i] == after[i];
    CHECK(same > 0 && same < 7);
    // Not again at once, whoever asks
    CHECK(l.first().shuffleIn >= 4 && l.first().shuffleIn <= 5);
    for (int i = 0; i < 6; ++i) l.all[size_t(i)]->shuffleTeams();
    wait(l, 1);
    CHECK(teamsOf(l.first()) == after);
    REQUIRE(l.until(6, [&] { return l.first().shuffleIn == 0; }));
    l.all[3]->shuffleTeams();
    CHECK(l.until(2, [&] { return l.first().notice == "P3 mixed the teams"; }));
}
TEST(net_shuffle_is_locked_when_it_makes_no_sense) {
    {
        Lobby l(counting(4), 3); // the whole countdown is within the last five seconds
        l.all[0]->setReady(true);
        l.all[1]->setReady(true);
        REQUIRE(counts(l, true));
        CHECK(l.first().shuffleIn > 0 && l.first().shuffleIn != kNoShuffle);
        auto before = teamsOf(l.first());
        l.all[2]->shuffleTeams();
        wait(l, 0.5f);
        CHECK(teamsOf(l.first()) == before && l.first().notice != "P2 mixed the teams");
    }
    Lobby lws(counting(0, "lws"), 3);
    CHECK(lws.first().shuffleIn == kNoShuffle);
    lws.all[0]->shuffleTeams();
    wait(lws, 0.3f);
    CHECK(lws.first().notice != "P0 mixed the teams" && lws.all[0]->state == S::Lobby);
    for (int i = 0; i < 400; ++i) lws.all[0]->shuffleTeams(); // a flood: only that player is thrown out
    REQUIRE(lws.until(4, [&] { return lws.all[0]->state == S::Offline; }));
    CHECK(lws.all[1]->state == S::Lobby);
}

// ---------------------------------------------------------------- rematch

static void playOnce(Lobby& l) {
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(4, [&] { return std::all_of(l.all.begin(), l.all.end(), [](Session* s) { return s->state == S::Match; }); }));
    l.server.match()->finish();
    REQUIRE(l.until(3, [&] { return !l.first().inMatch && l.all[0]->state == S::Lobby; }));
}
TEST(net_rematch_is_the_first_card_and_wins_only_with_the_most_votes) {
    Lobby l(counting(0, "map"), 3);
    CHECK(!l.first().candidates[0].rematch);
    for (Session* s : l.all) s->vote("pumpkin_hollow", kCap);
    REQUIRE(l.shows("pumpkin_hollow", Mode::Capture));
    playOnce(l);
    REQUIRE(l.first().candidates.size() == 3);
    CHECK(l.first().candidates[0].rematch && l.first().candidates[0].id == "pumpkin_hollow" && l.first().candidates[0].mode == Mode::Capture);
    CHECK(l.first().mapId != "pumpkin_hollow"); // nobody voted: the rotation
    l.all[0]->vote("pumpkin_hollow", kNoVote, true);
    REQUIRE(l.shows("pumpkin_hollow", Mode::Capture));
    CHECK(l.first().players[0].mapVote == 0);
    l.all[1]->vote("frostmere", kLws);
    CHECK(l.shows("frostmere", Mode::LastWizardStanding)); // a tie goes to something new
    l.all[2]->vote("pumpkin_hollow", kTdm, true); // with the mode of last time, whatever else was chosen
    CHECK(l.shows("pumpkin_hollow", Mode::Capture));
    playOnce(l);
    CHECK(l.first().candidates[0].rematch && l.first().candidates[0].id == "pumpkin_hollow"); // and once more
    for (const RosterEntry& p : l.first().players) CHECK(p.mapVote == kNoVote);
    l.all[0]->vote("pumpkin_hollow", kNoVote); // the map alone is not offered
    wait(l, 0.3f);
    CHECK(l.first().players[0].mapVote == kNoVote && l.first().mapId != "pumpkin_hollow");
}
TEST(net_rematch_works_with_a_single_map_and_is_forgotten_with_the_players) {
    ServerConfig c = votes({"pumpkin_hollow"});
    c.lobbyCountdown = 0;
    Lobby l(c, 2);
    l.all[0]->vote("", kTdm);
    REQUIRE(l.shows("pumpkin_hollow", Mode::TeamDeathmatch));
    playOnce(l);
    REQUIRE(l.first().candidates.size() == 2);
    CHECK(l.first().candidates[0].rematch && !l.first().candidates[1].rematch);
    l.all[1]->vote("pumpkin_hollow", kLws);
    CHECK(l.until(1, [&] { return l.first().players[1].mapVote == 1 && l.first().mode == Mode::LastWizardStanding; }));
    l.all[0]->disconnect();
    l.all[1]->disconnect();
    REQUIRE(l.until(2, [&] { return l.server.playerCount() == 0; }));
    l.all.clear();
    l.join(2);
    CHECK(l.first().candidates.size() == 1 && !l.first().candidates[0].rematch);
}
TEST(net_random_lobbies_never_get_stuck) { // everyone does whatever they like for a while
    ServerConfig c = counting(0.4f);
    c.limits.timeLimit = 2;
    Lobby l(c, 6);
    std::mt19937 rng(4);
    int matches = 0, waited = 0, joined = 0;
    bool before = false;
    l.run(20, [&] {
        const bool now = l.server.match() != nullptr;
        matches += now && !before;
        before = now;
        for (Session* s : l.all) {
            if (rng() % 40) continue;
            if (s->state == S::Offline) s->connect("127.0.0.1", l.server.port(), "Again", "", false);
            else if (s->state == S::Match && rng() % 12 == 0) s->disconnect();
            else if (s->state == S::Lobby)
                switch (rng() % 7) {
                case 0: s->shuffleTeams(); break;
                case 1: s->setTeam(int(rng() % 2)); break;
                case 2: if (rng() % 2) s->setReady(false); break;
                case 3: s->vote("pumpkin_hollow", u8(rng() % 2 ? kLws : kNoVote), rng() % 2); break;
                default:
                    if (s->roster.inMatch) s->joinMatch(), ++joined;
                    else if (s != l.all[5]) s->setReady(true); // that one is always late
                }
            waited += s->state == S::Lobby && s->roster.inMatch;
        }
        if (l.server.match() && l.server.match()->phase == Phase::MatchEnd && rng() % 20 == 0) l.server.match()->finish();
        return false;
    });
    std::printf("    %d matches, %d joined later\n", matches, joined);
    CHECK(matches >= 2 && joined > 0 && waited > 0);
    for (Session* s : l.all)
        if (s->state == S::Offline) s->connect("127.0.0.1", l.server.port(), "Again", "", false);
    if (l.server.match()) l.server.match()->finish();
    REQUIRE(l.until(5, [&] { return std::all_of(l.all.begin(), l.all.end(), [](Session* s) { return s->state == S::Lobby && !s->roster.inMatch && s->roster.players.size() == 6; }); }));
    for (Session* s : l.all) s->setReady(true);
    l.all[0]->setTeam(0);
    l.all[1]->setTeam(1);
    l.all[0]->setReady(true);
    l.all[1]->setReady(true);
    CHECK(l.until(4, [&] { return l.server.match() != nullptr; }));
}

// ---------------------------------------------------------------- awards

static MatchStats played(int players) {
    MatchStats s;
    for (int i = 0; i < players; ++i) s.join(u8(i), u8(i % 2));
    return s;
}
TEST(awards_need_to_be_earned) {
    MatchStats s = played(8);
    CHECK(awardsFor(s).empty());
    s.player(3)->longestLife = 59;
    s.player(2)->selfKills = 1;
    CHECK(awardsFor(s).empty());
    s.player(3)->longestLife = 61;
    auto a = awardsFor(s);
    REQUIRE(a.size() == 1);
    CHECK(a[0].slot == 3 && a[0].kind == AwardKind::HardToKill && a[0].value == 61);
    CHECK(awardText(a[0]) == "stayed alive for 61 seconds");
}
TEST(awards_are_at_most_one_per_player_and_four_in_all) {
    MatchStats s = played(8);
    for (u8 i = 0; i < 8; ++i) { // everyone did everything, the last one most of it
        PlayerRecord& p = *s.player(i);
        p.reflectedDamage = p.healedFriends = p.friendDamage = p.onPoint = p.longestLife = p.damage = 500.f + i;
        p.pushed = p.falls = p.selfKills = p.freezes = p.shields = 20 + i;
    }
    CHECK(awardsFor(s).size() == 1 && awardsFor(s)[0].slot == 7 && awardsFor(s)[0].kind == AwardKind::ReturnToSender); // the rarest
    s.player(0)->pushed = 100;
    s.player(1)->freezes = 100;
    s.player(2)->damage = 9999;
    s.player(3)->shields = 99;
    s.player(4)->longestLife = 999;
    auto a = awardsFor(s);
    CHECK(a.size() == kMaxAwards);
    std::set<int> who;
    for (const Award& w : a) who.insert(w.slot);
    CHECK(who.size() == a.size());
    s.leave(7); // gone: no award, and nobody inherits what they did
    for (const Award& w : awardsFor(s)) CHECK(w.slot != 7 && !awardText(w).empty() && *awardTitle(w.kind));
    s.join(7, 1);
    CHECK(s.player(7)->damage == 0);
}
TEST(net_awards_arrive_at_the_end_of_a_match) {
    Lobby l(counting(0.3f), 4);
    for (int i = 0; i < 3; ++i) l.all[size_t(i)]->setReady(true);
    REQUIRE(l.until(6, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing; }));
    l.server.match()->record.player(l.all[1]->slot)->pushed = 3;
    l.server.match()->timer = 0.01f;
    REQUIRE(l.until(2, [&] { return !l.all[0]->awards.empty(); }));
    CHECK(l.all[2]->awards.size() == 1 && l.all[2]->awards[0].slot == l.all[1]->slot && l.all[2]->awards[0].kind == AwardKind::Pushy && l.all[2]->awards[0].value == 3);
    CHECK(l.all[3]->awards.empty()); // was not there
    l.all[3]->joinMatch();
    CHECK(l.until(2, [&] { return l.all[3]->awards.size() == 1; })); // sees the last screen now
    l.server.match()->finish();
    REQUIRE(l.until(2, [&] { return l.all[0]->state == S::Lobby; }));
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(3, [&] { return l.all[0]->state == S::Match; }));
    CHECK(l.all[0]->awards.empty());
}
TEST(damaged_lobby_messages_are_refused) {
    std::mt19937 rng(11);
    AwardsMsg a;
    a.awards = {{1, AwardKind::Pushy, 2}, {2, AwardKind::IceAge, 9}};
    MatchLine line;
    line.slot = 3, line.damage = 210, line.bestDamage = 90, line.best = 0x8000;
    line.bestElements.add(Element::Fire);
    a.lines = {line, line};
    auto good = encode(a);
    REQUIRE(decode<AwardsMsg>(good.data(), good.size()));
    for (size_t cut = 0; cut < good.size(); ++cut) CHECK(!decode<AwardsMsg>(good.data(), cut));
    a.awards[0].slot = kMaxPlayers;
    good = encode(a);
    CHECK(!decode<AwardsMsg>(good.data(), good.size()));
    a.awards[0] = {0, AwardKind::Count, 0};
    good = encode(a);
    CHECK(!decode<AwardsMsg>(good.data(), good.size()));
    for (int i = 0; i < 20000; ++i) {
        std::vector<u8> d(rng() % 60 + 1);
        for (u8& b : d) b = u8(rng());
        d[0] = u8(Msg::Awards); decode<AwardsMsg>(d.data(), d.size());
        d[0] = u8(Msg::Signal);
        if (auto m = decode<SignalMsg>(d.data(), d.size())) CHECK(m->kind < Signal::Count && m->slot < kMaxPlayers);
        d[0] = u8(Msg::Shuffle); CHECK(bool(decode<ShuffleMsg>(d.data(), d.size())) == (d.size() == 1));
        d[0] = u8(Msg::SetReady);
        if (auto m = decode<SetReadyMsg>(d.data(), d.size())) CHECK(m->ready <= kToLobby);
        d[0] = u8(Msg::Vote); decode<VoteMsg>(d.data(), d.size());
    }
}

// ---------------------------------------------------------------- the music follows the real messages

TEST(net_music_ends_as_the_match_did_for_each_team) {
    Lobby l(votes({"sunken_courtyard"}, "tdm"), 2);
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(8, [&] { return l.all[0]->state == S::Match && l.all[1]->state == S::Match && l.server.match()->phase == Phase::Playing; }));
    Conductor c[2];
    auto now = [&](size_t i) { return c[i].match(l.all[i]->view(1), Conductor::stage(*l.all[i])); };
    REQUIRE(l.until(2, [&] { return now(0) == Conductor::Choice{Tune::Match, 0} && l.all[0]->view(1).phase == Phase::Playing; }));
    const int goal = l.server.match()->killsToWin;
    CHECK(goal > 0 && Conductor::stage(*l.all[0]).goal == goal);
    l.server.match()->teamScore[1] = goal - 1;
    CHECK(l.until(2, [&] { return now(0).level == 2 && now(1).level == 2; }));
    l.server.match()->teamScore[1] = goal;
    REQUIRE(l.until(2, [&] { return now(0).mood != Tune::Match && now(1).mood != Tune::Match; }));
    for (size_t i = 0; i < 2; ++i) CHECK(now(i).mood == (entry(l, i).team == 1 ? Tune::Won : Tune::Lost));
}

// ---------------------------------------------------------------- magicks to take along

static const Actor& body(Lobby& l, size_t i) { return l.server.match()->world.actors[l.all[i]->slot]; }
constexpr MagickSet kSwapRain = magickBit(Magick::Swap) | magickBit(Magick::Rain);

TEST(net_magicks_are_chosen_before_a_fight_and_stay_until_it_ends) {
    Lobby l(counting(0), 2);
    l.all[0]->setMagicks(kSwapRain);
    l.all[1]->setMagicks(kAllMagicks); // more than there are slots
    wait(l, 0.2f);
    l.all[0]->setReady(true), l.all[1]->setReady(true);
    REQUIRE(l.until(6, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing && l.all[0]->self.alive && l.all[1]->self.alive; }));
    CHECK(body(l, 0).core.magicks == kSwapRain && l.all[0]->self.magicks == kSwapRain);
    CHECK(std::popcount(body(l, 1).core.magicks) == testData().magickSlots && l.all[1]->self.magicks == body(l, 1).core.magicks);
    // Too late for this one
    l.all[0]->setMagicks(magickBit(Magick::Vortex));
    wait(l, 0.3f);
    CHECK(body(l, 0).core.magicks == kSwapRain);
    // One that was left at home does nothing, and the player hears why
    InputCmd in;
    in.aim = l.all[0]->self.pos + vec2(2, 0);
    for (int i = 0; i < 3; ++i) in.presses[in.pressCount++] = testData().magickElements[size_t(Magick::FrostNova)].e[size_t(i)];
    l.all[0]->step(in);
    in = {};
    in.aim = l.all[0]->self.pos + vec2(2, 0);
    in.buttons = BtnMagick;
    auto casts = l.all[0]->step(in);
    REQUIRE(casts.size() == 1);
    CHECK(casts[0].kind == CastKind::Fail && casts[0].fail == CastFail::NotTaken);
    wait(l, 0.3f);
    CHECK(body(l, 0).core.magickCd[size_t(Magick::FrostNova)] == 0 && l.all[0]->takeRejectedCasts().empty());
    // The next one has them
    l.server.match()->finish();
    REQUIRE(l.until(3, [&] { return l.all[0]->state == S::Lobby && l.all[1]->state == S::Lobby; }));
    l.all[0]->setReady(true), l.all[1]->setReady(true);
    REQUIRE(l.until(6, [&] { return l.server.match() && l.all[0]->state == S::Match && l.all[0]->self.alive; }));
    CHECK(body(l, 0).core.magicks == magickBit(Magick::Vortex));
}
TEST(net_looks_are_seen_by_the_others_at_once) {
    Lobby l(counting(0), 2);
    const u16 tall = packLook({1, 5, 2, 3}), broad = packLook({2, 0, 0, 1});
    auto seen = [&](size_t who, size_t of) { const RosterEntry* p = l.all[who]->player(l.all[of]->slot); return p ? int(p->look) : -1; };
    CHECK(seen(0, 1) == 0); // did not choose
    l.all[1]->setLook(tall);
    REQUIRE(l.until(2, [&] { return seen(0, 1) == tall && seen(1, 1) == tall; }));
    CHECK(seen(1, 0) == 0);
    Session& late = l.add("Late");
    l.all.push_back(&late);
    late.setLook(broad); // before the server knows them at all
    REQUIRE(l.until(3, [&] { return late.state == S::Lobby && seen(0, 2) == broad; }));
    l.all[1]->setLook(0);
    CHECK(l.until(2, [&] { return seen(2, 1) == 0; }));
    // In a match as well, and it changes nothing about the magicks
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(6, [&] { return l.server.match() && l.all[0]->state == S::Match && l.all[0]->self.alive; }));
    l.all[0]->setLook(tall);
    REQUIRE(l.until(2, [&] { return seen(1, 0) == tall; }));
    CHECK(body(l, 0).core.magicks == kDefaultMagicks);
}
TEST(net_magicks_come_along_when_joining_later) {
    Lobby l(counting(0), 2);
    l.all[0]->setReady(true), l.all[1]->setReady(true);
    REQUIRE(l.until(6, [&] { return l.server.match() && l.all[0]->state == S::Match; }));
    CHECK(body(l, 0).magicks == kDefaultMagicks); // did not choose
    Session& late = l.add("Late");
    late.setMagicks(kSwapRain); // before the server knows them at all
    REQUIRE(l.until(4, [&] { return late.state == S::Match || late.state == S::Lobby; }));
    if (late.state == S::Lobby) late.joinMatch();
    REQUIRE(l.until(testData().tdm.respawnDelay + 4, [&] { return late.state == S::Match && late.self.alive; }));
    CHECK(late.self.magicks == kSwapRain);
}
TEST(net_magicks_swap_is_predicted_like_on_the_server) {
    Lobby l(counting(0), 1);
    Session& s = *l.all[0];
    s.setMagicks(kSwapRain);
    wait(l, 0.1f);
    s.setReady(true); // alone: the sandbox
    REQUIRE(l.until(6, [&] { return l.server.match() && s.state == S::Match && s.self.alive; }));
    World& w = l.server.match()->world;
    const u8 dummy = u8(std::find_if(w.actors.begin(), w.actors.end(), [](const Actor& a) { return a.dummy && a.core.alive; }) - w.actors.begin());
    REQUIRE(dummy < kMaxActors);
    vec2 side{0};
    for (int i = 0; i < 16 && side == vec2(0); ++i) // free ground beside the wizard
        if (vec2 d = dirFromAngle(float(i) * kPi / 8) * 5.f; !l.server.match()->arena.blocked(s.self.pos + d, 1.f)) side = d;
    w.actors[dummy].core.pos = s.self.pos + side;
    wait(l, 0.3f);
    const vec2 mine = s.self.pos, theirs = w.actors[dummy].core.pos;
    InputCmd in;
    in.aim = theirs;
    for (int i = 0; i < 3; ++i) in.presses[in.pressCount++] = testData().magickElements[size_t(Magick::Swap)].e[size_t(i)];
    s.step(in);
    in = {};
    in.aim = theirs;
    in.buttons = BtnMagick;
    const auto casts = s.step(in);
    REQUIRE(casts.size() == 1 && casts[0].kind == CastKind::Magick);
    CHECK(glm::length(s.self.pos - theirs) < 0.1f); // at once
    float worst = 0;
    int rejected = 0;
    l.run(0.6f, [&] {
        InputCmd still;
        still.aim = theirs + vec2(1, 0);
        s.step(still);
        worst = std::max(worst, s.stats().correction);
        rejected += int(s.takeRejectedCasts().size());
        return false;
    });
    CHECK(rejected == 0 && worst < 0.05f);
    CHECK(glm::length(w.actors[l.all[0]->slot].core.pos - theirs) < 0.1f && glm::length(w.actors[dummy].core.pos - mine) < 0.1f);
    // In the sandbox another choice counts at once
    s.setMagicks(magickBit(Magick::Nullify));
    CHECK(l.until(1, [&] { return s.self.magicks == magickBit(Magick::Nullify); }));
}

// ---------------------------------------------------------------- pings and emotes

struct Heard { // what every client has received
    Lobby& l;
    std::vector<std::vector<SignalMsg>> got;
    explicit Heard(Lobby& lobby) : l(lobby), got(lobby.all.size()) {}
    void listen(float seconds) {
        for (auto& g : got) g.clear();
        l.run(seconds, [&] {
            for (size_t i = 0; i < got.size(); ++i)
                for (const SignalMsg& s : l.all[i]->takeSignals()) got[i].push_back(s);
            return false;
        });
    }
};
static void startMatch(Lobby& l) {
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(6, [&] { return std::all_of(l.all.begin(), l.all.end(), [](Session* s) { return s->state == S::Match; }); }));
}
TEST(net_signals_pings_reach_the_team_and_emotes_everyone) {
    Lobby l(counting(0.3f), 4);
    startMatch(l);
    Heard h(l);
    l.all[0]->signal(Signal::Danger, {3, -2});
    h.listen(0.4f);
    for (size_t i = 0; i < 4; ++i) {
        const bool friends = entry(l, i).team == entry(l, 0).team;
        REQUIRE(h.got[i].size() == (friends ? 1u : 0u));
        if (friends) CHECK(h.got[i][0].slot == l.all[0]->slot && h.got[i][0].kind == Signal::Danger && glm::distance(h.got[i][0].pos, vec2(3, -2)) < 0.02f);
    }
    l.all[1]->signal(Signal::Sorry);
    l.all[2]->signal(Signal::Look, {120, -127}); // far outside
    h.listen(0.4f);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(std::count_if(h.got[i].begin(), h.got[i].end(), [&](const SignalMsg& s) { return s.kind == Signal::Sorry && s.slot == l.all[1]->slot; }) == 1);
        for (const SignalMsg& s : h.got[i])
            if (s.kind == Signal::Look) CHECK(std::abs(s.pos.x) <= l.server.match()->arena.half.x && std::abs(s.pos.y) <= l.server.match()->arena.half.y);
    }
}
TEST(net_signals_a_flood_is_ignored_and_nobody_is_thrown_out) {
    Lobby l(counting(0.3f), 2);
    startMatch(l);
    Heard h(l);
    for (int i = 0; i < 12; ++i) l.all[0]->signal(Signal::Laugh); // many more would be too many packets of any kind
    h.listen(1);
    CHECK(h.got[1].size() >= size_t(kSignalBurst) && h.got[1].size() <= size_t(kSignalBurst) + 1);
    CHECK(l.all[0]->state == S::Match);
    h.listen(2.2f);
    l.all[0]->signal(Signal::Hello);
    h.listen(0.3f);
    CHECK(h.got[1].size() == 1); // after a moment it works again
}
TEST(net_signals_pings_are_not_for_those_who_fight_alone) {
    Lobby l(counting(0.3f, "lws"), 2);
    startMatch(l);
    Heard h(l);
    l.all[0]->signal(Signal::Attack, {0, 0});
    l.all[0]->signal(Signal::WellPlayed);
    h.listen(0.4f);
    CHECK(h.got[0].size() == 1 && h.got[1].size() == 1 && h.got[1][0].kind == Signal::WellPlayed);
}
TEST(net_the_summary_has_a_line_for_everyone_who_played) {
    Lobby l(counting(0.3f), 3);
    startMatch(l);
    REQUIRE(l.until(6, [&] { return l.server.match()->phase == Phase::Playing; }));
    PlayerRecord& p = *l.server.match()->record.player(l.all[1]->slot);
    Cause c;
    c.id = 1;
    c.way = Way::Forward;
    c.spell.add(Element::Arcane), c.spell.add(Element::Fire);
    p.damageBy[SpellKey(c)] = 77;
    p.damage = 80;
    l.server.match()->timer = 0.01f;
    REQUIRE(l.until(2, [&] { return !l.all[0]->lines.empty(); }));
    REQUIRE(l.all[0]->lines.size() == 3);
    for (const MatchLine& m : l.all[0]->lines)
        if (m.slot == l.all[1]->slot) CHECK(m.damage == 80 && m.bestDamage == 77 && spellTitle(unpackCause(m.best, m.bestElements)) == "Beam");
        else CHECK(m.damage == 0 && m.best == 0);
}
TEST(net_the_times_of_effects_are_only_for_oneself) {
    Lobby l(counting(0.3f), 2);
    startMatch(l);
    REQUIRE(l.until(6, [&] { return l.server.match()->phase == Phase::Playing; }));
    Actor& a = l.server.match()->world.actors[l.all[0]->slot];
    a.protect = 0;
    a.wet = 5;
    wait(l, 0.3f);
    CHECK(std::abs(l.all[0]->times().wet - a.wet) < 0.15f && l.all[1]->times().wet == 0);
}

// ---------------------------------------------------------------- The Long Night needs graves

static const Token kKey{{11, 13}};
TEST(net_night_never_starts_on_a_map_without_graves) {
    for (bool voteFirst : {true, false}) {
        ServerConfig c = votes({"sunken_courtyard", "pumpkin_hollow", "ruined_chapel"});
        c.lobbyCountdown = 0;
        c.hostKey = kKey;
        Net n(c);
        Session& host = *n.clients.emplace_back(std::make_unique<Session>());
        host.connect("127.0.0.1", n.server.port(), "Host", "", false, false, kKey);
        REQUIRE(n.until(3, [&] { return host.state == S::Lobby; }));
        Session& guest = n.add("Guest");
        REQUIRE(n.until(3, [&] { return guest.state == S::Lobby && host.roster.players.size() == 2; }));
        auto play = [&](float seconds) {
            host.setReady(true), guest.setReady(true);
            return n.until(seconds, [&] { return n.server.match() && n.server.match()->phase == Phase::Playing; });
        };
        host.vote("pumpkin_hollow", kTdm), guest.vote("pumpkin_hollow", kTdm);
        REQUIRE(n.until(2, [&] { return host.roster.mapId == "pumpkin_hollow"; }));
        REQUIRE(play(8));
        n.server.match()->finish();
        REQUIRE(n.until(4, [&] { return host.state == S::Lobby && !host.roster.inMatch && host.roster.candidates[0].rematch; }));
        const SetupMsg night{0, BotLevel::Easy, u8(Mode::LongNight), ""};
        if (voteFirst) guest.vote("pumpkin_hollow", kNoVote, true), wait(n, 0.2f);
        host.setup(night);
        wait(n, 0.2f);
        if (!voteFirst) guest.vote("pumpkin_hollow", kNoVote, true);
        wait(n, 0.3f);
        CHECK(host.roster.mapId == "ruined_chapel" && host.roster.mode == Mode::LongNight);
        REQUIRE(play(8));
        CHECK(n.server.match()->arena.id == "ruined_chapel" && !n.server.match()->arena.graves.empty());
    }
}
TEST(net_night_cannot_be_voted_for_without_a_map_for_it) {
    Lobby l(counting(0, "map"), 2);
    CHECK(!l.first().nights);
    for (Session* s : l.all) s->vote("", u8(Mode::LongNight)); // the game does not offer it, but anybody can send it
    wait(l, 0.3f);
    CHECK(l.first().mode != Mode::LongNight && l.first().players[0].modeVote == kNoVote);
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(8, [&] { return l.server.match() && l.server.match()->phase == Phase::Playing; }));
    CHECK(!isNight(l.server.match()->mode));
}
