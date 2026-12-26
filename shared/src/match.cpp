#include "match.hpp"
#include <numeric>

namespace wz {

void maskInput(InputCmd& in, Phase phase) {
    if (phase == Phase::Countdown || phase == Phase::MatchEnd) in.buttons &= BtnClear;
}

Match::Match(const GameData& g, const Arena& a, Mode m, const MatchLimits& lim, const std::vector<Entrant>& players, u32 seed)
    : gd(g), arena(a), mode(m), world(gd, arena, seed), m_rng(seed + 1) {
    killsToWin = lim.killsToWin > 0 ? lim.killsToWin : gd.tdm.killsToWin;
    timeLimit = lim.timeLimit > 0 ? lim.timeLimit : mode == Mode::Capture ? gd.capture.timeLimit : gd.tdm.timeLimit;
    scoreToWin = lim.scoreToWin > 0 ? lim.scoreToWin : arena.points.size() < 2 ? gd.capture.scoreToWinOnePoint : gd.capture.scoreToWin;
    world.capture = mode == Mode::Capture;
    if (mode == Mode::Capture) points.resize(arena.points.size());
    roundsToWin = lim.roundsToWin > 0 ? lim.roundsToWin : gd.lws.roundsToWin;
    world.teams = isTeamMode(mode);
    if (mode != Mode::Sandbox) world.stats = &record;
    record.points.resize(points.size());
    for (auto [slot, team, magicks] : players)
        if (world.addActor(team, false, slot, magicks) != kNoActor) record.join(slot, team);
    if (mode == Mode::Sandbox) {
        findDummyPlaces();
        TrainingOptions o;
        o.dummies = std::min(gd.sandbox.dummies, int(arena.dummySpawns.size()));
        setTraining(o);
    }
    startRound();
}

// Those of the map first. The rest are the free places closest to the player's start, away from each other and from any edge.
void Match::findDummyPlaces() {
    m_dummyPlaces = arena.dummySpawns;
    if (m_dummyPlaces.size() > kMaxDummies) m_dummyPlaces.resize(kMaxDummies);
    const vec2 start = arena.sandboxSpawns[0].pos;
    for (float apart : {3.f, 1.6f}) // closer together where there is little room
        for (float r = 5; r < 2 * arena.extent(); r += 1)
            for (int i = 0; i < 24 && m_dummyPlaces.size() < kMaxDummies; ++i) {
                vec2 p = start + dirFromAngle(2 * kPi * float(i) / 24) * r;
                if (arena.blocked(p, 1.2f) || arena.inWater(p) || !arena.lineOfSight(start, p)) continue;
                if (std::any_of(m_dummyPlaces.begin(), m_dummyPlaces.end(), [&](const Spawn& s) { return glm::length(s.pos - p) < apart; })) continue;
                m_dummyPlaces.push_back({p, angleOf(start - p)});
            }
}

void Match::setTraining(const TrainingOptions& o) {
    for (u8 i = 0; i < kMaxDummies; ++i) {
        u8 id = u8(kMaxPlayers + i);
        bool want = i < o.dummies && i < m_dummyPlaces.size();
        if (want && !world.actors[id].used && world.addActor(1, true, id) != kNoActor) respawn(id);
        else if (!want && world.actors[id].used) world.removeActor(id);
    }
    world.habits = {o.mode, o.spell};
    m_comeBack = o.comeBack;
    world.setCooldowns(o.cooldowns);
}

void Match::resetTraining(bool spells) {
    if (spells) world.clearSpells();
    for (u8 i = 0; i < kMaxActors; ++i) {
        if (!world.actors[i].used) continue;
        if (world.actors[i].dummy || !world.actors[i].core.alive) respawn(i);
        else world.refresh(i);
    }
}

int Match::playerCount() const {
    return int(std::count_if(world.actors.begin(), world.actors.end(), [](const Actor& a) { return a.used && !a.dummy && !a.left; }));
}
int Match::playersOnTeam(int team) const {
    return int(std::count_if(world.actors.begin(), world.actors.end(), [&](const Actor& a) { return a.used && !a.dummy && !a.left && a.team == team; })) +
           int(std::count_if(m_reserved.begin(), m_reserved.end(), [&](const Reserved& r) { return r.on && r.team == team; }));
}

void Match::startRound() {
    world.clearSpells();
    for (u8 i = 0; i < kMaxPlayers; ++i)
        if (world.actors[i].left) world.removeActor(i);
    phase = Phase::Countdown;
    timer = mode == Mode::Sandbox ? 0 : gd.countdown;
    world.friendlyPhase = true;
    roundTime = 0;
    winner = kNoActor;
    safeRadius = mode == Mode::LastWizardStanding ? arena.safeRadius : 0;

    // Hand out spawn points so nobody shares one.
    std::vector<Spawn> ffa = arena.ffaSpawns;
    std::shuffle(ffa.begin(), ffa.end(), m_rng);
    size_t nextTeam[2] = {0, 0}, nextFfa = 0;
    for (u8 i = 0; i < kMaxPlayers; ++i) {
        const Actor& a = world.actors[i];
        if (!a.used) continue;
        if (PlayerRecord* p = record.player(i)) p->life = 0;
        if (mode == Mode::LastWizardStanding) world.spawn(i, ffa[nextFfa++ % ffa.size()]);
        else {
            const auto& list = mode == Mode::Sandbox ? arena.sandboxSpawns : arena.teamSpawns[a.team & 1];
            world.spawn(i, list[nextTeam[a.team & 1]++ % list.size()]);
        }
    }
}

void Match::addPlayer(u8 slot, u8 team, MagickSet magicks) {
    stats[slot] = {};
    record.join(slot, team);
    enter(slot, team, magicks);
}

// Nobody gets into a running match quicker than those who wait for their respawn, or leaving would be a way around it.
// In Last Wizard Standing everyone waits for the next round.
void Match::enter(u8 slot, u8 team, MagickSet magicks) {
    m_reserved[slot] = {};
    world.removeActor(slot); // a body may still lie there
    if (world.addActor(team, false, slot, magicks) == kNoActor) return;
    if (phase == Phase::Countdown || mode == Mode::Sandbox) respawn(slot);
    else world.actors[slot].core.pos = pickSpawn(slot).pos; // what the camera shows until then
}

// Whoever was just hit by an enemy cannot escape by leaving: that is a kill. It counts at once, while the team is still known.
void Match::takeOff(u8 slot) {
    if (phase == Phase::Playing && world.leave(slot)) scoreDeaths();
    else world.removeActor(slot);
}

void Match::leaveField(u8 slot) {
    if (!world.actors[slot].used || world.actors[slot].left) return;
    m_reserved[slot] = {true, world.actors[slot].team, world.actors[slot].magicks};
    takeOff(slot);
}

void Match::returnPlayer(u8 slot) {
    if (m_reserved[slot].on) enter(slot, m_reserved[slot].team, m_reserved[slot].magicks);
}

void Match::removePlayer(u8 slot) {
    if (!world.actors[slot].left) takeOff(slot);
    m_reserved[slot] = {};
    stats[slot] = {};
    record.leave(slot);
}

void Match::applyInput(u8 slot, InputCmd in) {
    maskInput(in, phase);
    world.applyInput(slot, in);
}

Spawn Match::pickSpawn(u8 id) {
    const Actor& me = world.actors[id];
    const auto& list = mode == Mode::LastWizardStanding ? arena.ffaSpawns : mode == Mode::Sandbox ? arena.sandboxSpawns : arena.teamSpawns[me.team & 1];
    // Prefer the spawn whose nearest living wizard (enemies count double) is furthest away.
    const Spawn* best = &list[0];
    float bestScore = -1;
    for (const Spawn& s : list) {
        float nearest = 1000;
        for (u8 i = 0; i < kMaxActors; ++i) {
            const Actor& o = world.actors[i];
            if (i == id || !o.used || !o.core.alive) continue;
            float d = glm::length(o.core.pos - s.pos);
            nearest = std::min(nearest, o.team == me.team ? d * 2 : d);
        }
        if (nearest > bestScore) {
            bestScore = nearest;
            best = &s;
        }
    }
    return *best;
}

void Match::respawn(u8 id) {
    if (world.actors[id].dummy) world.spawn(id, m_dummyPlaces[size_t(id - kMaxPlayers)]);
    else world.spawn(id, pickSpawn(id));
}

void Match::scoreDeaths() {
    for (const auto& [victim, killer, reflected, fell, cause] : world.deaths) {
        Actor& v = world.actors[victim];
        ++stats[victim].deaths;
        if (world.stats) {
            auto friends = [&](u8 id) { return id == victim || (id < kMaxActors && isTeamMode(mode) && world.actors[id].team == v.team); };
            record.kill(cause, {killer, victim, friends(killer), friends(cause.mirror)}, fell);
        }
        if (killer == kNoActor || killer == victim || !world.actors[killer].used) continue;
        bool teamKill = isTeamMode(mode) && world.actors[killer].team == v.team;
        if (teamKill && reflected) continue; // nobody aims around that many corners
        if (teamKill) teamScore[v.team & 1] -= mode == Mode::TeamDeathmatch ? gd.tdm.teamKillPenalty : 0;
        else {
            ++stats[killer].kills;
            if (mode == Mode::TeamDeathmatch) ++teamScore[world.actors[killer].team & 1];
        }
    }
    world.deaths.clear();
}

void Match::stepPoints() {
    const auto& c = gd.capture;
    for (size_t i = 0; i < points.size(); ++i) {
        PointState& p = points[i];
        int in[2] = {0, 0};
        for (u8 k = 0; k < kMaxPlayers; ++k) {
            const Actor& a = world.actors[k];
            if (a.used && a.core.alive && a.core.freeze <= 0 && a.protect <= 0 && glm::length(a.core.pos - arena.points[i]) < c.radius) {
                ++in[a.team & 1];
                if (PlayerRecord* r = record.player(k)) r->onPoint += kDt;
            }
        }
        p.contested = in[0] && in[1];
        if (p.contested) record.points[i].contested += kDt;
        auto event = [&](EventType t, u8 team) {
            GameEvent e;
            e.type = t;
            e.tick = world.tick;
            e.pos = arena.points[i];
            e.value = u16(i);
            e.flags = team;
            world.events.push_back(e);
        };
        if (!p.contested && (in[0] || in[1])) {
            u8 team = in[1] ? 1 : 0;
            float side = team ? 1.f : -1.f, step = kDt / (in[team] > 1 ? c.timeTogether : c.time);
            if (p.owner != kNoActor && p.owner != team) { // first it becomes neutral
                p.hold += side * step * c.neutralizeScale;
                if (p.hold * side >= 0) {
                    p.hold = 0;
                    event(EventType::PointLost, p.owner);
                    p.owner = kNoActor;
                }
            } else {
                p.hold += side * step;
                if (p.hold * side >= 1) {
                    p.hold = side;
                    if (p.owner != team) {
                        event(EventType::PointTaken, team);
                        ++record.points[i].taken[team];
                    }
                    p.owner = team;
                }
            }
        } else if (!p.contested) { // nobody there: back to where it belongs
            float home = p.owner == kNoActor ? 0.f : p.owner ? 1.f : -1.f, step = kDt / c.decayTime;
            p.hold += glm::clamp(home - p.hold, -step, step);
        }
        if (p.owner != kNoActor) m_held[p.owner] += kDt, record.points[i].held[p.owner] += kDt;
    }
    for (int t = 0; t < 2; ++t) teamScore[t] = int(m_held[t] + 0.001f);
}

float Match::respawnDelay() const { return mode == Mode::Sandbox ? gd.sandbox.respawnDelay : mode == Mode::Capture ? gd.capture.respawnDelay : gd.tdm.respawnDelay; }

void Match::countTime() {
    record.seconds += kDt;
    for (u8 i = 0; i < kMaxPlayers; ++i) {
        PlayerRecord* p = record.player(i);
        const Actor& a = world.actors[i];
        if (!p || !a.used || a.left) continue;
        p->seconds += kDt;
        p->life = a.core.alive ? p->life + kDt : 0;
        p->longestLife = std::max(p->longestLife, p->life);
    }
}

void Match::endMatch(MatchEnd why) {
    phase = Phase::MatchEnd;
    record.end = why;
    timer = gd.matchEndDelay;
    world.friendlyPhase = true;
    winner = kNoActor;
    if (isTeamMode(mode)) {
        if (teamScore[0] != teamScore[1]) winner = teamScore[0] > teamScore[1] ? 0 : 1;
    } else {
        int best = 0;
        for (u8 i = 0; i < kMaxPlayers; ++i)
            if (((world.actors[i].used && !world.actors[i].left) || isReserved(i)) && stats[i].score > best) {
                best = stats[i].score;
                winner = i;
            }
        // Only possible when players left early
        if (winner != kNoActor && std::count_if(stats.begin(), stats.end(), [&](auto& s) { return s.score == best; }) > 1) winner = kNoActor;
    }
}

void Match::tick() {
    if (m_finished) return;
    world.step();
    if (phase == Phase::Playing) scoreDeaths();
    else world.deaths.clear();

    if (playerCount() == 0) {
        m_finished = true;
        if (record.end == MatchEnd::None) record.end = MatchEnd::PlayersLeft;
        return;
    }
    bool emptySide = isTeamMode(mode) && (playersOnTeam(0) == 0 || playersOnTeam(1) == 0);
    bool tooFew = mode == Mode::LastWizardStanding && playerCount() + reservedCount() < 2;
    bool waiting = mode == Mode::LastWizardStanding && playerCount() < 2; // nobody wins rounds alone while the others may still come back
    if ((emptySide || tooFew) && phase != Phase::MatchEnd) endMatch(MatchEnd::PlayersLeft);

    switch (phase) {
    case Phase::Countdown:
        if (waiting) {
            timer = gd.countdown;
            break;
        }
        if ((timer -= kDt) <= 0) {
            phase = Phase::Playing;
            world.friendlyPhase = false;
            timer = isTeamMode(mode) ? timeLimit : gd.lws.shrinkStart;
        }
        break;

    case Phase::Playing: {
        roundTime += kDt;
        if (world.stats) countTime();
        timer = std::max(0.f, timer - kDt);
        if (mode != Mode::LastWizardStanding) {
            for (u8 i = 0; i < kMaxActors; ++i) {
                const Actor& a = world.actors[i];
                if (!a.used || a.left || a.core.alive || (a.dummy && !m_comeBack)) continue;
                float delay = a.dummy ? gd.sandbox.dummyRespawnDelay : respawnDelay();
                if (a.deadTime >= delay) respawn(i);
            }
            if (mode == Mode::TeamDeathmatch && (timer <= 0 || teamScore[0] >= killsToWin || teamScore[1] >= killsToWin)) endMatch(teamScore[0] >= killsToWin || teamScore[1] >= killsToWin ? MatchEnd::Score : MatchEnd::Time);
            if (mode == Mode::Capture) {
                stepPoints();
                if (timer <= 0 || teamScore[0] >= scoreToWin || teamScore[1] >= scoreToWin) endMatch(teamScore[0] >= scoreToWin || teamScore[1] >= scoreToWin ? MatchEnd::Score : MatchEnd::Time);
            }
            break;
        }
        // Last Wizard Standing
        float s = glm::clamp((roundTime - gd.lws.shrinkStart) / gd.lws.shrinkDuration, 0.f, 1.f);
        safeRadius = glm::mix(arena.safeRadius, gd.lws.shrinkEndRadius, s);
        float dps = gd.lws.outsideDps + gd.lws.outsideGrowth * std::max(0.f, roundTime - gd.lws.shrinkStart - gd.lws.shrinkDuration);
        for (u8 i = 0; i < kMaxPlayers; ++i)
            if (world.actors[i].used && glm::length(world.actors[i].core.pos - arena.safeCenter(safeRadius, round)) > safeRadius) world.damage(i, kNoActor, dps * kDt);
        scoreDeaths();

        int alive = 0;
        u8 last = kNoActor;
        for (u8 i = 0; i < kMaxPlayers; ++i)
            if (world.actors[i].used && world.actors[i].core.alive) {
                ++alive;
                last = i;
            }
        if (alive <= 1) {
            winner = last;
            if (last != kNoActor) ++stats[last].score;
            phase = Phase::RoundEnd;
            timer = gd.lws.roundEndDelay;
            world.friendlyPhase = true;
        }
        break;
    }

    case Phase::RoundEnd:
        if ((timer = std::max(0.f, timer - kDt)) <= 0) {
            if (winner != kNoActor && stats[winner].score >= roundsToWin) endMatch(MatchEnd::Score);
            else if (!waiting) {
                ++round;
                startRound();
            }
        }
        break;

    case Phase::MatchEnd:
        if ((timer -= kDt) <= 0) m_finished = true;
        break;
    default: break;
    }
}

} // namespace wz
