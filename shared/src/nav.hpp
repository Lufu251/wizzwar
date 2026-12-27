// Ways across a map: where a wizard can stand, how far it is, and the shortest way around everything. Used by bots and by the map tests.
#pragma once
#include "arena.hpp"
#include <span>

namespace wz {

class NavGrid {
public:
    static constexpr float kCell = 0.5f;
    explicit NavGrid(const Arena& arena);

    const Arena& a;
    int w, h;
    std::vector<char> open; // a wizard fits here
    vec2 at(int i) const { return vec2(float(i % w), float(i / w)) * kCell - a.half; }
    int cell(vec2 p) const {
        glm::ivec2 c = glm::clamp(glm::ivec2(glm::round((p + a.half) / kCell)), glm::ivec2(0), glm::ivec2(w - 1, h - 1));
        return c.y * w + c.x;
    }
    int openCell(vec2 p) const; // the closest one, -1 = none within a few units

    // Walking distance from the start cells to everywhere, -1 = unreachable. Cells within r of "closed" count as blocked.
    std::vector<float> flood(const std::vector<int>& from, vec2 closed = {999, 999}, float r = 0) const;

    struct Avoid { vec2 pos; float radius, cost; }; // every unit walked in here counts as this many more. A wizard who starts inside gets out
    // The corners of the way, the last one is the goal or the open place closest to it. Empty: there is no way. walls: raised by spells
    std::vector<vec2> path(vec2 from, vec2 to, std::span<const Avoid> avoid = {}, std::span<const Obb> walls = {}) const;
    // Whether one can walk straight from one place to the other
    bool straight(vec2 from, vec2 to, std::span<const Avoid> avoid = {}, std::span<const Obb> walls = {}) const;

private:
    std::vector<float> m_edge; // extra cost next to a gap: nobody walks there without a reason
};

} // namespace wz
