// The Fire spray and the Earth projectile, stage by stage: anticipation, release, travel, impact, aftermath.
// Also the shared impact system: flashes, camera, dust, hit reactions.
#include "fx.hpp"
#include "maplook.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace wz {

static float smooth(float a, float b, float x) {
    x = glm::clamp((x - a) / (b - a), 0.f, 1.f);
    return x * x * (3 - 2 * x);
}
static ElementSet without(const ElementSet& s, Element e) {
    ElementSet r;
    for (int i = 0; i < s.n; ++i)
        if (s.e[size_t(i)] != e) r.add(s.e[size_t(i)]);
    return r;
}

// ---------------------------------------------------------------- building blocks

void Fx::add(Particle p) {
    if (m_particles.size() >= size_t(tune("limits.particles"))) return;
    p.tag = m_tag;
    p.seed = rnd();
    m_particles.push_back(p);
}
void Fx::chunk(Chunk c) {
    if (m_chunks.size() >= size_t(tune("limits.chunks"))) return;
    c.tag = m_tag;
    c.axis = glm::normalize(glm::vec3(rnd(-1, 1), rnd(-1, 1), rnd(-1, 1)) + glm::vec3(0.01f, 0, 0));
    c.angle = rnd(0, 6);
    m_chunks.push_back(c);
}
void Fx::mark(int pattern, vec2 pos, float size, float life, float heat) {
    if (hole(pos) < -size) return; // nothing of it would lie on the ground
    if (pattern == 8 && arena && arena->inWater(pos)) return; // nothing burns in water
    if (pattern == 8 || pattern == 13 || pattern == 15) { // no dark heaps: one that is already there gets fresh again, and a little larger
        int close = 0;
        for (Mark& m : m_marks) {
            if (m.pattern != pattern || glm::length(m.pos - pos) > 0.45f * std::max(m.size, size)) continue;
            if (size <= m.size * 1.15f && ++close > 1) {
                m.age = std::min(m.age, 0.25f * m.life), m.heat = std::max(m.heat, heat);
                return;
            }
        }
    }
    if (m_marks.size() >= size_t(std::max(1.f, tune("limits.marks")))) m_marks.erase(m_marks.begin());
    m_marks.push_back({pattern, pos, size, rnd(0, 6.28f), rnd(), life * m_markStay, 0, heat, m_tag});
}
void Fx::flash(glm::vec3 pos, glm::vec3 color, float power, float radius, float life) {
    if (m_flashes.size() >= size_t(tune("limits.flashes"))) return;
    m_flashes.push_back({pos, color * power * flashScale, radius, life, 0, m_tag});
}
void Fx::light(SceneFrame& f, glm::vec3 pos, glm::vec3 color, float power, float radius, float importance, bool shadow) const {
    if (power > 0.01f && radius > 0.3f) f.lights.push_back({pos, radius, color * power, importance, shadow});
}
void Fx::sound(const char* name, Sound s, vec2 pos, float volume, float pitch) {
    std::string key = std::string("sound.") + name;
    float vary = tune(key + ".vary");
    m_audio.playAt(s, pos, volume * tune(key + ".volume"), pitch * (1 + rnd(-vary, vary)));
}
void Fx::soundLoop(const char* name, Sound s, int key, vec2 pos, float volume, float pitch) {
    m_audio.loop(key, s, pos, volume * tune(std::string("sound.") + name + ".volume"), pitch);
}

void Fx::dust(vec2 pos, int n, float speed, float size, float life) { // rolls outwards along the ground
    for (int i = 0; i < n; ++i) {
        Particle p;
        vec2 d = dirFromAngle(rnd(0, 6.28f));
        p.pos = at(pos + d * rnd(0.1f, 0.5f), rnd(0.12f, 0.35f));
        if (hole({p.pos.x, p.pos.z}) < 0) continue;
        p.vel = at(d * speed * rnd(0.5f, 1.f), rnd(0.2f, 0.9f));
        p.color = glm::vec3(0.40f, 0.35f, 0.30f) * rnd(0.8f, 1.15f);
        p.life = life * rnd(0.7f, 1.25f);
        p.size = size * 0.55f;
        p.endSize = size * rnd(1.1f, 1.6f);
        p.drag = 3.2f;
        p.shape = ShapeCloud;
        p.rotation = rnd(0, 6);
        p.spin = rnd(-0.7f, 0.7f);
        p.additive = 0;
        p.alpha = 0.55f;
        p.lit = 1;
        add(p);
    }
}
void Fx::chips(glm::vec3 pos, vec2 dir, int n, float speed, float size, float heat) { // spray of stone, mostly along dir
    for (int i = 0; i < n; ++i) {
        Chunk c;
        vec2 d = dirFromAngle(rnd(0, 6.28f)) * rnd(0.15f, 0.75f) + dir * rnd(0.2f, 1.f);
        c.pos = pos + at(d, 0) * 0.2f;
        c.vel = at(d, rnd(0.35f, 1.15f)) * speed * rnd(0.45f, 1.f);
        c.size = size * rnd(0.4f, 1.2f);
        c.spin = rnd(6, 18);
        c.life = rnd(1.0f, 2.1f);
        c.gravity = 21;
        c.color = glm::mix(glm::vec3(0.34f, 0.26f, 0.19f), glm::vec3(0.52f, 0.42f, 0.32f), rnd());
        c.heat = heat * rnd(0, 1.2f);
        chunk(c);
    }
}
void Fx::bones(vec2 pos, vec2 dir) {
    for (int i = 0; i < 16; ++i) {
        Chunk c;
        const vec2 d = dirFromAngle(rnd(0, 6.28f)) * rnd(0.1f, 0.6f) + dir * rnd(0.2f, 0.9f);
        c.pos = at(pos + d * 0.3f, rnd(0.3f, 1.7f));
        c.vel = at(d * rnd(2.5f, 6.5f), rnd(1.5f, 6.5f));
        c.size = rnd(0.07f, 0.17f);
        c.spin = rnd(5, 16);
        c.life = rnd(1.6f, 3.0f);
        c.gravity = 20;
        c.color = glm::mix(glm::vec3(0.62f, 0.56f, 0.44f), glm::vec3(0.86f, 0.82f, 0.70f), rnd());
        chunk(c);
    }
}
float Fx::reach(vec2 from, vec2 dir, float range, bool spray) const {
    if (arena) range = arena->raycast(from, dir, range);
    for (const Obb& w : walls)
        if (auto t = rayObb(from, dir, range, w)) range = std::min(range, *t);
    if (spray)
        for (const Obb& w : barriers)
            if (auto t = rayObb(from, dir, range, w)) range = std::min(range, *t);
    return range;
}

// ---------------------------------------------------------------- Fire spray

void Fx::fireSpray(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float castTime, float dt) {
    if (!m_gd) return;
    m_tag = 0;
    int copies = s.count(Element::Fire);
    float strength = 0.62f + 0.19f * float(copies);
    float range = m_gd->sprayRange(s), half = m_gd->spray.cone / 2, grow = smooth(0, 0.16f, castTime);
    vec2 dir = dirFromAngle(facing);
    float open = reach(from, dir, range) * grow;

    // Layered sheets of flame. The flat ones cover the true cone; two upright ones give it height.
    float bright = tune("fire.sheet.bright") * strength, widen = tune("fire.sheet.widen");
    constexpr int kSeg = 7;
    float ends[3] = {reach(from, dirFromAngle(facing - half * 0.8f), range) * grow, open, reach(from, dirFromAngle(facing + half * 0.8f), range) * grow};
    for (int layer = 0; layer < 3; ++layer) {
        float y0 = 1.15f - 0.22f * float(layer), y1 = 1.0f - 0.36f * float(layer), u = float((actor * 3 + layer) * 2), shrink = 1 - 0.14f * float(layer);
        glm::vec4 col(glm::vec3(bright * (1.05f - 0.12f * float(layer))), 0.95f);
        auto point = [&](float t, float side) { // side -1..1
            float end = side < 0 ? glm::mix(ends[1], ends[0], -side) : glm::mix(ends[1], ends[2], side);
            float d = glm::mix(0.75f, std::max(end, 0.8f), t);
            float wave = std::sin(t * 7 - time * 13 + float(layer) * 2) * 0.05f * t;
            // Starts as wide as the staff's crystal, then follows the cone
            float angle = facing + side * half * widen * shrink * glm::mix(0.55f, 1.f, t) + wave;
            glm::vec3 p = at(from + dirFromAngle(angle) * d, glm::mix(y0, y1, t));
            return glm::mix(p, staff + (p - staff) * 0.35f, (1 - t) * (1 - t) * (1 - t) * 0.55f);
        };
        for (int i = 0; i < kSeg; ++i) {
            float a = float(i) / kSeg, b = float(i + 1) / kSeg;
            for (float side : {-1.f, 0.f}) fxQuad(f, point(a, side), point(b, side), point(b, side + 1), point(a, side + 1), 7, {u + a * 0.999f, side}, {u + b * 0.999f, side + 1}, col);
        }
    }
    for (int k = 0; k < 2; ++k) {
        vec2 d = dirFromAngle(facing + (k ? half : -half) * 0.38f);
        float u = float((actor * 5 + k + 40) * 2);
        for (int i = 0; i < kSeg; ++i) {
            float a = float(i) / kSeg, b = float(i + 1) / kSeg;
            auto y = [&](float t, float v) { return 0.95f - 0.25f * t + v * glm::mix(0.16f, 1.0f, t); };
            vec2 p = from + d * glm::mix(0.8f, std::max(open, 0.85f), a), q = from + d * glm::mix(0.8f, std::max(open, 0.85f), b);
            fxQuad(f, at(p, y(a, -1)), at(q, y(b, -1)), at(q, y(b, 1)), at(p, y(a, 1)), 7, {u + a * 0.999f, -1}, {u + b * 0.999f, 1}, glm::vec4(glm::vec3(bright * 0.8f), 0.6f));
        }
    }

    // Chunky flames tumbling down the cone
    for (int i = count(tune("fire.puffs.rate") * strength, dt); i > 0; --i) {
        vec2 d = dirFromAngle(facing + rnd(-half, half) * 0.92f);
        float r = reach(from, d, range);
        Chunk c;
        c.kind = Chunk::Flame;
        c.life = tune("fire.puffs.life") * rnd(0.75f, 1.2f);
        c.pos = glm::mix(at(from + d * 0.85f, 1.05f), staff, 0.35f);
        c.vel = at(d * (r - 0.9f) / c.life * rnd(0.72f, 1.f), rnd(-1.1f, 0.6f));
        c.size = tune("fire.puffs.size") * rnd(0.6f, 1.15f) * (0.8f + 0.2f * strength);
        c.gravity = -1.5f;
        c.spin = rnd(-9, 9);
        chunk(c);
    }
    for (int i = count(tune("fire.embers.rate") * amount, dt); i > 0; --i) {
        vec2 d = dirFromAngle(facing + rnd(-half, half));
        float r = reach(from, d, range);
        Particle p;
        p.pos = at(from + d * r * rnd(0.2f, 0.9f), rnd(0.5f, 1.2f));
        p.vel = at(d * rnd(3, 8), rnd(1.0f, 4.0f));
        p.color = glm::vec3(5.0f, 1.5f, 0.25f);
        p.life = tune("fire.embers.life") * rnd(0.5f, 1.3f);
        p.size = rnd(0.028f, 0.055f);
        p.endSize = 0.01f;
        p.stretch = 2.6f;
        p.drag = 1.6f;
        p.gravity = -1.2f;
        p.shape = ShapeSpark;
        p.additive = 1;
        add(p);
    }
    for (int i = count(tune("fire.smoke.rate") * amount, dt); i > 0; --i) {
        vec2 d = dirFromAngle(facing + rnd(-half, half) * 0.8f);
        float r = reach(from, d, range);
        Particle p;
        p.pos = at(from + d * r * rnd(0.7f, 1.f), rnd(0.9f, 1.4f));
        p.vel = at(d * rnd(1, 2.5f), rnd(1.4f, 2.4f));
        p.color = {0.16f, 0.14f, 0.15f};
        p.life = tune("fire.smoke.life") * rnd(0.8f, 1.3f);
        p.size = 0.35f;
        p.endSize = tune("fire.smoke.size");
        p.drag = 1.2f;
        p.shape = ShapeCloud;
        p.rotation = rnd(0, 6);
        p.alpha = tune("fire.smoke.alpha");
        p.additive = 0;
        p.lit = 1;
        add(p);
    }
    // Scorched ground, never outside the cone
    float& timer = m_scorchTimer[actor];
    timer -= dt;
    if (timer <= 0 && castTime > 0.12f) {
        timer = tune("fire.scorch.every");
        float a = facing + rnd(-half, half) * 0.7f, r = reach(from, dirFromAngle(a), range), k = rnd(0.35f, 0.92f);
        mark(8, from + dirFromAngle(a) * r * k, glm::mix(tune("fire.scorch.sizeMin"), tune("fire.scorch.sizeMax"), k), tune("fire.scorch.life"), 1);
    }

    // Two lights along the flames
    float flick = 1 + tune("light.flicker") * (0.6f * std::sin(time * 31 + float(actor)) + 0.4f * std::sin(time * 53));
    glm::vec3 color = tune.vec("fire.light.color");
    float power = tune("fire.light.power") * strength * grow * flick, radius = tune("fire.light.radius"), h = tune("fire.light.height");
    light(f, at(from + dir * std::max(0.9f, open * 0.38f), h), color, power * 0.75f, radius, 1.5f);
    light(f, at(from + dir * std::max(0.9f, open * 0.8f), h * 0.8f), color, power * 0.6f, radius * 0.85f, 1.2f, false);
    soundLoop("fireLoop", Sound::FireLoop, actor * 8, from, grow * (0.7f + 0.3f * strength), 1.06f - 0.05f * float(copies));

    if (ElementSet rest = without(s, Element::Fire); !rest.empty()) elementSpray(f, actor, from, facing, staff, rest, castTime, dt);
}

void Fx::fireEnd(vec2 from, float facing) {
    vec2 d = dirFromAngle(facing);
    for (int i = 0; i < 7; ++i) {
        Particle p;
        p.pos = at(from + d * rnd(0.9f, 2.6f), rnd(0.8f, 1.2f));
        p.vel = at(d * rnd(0.5f, 2), rnd(0.8f, 1.6f));
        p.color = {0.18f, 0.16f, 0.17f};
        p.life = rnd(0.7f, 1.2f);
        p.size = 0.25f;
        p.endSize = 0.9f;
        p.drag = 1.5f;
        p.shape = ShapeCloud;
        p.additive = 0;
        p.alpha = 0.35f;
        p.lit = 1;
        add(p);
    }
    sound("fireEnd", Sound::FireEnd, from);
}

void Fx::flame(SceneFrame& f, glm::vec3 pos, float size, float dt) {
    m_tag = 0;
    for (int i = count(16, dt); i > 0; --i) {
        Chunk c;
        c.kind = Chunk::Flame;
        c.pos = pos + glm::vec3(rnd(-1, 1), 0, rnd(-1, 1)) * size * 0.35f;
        c.vel = {rnd(-0.2f, 0.2f), rnd(1.1f, 1.9f) * (0.5f + size), rnd(-0.2f, 0.2f)};
        c.life = rnd(0.35f, 0.6f);
        c.size = size * rnd(0.45f, 0.75f);
        c.spin = rnd(-5, 5);
        chunk(c);
    }
    if (count(1.6f * amount, dt)) {
        Particle p;
        p.pos = pos;
        p.vel = {rnd(-0.5f, 0.5f), rnd(1.2f, 2.4f), rnd(-0.5f, 0.5f)};
        p.color = glm::vec3(4.0f, 1.3f, 0.2f);
        p.life = rnd(0.8f, 1.6f);
        p.size = 0.03f;
        p.endSize = 0.01f;
        p.drag = 0.5f;
        p.shape = ShapeSpark;
        p.additive = 1;
        add(p);
    }
    f.particles.push_back({pos + glm::vec3(0, size * 0.4f, 0), size * 2.6f, glm::vec4(1.0f, 0.36f, 0.08f, 0.35f)});
}

void Fx::mist(vec2 around, float rate, float alpha, float dt) {
    for (int i = count(rate * amount, dt); i > 0; --i) {
        Particle p;
        p.pos = at(around + vec2(rnd(-19, 19), rnd(-14, 11)), rnd(0.15f, 0.45f));
        p.vel = {rnd(0.25f, 0.6f), 0, rnd(-0.1f, 0.2f)};
        p.color = {0.55f, 0.58f, 0.68f};
        p.life = rnd(5, 8);
        p.size = rnd(1.8f, 3.0f);
        p.endSize = p.size * 1.35f;
        p.shape = ShapeMist;
        p.rotation = rnd(0, 6);
        p.spin = rnd(-0.05f, 0.05f);
        p.alpha = alpha;
        p.additive = 0;
        p.lit = 1;
        add(p);
    }
}

void Fx::fell(vec2 pos, GapFill into, float height) {
    if (into == GapFill::Void) return; // swallowed by the mist
    bool lava = into == GapFill::Lava;
    ripple(pos, 1.3f);
    glm::vec3 c = at(pos, height);
    if (lava) {
        scatter(Element::Fire, c, {0, 0}, 40, 7, 0.4f, 0.9f);
        chips(c, {0, 0}, 14, 7, 0.14f, 1);
        smoke(at(pos, 0.3f), {0.16f, 0.09f, 0.07f}, 3, 1.2f, 0.8f, 1.2f, 0.3f);
        for (int i = 0; i < 26; ++i) ember(c, dirFromAngle(rnd(0, 6.28f)), rnd(2, 6));
        flash(at(pos, 1), {1.0f, 0.38f, 0.08f}, 26, 9, 0.6f);
    } else {
        for (int i = 0; i < 70; ++i) { // a crown of drops
            Particle p;
            vec2 d = dirFromAngle(rnd(0, 6.28f));
            p.pos = c + at(d * rnd(0.2f, 0.7f), 0.1f);
            p.vel = at(d * rnd(0.8f, 3.2f), rnd(3.5f, 8.5f));
            p.gravity = 14;
            p.color = glm::vec3(0.55f, 0.85f, 1.0f) * rnd(0.7f, 1.1f);
            p.size = rnd(0.10f, 0.22f);
            p.endSize = 0.05f;
            p.life = rnd(0.7f, 1.2f);
            p.additive = 0;
            p.lit = 0.5f;
            p.alpha = 0.9f;
            add(p);
        }
    }
    addTrauma(pos, 0.25f);
    sound(lava ? "lavaBurst" : "splash", lava ? Sound::LavaBurst : Sound::Splash, pos, 1.3f);
}
void Fx::weather(Weather w, vec2 around, float rate, glm::vec3 color, float dt) {
    if (w == Weather::None) return;
    for (int i = count(rate * amount, dt); i > 0; --i) {
        Particle p;
        vec2 where = around + vec2(rnd(-22, 20), rnd(-17, 12));
        p.color = color * rnd(0.8f, 1.2f);
        p.life = 5;
        p.additive = 0;
        p.lit = 1;
        switch (w) {
        case Weather::Snow:
            p.pos = at(where, rnd(4, 7));
            p.vel = {rnd(0.3f, 0.9f), rnd(-1.5f, -1.0f), rnd(-0.2f, 0.3f)};
            p.size = p.endSize = rnd(0.04f, 0.09f);
            p.shape = ShapeGlow;
            p.alpha = 0.95f;
            break;
        case Weather::Leaves:
        case Weather::Ash:
            p.pos = at(where, rnd(3, 5.5f));
            p.vel = {rnd(0.5f, 1.4f), w == Weather::Ash ? rnd(-0.7f, -0.4f) : rnd(-1.0f, -0.6f), rnd(-0.1f, 0.5f)};
            p.size = p.endSize = w == Weather::Ash ? rnd(0.03f, 0.07f) : rnd(0.08f, 0.13f);
            p.shape = w == Weather::Ash ? uint32_t(ShapeGlow) : uint32_t(Element::Ice); // the splinter makes a good leaf
            p.rotation = rnd(0, 6);
            p.spin = rnd(-3, 3);
            p.alpha = 0.9f;
            break;
        case Weather::Embers:
            p.pos = at(where, rnd(0, 0.6f));
            p.vel = {rnd(0.1f, 0.7f), rnd(0.6f, 1.5f), rnd(-0.3f, 0.2f)};
            p.size = rnd(0.03f, 0.06f);
            p.endSize = 0.01f;
            p.life = rnd(2, 4);
            p.additive = 1;
            p.lit = 0;
            break;
        case Weather::Fireflies:
            p.pos = at(where, rnd(0.3f, 1.4f));
            p.vel = {rnd(-0.4f, 0.4f), rnd(-0.1f, 0.15f), rnd(-0.4f, 0.4f)};
            p.size = rnd(0.07f, 0.11f);
            p.endSize = 0.02f;
            p.life = rnd(2, 4);
            p.additive = 1;
            p.lit = 0;
            break;
        default:
            p.pos = at(where, rnd(0.4f, 2.5f));
            p.vel = {rnd(0.3f, 0.8f), rnd(-0.05f, 0.12f), rnd(-0.2f, 0.2f)};
            p.size = p.endSize = rnd(0.03f, 0.055f);
            p.alpha = 0.7f;
        }
        add(p);
    }
}
void Fx::motes(vec2 around, float rate, glm::vec3 color, float dt) {
    for (int i = count(rate * amount, dt); i > 0; --i) {
        Particle p;
        p.pos = at(around + vec2(rnd(-17, 17), rnd(-12, 10)), rnd(0.3f, 4.f));
        p.vel = {rnd(0.1f, 0.6f), rnd(-0.08f, 0.16f), rnd(-0.2f, 0.2f)};
        p.color = color;
        p.life = rnd(3, 6);
        p.size = rnd(0.03f, 0.06f);
        p.endSize = p.size;
        p.alpha = 0.55f;
        p.lit = 1;
        add(p);
    }
}

// ---------------------------------------------------------------- Earth projectile

// A rock shines in the colour of what else is in it
static glm::vec3 rockGlow(const Tuning& tune, const ElementSet& s) {
    glm::vec3 c = tune.vec("earth.glow");
    for (int i = 0; i < s.n; ++i)
        if (s.e[size_t(i)] != Element::Earth) c = glm::mix(c, lightColor(s.e[size_t(i)]), 0.75f);
    return c;
}
void Fx::boulder(SceneFrame& f, glm::vec3 pos, glm::vec3 axis, float angle, float size, const ElementSet& s, float heat) const {
    glm::mat4 m = glm::rotate(glm::translate(glm::mat4(1), pos), angle, glm::normalize(axis));
    MeshInstance i;
    i.prim = prims.rock;
    i.model = glm::scale(m, glm::vec3(size));
    // What else is in it changes the stone itself: frosted, wet, glowing, overgrown
    const ElementSet extra = without(s, Element::Earth);
    glm::vec3 stone(0.40f, 0.30f, 0.215f);
    i.flags = MeshFissure;
    for (int e = 0; e < extra.n; ++e) {
        const Element x = extra.e[size_t(e)];
        stone = glm::mix(stone, x == Element::Steam ? glm::vec3(0.62f, 0.54f, 0.47f) : elementColor(x) * 0.55f, x == Element::Fire ? 0.15f : 0.42f);
        if (x == Element::Cold) i.flags |= MeshFrost;
        if (x == Element::Water) i.flags |= MeshWet;
        if (x == Element::Fire) heat = std::max(heat, 0.55f) * 1.5f;
    }
    i.tint = glm::vec4(stone, 1);
    i.param = heat;
    f.meshes.push_back(i);
    // Smaller lumps on its surface break up the round outline
    for (int k = 0; k < 5; ++k) {
        float a = float(k) * 2.4f;
        glm::vec3 d(std::cos(a) * 0.75f, float(k) * 0.38f - 0.75f, std::sin(a) * 0.75f);
        i.model = glm::scale(glm::rotate(glm::translate(m, d * size), a, glm::vec3(0.4f, 1, 0.2f)), glm::vec3(size * (0.42f + 0.07f * float(k % 3))));
        i.tint = glm::vec4(stone * 1.15f * (0.85f + 0.1f * float(k % 3)), 1);
        i.param = heat * 0.5f;
        f.meshes.push_back(i);
    }
    // Every other element of the spell sits on the boulder as glowing pieces
    for (int e = 0; e < extra.n; ++e)
        for (int k = 0; k < 5; ++k) {
            float a = float(k) * 1.257f + float(e) * 0.8f;
            glm::vec3 d(std::cos(a), std::sin(a * 1.7f + float(e)) * 0.7f, std::sin(a));
            MeshInstance g;
            g.prim = prims.crystal;
            g.model = glm::scale(glm::translate(m, glm::normalize(d) * size * 0.8f) * glm::rotate(glm::mat4(1), a * 2, glm::vec3(d.z, 0.3f, -d.x)), glm::vec3(size * (extra.e[size_t(e)] == Element::Ice ? 1.5f : 1.05f)));
            glm::vec3 c = elementColor(extra.e[size_t(e)]);
            g.tint = glm::vec4(c, 1);
            g.glow = c * 1.6f;
            f.meshes.push_back(g);
        }
}

void Fx::earthCharge(SceneFrame& f, u8 actor, vec2 from, float facing, glm::vec3 staff, const ElementSet& s, float k, float dt) {
    m_tag = 0;
    vec2 dir = dirFromAngle(facing);
    float down = std::max(0.f, dir.y); // aiming towards the camera: further out and lower, so it does not cover the wizard
    glm::vec3 p0 = glm::mix(at(from + dir * (1.0f + 1.1f * down), 2.1f - 0.9f * down), staff + glm::vec3(0, 0.55f, 0), 0.35f * (1 - down)) + glm::vec3(0, 0.2f * k * (1 - down), 0);
    float full = tune("earth.boulder.size") + tune("earth.boulder.perEarth") * float(s.count(Element::Earth)) + tune("earth.boulder.charged");
    float grow = 0.28f + 0.72f * std::sqrt(k), size = full * grow, tremble = 0.035f * k;
    glm::vec3 shake(std::sin(time * 61) * tremble, std::sin(time * 73) * tremble, std::sin(time * 67) * tremble);
    float ready = k >= 1 ? 0.75f + 0.25f * std::sin(time * 11) : k * k * 0.65f;
    boulder(f, p0 + shake, {0.3f, 1, 0.2f}, time * (2 + 3 * k), size, s, ready);

    // Rocks circle in and stick to it
    int n = int(tune("earth.charge.chunks"));
    for (int i = 0; i < n; ++i) {
        float phase = std::fmod(time * (0.9f + 0.6f * k) + float(i) / float(n), 1.f), a = float(i) * 2.4f + time * 5;
        float r = (tune("earth.charge.orbit") + size) * (1 - phase * phase);
        glm::mat4 m = glm::translate(glm::mat4(1), p0 + glm::vec3(std::cos(a) * r, (1 - phase) * -1.6f, std::sin(a) * r));
        MeshInstance c;
        c.prim = prims.rock;
        c.model = glm::scale(glm::rotate(m, a * 2, {0.5f, 1, 0.3f}), glm::vec3((0.07f + 0.08f * std::fmod(float(i) * 0.37f, 1.f)) * smooth(0, 0.15f, phase)));
        c.tint = glm::vec4(0.43f, 0.32f, 0.23f, 1);
        f.meshes.push_back(c);
    }
    // The ground gives way and pebbles rise
    float cracks = tune("earth.charge.cracks") * (0.5f + 0.5f * k);
    fxDecal(f, from, cracks, float(actor) * 1.7f, 9, glm::vec4(0.2f + 0.8f * ready, 0.31f + 0.05f * float(actor), 0.25f + 0.75f * k, 0.95f), 0.058f);
    for (int i = count(tune("earth.charge.pebbles") * (0.3f + k), dt); i > 0; --i) {
        Chunk c;
        c.pos = at(from + dirFromAngle(rnd(0, 6.28f)) * rnd(0.6f, 1.4f), 0.08f);
        c.vel = {0, rnd(1.0f, 2.2f), 0};
        c.life = rnd(0.5f, 0.9f);
        c.size = rnd(0.035f, 0.075f);
        c.spin = rnd(2, 7);
        c.gravity = -0.5f;
        chunk(c);
    }
    for (int i = count(tune("earth.charge.dust") * (0.3f + k) * amount, dt); i > 0; --i) {
        vec2 d = dirFromAngle(rnd(0, 6.28f));
        Particle p; // drawn inwards
        p.pos = at(from + d * 1.7f, 0.2f);
        p.vel = at(-d * 2.2f, rnd(0.6f, 1.5f));
        p.color = {0.40f, 0.35f, 0.30f};
        p.life = 0.65f;
        p.size = 0.18f;
        p.endSize = 0.5f;
        p.shape = ShapeCloud;
        p.rotation = rnd(0, 6);
        p.additive = 0;
        p.alpha = 0.38f;
        p.lit = 1;
        add(p);
    }
    float& last = m_charge[actor];
    if (k >= 1 && last < 1) { // fully charged: one clear signal
        sound("earthReady", Sound::EarthReady, from);
        flash(p0, rockGlow(tune, s), 16, 6, 0.22f);
        ring(from, 1.5f, glm::vec3(1.8f, 1.05f, 0.4f), 0.35f);
        chips(p0, {0, 0}, 5, 3, 0.07f, 1);
    }
    last = k;
    light(f, p0 - glm::vec3(0, 0.25f, 0) + at(dir * (size + 0.25f), 0), rockGlow(tune, s), tune("earth.charge.power") * (0.12f + 0.88f * ready), tune("earth.charge.radius"), 1.1f, false);
    soundLoop("earthCharge", Sound::EarthCharge, actor * 8 + 1, from, 0.45f + 0.55f * k, 0.75f + 0.45f * k);
    if (ElementSet rest = without(s, Element::Earth); !rest.empty()) trail(p0, rest, dt * (0.3f + k), true);
}

void Fx::earthRelease(vec2 from, float facing, const ElementSet& s, float charge) {
    vec2 dir = dirFromAngle(facing);
    glm::vec3 p = at(from + dir * 1.0f, 1.3f);
    float k = 0.35f + 0.65f * charge;
    sound("earthCast", Sound::EarthCast, from, 0.55f + 0.45f * charge, 1.22f - 0.3f * charge);
    flash(p, rockGlow(tune, s), tune("earth.release.power") * k, 6, 0.14f);
    chips(p, dir, int(tune("earth.release.chips") * k), 6, 0.075f, 0.4f * charge);
    dust(from, int(tune("earth.release.dust") * k), 3.5f + 3 * charge, 0.55f + 0.4f * charge);
    Particle b; // burst at the staff
    b.pos = p;
    b.color = glm::vec3(2.4f, 1.5f, 0.8f) * flashScale;
    b.size = 0.5f + 0.6f * charge;
    b.endSize = b.size * 1.5f;
    b.life = 0.10f;
    b.shape = ShapeFlash;
    b.rotation = rnd(0, 6);
    b.additive = 0.9f;
    add(b);
    if (charge > 0.5f) mark(9, from, 1.3f * charge, 4, 0.4f);
    for (int i = 0; i < s.n; ++i)
        if (Element e = s.e[size_t(i)]; e != Element::Earth) scatter(e, p, dir, 7, 4, 0.28f, 0.4f);
}

void Fx::earthFly(SceneFrame& f, const ProjectileState& p, float charge, float dt) {
    m_tag = p.castSeq;
    glm::vec3 pos = at(p.pos, 1.0f);
    float speed = glm::length(p.vel);
    vec2 dir = speed > 0.01f ? p.vel / speed : vec2(1, 0);
    float size = tune("earth.boulder.size") + tune("earth.boulder.perEarth") * float(p.spell.count(Element::Earth)) + tune("earth.boulder.charged") * charge;
    boulder(f, pos, {p.vel.y, 0.15f, -p.vel.x}, time * tune("earth.fly.spin") * (0.7f + 0.6f * charge) + float(p.id), size, p.spell, 0.25f + 0.75f * charge);
    // Heavy dust trail and shed gravel
    for (int i = count(tune("earth.fly.dust") * (0.45f + 0.55f * charge), dt); i > 0; --i) {
        Particle q;
        q.pos = pos - at(dir * rnd(0.1f, 0.1f + speed * dt), 0) + glm::vec3(rnd(-1, 1), rnd(-1, 1), rnd(-1, 1)) * size * 0.55f;
        q.vel = at(dir * speed * 0.12f, rnd(-0.2f, 0.5f));
        q.color = glm::vec3(0.42f, 0.35f, 0.28f) * rnd(0.8f, 1.1f);
        q.life = rnd(0.35f, 0.75f);
        q.size = size * 0.75f;
        q.endSize = size * 1.25f;
        q.drag = 2;
        q.shape = ShapeCloud;
        q.rotation = rnd(0, 6);
        q.spin = rnd(-1, 1);
        q.additive = 0;
        q.alpha = 0.42f;
        q.lit = 1;
        add(q);
    }
    for (int i = count(tune("earth.fly.chips"), dt); i > 0; --i) {
        Chunk c;
        c.pos = pos + glm::vec3(rnd(-1, 1), rnd(-1, 0.5f), rnd(-1, 1)) * size * 0.8f;
        c.vel = at(dir * speed * rnd(0.3f, 0.6f), rnd(0, 2));
        c.size = rnd(0.04f, 0.085f);
        c.spin = rnd(6, 14);
        c.life = rnd(0.7f, 1.2f);
        c.gravity = 18;
        chunk(c);
    }
    // Speed lines on both sides
    vec2 side(-dir.y, dir.x);
    for (float w : {-1.f, 1.f}) {
        glm::vec3 a = pos + at(side * w * size * 0.75f, 0.1f);
        fxRibbon(f, a - at(dir * (0.9f + 1.7f * charge), 0), a, 0.05f + 0.05f * charge, 0, glm::vec4(1.0f, 0.72f, 0.45f, 0.35f + 0.25f * charge), 0, 0.2f);
    }
    light(f, pos + glm::vec3(0, 0.5f, 0), rockGlow(tune, p.spell), tune("earth.fly.power") * (0.35f + 0.65f * charge), tune("earth.fly.radius"), 1, false);
    soundLoop("earthFly", Sound::EarthFly, 1000 + p.id % 1000, p.pos, 0.6f + 0.4f * charge, 0.8f + 0.5f * charge);
    if (ElementSet rest = without(p.spell, Element::Earth); !rest.empty()) trail(pos, rest, dt, true);
}

void Fx::earthImpact(vec2 pos, vec2 dir, const ElementSet& s, float charge) {
    float k = 0.4f + 0.6f * charge, size = 0.75f + 0.12f * float(s.count(Element::Earth));
    glm::vec3 p = at(pos, 0.95f);
    // Rubble bursts forwards, a little bounces back
    chips(p, dir, int(tune("earth.impact.chips") * k), tune("earth.impact.speed") * (0.6f + 0.4f * k), 0.17f * size, 0.75f * charge);
    chips(p, -dir * 0.6f, int(tune("earth.impact.chips") * k * 0.4f), tune("earth.impact.speed") * 0.55f, 0.12f * size, 0.4f * charge);
    dust(pos, int(tune("earth.impact.dust") * k), 4 + 5 * charge, 0.75f + 0.55f * charge, 1.0f);
    for (int i = 0; i < int(9 * k); ++i) { // dust thrown along the hit
        Particle q;
        q.pos = p;
        q.vel = at(dir * rnd(2, 9) + dirFromAngle(rnd(0, 6.28f)) * 1.8f, rnd(0.5f, 3.5f)) * k;
        q.color = glm::vec3(0.46f, 0.39f, 0.32f) * rnd(0.8f, 1.1f);
        q.life = rnd(0.5f, 1.0f);
        q.size = 0.35f;
        q.endSize = 1.25f * size;
        q.drag = 3.5f;
        q.shape = ShapeCloud;
        q.rotation = rnd(0, 6);
        q.additive = 0;
        q.alpha = 0.6f;
        q.lit = 1;
        add(q);
    }
    Particle b;
    b.pos = p;
    b.color = glm::vec3(3.2f, 2.1f, 1.2f) * flashScale;
    b.size = 0.7f + 0.8f * charge;
    b.endSize = b.size * 1.35f;
    b.life = 0.085f;
    b.shape = ShapeFlash;
    b.rotation = rnd(0, 6);
    b.additive = 0.95f;
    add(b);
    flash(p, rockGlow(tune, s), tune("earth.impact.power") * k, tune("earth.impact.radius"), 0.20f);
    mark(9, pos, tune("earth.impact.cracks") * (0.45f + 0.55f * charge) * size, tune("earth.impact.crackLife") * k, charge);
    sound("earthImpact", Sound::EarthImpact, pos, 0.45f + 0.55f * charge, 1.3f - 0.38f * charge);
    sound("debris", Sound::Debris, pos, 0.4f + 0.6f * charge, 1.25f - 0.3f * charge);
    addTrauma(pos, 0.08f + 0.16f * charge);
    // Splash of the other elements, exactly as wide as their damage
    ElementSet rest = without(s, Element::Earth);
    if (!rest.empty() && m_gd) {
        glm::vec3 c{0};
        for (int i = 0; i < rest.n; ++i) {
            Element e = rest.e[size_t(i)];
            c += elementColor(e) / float(rest.n);
            if (e != Element::Fire) burst(e, pos, m_gd->rock.splashRadius, 0.6f);
            hitSound(e, pos, 0.8f);
            if (e == Element::Fire) {
                mark(8, pos, m_gd->rock.splashRadius * 0.8f, tune("fire.scorch.life"), 1);
                for (int j = 0; j < 14; ++j) {
                    Chunk q;
                    q.kind = Chunk::Flame;
                    vec2 d = dirFromAngle(rnd(0, 6.28f));
                    q.pos = p;
                    q.life = rnd(0.3f, 0.5f);
                    q.vel = at(d * m_gd->rock.splashRadius / q.life * rnd(0.4f, 0.9f), rnd(0.5f, 3));
                    q.size = rnd(0.25f, 0.45f);
                    chunk(q);
                }
            }
        }
        ring(pos, m_gd->rock.splashRadius, c * 1.6f, 0.35f);
        flash(p, c, 30 * k, 8, 0.25f);
    }
}

// ---------------------------------------------------------------- impact on wizards

Reaction Fx::reaction(const GameEvent& e) const {
    float damage = float(e.value) / 10;
    HitLevel l = e.flags & HitLethal ? HitLevel::Lethal : damage >= tune("impact.heavyFrom") ? HitLevel::Heavy : damage >= tune("impact.mediumFrom") ? HitLevel::Medium : HitLevel::Light;
    static constexpr const char* names[] = {"light", "medium", "heavy", "lethal"};
    std::string p = std::string("impact.") + names[int(l)] + ".";
    Reaction r{l, tune(p + "flash"), tune(p + "flinch"), tune(p + "stop"), tune(p + "trauma"), tune(p + "kick"), tune(p + "thump"), tune(p + "duck"), tune(p + "chips"), tune(p + "dust")};
    if (l != HitLevel::Lethal) { // the numbers stand for the beginning of a level. In between, a harder hit also looks and sounds harder
        const float medium = tune("impact.mediumFrom"), heavy = tune("impact.heavyFrom");
        const float k = l == HitLevel::Light ? damage / medium : l == HitLevel::Medium ? (damage - medium) / (heavy - medium) : std::min(1.f, (damage - heavy) / heavy);
        const std::string q = std::string("impact.") + names[int(l) + 1] + ".";
        auto more = [&](float& v, const char* what) { v = glm::mix(v, tune(q + what), k * 0.8f); };
        more(r.flash, "flash"), more(r.flinch, "flinch"), more(r.trauma, "trauma"), more(r.kick, "kick"), more(r.thump, "thump"), more(r.chips, "chips"), more(r.dust, "dust");
    }
    if ((e.flags & HitSustained) && l != HitLevel::Lethal) {
        float k = tune("impact.sustainedScale");
        for (float* v : {&r.flash, &r.flinch, &r.trauma, &r.kick, &r.thump, &r.duck, &r.chips, &r.dust}) *v *= k;
        r.stop = 0;
    }
    return r;
}

void Fx::addTrauma(vec2 pos, float a) {
    float full = tune("camera.near"), none = tune("camera.far");
    a *= 1 - smooth(full, none, glm::length(pos - focus));
    trauma = std::min(std::max(trauma, tune("camera.cap")), trauma + a * (1 - trauma)); // several hits at once add up less and less
}
void Fx::addKick(vec2 pos, vec2 dir, float a) {
    a *= 1 - smooth(tune("camera.near"), tune("camera.far"), glm::length(pos - focus));
    kickVel += at(dir, 0) * a * 14.f;
    if (float l = glm::length(kickVel); l > 9) kickVel *= 9 / l;
}

void Fx::hitEffects(const GameEvent& e, u8 me) {
    Reaction r = reaction(e);
    bool sustained = e.flags & HitSustained, mine = e.actor == me, byMe = e.other == me && !mine;
    m_tag = 0;
    hits.push_back({e.actor, e.other, e.pos2, r, e.elems, sustained});
    if (e.flags & HitLethal) killedBy[e.actor] = e.elems, m_blow[e.actor] = e.pos2;
    if (e.flags & HitCracked) { // the ice around them bursts
        scatter(Element::Ice, at(e.pos, 1), e.pos2, sustained ? 4 : 22, 6, 0.3f, 0.7f);
        if (!sustained) {
            flash(at(e.pos, 1.2f), elementColor(Element::Ice), 16, 6, 0.2f);
            sound("iceShatter", Sound::IceShatter, e.pos, 1.3f, 0.9f);
        }
    }

    glm::vec3 body = at(e.pos, 1.05f);
    vec2 dir = e.pos2;
    float share = 1 / float(std::max<int>(1, e.elems.n));
    for (int i = 0; i < e.elems.n; ++i) { // flies on along the direction of the hit
        Element el = e.elems.e[size_t(i)];
        int n = int(r.chips * share + 0.5f);
        if (el == Element::Earth) chips(body, dir, n, 3 + r.flinch * 0.5f, 0.11f, 0.2f);
        else if (el == Element::Fire) {
            for (int k = 0; k < n; ++k) {
                Chunk c;
                c.kind = Chunk::Flame;
                c.pos = body + glm::vec3(rnd(-0.3f, 0.3f), rnd(-0.5f, 0.4f), rnd(-0.3f, 0.3f));
                c.vel = at(dir * rnd(1.5f, 5.5f) + dirFromAngle(rnd(0, 6.28f)) * 1.3f, rnd(0.5f, 2.5f));
                c.life = rnd(0.22f, 0.45f);
                c.size = rnd(0.13f, 0.28f);
                chunk(c);
            }
            for (int k = 0; k < n; ++k) {
                Particle p;
                p.pos = body;
                p.vel = at(dir * rnd(3, 10) + dirFromAngle(rnd(0, 6.28f)) * 2.f, rnd(1, 5));
                p.color = {5, 1.7f, 0.3f};
                p.life = rnd(0.3f, 0.7f);
                p.size = 0.045f;
                p.endSize = 0.01f;
                p.stretch = 3;
                p.gravity = 5;
                p.drag = 1.5f;
                p.shape = ShapeSpark;
                p.additive = 1;
                add(p);
            }
        } else scatter(el, body, dir, n, 3.5f + r.flinch * 0.25f, 0.26f, 0.42f);
    }
    if (r.dust >= 1) dust(e.pos, int(r.dust), 2.5f + r.flinch * 0.25f, 0.6f);
    if (!sustained) flash(body, e.elems.empty() ? glm::vec3(1) : glm::mix(elementColor(e.elems.e[0]), glm::vec3(1), 0.4f), 6 + r.flash * 14, 5, 0.12f);

    // Our own pain and our own success are felt most
    float weight = mine ? 1.f : byMe ? 0.7f : 0.45f;
    addTrauma(e.pos, r.trauma * weight);
    addKick(e.pos, dir, r.kick * weight);
    for (int i = 0; i < e.elems.n; ++i)
        if (Element el = e.elems.e[size_t(i)]; el != Element::Earth && (i == 0 || el != e.elems.e[size_t(i - 1)])) hitSound(el, e.pos, sustained ? 0.55f : 1.f);
    if (!sustained || r.level == HitLevel::Lethal) sound("bodyHit", Sound::BodyHit, e.pos, 0.45f + 0.18f * float(r.level), 1.25f - 0.16f * float(r.level));
    if (r.thump > 0.2f) sound("thump", Sound::Thump, e.pos, r.thump * (mine || byMe ? 1.f : 0.6f), 1.15f - 0.1f * float(r.level));
    if (r.duck > 0) m_audio.duck(r.duck * (1 - smooth(tune("camera.near"), tune("camera.far"), glm::length(e.pos - focus))), tune("sound.duckRecover"));
    if (byMe) m_audio.play(Sound::HitConfirm, tune("sound.hitConfirm.volume") * (sustained ? 0.4f : 0.7f + 0.15f * float(r.level)), 1.12f - 0.1f * float(r.level) + rnd(-0.03f, 0.03f));
}

void Fx::deathByFire(vec2 pos, float progress, float dt) {
    if (progress >= 1) return;
    m_tag = 0;
    float y = glm::mix(0.2f, 1.6f, rnd());
    for (int i = count(tune("death.embers"), dt); i > 0; --i) {
        Particle p;
        p.pos = at(pos + dirFromAngle(rnd(0, 6.28f)) * rnd(0, 0.5f), y * rnd(0.3f, 1.f));
        p.vel = {rnd(-0.7f, 0.7f), rnd(1.2f, 3.6f), rnd(-0.7f, 0.7f)};
        p.color = glm::vec3(4.5f, 1.3f, 0.2f);
        p.life = rnd(0.6f, 1.5f);
        p.size = rnd(0.03f, 0.07f);
        p.endSize = 0.01f;
        p.drag = 0.8f;
        p.shape = ShapeSpark;
        p.additive = 1;
        add(p);
    }
    for (int i = count(14 * amount, dt); i > 0; --i) smoke(at(pos, 0.7f), {0.12f, 0.11f, 0.12f}, 1, 1.2f, 0.7f, 1.2f, 0.4f);
}

void Fx::deathDust(vec2 pos, Element by, float progress, float dt) {
    if (progress >= 1 || by == Element::None || by == Element::Earth) return;
    m_tag = 0;
    for (int i = count(tune("death.embers") * 0.6f, dt); i > 0; --i) emit(by, at(pos + dirFromAngle(rnd(0, 6.28f)) * rnd(0, 0.5f), rnd(0.2f, 1.6f)), {rnd(-0.6f, 0.6f), rnd(0.8f, 2.6f), rnd(-0.6f, 0.6f)}, 0.24f, rnd(0.5f, 0.9f));
}

} // namespace wz
