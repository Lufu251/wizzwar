// Balance values, loaded from data/balance/*.json. The server sends its copy to every client on join.
#pragma once
#include "types.hpp"
#include <filesystem>
#include <string>

namespace wz {

struct ElementData { float damage, heal, knockback; };

struct GameData {
    std::array<float, 3> stacking;
    std::array<ElementData, kElementCount> elements;

    float castCooldown;
    struct { float chargeTime, speedMin, speedMax, damageScaleMin, damageScaleMax, radius, lifetime, splashRadius, moveSpeedScale, heavyCharge; } rock;
    struct {
        float chargeTime, speedMin, speedMax, damageScaleMin, damageScaleMax, radius, lifetime;
        int count, countPerExtraIce;
        float spreadMax, spreadMin; // radians
        float extraElementScale, moveSpeedScale;
    } shards;
    struct { float range, width, maxDuration, damageScale, healScale, structureScale, turnRate, moveSpeedScale; int maxReflections; } beam; // structureScale: damage to walls
    struct { float range, cone, jumpRange; int maxTargets; float jumpFalloff, damageScale, cooldown; } lightning;
    struct { float range, fireWaterRange, cone, maxDuration, damageScale, turnRate, moveSpeedScale, knockbackPerSecond; } spray;
    struct { float radius, damageScale, cooldown; } area;
    struct { float damageScale, healScale, cooldown, burstRadius, burstScale; } self; // burst: radius in units, scale like area.damageScale
    struct { float absorb, duration, resistance, resistanceDuration, healPerSecondScale, healDuration; } ward;
    struct StructureData { float health, duration, distance, halfLength, halfThickness, ringRadius, damageScale, touchReach; }; // touchReach: how far the elements in a solid wall reach
    StructureData barrier, solidWall, stormWall, mine;
    struct { int count; float spacing, healScale; } mines;
    struct MineType { float triggerRadius, armTime, blastRadius, damageScale, knockback, freeze, fieldRadius, fieldDuration, fieldScale; int bolts; };
    std::array<MineType, kElementCount> mineTypes; // by mineElement()
    int maxStructures;

    struct { float duration, lightningMultiplier; } wet;
    struct { float duration, dps; } burning;
    struct { float duration, speedScale; } chilled;
    struct { float duration, immunity, earthMultiplier; } frozen;

    std::array<ElementSet, kMagickCount> magickElements;
    std::array<float, kMagickCount> magickCooldown;
    float teleportRange;
    struct { float duration, speedScale; } haste;
    struct { float range, radius, duration, interval, fallTime, blastRadius, damageScale; } meteor;
    struct { float radius, damageScale, freezeDuration; } nova;

    struct { float health, moveSpeed, radius, turnRate, knockbackDecay, maxKnockback, spawnProtection, killCreditTime, accelTime, stopTime, slideBoost, cornerAssist, inputBuffer, fallPush, iceSlide, iceKnockbackDecay; } wizard;
    struct { int killsToWin; float timeLimit, respawnDelay; int teamKillPenalty; } tdm;
    struct { int roundsToWin; float shrinkStart, shrinkDuration, shrinkEndRadius, outsideDps, outsideGrowth, roundEndDelay; } lws;
    struct { int scoreToWin, scoreToWinOnePoint; float timeLimit, respawnDelay, radius, time, timeTogether, neutralizeScale, decayTime; } capture;
    struct { int dummies; float dummyHealth, dummyRespawnDelay, dummyRegenDelay, dummyRegen, respawnDelay; } sandbox;
    float countdown, matchEndDelay;

    float stack(int copies) const { return copies <= 0 ? 0.f : stacking[std::min(copies, 3) - 1]; }
    Magick findMagick(const ElementSet& queue) const;
    const StructureData& structure(StructureKind k) const;
    const MineType& mineType(const ElementSet& spell) const;
    float sprayRange(const ElementSet& spell) const;
};

// Both throw std::runtime_error with a readable message on a missing, misspelt or out-of-range value.
std::string loadBalanceText(const std::filesystem::path& balanceDir); // merges the files into one JSON text
GameData parseGameData(const std::string& mergedJson);

} // namespace wz
