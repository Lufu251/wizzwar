// The sound effects, calculated and not recorded. No sound device in here, so a tool and the tests can measure how loud they are.
#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace wz {

enum class Sound {
    Queue, Merge, QueueFull, Rock, Shards, Lightning, Shield, Impact, IceImpact, Blast, Area, Heal, Teleport, Haste, MeteorFall, MeteorHit, Nova, Freeze,
    Hurt, Death, Kill, Respawn, Beep, Go, Win, Click, BeamLoop, LifeLoop, SprayLoop, ChargeLoop,
    FireCast, FireLoop, FireEnd, FireHit, EarthCharge, EarthReady, EarthCast, EarthFly, EarthImpact, Debris, Thump, BodyHit, HitConfirm, Crumble, Ambience,
    WaterCast, WaterLoop, WaterHit, ColdLoop, ColdHit, ArcaneCast, ArcaneHit, LifeCast, LightningCast, LightningHit, ArcLoop, IceCast, IceCharge, IceShatter,
    ShieldUp, ShieldHit, WallGrow, FreezeSolid, TeleportOut, TeleportIn, HasteUp, MeteorCall, NovaBig,
    // One short sound per element, in the order of Element
    AddWater, AddLife, AddShield, AddCold, AddLightning, AddArcane, AddEarth, AddFire, MergeSteam, MergeIce, Cancel,
    Deny, ChargeReady, MultiKill, Heartbeat, Lose, FinalBlow, Step, StepWater, BeamBounce, BounceLoop, AmbienceWater, AmbienceGarden, AmbienceCave, AmbienceHeights,
    AmbienceLava, AmbienceSnow, AmbienceField, Fall, Splash, LavaBurst, PointTaken, PointLost,
    Bell, Rise, Bones, LichRage, Dawn, // The Long Night
    FoeThrower, FoeFrost, FoeBulwark, FoeSapper, LichCast, LichCall, BoneStep, // the enemies: what they are about to do can be heard
    Incoming, Page, SteamLoop, SteamHit, Count
};

constexpr int kSoundRate = 48000;
using Samples = std::vector<float>; // one channel, peak 1 before the trim

Samples synth(Sound s);  // the same every time, whichever thread makes it
bool isUi(Sound s);      // follows the slider of the interface

// How loud a sound arrives, before the sliders: our own ones, and those in the world with their distance
constexpr float kOwnSound = 0.7f;
inline float heardAt(float distance) { return 1 / (1 + std::max(0.f, distance - 5) * 0.12f); }
constexpr float kMusicLevel = 1.5f; // so that a slider at 60 % leaves it well below a fight, and at 100 % next to it
constexpr float kOutput = 0.6f;     // in front of the soft limit for busy fights

} // namespace wz
