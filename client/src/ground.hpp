// The ground of a map: painted layers, holes with walls, and plants. Everything is made once, when the map is loaded.
#pragma once
#include "arena.hpp"
#include "gfx/model.hpp"
#include <atomic>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace wz {

constexpr float kGapRange = 4; // the alpha of the ground picture holds the distance to the nearest hole, up to this far

struct GroundPicture {
    int w = 0, h = 0;
    std::vector<unsigned char> rgba; // sRGB. Alpha 0.5 = the edge of a hole, more = solid ground
    int fw = 0, fh = 0;
    std::vector<unsigned char> field; // coarser and linear. Red: how much the ground shines, green: distance to the edge of the water, like alpha above, blue: 1 = lava in the nearest hole
    vec2 half{1};                    // the part of the world it covers, around the origin
};
struct Patch { // plants of one part of the map. Vertex: normal = colour, uv = how far it bends, phase of the wind
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    vec2 mid{0};
};

class Ground {
public:
    // "look" is the entry of the map in data/effects/arenas.json; "paint", "ground", "gapColor" and "foliage" are used
    Ground(const Arena& a, const nlohmann::json& look);

    GroundPicture paint(float texelsPerUnit, const std::atomic<bool>* stop = nullptr) const; // stop: the result is not needed any more
    void walls(std::vector<Vertex>& v, std::vector<uint32_t>& idx) const; // inside of the holes; vertices as in Patch
    std::vector<Patch> foliage(float amount, const std::atomic<bool>* stop = nullptr) const; // amount 0..1

    float gap(vec2 p) const { return m_gap.empty() ? 99.f : sample(m_gap, p); } // distance to the nearest hole, negative inside. Holes at the edge go on outside
    float outside(vec2 p) const;                                               // distance to the edge of the map, positive outside
    bool on(vec2 p, const std::string& layer) const;                           // which paint is on top here
    bool hasGaps() const { return !m_gap.empty(); }
    GapFill fill(vec2 p) const;    // of the nearest hole
    float depth(vec2 p) const { return deep(fill(p)); }
    float depth() const; // of the deepest hole
    bool mixed() const;  // the holes are not all filled with the same
    void surface(GapFill f, std::vector<Vertex>& v, std::vector<uint32_t>& idx) const; // what fills these holes, flat at height 0, for a map with mixed ones

private:
    static float deep(GapFill f) { return f == GapFill::Void ? 7.f : 0.62f; }
    struct Layer {
        std::string name;
        glm::vec3 a{0.1f}, b{0.1f};
        float scale = 1, angle = 0;
        int pattern = 0;
        enum { All, Box, Circle, Ring, Line } shape = All;
        std::vector<vec2> line;
        Obb box;
        float width = 1, rough = 0.25f, gloss = 0, noise = -1, noiseScale = 0.1f;
        enum { Anywhere, Walls, Water, Gaps, Edge } near_ = Anywhere;
        float within = 1;
        int copies = 1;
        struct Reach { vec2 mid; float far2; }; // beyond this distance, squared, a copy makes no difference
        std::vector<Reach> reach;               // one for each copy of the shape
    };
    Layer layer(const nlohmann::json& j) const;
    static void measure(Layer& l); // fills in "reach"
    float distance(const Layer& l, vec2 p) const; // negative inside
    const Layer& top(vec2 p, float& edge) const;
    glm::vec3 color(const Layer& l, vec2 p) const;
    float sample(const std::vector<float>& f, vec2 p) const;

    const Arena& m_arena;
    const nlohmann::json& m_look;
    std::vector<Layer> m_layers;
    vec2 m_half; // of the coarse grids below
    int m_w = 0, m_h = 0;
    std::vector<float> m_gap, m_wall, m_water;
    std::vector<Gap> m_holes; // those at the edge go on outside
};

} // namespace wz
