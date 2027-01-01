// Everything that goes over the wire: one set of rules for every message, and what each of them refuses.
#include "test.hpp"
#include "protocol.hpp"
#include <random>
#include <set>
using namespace wz;
using enum Element;

// One good example of every message, with something in every list
template <class F> static void everyMessage(F&& f) {
    HelloMsg hello;
    hello.name = "Lukas", hello.password = "secret", hello.token.v = {3, 4}, hello.hostKey.v = {5, 6}, hello.look = kLookCodes;
    f(hello);
    f(SetTeamMsg{1});
    f(SetReadyMsg{kToLobby});
    f(MagicksMsg{kDefaultMagicks, 7});
    f(ShuffleMsg{});
    f(WatchMsg{1});
    f(VoteMsg{"frostmere", u8(Mode::Capture), 1});
    f(BotVoteMsg{BotGroup::Red, {3, BotLevel::Hard}});
    f(KickMsg{7});
    TrainingMsg training;
    training.dummies = 8, training.mode = DummyMode::Barrier, training.spell = DummySpell::Lightning, training.comeBack = 0;
    f(training);
    InputsMsg inputs;
    inputs.cmds.resize(2);
    inputs.cmds[1].seq = 77, inputs.cmds[1].aim = {3, -4}, inputs.cmds[1].buttons = BtnCast, inputs.cmds[1].presses[0] = Fire, inputs.cmds[1].pressCount = 1;
    f(inputs);
    f(SignalMsg{1, 2, Signal::Danger, {3, -2}});
    RejectMsg reject;
    reject.reason = kWrongPassword;
    f(reject);
    WelcomeMsg welcome;
    welcome.token.v = {1, 2}, welcome.reconnectSeconds = kMaxReconnectSeconds, welcome.serverName = "Server", welcome.balance = "abc", welcome.maps = {{"a", 1}, {"b", 2}};
    f(welcome);
    RosterMsg roster;
    roster.mode = Mode::Capture, roster.modeVote = 1;
    roster.candidates = {{"a", "A", 1, 4, MapSize::Duel}, {"b", "B", 6, 8, MapSize::Large}};
    roster.players.resize(2);
    roster.players[1].name = "Two", roster.players[1].mapVote = 1, roster.players[1].modeVote = u8(Mode::Capture), roster.players[1].look = 9;
    roster.watchers.resize(1), roster.watchers[0].slot = kFirstWatcher, roster.watchers[0].name = "Three", roster.watchPlaces = kMaxWatchers;
    f(roster);
    MatchStartMsg start;
    start.mapId = "a", start.mapJson = "{}", start.balance = "{}", start.mapSum = 5, start.killsToWin = 25;
    f(start);
    SnapshotMsg snap;
    snap.self.queue = spell({Fire, Earth}), snap.self.later[0] = Cold, snap.self.laterCount = 1, snap.self.magicks = kAllMagicks;
    snap.actors.resize(3);
    snap.actors[2].foe = Foe::Lich, snap.actors[2].most = 1000, snap.actors[2].health = 500, snap.actors[2].aspect = Fire;
    snap.projectiles.resize(1), snap.structures.resize(1);
    snap.points = {{0, -1, false}, {kNoActor, 0.4f, true}, {1, 0.75f, false}};
    f(snap);
    EventsMsg events;
    events.events.resize(2);
    events.events[1].type = EventType::Hit, events.events[1].actor = 1, events.events[1].other = kNoActor, events.events[1].elems = spell({Ice});
    f(events);
    AwardsMsg awards;
    awards.awards = {{1, AwardKind::Pushy, 2}, {2, AwardKind::IceAge, 9}};
    MatchLine line;
    line.slot = 3, line.damage = 210, line.bestDamage = 90, line.best = 0x8000, line.bestElements = spell({Fire});
    awards.lines = {line, line};
    f(awards);
    RecordsMsg records; // as big as it gets
    records.on = 1;
    for (auto& list : records.best)
        for (int i = 0; i < kNightsKept; ++i) list.push_back({u16(70 - i), 900, 600, 0, "2026-12-31", std::vector<std::string>(kMaxPlayers, "Sixteen letters!")});
    f(records);
}
template <class M> static std::optional<M> read(const std::vector<u8>& d) { return decode<M>(d.data(), d.size()); }
template <class M> static std::optional<M> sent(const M& m) { return read<M>(encode(m)); }

TEST(every_message_survives_the_wire_and_damaged_ones_are_refused) {
    CHECK(u8(Msg::Hello) == 0 && u8(Msg::Reject) == 6); // other versions rely on these two
    std::mt19937 rng(7);
    std::set<Msg> seen;
    everyMessage([&]<class M>(const M& m) {
        const int before = g_failures;
        seen.insert(M::kId);
        const std::vector<u8> good = encode(m);
        const auto back = read<M>(good);
        REQUIRE(back);
        CHECK(encode(*back) == good);
        for (size_t n = 0; n < good.size(); n += 1 + good.size() / 1000) CHECK(!decode<M>(good.data(), n));
        std::vector<u8> d = good;
        d.push_back(0);
        CHECK(!read<M>(d));
        d = good;
        d[0] = u8(Msg::Count);
        CHECK(!read<M>(d));
        for (int i = 0; i < 20000; ++i) { // pure nonsense, and a good one with a few wrong bytes. What is accepted must be good for the next one as well
            if (i % 2 || good.size() == 1 || good.size() > 1000) {
                d.resize(rng() % 200 + 1);
                for (u8& b : d) b = u8(rng());
            } else {
                d = good;
                for (int k = 0; k < 3; ++k) d[1 + rng() % (d.size() - 1)] = u8(rng());
            }
            d[0] = u8(M::kId);
            if (const auto x = read<M>(d)) CHECK(sent(*x));
        }
        if (g_failures != before) std::printf("    message number %d\n", int(M::kId));
    });
    CHECK(int(seen.size()) == int(Msg::Count)); // a new message needs an example above
}
TEST(messages_arrive_as_they_were_sent) {
    everyMessage([]<class M>(const M& m) {
        const auto r = sent(m);
        REQUIRE(r);
        if constexpr (std::is_same_v<M, HelloMsg>) CHECK(r->token == m.token && r->hostKey == m.hostKey && r->name == "Lukas" && r->password == "secret");
        if constexpr (std::is_same_v<M, WelcomeMsg>) CHECK(r->token == m.token && r->balance == "abc" && r->maps.size() == 2 && r->maps[1].checksum == 2);
        if constexpr (std::is_same_v<M, TrainingMsg>) CHECK(r->mode == DummyMode::Barrier && r->spell == DummySpell::Lightning && !r->comeBack && r->dummies == 8);
        if constexpr (std::is_same_v<M, InputsMsg>) CHECK(r->cmds.size() == 2 && r->cmds[1].seq == 77 && r->cmds[1].aim == vec2(3, -4) && r->cmds[1].pressCount == 1 && r->cmds[1].presses[0] == Fire);
        if constexpr (std::is_same_v<M, RosterMsg>) {
            REQUIRE(r->candidates.size() == 2 && r->players.size() == 2);
            CHECK(r->candidates[1].title == "B" && r->candidates[1].most == 8 && r->players[1].mapVote == 1 && r->players[0].mapVote == kNoVote && r->mode == Mode::Capture);
        }
        if constexpr (std::is_same_v<M, SnapshotMsg>) {
            REQUIRE(r->points.size() == 3 && r->actors.size() == 3);
            CHECK(r->points[0].owner == 0 && r->points[1].owner == kNoActor && r->points[1].contested && std::abs(r->points[2].hold - 0.75f) < 0.001f);
            CHECK(r->self.queue == m.self.queue && r->self.later[0] == Cold && r->actors[2].aspect == Fire);
        }
        if constexpr (std::is_same_v<M, RecordsMsg>) CHECK(r->best[7][4].names[7] == "Sixteen letters!" && r->best[7][4].wave == 66 && r->place == kNoPlace);
    });
}
TEST(messages_with_values_out_of_range_are_refused) {
    // limit: the first value that is refused, and everything below it is fine
    auto limit = []<class M>(const char* name, M m, auto set, int first) {
        const int before = g_failures;
        set(m, first - 1);
        CHECK(sent(m));
        for (int bad : {first, 200}) {
            set(m, bad);
            CHECK(!sent(m));
        }
        if (g_failures != before) std::printf("    %s\n", name);
    };
    limit("watching", WatchMsg{}, [](auto& m, int v) { m.on = u8(v); }, 2);
    limit("team", SetTeamMsg{}, [](auto& m, int v) { m.team = u8(v); }, 2);
    limit("ready", SetReadyMsg{}, [](auto& m, int v) { m.ready = u8(v); }, kToLobby + 1);
    limit("rematch", VoteMsg{}, [](auto& m, int v) { m.rematch = u8(v); }, 2);
    limit("number of bots", BotVoteMsg{}, [](auto& m, int v) { m.choice.bots = u8(v); }, kMaxPlayers);
    limit("strength of the bots", BotVoteMsg{}, [](auto& m, int v) { m.choice.level = BotLevel(v); }, int(BotLevel::Count));
    limit("group of the bots", BotVoteMsg{}, [](auto& m, int v) { m.group = BotGroup(v); }, int(BotGroup::Count));
    for (size_t g = 0; g < kBotGroups; ++g) {
        limit("voted bots", RosterMsg{}, [g](auto& m, int v) { m.players.resize(1), m.players[0].botVotes[g].bots = u8(v); }, kMaxPlayers);
        limit("voted strength", RosterMsg{}, [g](auto& m, int v) { m.players.resize(1), m.players[0].botVotes[g].level = BotLevel(v); }, int(BotLevel::Count));
        limit("bots of a group", RosterMsg{}, [g](auto& m, int v) { m.bots[g].bots = u8(v); }, kMaxPlayers);
        limit("their strength", RosterMsg{}, [g](auto& m, int v) { m.bots[g].level = BotLevel(v); }, int(BotLevel::Count));
    }
    limit("whom to kick", KickMsg{}, [](auto& m, int v) { m.slot = u8(v); }, kMaxPlayers);
    limit("who watches", KickMsg{}, [](auto& m, int v) { m.slot = u8(v); }, kFirstWatcher + kMaxWatchers);
    limit("places to watch", RosterMsg{}, [](auto& m, int v) { m.watchPlaces = u8(v); }, kMaxWatchers + 1);
    limit("a wizard among those who watch", RosterMsg{}, [](auto& m, int v) { m.watchers.resize(1), m.watchers[0].slot = u8(v ? 0 : kFirstWatcher); }, 1);
    limit("somebody who watches among the players", RosterMsg{}, [](auto& m, int v) { m.players.resize(1), m.players[0].slot = u8(v ? kFirstWatcher : 0); }, 1);
    limit("signal", SignalMsg{}, [](auto& m, int v) { m.kind = Signal(v); }, int(Signal::Count));
    limit("who signals", SignalMsg{}, [](auto& m, int v) { m.slot = u8(v); }, kMaxPlayers);
    limit("time to come back", WelcomeMsg{}, [](auto& m, int v) { m.reconnectSeconds = u16(v == 200 ? 0xffff : v); }, kMaxReconnectSeconds + 1);
    limit("mode of a match", MatchStartMsg{}, [](auto& m, int v) { m.mode = Mode(v); }, kModeCount);
    limit("who gets an award", AwardsMsg{}, [](auto& m, int v) { m.awards = {{u8(v), AwardKind::Pushy, 1}}; }, kMaxPlayers);
    limit("award", AwardsMsg{}, [](auto& m, int v) { m.awards = {{0, AwardKind(v), 1}}; }, int(AwardKind::Count));
    limit("size of a group", RecordsMsg{}, [](auto& m, int v) { m.wizards = u8(v); }, kMaxPlayers + 1);
    limit("who holds a point", SnapshotMsg{}, [](auto& m, int v) { m.points.resize(1), m.points[0].owner = u8(v); }, 2);
    limit("who is hit", EventsMsg{}, [](auto& m, int v) { m.events.resize(1), m.events[0].actor = u8(v); }, kMaxActors);
    auto look = [&](const char* name, auto m, auto set) { // 0 = did not choose
        set(m, 0);
        CHECK(sent(m));
        limit(name, m, [&](auto& x, int v) { set(x, v == 200 ? 0xffff : v); }, kLookCodes + 1);
    };
    look("look in a Hello", HelloMsg{}, [](auto& m, int v) { m.look = u16(v); });
    look("look with the magicks", MagicksMsg{}, [](auto& m, int v) { m.look = u16(v); });
    look("look in the lobby", RosterMsg{}, [](auto& m, int v) { m.players.resize(1), m.players[0].look = u16(v); });
    SnapshotMsg s;
    s.points.resize(1);
    std::vector<u8> point = encode(s);
    point.back() = 9; // "contested" is yes or no
    CHECK(!read<SnapshotMsg>(point));
    std::vector<u8> training = encode(TrainingMsg{}); // every value has a limit
    for (size_t i = 1; i < training.size(); ++i) {
        auto bad = training;
        bad[i] = 9;
        CHECK(!read<TrainingMsg>(bad));
    }
}
