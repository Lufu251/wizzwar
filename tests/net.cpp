#include "net.hpp"
#include "net/rejoin.hpp"
#include <fstream>
#include <random>

TEST(net_join_lobby_and_sandbox) {
    Net n(config());
    Session& a = n.add("Ada");
    REQUIRE(n.until(3, [&] { return a.state == S::Lobby && a.roster.players.size() == 1; }));
    CHECK(a.roster.players[0].name == "Ada");
    a.setReady(true);
    REQUIRE(n.until(3, [&] { return a.state == S::Match && a.self.alive; }));
    CHECK(a.matchInfo.mode == Mode::Sandbox);
    // A second player ends the sandbox and brings everyone to the lobby
    Session& b = n.add("Ada");
    REQUIRE(n.until(3, [&] { return a.state == S::Lobby && b.state == S::Lobby && a.roster.players.size() == 2; }));
    CHECK(a.roster.players[1].name == "Ada (2)");
    CHECK(a.roster.players[0].team != a.roster.players[1].team);
    b.disconnect();
    REQUIRE(n.until(3, [&] { return a.roster.players.size() == 1; }));
}
TEST(net_long_names_stay_different_and_fit) {
    Net n(config());
    const std::string plain = "Ada von Hohenfel", umlaut = std::string(11, 'a') + "\u00e4bcd"; // the limit falls into the umlaut
    REQUIRE(plain.size() == kMaxName && umlaut.size() == kMaxName);
    Session& first = n.add(plain);
    size_t count = 1;
    for (const std::string& name : {plain, plain, umlaut, umlaut}) {
        REQUIRE(n.until(3, [&] { return first.roster.players.size() == count; }));
        n.add(name);
        ++count;
    }
    REQUIRE(n.until(3, [&] { return first.roster.players.size() == count; }));
    std::vector<std::string> names;
    for (const RosterEntry& p : first.roster.players) {
        CHECK(cleanName(p.name) == p.name); // as the night records read it again
        names.push_back(p.name);
    }
    CHECK(names == (std::vector<std::string>{plain, "Ada von Hohe (2)", "Ada von Hohe (3)", umlaut, std::string(11, 'a') + " (2)"}));
}
TEST(net_password_full_server_and_version) {
    ServerConfig c = config();
    c.password = "hunter2";
    c.maxPlayers = 1;
    Net n(c);
    Session &wrong = n.add("X", "nope"), &none = n.add("Y");
    REQUIRE(n.until(4, [&] { return !wrong.error.empty() && wrong.state == S::Offline && none.state == S::Offline; }));
    CHECK(wrong.error == "Wrong password.");
    CHECK(none.error.find("password") != std::string::npos);
    Session& ok = n.add("Z", "hunter2");
    REQUIRE(n.until(3, [&] { return ok.state == S::Lobby; }));
    Session& late = n.add("W", "hunter2");
    REQUIRE(n.until(3, [&] { return late.state == S::Offline; }));
    CHECK(late.error == "The server is full.");
    HelloMsg h;
    h.version = 999;
    auto d = encode(h);
    CHECK(helloVersion(d.data(), d.size()) == 999u);
}
TEST(net_server_gone_is_reported) {
    Session s;
    s.connect("127.0.0.1", 9, "A", "", false);
    double t = 0;
    for (int i = 0; i < 1000 && s.state != S::Offline; ++i) {
        s.update(t += 0.02);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(s.state == S::Offline && !s.error.empty());
}

// Drives a wizard around with casts and checks how far the prediction is off.
static void playTest(int lagMs, float loss, float maxAverageError, const char* map = "sunken_courtyard", vec2 around = {-20, 8}, bool ring = false) {
    ServerConfig cfg = config("tdm");
    cfg.rotation = {map};
    Net n(cfg);
    Session &a = n.add("A", "", lagMs, loss), &b = n.add("B", "", lagMs, loss);
    REQUIRE(n.until(8, [&] { return a.state == S::Lobby && b.state == S::Lobby; })); // as long as a client tries
    a.setReady(true);
    b.setReady(true);
    REQUIRE(n.until(8, [&] { return a.state == S::Match && b.state == S::Match && a.view(1).phase == Phase::Playing; }));
    double sum = 0;
    float worst = 0;
    int samples = 0, casts = 0, t = 0, jumps = 0;
    vec2 last = a.self.pos;
    n.run(8, [&] {
        InputCmd in;
        in.aim = around + vec2(6 * std::cos(t * 0.02f), 6 * std::sin(t * 0.03f));
        in.buttons = BtnMove;
        if (ring) { // locks itself up in stone and keeps running against it
            if (t % 90 == 10) in.presses[in.pressCount++] = Element::Shield, in.presses[in.pressCount++] = Element::Earth;
            if (t % 90 == 20) in.buttons |= BtnSelf;
        } else {
            if (t % 90 == 10) in.presses[in.pressCount++] = Element::Earth;
            if (t % 90 > 20 && t % 90 < 60) in.buttons |= BtnCast;
        }
        ++t;
        casts += int(a.step(in).size());
        InputCmd idle;
        b.step(idle);
        float e = a.stats().correction;
        sum += e;
        worst = std::max(worst, e);
        ++samples;
        if (glm::length(a.self.pos - last) > 0.5f) ++jumps;
        last = a.self.pos;
        return false;
    });
    std::printf("    %d ms / %.0f%% loss: average correction %.4f, worst %.3f, jumps %d, ping %d, pending %d\n", lagMs, loss * 100, sum / samples, worst, jumps, a.stats().ping,
                a.stats().pending);
    CHECK(sum / samples < maxAverageError);
    CHECK(jumps == 0);
    CHECK(casts >= 4);
    CHECK(n.server.match() && glm::length(n.server.match()->world.actors[a.slot].core.pos - a.self.pos) < 2.5f);
    // B sees A move
    for (const ActorState& s : b.view(1).actors)
        if (s.id == a.slot) CHECK(glm::length(s.pos - a.self.pos) < 5);
    // The server ran everything the client sent
    CHECK(a.stats().pending < 12 + lagMs / 8);
}
TEST(net_prediction_on_ice) { playTest(100, 0.02f, 0.01f, "frostmere", {-14, 2}); }
TEST(net_prediction_at_the_edge_of_a_chasm) { playTest(100, 0.02f, 0.01f, "shattered_span", {-12, 9}); }
TEST(net_prediction_inside_a_ring_of_walls) { playTest(100, 0.02f, 0.03f, "sunken_courtyard", {-20, 8}, true); }
TEST(net_prediction_on_a_perfect_line) { playTest(-1, 0, 0.005f); }
TEST(net_prediction_at_100ms_and_2_percent_loss) { playTest(100, 0.02f, 0.03f); }
TEST(net_prediction_at_200ms_and_10_percent_loss) { playTest(200, 0.10f, 0.15f); }

TEST(net_speed_hack_gains_nothing) {
    Net n(config("tdm"));
    Session &a = n.add("A"), &b = n.add("B");
    REQUIRE(n.until(3, [&] { return a.state == S::Lobby && b.state == S::Lobby; }));
    a.setReady(true);
    b.setReady(true);
    REQUIRE(n.until(8, [&] { return a.state == S::Match && a.view(1).phase == Phase::Playing; }));
    vec2 start = n.server.match()->world.actors[a.slot].core.pos;
    vec2 aim = {start.x > 0 ? 25 : -25, 13};
    float path = 0;
    vec2 last = start;
    n.run(1, [&] {
        InputCmd in;
        in.aim = aim;
        in.buttons = BtnMove;
        for (int i = 0; i < 4; ++i) a.step(in); // four times real time
        vec2 p = n.server.match()->world.actors[a.slot].core.pos;
        path += glm::length(p - last);
        last = p;
        return false;
    });
    CHECK(path < testData().wizard.moveSpeed * 1.25f);
}
TEST(net_a_client_that_sends_nonsense_is_thrown_out_and_the_others_stay) {
    std::mt19937 rng(7);
    Net n(config());
    Session& ok = n.add("Good");
    ENetHost* host = enet_host_create(nullptr, 1, kChannels, 0, 0);
    ENetAddress addr{};
    enet_address_set_host_ip(&addr, "127.0.0.1");
    addr.port = n.server.port();
    ENetPeer* peer = enet_host_connect(host, &addr, kChannels, 0);
    bool kicked = false, connected = false;
    n.run(4, [&] {
        ENetEvent ev;
        while (enet_host_service(host, &ev, 0) > 0) {
            if (ev.type == ENET_EVENT_TYPE_CONNECT) connected = true;
            if (ev.type == ENET_EVENT_TYPE_DISCONNECT) kicked = true;
            if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
        }
        if (connected && !kicked) {
            u8 junk[64];
            for (u8& b : junk) b = u8(rng());
            enet_peer_send(peer, u8(rng() % kChannels), enet_packet_create(junk, sizeof junk, 0));
        }
        return kicked;
    });
    CHECK(kicked);
    CHECK(ok.state == S::Lobby);
    enet_host_destroy(host);
}
TEST(names_are_cleaned) {
    CHECK(cleanName("  Bob\n\t ") == "Bob");
    CHECK(cleanName("\x01\x02") == "Wizard");
    CHECK(cleanName(std::string(100, 'x')).size() == kMaxName);
    CHECK(cleanName("Zo\xC3\xAB") == "Zo\xC3\xAB");
    CHECK(cleanName("a\xC3") == "a");
}
TEST(net_rotation_fits_the_number_of_players_and_clients_know_the_maps) {
    ServerConfig c = config();
    c.rotation = {"sunken_ruins", "sunken_courtyard", "forgotten_citadel"};
    c.maxPlayers = 8;
    Net n(c);
    std::vector<Session*> all;
    auto join = [&](size_t count, const std::string& expected) {
        while (all.size() < count) all.push_back(&n.add("P" + std::to_string(all.size())));
        REQUIRE(n.until(4, [&] { return all[0]->roster.players.size() == count && all[0]->roster.mapId == expected; }));
    };
    join(2, "sunken_courtyard");
    join(5, "sunken_ruins");
    join(7, "forgotten_citadel");
    CHECK(all[0]->roster.mapSize == MapSize::Large && all[0]->roster.mapMin == 6 && all[0]->roster.mapMax == 8);
    REQUIRE(all[0]->serverMaps.size() == 3);
    for (const auto& m : all[0]->serverMaps) CHECK(m.checksum == mapChecksum(readTextFile(std::string(WZ_DATA_DIR) + "/maps/" + m.id + ".json")));
    for (Session* s : all) s->setReady(true);
    REQUIRE(n.until(6, [&] { return std::all_of(all.begin(), all.end(), [](Session* s) { return s->state == S::Match && s->self.alive; }); }));
    CHECK(all[6]->matchInfo.mapId == "forgotten_citadel");
}

// ---------------------------------------------------------------- voting

TEST(net_votes_decide_map_and_mode) {
    Lobby l(votes({"sunken_courtyard", "pumpkin_hollow", "frostmere", "sunken_ruins"}), 4);
    CHECK((l.offered() == std::vector<std::string>{"sunken_courtyard", "pumpkin_hollow", "frostmere", "sunken_ruins"}));
    CHECK(l.shows("sunken_courtyard", Mode::TeamDeathmatch)); // nobody voted: the rotation and the mode of the map
    l.all[0]->vote("frostmere", kNoVote);
    CHECK(l.shows("frostmere", Mode::LastWizardStanding));
    l.all[1]->vote("pumpkin_hollow", kCap);
    CHECK(l.shows("pumpkin_hollow", Mode::Capture)); // a tie goes to the one that is listed first
    l.all[2]->vote("frostmere", kLws);
    l.all[3]->vote("frostmere", kLws);
    CHECK(l.shows("frostmere", Mode::LastWizardStanding));
    CHECK(l.first().players[1].mapVote == 1 && l.first().players[1].modeVote == kCap); // everyone sees who wants what
    l.all[2]->vote("pumpkin_hollow", kCap); // changed their mind
    l.all[3]->vote("", kNoVote);
    CHECK(l.shows("pumpkin_hollow", Mode::Capture));
    for (Session* s : l.all) s->setReady(true);
    REQUIRE(l.until(4, [&] { return std::all_of(l.all.begin(), l.all.end(), [](Session* s) { return s->state == S::Match; }); }));
    CHECK(l.all[3]->matchInfo.mapId == "pumpkin_hollow" && l.all[3]->matchInfo.mode == Mode::Capture && l.all[3]->matchInfo.scoreToWin == testData().capture.scoreToWinOnePoint);
    REQUIRE(l.until(2, [&] { return !l.all[0]->view(1).points.empty(); }));
    // After the match: new votes, and not the same map again
    l.server.match()->finish();
    REQUIRE(l.until(3, [&] { return l.all[0]->state == S::Lobby && !l.first().inMatch; }));
    auto o = l.offered();
    CHECK(o.size() == 3 && std::find(o.begin(), o.end(), "pumpkin_hollow") == o.end());
    for (const RosterEntry& p : l.first().players) CHECK(p.mapVote == kNoVote && p.modeVote == kNoVote && !p.ready);
}
TEST(net_votes_follow_the_number_of_players) {
    Lobby l(votes({"sunken_courtyard", "frostmere", "ember_rift", "harvest_vale"}), 1);
    CHECK(l.offered().size() == 4); // alone: any map to practise on
    l.join(5);
    CHECK((l.offered() == std::vector<std::string>{"frostmere", "sunken_courtyard", "ember_rift"})); // one fits, the closest two are added
    l.all[1]->vote("sunken_courtyard", kTdm);
    l.all[2]->vote("frostmere", kLws);
    l.all[3]->vote("frostmere", kLws);
    CHECK(l.shows("frostmere", Mode::LastWizardStanding));
    l.join(7);
    CHECK((l.offered() == std::vector<std::string>{"ember_rift", "harvest_vale", "frostmere"}));
    CHECK(l.first().players[1].mapVote == kNoVote && l.first().players[2].mapVote == 2); // the vote for a map that is gone is gone too
    l.all[2]->disconnect();
    l.all[3]->disconnect();
    REQUIRE(l.until(3, [&] { return l.first().players.size() == 5; }));
    CHECK(l.shows("frostmere", Mode::TeamDeathmatch)); // whoever leaves takes their vote along
}
TEST(net_votes_can_be_limited_or_switched_off) {
    {
        Lobby l(votes({"sunken_courtyard", "pumpkin_hollow"}, "lws"), 2);
        CHECK(!l.first().modeVote);
        l.all[0]->vote("pumpkin_hollow", kCap);
        CHECK(l.shows("pumpkin_hollow", Mode::LastWizardStanding)); // only the map
        CHECK(l.first().players[0].modeVote == kNoVote);
    }
    ServerConfig c = votes({"sunken_courtyard", "pumpkin_hollow"});
    c.voting = false;
    Lobby l(c, 2);
    CHECK(l.first().candidates.empty() && !l.first().modeVote);
    l.all[0]->vote("pumpkin_hollow", kCap);
    l.run(0.5f, [] { return false; });
    CHECK(l.first().mapId == "sunken_courtyard" && l.first().mode == Mode::TeamDeathmatch);
}
TEST(net_votes_that_make_no_sense_do_no_harm) {
    Lobby l(votes({"sunken_courtyard", "pumpkin_hollow"}), 2);
    l.all[0]->vote("no_such_map", kNoVote);
    l.run(0.3f, [] { return false; });
    CHECK(l.first().mapId == "sunken_courtyard" && l.first().players.size() == 2);
    for (int i = 0; i < 400; ++i) l.all[0]->vote("pumpkin_hollow", kCap); // a flood gets that player thrown out, nobody else
    REQUIRE(l.until(4, [&] { return l.all[0]->state == S::Offline; }));
    CHECK(l.all[1]->state == S::Lobby);
    l.all[1]->vote("pumpkin_hollow", 77); // not a mode: counts as an invalid packet
    REQUIRE(l.until(2, [&] { return l.all[1]->roster.players.size() == 1; }));
    CHECK(l.all[1]->state == S::Lobby && l.all[1]->roster.players[0].modeVote == kNoVote);
}

// ---------------------------------------------------------------- lost connections

// Two players in a running Team Deathmatch. Both connections go through a relay that can lose everything, like a pulled cable
struct Lost {
    Net n;
    Session &a, &b;
    static ServerConfig with(float seconds, const char* mode, const std::string& pw) {
        ServerConfig c = config(mode);
        c.reconnectSeconds = seconds;
        c.password = pw;
        return c;
    }
    explicit Lost(float seconds = 60, const char* mode = "tdm", const std::string& pw = "") : n(with(seconds, mode, pw)), a(n.add("A", pw, 0)), b(n.add("B", pw, 0)) {
        REQUIRE(n.until(8, [&] { return a.state == S::Lobby && b.state == S::Lobby && b.roster.players.size() == 2; }));
        a.setReady(true);
        b.setReady(true);
        REQUIRE(n.until(10, [&] { return a.state == S::Match && b.state == S::Match && b.view(1).phase == Phase::Playing && a.view(1).phase == Phase::Playing; }));
        for (Actor& x : match().world.actors) x.protect = 0;
    }
    Match& match() { return *n.server.match(); }
    void pull(Session& s) { s.lag->loss = 1; }
    void plug(Session& s) { s.lag->loss = 0; }
    bool noticed(u8 slot) { // by the server, and by the other player
        return n.until(float(kMaxSilence) + 0.7f, [&] { const RosterEntry* e = b.player(slot); return e && e->lostFor > 0; });
    }
};

TEST(net_a_lost_player_returns_with_place_team_and_score) {
    Lost l;
    const u8 slot = l.a.slot, team = l.a.player(slot)->team;
    l.match().stats[slot].kills = 3;
    l.match().stats[slot].deaths = 1;
    const Token first = l.a.place.token;
    CHECK(bool(first));
    l.pull(l.a);
    REQUIRE(l.noticed(slot));
    CHECK(l.match().isReserved(slot) && !l.match().world.actors[slot].used && l.n.server.playerCount() == 1);
    CHECK(l.b.player(slot)->name == "A" && l.b.player(slot)->lostFor <= 60 && l.b.player(slot)->kills == 3);
    REQUIRE(l.n.until(10, [&] { return l.a.state == S::Lost; }));
    CHECK(l.a.arena && l.a.secondsLeft() > 45 && l.a.secondsLeft() < 62 + kMaxSilence);
    l.n.run(2, [] { return false; });
    CHECK(l.a.state == S::Lost); // keeps trying
    l.plug(l.a);
    REQUIRE(l.n.until(8, [&] { return l.a.state == S::Match; }));
    CHECK(l.a.slot == slot && !(l.a.place.token == first));
    CHECK(l.match().stats[slot].kills == 3 && l.match().stats[slot].deaths == 1 && l.match().world.actors[slot].team == team);
    CHECK(!l.match().world.actors[slot].core.alive);
    REQUIRE(l.n.until(2, [&] { return l.b.player(slot) && l.b.player(slot)->lostFor == 0; }));
    CHECK(l.b.roster.players.size() == 2 && l.a.player(slot)->name == "A");
    CHECK(l.n.until(testData().tdm.respawnDelay + 1, [&] { return l.match().world.actors[slot].core.alive; }));
}
TEST(net_returning_before_the_server_noticed_replaces_the_old_connection) {
    Lost l;
    const u8 slot = l.a.slot;
    l.match().stats[slot].kills = 2;
    l.match().world.damage(slot, kNoActor, 40);
    const float health = l.match().world.actors[slot].health;
    const vec2 pos = l.match().world.actors[slot].core.pos;
    const Place place = l.a.place;
    l.pull(l.a);
    Session& again = l.n.comeBack(place);
    REQUIRE(l.n.until(3, [&] { return again.state == S::Match; }));
    const Actor& w = l.match().world.actors[slot];
    CHECK(again.slot == slot && w.core.alive && w.health <= health && glm::length(w.core.pos - pos) < 0.5f && l.match().stats[slot].kills == 2);
    CHECK(l.n.server.playerCount() == 2);
    // The old connection times out now. That must not touch the new one
    l.n.run(10, [&] { again.step({}); l.b.step({}); return false; });
    CHECK(again.state == S::Match && again.slot == slot && l.n.server.playerCount() == 2 && !l.match().isReserved(slot) && l.match().world.actors[slot].used);
    // The token has been used, and whoever tries it gets nothing
    Session& thief = l.n.comeBack(place);
    REQUIRE(l.n.until(4, [&] { return thief.state == S::Offline; }));
    CHECK(thief.error.find("no longer reserved") != std::string::npos);
    CHECK(again.state == S::Match && l.n.server.playerCount() == 2);
}
TEST(net_a_second_loss_during_the_return_locks_nobody_out) {
    Lost l;
    const Place place = l.a.place;
    l.pull(l.a);
    Session& first = l.n.comeBack(place); // gets a new token but never answers
    REQUIRE(l.n.until(3, [&] { return l.n.server.playerCount() == 2 && first.state == S::Match; }));
    Session& second = l.n.comeBack(place);
    REQUIRE(l.n.until(3, [&] { return second.state == S::Match; }));
    CHECK(second.slot == l.a.slot && l.n.server.playerCount() == 2);
    REQUIRE(l.n.until(3, [&] { return first.state == S::Offline; }));
}
TEST(net_wrong_tokens_and_passwords_give_no_access) {
    Lost l(60, "tdm", "secret");
    const u8 slot = l.a.slot;
    Place place = l.a.place;
    CHECK(place.password);
    l.pull(l.a);
    REQUIRE(l.noticed(slot));
    Session& wrongPassword = l.n.comeBack(place, "guess");
    Place forged = place;
    forged.token.v[1] ^= 1;
    Session& wrongToken = l.n.comeBack(forged, "secret");
    REQUIRE(l.n.until(4, [&] { return wrongPassword.state == S::Offline && wrongToken.state == S::Offline; }));
    CHECK(wrongPassword.wrongPassword && !wrongToken.wrongPassword && wrongToken.error.find("no longer reserved") != std::string::npos);
    CHECK(l.match().isReserved(slot) && l.n.server.playerCount() == 1);
    Session& sameName = l.n.add("A", "secret"); // a name proves nothing
    REQUIRE(l.n.until(4, [&] { return sameName.state == S::Match; }));
    CHECK(sameName.slot != slot && l.match().isReserved(slot));
    Session& right = l.n.comeBack(place, "secret");
    REQUIRE(l.n.until(4, [&] { return right.state == S::Match; }));
    CHECK(right.slot == slot);
}
TEST(net_the_match_ends_when_the_time_is_up) {
    Lost l(3);
    const u8 slot = l.a.slot;
    const Place place = l.a.place;
    l.pull(l.a);
    REQUIRE(l.noticed(slot));
    l.n.run(1.5f, [] { return false; });
    REQUIRE(l.n.server.match() != nullptr);
    CHECK(l.match().phase == Phase::Playing); // still waiting for them
    REQUIRE(l.n.until(3, [&] { return !l.b.player(slot); }));
    CHECK(!l.n.server.match() || l.match().phase == Phase::MatchEnd);
    Session& late = l.n.comeBack(place);
    REQUIRE(l.n.until(4, [&] { return late.state == S::Offline; }));
    CHECK(late.error.find("no longer reserved") != std::string::npos);
    l.plug(l.a);
    REQUIRE(l.n.until(10, [&] { return l.a.state == S::Offline; }));
    CHECK(!l.a.error.empty());
}
TEST(net_leaving_on_purpose_frees_the_place_at_once) {
    Lost l;
    const u8 slot = l.a.slot;
    l.a.disconnect();
    CHECK(!l.a.place.token);
    REQUIRE(l.n.until(1, [&] { return !l.b.player(slot); }));
    CHECK(!l.n.server.match() || l.match().phase == Phase::MatchEnd);
}
static double leaves(Session& s) { // milliseconds for which the game would stand still
    auto t = std::chrono::steady_clock::now();
    s.disconnect();
    CHECK(s.state == S::Offline && s.error.empty());
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}
TEST(net_giving_up_on_a_silent_server_takes_no_time) {
    ENetAddress here{};
    enet_address_set_host_ip(&here, "127.0.0.1");
    ENetSocket silent = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM); // takes everything and never answers
    REQUIRE(enet_socket_bind(silent, &here) == 0 && enet_socket_get_address(silent, &here) == 0);
    Session s;
    s.connect("127.0.0.1", here.port, "Ada", "", false);
    s.update(0);
    s.update(0.1);
    CHECK(s.state == S::Connecting);
    CHECK(leaves(s) < 100);
    enet_socket_destroy(silent);
}
TEST(net_leaving_takes_no_time_and_the_goodbye_still_arrives) {
    Lost l; // both players are far away from the server
    const u8 slot = l.a.slot;
    l.a.lag->latencyMs = 120;
    CHECK(leaves(l.a) < 100);
    l.a.connect("127.0.0.1", l.n.server.port(), "Zoe", "", false); // while the goodbye is still on its way
    REQUIRE(l.n.until(2, [&] { return !l.b.player(slot); }));
    REQUIRE(l.n.until(3, [&] { return l.a.state == S::Match; })); // joins the running match
    CHECK(l.a.player(l.a.slot)->name == "Zoe");
}
TEST(net_closing_the_game_says_goodbye) {
    Lost l;
    const u8 slot = l.a.slot;
    l.n.clients.erase(l.n.clients.begin()); // l.a is gone
    REQUIRE(l.n.until(1, [&] { return !l.b.player(slot); }));
}
TEST(net_kicked_players_have_no_place_to_return_to) {
    Lost l;
    const u8 slot = l.a.slot;
    for (int i = 0; i < 6; ++i) l.a.training({}, false); // a normal server does not know training
    REQUIRE(l.n.until(3, [&] { return l.a.state == S::Offline && !l.b.player(slot); }));
    CHECK(l.a.error.starts_with("Kicked"));
}
TEST(net_the_match_ends_first_and_the_place_stays) {
    Lost l;
    const u8 slot = l.a.slot, team = l.a.player(slot)->team;
    l.pull(l.a);
    l.match().finish(); // before anyone could notice the loss
    REQUIRE(l.n.until(2, [&] { return l.b.state == S::Lobby; }));
    REQUIRE(l.noticed(slot));
    CHECK(!l.n.server.match());
    REQUIRE(l.n.until(10, [&] { return l.a.state == S::Lost; }));
    l.plug(l.a);
    REQUIRE(l.n.until(8, [&] { return l.a.state == S::Lobby; }));
    CHECK(l.a.slot == slot && l.a.player(slot)->team == team && l.a.player(slot)->lostFor == 0 && l.n.server.playerCount() == 2);
}
TEST(net_nobody_waits_for_an_empty_server) {
    Lost l;
    l.pull(l.a);
    l.pull(l.b);
    REQUIRE(l.n.until(12, [&] { return l.n.server.playerCount() == 0; }));
    l.n.run(0.2f, [] { return false; });
    CHECK(!l.n.server.match());
}
TEST(net_reserving_can_be_switched_off_and_needs_a_match) {
    {
        Lost l(0);
        CHECK(!l.a.place.token);
        const u8 slot = l.a.slot;
        l.pull(l.a);
        REQUIRE(l.n.until(12, [&] { return !l.b.player(slot) && l.a.state == S::Offline; }));
        CHECK(l.a.error == "Lost the connection to the server.");
    }
    Net n(config()); // in the lobby
    Session &a = n.add("A", "", 0), &b = n.add("B");
    REQUIRE(n.until(8, [&] { return a.state == S::Lobby && b.state == S::Lobby && b.roster.players.size() == 2; }));
    a.lag->loss = 1;
    REQUIRE(n.until(12, [&] { return b.roster.players.size() == 1 && a.state == S::Offline; }));
    CHECK(!a.error.empty());
}
TEST(net_the_place_is_remembered_in_a_file) {
    namespace fs = std::filesystem;
    const fs::path file = fs::temp_directory_path() / ("wizzwar_rejoin_" + std::to_string(std::random_device{}()) + ".json");
    struct Cleanup { fs::path f; ~Cleanup() { std::error_code ec; fs::remove(f, ec); } } cleanup{file};
    auto age = [&](int seconds) { fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::seconds(seconds)); };
    Lost l;
    RejoinFile mine(file), later(file); // the game that crashes, and the one after it
    CHECK(!later.find());
    mine.update(l.a, 0);
    REQUIRE(fs::exists(file));
#ifndef _WIN32
    CHECK((fs::status(file).permissions() & fs::perms(077)) == fs::perms::none);
#endif
    CHECK(!later.find()); // still being played
    age(10);
    auto found = later.find();
    REQUIRE(found.has_value());
    CHECK(found->place.token == l.a.place.token && found->place.port == l.a.place.port && found->place.host == "127.0.0.1" && !found->place.password);
    CHECK(found->secondsLeft > 47 + kMaxSilence && found->secondsLeft < 51 + kMaxSilence);
    mine.update(l.a, 5); // a sign of life
    CHECK(!later.find());
    age(100);
    CHECK(!later.find() && !fs::exists(file)); // too late
    RejoinFile next(file);
    for (const char* damaged : {"", "{", "[]", "{\"address\": 5}", "{\"address\": \"x\", \"name\": \"\", \"port\": -1, \"seconds\": 60, \"password\": false, \"token\": [1]}"}) {
        std::ofstream(file) << damaged;
        age(10);
        CHECK(!next.find() && !fs::exists(file));
    }
    RejoinFile again(file);
    again.update(l.a, 0);
    CHECK(fs::exists(file));
    l.a.disconnect();
    again.update(l.a, 1);
    CHECK(!fs::exists(file)); // a normal goodbye
}

// ---------------------------------------------------------------- short interruptions

TEST(net_a_gap_of_a_few_seconds_costs_nothing) {
    Lost l;
    const Token token = l.a.place.token;
    bool lost = false;
    auto play = [&](float seconds) {
        l.n.run(seconds, [&] { l.a.step({}), l.b.step({}); lost |= l.a.state != S::Match; return false; });
    };
    play(1);
    l.pull(l.a);
    play(5);
    l.plug(l.a);
    play(6); // the reliable messages are sent again after a while
    CHECK(!lost && l.a.state == S::Match && l.a.place.token == token && l.n.server.playerCount() == 2);
}
// The inputs stop while a rock is charged. The server lets go of it, but nobody has seen the others anywhere else than they are
TEST(net_a_rock_released_by_a_gap_flies_past_who_has_left) {
    for (bool leaves : {true, false}) {
        ServerConfig cfg = config("tdm");
        cfg.rotation = {"pumpkin_hollow"};
        Net n(cfg);
        Session &a = n.add("A"), &b = n.add("B");
        REQUIRE(n.until(8, [&] { return a.state == S::Lobby && b.state == S::Lobby; }));
        a.setReady(true);
        b.setReady(true);
        REQUIRE(n.until(12, [&] { return a.state == S::Match && b.state == S::Match && a.view(1).phase == Phase::Playing; }));
        World& w = n.server.match()->world;
        Actor &thrower = w.actors[a.slot], &target = w.actors[b.slot];
        thrower.core.pos = {-4, 0};
        int t = 0;
        n.run(1.5f, [&] {
            InputCmd in;
            in.aim = {3, 0};
            if (t == 5) in.presses[in.pressCount++] = Element::Earth;
            if (t >= 10) in.buttons |= BtnCast;
            a.step(in);
            thrower.protect = target.protect = 0;
            target.core.pos = {-1.5f, 0};
            ++t;
            return false;
        });
        REQUIRE(thrower.core.cast == CastState::Charging);
        const float health = target.health;
        int gap = 0;
        bool released = false;
        n.run(1, [&] { // nothing from A any more
            target.core.pos = leaves && ++gap > 8 ? vec2(-1.5f, 6) : vec2(-1.5f, 0);
            released = released || thrower.core.cast == CastState::None;
            return false;
        });
        CHECK(released && (target.health < health) == !leaves);
    }
}
TEST(net_nothing_flies_on_after_the_connection_is_lost) {
    Lost l;
    int t = 0;
    auto rocks = [&] {
        const auto all = l.a.view(1).projectiles;
        return std::count_if(all.begin(), all.end(), [&](const ProjectileState& p) { return p.owner == l.b.slot; });
    };
    REQUIRE(l.n.until(3, [&] {
        InputCmd in;
        in.aim = {0, 0};
        if (t == 5) in.presses[in.pressCount++] = Element::Earth;
        if (t >= 10 && t < 14) in.buttons |= BtnCast;
        ++t;
        l.a.step({}), l.b.step(in);
        return rocks() == 1;
    }));
    l.pull(l.a);
    REQUIRE(l.n.until(10, [&] { return l.a.state == S::Lost; }));
    CHECK(rocks() == 0);
}
TEST(net_a_silent_server_is_noticed_in_the_lobby_too) {
    Lobby l(config("tdm"), 1);
    const double before = std::chrono::duration<double>(Net::Clock::now() - l.start).count();
    double now = before;
    while (l.all[0]->state == S::Lobby && now < before + kMaxSilence + 2) { // the server does not answer any more
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        l.all[0]->update(now = std::chrono::duration<double>(Net::Clock::now() - l.start).count());
    }
    CHECK(l.all[0]->state == S::Offline && now - before > kMaxSilence - 1 && now - before < kMaxSilence + 1);
}
TEST(net_after_a_stall_nobody_is_kicked_and_nothing_stays_late) {
    Lost l;
    auto both = [&](float seconds) { l.n.run(seconds, [&] { l.a.step({}), l.b.step({}); return false; }); };
    both(2);
    const int usual = l.a.stats().pending;
    for (int stall = 0; stall < 2; ++stall) { // the server hears nothing for a while, and then everything at once
        for (int i = 0; i < 4 * kTickRate; ++i) {
            std::this_thread::sleep_for(std::chrono::microseconds(1000000 / kTickRate));
            ++l.n.ticks;
            const double now = std::chrono::duration<double>(Net::Clock::now() - l.n.start).count();
            for (Session* s : {&l.a, &l.b}) s->update(now), s->step({});
        }
        both(1);
    }
    both(12);
    if (l.a.stats().pending > usual + 4) std::printf("    %d inputs on their way, %d before\n", l.a.stats().pending, usual);
    CHECK(l.a.state == S::Match && l.b.state == S::Match && l.n.server.playerCount() == 2);
    CHECK(l.a.stats().pending <= usual + 4);
}
TEST(net_who_joins_sees_the_storms_that_are_running) {
    Lost l;
    World& w = l.match().world;
    Storm storm{0, {3, 4}, 5, 1, {}, Magick::Blizzard};
    w.storms.push_back(storm);
    l.n.run(0.3f, [] { return false; });
    std::vector<GameEvent> seen;
    Session& late = l.n.add("Late");
    REQUIRE(l.n.until(4, [&] {
        for (const GameEvent& e : late.takeEvents()) if (e.type == EventType::MagickCast) seen.push_back(e);
        return !seen.empty();
    }));
    CHECK(seen.size() == 1 && seen[0].flags & MagickRunning && seen[0].value == u16(Magick::Blizzard) && seen[0].pos2 == vec2(3, 4));
    CHECK(seen[0].a > 1 && seen[0].a < 5);
    for (const GameEvent& e : l.a.takeEvents()) CHECK(e.type != EventType::MagickCast); // the others have seen it already
}

// Throws at somebody who runs past, aimed at different parts of them, and compares what both see with what the server does
static void rockTest(int lagMs) {
    ServerConfig cfg = config("tdm");
    cfg.rotation = {"pumpkin_hollow"};
    Net n(cfg);
    Session &a = n.add("A", "", lagMs), &b = n.add("B", "", lagMs);
    REQUIRE(n.until(8, [&] { return a.state == S::Lobby && b.state == S::Lobby; }));
    a.setReady(true);
    b.setReady(true);
    REQUIRE(n.until(12, [&] { return a.state == S::Match && b.state == S::Match && a.view(1).phase == Phase::Playing; }));
    World& w = n.server.match()->world;
    const float speed = w.gd.wizard.moveSpeed;
    int onScreen = 0, hits = 0, same = 0, twice = 0, early = 0, seen = 0, remote = 0;
    constexpr int kThrows = 8;
    for (int k = 0; k < kThrows; ++k) {
        const float side = k % 2 ? 1.f : -1.f, off = float(k % 4) * 0.4f - 0.6f;
        w.actors[a.slot].core.pos = {-4, 0}, w.actors[b.slot].core.pos = {3, -side * 5.5f};
        for (u8 s : {a.slot, b.slot}) w.actors[s].core.vel = w.actors[s].core.push = {0, 0}, w.actors[s].health = w.gd.wizard.health, w.actors[s].protect = 0;
        u32 cast = 0;
        bool touched = false, hit = false, hurt = false, over = false;
        float nearest = 99;
        int frames = 0;
        for (int t = 0; t < 150; ++t)
            n.run(1.01f / kTickRate, [&] {
                InputCmd in, run;
                vec2 at{3, 0};
                for (const ActorState& x : a.view(1).actors)
                    if (x.id == b.slot) at = x.pos;
                in.aim = at + vec2(0, side * (speed * 5.05f / w.gd.rock.speedMax + off));
                if (t == 25) in.presses[in.pressCount++] = Element::Earth;
                if (t >= 30 && t < 98) in.buttons |= BtnCast;
                for (const CastEvent& c : a.step(in)) cast = c.seq;
                run.aim = b.self.pos + vec2(0, side * 5);
                if (t > 24 && t < 125) run.buttons = BtnMove;
                b.step(run);
                vec2 ghost{99, 99};
                for (const Ghost& g : a.ghosts)
                    if (g.castSeq == cast) touched = touched || g.atWizard, ghost = g.pos;
                if (over)
                    for (const ProjectileState& p : a.view(1).projectiles) twice += p.owner == a.slot;
                for (const GameEvent& e : a.takeEvents())
                    if (e.type == EventType::Impact && e.actor == a.slot && e.tick > 0) {
                        over = true, hit = e.other == b.slot;
                        early += hit && ghost.x < 90 && glm::length(ghost - e.pos) > 1.2f; // the burst comes before the stone
                    }
                float d = 99;
                for (const ProjectileState& p : b.view(1).projectiles)
                    if (p.owner == a.slot) d = glm::length(p.pos - b.self.pos);
                if (!hurt && d < 90) nearest = std::min(nearest, d), ++frames;
                for (const GameEvent& e : b.takeEvents()) hurt = hurt || (e.type == EventType::Hit && e.actor == b.slot);
                return false;
            });
        onScreen += touched, hits += hit, same += touched == hit;
        if (hit) seen += frames >= 3, remote += nearest > 1.4f;
    }
    std::printf("    %d ms: %d of %d hit on the screen, %d on the server. Drawn again %d, too early %d. The other one saw %d coming, %d of them burst too far away\n", lagMs, onScreen, kThrows, hits, twice, early, seen, remote);
    CHECK(onScreen >= kThrows - 1 && same == kThrows);
    CHECK(twice == 0 && early == 0 && seen == hits);
    if (lagMs <= 0) CHECK(remote <= 1);
}
TEST(net_rocks_hit_who_they_hit_on_the_screen) { rockTest(-1); }
TEST(net_rocks_hit_who_they_hit_on_the_screen_at_100ms) { rockTest(100); }
