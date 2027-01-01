#include "ground.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <random>
#include <stdexcept>
#include <thread>

namespace wz {
using nlohmann::json;

namespace {

constexpr float kCell = 0.25f, kMargin = 16; // of the coarse grids

uint32_t hashInt(int x, int y, uint32_t seed = 0) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
float hash(int x, int y, uint32_t seed = 0) { return float(hashInt(x, y, seed) & 0xffffff) / float(0xffffff); }
float noise(vec2 p, uint32_t seed = 0) { // 0..1
    vec2 i = glm::floor(p), f = p - i;
    f = f * f * (3.f - 2.f * f);
    int x = int(i.x), y = int(i.y);
    return glm::mix(glm::mix(hash(x, y, seed), hash(x + 1, y, seed), f.x), glm::mix(hash(x, y + 1, seed), hash(x + 1, y + 1, seed), f.x), f.y);
}
float fbm(vec2 p, uint32_t seed = 0) { return noise(p, seed) * 0.6f + noise(p * 2.3f + 5.f, seed + 1) * 0.28f + noise(p * 5.1f + 11.f, seed + 2) * 0.12f; }

struct Stone { float id, id2, edge, center; vec2 from; }; // edge: distance to the neighbour, center: to the middle
Stone stones(vec2 p, float jitter) {
    int cx = int(std::floor(p.x)), cy = int(std::floor(p.y));
    float best = 1e9f;
    vec2 mid{0};
    int bx = 0, by = 0;
    vec2 pts[25];
    int n = 0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            vec2 q(float(cx + x) + 0.5f + (hash(cx + x, cy + y, 1) - 0.5f) * jitter, float(cy + y) + 0.5f + (hash(cx + x, cy + y, 2) - 0.5f) * jitter);
            pts[n++] = q;
            float d = glm::dot(q - p, q - p);
            if (d < best) best = d, mid = q, bx = cx + x, by = cy + y;
        }
    float edge = 1e9f;
    for (vec2 q : pts) {
        vec2 d = q - mid;
        float l = glm::dot(d, d);
        if (l > 1e-6f) edge = std::min(edge, glm::dot((mid + q) * 0.5f - p, d) / std::sqrt(l));
    }
    return {hash(bx, by, 3), hash(bx, by, 4), edge, std::sqrt(best), p - mid};
}
float step(float a, float b, float x) {
    float t = glm::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
// Few flat tones with crisp edges instead of a soft gradient: fits the low-poly models
float bands(float n, float count) {
    float v = n * count, f = std::floor(v);
    return (f + step(0.86f, 1, v - f)) / count;
}
glm::vec3 vec(const json& j) { return {j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>()}; }
vec2 vec2Of(const json& j) { return {j.at(0).get<float>(), j.at(1).get<float>()}; }

float signedDistance(const Zone& z, vec2 p) {
    if (z.isCircle) return glm::length(p - z.box.pos) - z.box.half.x;
    vec2 q = glm::abs(toLocal(z.box, p)) - z.box.half;
    return glm::length(glm::max(q, vec2(0))) + std::min(std::max(q.x, q.y), 0.f);
}
vec2 rotate(vec2 p, float a) {
    float c = std::cos(a), s = std::sin(a);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

enum Pattern { Plain, Grass, Dirt, Flagstones, Tiles, Cobble, Snow, Ice, Basalt, Field, Leaves, Planks };
const std::map<std::string, Pattern> kPatterns = {{"plain", Plain}, {"grass", Grass}, {"moss", Grass}, {"dirt", Dirt}, {"sand", Dirt}, {"rock", Dirt}, {"flagstones", Flagstones}, {"tiles", Tiles},
    {"cobble", Cobble}, {"snow", Snow}, {"ice", Ice}, {"basalt", Basalt}, {"ash", Dirt}, {"field", Field}, {"leaves", Leaves}, {"planks", Planks}};

} // namespace

Ground::Ground(const Arena& a, const json& look) : m_arena(a), m_look(look) {
    m_half = a.half + kMargin;
    m_w = int(m_half.x * 2 / kCell) + 1;
    m_h = int(m_half.y * 2 / kCell) + 1;
    auto grid = [&](auto&& f) {
        std::vector<float> g(size_t(m_w) * size_t(m_h));
        for (int y = 0; y < m_h; ++y)
            for (int x = 0; x < m_w; ++x) g[size_t(y) * size_t(m_w) + size_t(x)] = f(vec2(float(x), float(y)) * kCell - m_half);
        return g;
    };
    for (const Gap& g : a.gaps) {
        Zone z = g.zone;
        vec2 x = glm::abs(dirFromAngle(z.box.angle)), h = z.isCircle ? z.box.half : vec2(x.x * z.box.half.x + x.y * z.box.half.y, x.y * z.box.half.x + x.x * z.box.half.y);
        for (int k = 0; k < 2 && !z.isCircle && !a.round && std::min(x.x, x.y) < 0.01f; ++k) // a chasm at the edge of the map does not end there
            if (std::abs(z.box.pos[k]) + h[k] > a.half[k] - 0.5f) {
                float side = z.box.pos[k] < 0 ? -1.f : 1.f, in = std::abs(z.box.pos[k]) - h[k], out = m_half[k] + 6;
                z.box.angle = 0;
                h[k] = (out - in) / 2;
                z.box.pos[k] = side * (in + out) / 2;
                z.box.half = h;
            }
        m_holes.push_back({z, g.fill});
    }
    if (!m_holes.empty())
        m_gap = grid([&](vec2 p) {
            float d = 20;
            for (const Gap& g : m_holes) d = std::min(d, signedDistance(g.zone, p));
            return d + (noise(p * 1.1f, 9) - 0.5f) * 0.24f; // not quite straight
        });
    if (!a.water.empty())
        m_water = grid([&](vec2 p) {
            float d = 20;
            for (const Zone& z : a.water) d = std::min(d, signedDistance(z, p));
            return d;
        });
    m_wall = grid([&](vec2 p) {
        float d = std::abs(outside(p));
        for (const Obstacle& o : a.obstacles)
            if (!o.gap) d = std::min(d, o.isCircle ? std::max(0.f, glm::length(p - o.box.pos) - o.radius) : distanceTo(o.box, p));
        return d;
    });

    json base = {{"layer", "grass"}, {"a", {a.theme.groundA.x, a.theme.groundA.y, a.theme.groundA.z}}, {"b", {a.theme.groundB.x, a.theme.groundB.y, a.theme.groundB.z}}};
    if (look.is_object() && look.contains("ground"))
        for (auto& [k, v] : look["ground"].items()) base[k] = v;
    m_layers.push_back(layer(base));
    if (look.is_object() && look.contains("paint"))
        for (const json& j : look["paint"]) m_layers.push_back(layer(j));
    if (!a.ice.empty()) {
        json ice = {{"layer", "ice"}, {"a", {0.30, 0.48, 0.62}}, {"b", {0.38, 0.57, 0.70}}, {"once", true}};
        if (look.is_object() && look.contains("ice"))
            for (auto& [k, v] : look["ice"].items()) ice[k] = v;
        for (const Zone& z : a.ice) {
            Layer l = layer(ice);
            l.shape = z.isCircle ? Layer::Circle : Layer::Box;
            l.box = z.box;
            m_layers.push_back(l);
        }
    }
    for (Layer& l : m_layers) measure(l);
}

void Ground::measure(Layer& l) {
    if (l.shape == Layer::All) return;
    vec2 mid = l.box.pos;
    float radius = l.box.half.x;
    if (l.shape == Layer::Box) radius = glm::length(l.box.half);
    if (l.shape == Layer::Ring) radius += l.width;
    if (l.shape == Layer::Line) {
        mid = (l.line.front() + l.line.back()) * 0.5f, radius = 0;
        for (vec2 p : l.line) radius = std::max(radius, glm::length(p - mid) + l.width);
    }
    radius += std::max(l.rough, 0.f) + 0.1f; // that far outside its uneven edge begins, and a little further top() darkens what lies next to it
    for (int i = 0; i < l.copies; ++i) l.reach.push_back({rotate(mid, 2 * kPi * float(i) / float(l.copies)), radius * radius});
}

Ground::Layer Ground::layer(const json& j) const {
    Layer l;
    l.name = j.at("layer");
    l.pattern = kPatterns.at(l.name);
    if (j.contains("name")) l.name = j["name"];
    l.a = vec(j.at("a"));
    l.b = vec(j.at("b"));
    l.scale = j.value("scale", 1.f);
    l.angle = j.value("angle", 0.f) * kPi / 180;
    l.rough = j.value("rough", 0.25f);
    l.gloss = j.value("gloss", l.pattern == Ice ? 1.f : l.pattern == Tiles ? 0.30f : l.pattern == Flagstones || l.pattern == Basalt || l.pattern == Cobble ? 0.20f : l.pattern == Snow ? 0.10f : 0.f);
    l.noise = j.value("noise", -1.f);
    l.noiseScale = j.value("noiseScale", 0.12f);
    l.width = j.value("width", 1.f);
    l.copies = j.value("once", false) ? 1 : m_arena.symmetry;
    if (j.contains("box")) {
        const json& b = j["box"];
        l.shape = Layer::Box;
        l.box = {{b.at(0).get<float>(), b.at(1).get<float>()}, b.size() > 4 ? b[4].get<float>() * kPi / 180 : 0.f, {b.at(2).get<float>(), b.at(3).get<float>()}};
    } else if (j.contains("circle") || j.contains("ring")) {
        const json& c = j.contains("circle") ? j["circle"] : j["ring"];
        l.shape = j.contains("circle") ? Layer::Circle : Layer::Ring;
        l.box.pos = vec2Of(c);
        l.box.half = vec2(c.at(2).get<float>());
    } else if (j.contains("line")) {
        l.shape = Layer::Line;
        for (const json& p : j["line"]) l.line.push_back(vec2Of(p));
        if (l.line.size() < 2) throw std::runtime_error("a \"line\" needs two points");
    }
    if (j.contains("near")) {
        static const std::map<std::string, decltype(l.near_)> where = {{"walls", Layer::Walls}, {"water", Layer::Water}, {"gaps", Layer::Gaps}, {"edge", Layer::Edge}};
        l.near_ = where.at(j["near"].get<std::string>());
        l.within = j.value("within", 1.f);
    }
    return l;
}

float Ground::sample(const std::vector<float>& f, vec2 p) const {
    vec2 g = glm::clamp((p + m_half) / kCell, vec2(0), vec2(float(m_w) - 1.001f, float(m_h) - 1.001f));
    if (!(g.x >= 0 && g.y >= 0)) g = vec2(0); // no number: clamp() lets it through
    int x = int(g.x), y = int(g.y);
    const float* r = &f[size_t(y) * size_t(m_w) + size_t(x)];
    float fx = g.x - float(x), fy = g.y - float(y);
    return glm::mix(glm::mix(r[0], r[1], fx), glm::mix(r[m_w], r[m_w + 1], fx), fy);
}

float Ground::outside(vec2 p) const {
    if (m_arena.round) return glm::length(p) - m_arena.radius;
    vec2 q = glm::abs(p) - m_arena.half;
    return glm::length(glm::max(q, vec2(0))) + std::min(std::max(q.x, q.y), 0.f);
}
GapFill Ground::fill(vec2 p) const {
    GapFill f = GapFill::Void;
    float best = 1e9f;
    for (const Gap& g : m_holes)
        if (float d = signedDistance(g.zone, p); d < best) best = d, f = g.fill;
    return f;
}
float Ground::depth() const {
    float d = m_holes.empty() ? deep(GapFill::Void) : 0;
    for (const Gap& g : m_holes) d = std::max(d, deep(g.fill));
    return d;
}
bool Ground::mixed() const {
    return std::any_of(m_holes.begin(), m_holes.end(), [&](const Gap& g) { return g.fill != m_holes[0].fill; });
}

void Ground::surface(GapFill f, std::vector<Vertex>& v, std::vector<uint32_t>& idx) const {
    constexpr float s = 0.5f, beyond = 190; // the outermost cells reach far away, like the ground
    const vec2 half = m_arena.half + 14.f;
    const int nx = int(half.x * 2 / s), ny = int(half.y * 2 / s);
    auto line = [&](int i, int n, float h) { return i == 0 ? -h - beyond : i == n ? h + beyond : float(i) * s - h; };
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x) {
            const vec2 mid = (vec2(float(x), float(y)) + 0.5f) * s - half;
            if (gap(mid) > 1 || fill(mid) != f) continue; // it ends below solid ground
            const float x0 = line(x, nx, half.x), x1 = line(x + 1, nx, half.x), y0 = line(y, ny, half.y), y1 = line(y + 1, ny, half.y);
            const auto first = uint32_t(v.size());
            for (vec2 p : {vec2(x0, y0), vec2(x1, y0), vec2(x1, y1), vec2(x0, y1)}) v.push_back({{p.x, 0, p.y}, {0, 1, 0}, {0, 0}});
            for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(first + k);
        }
}

float Ground::distance(const Layer& l, vec2 p) const { // far away from the shape it is only some large number
    float d = -1e3f;
    if (l.shape != Layer::All) {
        d = 1e3f;
        for (int i = 0; i < l.copies; ++i) {
            const vec2 off = p - l.reach[size_t(i)].mid;
            if (glm::dot(off, off) > l.reach[size_t(i)].far2) continue;
            vec2 q = i ? rotate(p, -2 * kPi * float(i) / float(l.copies)) : p;
            float e = 1e3f;
            switch (l.shape) {
            case Layer::Box: e = signedDistance({false, l.box}, q); break;
            case Layer::Circle: e = glm::length(q - l.box.pos) - l.box.half.x; break;
            case Layer::Ring: e = std::abs(glm::length(q - l.box.pos) - l.box.half.x) - l.width; break;
            default:
                for (size_t k = 0; k + 1 < l.line.size(); ++k) e = std::min(e, distToSegment(q, l.line[k], l.line[k + 1]) - l.width);
            }
            d = std::min(d, e);
        }
    }
    if (l.near_ != Layer::Anywhere) {
        float n = l.near_ == Layer::Walls ? sample(m_wall, p) : l.near_ == Layer::Water ? (m_water.empty() ? 99 : sample(m_water, p)) : l.near_ == Layer::Gaps ? gap(p) : std::max(0.f, -outside(p));
        d = std::max(d, n - l.within);
    }
   if (l.rough > 0 && std::abs(d) < l.rough) d += (fbm(p * 0.8f, 21) - 0.5f) * 2 * l.rough;
   if (l.noise >= 0 && d < 0) d = std::max(d, (l.noise - fbm(p * l.noiseScale, 31 + hashInt(int(l.name.size()), int(l.name[0])) % 64)) * 0.7f / l.noiseScale);
    return d;
}

const Ground::Layer& Ground::top(vec2 p, float& edge) const {
    edge = 1e3f;
    size_t best = 0;
    for (size_t i = m_layers.size(); i-- > 1;) {
        float d = distance(m_layers[i], p);
        if (d < 0) {
            edge = std::min(edge, -d);
            best = i;
            break;
        }
        edge = std::min(edge, d * 3); // the lower layer is only darker right at the edge
    }
    return m_layers[best];
}

bool Ground::on(vec2 p, const std::string& layer) const {
    float edge;
    return top(p, edge).name == layer;
}

glm::vec3 Ground::color(const Layer& l, vec2 p) const {
    vec2 q = (l.angle != 0 ? rotate(p, -l.angle) : p) / l.scale;
    float big = bands(glm::clamp(fbm(q * 0.33f) * 1.5f - 0.25f, 0.f, 1.f), 4);
    glm::vec3 c = glm::mix(l.a, l.b, big);
    switch (l.pattern) {
    case Grass: {
        const float lush = noise(q * 0.7f, 25) * 0.7f + noise(q * 1.9f, 26) * 0.3f;
        c *= 1 + (lush > 0.5f ? 0.13f * step(0.60f, 0.66f, lush) : -0.14f * step(0.40f, 0.34f, lush)); // bare and lush places
        c *= 1 + 0.16f * step(0.62f, 0.68f, noise(q * vec2(4.2f, 7), 5)) - 0.12f * step(0.66f, 0.72f, noise(q * vec2(5, 3.6f), 6));
        break;
    }
    case Dirt: {
        Stone s = stones(q * 1.9f, 0.9f);
        float r = 0.10f + 0.2f * s.id2;
        if (s.id < 0.24f && s.center < r) c = glm::mix(l.a, l.b, 0.5f) * (s.from.y < -r * 0.2f ? 1.42f : 1.2f);
        else if (s.id < 0.24f && s.center < r + 0.07f && s.from.y > 0) c *= 0.7f;
        c *= 1 - 0.10f * step(0.64f, 0.7f, noise(q * 2.7f, 7));
        break;
    }
    case Flagstones: {
        Stone s = stones(q * 0.52f, 0.78f);
        float joint = 0.035f + 0.03f * noise(q * 2.f, 8);
        if (s.edge < joint) return l.a * 0.42f;
        c = glm::mix(l.a, l.b, s.id) * (0.9f + 0.2f * s.id2);
        if (s.edge < joint + 0.05f) c *= s.from.y + s.from.x < 0 ? 1.22f : 0.82f;
        c *= 1 - 0.10f * step(0.6f, 0.66f, noise(q * 1.6f, 9));
        if (s.id2 > 0.66f && std::abs(noise(q * 1.3f, 22) - 0.5f) < 0.014f) c *= 0.55f; // some are cracked
        else if (s.id < 0.10f) c = glm::mix(c, l.a * 0.62f, step(0.42f, 0.5f, noise(q * 2.2f, 23))); // or worn hollow
        break;
    }
    case Tiles: {
        vec2 t = q / vec2(2.1f, 1.4f);
        int row = int(std::floor(t.y));
        t.x += 0.5f * float(row & 1) + hash(row, 5) * 0.3f;
        int col = int(std::floor(t.x));
        vec2 f = t - glm::floor(t), e = glm::min(f, 1.f - f) * vec2(2.1f, 1.4f);
        float id = hash(col, row, 11), edge = std::min(e.x, e.y);
        if (edge < 0.05f) return l.a * 0.45f;
        c = glm::mix(l.a, l.b, id) * (0.92f + 0.16f * hash(col, row, 12));
        if (edge < 0.13f) c *= f.y < 0.5f && e.y < e.x ? 1.2f : 0.86f;
        c *= 1 - 0.12f * step(0.62f, 0.68f, noise(q * 1.4f, 13));
        if (id > 0.72f && std::abs(noise(q * 1.5f, 24) - 0.5f) < 0.013f) c *= 0.55f;
        break;
    }
    case Cobble: {
        Stone s = stones(q * 1.35f, 0.7f);
        if (s.edge < 0.07f) return l.a * 0.45f;
        c = glm::mix(l.a, l.b, s.id) * (s.edge < 0.16f && s.from.y > 0.05f ? 0.8f : 1.05f);
        break;
    }
    case Snow: c *= 1 - 0.09f * step(0.52f, 0.6f, noise(q * vec2(0.5f, 1.5f) + noise(q * 0.4f, 14) * 2.f, 15)); break;
    case Ice: {
        c = glm::mix(l.a, l.b, bands(glm::clamp(fbm(q * 0.22f, 40) * 1.6f - 0.3f, 0.f, 1.f), 5));
        vec2 w = q + vec2(noise(q * 0.8f, 16), noise(q * 0.8f, 17)) * 0.9f;
        Stone s = stones(w * 0.2f, 0.95f), t = stones(w * 0.46f + 7.f, 0.95f);
       if (s.edge < 0.0065f && s.id2 > 0.25f) c = glm::mix(c, glm::vec3(0.86f, 0.95f, 1), 0.65f);
       else if (t.edge < 0.008f && t.id > 0.6f) c = glm::mix(c, glm::vec3(0.8f, 0.92f, 1), 0.32f);
       else if (s.edge < 0.03f) c *= 0.92f;
        break;
    }
    case Basalt: {
        Stone s = stones(q * 0.62f, 0.62f);
        if (s.edge < 0.03f) return l.a * 0.35f;
        c = glm::mix(l.a, l.b, bands(s.id, 3));
        if (s.edge < 0.09f) c *= s.from.y < 0 ? 1.35f : 0.75f;
        break;
    }
    case Field: {
        float f = q.y * 0.95f + (noise(q * 0.5f, 18) - 0.5f) * 0.35f;
        f -= std::floor(f);
        c *= f < 0.5f ? 1.1f : f < 0.62f ? 0.85f : 0.68f;
        break;
    }
    case Leaves: {
        glm::vec3 ground = l.a * (0.85f + 0.3f * big);
        for (int k = 0; k < 2; ++k) {
            Stone s = stones(q * (2.6f + float(k)) + float(k) * 13.f, 0.95f);
            vec2 r = rotate(s.from, s.id * 6.28f);
            if (s.id2 < 0.42f + 0.4f * big && glm::length(r * vec2(1, 2)) < 0.26f) return glm::mix(l.a * 1.5f, l.b, s.id) * (0.75f + 0.5f * hash(int(s.id * 1e4f), k));
        }
        return ground;
    }
    case Planks: {
        float row = std::floor(q.x / 0.62f), f = q.x / 0.62f - row, id = hash(int(row), int(std::floor(q.y / 5 + hash(int(row), 3))), 19);
        if (f < 0.07f || f > 0.95f) return l.a * 0.35f;
        c = glm::mix(l.a, l.b, id) * (1 - 0.12f * step(0.6f, 0.66f, noise(q * vec2(7, 0.8f), 20)));
        break;
    }
    default: break;
    }
    return c;
}

GroundPicture Ground::paint(float texels, const std::atomic<bool>* stop) const {
    GroundPicture g;
    g.half = m_arena.half + 12.f;
    texels = std::min(texels, 4096 / (2 * std::max(g.half.x, g.half.y)));
    g.w = int(g.half.x * 2 * texels);
    g.h = int(g.half.y * 2 * texels);
    g.rgba.resize(size_t(g.w) * size_t(g.h) * 4);
    std::vector<unsigned char> gamma(4097); // linear to sRGB
    for (size_t i = 0; i < gamma.size(); ++i) {
        float c = float(i) / 4096;
        gamma[i] = static_cast<unsigned char>(255 * (c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f) + 0.5f);
    }
    std::atomic<int> next{0};
    auto work = [&] {
        for (int y; (y = next++) < g.h && !(stop && *stop);)
            for (int x = 0; x < g.w; ++x) {
                vec2 p = (vec2(float(x), float(y)) + 0.5f) / vec2(float(g.w), float(g.h)) * 2.f * g.half - g.half;
                float edge, hole = gap(p), out = outside(p);
                const Layer& l = top(p, edge);
                glm::vec3 c = color(l, p);
                if (edge < 0.07f) c *= 0.66f; // a thin dark line between two kinds of ground
                else if (edge < 0.20f) c *= 1.10f; // and a worn rim next to it
                if (const float wall = sample(m_wall, p); wall < 1.5f) c *= glm::mix(0.66f, 1.f, step(0.f, 1.5f, wall + 0.35f * noise(p * 1.7f, 27))); // dirt gathers at the foot of walls
                if (!m_water.empty()) c *= glm::mix(0.6f, 1.f, step(0.1f, 0.75f, sample(m_water, p))); // wet
                if (hole < 0.75f) c = hole < 0.13f ? c * 1.7f + 0.03f : c * glm::mix(0.6f, 1.f, step(0.13f, 0.75f, hole)); // a light rim, then a dark band
                if (out > 0) c *= glm::mix(0.55f, 0.16f, step(0, 9, out)); // beyond the edge it gets dark
                unsigned char* t = &g.rgba[(size_t(y) * size_t(g.w) + size_t(x)) * 4];
                for (int k = 0; k < 3; ++k) t[k] = gamma[size_t(glm::clamp(c[k], 0.f, 1.f) * 4096)];
                t[3] = static_cast<unsigned char>(glm::clamp(0.5f + hole / (2 * kGapRange), 0.f, 1.f) * 255 + 0.5f);
            }
    };
    // The second picture, with 6 texels per unit
    g.fw = std::max(1, int(g.half.x * 12)), g.fh = std::max(1, int(g.half.y * 12));
    g.field.resize(size_t(g.fw) * size_t(g.fh) * 4);
    std::atomic<int> nextField{0};
    auto workField = [&] {
        for (int y; (y = nextField++) < g.fh && !(stop && *stop);)
            for (int x = 0; x < g.fw; ++x) {
                const vec2 p = (vec2(float(x), float(y)) + 0.5f) / vec2(float(g.fw), float(g.fh)) * 2.f * g.half - g.half;
                const float water = m_water.empty() ? 20.f : sample(m_water, p);
                float edge, gloss = top(p, edge).gloss;
                gloss *= 0.55f + 0.45f * step(0.35f, 0.6f, fbm(p * 0.35f, 90));                   // worn in some places
                if (water < 1.4f) gloss = std::max(gloss, 0.75f * (1 - step(0.3f, 1.4f, water))); // splashed
                unsigned char* t = &g.field[(size_t(y) * size_t(g.fw) + size_t(x)) * 4];
                t[0] = static_cast<unsigned char>(glm::clamp(gloss, 0.f, 1.f) * 255 + 0.5f);
                t[1] = static_cast<unsigned char>(glm::clamp(0.5f + water / (2 * kGapRange), 0.f, 1.f) * 255 + 0.5f);
                t[2] = !m_holes.empty() && fill(p) == GapFill::Lava ? 255 : 0, t[3] = 255;
            }
    };
    auto both = [&] { work(), workField(); };
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < std::min(8u, std::max(2u, std::thread::hardware_concurrency()) - 1); ++i) threads.emplace_back(both);
    both();
    for (std::thread& t : threads) t.join();
    return g;
}

// Follows the edge of the holes and builds rock faces down from it
void Ground::walls(std::vector<Vertex>& v, std::vector<uint32_t>& idx) const {
    if (m_gap.empty()) return;
    glm::vec3 rock = m_look.is_object() && m_look.contains("gapColor") ? vec(m_look["gapColor"]) : m_layers[0].a * 1.1f;
    struct Level { float y, in, rough, shade; };
    const std::vector<Level> chasm = {{-0.015f, -0.24f, 0, 1.15f}, {-0.6f, 0.06f, 0.2f, 0.95f}, {-1.7f, -0.05f, 0.35f, 0.62f}, {-3.4f, 0.25f, 0.5f, 0.32f}, {-7.2f, 0.4f, 0.6f, 0.05f}},
                             pool = {{-0.015f, -0.24f, 0, 1.1f}, {-0.3f, 0.05f, 0.14f, 0.8f}, {-0.8f, 0.16f, 0.2f, 0.5f}};
    const float s = 0.5f; // length of a facet
    auto normal = [&](vec2 p) { // into the hole
        vec2 n{gap(p - vec2(0.3f, 0)) - gap(p + vec2(0.3f, 0)), gap(p - vec2(0, 0.3f)) - gap(p + vec2(0, 0.3f))};
        float l = glm::length(n);
        return l > 1e-5f ? n / l : vec2(1, 0);
    };
    auto corner = [&](const std::vector<Level>& levels, vec2 p, size_t k) {
        int x = int(std::lround(p.x * 64)), y = int(std::lround(p.y * 64));
        const Level& l = levels[k];
        vec2 q = p + normal(p) * (l.in + (hash(x, y, uint32_t(k) + 50) - 0.3f) * l.rough);
        return glm::vec3(q.x, l.y + (k && k + 1 < levels.size() ? (hash(x, y, uint32_t(k) + 60) - 0.5f) * l.rough : 0), q.y);
    };
    auto face = [&](vec2 a, vec2 b) {
        const GapFill in = fill((a + b) * 0.5f);
        const bool lava = in == GapFill::Lava;
        const std::vector<Level>& levels = in == GapFill::Void ? chasm : pool;
        for (size_t k = 0; k + 1 < levels.size(); ++k) {
            glm::vec3 p[4] = {corner(levels, a, k), corner(levels, b, k), corner(levels, a, k + 1), corner(levels, b, k + 1)};
            for (auto t : {std::array{0, 2, 1}, std::array{1, 2, 3}}) {
                float vary = 0.85f + 0.3f * hash(int(v.size()), int(k), 70);
                for (int i : t) {
                    bool low = i > 1;
                    glm::vec3 c = rock * levels[low ? k + 1 : k].shade * vary;
                    if (lava && low && k + 2 == levels.size()) c = {1.3f, 0.26f, 0.03f};
                    idx.push_back(uint32_t(v.size()));
                    v.push_back({p[i], c, {0, 0}});
                }
            }
        }
    };
    vec2 half = m_arena.half + 14.f;
    int nx = int(half.x * 2 / s), ny = int(half.y * 2 / s);
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x) {
            vec2 c[4] = {vec2(float(x), float(y)) * s - half, vec2(float(x + 1), float(y)) * s - half, vec2(float(x + 1), float(y + 1)) * s - half, vec2(float(x), float(y + 1)) * s - half};
            float d[4];
            for (int i = 0; i < 4; ++i) d[i] = gap(c[i]);
            std::vector<vec2> cut;
            for (int i = 0; i < 4; ++i) {
                int j = (i + 1) & 3;
                if ((d[i] < 0) == (d[j] < 0)) continue;
                int lo = i, hi = j; // the neighbour cell must find exactly the same point
                if (c[lo].x > c[hi].x + 1e-4f || c[lo].y > c[hi].y + 1e-4f) std::swap(lo, hi);
                cut.push_back(glm::mix(c[lo], c[hi], d[lo] / (d[lo] - d[hi])));
            }
            for (size_t i = 0; i + 1 < cut.size(); i += 2) face(cut[i], cut[i + 1]);
        }
}

std::vector<Patch> Ground::foliage(float amount, const std::atomic<bool>* stop) const {
    std::vector<Patch> out;
    if (!m_look.is_object() || !m_look.contains("foliage")) return out;
    constexpr float size = 8;
    vec2 half = m_arena.half + 9.f;
    int nx = int(std::ceil(half.x * 2 / size)), ny = int(std::ceil(half.y * 2 / size));
    std::vector<Patch> grid(size_t(nx) * size_t(ny));
    for (int i = 0; i < nx * ny; ++i) grid[size_t(i)].mid = (vec2(float(i % nx), float(i / nx)) + 0.5f) * size - half;
    std::vector<std::vector<float>> order(grid.size()); // of each triangle: how far south the plant stands
    std::mt19937 rng(17);
    auto rnd = [&](float a = 0, float b = 1) { return std::uniform_real_distribution<float>(a, b)(rng); };

    for (const json& f : m_look["foliage"]) {
        std::string kind = f.at("kind");
        std::vector<std::string> on;
        if (f.contains("on")) {
            if (f["on"].is_string()) on.push_back(f["on"]);
            else on = f["on"].get<std::vector<std::string>>();
        }
        std::vector<glm::vec3> colors;
        for (const json& c : f.at("colors")) colors.push_back(vec(c));
        glm::vec3 stem = f.contains("stem") ? vec(f["stem"]) : colors[0] * 0.5f;
        float lo = f.at("height").at(0), hi = f.at("height").at(1), density = f.at("density").get<float>() * amount, clump = f.value("clump", 0.f), beyond = f.value("beyond", 8.f);
        std::string near_ = f.value("near", "");
        float within = f.value("within", 1.2f), step_ = 1 / std::sqrt(std::max(density, 0.01f));
        if (lo <= 0 || hi > 0.62f) throw std::runtime_error("foliage must be between 0 and 0.62 high, so that nobody can hide in it");
        for (float z = -half.y; z < half.y && !(stop && *stop); z += step_)
            for (float x = -half.x; x < half.x; x += step_) {
                vec2 p{x + rnd() * step_, z + rnd() * step_};
                float dark = 1, d = outside(p);
                if (d > beyond || (d > -0.1f && d < 1.4f) || gap(p) < 0.25f) continue; // the wall around the map
                if (clump > 0 && fbm(p * 0.28f, 80 + uint32_t(kind[0])) < clump) continue;
                bool reed = kind == "reed";
                if (!m_water.empty() && sample(m_water, p) < (reed ? -0.9f : 0.1f)) continue;
                if (near_ == "water" && (m_water.empty() || sample(m_water, p) > within)) continue;
                if (near_ == "gaps" && gap(p) > within) continue;
                if (near_ == "walls" && sample(m_wall, p) > within) continue;
                if (sample(m_wall, p) < 0.12f) continue;
                if (!on.empty()) {
                    float edge;
                    const std::string& name = top(p, edge).name;
                    if (std::find(on.begin(), on.end(), name) == on.end()) continue;
                }
                if (hi > 0.35f && std::any_of(m_arena.points.begin(), m_arena.points.end(), [&](vec2 c) { return glm::length(c - p) < 3.7f; })) continue; // keeps the points easy to read
                if (d > 0) dark = glm::mix(0.55f, 0.2f, step(0, 9, d));
                int cx = std::clamp(int((p.x + half.x) / size), 0, nx - 1), cy = std::clamp(int((p.y + half.y) / size), 0, ny - 1);
                Patch& out_ = grid[size_t(cy * nx + cx)];
                std::vector<float>& depth = order[size_t(cy * nx + cx)];
                float h = rnd(lo, hi), phase = rnd();
                glm::vec3 c = colors[size_t(rnd(0, float(colors.size()) - 0.001f))] * rnd(0.86f, 1.14f) * dark;
                glm::vec3 s = stem * rnd(0.85f, 1.15f) * dark;
                auto tri = [&](glm::vec3 a, glm::vec3 b, glm::vec3 e, glm::vec3 ca, glm::vec3 cb, glm::vec3 ce) {
                    const glm::vec3 pos[3] = {a, b, e}, col[3] = {ca, cb, ce};
                    depth.push_back(p.y);
                    for (int i = 0; i < 3; ++i) {
                        out_.idx.push_back(uint32_t(out_.v.size()));
                        out_.v.push_back({pos[i], col[i], {std::max(0.f, pos[i].y), phase}});
                    }
                };
                auto blade = [&](vec2 at, float width, float height, vec2 lean, glm::vec3 root, glm::vec3 tip) {
                    vec2 w = dirFromAngle(rnd(-0.5f, 0.5f)) * width; // roughly facing the camera
                    tri({at.x - w.x, 0, at.y - w.y}, {at.x + w.x, 0, at.y + w.y}, {at.x + lean.x, height, at.y + lean.y}, root, root, tip);
                };
                if (kind == "grass" || kind == "reed") {
                    int n = reed ? 4 : 5;
                    for (int i = 0; i < n; ++i) {
                        vec2 a = dirFromAngle(rnd(0, 6.28f)), at = p + a * rnd(0.02f, 0.13f);
                        float k = h * rnd(0.65f, 1);
                        blade(at, reed ? 0.034f : 0.052f, k, a * k * rnd(0.15f, 0.6f), c * 0.55f, c * 1.2f);
                    }
                    if (reed && rnd() < 0.5f) { // a brown head
                        vec2 w{0.035f, 0};
                        blade(p, 0.014f, h, {0, 0}, s, s);
                        tri({p.x - w.x, h * 0.75f, p.y}, {p.x + w.x, h * 0.75f, p.y}, {p.x, h * 1.02f, p.y}, colors.back() * dark, colors.back() * dark, colors.back() * dark * 0.7f);
                    }
                } else if (kind == "wheat") {
                    for (int i = 0; i < 3; ++i) {
                        vec2 at = p + vec2(rnd(-0.12f, 0.12f), rnd(-0.12f, 0.12f)), lean = vec2(rnd(-0.05f, 0.09f), rnd(-0.05f, 0.05f));
                        float k = h * rnd(0.8f, 1);
                        blade(at, 0.02f, k * 0.85f, lean, s * 0.55f, s);
                        vec2 e = at + lean;
                        tri({e.x - 0.045f, k * 0.8f, e.y}, {e.x + 0.045f, k * 0.8f, e.y}, {e.x + lean.x * 0.6f, k * 1.08f, e.y}, c, c * 0.85f, c * 1.2f);
                        tri({e.x - 0.045f, k * 0.8f, e.y}, {e.x + 0.045f, k * 0.8f, e.y}, {e.x, k * 0.58f, e.y}, c, c * 0.85f, c * 0.7f);
                    }
                } else if (kind == "flower") {
                    int n = 1 + int(rnd(0, 2.9f));
                    for (int i = 0; i < n; ++i) {
                        vec2 at = p + vec2(rnd(-0.22f, 0.22f), rnd(-0.22f, 0.22f));
                        float k = h * rnd(0.7f, 1), r = rnd(0.055f, 0.085f);
                        blade(at, 0.014f, k, {0, 0}, s * 0.6f, s);
                        for (int q = 0; q < 5; ++q) { // open towards the sky
                            vec2 u = dirFromAngle(float(q) * 1.2566f + phase) * r, w = dirFromAngle(float(q + 1) * 1.2566f + phase) * r;
                            tri({at.x, k - 0.01f, at.y}, {at.x + u.x, k + 0.03f, at.y + u.y}, {at.x + w.x, k + 0.03f, at.y + w.y}, c * 0.6f, c, c * 1.1f);
                        }
                    }
                } else if (kind == "fern") {
                    for (int i = 0; i < 6; ++i) {
                        vec2 a = dirFromAngle(phase * 6.28f + float(i) * 1.047f + rnd(-0.2f, 0.2f)), side = vec2(-a.y, a.x) * h * 0.22f;
                        float r = h * rnd(0.9f, 1.3f);
                        vec2 m = p + a * r * 0.55f, e = p + a * r;
                        tri({p.x, 0, p.y}, {m.x + side.x, h * 0.8f, m.y + side.y}, {m.x - side.x, h * 0.8f, m.y - side.y}, c * 0.4f, c, c * 0.8f);
                        tri({e.x, h * 0.55f, e.y}, {m.x + side.x, h * 0.8f, m.y + side.y}, {m.x - side.x, h * 0.8f, m.y - side.y}, c * 1.15f, c, c * 0.8f);
                    }
                } else throw std::runtime_error("unknown foliage \"" + kind + "\"");
            }
    }
    for (size_t i = 0; i < grid.size(); ++i) { // plants are drawn without depth, so the ones in front must come last
        Patch& p = grid[i];
        if (p.v.empty()) continue;
        std::vector<uint32_t> tri(order[i].size());
        for (size_t k = 0; k < tri.size(); ++k) tri[k] = uint32_t(k);
        std::stable_sort(tri.begin(), tri.end(), [&](uint32_t a, uint32_t b) { return order[i][a] < order[i][b]; });
        for (size_t k = 0; k < tri.size(); ++k)
            for (uint32_t c = 0; c < 3; ++c) p.idx[k * 3 + c] = tri[k] * 3 + c;
        out.push_back(std::move(p));
    }
    return out;
}

} // namespace wz
