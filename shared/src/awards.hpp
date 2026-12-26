// A few words about a match on its last screen: who did something remarkable.
#pragma once
#include "match.hpp"

namespace wz {

enum class AwardKind : u8 { // the rarest first
    ReturnToSender, Pushy, GuardianAngel, WatchYourStep, OwnWorstEnemy, IceAge, FriendsLikeThese, StandsTheirGround, HardToKill, MasterBuilder, HeavyHitter, Count
};
struct Award { u8 slot = 0; AwardKind kind{}; u16 value = 0; };

constexpr size_t kMaxAwards = 4;
std::vector<Award> awardsFor(MatchStats& stats); // at most one per player, only to those who are still in the match
const char* awardTitle(AwardKind k);
std::string awardText(const Award& a); // follows the name of the player

} // namespace wz
