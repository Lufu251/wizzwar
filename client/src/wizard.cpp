#include "wizard.hpp"
#include "looks.hpp"
#include <algorithm>
#include <array>
#include <functional>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

namespace wz {

static constexpr float kTau = 6.28318530718f;

const std::set<std::string>& replacedMageParts() {
    static const std::set<std::string> s = {"Spellbook", "Spellbook_open", "1H_Wand", "2H_Staff", "Mage_Hat", "Mage_Cape", "Mage_Body", "Skeleton_Mage_Hat", "Skeleton_Mage_Body", "Skeleton_Staff"};
    return s;
}

namespace {

struct Weights { glm::u8vec4 j{0}, w{255, 0, 0, 0}; };
Weights blend(int a, int b, float t) { // t = share of b
    int q = std::clamp(int(t * 255 + 0.5f), 0, 255);
    return {{a, b, 0, 0}, {255 - q, q, 0, 0}};
}

struct Shape {
    ModelPrimitive p;
    void tri(glm::vec3 a, glm::vec3 b, glm::vec3 c, Weights wa = {}, Weights wb = {}, Weights wc = {}) {
        glm::vec3 n = glm::cross(b - a, c - a);
        n = glm::dot(n, n) > 1e-12f ? glm::normalize(n) : glm::vec3(0, 1, 0);
        for (auto& [v, w] : {std::pair{a, wa}, {b, wb}, {c, wc}}) {
            p.indices.push_back(uint32_t(p.vertices.size()));
            p.vertices.push_back({v, n, {0, 0}, w.j, w.w});
        }
    }
};

struct RingPoint { glm::vec3 pos; Weights w; };
using Ring = std::vector<RingPoint>;
void skin(Shape& s, const std::vector<Ring>& rings) { // connects neighbouring rings with the same number of points
    for (size_t r = 0; r + 1 < rings.size(); ++r) {
        const Ring &a = rings[r], &b = rings[r + 1];
        for (size_t i = 0; i < a.size(); ++i) {
            size_t k = (i + 1) % a.size();
            s.tri(a[i].pos, a[k].pos, b[k].pos, a[i].w, a[k].w, b[k].w);
            s.tri(a[i].pos, b[k].pos, b[i].pos, a[i].w, b[k].w, b[i].w);
        }
    }
}

class Tailor {
public:
    explicit Tailor(ModelData& m) : m(m) {
        Pose rest;
        restPose(m, rest);
        globalTransforms(m, rest, globals);
    }
    int jointOf(const char* node) const { // index in the skin, not the node
        int n = m.findNode(node);
        for (size_t i = 0; i < m.jointNodes.size(); ++i)
            if (m.jointNodes[i] == n) return int(i);
        return 0;
    }
    // A new joint at pos (T-pose, model space) without rotation of its own. Returns the skin index.
    int addJoint(const std::string& name, int parentNode, glm::vec3 pos) {
        glm::mat4 g = glm::translate(glm::mat4(1), pos), l = glm::inverse(globals[size_t(parentNode)]) * g;
        ModelNode n;
        n.name = name;
        n.parent = parentNode;
        n.rest.t = glm::vec3(l[3]);
        n.rest.r = glm::normalize(glm::quat_cast(glm::mat3(l)));
        m.nodes.push_back(n);
        globals.push_back(g);
        m.jointNodes.push_back(int(m.nodes.size() - 1));
        m.inverseBind.push_back(glm::inverse(g));
        return int(m.jointNodes.size() - 1);
    }
    int nodeOf(int joint) const { return m.jointNodes[size_t(joint)]; }
    void addSkinned(Shape& s, Part part, Wear wear = Wear::Always, int variant = 0) {
        s.p.wear = wear;
        s.p.variant = variant;
        s.p.skinned = true;
        s.p.node = m.jointNodes[0];
        s.p.part = part;
        m.primitives.push_back(std::move(s.p));
        s = {};
    }
    void addRigid(Shape& s, Part part, int node, Wear wear = Wear::Always, int variant = 0) {
        s.p.wear = wear;
        s.p.variant = variant;
        s.p.node = node;
        s.p.part = part;
        m.primitives.push_back(std::move(s.p));
        s = {};
    }
    ModelData& m;
    std::vector<glm::mat4> globals;
};

} // namespace

std::vector<Dangle> dressWizard(ModelData& mage, bool lich) {
    std::vector<Dangle> out;
    for (const char* need : {"chest", "spine", "hips", "head", "lowerarm.l", "lowerarm.r", "handslot.r"})
        if (mage.findNode(need) < 0) return out; // the placeholder box
    Tailor t(mage);
    int chest = t.jointOf("chest"), spine = t.jointOf("spine"), hips = t.jointOf("hips"), head = t.jointOf("head");
    Shape cloth, dark, trim, leather, accent; // accent: the second colour, which goes with the robe. Large, so that it can be seen from far away
    auto circle = [](int n, int i, float r, float y, float zScale = 1.f) {
        float a = kTau * (float(i) + 0.5f) / float(n);
        return glm::vec3(std::sin(a) * r, y, std::cos(a) * r * zScale);
    };

    // ---- robe: 16 sides, the skirt hangs on eight swinging joints
    constexpr int kSides = 16, kHem = 8;
    int hem[kHem];
    for (int i = 0; i < kHem; ++i) {
        float a = kTau * float(i) / kHem;
        glm::vec3 d(std::sin(a), 0, std::cos(a)), pivot = d * 0.30f + glm::vec3(0, 0.70f, 0);
        hem[i] = t.addJoint("wz_hem" + std::to_string(i), t.nodeOf(hips), pivot);
        out.push_back({t.nodeOf(hem[i]), d * 0.44f + glm::vec3(0, -0.62f, 0), 95, 11, 0.55f});
    }
    auto skirt = [&](int i, float share) { // weights of a skirt point: hips above, the two nearest hem joints below
        float x = (float(i) + 0.5f) / kSides * kHem;
        int a = int(x) % kHem, b = (a + 1) % kHem;
        float f = x - std::floor(x);
        int wa = int((1 - f) * share * 255), wb = int(f * share * 255);
        return Weights{{hem[a], hem[b], hips, 0}, {wa, wb, 255 - wa - wb, 0}};
    };
    auto robeRing = [&](float y, float r, auto weights, float zig = 0) {
        Ring ring;
        for (int i = 0; i < kSides; ++i) ring.push_back({circle(kSides, i, r * (i % 2 ? 1.f : 0.955f), y + (i % 2 ? zig : -zig)), weights(i)});
        return ring;
    };
    auto fixed = [](Weights w) { return [w](int) { return w; }; };
    Ring waist = robeRing(0.74f, 0.345f, fixed(blend(hips, spine, 0.5f)));
    skin(cloth, {robeRing(1.25f, 0.17f, fixed(blend(chest, chest, 0))), robeRing(1.15f, 0.33f, fixed(blend(chest, chest, 0))), robeRing(0.95f, 0.37f, fixed(blend(chest, spine, 0.4f))), waist,
                 robeRing(0.52f, 0.47f, [&](int i) { return skirt(i, 0.45f); }), robeRing(0.28f, 0.61f, [&](int i) { return skirt(i, 0.85f); }), robeRing(0.13f, 0.70f, [&](int i) { return skirt(i, 1); }, 0.012f)});
    skin(accent, {robeRing(0.13f, 0.70f, [&](int i) { return skirt(i, 1); }, 0.012f), robeRing(0.035f, 0.76f, [&](int i) { return skirt(i, 1); }, 0.03f)});
    // Belt with a buckle
    skin(leather, {robeRing(0.80f, 0.375f, fixed(blend(hips, spine, 0.6f))), robeRing(0.67f, 0.405f, fixed(blend(hips, spine, 0.4f)))});
    {
        Weights w = blend(hips, spine, 0.5f);
        glm::vec3 c(0, 0.735f, 0.43f);
        for (int i = 0; i < 6; ++i) {
            float a = kTau * float(i) / 6, b = kTau * float(i + 1) / 6;
            trim.tri(c + glm::vec3(0, 0, 0.03f), c + glm::vec3(std::cos(a), std::sin(a), 0) * 0.095f, c + glm::vec3(std::cos(b), std::sin(b), 0) * 0.095f, w, w, w);
        }
    }
    // Two strips down the front, following the skirt
    for (float side : {-1.f, 1.f}) {
        auto edge = [&](float y, float z, float share) {
            Weights w = {{hem[0], hips, 0, 0}, {int(share * 255), 255 - int(share * 255), 0, 0}};
            return std::pair{RingPoint{{side * 0.035f, y, z}, w}, RingPoint{{side * 0.115f, y, z - 0.012f}, w}};
        };
        std::vector<std::pair<RingPoint, RingPoint>> strip = {edge(0.68f, 0.425f, 0.05f), edge(0.52f, 0.49f, 0.45f), edge(0.28f, 0.63f, 0.85f), edge(0.10f, 0.735f, 1)};
        for (size_t i = 0; i + 1 < strip.size(); ++i) {
            auto &[a, b] = strip[i];
            auto &[c, d] = strip[i + 1];
            trim.tri(a.pos, b.pos, d.pos, a.w, b.w, d.w);
            trim.tri(a.pos, d.pos, c.pos, a.w, d.w, c.w);
        }
    }
    // ---- mantle over the shoulders, with a jagged edge
    auto cape = [&](float y, float r, float zig) {
        Ring ring;
        for (int i = 0; i < kSides; ++i) ring.push_back({circle(kSides, i, r * (i % 2 ? 1.06f : 0.92f), y + (i % 2 ? -zig : zig), 0.86f), blend(chest, chest, 0)});
        return ring;
    };
    skin(accent, {cape(1.30f, 0.19f, 0), cape(1.22f, 0.43f, 0), cape(1.02f, 0.61f, 0.045f)}); // wide, so that shoulders show under the hat from above

    // A point on the skirt, a little in front of the cloth. turns: 0 = in front, 0.5 = behind
    auto onSkirt = [&](float turns, float y, float lift) {
        static constexpr float kFall[5][2] = {{0.74f, 0.345f}, {0.52f, 0.47f}, {0.28f, 0.61f}, {0.13f, 0.70f}, {0.035f, 0.76f}}; // the skirt from the side: height, radius
        static constexpr float kHold[5] = {0, 0.45f, 0.85f, 1, 1};
        int k = 0;
        while (k < 3 && y < kFall[k + 1][0]) ++k;
        const float f = glm::clamp((kFall[k][0] - y) / (kFall[k][0] - kFall[k + 1][0]), 0.f, 1.f), r = glm::mix(kFall[k][1], kFall[k + 1][1], f) + lift;
        const float x = (turns - std::floor(turns)) * kHem, share = glm::mix(kHold[k], kHold[k + 1], f);
        const int a = int(x) % kHem, b = (a + 1) % kHem, wa = int((1 - (x - std::floor(x))) * share * 255), wb = int((x - std::floor(x)) * share * 255);
        return RingPoint{{std::sin(kTau * turns) * r, y, std::cos(kTau * turns) * r}, Weights{{hem[a], hem[b], hips, 0}, {wa, wb, 255 - wa - wb, 0}}};
    };
    auto both = [](Shape& s, const RingPoint& a, const RingPoint& b, const RingPoint& c) { // seen from both sides
        s.tri(a.pos, b.pos, c.pos, a.w, b.w, c.w);
        s.tri(a.pos, c.pos, b.pos, a.w, c.w, b.w);
    };

    // ---- patterns of the robe in the second colour: large areas, small signs are lost from the height of the camera. The first robe has none
    if (!lich) {
        auto panel = [&](Shape& s, float from, float to, float top0, float top1) { // down to the hem, narrow enough to follow the curve
            const int n = std::max(1, int(std::ceil((to - from) * 32 - 0.01f)));
            for (int i = 0; i < n; ++i) {
                const float a = glm::mix(from, to, float(i) / float(n)), b = glm::mix(from, to, float(i + 1) / float(n)), ta = glm::mix(top0, top1, float(i) / float(n)), tb = glm::mix(top0, top1, float(i + 1) / float(n));
                for (int k = 0; k < 4; ++k) {
                    auto at = [&](float turns, float top, int step) { return onSkirt(turns, glm::mix(top, 0.10f, float(step) / 4), 0.012f); };
                    both(s, at(a, ta, k), at(b, tb, k), at(b, tb, k + 1)), both(s, at(a, ta, k), at(b, tb, k + 1), at(a, ta, k + 1));
                }
            }
        };
        Shape stripes, quarters, zigzag;
        for (int i = 0; i < 5; ++i) panel(stripes, (float(i) + 0.25f) / 5, (float(i) + 0.75f) / 5, 0.70f, 0.70f);
        panel(quarters, 0, 0.25f, 0.70f, 0.70f), panel(quarters, 0.5f, 0.75f, 0.70f, 0.70f);
        for (int i = 0; i < 7; ++i) panel(zigzag, float(i) / 7, (float(i) + 0.5f) / 7, 0.20f, 0.56f), panel(zigzag, (float(i) + 0.5f) / 7, float(i + 1) / 7, 0.56f, 0.20f);
        t.addSkinned(stripes, Part::Accent, Wear::Robe, 1);
        t.addSkinned(quarters, Part::Accent, Wear::Robe, 2);
        t.addSkinned(zigzag, Part::Accent, Wear::Robe, 3);
    }
    skin(trim, {cape(1.31f, 0.20f, 0), cape(1.255f, 0.265f, 0)}); // collar

    // ---- wide sleeves
    for (float side : {1.f, -1.f}) {
        const char* arm = side > 0 ? "lowerarm.l" : "lowerarm.r";
        int lower = t.jointOf(arm), upper = t.jointOf(side > 0 ? "upperarm.l" : "upperarm.r");
        int cuff = t.addJoint(side > 0 ? "wz_cuff_l" : "wz_cuff_r", t.nodeOf(lower), {side * 0.50f, 1.107f, 0});
        out.push_back({t.nodeOf(cuff), {side * 0.26f, -0.16f, 0}, 120, 12, 0.6f});
        auto ring = [&](float x, float r, float drop, Weights w) {
            Ring q;
            for (int i = 0; i < 10; ++i) {
                float a = kTau * float(i) / 10;
                q.push_back({{side * x, 1.107f - drop + std::cos(a) * r, std::sin(a) * r * 0.85f}, w});
            }
            return q;
        };
        skin(cloth, {ring(0.24f, 0.125f, 0, blend(upper, upper, 0)), ring(0.42f, 0.15f, 0, blend(upper, lower, 0.5f)), ring(0.56f, 0.18f, 0.02f, blend(lower, cuff, 0.3f)), ring(0.72f, 0.265f, 0.09f, blend(lower, cuff, 0.85f))});
        skin(accent, {ring(0.72f, 0.265f, 0.09f, blend(lower, cuff, 0.85f)), ring(0.79f, 0.30f, 0.115f, blend(lower, cuff, 1))});
        skin(dark, {ring(0.785f, 0.285f, 0.112f, blend(lower, cuff, 1)), ring(0.62f, 0.10f, 0.02f, blend(lower, cuff, 0.4f))}); // shadowy inside
    }

    // Hair stays under the hat
    for (ModelPrimitive& p : mage.primitives)
        if (mage.nodes[size_t(p.node)].name == "Mage_Head") {
            glm::mat4 to = p.skinned ? glm::mat4(1) : t.globals[size_t(p.node)], from = glm::inverse(to);
            for (Vertex& v : p.vertices) {
                glm::vec3 q = to * glm::vec4(v.pos, 1);
                if (q.y < 1.76f) continue;
                float r = glm::length(glm::vec2(q.x, q.z + 0.03f)), keep = r > 0.40f ? 0.40f / r : 1.f;
                v.pos = from * glm::vec4(q.x * keep, std::min(q.y, 1.86f), (q.z + 0.03f) * keep - 0.03f, 1);
            }
        }

    // ---- hat: wide wavy brim, tall cone that folds over backwards
    constexpr int kHat = 12;
    glm::vec3 hatAt(0, 1.79f, -0.03f);
    auto tilt = [&](glm::vec3 p) { return hatAt + glm::angleAxis(-0.22f, glm::vec3(1, 0, 0)) * p; };
    if (lich) { // a crown of tall spikes, set with small crystals. The skull is wider than a head
        const Weights on = blend(head, head, 0);
        constexpr int kSpikes = 7;
        auto at = [&](float turns, float r, float y) { return glm::vec3(std::sin(kTau * turns) * r, 1.93f + y, std::cos(kTau * turns) * r - 0.01f); };
        auto band = [&](float r, float y) {
            Ring q;
            for (int i = 0; i < kSpikes * 2; ++i) q.push_back({at(float(i) / (kSpikes * 2), r, y), on});
            return q;
        };
        Shape gold, gems;
        skin(gold, {band(0.43f, -0.06f), band(0.475f, -0.05f), band(0.49f, 0.09f), band(0.44f, 0.10f), band(0.42f, -0.02f)});
        for (int i = 0; i < kSpikes; ++i) {
            const float m = float(i) / kSpikes, half = 0.30f / kSpikes, tall = i ? 0.44f - 0.05f * float(i % 2) : 0.60f; // the one in front is the tallest
            const glm::vec3 a = at(m - half, 0.48f, 0.08f), b = at(m + half, 0.48f, 0.08f), c0 = at(m, 0.41f, 0.08f), tip = at(m, 0.60f, tall);
            for (auto [p, q] : {std::pair{a, b}, {b, c0}, {c0, a}}) gold.tri(p, q, tip, on, on, on);
            const glm::vec3 g = at(m, 0.515f, 0.02f), up(0, 0.055f, 0), out = glm::normalize(g - at(m, 0, 0.02f)) * 0.03f, side = at(m + half * 0.55f, 0.505f, 0.02f) - g;
            for (auto [p, q] : {std::pair{up, -side}, {-side, -up}, {-up, side}, {side, up}}) gems.tri(g + p, g + q, g + out, on, on, on);
        }
        t.addSkinned(gold, Part::Trim);
        t.addSkinned(gems, Part::Crystal);
    }
    int h1 = t.addJoint("wz_hat1", t.nodeOf(head), tilt({0, 0.24f, 0}));
    out.push_back({t.nodeOf(h1), tilt({0, 0.58f, -0.10f}) - tilt({0, 0.24f, 0}), 260, 17, 0.3f});
    int h2 = t.addJoint("wz_hat2", t.nodeOf(h1), tilt({0, 0.58f, -0.10f}));
    out.push_back({t.nodeOf(h2), tilt({0, 0.82f, -0.36f}) - tilt({0, 0.58f, -0.10f}), 150, 11, 0.6f});
    int h3 = t.addJoint("wz_hat3", t.nodeOf(h2), tilt({0, 0.82f, -0.36f}));
    out.push_back({t.nodeOf(h3), tilt({0, 0.74f, -0.72f}) - tilt({0, 0.82f, -0.36f}), 90, 7, 0.9f});
    auto hatRing = [&](glm::vec3 c, float r, float lean, Weights w, float wave = 0) { // lean = how far the ring has turned towards the back
        Ring q;
        for (int i = 0; i < kHat; ++i) {
            float a = kTau * (float(i) + 0.5f) / kHat;
            glm::vec3 p(std::sin(a) * r, 0, std::cos(a) * r);
            p = glm::angleAxis(-lean, glm::vec3(1, 0, 0)) * p;
            p.y += wave * (std::cos(2 * a) * 0.6f - 0.4f + 0.35f * std::sin(3 * a));
            q.push_back({tilt(c + p), w});
        }
        return q;
    };
    Weights onHead = blend(head, head, 0);
    // Four silhouettes that differ from above as well: a hood, a tall cone, a wide flat hat and a cap with horns. The cones have seven rings from
    // the band to the tip. The tail of the hood hangs on the same three joints.
    struct Hat { glm::vec4 ring[7]; float lean[7]; float brim, wave; }; // x, y, z, radius
    static const Hat hats[kHats] = {
        {{{0, 0.30f, -0.02f, 0.46f}, {0, 0.42f, -0.10f, 0.36f}, {0, 0.46f, -0.28f, 0.25f}, {0, 0.40f, -0.50f, 0.18f}, {0, 0.22f, -0.72f, 0.13f}, {0, -0.04f, -0.86f, 0.09f}, {0, -0.30f, -0.90f, 0.004f}}, {0.1f, 0.5f, 1.1f, 1.7f, 2.3f, 2.8f, 3}, 0, 0}, // hood
        {{{0, 0.05f, 0, 0.47f}, {0, 0.40f, -0.01f, 0.37f}, {0, 0.76f, -0.03f, 0.27f}, {0, 1.10f, -0.08f, 0.175f}, {0, 1.38f, -0.16f, 0.105f}, {0, 1.58f, -0.26f, 0.05f}, {0, 1.70f, -0.38f, 0.004f}}, {0, 0, 0.1f, 0.2f, 0.4f, 0.55f, 0.6f}, 0.60f, 0.02f}, // tall
        {{{0, 0.05f, 0, 0.50f}, {0, 0.18f, 0, 0.48f}, {0, 0.27f, 0, 0.43f}, {0, 0.31f, 0, 0.33f}, {0, 0.33f, 0, 0.22f}, {0, 0.34f, 0, 0.10f}, {0, 0.34f, 0, 0.004f}}, {}, 0.92f, 0.065f}, // wide
        {{{0, 0.05f, 0, 0.48f}, {0, 0.18f, 0, 0.46f}, {0, 0.30f, -0.01f, 0.39f}, {0, 0.38f, -0.02f, 0.29f}, {0, 0.43f, -0.02f, 0.18f}, {0, 0.45f, -0.02f, 0.08f}, {0, 0.45f, -0.02f, 0.004f}}, {}, 0, 0}, // horned
    };
    const Weights hang[7] = {onHead, blend(head, h1, 0.6f), blend(h1, h2, 0.45f), blend(h2, h3, 0.25f), blend(h2, h3, 0.75f), blend(h3, h3, 0), blend(h3, h3, 0)};
    for (int k = 0; k < (lich ? 0 : kHats); ++k) {
        const Hat& hat = hats[k];
        const bool hood = k == 0, tall = k == 1, wide = k == 2, horned = k == 3;
        Shape hCloth, hDark, hTrim, hAccent;
        std::vector<Ring> cone;
        if (hood) { // open in front, down to the shoulders on the sides and behind
            static constexpr float kEdge[kHat / 2] = {0.10f, 0.02f, -0.36f, -0.58f, -0.60f, -0.60f}; // height of the edge from the front to the back
            auto wrap = [&](float f, float r) { // f: 0 = the edge, 1 = where the tail begins
                Ring q;
                for (int i = 0; i < kHat; ++i) {
                    const float a = kTau * (float(i) + 0.5f) / kHat, edge = kEdge[i < kHat / 2 ? i : kHat - 1 - i];
                    const float bun = std::max(0.f, -std::cos(a)) * 0.31f * (1 - f * f); // room for the hair behind
                    q.push_back({tilt({std::sin(a) * r, glm::mix(edge, 0.30f, f), std::cos(a) * (r + bun) - 0.02f * f}), onHead});
                }
                return q;
            };
            cone = {wrap(0.05f, 0.60f), wrap(0.55f, 0.60f)};
            skin(hAccent, {wrap(-0.02f, 0.58f), wrap(-0.02f, 0.64f), wrap(0.20f, 0.64f), wrap(0.22f, 0.59f)});
        }
        for (int r = 0; r < 7; ++r) cone.push_back(hatRing(glm::vec3(hat.ring[r]), hat.ring[r].w, hat.lean[r], tall || hood ? hang[r] : onHead));
        skin(hCloth, cone);
        if (hat.brim > 0) {
            const float b = hat.brim, w = hat.wave, rim = wide ? 0.12f : 0.07f;
            skin(hCloth, {hatRing({0, 0.04f, 0}, 0.46f, 0, onHead), hatRing({0, 0, 0}, glm::mix(0.46f, b, 0.52f), 0, onHead, w * 0.35f), hatRing({0, -0.05f, 0}, b, 0, onHead, w)});
            skin(hAccent, {hatRing({0, -0.05f, 0}, b, 0, onHead, w), hatRing({0, -0.062f, 0}, b + rim, 0, onHead, w * 1.12f)});
            skin(hDark, {hatRing({0, -0.075f, 0}, b + rim - 0.015f, 0, onHead, w * 1.06f), hatRing({0, -0.02f, 0}, 0.45f, 0, onHead)}); // underside
        }
        if (!hood) skin(hAccent, {hatRing({0, 0.03f, 0}, 0.55f, 0, onHead), hatRing({0, 0.18f, 0}, 0.52f, 0, onHead), hatRing({0, 0.20f, 0}, 0.42f, 0, onHead)});
        if (tall) // two broad bands further up
            for (float y : {0.52f, 0.92f}) {
                auto around = [&](float h) { // the cone at this height
                    int r = 0;
                    while (r < 5 && hat.ring[r + 1].y < h) ++r;
                    const glm::vec4 at = glm::mix(hat.ring[r], hat.ring[r + 1], (h - hat.ring[r].y) / (hat.ring[r + 1].y - hat.ring[r].y));
                    return hatRing(glm::vec3(at), at.w + 0.018f, glm::mix(hat.lean[r], hat.lean[r + 1], 0.5f), blend(h1, h2, h < 0.7f ? 0.3f : 0.8f));
                };
                skin(hAccent, {around(y), around(y + 0.09f), around(y + 0.18f)});
            }
        if (wide) { // a long feather lies over the brim
            glm::vec3 quill[5] = {{-0.44f, 0.12f, 0.20f}, {-0.66f, 0.34f, -0.04f}, {-0.81f, 0.45f, -0.37f}, {-0.79f, 0.41f, -0.75f}, {-0.62f, 0.24f, -1.08f}};
            float width[5] = {0.03f, 0.14f, 0.19f, 0.15f, 0.004f};
            for (int q = 0; q < 4; ++q)
                for (float side : {-1.f, 1.f}) {
                    glm::vec3 out0(side * width[q], -0.03f, 0), out1(side * width[q + 1], -0.03f, 0);
                    both(hTrim, {tilt(quill[q]), onHead}, {tilt(quill[q + 1]), onHead}, {tilt(quill[q + 1] + out1), onHead});
                    both(hTrim, {tilt(quill[q]), onHead}, {tilt(quill[q + 1] + out1), onHead}, {tilt(quill[q] + out0), onHead});
                }
        }
        if (horned)
            for (float side : {-1.f, 1.f}) { // out to the side, then up
                static constexpr glm::vec4 kHorn[6] = {{0.40f, 0.14f, 0, 0.15f}, {0.62f, 0.17f, 0, 0.14f}, {0.84f, 0.27f, 0.01f, 0.115f}, {0.98f, 0.47f, 0.02f, 0.085f}, {1.00f, 0.70f, 0.02f, 0.05f}, {0.92f, 0.92f, 0.01f, 0.004f}};
                std::vector<Ring> horn;
                for (int q = 0; q < 6; ++q) {
                    const glm::vec2 d = glm::normalize(glm::vec2(kHorn[std::min(q + 1, 5)]) - glm::vec2(kHorn[std::max(q - 1, 0)])); // the way it grows
                    Ring ring;
                    for (int i = 0; i < 6; ++i) {
                        const float a = side * kTau * float(i) / 6, u = std::cos(a) * kHorn[q].w;
                        ring.push_back({tilt({side * (kHorn[q].x - d.y * u), kHorn[q].y + d.x * u, kHorn[q].z + std::sin(a) * kHorn[q].w}), onHead});
                    }
                    horn.push_back(ring);
                }
                skin(hTrim, horn);
            }
        t.addSkinned(hCloth, Part::Cloth, Wear::Hat, k);
        t.addSkinned(hDark, Part::ClothDark, Wear::Hat, k);
        t.addSkinned(hTrim, Part::Trim, Wear::Hat, k);
        t.addSkinned(hAccent, Part::Accent, Wear::Hat, k);
    }

    // ---- emblems: large on the front and the back of the skirt, on a dark patch so that no pattern hides them
    using V2 = glm::vec2;
    auto turned = [](float a, float r) { return V2(std::sin(a) * r, std::cos(a) * r); };
    for (int look = 0; look < (lich ? 0 : kEmblems); ++look) {
        std::vector<std::array<V2, 3>> sign;
        auto star = [&](int points, float in, float out) {
            for (int i = 0; i < points * 2; ++i) sign.push_back({V2(0), turned(kTau * float(i) / float(points * 2), i % 2 ? in : out), turned(kTau * float(i + 1) / float(points * 2), i % 2 ? out : in)});
        };
        auto band = [&](int n, float in, float out, float turn) { // ring, square or triangle outline
            for (int i = 0; i < n; ++i) {
                float a = turn + kTau * float(i) / float(n), b = turn + kTau * float(i + 1) / float(n);
                sign.push_back({turned(a, in), turned(a, out), turned(b, out)});
                sign.push_back({turned(a, in), turned(b, out), turned(b, in)});
            }
        };
        switch (look) {
        case 0: star(5, 0.42f, 1); break;
        case 1: // moon
            for (int i = 0; i < 9; ++i) {
                float a = 0.55f + 5.2f * float(i) / 9, b = 0.55f + 5.2f * float(i + 1) / 9;
                auto inner = [&](float x) { return turned(x, 0.72f) + V2(0.36f, 0.10f); };
                V2 p = turned(a, 1), q = turned(b, 1), u = i ? inner(a) : p, v = i < 8 ? inner(b) : q;
                sign.push_back({p, q, v});
                sign.push_back({p, v, u});
            }
            break;
        case 2: star(8, 0.62f, 1); break;                                        // sun
        case 3: band(4, 0.55f, 1, 0); star(4, 0.12f, 0.40f); break;              // diamond
        case 4: band(3, 0.50f, 1.1f, 0); break;                                  // triangle
        case 5: band(10, 0.66f, 1, 0); star(5, 0.36f, 0.38f); break;             // eye
        case 6: sign = {{V2(-0.8f, 0.95f), V2(0.8f, 0.95f), V2(0)}, {V2(0), V2(0.8f, -0.95f), V2(-0.8f, -0.95f)}}; break; // hourglass
        default: sign = {{V2(-1, 0.8f), V2(-0.45f, -0.7f), V2(-0.2f, -0.1f)}, {V2(0, 1), V2(0.42f, -0.7f), V2(-0.42f, -0.7f)}, {V2(1, 0.8f), V2(0.2f, -0.1f), V2(0.45f, -0.7f)}}; // crown
        }
        Shape emblem, patch;
        for (bool front : {true, false}) {
            const float size = front ? 0.21f : 0.25f, middle = front ? 0.36f : 0.41f, lift = front ? 0.045f : 0.024f; // in front below the buckle and over the two strips
            std::function<void(Shape&, V2, V2, V2, float, int)> sew = [&](Shape& s, V2 a, V2 b, V2 c, float off, int finer) { // in small pieces, which follow the curve
                if (finer) {
                    const V2 ab = (a + b) / 2.f, bc = (b + c) / 2.f, ca = (c + a) / 2.f;
                    for (auto [x, y, z] : {std::array{a, ab, ca}, {ab, b, bc}, {ca, bc, c}, {ab, bc, ca}}) sew(s, x, y, z, off, finer - 1);
                    return;
                }
                auto place = [&](V2 p) { return onSkirt((front ? 0.f : 0.5f) + p.x * size / (kTau * (0.53f - p.y * 0.14f)), middle + p.y * size, off); };
                both(s, place(a), place(b), place(c));
            };
            for (int i = 0; i < 12; ++i) sew(patch, V2(0), turned(kTau * float(i) / 12, 1.24f), turned(kTau * float(i + 1) / 12, 1.24f), lift, 2);
            for (const auto& f : sign) sew(emblem, f[0], f[1], f[2], lift + 0.014f, 2);
        }
        t.addSkinned(patch, Part::ClothDark, Wear::Emblem, look);
        t.addSkinned(emblem, Part::Trim, Wear::Emblem, look);
    }
    t.addSkinned(cloth, Part::Cloth);
    t.addSkinned(dark, Part::ClothDark);
    t.addSkinned(trim, Part::Trim);
    t.addSkinned(leather, Part::Leather);
    t.addSkinned(accent, lich ? Part::ClothDark : Part::Accent);

    // ---- staff: gnarled shaft, four different heads, large enough to tell them apart, a floating crystal. Stands along the hand slot's y axis.
    int slot = mage.findNode("handslot.r");
    Shape wood, gold, crystal;
    const float big = lich ? 1.f : 1.7f, neck = lich ? 1.10f : 0.95f; // the head: how much larger than drawn here, and where it begins
    auto tube = [](Shape& s, const std::vector<std::pair<glm::vec3, float>>& path, int sides) {
        std::vector<Ring> rings;
        for (size_t i = 0; i < path.size(); ++i) {
            glm::vec3 d = glm::normalize(path[std::min(i + 1, path.size() - 1)].first - path[i ? i - 1 : 0].first);
            glm::vec3 x = glm::normalize(glm::cross(d, std::abs(d.z) > 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1))), z = glm::cross(x, d);
            Ring q;
            for (int k = 0; k < sides; ++k) {
                float a = kTau * float(k) / float(sides);
                q.push_back({path[i].first + (x * std::cos(a) + z * std::sin(a)) * path[i].second, {}});
            }
            rings.push_back(q);
        }
        skin(s, rings);
    };
    tube(wood, {{{0, -0.98f, 0}, 0.012f}, {{0.01f, -0.85f, 0}, 0.045f}, {{-0.012f, -0.4f, 0.01f}, 0.042f}, {{0.012f, 0, 0}, 0.046f}, {{-0.01f, 0.5f, -0.01f}, 0.045f}, {{0.01f, neck - 0.15f, 0}, 0.055f}, {{0, neck + 0.04f, 0}, 0.075f}}, 6);
    tube(gold, {{{0, neck - 0.04f, 0}, 0.09f}, {{0, neck, 0}, 0.105f}, {{0, neck + 0.05f, 0}, 0.09f}, {{0, neck + 0.06f, 0}, 0.02f}}, 8);
    t.addRigid(wood, Part::Wood, slot);
    t.addRigid(gold, Part::Trim, slot);
    auto enlarge = [&](glm::vec3 p) { return glm::vec3(p.x * big, neck + (p.y - 1.10f) * big, p.z * big); };
    auto staffHead = [&](Shape& s, std::vector<std::pair<glm::vec3, float>> path, int sides) {
        for (auto& [p, r] : path) p = enlarge(p), r *= big;
        tube(s, path, sides);
    };
    for (int i = 0; i < 3; ++i) {
        float a = kTau * float(i) / 3;
        glm::vec3 d(std::cos(a), 0, std::sin(a));
        auto at = [&](float r, float y) { return d * r + glm::vec3(0, y, 0); };
        staffHead(wood, {{at(0.04f, 1.12f), 0.045f}, {at(0.17f, 1.23f), 0.045f}, {at(0.235f, 1.40f), 0.038f}, {at(0.20f, 1.57f), 0.028f}, {at(0.10f, 1.68f), 0.006f}}, 5);
    }
    t.addRigid(wood, Part::Wood, slot, Wear::Staff, 0); // the first staff: claws
    glm::vec3 c(0, 1.43f, 0);
    auto bow = [&](float from, float to, int n, float r, auto thick) { // part of a circle around the crystal
        std::vector<std::pair<glm::vec3, float>> path;
        for (int i = 0; i <= n; ++i) {
            const float f = float(i) / float(n), a = kTau * glm::mix(from, to, f);
            path.push_back({c + glm::vec3(std::sin(a), std::cos(a), 0) * r, thick(f)});
        }
        return path;
    };
    if (!lich) {
        staffHead(gold, bow(0.09f, 0.91f, 10, 0.29f, [](float f) { return 0.006f + 0.062f * std::sin(f * kTau / 2); }), 5); // a crescent, open at the top
        t.addRigid(gold, Part::Trim, slot, Wear::Staff, 1);
        staffHead(gold, bow(0, 1, 12, 0.27f, [](float) { return 0.032f; }), 5); // a ring with four points
        for (int i = 1; i < 8; i += 2) {
            const float a = kTau * float(i) / 8;
            const glm::vec3 d(std::sin(a), std::cos(a), 0);
            staffHead(gold, {{c + d * 0.27f, 0.045f}, {c + d * 0.43f, 0.004f}}, 4);
        }
        t.addRigid(gold, Part::Trim, slot, Wear::Staff, 2);
        staffHead(wood, {{{0, 1.08f, 0}, 0.06f}, {{0.17f, 1.20f, 0}, 0.055f}, {{0.29f, 1.40f, 0}, 0.050f}, {{0.24f, 1.64f, 0}, 0.046f}, {{0.05f, 1.77f, 0}, 0.042f}, {{-0.14f, 1.73f, 0}, 0.034f}, {{-0.22f, 1.60f, 0}, 0.024f}, {{-0.17f, 1.50f, 0}, 0.006f}}, 6); // a crook, the crystal hangs in it
        t.addRigid(wood, Part::Wood, slot, Wear::Staff, 3);
        staffHead(gold, {{{0, 1.60f, 0}, 0.014f}, {{0.02f, 1.78f, 0}, 0.014f}}, 4);
        t.addRigid(gold, Part::Trim, slot, Wear::Staff, 3);
    }
    for (int i = 0; i < 6; ++i) {
        float a = kTau * float(i) / 6, b = kTau * float(i + 1) / 6;
        glm::vec3 p(std::cos(a) * 0.125f, 0.02f, std::sin(a) * 0.125f), q(std::cos(b) * 0.125f, 0.02f, std::sin(b) * 0.125f);
        crystal.tri(enlarge(c + p), enlarge(c + q), enlarge(c + glm::vec3(0, 0.21f, 0)));
        crystal.tri(enlarge(c + q), enlarge(c + p), enlarge(c - glm::vec3(0, 0.19f, 0)));
    }
    t.addRigid(crystal, Part::Crystal, slot);
    ModelNode tip;
    tip.name = kStaffTipNode;
    tip.parent = slot;
    tip.rest.t = enlarge(c);
    mage.nodes.push_back(tip);
    return out;
}

void swing(const ModelData& m, const std::vector<Dangle>& dangles, const Pose& pose, const glm::mat4& base, float dt, std::vector<DangleState>& state, std::vector<glm::mat4>& globals) {
    bool fresh = state.size() != dangles.size();
    if (fresh) state.assign(dangles.size(), {});
    glm::mat4 back = glm::inverse(base);
    for (size_t i = 0; i < dangles.size(); ++i) {
        const Dangle& d = dangles[i];
        size_t n = size_t(d.node);
        globals[n] = globals[size_t(m.nodes[n].parent)] * pose[n].matrix(); // the parent may have swung already
        glm::mat4 w = base * globals[n];
        glm::vec3 pivot(w[3]), rest = glm::vec3(w * glm::vec4(d.tip, 1)), restDir = rest - pivot;
        float len = glm::length(restDir);
        restDir /= len;
        DangleState& s = state[i];
        if (fresh || glm::length(s.pos - rest) > 3) s = {rest, {}}; // appeared or teleported
        for (float left = std::min(dt, 0.1f); left > 1e-5f; left -= 1.f / 120) {
            float h = std::min(left, 1.f / 120);
            s.vel += ((rest - s.pos) * d.stiffness - s.vel * d.damping) * h;
            s.pos += s.vel * h;
        }
        glm::vec3 dir = glm::normalize(s.pos - pivot);
        float angle = std::acos(glm::clamp(glm::dot(dir, restDir), -1.f, 1.f));
        if (angle > d.limit) dir = glm::normalize(glm::slerp(glm::quat(1, 0, 0, 0), glm::rotation(restDir, dir), d.limit / angle) * restDir);
        s.pos = pivot + dir * len;
        glm::mat4 turn = glm::translate(glm::mat4(1), pivot) * glm::mat4_cast(glm::rotation(restDir, dir)) * glm::translate(glm::mat4(1), -pivot);
        globals[n] = back * turn * w;
    }
}

} // namespace wz
