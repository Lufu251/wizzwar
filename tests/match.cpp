#include "match.hpp"
#include "test.hpp"
using namespace wz;

static void run(Match& m, float seconds) {
    for (int i = 0; i < int(seconds * kTickRate) && !m.finished(); ++i) m.tick();
}
static void slay(Match& m, u8 victim, u8 killer) {
    m.world.actors[victim].protect = 0;
    m.world.damage(victim, killer, 9999);
}

TEST(team_deathmatch_scores_respawns_and_ends) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::TeamDeathmatch, {3, 0, 0}, {{0, 0}, {1, 0}, {2, 1}}, 1);
    slay(m, 2, 0);
    CHECK(m.world.actors[2].core.alive); // nobody can be hurt during the countdown
    run(m, testData().countdown + 0.1f);
    CHECK(m.phase == Phase::Playing);
    slay(m, 2, 0);
    m.tick();
    CHECK(m.teamScore[0] == 1 && m.teamScore[1] == 0 && m.stats[0].kills == 1 && m.stats[2].deaths == 1);
    slay(m, 1, 0); // team kill
    m.tick();
    CHECK(m.teamScore[0] == 0 && m.stats[0].kills == 1);
    run(m, testData().tdm.respawnDelay - 0.5f);
    CHECK(!m.world.actors[2].core.alive);
    run(m, 1);
    CHECK(m.world.actors[2].core.alive && m.world.actors[1].core.alive);
    for (int i = 0; i < 3; ++i) {
        slay(m, 2, 0);
        run(m, testData().tdm.respawnDelay + 0.2f);
    }
    CHECK(m.phase == Phase::MatchEnd && m.winner == 0);
    run(m, testData().matchEndDelay + 0.1f);
    CHECK(m.finished());
}
TEST(team_deathmatch_time_limit) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::TeamDeathmatch, {0, 20, 0}, {{0, 0}, {1, 1}}, 1);
    run(m, testData().countdown + 0.1f);
    slay(m, 0, 1);
    run(m, 20);
    CHECK(m.phase == Phase::MatchEnd && m.winner == 1);
}
TEST(suicide_credits_the_last_attacker) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::TeamDeathmatch, {}, {{0, 0}, {1, 1}}, 1);
    run(m, testData().countdown + 0.1f);
    m.world.actors[0].protect = 0;
    m.world.damage(0, 1, 5);
    slay(m, 0, 0);
    m.tick();
    CHECK(m.teamScore[1] == 1);
    run(m, testData().tdm.respawnDelay + 0.2f);
    slay(m, 0, 0); // nobody else involved
    m.tick();
    CHECK(m.teamScore[1] == 1 && m.teamScore[0] == 0);
}
TEST(last_wizard_standing_rounds) {
    Match m(testData(), loadMap("pumpkin_hollow"), Mode::LastWizardStanding, {0, 0, 2}, {{0, 0}, {1, 0}, {2, 1}}, 1);
    run(m, testData().countdown + 0.1f);
    slay(m, 1, 0);
    run(m, 10);
    CHECK(!m.world.actors[1].core.alive); // no respawn within the round
    CHECK(m.phase == Phase::Playing);
    slay(m, 2, 0);
    m.tick();
    CHECK(m.phase == Phase::RoundEnd && m.winner == 0 && m.stats[0].score == 1);
    run(m, testData().lws.roundEndDelay + 0.1f);
    CHECK(m.round == 2 && m.world.actors[1].core.alive);
    m.addPlayer(3, 0);
    run(m, testData().countdown + 0.1f);
    m.addPlayer(4, 1);
    CHECK(!m.world.actors[4].core.alive); // too late for this round
    for (u8 v : {1, 2, 3}) slay(m, v, 0);
    run(m, testData().lws.roundEndDelay + 0.1f);
    CHECK(m.phase == Phase::MatchEnd && m.winner == 0);
}
TEST(shrinking_circle_forces_a_result) {
    Match m(testData(), loadMap("pumpkin_hollow"), Mode::LastWizardStanding, {}, {{0, 0}, {1, 1}}, 1);
    run(m, testData().countdown + testData().lws.shrinkStart - 1);
    CHECK(m.phase == Phase::Playing && m.safeRadius == m.arena.safeRadius);
    run(m, testData().lws.shrinkDuration / 2);
    CHECK(m.safeRadius < m.arena.safeRadius);
    run(m, testData().lws.shrinkDuration + 60);
    CHECK(m.round > 1 || m.phase == Phase::RoundEnd);
}
TEST(sandbox_has_dummies_that_come_back) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::Sandbox, {}, {{0, 0}}, 1);
    m.tick();
    CHECK(m.phase == Phase::Playing);
    u8 d = kMaxPlayers;
    CHECK(m.world.actors[d].dummy);
    slay(m, d, 0);
    m.tick();
    CHECK(!m.world.actors[d].core.alive);
    run(m, testData().sandbox.dummyRespawnDelay + 0.1f);
    CHECK(m.world.actors[d].core.alive);
}
TEST(match_ends_when_a_side_is_empty) {
    Match m(testData(), loadMap("sunken_courtyard"), Mode::TeamDeathmatch, {}, {{0, 0}, {1, 1}}, 1);
    run(m, 5);
    m.removePlayer(1);
    m.tick();
    CHECK(m.phase == Phase::MatchEnd);
    m.removePlayer(0);
    m.tick();
    CHECK(m.finished());
}

TEST(sandbox_player_starts_next_to_the_dummies) {
    for (const char* map : {"sunken_courtyard", "pumpkin_hollow"}) {
        Match m(testData(), loadMap(map), Mode::Sandbox, {}, {{0, 0}}, 1);
        float nearest = 1000;
        for (const Actor& a : m.world.actors)
            if (a.used && a.dummy) nearest = std::min(nearest, glm::length(a.core.pos - m.world.actors[0].core.pos));
        CHECK(nearest > 2 && nearest < 10);
    }
}

TEST(team_kill_by_a_reflected_beam_is_not_punished) {
    Arena arena;
    arena.half = {30, 30};
    arena.teamSpawns[0] = arena.teamSpawns[1] = arena.ffaSpawns = {{{0, 0}, 0}, {{10, 0}, 0}, {{0, 10}, 0}};
    for (bool reflected : {false, true}) {
        Match m(testData(), arena, Mode::TeamDeathmatch, {}, {{0, 0}, {1, 0}, {2, 1}}, 1);
        while (m.phase != Phase::Playing) m.tick();
        m.world.deaths.push_back({1, 0, reflected});
        m.tick();
        CHECK(m.teamScore[0] == (reflected ? 0 : -testData().tdm.teamKillPenalty));
        CHECK(m.stats[0].kills == 0 && m.stats[1].deaths == 1);
    }
}

// ---------------------------------------------------------------- leaving and coming back

struct Duel { // two teams of two, or four single wizards, right after the countdown
    Match m;
    explicit Duel(Mode mode = Mode::TeamDeathmatch, std::vector<Match::Entrant> players = {{0, 0}, {1, 0}, {2, 1}, {3, 1}})
        : m(testData(), loadMap("sunken_courtyard"), mode, {}, players, 1) {
        while (m.phase != Phase::Playing) m.tick();
        for (Actor& a : m.world.actors) a.protect = 0;
    }
    int deaths() { return int(std::count_if(m.world.events.begin(), m.world.events.end(), [](const GameEvent& e) { return e.type == EventType::Death; })); }
};
TEST(leaving_after_an_enemy_hit_is_exactly_one_kill) {
    for (bool lost : {false, true}) {
        Duel d;
        d.m.world.damage(0, 2, 10);
        run(d.m, 2);
        lost ? d.m.leaveField(0) : d.m.removePlayer(0);
        CHECK(d.m.teamScore[1] == 1 && d.m.teamScore[0] == 0 && d.m.stats[2].kills == 1 && d.deaths() == 1);
        CHECK(d.m.stats[0].deaths == (lost ? 1 : 0)); // who gives up the place has no score left
        CHECK(d.m.world.actors[0].used && !d.m.world.actors[0].core.alive); // everyone can see it
        run(d.m, World::kBodyStays + 0.1f);
        CHECK(!d.m.world.actors[0].used);
        run(d.m, 10);
        d.m.removePlayer(0); // the time runs out
        d.m.tick();
        CHECK(d.m.teamScore[1] == 1 && d.m.stats[2].kills == 1 && d.deaths() == 1);
    }
}
TEST(leaving_without_a_fresh_enemy_hit_is_no_kill) {
    auto check = [](Duel& d) {
        d.m.world.events.clear();
        d.m.leaveField(0);
        CHECK(d.m.teamScore[0] == 0 && d.m.teamScore[1] == 0 && d.m.stats[0].deaths == 0 && d.deaths() == 0 && !d.m.world.actors[0].used);
        for (const PlayerStats& s : d.m.stats) CHECK(s.kills == 0);
    };
    { Duel d; check(d); } // nobody hit them
    { Duel d; d.m.world.damage(0, 1, 10); check(d); } // a teammate
    { Duel d; d.m.world.damage(0, 0, 10); check(d); } // themselves
    { Duel d; d.m.world.damage(0, 2, 10); run(d.m, testData().wizard.killCreditTime + 0.1f); check(d); } // too long ago
    { Duel d; d.m.world.damage(0, 2, 10); d.m.removePlayer(2); check(d); } // the enemy is gone too
    // Already dead: that kill was counted
    Duel d;
    slay(d.m, 0, 2);
    d.m.tick();
    d.m.leaveField(0);
    CHECK(d.m.teamScore[1] == 1 && d.m.stats[2].kills == 1 && d.m.stats[0].deaths == 1 && d.deaths() == 1);
    // Outside of the fight
    Match m(testData(), loadMap("sunken_courtyard"), Mode::TeamDeathmatch, {}, {{0, 0}, {1, 1}, {2, 0}}, 1);
    m.world.actors[0].lastEnemy = 1;
    m.world.actors[0].lastEnemyAge = 0;
    m.leaveField(0);
    CHECK(m.phase == Phase::Countdown && m.teamScore[1] == 0 && m.stats[1].kills == 0);
}
TEST(a_teammate_does_not_wipe_out_the_enemys_hit) {
    Duel d;
    d.m.world.damage(0, 2, 10);
    run(d.m, 1);
    d.m.world.damage(0, 1, 10);
    d.m.leaveField(0);
    CHECK(d.m.teamScore[1] == 1 && d.m.teamScore[0] == 0 && d.m.stats[2].kills == 1 && d.m.stats[1].kills == 0);
}
TEST(leaving_is_a_kill_in_the_other_modes_too) {
    Duel l(Mode::LastWizardStanding);
    l.m.world.damage(0, 1, 10); // here everyone is an enemy
    l.m.leaveField(0);
    CHECK(l.m.stats[1].kills == 1 && l.m.stats[0].deaths == 1);
    Duel c(Mode::Capture);
    c.m.world.damage(0, 2, 10);
    c.m.removePlayer(0);
    CHECK(c.m.stats[2].kills == 1);
}
TEST(a_reserved_place_keeps_score_and_team_and_the_match_going) {
    Duel d(Mode::TeamDeathmatch, {{0, 0}, {1, 1}});
    slay(d.m, 1, 0);
    d.m.tick();
    d.m.leaveField(0);
    CHECK(d.m.isReserved(0) && !d.m.world.actors[0].used);
    run(d.m, 20);
    CHECK(d.m.phase == Phase::Playing && d.m.stats[0].kills == 1 && d.m.teamScore[0] == 1); // nobody on the blue team right now
    d.m.returnPlayer(0);
    CHECK(!d.m.isReserved(0) && d.m.stats[0].kills == 1 && d.m.world.actors[0].team == 0);
    CHECK(!d.m.world.actors[0].core.alive); // waits like everyone else, however long they were away
    run(d.m, testData().tdm.respawnDelay - 0.2f);
    CHECK(!d.m.world.actors[0].core.alive);
    run(d.m, 0.4f);
    CHECK(d.m.world.actors[0].core.alive);
    d.m.leaveField(0);
    run(d.m, 5);
    d.m.removePlayer(0); // the time has run out
    d.m.tick();
    CHECK(d.m.phase == Phase::MatchEnd && !d.m.isReserved(0) && d.m.stats[0].kills == 0);
}
TEST(a_match_without_anybody_connected_ends_at_once) {
    for (Mode mode : {Mode::TeamDeathmatch, Mode::Capture, Mode::LastWizardStanding}) {
        Duel d(mode, {{0, 0}, {1, 1}});
        d.m.world.damage(0, 1, 10); // leaves a body, which is not a player
        d.m.leaveField(0);
        d.m.tick();
        CHECK(!d.m.finished());
        d.m.leaveField(1);
        d.m.tick();
        CHECK(d.m.finished());
    }
}
TEST(returning_never_heals_or_shortens_the_wait) {
    Duel d;
    slay(d.m, 0, 2);
    run(d.m, testData().tdm.respawnDelay - 0.5f); // almost back
    d.m.leaveField(0);
    d.m.returnPlayer(0);
    run(d.m, testData().tdm.respawnDelay - 0.2f);
    CHECK(!d.m.world.actors[0].core.alive);
    d.m.removePlayer(1); // the same for those who leave on purpose and join again
    d.m.addPlayer(1, 0);
    CHECK(!d.m.world.actors[1].core.alive);
    run(d.m, testData().tdm.respawnDelay + 0.2f);
    CHECK(d.m.world.actors[0].core.alive && d.m.world.actors[1].core.alive);
}
TEST(last_wizard_standing_waits_for_lost_players) {
    Duel d(Mode::LastWizardStanding, {{0, 0}, {1, 1}});
    d.m.leaveField(1);
    run(d.m, 0.1f);
    CHECK(d.m.phase == Phase::RoundEnd && d.m.stats[0].score == 1); // this round ends as always
    run(d.m, 40);
    CHECK(d.m.phase == Phase::RoundEnd && d.m.round == 1 && d.m.stats[0].score == 1); // but no further ones for free
    d.m.returnPlayer(1);
    run(d.m, 0.1f);
    CHECK(d.m.phase == Phase::Countdown && d.m.round == 2 && d.m.world.actors[1].core.alive);
    d.m.leaveField(1); // again, now during the countdown
    run(d.m, 20);
    CHECK(d.m.phase == Phase::Countdown);
    d.m.returnPlayer(1);
    run(d.m, testData().countdown + 0.1f);
    CHECK(d.m.phase == Phase::Playing && d.m.world.actors[0].core.alive && d.m.world.actors[1].core.alive);
    d.m.leaveField(1);
    run(d.m, 10);
    d.m.removePlayer(1);
    d.m.tick();
    CHECK(d.m.phase == Phase::MatchEnd && d.m.winner == 0);
}
TEST(last_wizard_standing_returns_in_the_next_round) {
    Duel d(Mode::LastWizardStanding, {{0, 0}, {1, 1}, {2, 0}});
    d.m.leaveField(1);
    run(d.m, 5);
    CHECK(d.m.phase == Phase::Playing); // two are left
    d.m.returnPlayer(1);
    run(d.m, 10);
    CHECK(!d.m.world.actors[1].core.alive);
    slay(d.m, 2, 0);
    run(d.m, testData().lws.roundEndDelay + 0.2f);
    CHECK(d.m.round == 2 && d.m.world.actors[1].core.alive);
}
