#include "conductor.hpp"

namespace wz {

static int standing(const WorldView& v) {
    return int(std::count_if(v.actors.begin(), v.actors.end(), [](const ActorState& a) { return a.id < kMaxPlayers && (a.status & StAlive); }));
}

Conductor::Stage Conductor::stage(const Session& s) {
    Stage r;
    r.mode = s.matchInfo.mode;
    r.goal = r.mode == Mode::LastWizardStanding ? s.matchInfo.roundsToWin : r.mode == Mode::Capture ? s.matchInfo.scoreToWin : s.matchInfo.killsToWin;
    r.safeRadius = s.arena ? s.arena->safeRadius : 0;
    r.waves = s.gd ? int(s.gd->night.waves.size()) : 0;
    r.match = s.matchCounter;
    r.slot = s.slot;
    if (const RosterEntry* me = s.player(s.slot)) r.team = me->team;
    for (const RosterEntry& p : s.roster.players)
        if (p.playing) r.best = std::max(r.best, int(p.score));
    return r;
}

bool Conductor::decided(const WorldView& v, const Stage& s) {
    if (v.phase == Phase::MatchEnd) return true;
    return v.phase == Phase::RoundEnd && v.winner != kNoActor && s.goal > 0 && s.best >= s.goal; // the last round
}
bool Conductor::won(const WorldView& v, const Stage& s) { return v.winner == kNoActor || v.winner == (hasFriends(s.mode) ? s.team : s.slot); }

int Conductor::tension(const WorldView& v, const Stage& s) const {
    if (v.phase != Phase::Playing || s.mode == Mode::Sandbox) return 0;
    if (isNight(s.mode)) return (s.waves > 0 && v.round >= s.waves - 1) || (standing(v) == 1 && m_started > 1) ? 2 : 1; // the last waves, or everything depends on one
    if (s.mode == Mode::LastWizardStanding) {
        const int n = standing(v);
        if (v.safeRadius < s.safeRadius * 0.995f || (n <= 2 && m_started > 2)) return 2; // the circle closes, or a duel is left
        return m_started <= 2 || n * 3 <= m_started * 2 || (s.goal > 1 && s.best >= s.goal - 1) ? 1 : 0;
    }
    const float done = s.goal > 0 ? float(std::max(v.teamScore[0], v.teamScore[1])) / float(s.goal) : 0;
    if (done >= 0.85f || v.timer <= 30) return 2;
    return done >= 0.2f || v.timer <= m_longest * 0.75f ? 1 : 0;
}

Conductor::Choice Conductor::menu() {
    m_match = -1;
    return {Tune::Calm, 0};
}

Conductor::Choice Conductor::match(const WorldView& v, const Stage& s) {
    if (decided(v, s)) return {won(v, s) ? Tune::Won : Tune::Lost, 0};
    if (m_match != s.match || ((s.mode == Mode::LastWizardStanding || isNight(s.mode)) && m_round != v.round)) { // every round begins quietly
        m_match = s.match;
        m_round = v.round;
        m_level = m_started = 0;
        m_boss = false;
        m_longest = 0;
    }
    if (v.phase == Phase::Countdown || v.phase == Phase::Playing) m_started = std::max(m_started, standing(v));
    if (v.phase == Phase::Playing) m_longest = std::max(m_longest, v.timer);
    if (isNight(s.mode)) {
        if (v.phase != Phase::Playing) return {Tune::Night, 0}; // time to breathe
        m_level = std::max(m_level, tension(v, s));
        for (const ActorState& a : v.actors)
            if (a.foe == Foe::Lich && (a.status & StAlive)) {
                m_level = std::max(m_level, a.state & (FoePhase2 | FoePhase3) ? 2 : 1);
                if (!m_boss) m_level = 1; // it has only just come
                m_boss = true;
            }
        return {m_boss ? Tune::Lich : Tune::Night, m_level};
    }
    m_level = std::max(m_level, tension(v, s)); // never back: a team kill may cost a point, but no excitement
    return {Tune::Match, m_level};
}

} // namespace wz
