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
