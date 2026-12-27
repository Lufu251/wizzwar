#pragma once
#include "arena.hpp"
#include "gfx/model.hpp"
#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace wz {

// Turns the plain blocks of a map into masonry, rock, crystals and hedges. Everything stays inside the outline of its block,
// so what looks solid is solid. Loose decoration on the ground stays below knee height, so it never looks like cover.
// The styles come from data/effects/arenas.json.
enum class Shape : u8 { Cube, Brick, Drum, Rock, Prism, Blob, Cone, Cliff, CliffBox, Peak, Disc, Count };

enum class Material : u8 { Dull, Stone, Metal, Ice, Cloth }; // how it shines, see mesh.frag

struct Piece {
    Shape shape = Shape::Cube;
    Material material = Material::Dull;
    std::string model; // a model file instead of a shape; "color" tints it
    glm::mat4 m{1};
    glm::vec3 color{1}, glow{0};
    float reach = 1;   // size, for leaving out what is off the screen
    bool prop = true;  // opens up in front of hidden wizards
    bool shadow = true;
    Piece& as(Material m) { return material = m, *this; }
};
struct GlowSpot { glm::vec3 pos, color; float power, radius; };

struct Bounds { glm::vec3 lo{0}, hi{0}; };

class Ground;

struct Dressing {
    std::vector<Bounds> covers; // parts wider than their block that can hide a wizard, like the crown of a tree
    std::vector<Piece> pieces;
    std::vector<GlowSpot> lights;
};

void makeShape(Shape s, std::vector<Vertex>& v, std::vector<uint32_t>& idx); // unit size: x and z from -1 to 1, y from 0 to 1 (rock and blob: a ball)
// bounds(model) = its outline, empty if there is no such model
Dressing dress(const Arena& a, const nlohmann::json& look, const std::function<Bounds(const std::string&)>& bounds, const Ground& ground);

} // namespace wz
