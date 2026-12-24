// 2D collision helpers. The simulation is flat: vec2 is (world x, world z).
#pragma once
#include "types.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace wz {

struct Obb { // oriented box; "angle" is the direction of its long axis
    vec2 pos{0};
    float angle = 0;
    vec2 half{0.5f};
};

inline vec2 toLocal(const Obb& b, vec2 p) {
    vec2 x = dirFromAngle(b.angle), d = p - b.pos;
    return {glm::dot(d, x), cross2(x, d)};
}
inline vec2 dirToWorld(const Obb& b, vec2 v) {
    vec2 x = dirFromAngle(b.angle);
    return x * v.x + vec2(-x.y, x.x) * v.y;
}

inline float distanceTo(const Obb& b, vec2 p) {
    vec2 l = toLocal(b, p);
    return glm::length(glm::max(glm::abs(l) - b.half, vec2(0)));
}

// Moves a circle out of a box. Returns true if they were touching.
inline bool pushOut(const Obb& b, vec2& p, float r) {
    vec2 l = toLocal(b, p);
    vec2 c = glm::clamp(l, -b.half, b.half);
    vec2 d = l - c;
    float d2 = glm::dot(d, d);
    if (d2 >= r * r) return false;
    if (d2 > 1e-8f) {
        float len = std::sqrt(d2);
        l = c + d / len * r;
    } else { // centre is inside: leave through the nearest face
        vec2 pen = b.half - glm::abs(l);
        if (pen.x < pen.y) l.x = std::copysign(b.half.x + r, l.x);
        else l.y = std::copysign(b.half.y + r, l.y);
    }
    p = b.pos + dirToWorld(b, l);
    return true;
}
inline bool pushOutCircle(vec2 c, float cr, vec2& p, float r) {
    vec2 d = p - c;
    float len = glm::length(d), want = cr + r;
    if (len >= want) return false;
    p = len > 1e-4f ? c + d / len * want : c + vec2(want, 0);
    return true;
}

// Ray casts return the distance along the (unit) direction, if it hits within maxDist.
inline std::optional<float> rayCircle(vec2 o, vec2 d, float maxDist, vec2 c, float r) {
    vec2 m = o - c;
    float b = glm::dot(m, d), q = glm::dot(m, m) - r * r;
    if (q <= 0) return 0.f;
    if (b > 0) return {};
    float disc = b * b - q;
    if (disc < 0) return {};
    float t = -b - std::sqrt(disc);
    return t <= maxDist ? std::optional(t) : std::nullopt;
}
inline std::optional<float> rayObb(vec2 o, vec2 d, float maxDist, const Obb& b, float grow = 0) {
    vec2 lo = toLocal(b, o), x = dirFromAngle(b.angle);
    vec2 ld{glm::dot(d, x), cross2(x, d)}, h = b.half + grow;
    float t0 = 0, t1 = maxDist;
    for (int i = 0; i < 2; ++i) {
        if (std::abs(ld[i]) < 1e-7f) {
            if (std::abs(lo[i]) > h[i]) return {};
            continue;
        }
        float a = (-h[i] - lo[i]) / ld[i], c = (h[i] - lo[i]) / ld[i];
        if (a > c) std::swap(a, c);
        t0 = std::max(t0, a);
        t1 = std::min(t1, c);
        if (t0 > t1) return {};
    }
    return t0;
}

inline float distToSegment(vec2 p, vec2 a, vec2 b) {
    vec2 ab = b - a;
    float l2 = glm::dot(ab, ab);
    float t = l2 > 0 ? glm::clamp(glm::dot(p - a, ab) / l2, 0.f, 1.f) : 0.f;
    return glm::length(p - (a + ab * t));
}

} // namespace wz
