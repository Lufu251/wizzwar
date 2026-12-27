#include "dressing.hpp"
#include "geometry.hpp"
#include "ground.hpp"
#include <map>
#include <random>
#include <stdexcept>

namespace wz {
using nlohmann::json;

namespace {

glm::vec3 up(vec2 p, float y) { return {p.x, y, p.y}; }

struct MeshOut {
    std::vector<Vertex>& v;
    std::vector<uint32_t>& idx;
    void tri(glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        glm::vec3 n = glm::cross(b - a, c - a), mid = (a + b + c) / 3.f - glm::vec3(0, 0.5f, 0);
        if (glm::dot(n, n) < 1e-12f) return;
        if (glm::dot(n, mid) < 0) std::swap(b, c), n = -n; // all shapes are roughly convex around their middle
        for (glm::vec3 q : {a, b, c}) idx.push_back(uint32_t(v.size())), v.push_back({q, glm::normalize(n), {0.5f, 0.5f}});
    }
    // Rings of points from bottom to top, closed at the top
    void lathe(const std::vector<std::vector<glm::vec3>>& rings) {
        for (size_t r = 0; r + 1 < rings.size(); ++r)
            for (size_t i = 0; i < rings[r].size(); ++i) {
                size_t j = (i + 1) % rings[r].size();
                tri(rings[r][i], rings[r + 1][i], rings[r + 1][j]);
                tri(rings[r][i], rings[r + 1][j], rings[r][j]);
            }
        glm::vec3 top{0};
        for (glm::vec3 p : rings.back()) top += p / float(rings.back().size());
        for (size_t i = 0; i < rings.back().size(); ++i) tri(rings.back()[i], top, rings.back()[(i + 1) % rings.back().size()]);
    }
};

} // namespace

void makeShape(Shape s, std::vector<Vertex>& v, std::vector<uint32_t>& idx) {
    MeshOut out{v, idx};
    std::mt19937 rng(9);
    auto rnd = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    auto ring = [](int n, float r, float y, float turn = 0) {
        std::vector<glm::vec3> p;
        for (int i = 0; i < n; ++i) p.push_back(up(dirFromAngle(2 * kPi * (float(i) + turn) / float(n)) * r, y));
        return p;
    };
    auto square = [](float r, float y) { return std::vector<glm::vec3>{{r, y, r}, {-r, y, r}, {-r, y, -r}, {r, y, -r}}; };
    switch (s) {
    case Shape::Cube: out.lathe({square(1, 0), square(1, 1)}); break;
    case Shape::Brick: out.lathe({square(1, 0), square(1, 0.86f), square(0.93f, 1)}); break;
    case Shape::Drum: out.lathe({ring(20, 1, 0), ring(20, 1, 0.9f), ring(20, 0.95f, 1)}); break;
    case Shape::Disc: out.lathe({ring(56, 1, 0), ring(56, 1, 1)}); break;
    case Shape::Prism: out.lathe({ring(6, 0.9f, 0), ring(6, 1, 0.62f), ring(6, 0.12f, 1)}); break;
    case Shape::Cone: out.lathe({ring(5, 1, 0), ring(5, 0.08f, 1)}); break;
    case Shape::Cliff: {
        std::vector<std::vector<glm::vec3>> r{ring(11, 1, 0), ring(11, 0.98f, 0.26f), ring(11, 0.88f, 0.31f), ring(11, 0.86f, 0.62f), ring(11, 0.70f, 0.68f), ring(11, 0.62f, 0.95f), ring(11, 0.30f, 1)};
        for (size_t i = 0; i < 11; ++i) { // the same corner is far out or far in all the way up: ribs instead of a drum
            const float rib = i % 2 ? rnd(0.84f, 0.92f) : 1;
            for (size_t k = 1; k < r.size(); ++k) r[k][i] *= glm::vec3(rib * rnd(0.95f, 1), 1, rib * rnd(0.95f, 1)), r[k][i].y += rnd(-0.035f, 0.035f);
        }
        out.lathe(r);
        break;
    }
    case Shape::CliffBox: {
        auto rect = [&](float y, float in, float rough) {
            std::vector<glm::vec3> p;
            const vec2 c[4] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
            for (int side = 0; side < 4; ++side)
                for (int i = 0; i < 4; ++i) {
                    vec2 q = glm::mix(c[side], c[(side + 1) % 4], float(i) / 4) * (in - rnd(0, rough));
                    p.push_back(up(q, y + rnd(-1, 1) * rough * 0.9f));
                }
            return p;
        };
        out.lathe({rect(0, 1, 0), rect(0.36f, 1, 0.07f), rect(0.42f, 0.92f, 0.03f), rect(0.80f, 0.90f, 0.08f), rect(0.88f, 0.78f, 0.05f), rect(0.95f, 0.34f, 0.04f)});
        break;
    }
    case Shape::Peak: { // a crag: few large faces and a tip that is not in the middle
        std::vector<std::vector<glm::vec3>> r{ring(7, 1, 0), ring(7, 0.80f, 0.42f), ring(7, 0.44f, 0.78f), ring(7, 0.10f, 1)};
        for (size_t k = 0; k < r.size(); ++k)
            for (glm::vec3& p : r[k]) {
                if (k && k < 3) p *= glm::vec3(rnd(0.80f, 1), 1, rnd(0.80f, 1)), p.y += rnd(-0.09f, 0.09f);
                p += glm::vec3(0.16f, 0, 0.08f) * p.y * (k ? 1.f : 0.f);
            }
        out.lathe(r);
        break;
    }
    default: throw std::logic_error("made by the scene");
    }
}

namespace {

struct Dresser {
    const Arena& a;
    const json& look;
    const std::function<Bounds(const std::string&)>& bounds;
    const Ground& ground;
    Dressing out;
    std::mt19937 rng{23};

    // The block that is being built: its frame, half sizes and height
    glm::mat4 frame{1};
    vec2 half{1};
    float h = 1;
    bool round = false;
    Material material = Material::Dull; // of what is being put down

    float rnd(float lo = 0, float hi = 1) { return std::uniform_real_distribution<float>(lo, hi)(rng); }
    static glm::vec3 vec(const json& j, const char* key, glm::vec3 fallback) {
        if (!j.contains(key)) return fallback;
        return {j[key].at(0).get<float>(), j[key].at(1).get<float>(), j[key].at(2).get<float>()};
    }
    glm::vec3 vary(glm::vec3 c, float amount) { return c * rnd(1 - amount, 1 + amount); }

    Piece& put(Shape s, glm::vec3 pos, glm::vec3 scale, glm::vec3 color, float turn = 0, glm::vec3 lean = {0, 0, 0}) {
        Piece p;
        p.shape = s;
        p.m = glm::translate(frame, pos);
        if (lean.y != 0) p.m = glm::rotate(p.m, lean.y, glm::normalize(glm::vec3(lean.z, 0, -lean.x))); // falls towards (x, z)
        p.m = glm::scale(glm::rotate(p.m, turn, {0, 1, 0}), scale);
        p.color = color;
        p.material = material;
        p.reach = glm::length(scale);
        out.pieces.push_back(p);
        return out.pieces.back();
    }
    // A model stretched to fill a space standing at pos
    void fill(const std::string& name, glm::vec3 pos, glm::vec3 to, float turn = 0, glm::vec3 tint = {1, 1, 1}) {
        Bounds b = bounds(name);
        glm::vec3 s = b.hi - b.lo;
        if (s.x <= 0) return;
        Piece p;
        p.model = name;
        p.material = material;
        p.color = tint;
        p.m = glm::scale(glm::rotate(glm::translate(frame, pos), turn, {0, 1, 0}), to / s) * glm::translate(glm::mat4(1), -glm::vec3((b.lo.x + b.hi.x) / 2, b.lo.y, (b.lo.z + b.hi.z) / 2));
        p.reach = glm::length(to);
        out.pieces.push_back(p);
    }

    void bricks(const json& s) {
        glm::vec3 color = vec(s, "color", {0.3f, 0.3f, 0.35f}), moss = vec(s, "moss", {0.10f, 0.20f, 0.08f});
        float unit = s.value("brick", 1.f), vary_ = s.value("vary", 0.16f), broken = s.value("broken", 0.f), mossy = s.value("mossy", 0.f);
        int rows = std::max(1, int(std::lround(h / (0.62f * unit))));
        float rowH = h / float(rows);
        bool crenel = s.value("crenel", false) && rows > 1;
        if (rows == 1) broken = 0; // a gap in a low wall would look like a way out
        auto grow = [&](glm::vec3 p, float r) {
            if (rnd() >= mossy) return;
            vec2 mid{rnd(-0.3f, 0.3f), rnd(-0.3f, 0.3f)};
            for (int k = 0; k < 4; ++k) {
                float q = r * rnd(0.22f, 0.5f);
                put(Shape::Rock, p + up(mid * r + dirFromAngle(rnd(0, 6.28f)) * r * 0.45f, 0), glm::vec3(q, 0.045f, q * rnd(0.6f, 1)), vary(moss, 0.25f), rnd(0, 6)).as(Material::Dull).shadow = false;
            }
        };
        if (round) {
            put(Shape::Drum, {0, 0, 0}, {half.x * 0.93f, h - rowH * 1.05f, half.x * 0.93f}, color * 0.45f);
            int n = std::max(6, int(std::lround(2 * kPi * half.x / (0.95f * unit))));
            float deep = std::min(0.3f, half.x * 0.3f), w = kPi * half.x / float(n) * 0.97f;
            for (int r = 0; r < rows; ++r)
                for (int i = 0; i < n; ++i) {
                    if (r == rows - 1 && (crenel ? i % 2 : rnd() < broken)) continue;
                    float ang = 2 * kPi * (float(i) + (r % 2 ? 0.5f : 0)) / float(n);
                    vec2 d = dirFromAngle(ang) * (half.x - deep - rnd(0, 0.05f));
                    put(Shape::Brick, up(d, float(r) * rowH), {deep, rowH * 0.96f, w}, vary(color, vary_), -ang);
                    if (r == rows - 1) grow(up(d, h), 0.4f);
                }
            put(Shape::Drum, {0, h - rowH * 1.05f, 0}, {half.x * 0.78f, rowH * 0.5f, half.x * 0.78f}, color * 0.8f);
            return;
        }
        bool thin = std::min(half.x, half.y) <= 1.05f;
        float deep = thin ? std::min(half.x, half.y) : 0.45f;
        put(Shape::Cube, {0, 0, 0}, {half.x - 0.07f, std::max(0.1f, h - rowH * 1.05f), half.y - 0.07f}, color * 0.42f);
        // One face, or the whole wall if it is thin: bricks along "along" at the distance "off" from the middle
        auto face = [&](bool alongX, float off, float len) {
            for (int r = 0; r < rows; ++r) {
                float x = -len, first = r % 2 ? 0.55f : 1;
                while (x < len - 0.01f) {
                    float w = std::min(rnd(0.95f, 1.5f) * unit * first, 2 * len);
                    first = 1;
                    if (len - x - w < 0.45f * unit) w = len - x;
                    float mid = x + w / 2, in = rnd(0, 0.045f);
                    bool top = r == rows - 1;
                    int tooth = int(std::floor((mid + len) / (1.3f * unit)));
                    if (!top || !(crenel ? tooth % 2 : rnd() < broken)) {
                        glm::vec3 p = alongX ? glm::vec3(mid, float(r) * rowH, off) : glm::vec3(off, float(r) * rowH, mid);
                        glm::vec3 sz = alongX ? glm::vec3(w / 2 * 0.98f, rowH * 0.97f, deep - in) : glm::vec3(deep - in, rowH * 0.97f, w / 2 * 0.98f);
                        put(Shape::Brick, p, sz, vary(color, vary_));
                        if (top) grow(p + glm::vec3(0, rowH, 0), 0.55f);
                        else if (r == 0 && rnd() < mossy * 0.6f) { // moss at the foot
                            float side = rnd() < 0.5f ? -1.f : 1.f, reach = (alongX ? half.y : half.x);
                            glm::vec3 q = alongX ? glm::vec3(mid, 0.05f, side * reach) : glm::vec3(side * reach, 0.05f, mid);
                            put(Shape::Rock, q, {rnd(0.25f, 0.5f), rnd(0.08f, 0.16f), rnd(0.25f, 0.5f)}, vary(moss, 0.25f), rnd(0, 6)).as(Material::Dull).shadow = false;
                        }
                    }
                    x += w;
                }
            }
        };
        if (thin) face(half.x >= half.y, 0, std::max(half.x, half.y));
        else {
            for (float side : {-1.f, 1.f}) face(true, side * (half.y - deep), half.x), face(false, side * (half.x - deep), half.y - 2 * deep);
            glm::vec3 roof = vec(s, "roof", color * 0.8f);
            int nx = std::max(1, int(half.x / 0.9f)), nz = std::max(1, int(half.y / 0.9f));
            vec2 in = half - 2 * deep, cell = in / vec2(float(nx), float(nz));
            for (int z = 0; z < nz; ++z)
                for (int x = 0; x < nx; ++x)
                    put(Shape::Brick, {-in.x + (2 * float(x) + 1) * cell.x, h - rowH * 1.06f, -in.y + (2 * float(z) + 1) * cell.y}, {cell.x * 0.97f, rnd(0.10f, 0.18f), cell.y * 0.97f}, vary(roof, 0.12f));
        }
        if (s.contains("window") && !thin) { // lit windows
            glm::vec3 glow = vec(s, "window", {1, 0.5f, 0.2f});
            for (float side : {-1.f, 1.f})
                for (float x = -half.x + 1.8f; x < half.x - 1; x += 2.4f) {
                    Piece& p = put(Shape::Brick, {x, h * 0.42f, side * (half.y - 0.02f)}, {0.26f, 0.85f, 0.04f}, {0.02f, 0.015f, 0.01f});
                    p.glow = glow * rnd(0.6f, 1);
                    p.shadow = false;
                }
        }
        if (s.contains("banner") && std::max(half.x, half.y) > 2.2f) { // blue in the west, red in the east: helps to find the way
            vec2 at{frame[3].x, frame[3].z};
            std::string name = s["banner"].at(at.x < 0 ? 0 : 1);
            bool alongX = half.x >= half.y;
            for (float side : {-1.f, 1.f}) {
                glm::vec3 p = alongX ? glm::vec3(0, h * 0.12f, side * (half.y + 0.08f)) : glm::vec3(side * (half.x + 0.08f), h * 0.12f, 0);
                fill(name, p, {1.2f, h * 0.68f, 0.14f}, alongX ? (side > 0 ? 0 : kPi) : side * kPi / 2);
            }
        }
    }

    void rock(const json& s) {
        glm::vec3 color = vec(s, "color", {0.2f, 0.19f, 0.24f});
        if (round) {
            put(Shape::Cliff, {0, 0, 0}, {half.x, h, half.x}, vary(color, 0.1f), rnd(0, 6));
            const float turn = rnd(0, 6);
            for (int i = 0; i < 3; ++i) { // peaks of different heights
                const float r = half.x * rnd(0.34f, 0.46f), k = i ? rnd(0.75f, 1.05f) : 1.35f;
                put(Shape::Peak, up(dirFromAngle(turn + float(i) * 2.1f) * half.x * 0.30f, h * 0.5f), {r * 1.25f, h * (k - 0.42f), r * 1.25f}, vary(color, 0.12f) * 1.06f, rnd(0, 6));
            }
        } else {
            int n = std::max(1, int(std::lround(std::max(half.x, half.y) / 2.6f)));
            bool alongX = half.x >= half.y;
            for (int i = 0; i < n; ++i) {
                float w = std::max(half.x, half.y) / float(n), c = (2 * float(i) + 1 - float(n)) * w;
                float tall = h * (n > 1 ? rnd(0.82f, 1.12f) : 1);
                put(Shape::CliffBox, alongX ? glm::vec3(c, 0, 0) : glm::vec3(0, 0, c), alongX ? glm::vec3(w, tall * 0.86f, half.y) : glm::vec3(half.x, tall * 0.86f, w), vary(color, 0.12f));
                // Ledges and a peak on top, turned a little, so that it does not look like a box
                const float small = std::min(w, std::min(half.x, half.y));
                for (int k = 0; k < 3; ++k) {
                    const float r = small * rnd(0.55f, 0.78f) * (k ? 1.f : 1.2f), room = std::max(0.f, w * 0.88f - r), side = std::max(0.f, std::min(half.x, half.y) * 0.88f - r);
                    const vec2 p{c + (k == 2 ? 1.f : k ? -1.f : rnd(-0.4f, 0.4f)) * room * rnd(0.7f, 1), rnd(-1, 1) * side};
                    put(Shape::Peak, up(alongX ? p : vec2(p.y, p.x), tall * 0.55f), {r, tall * (k ? rnd(0.46f, 0.62f) : rnd(0.72f, 0.95f)), r}, vary(color, 0.12f) * 1.05f, rnd(0, 6));
                }
            }
        }
        if (s.contains("crystals") && std::min(half.x, half.y) > 1.5f) { // a few grow out of the top
            glm::vec3 c = vec(s, "crystals", {0.2f, 0.6f, 0.9f});
            for (int i = 0, n = 2 + int(rnd(0, 2.9f)); i < n; ++i) {
                vec2 d = dirFromAngle(rnd(0, 2 * kPi)) * rnd(0.3f, 0.6f);
                float r = rnd(0.16f, 0.3f);
                put(Shape::Prism, up(d * half, h * 0.8f), {r, rnd(0.9f, 1.7f), r}, c * 0.5f, rnd(0, 1), {d.x, 0.35f, d.y}).as(Material::Ice).glow = c * 0.32f;
            }
        }
    }

    void crystal(const json& s) {
        glm::vec3 color = vec(s, "color", {0.16f, 0.5f, 0.85f}), base = vec(s, "base", {0.2f, 0.19f, 0.25f});
        if (rnd() < 0.5f) color = vec(s, "color2", color);
        float glow = s.value("glow", 0.35f);
        auto shard = [&](vec2 p, float r, float tall, glm::vec3 lean) {
            put(Shape::Prism, up(p, 0), {r, tall, r}, vary(color, 0.18f), rnd(0, 1), lean).as(Material::Ice).glow = color * glow * rnd(0.7f, 1.1f);
        };
        if (round) {
            put(Shape::Cliff, {0, 0, 0}, {half.x, std::min(0.55f, h * 0.2f), half.x}, base, rnd(0, 6));
            shard({0, 0}, half.x * 0.62f, h, {0, 0, 0});
            int n = half.x > 1.6f ? 8 : 6;
            for (int i = 0; i < n; ++i) {
                vec2 d = dirFromAngle(2 * kPi * (float(i) + rnd(-0.2f, 0.2f)) / float(n));
                shard(d * half.x * 0.62f, half.x * rnd(0.3f, 0.36f), h * rnd(0.36f, 0.68f), {d.x, rnd(0.03f, 0.10f), d.y});
            }
        } else {
            put(Shape::CliffBox, {0, 0, 0}, {half.x, 0.5f, half.y}, base);
            bool alongX = half.x >= half.y;
            float len = std::max(half.x, half.y), r = std::min(half.x, half.y);
            int n = std::max(2, int(std::ceil(len / (r * 0.72f))));
            for (int i = 0; i < n; ++i) {
                float c = -len + r * 0.95f + (2 * len - 1.9f * r) * float(i) / float(n - 1);
                vec2 p{c, rnd(-0.05f, 0.05f)};
                shard(alongX ? p : vec2(p.y, p.x), r * rnd(0.84f, 0.93f), h * rnd(0.7f, 1.12f), {rnd(-1, 1), rnd(0.01f, 0.09f), rnd(-1, 1)});
            }
        }
        if (s.contains("light")) out.lights.push_back({glm::vec3(frame[3]) + glm::vec3(0, std::min(h * 0.5f, 2.2f), 0), color, s["light"].at(0).get<float>() * std::min(1.8f, 0.6f + half.x * 0.4f), s["light"].at(1).get<float>()});
    }

    void hedge(const json& s) {
        glm::vec3 color = vec(s, "color", {0.08f, 0.2f, 0.08f}), flower = vec(s, "flower", {0.9f, 0.85f, 0.95f});
        float flowers = s.value("flowers", 0.05f);
        put(Shape::Cube, {0, 0, 0}, {std::max(0.1f, half.x - 0.12f), h * 0.86f, std::max(0.1f, half.y - 0.12f)}, color * 0.5f);
        auto leaf = [&](glm::vec3 p, float r) {
            put(Shape::Blob, p, glm::vec3(r, r * 0.9f, r), vary(color, 0.3f), rnd(0, 6)).shadow = p.y > h * 0.5f;
            if (rnd() < flowers) {
                Piece& f = put(Shape::Blob, p + glm::vec3(rnd(-0.1f, 0.1f), r * 0.95f, rnd(-0.1f, 0.1f)), glm::vec3(0.09f), flower);
                f.glow = flower * 0.12f;
                f.shadow = false;
            }
        };
        float r = std::min({0.42f, half.x, half.y});
        int layers = std::max(1, int(std::lround(h / 0.62f)));
        for (int l = 0; l < layers; ++l) {
            float y = h * (float(l) + 0.55f) / float(layers);
            bool top = l == layers - 1;
            for (float x = -half.x + r; x <= half.x - r + 0.01f; x += std::min(0.62f, std::max(0.05f, 2 * (half.x - r) + 0.1f)))
                for (float z = -half.y + r; z <= half.y - r + 0.01f; z += std::max(0.2f, std::min(0.62f, 2 * (half.y - r)))) {
                    bool rim = x < -half.x + r + 0.3f || x > half.x - r - 0.62f || z < -half.y + r + 0.3f || z > half.y - r - 0.62f;
                    if (top || rim) leaf({x, y, z}, r * rnd(0.88f, 1.05f));
                }
        }
    }

    void pillar(const json& s) {
        glm::vec3 color = vec(s, "color", {0.4f, 0.4f, 0.46f});
        float r = half.x;
        put(Shape::Drum, {0, 0, 0}, {r, 0.34f, r}, vary(color, 0.1f) * 0.9f);
        int n = std::max(2, int(std::lround((h - 0.6f) / 0.85f)));
        float each = (h - 0.62f) / float(n);
        for (int i = 0; i < n; ++i) put(Shape::Drum, {rnd(-0.02f, 0.02f), 0.34f + float(i) * each, rnd(-0.02f, 0.02f)}, {r * 0.84f, each * 0.985f, r * 0.84f}, vary(color, 0.1f), rnd(0, 1));
        if (rnd() < s.value("broken", 0.f)) put(Shape::Rock, {0, h - 0.35f, 0}, {r * 0.75f, 0.4f, r * 0.7f}, color * 0.85f, rnd(0, 6));
        else put(Shape::Drum, {0, h - 0.28f, 0}, {r, 0.28f, r}, vary(color, 0.08f) * 1.05f);
        if (rnd() < s.value("mossy", 0.f)) {
            glm::vec3 moss = vec(s, "moss", {0.10f, 0.20f, 0.08f});
            float turn = rnd(0, 6);
            for (int i = 0; i < 7; ++i) put(Shape::Rock, up(dirFromAngle(turn + float(i) * 0.4f) * r * 0.86f, 0.3f + float(i) * (h - 0.6f) / 7), {0.2f, 0.17f, 0.2f}, vary(moss, 0.25f), rnd(0, 6)).as(Material::Dull).shadow = false;
        }
    }

    void rubble(const json& s) {
        glm::vec3 color = vec(s, "color", {0.3f, 0.29f, 0.32f});
        put(Shape::CliffBox, {0, 0, 0}, {half.x, h * 0.55f, half.y}, color * 0.7f);
        bool alongX = half.x >= half.y;
        float len = std::max(half.x, half.y), w = std::min(half.x, half.y);
        int n = std::max(2, int(std::lround(len / 0.42f)));
        for (int i = 0; i < n; ++i) {
            float c = (len - 0.4f) * (2 * float(i) / float(n - 1) - 1), o = rnd(-0.2f, 0.2f) * w;
            put(i % 3 ? Shape::Rock : Shape::Brick, up(alongX ? vec2(c, o) : vec2(o, c), h * (i % 3 ? 0.6f : 0.35f)), glm::vec3(rnd(0.32f, 0.42f), h * 0.42f, std::min(w * 0.85f, 0.42f)), vary(color, 0.2f), i % 3 ? rnd(0, 6) : rnd(-0.3f, 0.3f), {rnd(-1, 1), 0.15f, rnd(-1, 1)});
        }
    }

    void tree(const json& s) {
        glm::vec3 bark = vec(s, "bark", {0.16f, 0.11f, 0.08f}), leaf = vec(s, "leaf", {0.12f, 0.26f, 0.1f}), blossom = vec(s, "blossom", leaf);
        float r = half.x;
        put(Shape::Cliff, {0, 0, 0}, {r, 0.7f, r}, bark * 0.8f, rnd(0, 6));
        for (int i = 0; i < 9; ++i) { // roots, within the outline
            vec2 d = dirFromAngle(2 * kPi * float(i) / 9);
            put(Shape::Cone, up(d * r * 0.62f, 0), {r * 0.36f, 1.7f, r * 0.36f}, vary(bark, 0.15f), rnd(0, 6), {-d.x, 0.32f, -d.y});
        }
        vec2 at{0, 0};
        int n = 6;
        for (int i = 0; i < n; ++i) {
            float t = float(i) / float(n), rr = r * glm::mix(0.74f, 0.42f, t);
            put(Shape::Drum, up(at, t * h), {rr, h / float(n) * 1.08f, rr}, vary(bark, 0.12f), rnd(0, 1));
            at += vec2(rnd(-0.12f, 0.12f), rnd(-0.12f, 0.12f));
        }
        glm::vec3 foot(frame[3]);
        out.covers.push_back({foot + glm::vec3(-3.3f, h * 0.75f, -3.3f), foot + glm::vec3(3.3f, h + 2, 3.3f)});
        for (int i = 0; i < 7; ++i) { // branches, and leaves high above everybody
            float ang = 2 * kPi * (float(i) + rnd(-0.2f, 0.2f)) / 7, len = rnd(1.9f, 2.9f);
            vec2 d = dirFromAngle(ang);
            float y = h * rnd(0.72f, 0.95f);
            put(Shape::Cone, up(at * 0.7f, y), {0.2f, len, 0.2f}, bark, 0, {d.x, 1.05f, d.y});
            for (int k = 0; k < 4; ++k) {
                vec2 q = at + d * len * rnd(0.6f, 1.05f) + vec2(rnd(-0.6f, 0.6f), rnd(-0.6f, 0.6f));
                float b = rnd(0.42f, 0.8f);
                put(Shape::Blob, up(q, y + len * 0.5f + rnd(-0.4f, 0.4f)), {b, b * 0.72f, b}, vary(rnd() < 0.4f ? blossom : leaf, 0.25f), rnd(0, 6));
            }
        }
    }

    void beacon(const json& s) { // stepped foot, column and a bowl for the fire (the fire itself is a "brazier" in "decor")
        glm::vec3 color = vec(s, "color", {0.4f, 0.38f, 0.36f}), metal = vec(s, "metal", {0.45f, 0.30f, 0.12f});
        float r = half.x;
        put(Shape::Drum, {0, 0, 0}, {r, 0.55f, r}, vary(color, 0.06f));
        put(Shape::Drum, {0, 0.55f, 0}, {r * 0.86f, 0.5f, r * 0.86f}, vary(color, 0.06f));
        for (int i = 0; i < 4; ++i) put(Shape::Drum, {0, 1.05f + float(i) * (h - 2.1f) / 4, 0}, {r * 0.62f, (h - 2.1f) / 4 * 0.985f, r * 0.62f}, vary(color, 0.08f), float(i) * 0.1f);
        for (int i = 0; i < 6; ++i) {
            float ang = 2 * kPi * float(i) / 6;
            put(Shape::Brick, up(dirFromAngle(ang) * r * 0.66f, 1.05f), {0.12f, h - 2.4f, 0.2f}, metal, -ang).as(Material::Metal);
        }
        put(Shape::Drum, {0, h - 1.05f, 0}, {r * 0.95f, 0.3f, r * 0.95f}, metal).as(Material::Metal);
        put(Shape::Drum, {0, h - 0.75f, 0}, {r * 1.02f, 0.5f, r * 1.02f}, metal * 0.7f).as(Material::Metal);
    }

    void well(const json& s) { // a rim, shining water, and a ring of standing stones around it, dense enough that nobody expects a spell to get through
        glm::vec3 color = vec(s, "color", {0.4f, 0.4f, 0.5f}), water = vec(s, "water", {0.3f, 0.6f, 1.0f});
        const float r = half.x;
        put(Shape::Drum, {0, 0, 0}, {r, 0.4f, r}, vary(color, 0.05f));
        put(Shape::Drum, {0, 0.4f, 0}, {r * 0.7f, 0.42f, r * 0.7f}, vary(color, 0.05f) * 0.8f);
        put(Shape::Disc, {0, 0.84f, 0}, {r * 0.58f, 0.02f, r * 0.58f}, water).as(Material::Ice).glow = water * s.value("glow", 1.f);
        for (int i = 0; i < 7; ++i) {
            const float turn = 2 * kPi * (float(i) + 0.5f) / 7;
            put(Shape::Brick, up(dirFromAngle(turn) * r * 0.82f, 0), {r * 0.13f, h * (i % 2 ? 0.86f : 1.f), r * 0.27f}, vary(color, 0.1f), -turn);
        }
    }

    void volcano(const json& s) { // for the horizon
        glm::vec3 color = vec(s, "color", {0.10f, 0.07f, 0.07f}), hot = vec(s, "hot", {2.2f, 0.62f, 0.08f});
        for (int i = 0; i < 4; ++i) {
            const float k = float(i) / 4, r = half.x * (1 - 0.72f * k);
            put(i == 3 ? Shape::Cliff : Shape::Peak, {0, h * k * 0.9f, 0}, {r, h * (i == 3 ? 0.42f : 0.6f), r}, vary(color, 0.12f) * (0.8f + 0.3f * k), rnd(0, 6));
        }
        put(Shape::Disc, {0, h * 1.06f, 0}, {half.x * 0.17f, h * 0.05f, half.x * 0.17f}, {0.1f, 0.02f, 0.01f}).as(Material::Dull).glow = hot;
        for (int i = 0; i < 5; ++i) { // streams on the side that the camera sees
            const float turn = kPi / 2 + (float(i) - 2) * 0.42f + rnd(-0.1f, 0.1f), from = 1.02f, to = rnd(0.30f, 0.62f);
            for (float y = from; y > to; y -= 0.07f) {
                const float r = half.x * (1 - 0.72f * std::min(1.f, y)) * 0.86f;
                put(Shape::Rock, up(dirFromAngle(turn + 0.10f * std::sin(y * 9 + float(i))) * (r + 0.25f), h * y), {0.34f, h * 0.055f, 0.34f}, {0.1f, 0.02f, 0.01f}, rnd(0, 6)).as(Material::Dull).glow = hot * (0.35f + 0.65f * (y - to) / (from - to));
            }
        }
        out.lights.push_back({glm::vec3(frame[3]) + glm::vec3(0, h * 1.2f, 0), {1.0f, 0.35f, 0.08f}, 30, half.x * 3});
    }

    void build(const json& s) {
        std::string what = s.at("build");
        static const std::map<std::string, Material> kinds = {{"dull", Material::Dull}, {"stone", Material::Stone}, {"metal", Material::Metal}, {"ice", Material::Ice}, {"cloth", Material::Cloth}};
        const bool grown = what == "hedge" || what == "tree" || what == "model"; // everything else is masonry or rock
        material = s.contains("material") ? kinds.at(s["material"].get<std::string>()) : grown ? Material::Dull : Material::Stone;
        if (what == "bricks") bricks(s);
        else if (what == "rock") rock(s);
        else if (what == "crystal") crystal(s);
        else if (what == "hedge") hedge(s);
        else if (what == "pillar") pillar(s);
        else if (what == "rubble") rubble(s);
        else if (what == "tree") tree(s);
        else if (what == "beacon") beacon(s);
        else if (what == "well") well(s);
        else if (what == "volcano") volcano(s);
        else if (what == "model") {
            const json& names = s.at(round ? "round" : "box");
            size_t pick = s.value("sides", false) ? (frame[3].x < 0 ? 0 : names.size() - 1) : size_t(rnd(0, float(names.size()) - 0.01f)); // sides: the first in the west, the last in the east
            if (s.value("repeat", false) && !round) { // side by side instead of stretched
                Bounds b = bounds(names.at(pick));
                float length = std::max(half.x, half.y) * 2, one = h * (b.hi.x - b.lo.x) / std::max(0.01f, b.hi.y - b.lo.y);
                int n = std::max(1, int(std::lround(length / one)));
                for (int i = 0; i < n; ++i) {
                    float c = length * ((float(i) + 0.5f) / float(n) - 0.5f);
                    fill(names.at(pick), half.x >= half.y ? glm::vec3(c, 0, 0) : glm::vec3(0, 0, c), {length / float(n), h, std::min(half.x, half.y) * 2}, half.x >= half.y ? 0 : kPi / 2, vec(s, "tint", {1, 1, 1}));
                }
                return;
            }
            bool across = s.value("turn", false) && half.x < half.y; // the front looks along the longer side
            float fit = s.value("fit", 1.f); // narrower than the block, for models with corners in a round one
            fill(names.at(pick), {0, 0, 0}, across ? glm::vec3(half.y * 2, h, half.x * 2) : glm::vec3(half.x * 2 * fit, h, half.y * 2 * fit), across ? kPi / 2 : 0, vec(s, "tint", {1, 1, 1}));
            if (s.contains("foot")) { // a solid base, for models that do not fill their block
                glm::vec3 c = vec(s, "foot", {0.3f, 0.3f, 0.3f});
                if (round) put(Shape::Drum, {0, 0, 0}, {half.x, 0.3f, half.x}, c);
                else put(Shape::Brick, {0, 0, 0}, {half.x, 0.3f, half.y}, c);
            }
        } else throw std::runtime_error("unknown build \"" + what + "\"");
    }

    void place(vec2 pos, float angle, vec2 halfSize, float height, bool isRound) {
        frame = glm::rotate(glm::translate(glm::mat4(1), up(pos, 0)), -angle, {0, 1, 0});
        half = halfSize;
        h = height;
        round = isRound;
    }

    void patches() {
        material = Material::Dull;
        for (const json& p : look["patches"]) {
            Obb o;
            o.pos = {p.at("pos").at(0).get<float>(), p.at("pos").at(1).get<float>()};
            bool circle = p.contains("circle");
            o.half = circle ? vec2(p["circle"].get<float>()) : vec2(p.at("box").at(0).get<float>(), p.at("box").at(1).get<float>());
            int n = glm::length(o.pos) > 0.01f ? a.symmetry : 1;
            glm::vec3 c = vec(p, "color", {0.1f, 0.2f, 0.1f});
            for (int i = 0; i < n; ++i) {
                float turn = 2 * kPi * float(i) / float(a.symmetry);
                place({o.pos.x * std::cos(turn) - o.pos.y * std::sin(turn), o.pos.x * std::sin(turn) + o.pos.y * std::cos(turn)}, turn, o.half, 0.05f, circle);
                Piece& q = put(circle ? Shape::Disc : Shape::Cube, {0, 0, 0}, {o.half.x, 0.053f, o.half.y}, c);
                q.prop = q.shadow = false;
                glm::mat4 keep = frame;
                scatter(p.value("tufts", 0), "tuft", vec(p, "tuftColor", c * 1.3f), {0, 0, 0}, [&] { glm::vec4 q = keep * glm::vec4(rnd(-0.96f, 0.96f) * o.half.x, 0, rnd(-0.96f, 0.96f) * o.half.y, 1); return vec2(q.x, q.z); }, circle ? o.half.x : 0, vec2(frame[3].x, frame[3].z));
            }
        }
    }
    // Small things on the ground
    template <class F> void scatter(int count, const std::string& kind, glm::vec3 color, glm::vec3 glow, F&& where, float within = 0, vec2 mid = {0, 0}, const json& spec = json::object()) {
        glm::mat4 keep = frame;
        frame = glm::mat4(1);
        material = kind == "shard" ? Material::Ice : Material::Dull;
        for (int i = 0; i < count; ++i) {
            vec2 p = where();
            if (within > 0 && glm::length(p - mid) > within) continue;
            if (a.blocked(p, 0.12f) || (kind != "pebble" && kind != "lily" && a.inWater(p))) continue;
            if (spec.contains("on") && std::none_of(spec["on"].begin(), spec["on"].end(), [&](const json& l) { return ground.on(p, l); })) continue;
            size_t first = out.pieces.size();
            if (kind == "tuft")
                for (int k = 0; k < 3; ++k) {
                    vec2 d = dirFromAngle(rnd(0, 6.28f));
                    put(Shape::Cone, up(p + d * 0.07f, 0), {0.055f, rnd(0.16f, 0.3f), 0.055f}, vary(color, 0.25f), rnd(0, 6), {d.x, 0.35f, d.y});
                }
            else if (kind == "pebble") put(Shape::Rock, up(p, 0.03f), glm::vec3(rnd(0.10f, 0.24f), rnd(0.06f, 0.13f), rnd(0.10f, 0.22f)), vary(color, 0.2f), rnd(0, 6));
            else if (kind == "leaf") put(Shape::Drum, up(p, 0.045f), glm::vec3(rnd(0.08f, 0.13f), 0.02f, rnd(0.05f, 0.08f)), vary(color, 0.3f), rnd(0, 6));
            else if (kind == "model") {
                const json& names = spec.at("models");
                std::string name = names.at(size_t(rnd(0, float(names.size()) - 0.01f)));
                Bounds b = bounds(name);
                glm::vec3 s = b.hi - b.lo;
                float tall = std::min(0.42f, rnd(spec.at("size").at(0), spec.at("size").at(1))); // never as high as cover
                if (s.y > 0) fill(name, up(p, 0), s * (tall / s.y), rnd(0, 6.28f), vary(color, 0.15f));
            } else if (kind == "lily") { // floats
                if (!a.inWater(p)) continue;
                fill(rnd() < 0.5f ? "waterlily_A" : "waterlily_B", up(p, 0.058f), glm::vec3(rnd(0.5f, 0.85f)) * glm::vec3(1, 0.06f, 1), rnd(0, 6.28f), color);
            } else if (kind == "shard") put(Shape::Prism, up(p, 0), glm::vec3(0.06f, rnd(0.16f, 0.3f), 0.06f), color, rnd(0, 6), {rnd(-1, 1), 0.3f, rnd(-1, 1)});
            else if (kind == "mushroom") {
                float t = rnd(0.12f, 0.22f);
                put(Shape::Drum, up(p, 0), {0.03f, t, 0.03f}, {0.5f, 0.45f, 0.4f}).glow = {0, 0, 0};
                put(Shape::Cone, up(p, t * 0.8f), {t * 0.6f, t * 0.55f, t * 0.6f}, color);
            } else throw std::runtime_error("unknown scatter \"" + kind + "\"");
            for (size_t k = first; k < out.pieces.size(); ++k) out.pieces[k].prop = out.pieces[k].shadow = false, out.pieces[k].glow = glow;
        }
        frame = keep;
    }
    // Single models at chosen places, without collision: behind the edge, or on top of blocks. Repeated like the rest of the map.
    void models() {
        material = Material::Dull;
        for (const json& m : look["models"]) {
            vec2 pos{m.at("pos").at(0).get<float>(), m.at("pos").at(1).get<float>()};
            int n = m.value("once", false) || glm::length(pos) < 0.01f ? 1 : a.symmetry;
            for (int i = 0; i < n; ++i) {
                float turn = 2 * kPi * float(i) / float(a.symmetry), c = std::cos(turn), s = std::sin(turn);
                std::string name = i % 2 && m.contains("model2") ? m["model2"] : m.at("model"); // for the colours of the teams
                Bounds b = bounds(name);
                glm::vec3 size = b.hi - b.lo;
                if (size.y <= 0) continue;
                place({pos.x * c - pos.y * s, pos.x * s + pos.y * c}, turn, {1, 1}, 1, true);
                fill(name, {0, m.value("y", 0.f), 0}, size * (m.at("height").get<float>() / size.y), -m.value("turn", 0.f) * kPi / 180, vec(m, "tint", {1, 1, 1}));
                out.pieces.back().prop = false;
            }
        }
    }
    // Large things behind the edge that tell where one is. Built like a block of the map
    void landmarks() {
        for (const json& l : look["landmarks"]) {
            const json& p = l.at("pos");
            const float size = l.at("size");
            place({p.at(0).get<float>(), p.at(1).get<float>()}, l.value("turn", 0.f) * kPi / 180, vec2(size), l.at("tall"), true);
            const size_t first = out.pieces.size();
            build(l);
            for (size_t q = first; q < out.pieces.size(); ++q) out.pieces[q].prop = false;
        }
    }
    void surround() { // scenery behind the edge of the map, out of reach
        for (const json& e : look["surround"]) {
            float near_ = e.value("from", 3.f), far_ = e.value("to", 12.f);
            for (int i = 0, n = std::min(400, e.at("count").get<int>()); i < n; ++i) {
                float d = rnd(near_, far_), k = rnd(e.at("size").at(0).get<float>(), e.at("size").at(1).get<float>());
                vec2 p;
                float around = rnd(0, 2 * (a.half.x + a.half.y) * 2);
                if (float w = 2 * a.half.x; around < 2 * w) p = {std::fmod(around, w) - a.half.x + rnd(-far_, far_) * 0.5f, (around < w ? -1.f : 1.f) * (a.half.y + d)};
                else p = {(rnd() < 0.5f ? -1.f : 1.f) * (a.half.x + d), rnd(-1, 1) * (a.half.y + far_ * 0.5f)};
                if (a.round) p = dirFromAngle(rnd(0, 2 * kPi)) * (a.radius + d);
                if (ground.gap(p) < k + 0.5f) continue; // not over a chasm
                if (p.y > 0 && ground.outside(p) > 0 && p.y > a.half.y * 0.8f) k *= 0.45f; // stays low between the map and the camera
                place(p, rnd(0, 6.28f), {k, k}, k * e.value("tall", 1.5f), true);
                size_t first = out.pieces.size();
                if (e.contains("models")) {
                    const json& names = e["models"];
                    std::string name = names.at(size_t(rnd(0, float(names.size()) - 0.01f)));
                    Bounds b = bounds(name);
                    fill(name, {0, 0, 0}, (b.hi - b.lo) * k, 0, vary(vec(e, "tint", {1, 1, 1}), 0.12f));
                } else {
                    json s = e;
                    s.erase("light");
                    build(s);
                }
                for (size_t q = first; q < out.pieces.size(); ++q) out.pieces[q].prop = false;
            }
        }
    }
};

} // namespace

Dressing dress(const Arena& a, const json& look, const std::function<Bounds(const std::string&)>& bounds, const Ground& ground) {
    Dresser d{a, look, bounds, ground, {}};
    const json* styles = look.is_object() && look.contains("styles") ? &look["styles"] : nullptr;
    // Plain colours for shapes without a style, so that a new map can be played before it has any art
    static const std::map<std::string, glm::vec3> plain = {
        {"wall", {0.34f, 0.36f, 0.44f}}, {"building", {0.44f, 0.37f, 0.31f}}, {"rock", {0.27f, 0.25f, 0.31f}}, {"crystal", {0.20f, 0.52f, 0.80f}}, {"hedge", {0.15f, 0.34f, 0.16f}},
        {"pillar", {0.48f, 0.48f, 0.55f}}, {"crate", {0.45f, 0.29f, 0.15f}}, {"rubble", {0.40f, 0.36f, 0.32f}}, {"landmark", {0.80f, 0.58f, 0.22f}}};
    for (const Block& b : a.blocks) {
        d.place(b.box.pos, b.box.angle, b.box.half, b.height, b.isCircle);
        std::string kind = b.solid ? b.kind : "border";
        size_t first = d.out.pieces.size();
        auto open = [&] { // the wall around the map stops where a chasm leaves the map
            if (!b.solid && ground.hasGaps()) std::erase_if(d.out.pieces, [&](const Piece& p) { return &p >= d.out.pieces.data() + first && ground.gap({p.m[3].x, p.m[3].z}) < 0.6f; });
        };
        if (styles && styles->contains(kind)) {
            d.build((*styles)[kind]);
            open();
            continue;
        }
        auto c = plain.find(b.kind);
        d.put(b.isCircle ? Shape::Drum : Shape::Cube, {0, 0, 0}, {b.box.half.x, b.height, b.box.half.y}, c == plain.end() ? glm::vec3(0.4f) : c->second);
        open();
    }
    if (!look.is_object()) return std::move(d.out);
    if (look.contains("patches")) d.patches();
    if (look.contains("scatter"))
        for (const json& s : look["scatter"])
            d.scatter(std::min(1500, s.at("count").get<int>()), s.at("kind"), Dresser::vec(s, "color", {0.3f, 0.3f, 0.3f}), Dresser::vec(s, "glow", {0, 0, 0}), [&] { return vec2(d.rnd(-1, 1), d.rnd(-1, 1)) * a.half; }, 0, {0, 0}, s);
    if (look.contains("models")) d.models();
    if (look.contains("landmarks")) d.landmarks();
    if (look.contains("surround")) d.surround();
    return std::move(d.out);
}

} // namespace wz
