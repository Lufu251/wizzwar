// A few words about a match on its last screen: who did something remarkable.
#pragma once
#include "match.hpp"

namespace wz {

enum class AwardKind : u8 { // the rarest first
    ReturnToSender, Pushy, GuardianAngel, WatchYourStep, OwnWorstEnemy, IceAge, FriendsLikeThese, StandsTheirGround, HardToKill, MasterBuilder, HeavyHitter, Count
};
struct Award { u8 slot = 0; AwardKind kind{}; u16 value = 0; };

struct MatchLine { // what one player did in a match
    u8 slot = 0;
    u16 damage = 0, friendDamage = 0, healed = 0; // to enemies, to friends, of friends
    u16 casts = 0, hits = 0, freezes = 0;
    u16 onPoint = 0, longestLife = 0; // seconds
    u16 best = 0, bestDamage = 0;     // the spell that did the most damage to enemies, see unpackCause()
    ElementSet bestElements;
};
std::vector<MatchLine> linesFor(MatchStats& stats); // of those who are still in the match

constexpr size_t kMaxAwards = 4;
std::vector<Award> awardsFor(MatchStats& stats); // at most one per player, only to those who are still in the match
const char* awardTitle(AwardKind k);
std::string awardText(const Award& a); // follows the name of the player

} // namespace wz
