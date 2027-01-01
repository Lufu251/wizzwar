// How loud a sound seems, and where the game plays it. For the tool wizzwar_sounds and for the test that keeps them balanced
#pragma once
#include "sounds.hpp"
#include <cmath>
#include <vector>

namespace wz {

// K-weighting as in ITU-R BS.1770, for 48 kHz: a shelf for the head, and deep tones count less
struct KWeight {
    double a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    double run(double x) {
        const double w = x + 1.69065929318241 * a1 - 0.73248077421585 * a2, y = 1.53512485958697 * w - 2.69169618940638 * a1 + 1.19839281085285 * a2;
        a2 = a1, a1 = w;
        const double v = y + 1.99004745483398 * b1 - 0.99007225036621 * b2, z = v - 2 * b1 + b2;
        b2 = b1, b1 = v;
        return z;
    }
};
inline double lufs(double power) { return -0.691 + 10 * std::log10(std::max(power, 1e-10)); }

// The loudest 400 ms of a sound (silence counts for shorter ones), or the average of a loop. Played with this pitch from both speakers at level 1
inline double loudness(const Samples& s, bool loop, float pitch = 1) {
    KWeight k;
    std::vector<double> sum{0};
    const size_t length = size_t(float(s.size()) / pitch), all = loop ? std::max<size_t>(length, 3 * kSoundRate) : length + kSoundRate * 2 / 5, window = kSoundRate * 2 / 5;
    sum.reserve(all + 1);
    for (size_t i = 0; i < all; ++i) {
        double at = double(i) * double(pitch);
        if (loop) at = std::fmod(at, double(s.size()));
        const size_t n = size_t(at);
        const double x = n + 1 < s.size() ? double(s[n]) + double(s[n + 1] - s[n]) * (at - double(n)) : 0, y = k.run(x);
        sum.push_back(sum.back() + y * y);
    }
    if (loop) return lufs(2 * sum.back() / double(all));
    double most = 0;
    for (size_t i = window; i < sum.size(); ++i) most = std::max(most, sum[i] - sum[i - window]);
    return lufs(2 * most / double(window));
}

enum class Group { Interface, Feedback, Cast, Hit, Loop, Around, Voice, Big, Count };
inline const char* groupName(Group g) {
    static constexpr const char* names[] = {"interface", "feedback", "casts", "hits", "loops", "surroundings", "enemies", "big moments"};
    return names[size_t(g)];
}

// A sound as the game plays it: its entry in effects.json, and what the code does to it in the usual case
struct Cue {
    const char* name; // "sound.<name>.volume"
    Sound sound;
    Group group;
    float volume = 1, pitch = 1;
    bool own = false;   // the same everywhere, instead of from a place
    bool quiet = false; // on purpose: steps, the mouse over a button
};
inline const std::vector<Cue>& cues() {
    using enum Group;
    using S = Sound;
    static const std::vector<Cue> all = {
        {"click", S::Click, Interface, 1, 1, true}, {"hover", S::Click, Interface, 1, 1.7f, true, true}, {"page", S::Page, Interface, 1, 1, true, true},
        {"beep", S::Beep, Interface, 1, 1, true}, {"element", S::AddWater, Interface, 1, 1, true}, {"element", S::AddLife, Interface, 1, 1, true},
        {"element", S::AddShield, Interface, 1, 1, true}, {"element", S::AddCold, Interface, 1, 1, true}, {"element", S::AddLightning, Interface, 1, 1, true},
        {"element", S::AddArcane, Interface, 1, 1, true}, {"element", S::AddEarth, Interface, 1, 1, true}, {"element", S::AddFire, Interface, 1, 1, true},
        {"element", S::MergeSteam, Interface, 1.15f, 1, true}, {"element", S::MergeIce, Interface, 1.15f, 1, true}, {"element", S::Cancel, Interface, 1.15f, 1, true},
        {"deny", S::Deny, Interface, 1, 1, true}, {"signal", S::PointTaken, Interface, 1, 1.5f, true},

        {"go", S::Go, Feedback, 1, 1, true}, {"kill", S::Kill, Feedback, 1, 1, true}, {"multiKill", S::MultiKill, Feedback, 1, 1, true},
        {"pointTaken", S::PointTaken, Feedback, 1, 1, true}, {"pointLost", S::PointLost, Feedback, 1, 1, true}, {"hurt", S::Hurt, Feedback, 1, 1, true},
        {"hitConfirm", S::HitConfirm, Feedback, 0.85f, 1, true}, {"respawn", S::Respawn, Feedback, 1, 1, true}, {"heartbeat", S::Heartbeat, Feedback, 1, 1, true},
        {"chargeReady", S::ChargeReady, Feedback}, {"earthReady", S::EarthReady, Feedback}, {"iceReady", S::ColdHit, Feedback, 1, 1.4f}, {"incoming", S::Incoming, Feedback},

        {"fireCast", S::FireCast, Cast, 0.85f}, {"waterCast", S::WaterCast, Cast, 1.2f, 0.85f}, {"lifeCast", S::LifeCast, Cast}, {"arcaneCast", S::ArcaneCast, Cast, 1.1f, 0.9f},
        {"earthCast", S::EarthCast, Cast, 0.8f, 1.05f}, {"iceCast", S::IceCast, Cast, 0.85f}, {"lightningCast", S::LightningCast, Cast, 0.95f}, {"shieldUp", S::ShieldUp, Cast},
        {"wallGrow", S::WallGrow, Cast}, {"area", S::Area, Cast, 0.8f}, {"teleport", S::TeleportIn, Cast}, {"teleport", S::TeleportOut, Cast, 0.7f}, {"haste", S::HasteUp, Cast},
        {"skyCall", S::MeteorCall, Cast, 0.8f, 1.5f}, {"thunderCall", S::ArcaneCast, Cast, 1, 1.5f}, {"sanctuary", S::ShieldUp, Cast, 1, 0.8f}, {"fireEnd", S::FireEnd, Cast},
        {"nullify", S::Cancel, Cast, 1, 0.6f},

        {"fireHit", S::FireHit, Hit}, {"waterHit", S::WaterHit, Hit}, {"steamHit", S::SteamHit, Hit}, {"coldHit", S::ColdHit, Hit}, {"iceShatter", S::IceShatter, Hit},
        {"arcaneHit", S::ArcaneHit, Hit}, {"lightningHit", S::LightningHit, Hit}, {"shieldHit", S::ShieldHit, Hit}, {"debris", S::Debris, Hit, 0.8f},
        {"bodyHit", S::BodyHit, Hit, 0.8f}, {"thump", S::Thump, Hit, 0.8f}, {"earthImpact", S::EarthImpact, Hit, 0.85f, 1.05f}, {"crumble", S::Crumble, Hit, 1, 0.85f},
        {"shieldBreak", S::IceShatter, Hit, 1, 0.75f}, {"beamBounce", S::BeamBounce, Hit}, {"freeze", S::FreezeSolid, Hit}, {"fall", S::Fall, Hit, 1.1f},
        {"splash", S::Splash, Hit}, {"lavaBurst", S::LavaBurst, Hit}, {"death", S::Death, Hit}, {"bones", S::Bones, Hit}, {"blast", S::Blast, Hit, 0.9f, 0.85f},

        {"fireLoop", S::FireLoop, Loop, 0.9f}, {"waterLoop", S::WaterLoop, Loop}, {"coldLoop", S::ColdLoop, Loop}, {"steamLoop", S::SteamLoop, Loop},
        {"arcaneLoop", S::BeamLoop, Loop}, {"lifeLoop", S::LifeLoop, Loop}, {"arcLoop", S::ArcLoop, Loop}, {"earthCharge", S::EarthCharge, Loop, 0.8f}, {"iceCharge", S::IceCharge, Loop, 0.8f},
        {"earthFly", S::EarthFly, Loop, 0.8f}, {"blizzardLoop", S::ColdLoop, Loop, 1, 0.7f}, {"rainLoop", S::WaterLoop, Loop, 1, 1.25f}, {"thunderLoop", S::ArcLoop, Loop, 0.7f},
        {"vortexLoop", S::BeamLoop, Loop, 1, 0.7f}, {"sanctuaryLoop", S::LifeLoop, Loop, 1, 0.75f}, {"meteorRumble", S::FireLoop, Loop, 1, 0.55f}, {"bounceLoop", S::BounceLoop, Loop, 1, 1, false, true},

        {"ambience", S::Ambience, Around}, {"ambience", S::AmbienceWater, Around}, {"ambience", S::AmbienceGarden, Around}, {"ambience", S::AmbienceCave, Around},
        {"ambience", S::AmbienceHeights, Around}, {"ambience", S::AmbienceLava, Around}, {"ambience", S::AmbienceSnow, Around}, {"ambience", S::AmbienceField, Around},
        {"step", S::Step, Around, 1, 1, false, true}, {"stepWater", S::StepWater, Around, 1, 1, false, true}, {"boneStep", S::BoneStep, Around, 1, 1, false, true},

        {"foeVoice", S::FoeThrower, Voice}, {"foeVoice", S::FoeFrost, Voice}, {"foeVoice", S::FoeBulwark, Voice}, {"foeVoice", S::FoeSapper, Voice}, {"lichVoice", S::LichCast, Voice},
        {"rise", S::Rise, Voice, 0.9f}, {"lichCall", S::LichCall, Voice},

        {"win", S::Win, Big, 1, 1, true}, {"lose", S::Lose, Big, 1, 1, true}, {"bell", S::Bell, Big, 1, 1, true}, {"dawn", S::Dawn, Big, 1, 1, true}, {"finalBlow", S::FinalBlow, Big, 1, 1, true},
        {"lichRage", S::LichRage, Big}, {"meteorCall", S::MeteorCall, Big}, {"meteorFall", S::MeteorFall, Big}, {"meteorHit", S::MeteorHit, Big}, {"nova", S::NovaBig, Big},
        {"thunderbolt", S::LightningCast, Big, 1, 0.6f}, {"earthquake", S::MeteorHit, Big, 1, 0.6f}, {"vortex", S::TeleportOut, Big, 1, 0.55f},
    };
    return all;
}
inline bool isLoop(Sound s) {
    using S = Sound;
    for (S l : {S::FireLoop, S::WaterLoop, S::ColdLoop, S::SteamLoop, S::BeamLoop, S::LifeLoop, S::ArcLoop, S::EarthCharge, S::IceCharge, S::EarthFly, S::BounceLoop, S::LichCall, S::Ambience, S::AmbienceWater, S::AmbienceGarden,
                S::AmbienceCave, S::AmbienceHeights, S::AmbienceLava, S::AmbienceSnow, S::AmbienceField, S::SprayLoop, S::ChargeLoop})
        if (l == s) return true;
    return false;
}
// The sliders as they are at the start
constexpr float kMaster = 0.7f, kEffects = 1, kInterface = 0.8f, kMusic = 0.6f;
// At the speakers, with this volume in effects.json
inline double heard(const Cue& c, float volume, const Samples& s) {
    const float gain = volume * c.volume * (c.own ? kOwnSound : std::sqrt(0.5f)) * kMaster * (c.own && isUi(c.sound) ? kInterface : kEffects) * kOutput;
    return loudness(s, isLoop(c.sound), c.pitch) + 20 * std::log10(double(std::max(gain, 1e-5f)));
}

} // namespace wz
