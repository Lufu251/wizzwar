// Constants and small types used by both the client and the server.
#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

namespace wz {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i16 = std::int16_t;
using glm::vec2;

constexpr int kTickRate = 60;
constexpr float kDt = 1.0f / kTickRate;
constexpr int kSnapshotInterval = 2; // ticks between snapshots -> 30 Hz
constexpr int kMaxPlayers = 8;
constexpr int kMaxActors = 16; // players + training dummies or the enemies of The Long Night
constexpr int kMaxDummies = kMaxActors - kMaxPlayers;
constexpr int kQueueSize = 3;
constexpr u8 kNoActor = 0xff;
constexpr float kPi = 3.14159265358979f;

enum class Element : u8 { Water, Life, Shield, Cold, Lightning, Arcane, Earth, Fire, Steam, Ice, Count, None = 0xff };
constexpr int kElementCount = int(Element::Count);
constexpr int kBasicElementCount = 8;

enum class Magick : u8 { Teleport, Haste, MeteorStorm, FrostNova, Swap, Thunderbolt, Blizzard, Rain, Vortex, Earthquake, Sanctuary, Nullify, Count, None = 0xff };
constexpr int kMagickCount = int(Magick::Count);
// The magicks a wizard has taken along, one bit each. How many that may be is a balance value
using MagickSet = u16;
static_assert(kMagickCount <= 16);
constexpr MagickSet magickBit(Magick m) { return int(m) < kMagickCount ? MagickSet(1u << int(m)) : MagickSet(0); }
constexpr bool hasMagick(MagickSet s, Magick m) { return (s & magickBit(m)) != 0; }
constexpr MagickSet kAllMagicks = MagickSet((1u << kMagickCount) - 1);
constexpr MagickSet kDefaultMagicks = magickBit(Magick::Teleport) | magickBit(Magick::MeteorStorm) | magickBit(Magick::FrostNova); // for whoever has not chosen

enum class Form : u8 { Barrier, Projectile, Beam, Lightning, Spray, None };
enum class ProjectileKind : u8 { Rock, Shard };
enum class StructureKind : u8 { Barrier, SolidWall, StormWall, Mine, Field, Bomb, Count }; // Field: what a mine leaves on the ground. Bomb: goes off by itself, like a mine: what is left of a champion
constexpr bool isShield(StructureKind k) { return k <= StructureKind::StormWall; } // a wizard has only one set of these on the ground, and one of mines

enum class Mode : u8 { Sandbox, TeamDeathmatch, LastWizardStanding, Capture, LongNight };
constexpr int kModeCount = 5;
constexpr bool isTeamMode(Mode m) { return m == Mode::TeamDeathmatch || m == Mode::Capture; } // two teams of players against each other
constexpr bool isNight(Mode m) { return m == Mode::LongNight; }                               // all players together against the dead
constexpr bool hasFriends(Mode m) { return isTeamMode(m) || isNight(m); }
constexpr const char* modeTitle(Mode m) {
    return m == Mode::TeamDeathmatch ? "Team Deathmatch" : m == Mode::LastWizardStanding ? "Last Wizard Standing" : m == Mode::Capture ? "Capture" : m == Mode::LongNight ? "The Long Night" : "Sandbox";
}
enum class Foe : u8 { None, Thrower, Frostbinder, Bulwark, Sapper, Mender, Rusher, Lich, Count }; // what a dummy really is. None: a plain one
constexpr int kFoeCount = int(Foe::Count);
constexpr const char* foeName(Foe f) {
    return f == Foe::Thrower ? "Thrower" : f == Foe::Frostbinder ? "Frostbinder" : f == Foe::Bulwark ? "Bulwark" : f == Foe::Sapper ? "Sapper" : f == Foe::Mender ? "Mender" : f == Foe::Rusher ? "Rusher" : f == Foe::Lich ? "Lich" : "Dummy";
}
// What makes some waves of The Long Night different. Horde: many weak and fast ones. Minefield: Sappers, and mines from the start.
// Stars: meteors fall on everyone. Mist: nobody sees far. Restless: whoever falls gets up once more
enum class Twist : u8 { None, Horde, Minefield, Stars, Mist, Restless, Count };
constexpr const char* twistName(Twist t) {
    return t == Twist::Horde ? "The horde" : t == Twist::Minefield ? "Minefield" : t == Twist::Stars ? "Falling stars" : t == Twist::Mist ? "Mist" : t == Twist::Restless ? "Restless dead" : "";
}
enum class DummyMode : u8 { Stand, Walk, Barrier, Cast, Fight, Count }; // what training dummies do. Fight: only in the tutorial
enum class DummySpell : u8 { Beam, Rock, Spray, Lightning, Mixed, Count }; // what they cast
constexpr int kMaxPoints = 3; // places to hold in Capture
struct PointState { // one of them
    u8 owner = kNoActor;    // team
    float hold = 0;         // -1 = held by team 0, 1 = held by team 1
    bool contested = false; // both teams are in the circle: nothing moves
};
enum class BotLevel : u8 { None, Easy, Normal, Hard, Count }; // None: a person plays
constexpr const char* kBotNames[] = {"Hazel", "Mortimer", "Thistle", "Odette", "Bramble", "Ignatius", "Wren", "Barnaby", "Sable", "Fennel", "Cinder", "Alaric"};
constexpr const char* botLevelName(BotLevel l) { return l == BotLevel::Easy ? "Easy" : l == BotLevel::Normal ? "Normal" : l == BotLevel::Hard ? "Hard" : "None"; }
enum class Phase : u8 { Lobby, Countdown, Playing, RoundEnd, MatchEnd };

// Up to three elements; used for both the queue and the contents of a spell.
struct ElementSet {
    std::array<Element, kQueueSize> e{Element::None, Element::None, Element::None};
    u8 n = 0;

    bool empty() const { return n == 0; }
    void clear() { *this = {}; }
    int count(Element x) const {
        int c = 0;
        for (int i = 0; i < n; ++i) c += e[i] == x;
        return c;
    }
    bool has(Element x) const { return count(x) > 0; }
    void add(Element x) { if (n < kQueueSize) e[n++] = x; }
    void removeAt(int i) {
        for (; i + 1 < n; ++i) e[i] = e[i + 1];
        e[--n] = Element::None;
    }
    bool operator==(const ElementSet&) const = default;
};

inline vec2 dirFromAngle(float a) { return {std::cos(a), std::sin(a)}; }
inline float angleOf(vec2 d) { return std::atan2(d.y, d.x); }
inline float wrapAngle(float a) { return std::remainder(a, 2 * kPi); }
inline float cross2(vec2 a, vec2 b) { return a.x * b.y - a.y * b.x; }

} // namespace wz
