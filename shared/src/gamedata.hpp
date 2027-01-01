// Balance values, loaded from data/balance/*.json. The server sends its copy to every client on join.
#pragma once
#include "elements.hpp"
#include <filesystem>
#include <string>
#include <vector>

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
        float extraElementScale, moveSpeedScale, structureScale; // structureScale: damage to walls
    } shards;
    struct { float range, width, maxDuration, damageScale, healScale, structureScale, turnRate, moveSpeedScale; int maxReflections; } beam; // structureScale: damage to walls
    struct { float range, cone, jumpRange; int maxTargets; float jumpFalloff, damageScale; } lightning;
    struct { float range, fireWaterRange, cone, maxDuration, damageScale, turnRate, moveSpeedScale, knockbackPerSecond, putOutTime; } spray; // putOutTime: how long one element needs to end a storm wall or a burning ground
    struct { float radius, damageScale; } area; // a cast on oneself: what bursts around the wizard
    struct { float cooldown; } self;
    struct { float resistance, resistanceTwice, resistanceDuration, healPerSecondScale, healDuration; } ward;
    struct StructureData { float health, duration, radius, halfThickness, damageScale = 0, frailty = 1; }; // radius: of the half circle in front of the caster. frailty: a barrier against beams, a solid wall against everything but Earth
    StructureData barrier, solidWall, stormWall, mine;
    struct { float circleRadius, carriedHalf, sprayFrailty; } barriers; // the circle around oneself, half the length of the flat one that a Bulwark carries, and damage by sprays
    struct { float radius, healScale; } breaking; // a solid wall with other elements, solidWall.damageScale is the harm it does then. healScale: of every piece
    struct { int count; float armTime, healScale; } mines; // healScale: of every mine
    struct MineType { float triggerRadius, blastRadius, damageScale, knockback, fieldRadius, fieldDuration, fieldScale; int bolts; bool freezes; };
    std::array<MineType, kElementCount> mineTypes; // by mineElement()
    int maxFields;

    struct { float duration, lightningMultiplier; } wet;
    struct { float duration, dps; } burning;
    struct { float duration, speedScale; } chilled;
    struct { float duration, immunity, earthMultiplier, buildUp, hitShare, thaw; } frozen;

    std::array<ElementSet, kMagickCount> magickElements;
    std::array<float, kMagickCount> magickCooldown;
    int magickSlots; // how many a wizard can take into a fight
    float teleportRange;
    struct { float duration, speedScale; } haste;
    struct { float range, radius, duration, interval, fallTime, blastRadius, damageScale; } meteor;
    struct { float radius, damageScale; } nova;
    struct { float range, aimRadius; } swap;
    struct { float range, delay, radius, damageScale; } thunderbolt;
    struct { float range, radius, duration, damageScale; } blizzard;
    struct { float range, radius, duration; } rain;
    struct { float range, radius, duration, pull, blastRadius, damageScale; } vortex;
    struct { float radius, damageScale, knockback; } earthquake;
    struct { float radius, duration, healScale; } sanctuary;
    struct { float radius; } nullify;

    struct { float health, moveSpeed, radius, turnRate, chargeTurnRate, knockbackDecay, maxKnockback, spawnProtection, killCreditTime, accelTime, stopTime, slideBoost, cornerAssist, inputBuffer, fallPush, iceSlide, iceKnockbackDecay; } wizard;
    struct { int killsToWin; float timeLimit, respawnDelay; int teamKillPenalty; } tdm;
    struct { int roundsToWin; float shrinkStart, shrinkDuration, shrinkEndRadius, outsideDps, outsideGrowth, roundEndDelay; } lws;
    struct { int scoreToWin, scoreToWinOnePoint; float timeLimit, respawnDelay, radius, time, timeTogether, neutralizeScale, decayTime; } capture;
    struct { int dummies; float dummyHealth, dummyRespawnDelay, dummyRegenDelay, dummyRegen, respawnDelay; } sandbox;
    float countdown, matchEndDelay;
    struct BotSkill { float reaction, aimError, pressTime, pause, rethink; int elements; float lead, combos, guard, magicks, dodge, choice; }; // aimError in radians
    std::array<BotSkill, int(BotLevel::Count)> bots; // by BotLevel


    // The Long Night, see data/balance/night.json
    struct FoeData { float health = 1, speed = 1, turn = 1, size = 1, warning = 1, pauseMin = 1, pauseMax = 1, lead = 0; }; // shares of a wizard's; seconds
    std::array<FoeData, kFoeCount> foes; // None: the same as a wizard
    struct Head { int one = 0; float more = 0; int with(int wizards) const { return one + int(more * float(std::max(0, wizards - 1)) + 0.001f); } }; // for one wizard, and for each further one
    struct Wave { std::array<Head, kFoeCount> foes; int phases = 1; }; // phases: of the Lich
    struct {
        float pause, rise;
        vec2 between{1}; // for one wizard, for eight
        Head atOnce;
        std::vector<Wave> waves;
        float lichHealthMore; // for each further wizard, as a share of what the balance data say
        float raiseTime, raisePause, raiseBreak; // raiseBreak: share of the health that has to be taken to stop it
        Head raise;
        float barrierPause, burstPause, burstWarning; // the Lich: seconds between two of them, and how long a burst around itself shows
        struct { // after the last wave that is written down. "Per wave" counts from there
            std::vector<Wave> mixes; // one after the other, again and again
            float count, health, damage, speed, speedMost, pause, pauseLeast, warning, warningLeast, lead, atOnce; // more or less of it per wave, and where that ends
            int most, lichEvery, championsFrom;
            Head champions;
            float championsMore, championHealth, championSize, championFuse, championResistance;
        } endless;
        struct { int from, every, mines; float hordeCount, hordeHealth, hordeSpeed, starPause, starFall, mist, risenHealth; } twists;
    } night;
    const FoeData& foe(Foe f) const { return foes[size_t(f)]; }
    float foeSize(Foe f, Element champion) const { return foe(f).size * (champion != Element::None ? night.endless.championSize : 1.f); }

    float wardShare(u16 mask, Element e) const { // how much of an element's damage a shield on oneself takes away
        const Guard g = guardOf(mask, e);
        return g == Guard::Full ? ward.resistanceTwice : g == Guard::Half ? ward.resistance : 0.f;
    }
    int shardCount(int ice) const { return shards.count + shards.countPerExtraIce * std::max(0, ice - 1); }
    float shardShare(int ice) const { return shards.extraElementScale * float(shards.count) / float(shardCount(ice)); } // of the other elements in each of them: all together do the same, however many there are
    float stack(int copies) const { return copies <= 0 ? 0.f : stacking[std::min(copies, 3) - 1]; }
    Magick findMagick(const ElementSet& queue) const; // of all there are
    MagickSet allowedMagicks(MagickSet wanted) const;  // no more than there are slots
    float magickRange(Magick m) const;                 // how far away the cursor can put it, 0 = always at the caster
    const StructureData& structure(StructureKind k) const;
    const MineType& mineType(const ElementSet& spell) const;
    float sprayRange(const ElementSet& spell) const;
};

// Both throw std::runtime_error with a readable message on a missing, misspelt or out-of-range value.
std::string loadBalanceText(const std::filesystem::path& balanceDir); // merges the files into one JSON text
GameData parseGameData(const std::string& mergedJson);

} // namespace wz
