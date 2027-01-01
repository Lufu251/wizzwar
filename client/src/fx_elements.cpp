// One visual vocabulary per element, shared by every way of casting it: sprays, beams, bursts, walls, mines, impacts, magicks.
//   Water  round drops, splashes, shiny ground      Life   leaves and motes in soft spirals     Shield  golden hexagonal plates
//   Cold   pale breath, snow, frost on the ground    Lightning  jagged branching arcs, sparks    Arcane  runes, violet-red strands, warped air
//   Earth  stone and dust    Fire  flames and embers    Steam  dense clouds with warm edges     Ice  sharp clear shards
#include "fx.hpp"
#include "ground.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace wz {

static float smooth(float a, float b, float x) {
    x = glm::clamp((x - a) / (b - a), 0.f, 1.f);
    return x * x * (3 - 2 * x);
}
glm::vec3 lightColor(Element e) { return e == Element::Steam ? glm::vec3(0.50f, 0.40f, 0.34f) : e == Element::Ice ? glm::vec3(0.08f, 0.78f, 0.70f) : elementColor(e); }

// ---------------------------------------------------------------- the vocabulary

// One piece of an element flying along vel.
void Fx::emit(Element e, glm::vec3 pos, glm::vec3 vel, float size, float life) {
    Chunk c;
    c.pos = pos;
    c.vel = vel;
    c.life = life;
    c.spin = rnd(-7, 7);
    Particle p;
    p.pos = pos;
    p.vel = vel;
    p.life = life;
    p.rotation = rnd(0, 6);
    switch (e) {
    case Element::Water:
        c.kind = Chunk::Drop;
        c.size = size * 0.55f;
        c.gravity = 13;
        c.spin = 0;
        c.color = glm::mix(glm::vec3(0.02f, 0.16f, 0.90f), glm::vec3(0.10f, 0.48f, 1.45f), rnd());
        return chunk(c);
    case Element::Life:
        if (rnd() < 0.55f) {
            c.kind = Chunk::Leaf;
            c.size = size * 0.75f;
            c.gravity = 1.2f;
            c.drag = 1.8f;
            c.life *= 1.7f;
            c.color = glm::mix(glm::vec3(0.10f, 0.62f, 0.12f), glm::vec3(0.45f, 1.05f, 0.18f), rnd());
            return chunk(c);
        }
        p.color = {0.45f, 1.5f, 0.40f};
        p.size = size * 0.42f;
        p.endSize = size * 0.15f;
        p.gravity = -1.6f;
        p.drag = 1.6f;
        p.life *= 1.4f;
        return add(p);
    case Element::Shield:
        c.kind = Chunk::Panel;
        c.size = size * 0.9f;
        c.drag = 1.8f;
        c.gravity = 2.5f;
        c.color = {1.5f, 0.92f, 0.20f};
        return chunk(c);
    case Element::Cold:
        if (rnd() < 0.22f) { // breath: little of it, clouds belong to Steam
            p.shape = ShapeCloud;
            p.color = {0.50f, 0.72f, 0.92f};
            p.size = size * 0.8f;
            p.endSize = size * 2.0f;
            p.additive = 0.3f;
            p.alpha = 0.24f;
            p.lit = 1;
            p.drag = 2.2f;
            return add(p);
        }
        p.shape = uint32_t(Element::Cold);
        p.color = {1.05f, 1.35f, 1.6f};
        p.size = p.endSize = size * rnd(0.30f, 0.66f);
        p.spin = rnd(-3, 3);
        p.gravity = 1.5f;
        p.drag = 1.4f;
        p.additive = 0.5f;
        p.life *= 1.5f;
        return add(p);
    case Element::Lightning:
        p.shape = ShapeSpark;
        p.color = {2.9f, 2.1f, 4.6f};
        p.size = size * 0.16f;
        p.endSize = 0.01f;
        p.stretch = 4;
        p.vel = vel * 1.5f;
        p.life *= 0.6f;
        p.gravity = 7;
        p.additive = 1;
        return add(p);
    case Element::Arcane:
        if (rnd() < 0.3f) { // a sign torn loose
            p.shape = ShapeRune;
            p.size = size * 0.75f;
            p.endSize = size * 0.4f;
            p.rotation = rnd(-0.4f, 0.4f);
            p.color = {1.5f, 0.07f, 0.78f};
            p.drag = 2;
            p.gravity = -1;
            p.life *= 1.4f;
            p.additive = 0.7f;
            return add(p);
        }
        p.shape = uint32_t(Element::Arcane);
        p.color = {1.7f, 0.05f, 0.80f};
        p.size = size * 0.45f;
        p.endSize = size * 0.1f;
        p.spin = rnd(-6, 6);
        p.drag = 1.8f;
        p.additive = 0.8f;
        return add(p);
    case Element::Earth: return chips(pos, glm::length(vel) > 0.1f ? glm::normalize(vec2(vel.x, vel.z) + 1e-4f) : vec2(0), 1, glm::length(vel), size * 0.42f, 0);
    case Element::Fire:
        c.kind = Chunk::Flame;
        c.size = size * 0.85f;
        c.gravity = -2;
        c.drag = 1;
        return chunk(c);
    case Element::Steam:
        p.shape = ShapeCloud;
        p.color = glm::mix(glm::vec3(0.72f, 0.66f, 0.60f), glm::vec3(1.0f, 0.62f, 0.42f), 0.75f * std::pow(rnd(), 3.f)); // some edges still warm
        p.size = size * 1.1f;
        p.endSize = size * 2.9f;
        p.additive = 0.05f;
        p.alpha = 0.62f;
        p.lit = 0.8f;
        p.drag = 1.8f;
        p.gravity = -1.8f;
        p.life *= 1.5f;
        return add(p);
    case Element::Ice:
        c.kind = Chunk::Shard;
        c.size = size * 0.9f;
        c.gravity = 17;
        c.life *= 1.8f;
        c.color = {0.10f, 0.80f, 0.74f};
        return chunk(c);
    default: return;
    }
}

// A handful flying apart, mostly along dir.
void Fx::scatter(Element e, glm::vec3 pos, vec2 dir, int n, float speed, float size, float life) {
    for (int i = 0; i < n; ++i) {
        vec2 d = dirFromAngle(rnd(0, 6.28f)) * rnd(0.3f, 1.f) + dir * rnd(0.2f, 1.1f);
        emit(e, pos + at(d, 0) * 0.12f, at(d, rnd(0.1f, 0.95f)) * speed * rnd(0.4f, 1.f), size * rnd(0.7f, 1.2f), life * rnd(0.7f, 1.2f));
    }
}

// What an element leaves behind on the ground.
void Fx::groundMark(Element e, vec2 pos, float size) {
    float stay = size > 2 ? 0.55f : 1.f; // large patches go sooner, so they never hide what happens on them
    switch (e) {
    case Element::Water: mark(13, pos, size, tune("water.puddle") * stay, 0); break;
    case Element::Steam: mark(13, pos, size * 0.8f, tune("water.puddle") * 0.4f, 0); break;
    case Element::Cold:
    case Element::Ice: mark(15, pos, size, tune("cold.frost") * stay, 0); break;
    case Element::Fire: mark(8, pos, size * (size > 1.5f ? 0.8f : 1.f), tune("fire.scorch.life") * stay, 1); break;
    case Element::Lightning: mark(8, pos, size * 0.55f, 3, 0.25f); break;
    case Element::Earth: mark(9, pos, size, tune("earth.impact.crackLife") * stay, 0.3f); break;
    case Element::Arcane: if (size < 2) rune(pos, size * 0.8f, 1.6f, {0.85f, 0.03f, 0.48f}); break; // large ones have their sign, see burst()
    case Element::Life: if (size < 2) rune(pos, size * 0.8f, 1.4f, {0.25f, 1.1f, 0.25f}); break;
    default: break;
    }
}
void Fx::rune(vec2 pos, float size, float life, glm::vec3 color, float pattern) { m_runes.push_back({pos, size, life, 0, color, pattern, m_tag}); }
// How bright the sign of an element is: none may drown the others
static glm::vec3 signColor(Element e) {
    switch (e) {
    case Element::Water: return {0.06f, 0.42f, 1.7f};
    case Element::Arcane: return {1.9f, 0.16f, 1.05f};
    case Element::Lightning: return {1.15f, 0.80f, 2.1f};
    case Element::Steam: return {0.85f, 0.74f, 0.64f};
    case Element::Cold: return {0.85f, 1.15f, 1.35f};
    case Element::Ice: return {0.03f, 1.15f, 0.95f};
    case Element::Earth: return {0.72f, 0.46f, 0.22f};
    case Element::Fire: return {1.8f, 0.46f, 0.04f};
    case Element::Life: return {0.26f, 1.3f, 0.28f};
    default: return elementColor(e) * 1.4f;
    }
}
void Fx::sigil(Element e, vec2 pos, float radius, float life) { rune(pos, radius / 0.95f, life, signColor(e), kSigil + float(int(e))); }
void Fx::warp(glm::vec3 pos, float radius, float strength, float life) { m_warps.push_back({pos, radius, strength, life, 0, m_tag}); }
void Fx::column(vec2 pos, float width, float height, glm::vec3 color, float life) { m_columns.push_back({pos, width, height, life, 0, color, m_tag}); }
void Fx::spike(bool ice, vec2 pos, vec2 lean, float height, float life, float delay) {
    if (m_spikes.size() < 160 && hole(pos) > 0.3f) m_spikes.push_back({ice, pos, lean, height, life, -delay, rnd(0, 6), m_tag});
}

// Jagged lightning with branches. The same seed gives the same shape, so it can stand still for a moment and then jump.
void Fx::arc(SceneFrame& f, glm::vec3 a, glm::vec3 b, glm::vec3 color, float width, uint32_t seed, float power, bool branches) const {
    std::mt19937 rng(seed);
    auto r = [&](float lo, float hi) { return lo + (hi - lo) * float(rng() & 0xffff) / 65535.f; };
    float len = glm::length(b - a);
    if (len < 0.05f) return;
    int n = std::clamp(int(len * 2.2f), 3, 24);
    float off = std::min(0.42f, len * 0.13f);
    glm::vec3 prev = a;
    for (int i = 1; i <= n; ++i) {
        float t = float(i) / float(n);
        glm::vec3 p = glm::mix(a, b, t);
        if (i < n) p += glm::vec3(r(-1, 1), r(-0.7f, 0.7f), r(-1, 1)) * off;
        fxRibbon(f, prev, p, width * 3.6f, 0, glm::vec4(color * 1.1f, 0.6f * power), 0, 0.3f);
        fxRibbon(f, prev, p, width, 1, glm::vec4(color * 2.6f, power), 0, 1);
        if (branches && i < n && r(0, 1) < 0.36f) {
            glm::vec3 q = p + glm::normalize(b - a) * r(0.4f, 1.1f) + glm::vec3(r(-1, 1), r(-0.8f, 0.5f), r(-1, 1)) * 0.8f, m = (p + q) * 0.5f + glm::vec3(r(-1, 1), r(-1, 1), r(-1, 1)) * 0.16f;
            fxRibbon(f, p, m, width * 0.7f, 1, glm::vec4(color * 2.0f, power * 0.85f), 0, 1);
            fxRibbon(f, m, q, width * 0.45f, 1, glm::vec4(color * 1.6f, power * 0.6f), 0, 1);
        }
        prev = p;
    }
}
void Fx::strike(glm::vec3 a, glm::vec3 b, glm::vec3 color, float width, float delay) {
    if (m_bolts.size() < 60) m_bolts.push_back({a, b, color, width, -delay, uint32_t(m_rng()), m_tag});
}

// Everything an element does when it goes off around a point. radius is where the damage ends.
void Fx::burst(Element e, vec2 pos, float radius, float power) {
    glm::vec3 c = at(pos, 0.6f);
    auto n = [&](float x) { return std::max(1, int(x * power * (0.4f + 0.6f * amount) * std::min(1.4f, radius / 4))); };
    auto outward = [&](int count, float up0, float up1, float size, float life, float y = 0.5f) {
        for (int i = 0; i < count; ++i) {
            vec2 d = dirFromAngle(6.2832f * (float(i) + rnd()) / float(count));
            emit(e, at(pos + d * 0.45f, y), at(d * (radius - 0.5f) / life * rnd(0.55f, 1.f), rnd(up0, up1)), size * rnd(0.7f, 1.25f), life * rnd(0.8f, 1.1f));
        }
    };
    groundMark(e, pos, radius * 0.95f);
    sigil(e, pos, radius, 0.75f);
    switch (e) {
    case Element::Water:
        outward(n(46), 2.5f, 6, 0.34f, 0.55f);
        scatter(e, c, {0, 0}, n(14), 5, 0.3f, 0.6f);
        break;
    case Element::Life:
        for (int i = 0; i < n(40); ++i) { // unwinds as a spiral
            float a = float(i) * 0.7f, r = radius * std::sqrt(rnd()) * 0.95f;
            vec2 d = dirFromAngle(a);
            emit(e, at(pos + d * r * 0.5f, rnd(0.1f, 0.6f)), at(d * 1.6f + vec2(-d.y, d.x) * 3.2f, rnd(1, 3)), 0.36f, rnd(0.7f, 1.2f));
        }
        break;
    case Element::Cold:
        outward(n(40), 0.1f, 1.1f, 0.62f, 0.75f, 0.35f);
        break;
    case Element::Lightning:
        for (int i = 0, k = n(9); i < k; ++i) {
            vec2 d = dirFromAngle(6.2832f * (float(i) + rnd(0, 0.6f)) / float(k));
            float down = hole(pos + d * radius * 0.97f) < 0 ? std::max(-2.5f, -ground->depth(pos + d * radius * 0.97f)) : 0.15f; // over a hole it strikes down into it
            strike(at(pos + d * 0.3f, 1.1f), at(pos + d * radius * 0.97f, down), elementColor(e), 0.075f, rnd(0, 0.08f));
            scatter(e, at(pos + d * radius * 0.9f, 0.3f), d * 0.3f, 3, 4, 0.3f, 0.35f);
        }
        break;
    case Element::Arcane:
        outward(n(34), -0.2f, 1.2f, 0.36f, 0.5f, 0.9f);
        warp(at(pos, 0.8f), radius * 1.1f, 0.16f, 0.45f);
        break;
    case Element::Earth:
        for (int i = 0, k = n(13); i < k; ++i) {
            vec2 d = dirFromAngle(6.2832f * (float(i) + rnd(0, 0.5f)) / float(k));
            spike(false, pos + d * radius * rnd(0.45f, 0.86f), d, rnd(0.55f, 1.0f), rnd(0.9f, 1.4f));
        }
        chips(c, {0, 0}, n(22), radius * 1.9f, 0.13f, 0.2f);
        dust(pos, n(18), radius * 2.1f, 0.85f);
        break;
    case Element::Fire:
        outward(n(44), 0.2f, 2.2f, 0.52f, 0.48f);
        for (int i = 0; i < n(26); ++i) ember(c, dirFromAngle(rnd(0, 6.28f)), radius * 2.4f);
        break;
    case Element::Steam: outward(n(30), 0.3f, 1.5f, 0.62f, 0.7f, 0.5f); break;
    case Element::Ice:
        for (int i = 0, k = n(15); i < k; ++i) {
            vec2 d = dirFromAngle(6.2832f * (float(i) + rnd(0, 0.5f)) / float(k));
            spike(true, pos + d * radius * rnd(0.45f, 0.88f), d, rnd(0.8f, 1.5f), rnd(0.8f, 1.3f));
        }
        scatter(e, c, {0, 0}, n(18), radius * 1.6f, 0.3f, 0.6f);
        break;
    default: break;
    }
}

void Fx::ember(glm::vec3 pos, vec2 dir, float speed) {
    Particle p;
    p.pos = pos;
    p.vel = at(dir * rnd(0.3f, 1.f) + dirFromAngle(rnd(0, 6.28f)) * 0.2f, rnd(0.1f, 0.6f)) * speed;
    p.color = {5, 1.6f, 0.28f};
    p.life = rnd(0.35f, 0.9f);
    p.size = 0.05f;
    p.endSize = 0.01f;
    p.stretch = 3;
    p.gravity = 3;
    p.drag = 2;
    p.shape = ShapeSpark;
    p.additive = 1;
    add(p);
}

// The sound an element makes when it strikes something
void Fx::hitSound(Element e, vec2 pos, float volume) {
    switch (e) {
    case Element::Water: sound("waterHit", Sound::WaterHit, pos, volume); break;
    case Element::Steam: sound("steamHit", Sound::SteamHit, pos, volume); break;
    case Element::Cold: sound("coldHit", Sound::ColdHit, pos, volume); break;
    case Element::Ice: sound("iceShatter", Sound::IceShatter, pos, volume); break;
    case Element::Fire: sound("fireHit", Sound::FireHit, pos, volume); break;
    case Element::Arcane: sound("arcaneHit", Sound::ArcaneHit, pos, volume); break;
    case Element::Lightning: sound("lightningHit", Sound::LightningHit, pos, volume); break;
    case Element::Shield: sound("shieldHit", Sound::ShieldHit, pos, volume); break;
    case Element::Earth: sound("debris", Sound::Debris, pos, volume); break;
    default: break;
    }
}

// ---------------------------------------------------------------- sprays: water, cold, steam (fire has its own)

// Overlapping sheets that fill the true cone up to the first wall, plus upright ones for height.
void Fx::coneSheets(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, float range, float grow, float pattern, glm::vec4 color, int layers) const {
    float half = m_gd->spray.cone / 2;
    constexpr int kSeg = 7;
    float ends[3];
    for (int i = 0; i < 3; ++i) ends[i] = reach(from, dirFromAngle(facing + half * 0.8f * float(i - 1)), range) * grow;
    for (int layer = 0; layer < layers; ++layer) {
        float y0 = 1.15f - 0.22f * float(layer), y1 = 1.0f - 0.36f * float(layer), u = float((actor * 3 + layer + int(pattern) * 5) * 2), shrink = 1 - 0.14f * float(layer);
        auto point = [&](float t, float side) {
            float end = side < 0 ? glm::mix(ends[1], ends[0], -side) : glm::mix(ends[1], ends[2], side), d = glm::mix(0.75f, std::max(end, 0.8f), t);
            glm::vec3 p = at(from + dirFromAngle(facing + side * half * 1.1f * shrink * glm::mix(0.55f, 1.f, t) + std::sin(t * 7 - time * 11 + float(layer) * 2) * 0.04f * t) * d, glm::mix(y0, y1, t));
            return glm::mix(p, staff + (p - staff) * 0.35f, (1 - t) * (1 - t) * (1 - t) * 0.55f);
        };
        for (int i = 0; i < kSeg; ++i) {
            float a = float(i) / kSeg, b = float(i + 1) / kSeg;
            for (float side : {-1.f, 0.f}) fxQuad(f, point(a, side), point(b, side), point(b, side + 1), point(a, side + 1), pattern, {u + a * 0.999f, side}, {u + b * 0.999f, side + 1}, color);
        }
    }
    vec2 d = dirFromAngle(facing);
    float open = std::max(ends[1], 0.85f), u = float((actor * 5 + 60 + int(pattern)) * 2);
    for (int i = 0; i < kSeg; ++i) {
        float a = float(i) / kSeg, b = float(i + 1) / kSeg;
        auto y = [&](float t, float v) { return 0.95f - 0.25f * t + v * glm::mix(0.16f, 0.85f, t); };
        vec2 p = from + d * glm::mix(0.8f, open, a), q = from + d * glm::mix(0.8f, open, b);
        fxQuad(f, at(p, y(a, -1)), at(q, y(b, -1)), at(q, y(b, 1)), at(p, y(a, 1)), pattern, {u + a * 0.999f, -1}, {u + b * 0.999f, 1}, color * glm::vec4(1, 1, 1, 0.7f));
    }
}

void Fx::elementSpray(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float castTime, float dt) {
    if (!m_gd) return;
    m_tag = 0;
    float range = m_gd->sprayRange(s), half = m_gd->spray.cone / 2, grow = smooth(0, 0.16f, castTime);
    vec2 dir = dirFromAngle(facing);
    float open = reach(from, dir, range) * grow;
    ElementSet kinds;
    for (int i = 0; i < s.n; ++i)
        if (!kinds.has(s.e[size_t(i)])) kinds.add(s.e[size_t(i)]);
    for (int k = 0; k < kinds.n; ++k) {
        Element e = kinds.e[size_t(k)];
        float strength = 0.65f + 0.18f * float(s.count(e)), share = kinds.n > 1 ? 0.7f : 1.f;
        float rate = 0;
        if (e == Element::Water) coneSheets(f, actor, from, facing, staff, range, grow, 14, glm::vec4(glm::vec3(strength), 0.95f), 2), rate = tune("water.drops");
        else if (e == Element::Cold) coneSheets(f, actor, from, facing, staff, range, grow, 18, glm::vec4(glm::vec3(0.55f, 0.85f, 1.15f) * strength, 0.9f), 3), rate = tune("cold.flakes");
        else if (e == Element::Steam) coneSheets(f, actor, from, facing, staff, range, grow, 24, glm::vec4(glm::vec3(0.66f, 0.58f, 0.50f) * std::min(strength, 1.f), 0.95f), 3), rate = tune("steam.clouds");
        else rate = 30;
        for (int i = count(rate * strength * share, dt); i > 0; --i) {
            vec2 d = dirFromAngle(facing + rnd(-half, half) * 0.95f);
            float r = reach(from, d, range), life = rnd(0.34f, 0.5f);
            emit(e, glm::mix(at(from + d * 0.85f, 1.05f), staff, 0.3f), at(d * (r - 0.8f) / life * rnd(0.75f, 1.05f), rnd(0.2f, e == Element::Water ? 3.4f : 1.1f)), e == Element::Water ? 0.27f : e == Element::Steam ? 0.42f : 0.36f, life);
        }
        if (e == Element::Lightning) { // small arcs dance through the spray
            uint32_t step = uint32_t(time * 22);
            for (uint32_t i = 0; i < 2; ++i) {
                float a = facing + half * (float((step * 7 + i * 13 + actor) % 17) / 8.f - 1), r = reach(from, dirFromAngle(a), range) * grow;
                arc(f, staff, at(from + dirFromAngle(a) * std::max(r, 0.9f), 0.7f), elementColor(e), 0.05f, step * 31 + i + actor * 101u, 0.9f, true);
            }
        }
        float& timer = m_sprayTimer[actor * 16 + int(e)];
        if ((timer -= dt) <= 0 && castTime > 0.12f) {
            timer = 0.15f;
            float a = facing + rnd(-half, half) * 0.7f, r = reach(from, dirFromAngle(a), range), t = rnd(0.35f, 0.92f);
            if (e != Element::Lightning) groundMark(e, from + dirFromAngle(a) * r * t, glm::mix(0.6f, 1.25f, t));
            if (e == Element::Water) scatter(e, at(from + dir * open, 0.6f), -dir * 0.3f, 3, 3.5f, 0.22f, 0.4f);
        }
        float at01 = (float(k) + 0.7f) / (float(kinds.n) + 0.4f);
        light(f, at(from + dir * std::max(0.9f, open * at01), 1.4f), lightColor(e), tune("light.spray.power") * strength * grow, tune("light.spray.radius"), 1, k == 0 && e != Element::Steam);
    }
    if (s.has(Element::Water)) soundLoop("waterLoop", Sound::WaterLoop, actor * 8, from, grow);
    if (s.has(Element::Cold)) soundLoop("coldLoop", Sound::ColdLoop, actor * 8 + 4, from, grow);
    if (s.has(Element::Steam)) soundLoop("steamLoop", Sound::SteamLoop, actor * 8 + 5, from, grow);
}

// ---------------------------------------------------------------- beams

void Fx::beamPath(SceneFrame& f, u8 actor, const std::vector<BeamLeg>& path, glm::vec3 staff, const ElementSet& s, float castTime, float dt) {
    float range = m_gd ? m_gd->beam.range : 17, start = 0;
    for (int i = 0; i < int(path.size()); ++i) {
        const BeamLeg& leg = path[size_t(i)];
        vec2 d = leg.to - leg.from;
        float len = glm::length(d);
        if (len < 0.001f) break;
        d /= len;
        bool touching = !leg.bounces && start + len < range - 0.1f, inAir = !leg.bounces && !touching;
        beam(f, actor, i ? leg.from : leg.from + d * std::min(0.7f, len * 0.5f), leg.to + d * (leg.target != kNoActor ? 0.35f : touching ? 0.15f : 0.f), staff, s, castTime, dt, touching, inAir, i, start); // runs a little into what it hits
        start += len;
        if (leg.bounces && i + 1 < int(path.size())) {
            const vec2 next = path[size_t(i) + 1].to - leg.to;
            const float far = glm::length(next); // 0 right in front of a barrier: no direction can be made of that
            beamBounce(f, actor, i, leg.to, d, far > 0.001f ? next / far : -d, s, castTime, dt);
        }
    }
}

// Where a beam comes off a barrier: a blinding star, golden splinters along both directions, and a ringing glass sound.
void Fx::beamBounce(SceneFrame& f, u8 actor, int leg, vec2 pos, vec2 in, vec2 out, const ElementSet& s, float castTime, float dt) {
    bool arcane = s.has(Element::Arcane);
    glm::vec3 color = elementColor(arcane ? Element::Arcane : Element::Life), gold{1.9f, 1.25f, 0.35f}, p = at(pos, 1.05f);
    float grow = smooth(0, 0.12f, castTime), flick = 1 + 0.18f * std::sin(time * 53 + float(leg) * 2), size = tune("beam.bounceSize") * grow;
    vec2 normal = glm::length(out - in) > 0.01f ? glm::normalize(out - in) : -in, along(-normal.y, normal.x);
    auto [t, fresh] = m_bounces.try_emplace(actor * 8 + leg, Touch{pos, time});
    if (fresh || time - t->second.at > 0.2f) {
        sound("beamBounce", Sound::BeamBounce, pos, 1, 1 + 0.12f * float(leg));
        flash(p, glm::mix(color, gold, 0.5f), 16, 6, 0.18f);
        scatter(Element::Shield, p, normal, 8, 5, 0.26f, 0.45f);
    }
    t->second = {pos, time};
    p += at(normal * 0.08f, 0);
    f.particles.push_back({p, size * flick, glm::vec4(gold * 1.5f, 1), time * 2.5f, ShapeFlash});
    f.particles.push_back({p, size * 0.75f, glm::vec4(color * 2.2f, 1)});
    f.particles.push_back({p, size * 0.34f, glm::vec4(3, 2.8f, 2.6f, 1)});
    for (int i = 0; i < 2; ++i) { // rings run outwards across the surface of the barrier
        float k = std::fmod(time * 1.9f + float(i) * 0.5f, 1.f), r = 0.2f + 1.0f * k;
        glm::vec3 prev = p + at(along * r, 0);
        for (int j = 1; j <= 18; ++j) {
            float a = 2 * kPi * float(j) / 18;
            glm::vec3 q = p + at(along * r * std::cos(a), r * std::sin(a));
            if (q.y > 0.05f && prev.y > 0.05f) fxRibbon(f, prev, q, 0.07f, 0, glm::vec4(gold, 0.9f * (1 - k) * grow), 0, 0.2f);
            prev = q;
        }
    }
    for (int i = count(tune("beam.sparks") * 0.7f, dt); i > 0; --i) scatter(rnd() < 0.5f ? Element::Shield : s.e[size_t(rnd(0, float(s.n) - 0.01f))], p, glm::normalize(out + normal * 0.4f), 1, 6, 0.22f, 0.35f);
    if (leg == 0) f.warps.push_back({p, 0.8f, 0.09f});
    light(f, p + at(normal * 0.4f, 0.2f), glm::mix(color, gold, 0.45f), tune("light.beam.power") * 2.2f * grow * flick, tune("light.beam.radius") * 1.2f, 1.2f, false);
    soundLoop("bounceLoop", Sound::BounceLoop, 9300 + actor * 8 + leg, pos, grow, 1 + 0.12f * float(leg));
}

// What else is in a beam travels along it as large pieces with the shape of their element: a mixed beam is known by them, not by a tint
void Fx::stream(SceneFrame& f, Element e, glm::vec3 a, glm::vec3 b, float phase, float alpha) {
    const float len = glm::length(b - a), gap = e == Element::Steam ? 0.85f : 1.35f;
    const glm::vec3 dir = (b - a) / std::max(len, 0.01f), side = glm::normalize(glm::cross(dir, glm::vec3(0, 1, 0)));
    const int n = int(len / gap) + 1;
    for (int i = 0; i < n; ++i) {
        const float d = std::fmod(float(i) * gap + time * 7.5f + phase, float(n) * gap), t = d / len;
        if (t >= 1 || t < 0.04f) continue;
        const float in = std::min(1.f, std::min(t * 8, (1 - t) * 6)) * alpha, turn = time * 5 + float(i) * 2.2f + phase;
        const glm::vec3 p = a + dir * d + (side * std::cos(turn) + glm::vec3(0, 1, 0) * std::sin(turn)) * 0.24f;
        ParticleInstance q{p, 0.30f, glm::vec4(1, 1, 1, in), 0, uint32_t(e)};
        q.additive = 0;
        switch (e) {
        case Element::Fire: q.size = 0.36f, q.color = glm::vec4(3.0f, 0.95f, 0.08f, in); break;
        case Element::Water: q.size = 0.33f, q.color = glm::vec4(0.06f, 0.42f, 1.9f, in), q.rotation = 0.3f * std::sin(turn); break;
        case Element::Cold: q.size = 0.34f, q.color = glm::vec4(1.5f, 1.9f, 2.2f, in), q.rotation = turn; break;
        case Element::Lightning: q.size = 0.34f, q.color = glm::vec4(2.2f, 1.7f, 3.6f, in), q.rotation = float(i % 2) * 0.7f - 0.35f; break;
        case Element::Life: q.size = 0.30f, q.color = glm::vec4(0.5f, 1.9f, 0.5f, in); break;
        case Element::Steam:
            q.shape = ShapeCloud, q.size = 0.34f + 0.30f * t, q.color = glm::vec4(0.86f, 0.76f, 0.67f, 0.9f * in), q.seed = float(i % 7) * 0.13f, q.erode = 0.1f, q.rotation = turn * 0.3f;
            break;
        default: continue;
        }
        f.particles.push_back(q);
    }
}

void Fx::beam(SceneFrame& f, u8 actor, vec2 from, vec2 to, glm::vec3 staff, const ElementSet& s, float castTime, float dt, bool touching, bool inAir, int leg, float start) {
    m_tag = 0;
    float len = glm::length(to - from), grow = smooth(0, 0.12f, castTime);
    if (len < 0.05f) return;
    glm::vec3 a = leg ? at(from, 1.05f) : glm::mix(at(from, 1.15f), staff, 0.6f), b = at(to, 1.05f), dir = glm::normalize(b - a), side = glm::normalize(glm::cross(dir, glm::vec3(0, 1, 0))), up = glm::cross(side, dir);
    bool arcane = s.has(Element::Arcane);
    Element core = arcane ? Element::Arcane : Element::Life;
    float strength = 0.75f + 0.14f * float(s.count(core)), width = tune("beam.width") * strength * grow;
    glm::vec3 color = elementColor(core);
    // At the end of its range it frays and fades instead of being cut off. On a surface only the very end does, under the flare
    const float fade = std::min(inAir ? tune("beam.fade") : touching ? 0.3f : 0.f, len * 0.8f);
    const glm::vec3 full = b - dir * fade;
    auto left = [&](float t) { return fade > 0 ? glm::clamp((1 - t) * len / fade, 0.f, 1.f) : 1.f; }; // 1 up to where the fading starts, 0 at the end
    if (arcane) {
        fxRibbon(f, a, full, width, 16, glm::vec4(color * 1.9f, 1), start, start + len - fade);
        if (fade > 0) fxTail(f, full, b, width, 23, glm::vec4(color * 1.9f, 1), start + len - fade, start + len);
        // Rings of runes travel along the beam
        for (int i = 0, n = int(len / 3) + 1; i < n; ++i) {
            float t = std::fmod(float(i) * 3 + time * 9, std::max(len, 0.1f));
            f.particles.push_back({a + dir * t, 0.24f + 0.05f * std::sin(time * 20 + float(i)), glm::vec4(1.8f, 0.10f, 0.95f, 0.9f * left(t / len)), time * 3 + float(i) * 1.3f, ShapeRune, 0.7f});
        }
    }
    // Everything else winds around the core. Life alone is only strands: soft where Arcane is hard.
    for (int k = 0; k < s.n; ++k) {
        Element e = s.e[size_t(k)];
        if (e == Element::Arcane) continue;
        if (k == 0 || e != s.e[size_t(k - 1)]) stream(f, e, a, inAir ? full : b, float(k) * 0.6f, grow);
        if (e == Element::Lightning) {
            uint32_t step = uint32_t(time * 24);
            glm::vec3 tip = inAir ? b - dir * fade * (0.15f + 0.6f * float(step * 7 % 11) / 10.f) + side * (0.3f * std::sin(float(step) * 2.4f)) : b; // reaches a little less far every time
            arc(f, a, tip, elementColor(e), 0.075f, step * 17 + uint32_t(k) * 7 + actor * 131u, 1.1f, true);
            for (uint32_t j = 0; j < 2; ++j) { // jumps far off the beam and back, the edge of it is never smooth
                const uint32_t jump = step / 2 * 13 + j * 29 + actor * 7u;
                const float from01 = 0.08f + 0.42f * float(jump % 9) / 8, to01 = std::min(0.97f, from01 + 0.35f + 0.15f * float(jump % 4) / 3), out = (j ? -1.f : 1.f) * (0.55f + 0.25f * float(jump % 5) / 4);
                const glm::vec3 peak = glm::mix(a, tip, (from01 + to01) * 0.5f) + side * out + up * 0.25f;
                arc(f, glm::mix(a, tip, from01), peak, elementColor(e), 0.06f, jump * 3, 1.0f, false);
                arc(f, peak, glm::mix(a, tip, to01), elementColor(e), 0.06f, jump * 5, 1.0f, false);
            }
            continue;
        }
        int steps = std::clamp(int(len * 3.2f), 3, 60);
        glm::vec3 col = e == Element::Life ? glm::vec3(0.30f, 1.25f, 0.24f) : lightColor(e) * 1.6f;
        for (int strand = 0; strand < (e == Element::Life ? 2 : 1); ++strand) {
        glm::vec3 prev = a;
        for (int i = 1; i <= steps; ++i) {
            float t = float(i) / float(steps), ph = t * len * 1.9f - time * 11 + float(k) * 2.1f + float(strand) * 3.14f;
            glm::vec3 p = glm::mix(a, b, t) + (side * std::sin(ph) + up * std::cos(ph)) * (0.30f + 0.05f * std::sin(time * 5)) * std::min(1.f, std::min(t * 6, (1 - t) * 5 + 0.25f));
            float rest = inAir ? left(t) : 1;
            fxRibbon(f, prev, p, 0.20f * grow * (0.4f + 0.6f * rest), 0, glm::vec4(col, rest), 0, 0.4f);
            prev = p;
        }
        }
    }
    if (!arcane) {
        fxRibbon(f, a, full, width * 1.1f, 0, glm::vec4(0.45f, 1.3f, 0.40f, 0.75f), 0, len - fade);
        if (fade > 0) fxTail(f, full, b, width * 1.1f, 0, glm::vec4(0.45f, 1.3f, 0.40f, 0.75f), len - fade, len);
    }
    for (int i = count(tune("beam.pieces") * amount, dt); i > 0; --i) {
        Element e = s.e[size_t(rnd(0, float(s.n) - 0.01f))];
        emit(e, glm::mix(a, b, rnd()) + side * rnd(-0.2f, 0.2f), at(dirFromAngle(rnd(0, 6.28f)) * 1.3f, rnd(0, 1.4f)), 0.24f, 0.45f);
    }
    // Muzzle and end
    if (leg == 0) f.particles.push_back({a, 0.5f * strength * grow, glm::vec4(color * 1.6f, 0.9f)});
    if (inAir) { // a faint glow marks how far it reaches, sparks drift on
        f.particles.push_back({b - dir * 0.15f, 0.46f * strength * grow, glm::vec4(color * 1.6f + 0.1f, 0.55f + 0.12f * std::sin(time * 23))});
        for (int i = count(tune("beam.sparks") * 0.45f * amount, dt); i > 0; --i)
            emit(s.e[size_t(rnd(0, float(s.n) - 0.01f))], full + dir * fade * rnd(0.3f, 0.95f) + side * rnd(-0.12f, 0.12f) + up * rnd(-0.12f, 0.12f), dir * rnd(1.5f, 4.f) + side * rnd(-0.5f, 0.5f), 0.15f, rnd(0.2f, 0.4f));
    }
    if (touching) {
        f.particles.push_back({b - dir * 0.1f, 1.25f * strength * grow, glm::vec4(color * 1.2f, 0.55f)}); // soft, and wide enough to cover the edge
        f.particles.push_back({b - dir * 0.15f, (0.62f + 0.10f * std::sin(time * 61)) * strength * grow, glm::vec4(color * 1.7f + 0.15f, 0.7f), time * 5, ShapeFlash});
        f.particles.push_back({b, (0.75f + 0.12f * std::sin(time * 47)) * strength, glm::vec4(color * 1.8f, 0.9f)});
        for (int i = count(tune("beam.sparks"), dt); i > 0; --i) scatter(s.e[size_t(rnd(0, float(s.n) - 0.01f))], b, -vec2(dir.x, dir.z) * 0.6f, 1, 5, 0.26f, 0.35f);
        float& timer = m_sprayTimer[actor * 16 + 12];
        if ((timer -= dt) <= 0) {
            timer = 0.22f;
            for (int i = 0; i < s.n; ++i)
                if (s.e[size_t(i)] != Element::Life && s.e[size_t(i)] != Element::Arcane) groundMark(s.e[size_t(i)], to, 0.8f);
            if (arcane) mark(8, to, 0.45f, 3, 0.8f);
        }
        if (arcane) f.warps.push_back({b, 0.95f, 0.10f});
        light(f, b, color, tune("light.beam.power") * 1.3f * strength, tune("light.beam.radius") * 1.1f, 1.2f);
    }
    if (arcane && leg == 0) f.warps.push_back({a, 0.7f, 0.07f});
    for (int i = 0, n = std::max(2, int(len / 3.5f)); i < n; ++i) light(f, glm::mix(a, b, (float(i) + 0.5f) / float(n)), color, tune("light.beam.power") * strength, tune("light.beam.radius"), 0.9f, i == 0 && leg == 0);
    if (leg) return; // one hum for the whole beam
    if (arcane) soundLoop("arcaneLoop", Sound::BeamLoop, actor * 8 + 2, from, grow, 0.92f + 0.05f * float(s.count(core)));
    else soundLoop("lifeLoop", Sound::LifeLoop, actor * 8 + 2, from, grow);
    if (s.has(Element::Lightning)) soundLoop("arcLoop", Sound::ArcLoop, actor * 8 + 6, from, grow);
}

// ---------------------------------------------------------------- ice shards

void Fx::crystal(SceneFrame& f, glm::vec3 pos, glm::vec3 dir, float length, float width, glm::vec3 glow, float turn) const {
    glm::vec3 y = glm::normalize(dir), x = glm::normalize(glm::cross(std::abs(y.y) > 0.95f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0), y)), z = glm::cross(x, y);
    glm::mat4 m(glm::vec4(x, 0), glm::vec4(y, 0), glm::vec4(z, 0), glm::vec4(pos, 1));
    MeshInstance i;
    i.prim = prims.crystal;
    i.model = glm::scale(glm::rotate(m, turn, glm::vec3(0, 1, 0)), glm::vec3(width, length, width));
    i.tint = glm::vec4(0.40f, 0.74f, 0.92f, 1);
    i.glow = glow;
    f.meshes.push_back(i);
}

void Fx::iceCharge(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float k, float dt) {
    m_tag = 0;
    const auto& S = m_gd->shards;
    int n = S.count + S.countPerExtraIce * std::max(0, s.count(Element::Ice) - 1);
    float spread = glm::mix(S.spreadMax, S.spreadMin, k); // the fan closes as the real spread does
    glm::vec3 c = glm::mix(at(from + dirFromAngle(facing) * 0.75f, 1.5f), staff + glm::vec3(0, 0.3f, 0), 0.4f);
    for (int i = 0; i < n; ++i) {
        float t = n > 1 ? float(i) / float(n - 1) - 0.5f : 0, grown = smooth(float(i) / float(n) * 0.4f, float(i) / float(n) * 0.4f + 0.35f, k + 0.12f);
        vec2 d = dirFromAngle(facing + t * spread);
        glm::vec3 p = c + at(d * 0.45f + vec2(-dirFromAngle(facing).y, dirFromAngle(facing).x) * t * (2.0f - 0.5f * k), 0.12f * std::sin(time * 6 + float(i) * 1.7f) + 0.3f * (0.25f - t * t));
        crystal(f, p, at(d, 0.04f), (0.60f + 0.45f * k) * grown, 0.55f * grown, glm::vec3(0.10f, 0.34f, 0.46f) * (0.6f + k), time * 2 + float(i));
    }
    for (int i = count(26 * (0.4f + k) * amount, dt); i > 0; --i) { // cold is drawn in
        vec2 d = dirFromAngle(rnd(0, 6.28f));
        emit(Element::Cold, c + at(d * 1.0f, rnd(-0.4f, 0.5f)), at(-d * 2.4f, 0), 0.2f, 0.4f);
    }
    ElementSet rest;
    for (int i = 0; i < s.n; ++i)
        if (s.e[size_t(i)] != Element::Ice) rest.add(s.e[size_t(i)]);
    if (!rest.empty()) trail(c, rest, dt * (0.4f + k), true);
    float& last = m_charge[actor];
    if (k >= 1 && last < 1) {
        sound("iceReady", Sound::ColdHit, from, 1, 1.4f);
        flash(c, lightColor(Element::Ice), 9, 5, 0.2f);
        scatter(Element::Ice, c, {0, 0}, 5, 2.5f, 0.16f, 0.4f);
    }
    last = k;
    light(f, c, lightColor(Element::Ice), tune("light.projectile.power") * (0.2f + 0.5f * k), tune("light.projectile.radius"), 1, false);
    soundLoop("iceCharge", Sound::IceCharge, actor * 8 + 3, from, 0.4f + 0.6f * k, 0.8f + 0.5f * k);
}

void Fx::iceRelease(vec2 from, float facing, const ElementSet& s, float charge) {
    vec2 d = dirFromAngle(facing);
    glm::vec3 p = at(from + d * 0.9f, 1.2f);
    sound("iceCast", Sound::IceCast, from, 0.7f + 0.3f * charge, 1.1f - 0.15f * charge);
    flash(p, lightColor(Element::Ice), 9 + 8 * charge, 6, 0.16f);
    scatter(Element::Cold, p, d, int(8 + 8 * charge), 5, 0.4f, 0.45f);
    scatter(Element::Ice, p, d, 4, 5, 0.14f, 0.4f);
    for (int i = 0; i < s.n; ++i)
        if (s.e[size_t(i)] != Element::Ice) scatter(s.e[size_t(i)], p, d, 6, 5, 0.26f, 0.4f);
}

void Fx::iceFly(SceneFrame& f, const ProjectileState& p, float dt) {
    m_tag = p.castSeq;
    glm::vec3 pos = at(p.pos, 1.0f);
    float speed = std::max(0.01f, glm::length(p.vel));
    vec2 d = p.vel / speed;
    crystal(f, pos - at(d, 0) * 0.45f, at(d, 0), 0.95f, 0.85f, {0.10f, 0.42f, 0.58f}, time * 9 + float(p.index));
    fxRibbon(f, pos - at(d * std::min(1.6f, speed * 0.07f), 0), pos, 0.10f, 0, glm::vec4(0.35f, 0.95f, 1.2f, 0.6f), 0, 0.2f);
    for (int i = count(13 * amount, dt); i > 0; --i) emit(Element::Cold, pos - at(d, 0) * rnd(0, 0.5f), at(d * speed * 0.1f, 0.2f), 0.14f, 0.35f);
    ElementSet rest;
    for (int i = 0; i < p.spell.n; ++i)
        if (p.spell.e[size_t(i)] != Element::Ice) rest.add(p.spell.e[size_t(i)]);
    if (!rest.empty()) trail(pos, rest, dt * 0.45f, false);
    if (p.index % 2 == 0) light(f, pos, lightColor(Element::Ice), tune("light.projectile.power") * 0.7f, tune("light.projectile.radius") * 0.8f, 0.7f, false);
}

void Fx::iceImpact(vec2 pos, vec2 dir, const ElementSet& s) {
    glm::vec3 p = at(pos, 0.95f);
    scatter(Element::Ice, p, -dir * 0.7f, 5, 5.5f, 0.24f, 0.55f);
    scatter(Element::Ice, p, dir, 3, 6, 0.18f, 0.5f);
    scatter(Element::Cold, p, dir * 0.4f, 3, 2.4f, 0.4f, 0.5f);
    for (int i = 0; i < s.n; ++i)
        if (s.e[size_t(i)] != Element::Ice) scatter(s.e[size_t(i)], p, -dir * 0.3f, 3, 4, 0.24f, 0.4f);
    flash(p, lightColor(Element::Ice), 6, 4, 0.12f);
    mark(15, pos, 0.55f, 3, 0);
    sound("iceShatter", Sound::IceShatter, pos, 0.6f);
}

// ---------------------------------------------------------------- lightning, area, self

void Fx::lightningBolt(vec2 from, vec2 to, const ElementSet& s, float shine) {
    glm::vec3 a = at(from, 1.35f), b = at(to, 1.0f);
    int power = s.count(Element::Lightning);
    strike(a, b, elementColor(Element::Lightning), 0.15f + 0.03f * float(power), 0);
    strike(a, b, elementColor(Element::Lightning) * 0.8f, 0.08f, 0.03f);
    for (int i = 0; i < s.n; ++i)
        if (Element e = s.e[size_t(i)]; e != Element::Lightning) { // the others ride along
            strike(a, b, lightColor(e), 0.06f, 0.02f * float(i));
            const int pieces = std::clamp(int(glm::length(b - a) / 0.55f), 4, 24); // all along it, and they stay when the flash is gone
            for (int k = 0; k < pieces; ++k) emit(e, glm::mix(a, b, (float(k) + rnd(0.2f, 0.8f)) / float(pieces)), at(dirFromAngle(rnd(0, 6.28f)) * 0.9f, rnd(0, 1.0f)), 0.44f, 0.6f);
            scatter(e, b, {0, 0}, 9, 4, 0.36f, 0.5f);
            sigil(e, to, 1.0f, 0.5f);
        }
    scatter(Element::Lightning, b, {0, 0}, 12 + 4 * power, 7, 0.34f, 0.5f);
    groundMark(Element::Lightning, to, 0.9f);
    flash(b + glm::vec3(0, 0.4f, 0), elementColor(Element::Lightning), (4 + 1.5f * float(power)) * shine, 7, 0.2f);
    flash((a + b) * 0.5f + glm::vec3(0, 0.5f, 0), elementColor(Element::Lightning), 3.5f * shine, 6, 0.14f);
    sound("lightningCast", Sound::LightningCast, (from + to) * 0.5f, 0.75f + 0.1f * float(power), 1.1f - 0.05f * float(power));
    addTrauma(to, 0.05f + 0.03f * float(power));
}

void Fx::areaBurst(vec2 pos, const ElementSet& s, float radius) {
    ElementSet kinds;
    glm::vec3 mix{0};
    for (int i = 0; i < s.n; ++i) {
        mix += lightColor(s.e[size_t(i)]) / float(s.n);
        if (!kinds.has(s.e[size_t(i)])) kinds.add(s.e[size_t(i)]);
    }
    for (int k = 0; k < kinds.n; ++k) {
        Element e = kinds.e[size_t(k)];
        burst(e, pos, radius, (0.7f + 0.2f * float(s.count(e))) * (kinds.n > 1 ? 0.75f : 1.f));
        areaSound(e, pos);
    }
    ring(pos, radius, mix * 1.5f, 0.42f); // stops exactly where the damage stops
    flash(at(pos, 1.6f), mix, 20, radius * 1.9f, 0.3f);
    dust(pos, 4, radius * 1.6f, 0.5f, 0.6f);
    sound("area", Sound::Area, pos, 0.8f);
    addTrauma(pos, 0.14f);
}
void Fx::areaSound(Element e, vec2 pos) {
    switch (e) {
    case Element::Water: sound("waterCast", Sound::WaterCast, pos, 1.2f, 0.85f); break;
    case Element::Life: sound("lifeCast", Sound::LifeCast, pos); break;
    case Element::Cold: sound("coldHit", Sound::ColdHit, pos, 1.2f, 0.8f); break;
    case Element::Lightning: sound("lightningCast", Sound::LightningCast, pos); break;
    case Element::Arcane: sound("arcaneCast", Sound::ArcaneCast, pos, 1.1f, 0.9f); break;
    case Element::Earth: sound("earthImpact", Sound::EarthImpact, pos, 0.7f, 0.95f); break;
    case Element::Fire: sound("fireCast", Sound::FireCast, pos, 1.2f, 0.9f); break;
    case Element::Steam: sound("steamHit", Sound::SteamHit, pos, 1.4f, 0.8f); break;
    case Element::Ice: sound("iceShatter", Sound::IceShatter, pos, 1.2f, 0.8f); break;
    default: break;
    }
}

// Shield on oneself: a barrier all around, or a ward that spirals up around the body
void Fx::self(vec2 pos, const ElementSet& s) {
    if (s.count(Element::Shield) == s.n) {
        const float radius = m_gd ? m_gd->barriers.circleRadius : 2.6f;
        ring(pos, radius, glm::vec3(1.5f, 0.95f, 0.22f), 0.35f);
        for (int i = 0; i < 16; ++i) {
            vec2 d = dirFromAngle(float(i) * 0.3927f);
            emit(Element::Shield, at(pos + d * radius * 0.8f, 0.3f), at(d * 1.2f, rnd(2, 4)), 0.3f, 0.6f);
        }
        flash(at(pos, 1.6f), elementColor(Element::Shield), 14, radius * 2, 0.3f);
        sound("shieldUp", Sound::ShieldUp, pos);
        return;
    }
    glm::vec3 mix{0};
    ElementSet heard;
    for (int k = 0; k < s.n; ++k) {
        Element e = s.e[size_t(k)];
        mix += lightColor(e) / float(s.n);
        for (int i = 0; i < 14; ++i) {
            float a = float(i) * 0.75f + float(k) * 2.1f;
            vec2 d = dirFromAngle(a);
            emit(e, at(pos + d * 0.75f, 0.1f + 0.13f * float(i)), at(vec2(-d.y, d.x) * 2.6f, e == Element::Water ? 4.f : rnd(1.2f, 2.4f)), 0.28f, rnd(0.45f, 0.75f));
        }
        if (e == Element::Lightning)
            for (int i = 0; i < 3; ++i) strike(at(pos + dirFromAngle(rnd(0, 6.28f)) * 0.6f, 2.2f), at(pos + dirFromAngle(rnd(0, 6.28f)) * 0.6f, 0.2f), elementColor(e), 0.05f, 0.04f * float(i));
        if (!heard.has(e)) {
            heard.add(e);
            if (e == Element::Shield) sound("shieldUp", Sound::ShieldUp, pos);
            else areaSound(e, pos);
        }
    }
    column(pos, 1.0f, 2.4f, {1.3f, 0.8f, 0.18f}, 0.35f);
    if (s.has(Element::Life)) rune(pos, 1.25f, 0.9f, {0.25f, 1.2f, 0.25f});
    flash(at(pos, 1.8f), mix, 13, 6, 0.4f);
}

// ---------------------------------------------------------------- the magicks

// Radius and seconds of a magick that stays for a while. 0 seconds: it does not
std::pair<float, float> Fx::stormSize(Magick m) const {
    if (!m_gd) return {0, 0};
    switch (m) {
    case Magick::MeteorStorm: return {m_gd->meteor.radius + m_gd->meteor.blastRadius, m_gd->meteor.duration + m_gd->meteor.fallTime}; // as far as its rocks can hurt
    case Magick::Thunderbolt: return {m_gd->thunderbolt.radius, m_gd->thunderbolt.delay};
    case Magick::Blizzard: return {m_gd->blizzard.radius, m_gd->blizzard.duration};
    case Magick::Rain: return {m_gd->rain.radius, m_gd->rain.duration};
    case Magick::Vortex: return {m_gd->vortex.radius, m_gd->vortex.duration};
    case Magick::Sanctuary: return {m_gd->sanctuary.radius, m_gd->sanctuary.duration};
    default: return {0, 0};
    }
}
// Cast before we came: only what is left of it
void Fx::running(Magick m, vec2 pos, float left) {
    const auto [radius, life] = stormSize(m);
    if (life <= 0) return;
    if (m == Magick::MeteorStorm) left += m_gd->meteor.fallTime;
    m_storms.push_back({m, pos, radius, life, std::clamp(life - left, 0.f, life), 0});
}

void Fx::magick(Magick m, vec2 from, vec2 to) {
    const glm::vec3 violet{0.95f, 0.04f, 0.62f}, blue = elementColor(Element::Lightning), gold{1.5f, 0.92f, 0.20f};
    auto stays = [&] { if (const auto [radius, life] = stormSize(m); life > 0) m_storms.push_back({m, to, radius, life, 0, m_tag}); }; // drawStorm does the rest
    auto call = [&](glm::vec3 color) { // goes up from the staff
        column(from, 0.6f, 8, color, 0.5f);
        rune(from, 1.3f, 0.7f, color);
    };
    switch (m) {
    case Magick::Teleport: { // folds in on itself here, strikes like lightning there
        for (int i = 0; i < 30; ++i) {
            vec2 d = dirFromAngle(rnd(0, 6.28f));
            emit(Element::Arcane, at(from + d * 1.7f, rnd(0.2f, 2.2f)), at(-d * 6.f, 0), 0.34f, 0.28f);
        }
        warp(at(from, 1), 2.6f, -0.35f, 0.4f);
        column(from, 0.5f, 5, violet, 0.3f);
        rune(from, 1.5f, 0.9f, violet * 1.3f, kTeleportSign);
        for (float t = 0.08f; t < 1; t += 0.09f) emit(Element::Lightning, at(glm::mix(from, to, t), 1.1f), at((to - from) * 0.4f, rnd(0, 1.5f)), 0.36f, 0.45f);
        strike(at(from, 1.1f), at(to, 1.1f), violet * 0.7f, 0.05f, 0);
        for (int i = 0; i < 3; ++i) strike(at(to + dirFromAngle(rnd(0, 6.28f)) * 0.7f, 9), at(to + dirFromAngle(rnd(0, 6.28f)) * 0.3f, 0.1f), blue, 0.11f, 0.035f * float(i));
        column(to, 0.8f, 8, {0.9f, 0.6f, 1.9f}, 0.35f);
        rune(to, 2.0f, 1.5f, violet * 1.3f, kTeleportSign);
        scatter(Element::Arcane, at(to, 0.8f), {0, 0}, 26, 6, 0.36f, 0.55f);
        scatter(Element::Lightning, at(to, 0.8f), {0, 0}, 18, 8, 0.34f, 0.5f);
        warp(at(to, 1), 3.0f, 0.28f, 0.5f);
        mark(8, to, 1.0f, 3.5f, 0.8f);
        flash(at(from, 1.4f), violet, 16, 7, 0.3f);
        flash(at(to, 1.8f), glm::vec3(0.75f, 0.45f, 1.2f), 34, 11, 0.35f);
        sound("teleport", Sound::TeleportOut, from, 0.7f);
        sound("teleport", Sound::TeleportIn, to);
        addTrauma(to, 0.22f);
        break;
    }
    case Magick::Haste:
        for (int i = 0; i < 3; ++i) {
            m_rings.push_back({from, 1.2f + 0.55f * float(i), -0.07f * float(i), 0.38f, {1.9f, 1.15f, 0.25f}, m_tag});
            strike(at(from + dirFromAngle(float(i) * 2.1f) * 0.8f, 0.1f), at(from + dirFromAngle(float(i) * 2.1f + 1.4f) * 0.7f, 2.1f), {1.5f, 0.9f, 0.3f}, 0.05f, 0.05f * float(i));
        }
        for (int i = 0; i < 26; ++i) {
            vec2 d = dirFromAngle(float(i) * 0.5f);
            ember(at(from + d * 0.7f, 0.1f + 0.07f * float(i)), vec2(-d.y, d.x), 7);
        }
        column(from, 0.9f, 3.2f, {1.7f, 0.9f, 0.2f}, 0.35f);
        rune(from, 2.1f, 0.7f, {1.9f, 1.15f, 0.25f}, kSigil + float(int(Element::Lightning))); // golden rays
        scatter(Element::Arcane, at(from, 0.8f), {0, 0}, 8, 4, 0.26f, 0.5f);
        flash(at(from, 1.5f), {1, 0.6f, 0.15f}, 20, 8, 0.35f);
        sound("haste", Sound::HasteUp, from);
        break;
    case Magick::MeteorStorm:
        stays();
        column(from, 0.7f, 9, {1.9f, 0.55f, 0.08f}, 0.6f); // the call goes up
        burst(Element::Fire, from, 1.6f, 0.6f);
        sound("meteorCall", Sound::MeteorCall, to);
        addTrauma(to, 0.12f);
        break;
    case Magick::FrostNova: {
        float r = m_gd ? m_gd->nova.radius : 6;
        mark(15, from, r, tune("cold.frost") * 0.8f, 0);
        for (int ringNo = 0; ringNo < 3; ++ringNo) { // ice bursts from the ground, ring after ring
            int n = 9 + 5 * ringNo;
            for (int i = 0; i < n; ++i) {
                vec2 d = dirFromAngle(6.2832f * (float(i) + rnd(0, 0.5f)) / float(n));
                float at01 = 0.32f + 0.29f * float(ringNo);
                vec2 p = from + d * r * at01;
                if (reach(from, d, r, false) < r * at01) continue; // walls hold it back
                spike(true, p, d, rnd(0.9f, 1.7f) * (0.7f + 0.2f * float(ringNo)), rnd(1.0f, 1.6f), 0.07f * float(ringNo));
            }
        }
        m_rings.push_back({from, r, 0, 0.45f, {0.55f, 1.25f, 1.7f}, m_tag});
        burst(Element::Cold, from, r, 0.9f);
        sigil(Element::Ice, from, r, 1.3f);
        scatter(Element::Arcane, at(from, 1), {0, 0}, 14, 7, 0.32f, 0.5f);
        warp(at(from, 0.8f), r * 1.15f, 0.22f, 0.5f);
        flash(at(from, 1.8f), {0.45f, 0.85f, 1.1f}, 42, 14, 0.45f);
        sound("nova", Sound::NovaBig, from);
        m_audio.duck(0.6f, tune("sound.duckRecover"));
        addTrauma(from, 0.34f);
        break;
    }
    case Magick::Swap:
        for (vec2 p : {from, to}) { // the same at both ends
            for (int i = 0; i < 22; ++i) {
                vec2 d = dirFromAngle(rnd(0, 6.28f));
                emit(Element::Arcane, at(p + d * 1.6f, rnd(0.2f, 2.2f)), at(vec2(-d.y, d.x) * 4.f - d * 3.f, 0), 0.34f, 0.4f);
            }
            column(p, 0.7f, 6, {0.9f, 0.25f, 1.5f}, 0.35f);
            rune(p, 1.9f, 1.3f, {1.5f, 0.35f, 1.1f}, kSwapSign);
            warp(at(p, 1), 2.6f, -0.3f, 0.4f);
            flash(at(p, 1.6f), {0.8f, 0.25f, 1.1f}, 22, 8, 0.3f);
        }
        for (float side : {-1.f, 1.f}) { // two paths that cross
            vec2 d = to - from, off = vec2(-d.y, d.x) * 0.16f * side, mid = (from + to) * 0.5f + off;
            strike(at(from, 1.1f), at(mid, 1.4f), violet * 0.8f, 0.06f, 0);
            strike(at(mid, 1.4f), at(to, 1.1f), violet * 0.8f, 0.06f, 0);
        }
        sound("teleport", Sound::TeleportOut, from, 0.7f, 0.8f);
        sound("teleport", Sound::TeleportIn, to, 0.9f, 1.2f);
        addTrauma(to, 0.16f);
        break;
    case Magick::Thunderbolt:
        stays();
        call(blue);
        sound("thunderCall", Sound::ArcaneCast, to, 1, 1.5f);
        break;
    case Magick::Blizzard:
        stays();
        call({0.45f, 1.0f, 1.5f});
        burst(Element::Cold, from, 1.6f, 0.6f);
        if (m_gd) mark(15, to, m_gd->blizzard.radius, m_gd->blizzard.duration + 2, 0);
        sound("skyCall", Sound::MeteorCall, to, 0.8f, 1.5f);
        break;
    case Magick::Rain:
        stays();
        call({0.15f, 0.5f, 1.6f});
        if (m_gd) mark(13, to, m_gd->rain.radius, m_gd->rain.duration + 2, 0);
        sound("skyCall", Sound::MeteorCall, to, 0.7f, 1.25f);
        break;
    case Magick::Vortex:
        stays();
        strike(at(from, 1.2f), at(to, 0.8f), violet, 0.07f, 0);
        rune(from, 1.3f, 0.7f, violet);
        warp(at(to, 0.8f), 4, -0.35f, 0.5f);
        flash(at(to, 1.4f), violet, 20, 9, 0.35f);
        sound("vortex", Sound::TeleportOut, to, 1, 0.55f);
        break;
    case Magick::Earthquake: {
        const float r = m_gd ? m_gd->earthquake.radius : 8;
        for (int ringNo = 0; ringNo < 3; ++ringNo) { // the ground breaks open, further and further out. No wall holds it back
            const int n = 7 + 5 * ringNo;
            const float where = r * (0.28f + 0.3f * float(ringNo));
            for (int i = 0; i < n; ++i) {
                vec2 d = dirFromAngle(6.2832f * (float(i) + rnd(0, 0.6f)) / float(n));
                spike(false, from + d * where, d, rnd(0.6f, 1.2f), rnd(0.8f, 1.3f), 0.08f * float(ringNo));
                if (i % 2 == 0) dust(from + d * where, 2, 3, 1.1f);
            }
            m_rings.push_back({from, r, -0.09f * float(ringNo), 0.5f, {0.95f, 0.62f, 0.30f}, m_tag});
        }
        mark(9, from, r * 0.75f, 4, 0.15f);
        sigil(Element::Earth, from, r, 1.6f);
        chips(at(from, 0.4f), {0, 0}, 30, 9, 0.24f, 0);
        dust(from, 16, 7, 1.4f);
        flash(at(from, 1.2f), {1, 0.6f, 0.25f}, 16, 10, 0.3f);
        sound("earthquake", Sound::MeteorHit, from, 1, 0.6f);
        sound("debris", Sound::Debris, from, 1, 0.7f);
        m_audio.duck(0.5f, tune("sound.duckRecover"));
        addTrauma(from, 0.55f);
        break;
    }
    case Magick::Sanctuary:
        stays();
        column(from, 1.4f, 7, {0.55f, 1.4f, 0.35f}, 0.6f);
        burst(Element::Life, from, m_gd ? m_gd->sanctuary.radius : 3, 0.8f);
        scatter(Element::Shield, at(from, 1), {0, 0}, 12, 4, 0.32f, 0.7f);
        flash(at(from, 1.8f), {0.6f, 1.2f, 0.4f}, 24, 9, 0.5f);
        sound("sanctuary", Sound::ShieldUp, from, 1, 0.8f);
        break;
    case Magick::Nullify: {
        const float r = m_gd ? m_gd->nullify.radius : 8;
        std::erase_if(m_storms, [&](const Storm& s) { return glm::length(s.pos - from) <= r; });
        std::erase_if(meteors, [&](const FallingMeteor& x) { return glm::length(x.pos - from) <= r; });
        for (int i = 0; i < 40; ++i) { // everything is drawn in
            vec2 d = dirFromAngle(rnd(0, 6.28f));
            emit(Element::Arcane, at(from + d * rnd(0.4f, 1.f) * r, rnd(0.2f, 1.8f)), at(-d * rnd(5, 11), 0), 0.34f, 0.5f);
        }
        m_rings.push_back({from, r, 0, 0.5f, {1.5f, 1.4f, 1.9f}, m_tag});
        m_rings.push_back({from, r, -0.08f, 0.5f, violet, m_tag});
        sigil(Element::Shield, from, r, 1.1f);
        scatter(Element::Shield, at(from, 1), {0, 0}, 14, 8, 0.36f, 0.6f);
        warp(at(from, 0.9f), r * 1.1f, -0.25f, 0.45f);
        flash(at(from, 1.8f), {0.9f, 0.8f, 1.1f}, 34, 13, 0.4f);
        sound("nullify", Sound::Cancel, from, 1, 0.6f);
        sound("nullify", Sound::IceShatter, from, 0.6f, 0.6f);
        m_audio.duck(0.7f, tune("sound.duckRecover"));
        addTrauma(from, 0.2f);
        break;
    }
    default: break;
    }
}

// What a Thunderbolt or a Vortex ends with. When the server says so: both can be ended early
void Fx::magickHit(Magick m, vec2 pos, float radius) {
    std::erase_if(m_storms, [&](const Storm& s) { return s.kind == m && glm::length(s.pos - pos) < 0.1f; });
    if (m == Magick::Thunderbolt) {
        const glm::vec3 blue = elementColor(Element::Lightning);
        for (int i = 0; i < 5; ++i) strike(at(pos + dirFromAngle(rnd(0, 6.28f)) * 1.4f, 15), at(pos + dirFromAngle(rnd(0, 6.28f)) * 0.25f, 0.1f), blue, 0.17f, 0.03f * float(i));
        for (int i = 0; i < 6; ++i) { // runs out along the ground
            vec2 d = dirFromAngle(float(i) * 1.0472f + rnd(0, 0.5f));
            strike(at(pos, 0.3f), at(pos + d * radius, 0.15f), blue, 0.05f, 0.05f);
        }
        burst(Element::Lightning, pos, radius, 1.1f);
        column(pos, 1.1f, 13, {1.0f, 1.1f, 2.0f}, 0.3f);
        ring(pos, radius, blue * 1.4f, 0.28f);
        mark(8, pos, 1.6f, 5, 0.9f);
        warp(at(pos, 1), radius * 1.6f, 0.3f, 0.4f);
        flash(at(pos, 2), {0.7f, 0.8f, 1.3f}, 55, 15, 0.35f);
        sound("thunderbolt", Sound::LightningCast, pos, 1, 0.6f);
        sound("thunderbolt", Sound::MeteorHit, pos, 0.5f, 1.3f);
        addTrauma(pos, 0.4f);
    } else if (m == Magick::Vortex) {
        burst(Element::Arcane, pos, radius, 1.3f);
        column(pos, 0.9f, 6, {1.3f, 0.1f, 0.9f}, 0.35f);
        warp(at(pos, 0.9f), radius * 1.8f, 0.35f, 0.45f);
        flash(at(pos, 1.4f), {0.95f, 0.10f, 0.62f}, 34, 11, 0.35f);
        areaSound(Element::Arcane, pos);
        sound("vortex", Sound::TeleportIn, pos, 1, 0.7f);
        addTrauma(pos, 0.26f);
    }
}

void Fx::drawStorm(SceneFrame& f, const Storm& s, int key, float dt) {
    // The end that can still be waited for does not fade: it comes with a bang
    const bool bang = s.kind == Magick::Thunderbolt || s.kind == Magick::Vortex;
    const float in = smooth(0, 0.3f, s.age), out = bang ? 1.f : 1 - smooth(s.life - 0.6f, s.life, s.age), on = in * out, pulse = 0.85f + 0.15f * std::sin(time * 5);
    auto circle = [&](glm::vec3 color, float turn, float alpha, Element e) { // its true reach and its element, readable on every ground
        fxDecal(f, s.pos, s.radius * (1.25f - 0.25f * in) / 0.95f, time * turn, kSigil + float(int(e)), glm::vec4(color * pulse, alpha * on), 0.07f);
    };
    auto area = [&](glm::vec3 color, float alpha) { fxRing(f, s.pos, 0, s.radius, 6, glm::vec4(color, alpha * on)); };
    auto somewhere = [&] { return s.pos + dirFromAngle(rnd(0, 6.28f)) * s.radius * std::sqrt(rnd()); };
    const float size = s.radius * s.radius / 25; // how much there is to fill
    switch (s.kind) {
    case Magick::MeteorStorm: // the ground it will hit, and a glow in the sky above
        circle({1.7f, 0.42f, 0.06f}, 0.12f, 0.75f, Element::Fire);
        light(f, at(s.pos, 7), {1, 0.36f, 0.08f}, 13 * on * pulse, 12, 0.8f, false);
        soundLoop("meteorRumble", Sound::FireLoop, key, s.pos, on, 0.55f);
        break;
    case Magick::Thunderbolt: {
        const float k = std::min(1.f, s.age / std::max(s.life, 0.05f)); // closes in until it strikes
        const glm::vec3 blue = elementColor(Element::Lightning);
        circle(blue * 1.6f, 0, 0.95f, Element::Lightning);
        area(blue, 0.25f + 0.3f * k);
        fxRing(f, s.pos, s.radius * (1.05f - k), s.radius * (1.13f - k), 3, glm::vec4(blue * 1.7f, 0.9f));
        if (count(10 + 30 * k, dt)) strike(at(somewhere(), rnd(2, 5)), at(somewhere(), 0.1f), blue, 0.035f, 0);
        light(f, at(s.pos, 3), {0.5f, 0.65f, 1.2f}, 6 + 14 * k * k, 9, 0.9f, false);
        soundLoop("thunderLoop", Sound::ArcLoop, key, s.pos, 0.4f + 0.6f * k, 0.8f + 0.5f * k);
        break;
    }
    case Magick::Blizzard:
        circle({0.85f, 1.25f, 1.6f}, -0.25f, 0.75f, Element::Cold);
        area({0.30f, 0.60f, 0.85f}, 0.10f);
        for (int i = count(60 * size * (0.4f + 0.6f * amount), dt); i > 0; --i) { // driven around by the wind
            vec2 p = somewhere(), d = (p - s.pos) / s.radius;
            emit(Element::Cold, at(p, rnd(0.6f, 3.2f)), at(vec2(-d.y, d.x) * 7.f, -2.6f), 0.36f, 0.7f);
        }
        if (count(7 * size, dt)) emit(Element::Ice, at(somewhere(), 3.4f), at(dirFromAngle(rnd(0, 6.28f)), -6), 0.17f, 0.4f);
        light(f, at(s.pos, 4), {0.35f, 0.7f, 1.0f}, 8 * on * pulse, 10, 0.7f, false);
        soundLoop("blizzardLoop", Sound::ColdLoop, key, s.pos, on, 0.7f);
        break;
    case Magick::Rain:
        circle({0.06f, 0.36f, 1.6f}, 0.05f, 0.75f, Element::Water);
        area({0.02f, 0.08f, 0.40f}, 0.30f);
        for (int i = count(85 * size * (0.4f + 0.6f * amount), dt); i > 0; --i) emit(Element::Water, at(somewhere(), 6.5f), {0.8f, -9, 0.4f}, 0.20f, 0.5f);
        if (count(9 * size, dt)) m_rings.push_back({somewhere(), 0.45f, 0, 0.35f, {0.35f, 0.7f, 1.5f}, 0}); // drops on the ground
        soundLoop("rainLoop", Sound::WaterLoop, key, s.pos, on, 1.25f);
        break;
    case Magick::Vortex: {
        const float k = std::min(1.f, s.age / std::max(s.life, 0.05f));
        circle({1.5f, 0.07f, 0.85f}, -2.2f, 0.85f, Element::Arcane);
        fxDecal(f, s.pos, s.radius * 0.5f, time * -4.5f, 10, glm::vec4(1.2f, 0.10f, 1.3f, 0.6f * on), 0.075f);
        area({0.35f, 0.01f, 0.25f}, 0.35f);
        for (int i = count(75 * (0.4f + 0.6f * amount), dt); i > 0; --i) { // spirals in
            vec2 d = dirFromAngle(rnd(0, 6.28f));
            const float r = s.radius * rnd(0.45f, 1.f);
            emit(Element::Arcane, at(s.pos + d * r, rnd(0.1f, 1.5f)), at(vec2(-d.y, d.x) * 5.f - d * r * 2.6f, 0), 0.32f, 0.5f);
        }
        f.warps.push_back({at(s.pos, 0.8f), s.radius * 0.7f, -0.16f * in * (0.4f + 0.6f * flashScale)});
        light(f, at(s.pos, 1.2f), {0.95f, 0.08f, 0.62f}, (8 + 12 * k) * in, 8, 0.9f, false);
        soundLoop("vortexLoop", Sound::BeamLoop, key, s.pos, in, 0.5f + 0.4f * k);
        break;
    }
    case Magick::Sanctuary:
        circle({0.45f, 1.45f, 0.30f}, 0.3f, 0.95f, Element::Life);
        area({0.16f, 0.42f, 0.08f}, 0.35f);
        fxRing(f, s.pos, s.radius * 0.96f, s.radius * 1.02f, 3, glm::vec4(1.6f, 1.2f, 0.3f, 0.7f * on));
        for (int i = count(16 * (0.4f + 0.6f * amount), dt); i > 0; --i) emit(Element::Life, at(somewhere(), 0.1f), at(dirFromAngle(rnd(0, 6.28f)) * 0.4f, rnd(1.2f, 2.4f)), 0.28f, 1.0f);
        light(f, at(s.pos, 2.2f), {0.55f, 1.1f, 0.35f}, 11 * on * pulse, 8, 0.9f, false);
        soundLoop("sanctuaryLoop", Sound::LifeLoop, key, s.pos, on, 0.75f);
        break;
    default: break;
    }
}

static const glm::vec3 kMeteorPath(-6, 16, -4); // where it comes from, seen from the target

void Fx::drawMeteors(SceneFrame& f, float dt) {
    m_tag = 0;
    for (size_t i = 0; i < m_storms.size(); ++i) drawStorm(f, m_storms[i], 9100 + int(i % 100), dt);
    for (const FallingMeteor& m : meteors) {
        float k = std::min(m.left / m.total, 1.f), r = m_gd ? m_gd->meteor.blastRadius : 1.8f;
        if (k > 0) {
            fxRing(f, m.pos, 0, r * (1.02f - k * 0.9f), 6, glm::vec4(1.0f, 0.20f, 0.03f, 0.35f));
            fxRing(f, m.pos, r * 0.92f, r * 1.0f, 3, glm::vec4(1.7f, 0.45f, 0.08f, 0.9f));
        } else if (!fallsIn(m.pos, r)) continue; // only into a hole it goes on falling
        glm::vec3 p = at(m.pos, 0.5f) + kMeteorPath * k, back = glm::normalize(kMeteorPath);
        ElementSet earth;
        earth.add(Element::Earth);
        boulder(f, p, {1, 0.3f, 0.2f}, time * 9, 0.72f, earth, 1.4f);
        for (int i = count(55, dt); i > 0; --i) {
            Chunk c;
            c.kind = Chunk::Flame;
            c.pos = p + back * rnd(0, 1.4f) + glm::vec3(rnd(-1, 1), rnd(-1, 1), rnd(-1, 1)) * 0.4f;
            c.vel = back * rnd(1, 5);
            c.life = rnd(0.25f, 0.5f);
            c.size = rnd(0.26f, 0.5f);
            c.spin = rnd(-6, 6);
            chunk(c);
        }
        if (count(22 * amount, dt)) smoke(p + back * 1.5f, {0.12f, 0.10f, 0.10f}, 1, 0.8f, 1.1f, 0.7f, 0.4f);
        light(f, p + glm::vec3(0, 0.3f, 0), {1, 0.4f, 0.1f}, 15 * (1 - k * 0.6f), 8, 1.1f);
    }
}
void Fx::meteorHit(vec2 pos, float radius) {
    burst(Element::Fire, pos, radius, 1.2f);
    chips(at(pos, 0.4f), {0, 0}, 16, 9, 0.17f, 1);
    dust(pos, 9, 5, 1.1f);
    mark(9, pos, radius * 0.8f, 2.2f, 1);
    for (int i = 0; i < 4; ++i) smoke(at(pos, 0.5f), {0.13f, 0.11f, 0.11f}, 1, 2, 1.4f, 1.1f, 0.5f);
    ring(pos, radius, {1.9f, 0.55f, 0.08f}, 0.3f);
    flash(at(pos, 1.1f), {1, 0.42f, 0.10f}, 20, 9, 0.24f);
    sound("meteorHit", Sound::MeteorHit, pos);
    sound("debris", Sound::Debris, pos, 0.6f);
    addTrauma(pos, 0.2f);
}
// ---------------------------------------------------------------- walls and mines

void Fx::structure(SceneFrame& f, const StructureState& s, float dt) {
    m_tag = 0;
    vec2 along = dirFromAngle(s.box.angle), across(-along.y, along.x);
    float len = s.box.half.x * 2;
    vec2 a = s.box.pos - along * s.box.half.x, b = s.box.pos + along * s.box.half.x;
    float grow = glm::clamp(s.age * 6, 0.f, 1.f);
    grow = 1 - (1 - grow) * (1 - grow);

    StructureLook& l = m_structures[s.id];
    if (l.seen == 0) l.health = s.health;
    l.seen = time;
    for (const auto& [key, touch] : m_bounces) // a beam comes off it: ripple after ripple
        if (time - touch.at < 0.1f && time - l.struck > 0.3f && distanceTo(s.box, touch.pos) < 0.15f) {
            l.struck = time;
            l.where = glm::clamp(glm::dot(touch.pos - s.box.pos, along) + s.box.half.x, 0.f, len);
            l.health = s.health;
        }
    if (s.health < l.health - 0.001f) { // struck: the ripple starts where the last projectile or beam touched
        if (time - l.struck > 0.12f) {
            l.struck = time;
            vec2 d = m_lastImpact - s.box.pos;
            l.where = glm::length(d) < s.box.half.x + 1.5f && time - m_lastImpactAt < 0.4f ? glm::clamp(glm::dot(d, along) + s.box.half.x, 0.f, len) : rnd(0.2f, 0.8f) * len;
            if (s.kind == StructureKind::Barrier) hitSound(Element::Shield, s.box.pos, 0.7f);
        }
        l.health = s.health;
    }
    float since = std::min(time - l.struck, 1.f);
    auto elem = [&](int i) { return s.spell.empty() ? Element::Shield : s.spell.e[size_t(i % s.spell.n)]; };
    light(f, at(s.box.pos, 1.3f), s.kind == StructureKind::Barrier ? elementColor(Element::Shield) : lightColor(s.kind == StructureKind::Mine || s.kind == StructureKind::Field || s.kind == StructureKind::Bomb ? mineElement(s.spell) : elem(0)), tune("light.structure.power") * grow, tune("light.structure.radius"), 0.6f, false);

    switch (s.kind) {
    case StructureKind::Barrier: {
        float h = 2.3f * grow;
        glm::vec4 c(l.where, 1.1f, since, 0.45f + 0.55f * s.health);
        vec2 thick = across * std::max(s.box.half.y, 0.12f);
        for (float side : {-1.f, 1.f}) fxQuad(f, at(a + thick * side, 0.05f), at(b + thick * side, 0.05f), at(b + thick * side, h), at(a + thick * side, h), 17, {0, 0}, {len, h}, c);
        fxQuad(f, at(a - thick, h), at(b - thick, h), at(b + thick, h), at(a + thick, h), 17, {0, 0}, {len, 0.3f}, c); // glass on top too, so that it has a body from every side
        glm::vec4 edge(1.7f, 1.05f, 0.24f, 0.9f);
        for (float side : {-1.f, 1.f}) fxRibbon(f, at(a + thick * side, h), at(b + thick * side, h), 0.035f, 0, edge, 0, 0.2f);
        // A post of gold at either end, with a crystal on it, and a rail on the ground that holds the glass
        for (vec2 end : {a, b}) {
            auto post = [&](uint32_t prim, glm::vec3 p, glm::vec3 size, glm::vec3 tint, glm::vec3 glow, uint32_t flags, float turn) {
                MeshInstance m;
                m.prim = prim;
                m.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), p), s.box.angle + turn, {0, 1, 0}), size);
                m.tint = glm::vec4(tint, 1);
                m.glow = glow;
                m.flags = flags;
                f.meshes.push_back(m);
            };
            const glm::vec3 metal{0.80f, 0.48f, 0.10f};
            post(prims.rock, at(end, 0.07f), glm::vec3(0.24f, 0.15f, 0.24f) * grow, metal * 0.7f, metal * 0.06f, MeshMetal, 0.4f);
            post(prims.crystal, at(end, 0.05f), {0.62f, h * 0.96f, 0.62f}, metal, metal * 0.25f, MeshMetal, 0);
            post(prims.crystal, at(end, h * 0.92f), glm::vec3(1.0f, 0.42f, 1.0f) * grow, {1.0f, 0.78f, 0.25f}, {0.95f, 0.55f, 0.08f}, 0, time * 0.8f);
        }
        fxQuad(f, at(a - across * 0.30f, 0.075f), at(b - across * 0.30f, 0.075f), at(b + across * 0.30f, 0.075f), at(a + across * 0.30f, 0.075f), 17 + kLying, {0, 0}, {len, 0.6f}, glm::vec4(-9, -9, 1, 0.6f * grow));
        if (count(5 * amount, dt)) emit(Element::Shield, at(glm::mix(a, b, rnd()), rnd(0.2f, 1.8f)), at(across * rnd(-0.5f, 0.5f), 0.6f), 0.13f, 0.6f);
        break;
    }
    case StructureKind::SolidWall: {
        bool ice = !s.spell.has(Element::Earth);
        int n = std::max(3, int(len / 0.55f));
        if (s.age < 0.15f && count(90, dt)) ice ? scatter(Element::Cold, at(glm::mix(a, b, rnd()), 0.3f), {0, 0}, 1, 2.5f, 0.5f, 0.6f) : dust(glm::mix(a, b, rnd()), 1, 2.2f, 0.7f, 0.7f);
        fxDecal(f, s.box.pos, len * 0.58f, s.box.angle, ice ? 15.f : 9.f, glm::vec4(ice ? len * 0.58f : 0.f, (float(s.id % 97) + 0.5f) / 97.f, grow, 0.75f), 0.068f);
        for (int i = 0; i < n; ++i) {
            float t = (float(i) + 0.5f) / float(n), wob = std::sin(float(s.id) * 3.1f + float(i) * 2.3f), rise = smooth(0, 0.12f, s.age - 0.02f * float(i)), h = (1.55f + 0.4f * wob) * rise;
            glm::vec3 p = at(glm::mix(a, b, t) + across * 0.1f * std::sin(float(i) * 4.7f), 0);
            if (h < 0.02f) continue;
            float shake = since < 0.15f ? std::sin(time * 90 + float(i)) * 0.03f : 0;
            p.x += shake;
            if (ice) {
                glm::vec3 lean = glm::normalize(glm::vec3(along.x * wob * 0.22f, 1, along.y * wob * 0.22f));
                crystal(f, p - glm::vec3(0, 0.25f, 0), lean, h * 1.45f, 2.7f, glm::vec3(0.03f, 0.13f, 0.19f) * (0.5f + s.health), wob);
                crystal(f, p + at(across * 0.26f, -0.2f), glm::normalize(lean + at(across * 0.35f, 0)), h * 0.8f, 1.7f, glm::vec3(0.03f, 0.13f, 0.19f), wob * 2);
                crystal(f, p - at(across * 0.26f, 0.2f), glm::normalize(lean - at(across * 0.35f, 0)), h * 0.7f, 1.6f, glm::vec3(0.03f, 0.13f, 0.19f), wob * 3);
            } else {
                MeshInstance m;
                m.prim = prims.rock;
                m.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), p + glm::vec3(0, h * 0.42f, 0)), float(s.id) + float(i) * 1.9f, {0, 1, 0}), {0.50f, h * 0.66f, 0.50f});
                const glm::vec3 stone = glm::mix(glm::vec3(0.34f, 0.25f, 0.18f), glm::vec3(0.47f, 0.37f, 0.26f), 0.5f + 0.5f * std::sin(float(i) * 2.7f + float(s.id)));
                m.tint = glm::vec4(stone, 1);
                m.flags = MeshFissure | MeshStone;
                m.param = (1 - s.health) * 0.9f; // glows from the cracks as it gives way
                f.meshes.push_back(m);
                // A paler cap leans on top, rubble lies at the foot: layers instead of one lump
                m.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), p + at(along * 0.10f * wob, h * 0.86f)), float(i) * 2.9f, glm::normalize(glm::vec3(0.25f * wob, 1, 0.2f))), {0.38f, h * 0.24f, 0.36f});
                m.tint = glm::vec4(stone * 1.45f + 0.02f, 1);
                f.meshes.push_back(m);
                for (float side : {-1.f, 1.f}) {
                    m.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), p + at(across * side * (0.40f + 0.06f * wob) + along * 0.16f * side, 0.10f * rise)), float(i) * 1.3f + side, {0.2f, 1, 0.1f}), glm::vec3(0.20f, 0.17f, 0.20f) * rise);
                    m.tint = glm::vec4(stone * 0.72f, 1);
                    f.meshes.push_back(m);
                }
            }
            for (int k = 0; k < s.spell.n; ++k) { // the other elements sit in the wall
                Element e = s.spell.e[size_t(k)];
                if (e == Element::Earth || e == Element::Ice) continue;
                for (float side : {-1.f, 1.f}) { // on both faces, whoever looks at it
                    MeshInstance g;
                    g.prim = prims.crystal;
                    g.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), p + at(across * 0.34f * side, h * (0.38f + 0.22f * float((i + k) % 2)))), 1.1f * side, at(along, 0)), glm::vec3(1.05f, 0.5f * rise, 1.05f));
                    g.tint = glm::vec4(elementColor(e), 1);
                    g.glow = elementColor(e) * 1.1f;
                    f.meshes.push_back(g);
                }
                if ((i + k) % 2 == 0) { // and its sign above
                    ParticleInstance q{p + glm::vec3(0, h * 1.02f + 0.28f, 0), 0.20f, glm::vec4(elementColor(e) * 1.8f, 0.95f * rise), 0, uint32_t(e)};
                    q.additive = 0.15f;
                    f.particles.push_back(q);
                }
                if (count(3.5f, dt)) emit(e, p + glm::vec3(rnd(-0.3f, 0.3f), h, rnd(-0.3f, 0.3f)), {0, rnd(0.4f, 1.2f), 0}, 0.28f, 0.6f);
            }
        }
        break;
    }
    case StructureKind::StormWall: {
        float in = grow * smooth(0, 0.1f, s.health);
        for (int k = 0; k < s.spell.n; ++k) {
            Element e = elem(k);
            vec2 off = across * (float(k) - float(s.spell.n - 1) * 0.5f) * 0.3f, w = across * s.box.half.y;
            glm::vec4 c(e == Element::Fire ? glm::vec3(1.9f, 0.45f, 0.04f) : e == Element::Steam ? glm::vec3(0.75f, 0.62f, 0.55f) : lightColor(e) * 1.4f, 0.75f * in);
            const float u = float(k) * 3 + float(s.id % 13);
            const float pattern = e == Element::Water ? 25.f : e == Element::Cold ? 26.f : e == Element::Lightning ? 27.f : e == Element::Steam ? 28.f : e == Element::Fire ? 29.f : 5.f;
            c = glm::vec4(e == Element::Water ? glm::vec3(0.02f, 0.17f, 0.85f) : e == Element::Cold ? glm::vec3(0.60f, 0.90f, 1.20f) : e == Element::Steam ? glm::vec3(0.72f, 0.62f, 0.53f) : e == Element::Lightning ? glm::vec3(1.0f, 0.66f, 1.9f) : lightColor(e) * 1.4f, in);
            // Three sheets, the outer ones lean away from the middle: it has a thickness. The ends fade out a little beyond the wall, so that pieces next to each other flow together
            auto sheet = [&](vec2 foot, vec2 top, float height, float shift, float alpha) {
                const float x[4] = {-0.22f, 0.30f, len - 0.30f, len + 0.22f};
                for (int i = 0; i < 3; ++i) {
                    glm::vec4 c0 = c, c1 = c;
                    c0.a *= alpha * (i == 0 ? 0.f : 1.f), c1.a *= alpha * (i == 2 ? 0.f : 1.f);
                    const glm::vec3 p0 = at(a + along * x[i] + foot, 0.05f), p1 = at(a + along * x[i + 1] + foot, 0.05f), p2 = at(a + along * x[i + 1] + top, height), p3 = at(a + along * x[i] + top, height);
                    const FxVertex v0{p0, pattern, {u + shift + x[i], 0}, c0}, v1{p1, pattern, {u + shift + x[i + 1], 0}, c1}, v2{p2, pattern, {u + shift + x[i + 1], 1}, c1}, v3{p3, pattern, {u + shift + x[i], 1}, c0};
                    f.fx.insert(f.fx.end(), {v0, v1, v2, v0, v2, v3});
                }
            };
            sheet(off - w * 0.55f, off - w * 1.0f, 1.45f * grow, 4.7f, 0.75f);
            sheet(off, off, 2.2f * grow, 0, 1);
            sheet(off + w * 0.55f, off + w * 1.0f, 1.45f * grow, 9.1f, 0.75f);
            fxQuad(f, at(a - w, 0.075f), at(b - w, 0.075f), at(b + w, 0.075f), at(a + w, 0.075f), 4 + kLying, {0, 0}, {1, 1}, glm::vec4(glm::vec3(c) * 0.5f, 0.30f * in)); // its true width on the ground
            if (e == Element::Lightning) {
                uint32_t step = uint32_t(time * 16) + s.id * 7u;
                for (uint32_t i = 0; i < 3; ++i) arc(f, at(a, 0.4f + 0.7f * float(i)), at(b, 0.4f + 0.7f * float((i + step) % 3)), elementColor(e), 0.055f, step * 13 + i, 0.85f * in, i == 1);
            }
            for (int i = count(len * (e == Element::Fire ? 13.f : e == Element::Lightning ? 5.f : 8.f) / float(s.spell.n), dt); i > 0; --i)
                emit(e, at(glm::mix(a, b, rnd()) + across * rnd(-0.4f, 0.4f), e == Element::Water ? 1.9f : rnd(0.1f, 0.5f)), at(across * rnd(-0.5f, 0.5f), e == Element::Water ? 0.5f : rnd(1.2f, 2.8f)), e == Element::Fire ? 0.5f : 0.36f, 0.65f);
            if (!l.marked && e != Element::Lightning && e != Element::Life && e != Element::Arcane)
                for (float t : {0.17f, 0.5f, 0.83f}) groundMark(e, glm::mix(a, b, t), len * 0.24f);
            const char* loop = e == Element::Fire ? "fireLoop" : e == Element::Water ? "waterLoop" : e == Element::Lightning ? "arcLoop" : e == Element::Steam ? "steamLoop" : "coldLoop";
            soundLoop(loop, e == Element::Fire ? Sound::FireLoop : e == Element::Water ? Sound::WaterLoop : e == Element::Lightning ? Sound::ArcLoop : e == Element::Steam ? Sound::SteamLoop : Sound::ColdLoop, 20000 + int(s.id % 1000) * 4 + k, s.box.pos, 0.45f * in, e == Element::Steam ? 0.55f : 0.95f);
        }
        l.marked = true;
        break;
    }
    case StructureKind::Mine: mine(f, s, grow, dt); break;
    case StructureKind::Bomb: { // what was in a champion is about to come out
        const Element type = mineElement(s.spell);
        const glm::vec3 c = lightColor(type);
        const float fuse = m_gd ? m_gd->night.endless.championFuse : 1.f, k = glm::clamp(s.age / fuse, 0.f, 1.f), r = s.box.half.x, blink = 0.7f + 0.3f * std::sin(s.age * s.age * 60);
        fxRing(f, s.box.pos, r - 0.12f, r, 4, glm::vec4(glm::mix(c, glm::vec3(1.6f, 0.5f, 0.2f), 0.35f) * 1.8f * blink, 0.95f), 0.076f);
        fxRing(f, s.box.pos, 0, r * k, 6, glm::vec4(c, 0.34f), 0.068f);
        fxDecal(f, s.box.pos, r / 0.95f, 0, kSigil + float(int(type)), glm::vec4(c * 1.6f, 0.55f + 0.4f * k), 0.072f);
        const float y = 0.5f + 0.9f * k;
        f.particles.push_back({at(s.box.pos, y), 0.5f + 0.9f * k, glm::vec4(c * 2.2f, 0.9f)});
        f.particles.push_back({at(s.box.pos, y), 1.3f + 1.6f * k, glm::vec4(c * blink, 0.5f)});
        light(f, at(s.box.pos, y), c, 5 + 14 * k, r * 2, 0.8f, false);
        for (int i = count(40 * k, dt); i > 0; --i) emit(type, at(s.box.pos + dirFromAngle(rnd(0, 6.28f)) * r * rnd(0.4f, 1), rnd(0.1f, 0.6f)), {0, rnd(1, 3), 0}, 0.3f, 0.45f); // drawn in
        break;
    }
    case StructureKind::Field: { // what a Fire or Steam mine leaves on the ground
        const Element type = mineElement(s.spell);
        const float r = s.box.half.x, left = m_gd ? m_gd->mineType(s.spell).fieldDuration - s.age : 1, in = grow * smooth(0, 0.5f, left);
        const bool fire = type == Element::Fire;
        fxRing(f, s.box.pos, r * 0.95f, r, 4, glm::vec4((fire ? glm::vec3(1.9f, 0.5f, 0.06f) : glm::vec3(0.8f, 0.75f, 0.72f)), 0.8f * in), 0.07f); // where it ends
        if (fire && !l.marked) groundMark(Element::Fire, s.box.pos, r);
        l.marked = true;
        auto somewhere = [&] { return s.box.pos + dirFromAngle(rnd(0, 6.28f)) * r * std::sqrt(rnd()) * 0.95f; };
        if (fire)
            for (int i = 0; i < 5; ++i) flame(f, at(s.box.pos + dirFromAngle(float(i) * 1.257f + float(s.id)) * r * (i % 2 ? 0.75f : 0.4f), 0.15f), 0.42f * in, dt);
        for (int i = count((fire ? 26.f : 6.5f) * r * in, dt); i > 0; --i) emit(type, at(somewhere(), rnd(0.1f, fire ? 0.3f : 0.9f)), {0, rnd(0.5f, fire ? 2.2f : 0.9f), 0}, fire ? 0.4f : 0.5f, fire ? 0.5f : 0.95f);
        soundLoop(fire ? "fireLoop" : "steamLoop", fire ? Sound::FireLoop : Sound::SteamLoop, 24000 + int(s.id % 1000), s.box.pos, 0.4f * in, fire ? 0.95f : 1.f);
        break;
    }
    default: break;
    }
}
// Shields a wizard has on themselves. Each has its own shape and movement, so that nobody has to tell them apart by colour.
void Fx::selfShields(SceneFrame& f, u8 actor, vec2 pos, u16 mask, float dt) {
    m_tag = 0;
    int kinds = 0;
    for (int e = 0; e < kElementCount; ++e) kinds += mask >> e & 1;
    if (!kinds) return;
    const float share = kinds > 1 ? 0.75f : 1.f, phase = float(actor) * 1.7f;
    constexpr int kSides = 20;
    // An upright shell. bulge: 0 = a cylinder, 1 = a closed dome
    auto shell = [&](float radius, float height, float bulge, float pattern, glm::vec4 color) {
        const int rows = bulge > 0 ? 6 : 1;
        for (int j = 0; j < rows; ++j) {
            float v0 = float(j) / float(rows), v1 = float(j + 1) / float(rows);
            auto wide = [&](float v) { return radius * glm::mix(1.f, std::sqrt(std::max(0.f, 1 - std::pow(std::abs(v * 1.75f - 0.75f), 2.5f))), bulge); };
            for (int i = 0; i < kSides; ++i) {
                float a0 = 2 * kPi * float(i) / kSides, a1 = 2 * kPi * float(i + 1) / kSides;
                vec2 d0 = dirFromAngle(a0), d1 = dirFromAngle(a1);
                fxQuad(f, at(pos + d0 * wide(v0), 0.06f + height * v0), at(pos + d1 * wide(v0), 0.06f + height * v0), at(pos + d1 * wide(v1), 0.06f + height * v1), at(pos + d0 * wide(v1), 0.06f + height * v1), pattern,
                       {a0, height * v0}, {a1, height * v1}, color);
            }
        }
    };
    int k = 0;
    for (int n = 0; n < kElementCount; ++n) {
        if (!(mask >> n & 1)) continue;
        const Element e = Element(n);
        const float turn = phase + float(k++) * 0.6f;
        glm::vec3 color = lightColor(e);
        switch (e) {
        case Element::Life: // leaves climb around the wizard, a ring goes out with every pulse
            for (int i = 0; i < 16; ++i) {
                float t = std::fmod(float(i) / 16 + time * 0.22f, 1.f), ang = turn + float(i % 2) * kPi + t * 7.5f, size = std::sin(t * kPi);
                vec2 d = dirFromAngle(ang);
                MeshInstance m;
                m.prim = prims.crystal;
                m.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), at(pos + d * 1.0f, 0.1f + 2.0f * t)), 1.15f, at(d, 0)), glm::vec3(1.15f, 0.50f, 0.35f) * size * share);
                m.tint = glm::vec4(0.25f, 0.85f, 0.22f, 1);
                m.glow = glm::vec3(0.10f, 0.62f, 0.10f);
                f.meshes.push_back(m);
            }
            {
                float t = std::fmod(time + phase, 1.f);
                fxRing(f, pos, 0.7f + 0.75f * t, 0.85f + 0.85f * t, 3, glm::vec4(0.35f, 1.5f, 0.35f, 0.9f * (1 - t)), 0.074f, true);
            }
            if (count(5 * amount, dt)) emit(e, at(pos + dirFromAngle(rnd(0, 6.28f)) * rnd(0.3f, 0.9f), 0.4f), {0, 1.3f, 0}, 0.2f, 0.8f);
            break;
        case Element::Water: shell(1.12f, 2.25f, 1, 20, glm::vec4(0.03f, 0.16f, 0.95f, 0.85f * share)); break;
        case Element::Lightning: { // no shell: a cage of arcs that jump
            const glm::vec3 violet{0.95f, 0.70f, 2.1f};
            color = {0.62f, 0.30f, 1.5f};
            uint32_t step = uint32_t(time * 11 + phase * 3);
            for (uint32_t i = 0; i < 5; ++i) {
                float a0 = float((step * 5 + i * 13) % 31) * 0.203f + float(i) * 1.257f, a1 = a0 + 0.5f + 0.3f * float((step + i) % 3);
                glm::vec3 low = at(pos + dirFromAngle(a0) * 1.12f, 0.08f), high = at(pos + dirFromAngle(a1) * 1.0f, 1.5f + 0.25f * float((step + i * 3) % 4));
                arc(f, low, high, violet, 0.06f * share, step * 19 + i * 7 + actor * 101u, 1.f, false);
                f.particles.push_back({low, 0.20f, glm::vec4(violet, 0.9f), float(step), ShapeFlash});
            }
            break;
        }
        case Element::Cold: // frosted over, and it snows
            shell(1.05f, 1.7f, 0, 21, glm::vec4(0.75f, 0.92f, 1.05f, 0.9f * share));
            for (int i = 0; i < 12; ++i) {
                float t = std::fmod(float(i) * 0.618f + time * 0.35f, 1.f);
                ParticleInstance p{at(pos + dirFromAngle(turn + float(i) * 2.4f + 0.5f * std::sin(time + float(i))) * (0.95f + 0.25f * float(i % 3)), 2.3f - 2.2f * t), 0.13f, glm::vec4(1.5f, 1.7f, 1.9f, std::sin(t * kPi)), time + float(i), uint32_t(Element::Cold)};
                p.additive = 0.3f;
                f.particles.push_back(p);
            }
            break;
        case Element::Ice: // big splinters on a slow round
            for (int i = 0; i < 5; ++i) {
                vec2 d = dirFromAngle(turn + time * 0.55f + float(i) * 1.257f);
                crystal(f, at(pos + d * 1.12f, 0.25f + 0.08f * std::sin(time * 1.5f + float(i))), glm::normalize(at(d * 0.18f, 1)), 1.45f * share, 1.9f, {0.02f, 0.34f, 0.36f}, float(i));
            }
            break;
        case Element::Fire: // a crown of flames around the feet
            for (int i = 0; i < 8; ++i) flame(f, at(pos + dirFromAngle(turn + time * 0.8f + float(i) * 0.785f) * 1.15f, 0.12f), 0.34f * share, dt);
            fxRing(f, pos, 0.98f, 1.32f, 3, glm::vec4(1.9f, 0.45f, 0.05f, 0.8f), 0.074f, true);
            break;
        case Element::Earth: // rocks that circle low
            for (int i = 0; i < 6; ++i) {
                float big = i % 2 ? 0.23f : 0.33f;
                vec2 d = dirFromAngle(turn - time * 1.1f + float(i) * 1.047f);
                MeshInstance m;
                m.prim = prims.rock;
                m.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), at(pos + d * 1.18f, 0.55f + 0.12f * std::sin(time * 2 + float(i) * 2))), time * 0.7f + float(i), glm::normalize(glm::vec3(0.3f, 1, 0.2f))), glm::vec3(big * share));
                m.tint = glm::vec4(0.46f, 0.33f, 0.21f, 1);
                m.glow = glm::vec3(0.05f, 0.03f, 0.015f);
                f.meshes.push_back(m);
            }
            break;
        case Element::Arcane: // two tilted circles of runes
            for (float s : {1.f, -1.f}) {
                float spin = time * 0.9f * s + turn;
                glm::vec3 axis = glm::normalize(glm::vec3(0.62f * s, 1, 0.45f)), u = glm::normalize(glm::cross(axis, glm::vec3(0, 0, 1))), v = glm::cross(axis, u), c = at(pos, 1.05f);
                glm::vec3 x = (u * std::cos(spin) + v * std::sin(spin)) * 1.35f * (kinds > 1 ? 0.92f : 1.f), y = glm::cross(axis, x);
                fxQuad(f, c - x - y, c + x - y, c + x + y, c - x + y, 10, {-1, -1}, {1, 1}, glm::vec4(1.9f, 0.10f, 1.05f, 1));
            }
            break;
        case Element::Steam: // puffs without an edge
            for (int i = 0; i < 11; ++i) {
                float t = std::fmod(float(i) * 0.618f + time * 0.28f, 1.f);
                vec2 d = dirFromAngle(turn + float(i) * 2.4f + time * 0.35f);
                ParticleInstance p{at(pos + d * (0.85f + 0.35f * t), 0.25f + 1.6f * t), 0.38f + 0.35f * t, glm::vec4(0.62f, 0.60f, 0.58f, 0.62f * std::sin(t * kPi) * share), float(i), ShapeCloud};
                p.additive = 0;
                p.seed = float(i) * 0.091f;
                p.erode = 0.35f * t;
                p.lit = 0.5f;
                f.particles.push_back(p);
            }
            color *= 0.6f;
            break;
        default: break;
        }
        // On the ground, seen from afar: a line in the colour of the element, broken into as many arcs as there are kinds
        const float y = 0.072f;
        for (int i = 0; i < 6; ++i) {
            if (i % kinds != (k - 1) % kinds) continue;
            for (int j = 0; j < 5; ++j) {
                float a0 = (float(i) + float(j) / 5) * kPi / 3, a1 = (float(i) + float(j + 1) / 5) * kPi / 3;
                vec2 d0 = dirFromAngle(a0), d1 = dirFromAngle(a1);
                fxQuad(f, at(pos + d0 * 1.36f, y), at(pos + d1 * 1.36f, y), at(pos + d1 * 1.48f, y), at(pos + d0 * 1.48f, y), 4, {0, 0}, {1, 1}, glm::vec4(color * 1.3f, 0.9f));
                if (mask & kWardTwice) fxQuad(f, at(pos + d0 * 1.56f, y), at(pos + d1 * 1.56f, y), at(pos + d1 * 1.68f, y), at(pos + d0 * 1.68f, y), 4, {0, 0}, {1, 1}, glm::vec4(color * 1.3f, 0.9f));
            }
        }
        light(f, at(pos, 1.4f), color, 2.6f * share, 3.4f, 0.7f, false);
    }
}
// bursts: the other elements of a wall come out, over everyone close
void Fx::structureBreak(vec2 pos, StructureKind kind, const ElementSet& s, bool bursts, bool putOut) {
    if (putOut) { // a hiss, and steam that drifts off
        scatter(Element::Steam, at(pos, 0.4f), {0, 0}, kind == StructureKind::Field ? 12 : 7, 1.6f, 0.5f, 0.9f);
        sound("steamHit", Sound::SteamHit, pos, 0.7f, 0.8f);
        return;
    }
    if (bursts) {
        const float radius = m_gd ? m_gd->breaking.radius : 2.5f;
        // Pieces that break together are one burst to the eye and the ear
        int together = 0;
        for (const auto& [where, when] : m_wallBursts) together += time - when < 0.15f && glm::length(where - pos) < 6;
        std::erase_if(m_wallBursts, [&](const auto& b) { return time - b.second > 1 || time < b.second; });
        m_wallBursts.push_back({pos, time});
        const ElementSet extra = wallExtras(s);
        glm::vec3 mix{0};
        for (int i = 0; i < extra.n; ++i) {
            const Element e = extra.e[size_t(i)];
            mix += lightColor(e) / float(extra.n);
            if (i > 0 && e == extra.e[size_t(i - 1)]) continue;
            burst(e, pos, radius, (0.6f + 0.2f * float(extra.count(e))) / (1 + 0.5f * float(together)));
            if (together == 0) areaSound(e, pos);
        }
        ring(pos, radius, mix * 1.5f, 0.35f);
        flash(at(pos, 1.2f), mix, 16 / float(1 + together), radius * 2, 0.25f);
        if (together == 0) addTrauma(pos, 0.12f);
    }
    if (kind == StructureKind::Mine || kind == StructureKind::Field) { // ended by a Nullify, not gone off
        scatter(Element::Arcane, at(pos, 0.3f), {0, 0}, 8, 2.5f, 0.26f, 0.5f);
    } else if (kind == StructureKind::Barrier) {
        for (int i = 0; i < 26; ++i) emit(Element::Shield, at(pos + dirFromAngle(rnd(0, 6.28f)) * rnd(0, 1.2f), rnd(0.3f, 2)), at(dirFromAngle(rnd(0, 6.28f)) * rnd(1, 4), rnd(0, 3)), 0.34f, rnd(0.5f, 0.9f));
        flash(at(pos, 1.3f), elementColor(Element::Shield), 14, 6, 0.2f);
        sound("shieldBreak", Sound::IceShatter, pos, 1, 0.75f);
    } else if (s.has(Element::Earth)) {
        chips(at(pos, 0.9f), {0, 0}, 26, 6, 0.24f, 0.4f);
        dust(pos, 14, 4, 1);
        sound("crumble", Sound::Crumble, pos, 1, 0.8f);
    } else if (kind != StructureKind::StormWall) {
        scatter(Element::Ice, at(pos, 0.9f), {0, 0}, 24, 6, 0.36f, 0.7f);
        scatter(Element::Cold, at(pos, 0.7f), {0, 0}, 10, 3, 0.6f, 0.7f);
        sound("iceShatter", Sound::IceShatter, pos, 1.3f, 0.7f);
    }
}

// ---------------------------------------------------------------- drawing what lives on by itself

static void faceted(SceneFrame& f, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 color, float alpha) {
    for (glm::vec3 v : {a, b, c}) f.fx.push_back({v, 12, {0, 0}, glm::vec4(color, alpha)});
}
void Fx::drawChunk(SceneFrame& f, const Chunk& c, float t) const {
    float fade = std::min(1.f, (1 - t) * 4), s = c.size;
    if (c.kind == Chunk::Leaf) { // folded along the middle, turning over as it falls
        glm::mat3 m = glm::mat3(glm::rotate(glm::mat4(1), c.angle + std::sin(c.age * 7) * 0.8f, c.axis));
        glm::vec3 tip = c.pos + m * glm::vec3(0, 0, s), end = c.pos - m * glm::vec3(0, 0, s), l = c.pos + m * glm::vec3(-s * 0.48f, s * 0.2f, 0), r = c.pos + m * glm::vec3(s * 0.48f, s * 0.2f, 0);
        faceted(f, tip, l, end, c.color * 1.25f, fade);
        faceted(f, tip, end, r, c.color * 0.75f, fade);
    } else if (c.kind == Chunk::Panel) { // hexagonal plate with a bright rim
        glm::mat3 m = glm::mat3(glm::rotate(glm::mat4(1), c.angle, c.axis));
        for (int i = 0; i < 6; ++i) {
            float a = float(i) * 1.0472f, b = a + 1.0472f;
            glm::vec3 p = c.pos + m * glm::vec3(std::cos(a), std::sin(a), 0) * s, q = c.pos + m * glm::vec3(std::cos(b), std::sin(b), 0) * s, p1 = glm::mix(c.pos, p, 0.76f), q1 = glm::mix(c.pos, q, 0.76f);
            faceted(f, c.pos, p1, q1, c.color * 0.5f, 0.5f * fade);
            faceted(f, p1, p, q, c.color * 1.5f, 0.95f * fade);
            faceted(f, p1, q, q1, c.color * 1.5f, 0.95f * fade);
        }
    } else if (c.kind == Chunk::Shard) {
        glm::vec3 d = glm::vec3(glm::rotate(glm::mat4(1), c.angle, c.axis) * glm::vec4(0, 1, 0, 0));
        crystal(f, c.pos - d * s * 0.5f, d, s * std::min(1.f, (1 - t) * 4), s * 1.1f, glm::vec3(0.06f, 0.22f, 0.32f), c.angle);
    }
}

void Fx::updateShapes(float dt) {
    auto age = [&](auto& list) {
        for (auto& x : list) x.age += dt;
        std::erase_if(list, [](const auto& x) { return x.age >= x.life; });
    };
    age(m_runes);
    age(m_warps);
    age(m_columns);
    age(m_spikes);
    age(m_storms);
    stepBlasts(dt);
    std::erase_if(m_structures, [&](const auto& kv) { return time - kv.second.seen > 0.5f; });
}
void Fx::drawShapes(SceneFrame& f) const {
    drawBlasts(f);
    for (const Rune& r : m_runes) {
        float t = r.age / r.life, grow = 1 - std::pow(1 - std::min(1.f, t * 4), 3.f);
        const bool sign = r.pattern >= kSigil; // does not turn, so that it can be read
        fxDecal(f, r.pos, r.size * grow, sign ? r.pos.x : time * 0.9f + r.pos.x, r.pattern, glm::vec4(r.color, (sign ? 0.95f : 0.7f) * std::min(1.f, (1 - t) * 1.6f)), 0.072f);
    }
    for (const Warp& w : m_warps) {
        float t = w.age / w.life;
        f.warps.push_back({w.pos, w.radius * (w.strength < 0 ? 1 - 0.6f * t : 0.35f + 0.65f * std::sqrt(t)), w.strength * (1 - t) * (0.4f + 0.6f * flashScale)});
    }
    for (const Column& c : m_columns) {
        float t = c.age / c.life, w = c.width * (1 - t * t);
        fxRibbon(f, at(c.pos, 0), at(c.pos, c.height * std::min(1.f, 0.35f + t * 4)), w, 0, glm::vec4(c.color, 0.85f * (1 - t)), 0, 1);
        fxRibbon(f, at(c.pos, 0), at(c.pos, c.height), w * 0.35f, 0, glm::vec4(c.color * 1.6f, 1 - t), 0, 1);
    }
    for (const Spike& s : m_spikes) {
        if (s.age < 0) continue;
        float t = s.age / s.life, up = smooth(0, 0.09f, s.age) * (1 - smooth(0.72f, 1, t));
        glm::vec3 d = glm::normalize(at(s.lean * 0.55f, 1));
        if (s.ice) {
            crystal(f, at(s.pos, -0.15f), d, s.height * 1.35f * up + 0.02f, 1.7f, {0.04f, 0.17f, 0.25f}, s.turn);
            crystal(f, at(s.pos + dirFromAngle(s.turn) * 0.2f, -0.15f), glm::normalize(d + at(dirFromAngle(s.turn) * 0.5f, 0)), s.height * 0.75f * up + 0.02f, 1.2f, {0.04f, 0.17f, 0.25f}, s.turn);
        } else {
            MeshInstance m;
            m.prim = prims.rock;
            glm::mat4 b = glm::translate(glm::mat4(1), at(s.pos, s.height * (up - 0.75f)));
            b = glm::rotate(b, 0.5f, at(vec2(s.lean.y, -s.lean.x), 0));
            m.model = glm::scale(glm::rotate(b, s.turn, {0, 1, 0}), glm::vec3(0.30f, s.height * 0.75f, 0.30f));
            m.tint = glm::vec4(0.40f, 0.30f, 0.21f, 1);
            f.meshes.push_back(m);
        }
    }
    static constexpr float kFlicker[8] = {1, 1, 0.55f, 1, 0.6f, 0.3f, 0.5f, 0.15f};
    for (const Bolt& b : m_bolts) {
        if (b.age < 0) continue;
        int step = std::min(7, int(b.age / 0.036f)); // jumps to a new shape twice, then fades
        float steady = std::max(0.f, 1 - b.age / 0.28f); // with the flash setting at zero a bolt just fades
        arc(f, b.from, b.to, b.color, b.width, b.seed + (flashScale > 0.5f ? uint32_t(step / 3) : 0u), glm::mix(steady, kFlicker[step], flashScale), true);
    }
}

// Streaks behind a hasted wizard
void Fx::hasteTrail(SceneFrame& f, u8 actor, vec2 pos, bool on, float dt) {
    auto it = m_trails.find(actor);
    if (!on && it == m_trails.end()) return;
    auto& t = m_trails[actor];
    for (auto& p : t) p.z += dt;
    if (on && (t.empty() || glm::length(vec2(t.back()) - pos) > 0.16f)) {
        if (!t.empty() && glm::length(vec2(t.back()) - pos) > 3) t.clear(); // teleported
        t.push_back({pos, 0});
    }
    while (!t.empty() && t.front().z > 0.42f) t.erase(t.begin());
    for (size_t i = 1; i < t.size(); ++i) {
        float a = 1 - t[i].z / 0.42f;
        for (float y : {0.35f, 0.95f, 1.6f}) fxRibbon(f, at(vec2(t[i - 1]), y), at(vec2(t[i]), y), 0.10f * a + 0.02f, 0, glm::vec4(y > 1.2f ? glm::vec3(1.2f, 0.25f, 0.9f) : glm::vec3(1.8f, 1.0f, 0.22f), 0.75f * a), 0, 0.1f);
    }
    if (on && t.size() > 2)
        if (count(16, dt)) emit(Element::Lightning, at(pos + dirFromAngle(rnd(0, 6.28f)) * 0.5f, rnd(0.1f, 1.2f)), {0, 1, 0}, 0.24f, 0.35f);
    if (!on && t.empty()) m_trails.erase(actor);
}

} // namespace wz
