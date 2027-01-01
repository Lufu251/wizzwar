// Games opened from the menu: who may do what, what happens at the end, and how others in the same network find them.
#include "find.hpp"
#include "net/lan.hpp"
#include "net/training.hpp"
#include "test.hpp"
#include <random>
#include <thread>
using namespace wz;
using S = Session::State;

static u32 ip(const char* text) {
    ENetAddress a{};
    enet_address_set_host_ip(&a, text);
    return a.host;
}

// Several copies of the game on one computer. The first one hosts, with its server in a thread of its own as in the game
struct Party {
    Session host;
    Training game{host, WZ_DATA_DIR};
    std::vector<std::unique_ptr<Session>> guests;
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    static HostSetup setup(int bots = 0) {
        HostSetup s;
        s.port = 0; // any free one
        s.name = "Ada's game";
        s.botPlaces = u8(bots);
        return s;
    }
    explicit Party(const HostSetup& s) {
        game.host(s, "Ada");
        REQUIRE(game.hosting() && until(5, [&] { return host.state == S::Lobby && host.roster.host == host.slot; }));
    }
    Session& join(const std::string& name, const std::string& password = "") {
        auto& s = *guests.emplace_back(std::make_unique<Session>());
        s.connect("127.0.0.1", game.port(), name, password, false);
        return s;
    }
    bool until(float seconds, const std::function<bool()>& f) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
            host.update(now);
            game.update();
            for (auto& g : guests) g->update(now);
            if (f()) return true;
        }
        return false;
    }
    size_t people(const Session& s) const { return size_t(std::count_if(s.roster.players.begin(), s.roster.players.end(), [](const RosterEntry& p) { return p.bot == BotLevel::None; })); }
};

TEST(net_host_a_game_from_start_to_results) {
    HostSetup s = Party::setup(4);
    s.bots = BotLevel::Easy;
    Party p(s);
    Session& guest = p.join("Ben");
    REQUIRE(p.until(3, [&] { return guest.state == S::Lobby && p.host.roster.players.size() == 4 && p.people(p.host) == 2; }));
    CHECK(guest.serverName == "Ada's game" && guest.roster.host == p.host.slot && guest.roster.candidates.size() > 1);
    CHECK(p.host.state == S::Lobby); // nobody is ready by themselves
    guest.vote("pumpkin_hollow", u8(Mode::LastWizardStanding)); // the host has one vote like everybody
    p.host.vote("", u8(Mode::LastWizardStanding));
    REQUIRE(p.until(2, [&] { return guest.roster.mapId == "pumpkin_hollow" && guest.roster.mode == Mode::LastWizardStanding && guest.roster.bots[size_t(BotGroup::All)].level == BotLevel::Easy; }));
    p.host.setReady(true), guest.setReady(true);
    REQUIRE(p.until(4, [&] { return p.host.state == S::Match && guest.state == S::Match && guest.self.alive; }));
    CHECK(guest.matchInfo.mode == Mode::LastWizardStanding && guest.matchInfo.mapId == "pumpkin_hollow");
}
TEST(net_host_leaving_ends_the_game_with_a_message) {
    for (bool inMatch : {false, true}) {
        Party p(Party::setup(4));
        Session& guest = p.join("Ben");
        REQUIRE(p.until(3, [&] { return guest.state == S::Lobby && p.people(p.host) == 2; }));
        if (inMatch) {
            p.host.setReady(true), guest.setReady(true);
            REQUIRE(p.until(4, [&] { return guest.state == S::Match; }));
        }
        const auto start = std::chrono::steady_clock::now();
        std::thread leaves([&] { p.game.stop(); }); // each game runs on its own
        const auto end = start + std::chrono::seconds(3);
        while (guest.state != S::Offline && std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            guest.update(std::chrono::duration<double>(std::chrono::steady_clock::now() - p.begin).count());
        }
        leaves.join();
        CHECK(guest.state == S::Offline && guest.error == "The host has ended the game."); // and does not try to come back
        CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(1));
        CHECK(!p.game.active() && p.host.state == S::Offline && p.game.error.empty());
    }
}
TEST(net_host_wrong_password_and_full_game) {
    HostSetup s = Party::setup();
    s.password = "moon";
    s.places = 2;
    Party p(s);
    Session &none = p.join("A"), &wrong = p.join("B", "sun"), &right = p.join("C", "moon");
    REQUIRE(p.until(4, [&] { return none.state == S::Offline && wrong.state == S::Offline && right.state == S::Lobby; }));
    CHECK(none.wantsPassword && !none.wrongPassword && wrong.wrongPassword);
    std::vector<Session*> late;
    for (int i = 0; i < kMaxWatchers; ++i) { // they can still watch
        late.push_back(&p.join("D" + std::to_string(i), "moon"));
        REQUIRE(p.until(3, [&] { return late.back()->state == S::Lobby && late.back()->watching(); }));
    }
    CHECK(p.until(2, [&] { return p.host.roster.watchers.size() == size_t(kMaxWatchers) && p.people(p.host) == 2; }));
    p.host.kick(late[0]->slot);
    REQUIRE(p.until(3, [&] { return late[0]->state == S::Offline; }));
    late[0] = &p.join("E", "moon");
    REQUIRE(p.until(3, [&] { return late[0]->state == S::Lobby; }));
    Session& last = p.join("F", "moon");
    REQUIRE(p.until(3, [&] { return last.state == S::Offline; }));
    CHECK(last.error == "The server is full.");
}
TEST(net_host_a_port_that_is_in_use_says_what_to_do) {
    Party p(Party::setup());
    HostSetup s = Party::setup();
    s.port = p.game.port();
    Session other;
    Training second(other, WZ_DATA_DIR);
    second.host(s, "Eve");
    CHECK(!second.active() && second.failed == Training::Kind::Host);
    CHECK(second.error.find("in use") != std::string::npos && second.error.find("another port") != std::string::npos);
    CHECK(p.until(1, [&] { return p.host.state == S::Lobby; })); // the first one does not notice
}
TEST(net_host_can_remove_players_and_guests_cannot) {
    Party p(Party::setup(4));
    Session &ben = p.join("Ben"), &cem = p.join("Cem");
    REQUIRE(p.until(3, [&] { return p.people(p.host) == 3; }));
    ben.kick(cem.slot), ben.kick(p.host.slot);
    CHECK(!p.until(0.7f, [&] { return p.people(p.host) != 3 || cem.state != S::Lobby; }));
    p.host.kick(p.host.slot); // not oneself
    p.host.kick(cem.slot);
    REQUIRE(p.until(2, [&] { return cem.state == S::Offline && p.people(p.host) == 2 && p.host.roster.players.size() == 4; }));
    CHECK(cem.error == "The host has removed you from the game." && ben.state == S::Lobby && p.host.state == S::Lobby);
    // During a match a bot goes on
    p.host.setReady(true), ben.setReady(true);
    REQUIRE(p.until(4, [&] { return ben.state == S::Match && p.host.state == S::Match; }));
    p.host.kick(ben.slot);
    REQUIRE(p.until(2, [&] { return ben.state == S::Offline && p.people(p.host) == 1 && p.host.roster.players.size() == 4; }));
    CHECK(p.host.state == S::Match && ben.error.find("removed") != std::string::npos);
}

// ---------------------------------------------------------------- what the host chooses before, as in server.json

TEST(net_host_settings_count_for_the_game) {
    HostSetup s = Party::setup(3);
    s.name = "New name", s.places = 5, s.watchers = 1, s.countdown = 5, s.reconnect = 20, s.teamBots = true, s.sides = {{{1, BotLevel::Easy}, {2, BotLevel::Hard}}};
    s.mode = u8(Mode::TeamDeathmatch), s.maps = {"moonwell", "frostmere"}, s.kills = 7, s.seconds = 120;
    Party p(s);
    Session& ben = p.join("Ben");
    REQUIRE(p.until(3, [&] { return ben.state == S::Lobby && p.people(p.host) == 2 && ben.roster.players.size() == 5; }));
    const RosterMsg& r = ben.roster;
    CHECK(ben.serverName == "New name" && ben.place.seconds == 20 && r.maxPlayers == 5 && r.watchPlaces == 1 && r.countdown == 5);
    auto bots = [&](int team, BotLevel level) { return std::count_if(r.players.begin(), r.players.end(), [&](const RosterEntry& e) { return e.team == team && e.bot == level; }); };
    CHECK(bots(0, BotLevel::Easy) == 1 && bots(1, BotLevel::Hard) == 2);
    CHECK(r.mode == Mode::TeamDeathmatch && !r.modeVote && r.candidates.size() == 2 && r.voteBots);
    ben.voteBots(BotGroup::Red, 1, BotLevel::Normal); // as on every server the votes decide
    CHECK(p.until(2, [&] { return bots(0, BotLevel::Easy) == 1 && bots(1, BotLevel::Normal) == 1 && r.players.size() == 4; }));
    p.host.setReady(true), ben.setReady(true);
    REQUIRE(p.until(4, [&] { return ben.state == S::Match && p.host.state == S::Match; }));
    CHECK(ben.matchInfo.killsToWin == 7);
}
TEST(net_host_without_votes) {
    HostSetup s = Party::setup(4);
    s.voting = false, s.mode = u8(Mode::Capture), s.maps = {"frostmere"};
    Party p(s);
    Session& ben = p.join("Ben");
    REQUIRE(p.until(3, [&] { return ben.state == S::Lobby && ben.roster.players.size() == 4; }));
    for (Session* x : {&p.host, &ben}) x->vote("moonwell", u8(Mode::TeamDeathmatch)), x->voteBots(BotGroup::Blue, 0), x->voteBots(BotGroup::Red, 0); // not even the host
    CHECK(!p.until(0.5f, [&] { return ben.roster.mapId != "frostmere" || ben.roster.mode != Mode::Capture || ben.roster.players.size() != 4; }));
    CHECK(ben.roster.candidates.empty() && !ben.roster.voteBots);
}
TEST(net_host_always_has_a_map_to_play) {
    struct Case { std::vector<std::string> maps; u8 mode; size_t choices; bool nights; };
    for (const Case& c : {Case{{"moonwell", "ruined_chapel"}, kNoVote, 1, true}, Case{{"ruined_chapel"}, kNoVote, 3, true}, Case{{"no_such_map"}, kNoVote, 3, false}, Case{{"moonwell"}, u8(Mode::LongNight), 1, true}}) {
        HostSetup s = Party::setup();
        s.maps = c.maps, s.mode = c.mode;
        Party p(s);
        REQUIRE(p.until(3, [&] { return !p.host.roster.mapId.empty(); }));
        const RosterMsg& r = p.host.roster;
        CHECK(bool(r.nights) == c.nights && (r.mapId == "ruined_chapel") == (c.mode == u8(Mode::LongNight)));
        if (c.mode == kNoVote) CHECK(r.candidates.size() >= c.choices && std::none_of(r.candidates.begin(), r.candidates.end(), [](const MapChoice& m) { return m.id == "ruined_chapel"; }));
    }
}
TEST(net_host_alone_starts_nothing_without_a_bot) {
    Party p(Party::setup());
    p.host.setReady(true);
    CHECK(!p.until(0.7f, [&] { return p.host.state != S::Lobby; }));
    p.host.voteBots(p.host.me()->team ? BotGroup::Blue : BotGroup::Red, 1), p.host.voteBots(BotGroup::All, 1);
    CHECK(p.until(4, [&] { return p.host.state == S::Match && p.host.matchInfo.mode != Mode::Sandbox && p.host.roster.players.size() == 2; }));
}

// ---------------------------------------------------------------- finding games

TEST(net_games_in_the_same_network_are_found) {
    HostSetup s = Party::setup(4);
    s.password = "moon";
    Party p(s);
    ENetAddress at{ip("127.0.0.1"), p.game.port()};
    LanSearch search({at});
    REQUIRE(search.works());
    double now = 0;
    auto found = [&](float seconds, const std::function<bool()>& f) { return p.until(seconds, [&] { now = std::chrono::duration<double>(std::chrono::steady_clock::now() - p.begin).count(); search.update(now); return f(); }); };
    REQUIRE(found(2, [&] { return search.games().size() == 1; }));
    const LanSearch::Game& g = search.games()[0];
    CHECK(g.fits() && g.address() == "127.0.0.1" && g.port == p.game.port());
    CHECK(g.info.name == "Ada's game" && g.info.password && g.info.people == 1 && g.info.places == 8 && !g.info.inMatch); // bots are no people
    p.join("Ben", "moon");
    CHECK(found(3, [&] { return search.games().size() == 1 && search.games()[0].info.people == 2; }));
    p.game.stop();
    CHECK(found(6, [&] { return search.games().empty(); }));
}
TEST(net_private_games_do_not_answer) {
    Session s;
    Training t(s, WZ_DATA_DIR);
    t.play({2, BotLevel::Easy, u8(Mode::LastWizardStanding), "pumpkin_hollow"}, "Ada");
    LanSearch search({{ip("127.0.0.1"), t.port()}});
    for (int i = 0; i < 300; ++i) search.update(i * 0.01), std::this_thread::sleep_for(std::chrono::milliseconds(3));
    CHECK(search.games().empty());
}
TEST(find_answers_never_help_to_flood_others) {
    FoundMsg m;
    m.name.assign(500, 'x');
    m.map.assign(500, 'y');
    CHECK(encodeFound(m).size() <= kFindSize && encodeFind({}).size() == kFindSize);
    CHECK(!decodeFind(encodeFind({}).data(), kFindSize - 1)); // short questions get no answer
}
TEST(find_foreign_and_damaged_answers_are_refused) {
    FoundMsg m;
    m.nonce = 7;
    m.name = "A\nB\x01 game";
    m.map = "Ember Rift";
    m.people = 3;
    const std::vector<u8> good = encodeFound(m);
    const auto back = decodeFound(good.data(), good.size());
    REQUIRE(back.has_value());
    CHECK(back->name == "AB game" && back->map == "Ember Rift" && back->people == 3 && back->nonce == 7);
    for (size_t n = 0; n < good.size(); ++n) CHECK(!decodeFound(good.data(), n));
    m.places = 200;
    CHECK(!decodeFound(encodeFound(m).data(), good.size()));
    m.version = kProtocolVersion + 1; // looks different by then, but we can still tell that it is newer
    std::vector<u8> newer = encodeFound(m);
    newer.push_back(9);
    const auto other = decodeFound(newer.data(), newer.size());
    CHECK(other && other->version == kProtocolVersion + 1 && other->name.empty());
    std::mt19937 rng(5);
    for (int i = 0; i < 20000; ++i) {
        std::vector<u8> d = good;
        for (int k = 0; k < 3; ++k) d[8 + rng() % (d.size() - 8)] = u8(rng());
        if (const auto x = decodeFound(d.data(), d.size()); x && x->version == kProtocolVersion) {
            CHECK(x->name.size() <= 32 && x->people <= kMaxPlayers && int(x->mode) < kModeCount);
            for (char c : x->name) CHECK(static_cast<unsigned char>(c) >= 32);
        }
    }
    CHECK(plainText("\xC3\xA4\xC3\xB6", 3) == "\xC3\xA4"); // no half letters
    CHECK(plainText("a\xC3", 9) == "a" && plainText("\xA4" "b", 9) == "b" && plainText("a\xE2\x82" "b", 9) == "ab" && plainText("\xF0\x9F\x8E\x83!", 9) == "\xF0\x9F\x8E\x83!"); // nor damaged ones
    CHECK(plainText("\xC0\xAF\xED\xA0\x80\xF5\x80\x80\x80\xFF", 9).empty());
}
TEST(find_which_addresses_help_friends) {
    const u32 home = ip("192.168.1.20"), cable = ip("10.0.0.5"), me = ip("127.0.0.1"), lost = ip("169.254.3.4");
    CHECK(usefulAddresses(home, {me, cable, home, lost}) == std::vector<u32>({home, cable})); // the way out first, nothing twice
    CHECK(usefulAddresses(0, {me, cable}) == std::vector<u32>({cable}));
    CHECK(usefulAddresses(0, {me, lost}).empty() && usefulAddresses(me, {}).empty()); // no network
    CHECK(addressText(home) == "192.168.1.20");
    for (const char* a : {"192.168.0.1", "10.1.2.3", "172.16.0.1", "172.31.9.9", "127.0.0.1", "169.254.1.1", "100.64.0.1"}) CHECK(inOwnNetwork(ip(a)));
    for (const char* a : {"8.8.8.8", "172.32.0.1", "172.15.0.1", "192.169.0.1", "100.128.0.1", "11.0.0.1"}) CHECK(!inOwnNetwork(ip(a)));
    for (u32 a : ownAddresses()) CHECK(a != 0 && a != me); // whatever this computer has
}
