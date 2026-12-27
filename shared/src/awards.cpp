#include "awards.hpp"
#include <cmath>
#include <format>

namespace wz {

namespace {
struct Rule {
    const char* title;
    float least; // below this it is nothing special
    float (*value)(const PlayerRecord&);
};
constexpr Rule kRules[] = {
    {"Return to sender", 50, [](const PlayerRecord& p) { return p.reflectedDamage; }},
    {"Pushy", 2, [](const PlayerRecord& p) { return float(p.pushed); }},
    {"Guardian angel", 80, [](const PlayerRecord& p) { return p.healedFriends; }},
    {"Watch your step", 2, [](const PlayerRecord& p) { return float(p.falls); }},
    {"Own worst enemy", 2, [](const PlayerRecord& p) { return float(p.selfKills); }},
    {"Ice age", 5, [](const PlayerRecord& p) { return float(p.freezes); }},
    {"With friends like these", 80, [](const PlayerRecord& p) { return p.friendDamage; }},
    {"Stands their ground", 45, [](const PlayerRecord& p) { return p.onPoint; }},
    {"Hard to kill", 60, [](const PlayerRecord& p) { return p.longestLife; }},
    {"Master builder", 12, [](const PlayerRecord& p) { return float(p.shields); }},
    {"Heavy hitter", 300, [](const PlayerRecord& p) { return p.damage; }},
};
static_assert(std::size(kRules) == size_t(AwardKind::Count));
} // namespace

const char* awardTitle(AwardKind k) { return kRules[size_t(k)].title; }

std::string awardText(const Award& a) {
    const int n = a.value;
    switch (a.kind) {
    case AwardKind::ReturnToSender: return std::format("reflected beams for {} damage", n);
    case AwardKind::Pushy: return std::format("pushed {} enemies over the edge", n);
    case AwardKind::GuardianAngel: return std::format("healed friends by {}", n);
    case AwardKind::WatchYourStep: return std::format("fell {} times without anybody's help", n);
    case AwardKind::OwnWorstEnemy: return std::format("died {} times without an enemy", n);
    case AwardKind::IceAge: return std::format("froze enemies {} times", n);
    case AwardKind::FriendsLikeThese: return std::format("did {} damage to friends", n);
    case AwardKind::StandsTheirGround: return std::format("stood in the circles for {} seconds", n);
    case AwardKind::HardToKill: return std::format("stayed alive for {} seconds", n);
    case AwardKind::MasterBuilder: return std::format("raised {} shields, walls and mines", n);
    case AwardKind::HeavyHitter: return std::format("did {} damage to enemies", n);
    default: return "";
    }
}

// Whoever was best at something gets it, or nobody: being second best at it is no award.
std::vector<Award> awardsFor(MatchStats& stats) {
    std::vector<Award> r;
    for (size_t k = 0; k < std::size(kRules) && r.size() < kMaxAwards; ++k) {
        const Rule& rule = kRules[k];
        float most = rule.least;
        int best = -1;
        for (u8 i = 0; i < kMaxPlayers; ++i)
            if (const PlayerRecord* p = stats.player(i))
                if (float v = rule.value(*p); v >= most && (best < 0 || v > most)) most = v, best = i;
        if (best < 0 || std::any_of(r.begin(), r.end(), [&](const Award& a) { return a.slot == best; })) continue;
        r.push_back({u8(best), AwardKind(k), u16(std::min(most, 65535.f))});
    }
    return r;
}

std::vector<MatchLine> linesFor(MatchStats& stats) {
    auto whole = [](float v) { return u16(glm::clamp(std::round(v), 0.f, 65535.f)); };
    std::vector<MatchLine> r;
    for (u8 i = 0; i < kMaxPlayers; ++i) {
        const PlayerRecord* p = stats.player(i);
        if (!p) continue;
        MatchLine l;
        l.slot = i;
        l.damage = whole(p->damage), l.friendDamage = whole(p->friendDamage), l.healed = whole(p->healedFriends);
        l.casts = whole(float(p->casts)), l.hits = whole(float(p->hits)), l.freezes = whole(float(p->freezes));
        l.onPoint = whole(p->onPoint), l.longestLife = whole(std::max(p->longestLife, p->life));
        const auto best = std::max_element(p->damageBy.begin(), p->damageBy.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
        if (best != p->damageBy.end() && best->second >= 1) {
            Cause c;
            c.id = 1;
            c.way = best->first.way;
            c.magick = best->first.magick;
            for (Element e : best->first.elements)
                if (e != Element::None) l.bestElements.add(e);
            l.best = packCause(c);
            l.bestDamage = whole(best->second);
        }
        r.push_back(l);
    }
    return r;
}

} // namespace wz
