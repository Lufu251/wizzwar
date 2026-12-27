// What really happened in a match: who cast what, whom it struck and what came of it. Only counts, never changes a result.
// The awards after a match and the files for balancing both read it.
#pragma once
#include "elements.hpp"
#include <map>
#include <string>
#include <vector>

namespace wz {

enum class Way : u8 { Forward, Around, Self, Magick }; // how a spell was cast

// The cast that something in the world comes from: a rock in the air, a burning wizard, a mine
struct Cause {
    u32 id = 0; // counts up during a match, 0 = no spell: the shrinking circle, a fall
    u8 by = kNoActor;
    Way way{};
    Magick magick = Magick::None;
    ElementSet spell;
    u8 mirror = kNoActor; // a beam: whose barrier it came off last
};

struct SpellKey { // the same mix in any order is the same spell
    Way way{};
    Magick magick = Magick::None;
    std::array<Element, kQueueSize> elements{Element::None, Element::None, Element::None}; // sorted
    SpellKey() = default;
    explicit SpellKey(const Cause& c);
    auto operator<=>(const SpellKey&) const = default;
};
const char* wayName(Way w);

// What a cause looks like on the wire: the way and the magick in one number, the elements next to it. 0 = no spell at all
u16 packCause(const Cause& c);
struct SpellName { // for the players: "Beam", "Fire mines", "Meteor Storm"
    Way way{};
    Magick magick = Magick::None;
    ElementSet elems;
    bool known = false;
};
SpellName unpackCause(u16 value, const ElementSet& elems);
std::string spellTitle(const SpellName& s); // empty if it is not known
std::string spellGroup(const SpellKey& k); // "Beam", "Rock", "Mines", ...
constexpr const char* kSpellGroups[] = {"Barrier", "Wall", "Storm wall", "Mines", "Rock", "Ice shards", "Beam", "Lightning", "Spray", "Burst", "On oneself", "Shield on oneself"}; // and every magick by its name

struct SpellStats {
    int casts = 0;
    int hits = 0, friendHits = 0, selfHits = 0; // every wizard counts at most once per cast
    float damage = 0, friendDamage = 0, selfDamage = 0; // what it really took, shields on oneself included
    int kills = 0, friendKills = 0, selfKills = 0;
    int reflectedKills = 0; // of all of these: by a beam that came off a barrier
};

struct PlayerRecord { // one stay on a place. Somebody who comes back after a lost connection continues theirs
    u8 slot = 0, team = 0;
    BotLevel bot = BotLevel::None;
    float seconds = 0;     // on the field or waiting to return to it
    float life = 0, longestLife = 0;
    int casts = 0, hits = 0, friendHits = 0;
    float damage = 0, friendDamage = 0, healedFriends = 0;
    int kills = 0, friendKills = 0, selfKills = 0, deaths = 0;
    int falls = 0;         // into a gap without anybody's help
    int pushed = 0;        // enemies into a gap
    float reflectedDamage = 0; // done to enemies with beams that came off this player's barriers. Beams that hit their own caster count as well,
    int reflectedKills = 0;    // although the rules give nobody credit for that
    int freezes = 0, shields = 0;
    float onPoint = 0;     // Capture: seconds in a circle
    std::map<SpellKey, float> damageBy; // to enemies, for the best spell of this player
};

struct PointRecord { float contested = 0, held[2] = {0, 0}; int taken[2] = {0, 0}; };

enum class MatchEnd : u8 { None, Score, Time, PlayersLeft }; // why a match is over. Score: also by rounds

class MatchStats {
public:
    std::map<SpellKey, SpellStats> spells;
    std::vector<PlayerRecord> players; // in the order they came
    std::vector<PointRecord> points;
    float seconds = 0; // of fighting
    MatchEnd end = MatchEnd::None;

    PlayerRecord* player(u8 slot) { return slot < kMaxPlayers && m_record[slot] >= 0 ? &players[size_t(m_record[slot])] : nullptr; }
    void join(u8 slot, u8 team, BotLevel bot = BotLevel::None);
    void leave(u8 slot) { if (slot < kMaxPlayers) m_record[slot] = -1; }

    // Called by the simulation. by: who gets the credit, for a reflected beam not the one who cast it
    struct Blow { u8 by, victim; bool friends, friendsOfMirror; }; // friends: of whoever gets the credit
    void cast(const Cause& c);
    void hit(const Cause& c, const Blow& b);
    void damage(const Cause& c, const Blow& b, float amount);
    void kill(const Cause& c, const Blow& b, bool fell);

private:
    std::array<int, kMaxPlayers> m_record{-1, -1, -1, -1, -1, -1, -1, -1};
    std::vector<u16> m_struck; // by cast: one bit per wizard
};

} // namespace wz
