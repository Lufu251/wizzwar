#include "wizard.hpp"
#include <algorithm>
#include <array>
#include <functional>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

namespace wz {

static constexpr float kTau = 6.28318530718f;

const std::set<std::string>& replacedMageParts() {
    static const std::set<std::string> s = {"Spellbook", "Spellbook_open", "1H_Wand", "2H_Staff", "Mage_Hat", "Mage_Cape", "Mage_Body"};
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
    void addSkinned(Shape& s, Part part, uint8_t looks = 255) {
        s.p.looks = looks;
        s.p.skinned = true;
        s.p.node = m.jointNodes[0];
        s.p.part = part;
        m.primitives.push_back(std::move(s.p));
        s = {};
    }
    void addRigid(Shape& s, Part part, int node) {
        s.p.node = node;
        s.p.part = part;
        m.primitives.push_back(std::move(s.p));
        s = {};
    }
    ModelData& m;
    std::vector<glm::mat4> globals;
};

} // namespace

std::vector<Dangle> dressWizard(ModelData& mage) {
    std::vector<Dangle> out;
    for (const char* need : {"chest", "spine", "hips", "head", "lowerarm.l", "lowerarm.r", "handslot.r"})
        if (mage.findNode(need) < 0) return out; // the placeholder box
    Tailor t(mage);
    int chest = t.jointOf("chest"), spine = t.jointOf("spine"), hips = t.jointOf("hips"), head = t.jointOf("head");
    Shape cloth, dark, trim, leather;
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
    skin(trim, {robeRing(0.13f, 0.70f, [&](int i) { return skirt(i, 1); }, 0.012f), robeRing(0.035f, 0.76f, [&](int i) { return skirt(i, 1); }, 0.03f)});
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
    skin(dark, {cape(1.29f, 0.19f, 0), cape(1.21f, 0.40f, 0), cape(1.03f, 0.55f, 0.045f)});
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
        skin(trim, {ring(0.72f, 0.265f, 0.09f, blend(lower, cuff, 0.85f)), ring(0.79f, 0.30f, 0.115f, blend(lower, cuff, 1))});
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
    auto tilt = [&](glm::vec3 p) { return hatAt + glm::angleAxis(-0.17f, glm::vec3(1, 0, 0)) * p; };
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
    // Four silhouettes. Every hat has seven rings from the band to the tip and hangs on the same three joints.
    struct Hat { glm::vec4 ring[7]; float lean[7]; float brim, wave; }; // x, y, z, radius
    static const Hat hats[4] = {
        {{{0, 0.05f, 0, 0.50f}, {0, 0.28f, -0.01f, 0.385f}, {0, 0.55f, -0.08f, 0.285f}, {0, 0.75f, -0.22f, 0.205f}, {0, 0.82f, -0.40f, 0.135f}, {0, 0.80f, -0.57f, 0.065f}, {0, 0.74f, -0.72f, 0.004f}}, {0, 0, 0.25f, 0.75f, 1.35f, 1.8f, 2}, 0.845f, 0.085f}, // folded back
        {{{0, 0.05f, 0, 0.50f}, {0, 0.33f, -0.01f, 0.40f}, {0, 0.66f, -0.04f, 0.29f}, {0, 0.98f, -0.10f, 0.185f}, {0, 1.24f, -0.20f, 0.105f}, {0, 1.42f, -0.31f, 0.05f}, {0, 1.54f, -0.42f, 0.004f}}, {0, 0, 0.1f, 0.2f, 0.4f, 0.55f, 0.6f}, 0.76f, 0.04f}, // tall
        {{{0, 0.05f, 0, 0.52f}, {0, 0.24f, 0, 0.47f}, {0, 0.38f, -0.02f, 0.36f}, {0.02f, 0.47f, -0.05f, 0.23f}, {0.07f, 0.54f, -0.10f, 0.12f}, {0.15f, 0.57f, -0.16f, 0.06f}, {0.23f, 0.54f, -0.22f, 0.004f}}, {0, 0, 0.1f, 0.2f, 0.4f, 0.6f, 0.8f}, 1.04f, 0.15f}, // broad and floppy
        {{{0, 0.05f, 0, 0.50f}, {0.05f, 0.30f, -0.01f, 0.385f}, {0.17f, 0.54f, -0.04f, 0.285f}, {0.14f, 0.78f, -0.08f, 0.205f}, {-0.06f, 0.95f, -0.12f, 0.145f}, {-0.29f, 1.01f, -0.14f, 0.08f}, {-0.50f, 0.95f, -0.14f, 0.004f}}, {0, 0, 0.05f, 0.05f, 0.1f, 0.1f, 0.1f}, 0.845f, 0.11f}, // crooked
    };
    const Weights hang[7] = {onHead, blend(head, h1, 0.6f), blend(h1, h2, 0.45f), blend(h2, h3, 0.25f), blend(h2, h3, 0.75f), blend(h3, h3, 0), blend(h3, h3, 0)};
    for (int k = 0; k < 4; ++k) {
        const Hat& hat = hats[k];
        uint8_t looks = 0;
        for (int l = 0; l < kLooks; ++l)
            if (hatOf(l) == k) looks |= uint8_t(1 << l);
        Shape hCloth, hDark, hTrim, hLeather;
        std::vector<Ring> cone;
        for (int r = 0; r < 7; ++r) cone.push_back(hatRing(glm::vec3(hat.ring[r]), hat.ring[r].w, hat.lean[r], hang[r]));
        skin(hCloth, cone);
        float b = hat.brim, w = hat.wave;
        skin(hCloth, {hatRing({0, 0.04f, 0}, 0.50f, 0, onHead), hatRing({0, 0.0f, 0}, glm::mix(0.50f, b, 0.52f), 0, onHead, w * 0.35f), hatRing({0, -0.05f, 0}, b, 0, onHead, w)});
        skin(hTrim, {hatRing({0, -0.05f, 0}, b, 0, onHead, w), hatRing({0, -0.062f, 0}, b + 0.05f, 0, onHead, w * 1.12f)});
        skin(hDark, {hatRing({0, -0.075f, 0}, b + 0.035f, 0, onHead, w * 1.06f), hatRing({0, -0.02f, 0}, 0.48f, 0, onHead)}); // underside
        skin(hLeather, {hatRing({0, 0.03f, 0}, 0.575f, 0, onHead), hatRing({0, 0.165f, 0}, k == 2 ? 0.545f : 0.52f, 0, onHead), hatRing({0, 0.185f, 0}, k == 2 ? 0.48f : 0.42f, 0, onHead)});
        if (k == 1) // two metal bands further up
            for (float y : {0.52f, 0.82f}) {
                float at = (y - 0.33f) / 0.33f, r = y < 0.66f ? glm::mix(0.40f, 0.29f, at) : glm::mix(0.29f, 0.185f, (y - 0.66f) / 0.32f), z = y < 0.66f ? -0.03f : -0.07f;
                skin(hTrim, {hatRing({0, y, z}, r + 0.022f, 0.12f, blend(h1, h2, y < 0.66f ? 0.3f : 0.8f)), hatRing({0, y + 0.075f, z}, r - 0.005f, 0.12f, blend(h1, h2, y < 0.66f ? 0.35f : 0.85f))});
            }
        if (k == 2) { // a long feather lies over the brim
            glm::vec3 quill[5] = {{-0.44f, 0.10f, 0.16f}, {-0.60f, 0.30f, -0.05f}, {-0.70f, 0.38f, -0.34f}, {-0.68f, 0.32f, -0.66f}, {-0.56f, 0.18f, -0.96f}};
            float width[5] = {0.02f, 0.10f, 0.14f, 0.11f, 0.004f};
            for (int q = 0; q < 4; ++q)
                for (float side : {-1.f, 1.f}) {
                    glm::vec3 out0(side * width[q], -0.03f, 0), out1(side * width[q + 1], -0.03f, 0);
                    glm::vec3 a = tilt(quill[q]), c = tilt(quill[q + 1]), d = tilt(quill[q] + out0), e = tilt(quill[q + 1] + out1);
                    Weights u = blend(head, h1, float(q) * 0.2f), v = blend(head, h1, float(q + 1) * 0.2f);
                    for (int back = 0; back < 2; ++back) {
                        if (back) std::swap(a, c), std::swap(d, e), std::swap(u, v);
                        hTrim.tri(a, c, e, u, v, v);
                        hTrim.tri(a, e, d, u, v, u);
                    }
                }
        }
        if (k == 3) { // a charm dangles from the tip
            glm::vec3 c(-0.54f, 0.84f, -0.14f);
            for (int q = 0; q < 6; ++q) {
                float a0 = kTau * float(q) / 6, a1 = kTau * float(q + 1) / 6;
                glm::vec3 p = c + glm::vec3(std::cos(a0), 0, std::sin(a0)) * 0.075f, r = c + glm::vec3(std::cos(a1), 0, std::sin(a1)) * 0.075f;
                hTrim.tri(tilt(r), tilt(p), tilt(c + glm::vec3(0, 0.10f, 0)), hang[6], hang[6], hang[6]);
                hTrim.tri(tilt(p), tilt(r), tilt(c - glm::vec3(0, 0.12f, 0)), hang[6], hang[6], hang[6]);
            }
        }
        t.addSkinned(hCloth, Part::Cloth, looks);
        t.addSkinned(hDark, Part::ClothDark, looks);
        t.addSkinned(hTrim, Part::Trim, looks);
        t.addSkinned(hLeather, Part::Leather, looks);
    }

    // ---- emblem of each look: on the front and back of the hat band, and large on the back of the robe
    using V2 = glm::vec2;
    auto turned = [](float a, float r) { return V2(std::sin(a) * r, std::cos(a) * r); };
    for (int look = 0; look < kLooks; ++look) {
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
        Shape emblem;
        for (const auto& f : sign) {
            auto put = [&](auto place, auto weight) {
                glm::vec3 a = place(f[0]), b = place(f[1]), c = place(f[2]);
                emblem.tri(a, b, c, weight, weight, weight);
                emblem.tri(a, c, b, weight, weight, weight);
            };
            for (float side : {1.f, -1.f}) put([&](V2 p) { return tilt(glm::vec3(p.x * 0.17f * side, 0.14f + p.y * 0.17f, side * (0.585f - p.y * 0.075f - 0.12f * p.x * p.x * 0.4f))); }, onHead);
            put([&](V2 p) { return glm::vec3(-p.x * 0.20f, 0.37f + p.y * 0.20f, -(0.60f - p.y * 0.105f - 0.035f * p.x * p.x)); }, Weights{{hem[4], hips, 0, 0}, {166, 89, 0, 0}});
        }
        t.addSkinned(emblem, Part::Trim, uint8_t(1 << look));
    }
    t.addSkinned(cloth, Part::Cloth);
    t.addSkinned(dark, Part::ClothDark);
    t.addSkinned(trim, Part::Trim);
    t.addSkinned(leather, Part::Leather);

    // ---- staff: gnarled shaft, three claws, a floating crystal. Stands along the hand slot's y axis.
    int slot = mage.findNode("handslot.r");
    Shape wood, gold, crystal;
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
    tube(wood, {{{0, -0.98f, 0}, 0.012f}, {{0.01f, -0.85f, 0}, 0.045f}, {{-0.012f, -0.4f, 0.01f}, 0.042f}, {{0.012f, 0, 0}, 0.046f}, {{-0.01f, 0.5f, -0.01f}, 0.045f}, {{0.01f, 0.95f, 0}, 0.055f}, {{0, 1.14f, 0}, 0.075f}}, 6);
    tube(gold, {{{0, 1.06f, 0}, 0.09f}, {{0, 1.10f, 0}, 0.105f}, {{0, 1.15f, 0}, 0.09f}, {{0, 1.16f, 0}, 0.02f}}, 8);
    for (int i = 0; i < 3; ++i) {
        float a = kTau * float(i) / 3;
        glm::vec3 d(std::cos(a), 0, std::sin(a));
        auto at = [&](float r, float y) { return d * r + glm::vec3(0, y, 0); };
        tube(wood, {{at(0.04f, 1.12f), 0.045f}, {at(0.17f, 1.23f), 0.045f}, {at(0.235f, 1.40f), 0.038f}, {at(0.20f, 1.57f), 0.028f}, {at(0.10f, 1.68f), 0.006f}}, 5);
    }
    glm::vec3 c(0, 1.43f, 0);
    for (int i = 0; i < 6; ++i) {
        float a = kTau * float(i) / 6, b = kTau * float(i + 1) / 6;
        glm::vec3 p(std::cos(a) * 0.125f, 0.02f, std::sin(a) * 0.125f), q(std::cos(b) * 0.125f, 0.02f, std::sin(b) * 0.125f);
        crystal.tri(c + p, c + q, c + glm::vec3(0, 0.21f, 0));
        crystal.tri(c + q, c + p, c - glm::vec3(0, 0.19f, 0));
    }
    t.addRigid(wood, Part::Wood, slot);
    t.addRigid(gold, Part::Trim, slot);
    t.addRigid(crystal, Part::Crystal, slot);
    ModelNode tip;
    tip.name = kStaffTipNode;
    tip.parent = slot;
    tip.rest.t = c;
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
