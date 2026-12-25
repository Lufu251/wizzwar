// Sound effects, synthesised at startup and mixed by hand on a miniaudio device.
#pragma once
#include "types.hpp"
#include <memory>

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
    AmbienceLava, AmbienceSnow, AmbienceField, Fall, Splash, LavaBurst, PointTaken, PointLost, Count
};

class Audio {
public:
    Audio(); // silent if there is no sound device
    ~Audio();
    void setVolumes(float master, float effects, float ui);
    void setListener(vec2 pos);
    void play(Sound s, float volume = 1, float pitch = 1);               // same volume everywhere (UI, own feedback)
    void playAt(Sound s, vec2 pos, float volume = 1, float pitch = 1);   // quieter with distance, panned
    // Loops keep playing as long as this is called every frame with the same key.
    void loop(int key, Sound s, vec2 pos, float volume = 1, float pitch = 1);
    // Turns down all loops for a moment, so that a big impact has room. amount 0..1, recovers over "seconds".
    void duck(float amount, float seconds);
    void endFrame(); // fades out loops that were not refreshed
    int dropped() const; // sounds left out so far, because everything else that played was more important

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace wz
