#include "stats.hpp"
#include <algorithm>

namespace wz {

SpellKey::SpellKey(const Cause& c) : way(c.way), magick(c.magick), elements(c.spell.e) { std::sort(elements.begin(), elements.end()); }

const char* wayName(Way w) {
    static constexpr const char* n[] = {"forward", "around", "self", "magick"};
    return n[size_t(w)];
}

std::string spellGroup(const SpellKey& k) {
    ElementSet s;
    for (Element e : k.elements)
        if (e != Element::None) s.add(e);
    const bool shield = s.has(Element::Shield);
    if (k.way == Way::Magick) return magickName(k.magick);
    if (k.way == Way::Self) return shield ? "Shield on oneself" : s.has(Element::Life) ? "On oneself" : "Burst"; // the same as around oneself
    if (shield) {
        static constexpr const char* n[] = {"Barrier", "Wall", "Storm wall", "Mines"};
        return n[size_t(shieldStructure(s))];
    }
    if (k.way == Way::Around) return "Burst";
    switch (forwardForm(s)) {
    case Form::Projectile: return s.has(Element::Earth) ? "Rock" : "Ice shards";
    case Form::Beam: return "Beam";
    case Form::Lightning: return "Lightning";
    default: return "Spray";
    }
}

u16 packCause(const Cause& c) { return c.id ? u16(0x8000 | int(c.way) << 8 | (int(c.magick) & 0xff)) : u16(0); }
SpellName unpackCause(u16 v, const ElementSet& elems) {
    if (!(v & 0x8000)) return {};
    SpellName s{Way(v >> 8 & 3), Magick(v & 0xff), elems, true};
    if (s.way == Way::Magick && int(s.magick) >= kMagickCount) return {};
    if (s.way != Way::Magick) s.magick = Magick::None;
    return s;
}
std::string spellTitle(const SpellName& s) {
    if (!s.known) return "";
    if (s.way == Way::Magick) return magickName(s.magick);
    if (s.elems.empty()) return "";
    if (s.elems.has(Element::Shield)) {
        static constexpr const char* mines[kElementCount] = {"Geyser mine", "Healing mine", "", "Freezing mine", "Lightning mine", "Arcane mine", "", "Fire mine", "Steam mine", ""};
        if (s.way == Way::Self) return "Shield on oneself";
        static constexpr const char* n[] = {"Barrier", "Wall", "Storm wall"};
        const StructureKind k = shieldStructure(s.elems);
        return k == StructureKind::Mine ? mines[size_t(mineElement(s.elems))] : n[size_t(k)];
    }
    if (s.way == Way::Self) return "Burst"; // strikes everyone close, like a cast around oneself
    Cause c;
    c.way = s.way;
    c.spell = s.elems;
    return spellGroup(SpellKey(c));
}

void MatchStats::join(u8 slot, u8 team, BotLevel bot) {
    if (slot >= kMaxPlayers) return;
    m_record[slot] = -1;
    if (players.size() >= 200) return; // somebody who keeps coming and going must not fill the memory
    m_record[slot] = int(players.size());
    PlayerRecord p;
    p.slot = slot;
    p.team = team;
    p.bot = bot;
    players.push_back(p);
}

void MatchStats::cast(const Cause& c) {
    ++spells[SpellKey(c)].casts;
    if (PlayerRecord* p = player(c.by)) ++p->casts, p->shields += c.way != Way::Magick && c.spell.has(Element::Shield);
}

void MatchStats::hit(const Cause& c, const Blow& b) {
    if (!c.id) return;
    if (m_struck.size() <= c.id) m_struck.resize(c.id + 64);
    if (m_struck[c.id] >> b.victim & 1) return;
    m_struck[c.id] |= u16(1u << b.victim);
    SpellStats& s = spells[SpellKey(c)];
    PlayerRecord* p = player(b.by);
    if (b.by == b.victim) ++s.selfHits;
    else if (b.friends) {
        ++s.friendHits;
        if (p) ++p->friendHits;
    } else {
        ++s.hits;
        if (p) ++p->hits;
    }
}

void MatchStats::damage(const Cause& c, const Blow& b, float amount) {
    if (!c.id) return;
    SpellStats& s = spells[SpellKey(c)];
    PlayerRecord* p = player(b.by);
    if (b.by == b.victim) s.selfDamage += amount;
    else if (b.friends) {
        s.friendDamage += amount;
        if (p) p->friendDamage += amount;
    } else {
        s.damage += amount;
        if (p) p->damage += amount, p->damageBy[SpellKey(c)] += amount;
    }
    if (PlayerRecord* m = player(c.mirror); m && !b.friendsOfMirror) m->reflectedDamage += amount;
}

void MatchStats::kill(const Cause& c, const Blow& b, bool fell) {
    const bool self = b.by == b.victim || b.by == kNoActor;
    if (PlayerRecord* v = player(b.victim)) {
        ++v->deaths;
        v->selfKills += self;
        v->falls += self && fell;
    }
    if (PlayerRecord* p = player(b.by); p && !self) {
        if (b.friends) ++p->friendKills;
        else ++p->kills, p->pushed += fell;
    }
    if (!c.id) return;
    SpellStats& s = spells[SpellKey(c)];
    ++(self ? s.selfKills : b.friends ? s.friendKills : s.kills);
    s.reflectedKills += c.mirror != kNoActor;
    if (PlayerRecord* m = player(c.mirror); m && !b.friendsOfMirror) ++m->reflectedKills;
}

} // namespace wz
