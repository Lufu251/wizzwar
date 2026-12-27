// A map: collision and spawn points for the simulation, plus the props the client draws.
#pragma once
#include "geometry.hpp"
#include <string>
#include <vector>

namespace wz {

enum class MapSize : u8 { Duel, Medium, Large };

struct Obstacle {
    bool isCircle = false;
    float radius = 0;
    Obb box;
    bool low = false; // low cover stops wizards but not spells
    bool gap = false; // a hole in the ground (always low): whoever is knocked over the edge falls
};

struct Prop {
    std::string model;
    vec2 pos{0};
    float y = 0;
    float rotation = 0; // radians around the up axis
    float scale = 1;
};

// A plain solid shape: collision and look in one. The client draws exactly this shape, so nothing can look like cover without being it.
struct Block {
    std::string kind;   // decides the look only
    bool isCircle = false;
    Obb box;            // circles: half = radius
    float height = 2.6f;
    bool solid = true;  // false: the wall around the map, which the bounds already stop
};

struct Zone { bool isCircle = false; Obb box; }; // flat area on the ground

enum class GapFill : u8 { Void, Water, Lava };
struct Gap { Zone zone; GapFill fill = GapFill::Void; }; // gaps that touch form one hole

struct Spawn { vec2 pos; float facing; };

struct ArenaTheme {
    glm::vec3 skyTop, skyBottom, groundA, groundB, sunColor, ambient, sunDir;
    std::string floorModel; // tiled under the play area
    float floorTile = 4;
};

struct Arena {
    std::string id, title;
    Mode defaultMode = Mode::TeamDeathmatch;
    bool round = false;
    float radius = 20;       // round maps
    vec2 half{20, 20};       // rectangular maps
    float safeRadius = 20;   // starting safe area in Last Wizard Standing
    std::vector<Obstacle> obstacles;
    std::vector<Prop> props;
    std::vector<Block> blocks;
    std::vector<Zone> water;  // shallow: makes wizards Wet and puts out fires
    std::vector<Zone> ice;    // slippery
    std::vector<Gap> gaps;    // each one is also an obstacle
    std::vector<vec2> points; // to hold in Capture, 1 or 3. The middle one of three comes second
    std::vector<Spawn> teamSpawns[2];
    std::vector<Spawn> ffaSpawns;
    std::vector<Spawn> dummySpawns;
    std::vector<vec2> graves; // The Long Night: where the dead come from, and where the Lich appears
    vec2 altar{0};
    std::vector<Spawn> sandboxSpawns; // where a lone player practises
    ArenaTheme theme;
    int symmetry = 1;
    vec2 safeEnd{0};         // where the shrinking circle closes. Rounds take turns between its mirrored copies
    vec2 cameraHalf{20, 20}; // the camera stays within this
    int minPlayers = 1, maxPlayers = kMaxPlayers; // the rotation prefers maps that fit
    MapSize size = MapSize::Duel;
    u64 checksum = 0; // of the text it was read from, see mapChecksum()

    vec2 safeCenter(float safeRadiusNow, int round) const;
    bool inWater(vec2 p) const;
    bool onIce(vec2 p) const;
    bool overGap(vec2 p) const;
    GapFill gapFill(vec2 p) const; // of the gap nearest to this place
    void clampInside(vec2& p, float r) const;
    // Distance to the first full-height obstacle or the arena edge.
    float raycast(vec2 from, vec2 dir, float maxDist, float grow = 0) const;
    bool lineOfSight(vec2 a, vec2 b) const;
    bool blocked(vec2 p, float r) const; // true if a circle here overlaps an obstacle or the edge
    bool hitsTall(vec2 p, float r) const;
    float extent() const { return round ? radius : std::max(half.x, half.y); }
};

// Throws std::runtime_error with a readable message if the text is not a valid map.
Arena parseArena(const std::string& id, const std::string& jsonText);

// Tells whether two copies of a map file are the same. Line endings do not matter.
u64 mapChecksum(const std::string& jsonText);

} // namespace wz
