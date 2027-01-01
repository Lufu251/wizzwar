#include "protocol.hpp"

namespace wz {

std::string cleanName(const std::string& s, size_t most) {
    std::string r;
    for (size_t i = 0; i < s.size();) {
        u8 c = u8(s[i]);
        // Keep whole, well-formed UTF-8 sequences; drop control characters and stray bytes.
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 0;
        bool good = len > 0 && i + len <= s.size() && c >= 0x20 && c != 0x7f;
        for (size_t k = 1; good && k < len; ++k) good = (u8(s[i + k]) & 0xC0) == 0x80;
        if (!good) { ++i; continue; }
        if (r.size() + len > most) break;
        r.append(s, i, len);
        i += len;
    }
    while (!r.empty() && r.back() == ' ') r.pop_back();
    while (!r.empty() && r.front() == ' ') r.erase(r.begin());
    return r.empty() ? "Wizard" : r;
}

SnapshotMsg makeSnapshot(const Match& m, u8 matchId) {
    SnapshotMsg s;
    s.matchId = matchId;
    s.tick = m.world.tick;
    s.phase = m.phase;
    s.timer = m.timer;
    s.safeRadius = m.safeRadius;
    s.round = u8(std::min(m.round, 255));
    s.winner = m.winner;
    s.foesLeft = u8(std::min(m.foesLeft, 255));
    s.twist = m.twist();
    s.group = u8(m.group);
    s.felled = u16(std::min(m.felled, 65535));
    for (int i = 0; i < 2; ++i) s.teamScore[i] = i16(m.teamScore[i]);
    s.points = m.points;
    for (u8 i = 0; i < kMaxActors; ++i) {
        const Actor& a = m.world.actors[i];
        if (!a.used) continue;
        ActorState o;
        o.id = i;
        o.status = u8((a.wet > 0 ? StWet : 0) | (a.burn > 0 ? StBurning : 0) | (a.core.chill > 0 ? StChilled : 0) | (a.core.freeze > 0 ? StFrozen : 0) |
                      (a.core.haste > 0 ? StHaste : 0) | (a.protect > 0 ? StProtected : 0) | (a.core.alive ? StAlive : 0) | (a.dummy && !a.rival ? StDummy : 0));
        o.pos = a.core.pos;
        o.facing = a.core.facing;
        o.health = a.health;
        o.queue = a.core.queue;
        o.spell = a.core.spell;
        o.cast = a.core.cast;
        o.castTime = a.core.castTime;
        o.frost = u8(std::ceil(glm::clamp(a.frost, 0.f, 1.f) * 255));
        o.resistMask = u16(a.resistMask | (a.regenTime > 0 ? 1u << int(Element::Life) : 0u));
        o.foe = a.foe;
        if (a.foe != Foe::None) o.most = m.world.maxHealth(i), o.state = a.state, o.aspect = a.aspect;
        s.actors.push_back(o);
    }
    for (const Projectile& p : m.world.projectiles) s.projectiles.push_back({p.id, p.owner, p.kind, p.spell, p.pos, p.vel, p.castSeq, p.index});
    for (const Structure& t : m.world.structures)
        s.structures.push_back({t.id, t.owner, t.kind, t.spell, t.box, t.health / m.gd.structure(t.kind).health, t.age, t.castSeq, t.index});
    return s;
}

void personalize(SnapshotMsg& s, const Match& m, u8 slot, u32 ackSeq) {
    if (isWatcher(slot)) {
        s.self = {};
        s.self.alive = false;
        s.ackSeq = 0;
        s.times = {};
        s.respawnIn = 0;
        return;
    }
    const Actor& a = m.world.actors[slot];
    s.self = a.core;
    s.ackSeq = ackSeq;
    s.times = {a.wet, a.burn, a.resistMask ? a.resistTime : 0, a.regenTime, a.protect};
    s.respawnIn = a.used && !a.core.alive && m.mode != Mode::LastWizardStanding && !isNight(m.mode) ? std::max(0.f, m.respawnDelay() - a.deadTime) : 0;
}

} // namespace wz
