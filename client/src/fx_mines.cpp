// Mines: what they look like while they wait, and how they go off. Every kind has its own shape, movement and blast, so that
// it can be told apart without its colour.
#include "fx.hpp"
#include "ground.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace wz {

static float smooth(float a, float b, float x) {
    x = glm::clamp((x - a) / (b - a), 0.f, 1.f);
    return x * x * (3 - 2 * x);
}
static const char* key(Element e) {
    switch (e) {
    case Element::Fire: return "mines.fire.";
    case Element::Water: return "mines.water.";
    case Element::Cold: return "mines.cold.";
    case Element::Lightning: return "mines.lightning.";
    case Element::Steam: return "mines.steam.";
    case Element::Life: return "mines.life.";
    default: return "mines.arcane.";
    }
}
static vec2 spoke(int i, int n, float turn = 0) { return dirFromAngle(2 * kPi * float(i) / float(n) + turn); }

// ---------------------------------------------------------------- waiting

void Fx::mine(SceneFrame& f, const StructureState& s, float grow, float dt) {
    const Element type = mineElement(s.spell);
    const bool life = s.spell.has(Element::Life);
    const float trigger = m_gd ? m_gd->mineType(s.spell).triggerRadius : 0.95f;
    const bool armed = m_gd && s.age > m_gd->mines.armTime;
    const float phase = float(s.id), pulse = 0.5f + 0.5f * std::sin(time * 6 + phase), hum = armed ? 0.5f + 0.7f * pulse : 0.05f;
    const glm::vec3 color = lightColor(type), base = lightColor(life ? Element::Life : Element::Arcane);
    const vec2 pos = s.box.pos;
    float symbol = 1.2f;
    auto piece = [&](uint32_t prim, glm::vec3 p, glm::vec3 axis, float tilt, glm::vec3 size, glm::vec3 tint, glm::vec3 glow, uint32_t flags = 0, float param = 0) {
        MeshInstance m;
        m.prim = prim;
        m.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1), p), tilt, axis), size * grow);
        m.tint = glm::vec4(tint, 1);
        m.glow = glow;
        m.flags = flags;
        m.param = param;
        f.meshes.push_back(m);
    };
    auto leaning = [](vec2 d) { return at(vec2(d.y, -d.x), 0); }; // axis for something that leans along d
    switch (type) {
    case Element::Fire: { // a split lava stone, its two halves pushed apart by the flame in it
        const float open = armed ? 0.10f + 0.03f * pulse : 0.02f;
        for (int i = 0; i < 2; ++i) {
            vec2 d = dirFromAngle(phase + kPi * float(i));
            piece(prims.rock, at(pos + d * (0.21f + open), 0.16f), leaning(d), -0.35f, {0.30f, 0.30f, 0.42f}, {0.20f, 0.12f, 0.10f}, {}, MeshFissure, armed ? 0.8f + 0.5f * pulse : 0.15f);
        }
        for (int i = 0; i < 5; ++i) piece(prims.rock, at(pos + spoke(i, 5, phase) * 0.52f, 0.06f), {0, 1, 0}, float(i) * 1.7f, glm::vec3(0.11f), {0.17f, 0.11f, 0.10f}, {}, MeshFissure, armed ? 0.7f : 0.1f);
        fxDecal(f, pos, 0.75f, phase, 9, glm::vec4(armed ? 0.55f + 0.35f * pulse : 0.1f, 0.4f, grow, 0.9f), 0.068f);
        if (armed) flame(f, at(pos, 0.34f), 0.34f, dt);
        symbol = 1.5f;
        break;
    }
    case Element::Water: { // a heavy bubble that swells and sinks over its pool, with a smaller one inside
        fxDecal(f, pos, 0.95f, phase, 13, glm::vec4(0, 0, 1, 0.9f * grow), 0.07f);
        const float swell = 0.42f + 0.07f * std::sin(time * 4 + phase), y = 0.50f + 0.05f * std::sin(time * 2 + phase);
        piece(prims.blob, at(pos, y), {0, 1, 0}, time * 0.4f, {swell, 0.86f - swell, swell}, {0.05f, 0.22f, 0.85f}, color * hum * 0.35f);
        for (int i = 0; i < 4; ++i) { // drops on their way around it
            const float a = time * 2.2f + float(i) * 1.571f + phase;
            piece(prims.blob, at(pos + dirFromAngle(a) * 0.60f, 0.30f + 0.16f * std::sin(time * 3 + float(i) * 2)), {0, 1, 0}, 0, glm::vec3(0.08f + 0.02f * float(i % 2)), {0.10f, 0.40f, 1.1f}, color * hum * 0.5f);
        }
        if (armed && count(8, dt)) emit(Element::Water, at(pos, 0.85f), at(dirFromAngle(rnd(0, 6.28f)) * 0.9f, 2.4f), 0.17f, 0.55f);
        symbol = 1.45f;
        break;
    }
    case Element::Cold: // a frozen star that stands still on its patch of frost
        fxDecal(f, pos, 0.95f, phase, 15, glm::vec4(0.95f, 0.3f, grow, 0.9f), 0.07f);
        for (int i = 0; i < 8; ++i) {
            const bool large = i % 2 == 0;
            crystal(f, at(pos, 0.05f), glm::normalize(at(spoke(i, 8, phase), large ? 0.30f : 0.9f)), (large ? 0.86f : 0.58f) * grow, large ? 1.0f : 0.8f, glm::vec3(0.05f, 0.2f, 0.3f) * (0.4f + hum), phase + float(i));
        }
        crystal(f, at(pos, 0), {0, 1, 0}, 1.1f * grow, 1.25f, glm::vec3(0.05f, 0.2f, 0.3f) * (0.4f + hum), phase);
        if (armed && count(7, dt)) emit(Element::Cold, at(pos + dirFromAngle(rnd(0, 6.28f)) * 0.6f, 0.15f), {0, 0.25f, 0}, 0.34f, 0.9f);
        symbol = 1.55f;
        break;
    case Element::Lightning: { // a coil that hovers high in three turning rings and feels for the ground
        const float y = 1.05f + 0.10f * std::sin(time * 5 + phase);
        for (float up : {0.f, kPi}) piece(prims.crystal, at(pos, y), at(dirFromAngle(time * 4), 0), up, {0.95f, 0.52f, 0.95f}, color, color * (armed ? 1.4f : 0.1f));
        for (int k = 0; k < 3; ++k) {
            const float spin = time * (1.6f + 0.5f * float(k)) * (k % 2 ? -1.f : 1.f) + phase, r = (0.42f - 0.09f * float(k)) * grow;
            const glm::vec3 axis = glm::normalize(glm::vec3(std::cos(spin) * 0.5f, 1, std::sin(spin) * 0.5f)), u = glm::normalize(glm::cross(axis, glm::vec3(0, 0, 1))), v = glm::cross(axis, u), c = at(pos, y + 0.20f * float(k - 1));
            glm::vec3 last = c + u * r;
            for (int i = 1; i <= 14; ++i) {
                const float a = 2 * kPi * float(i) / 14;
                const glm::vec3 p = c + (u * std::cos(a) + v * std::sin(a)) * r;
                fxRibbon(f, last, p, 0.045f, 0, glm::vec4(color * (armed ? 2.0f : 0.5f), 0.95f), 0, 0.1f);
                last = p;
            }
        }
        piece(prims.rock, at(pos, 0.02f), {0, 1, 0}, phase, {0.26f, 0.09f, 0.26f}, {0.10f, 0.11f, 0.17f}, {}, MeshMetal);
        if (armed) {
            const uint32_t step = uint32_t(time * 9) + uint32_t(s.id) * 7u;
            arc(f, at(pos, y), at(pos, 0.1f), elementColor(type), 0.045f, step * 17, 0.9f, false);
            for (uint32_t i = 0; i < 2; ++i) arc(f, at(pos, y), at(pos + dirFromAngle(float((step * 5 + i * 11) % 19) * 0.33f) * trigger * 0.9f, 0.08f), elementColor(type), 0.035f, step * 13 + i, 0.8f, false);
        }
        symbol = 1.95f;
        break;
    }
    case Element::Steam: { // an iron vent. Pressure builds up under its lid until it lets some of it out
        const float beat = std::fmod(time * 0.8f + phase * 0.37f, 1.f), lift = armed ? 0.10f * smooth(0.55f, 0.9f, beat) * (1 - smooth(0.94f, 1, beat)) + 0.012f * std::sin(time * 45) * smooth(0.4f, 0.9f, beat) : 0;
        const glm::vec3 iron{0.13f, 0.125f, 0.13f};
        for (int i = 0; i < 6; ++i) {
            const vec2 d = spoke(i, 6, phase);
            piece(prims.rock, at(pos + d * 0.42f, 0.12f), leaning(d), 0.45f, {0.20f, 0.26f, 0.20f}, iron, {}, MeshMetal);
        }
        piece(prims.rock, at(pos, 0.34f + lift), {0, 1, 0}, phase, {0.36f, 0.10f, 0.36f}, iron * 1.5f, glm::vec3(0.9f, 0.32f, 0.10f) * (armed ? 0.10f + 0.55f * beat : 0.f), MeshMetal);
        piece(prims.rock, at(pos, 0.45f + lift), {0, 1, 0}, phase, glm::vec3(0.10f), iron * 2.f, {}, MeshMetal);
        fxRing(f, pos, 0.30f, 0.46f, 3, glm::vec4(1.7f, 0.62f, 0.18f, armed ? 0.25f + 0.6f * beat : 0.1f), 0.072f);
        if (count(armed ? (beat > 0.92f ? 34.f : 3.f) : 1.f, dt)) {
            const vec2 d = dirFromAngle(rnd(0, 6.28f));
            emit(Element::Steam, at(pos + d * 0.36f, 0.32f), at(d * rnd(0.6f, 1.6f), rnd(0.8f, 1.6f)), 0.20f, 0.6f);
        }
        symbol = 1.35f;
        break;
    }
    case Element::Life: // a flower: two rows of petals that open when it is ready
        for (int i = 0; i < 12; ++i) {
            const bool inner = i >= 6;
            const vec2 d = spoke(i, 6, time * 0.3f + phase + (inner ? 0.52f : 0.f));
            const float open = armed ? (inner ? -0.62f : -1.12f) - 0.12f * pulse : -0.12f;
            piece(prims.crystal, at(pos + d * 0.13f, inner ? 0.30f : 0.22f), leaning(d), open, inner ? glm::vec3(0.75f, 0.50f, 0.36f) : glm::vec3(1.0f, 0.78f, 0.42f), inner ? glm::vec3(0.75f, 1.05f, 0.35f) : color, (inner ? glm::vec3(0.5f, 0.9f, 0.2f) : color) * hum * 0.7f);
        }
        piece(prims.blob, at(pos, 0.36f), {0, 1, 0}, 0, glm::vec3(0.15f), {1.0f, 0.85f, 0.25f}, glm::vec3(1.2f, 0.9f, 0.2f) * hum);
        if (armed && count(6, dt)) emit(Element::Life, at(pos + dirFromAngle(rnd(0, 6.28f)) * 0.35f, 0.35f), {0, 1.3f, 0}, 0.24f, 0.9f);
        break;
    default: // Arcane: a floating heart with splinters around it, and a turning circle of signs
        piece(prims.crystal, at(pos, 0.42f + 0.06f * std::sin(time * 3 + phase)), {0, 1, 0}, time, {1.05f, 0.80f, 1.05f}, color, color * hum * 1.3f);
        piece(prims.crystal, at(pos, 0.42f + 0.06f * std::sin(time * 3 + phase)), {1, 0, 0}, kPi, {1.05f, 0.42f, 1.05f}, color, color * hum * 1.3f);
        for (int i = 0; i < 5; ++i) {
            const float turn = time * 1.7f + float(i) * 1.257f + phase;
            const vec2 d = dirFromAngle(turn);
            piece(prims.crystal, at(pos + d * (armed ? 0.44f : 0.28f), 0.30f + 0.16f * std::sin(time * 2.4f + float(i) * 2.5f)), leaning(d), 0.5f, {0.62f, 0.36f + 0.05f * float(i % 3), 0.62f}, color, color * hum);
        }
        if (armed) { // stands upright and looks at whoever comes
            const float spin = time * 1.1f + phase;
            const glm::vec3 x = at(dirFromAngle(spin), 0) * 0.62f, y{0, 0.62f, 0}, c = at(pos, 0.62f);
            fxQuad(f, c - x - y, c + x - y, c + x + y, c - x + y, 10, {-1, -1}, {1, 1}, glm::vec4(color * 2.6f, 0.55f + 0.3f * pulse));
            if (count(6, dt)) emit(Element::Arcane, at(pos + dirFromAngle(rnd(0, 6.28f)) * 0.5f, 0.2f), {0, 1.2f, 0}, 0.26f, 0.6f);
        }
        symbol = 1.45f;
        break;
    }
    // The rune shows Arcane or Life, the ring where it goes off
    fxDecal(f, pos, 0.80f, time * 0.15f + phase, 10, glm::vec4(base * 1.6f, armed ? 0.75f : 0.2f), 0.075f);
    if (armed) fxRing(f, pos, trigger * 0.94f, trigger, 4, glm::vec4(color * 1.3f, 0.42f + 0.10f * pulse), 0.07f);
    ParticleInstance p; // symbol, so the element is readable without its colour
    p.pos = at(pos, symbol);
    p.size = armed ? 0.24f : 0.16f;
    p.shape = uint32_t(type);
    p.color = glm::vec4(elementColor(type) * 1.9f, armed ? 1.f : 0.4f);
    p.additive = 0.3f;
    f.particles.push_back(p);
}

// ---------------------------------------------------------------- going off

// Seconds at which the stages of a blast come: the flash and the bang, then what is thrown up, what follows, and what hangs in the air
static constexpr float kStages[] = {0, 0.07f, 0.16f, 0.30f, 0.48f, 0.70f};
static constexpr float kBlastLife = 1.1f;

void Fx::mineBlast(vec2 pos, const ElementSet& s, float radius) {
    float share = 1;
    for (const Blast& b : m_blasts)
        if (b.age < 0.2f && glm::length(b.pos - pos) < 6) share *= tune("mines.together");
    m_blasts.push_back({mineElement(s), s.has(Element::Life), pos, radius, std::max(share, 0.15f), 0, 1});
    blastStage(m_blasts.back(), 0);
}

void Fx::stepBlasts(float dt) {
    for (size_t i = 0; i < m_blasts.size(); ++i) {
        m_blasts[i].age += dt;
        while (m_blasts[i].stage < int(std::size(kStages)) && m_blasts[i].age >= kStages[m_blasts[i].stage]) {
            const Blast b = m_blasts[i];
            ++m_blasts[i].stage;
            blastStage(b, b.stage);
        }
    }
    std::erase_if(m_blasts, [](const Blast& b) { return b.age > kBlastLife; });
}

void Fx::blastStage(const Blast& b, int stage) {
    const std::string k = key(b.type);
    const vec2 pos = b.pos;
    const float r = b.radius, high = tune(k + "height"), pieces = tune(k + "pieces");
    const glm::vec3 color = lightColor(b.type), c = at(pos, 0.6f);
    auto n = [&](float x) { return std::max(1, int(x * pieces * (0.4f + 0.6f * amount) * (0.5f + 0.5f * b.share))); };
    auto around = [&](float from, float to) { return pos + dirFromAngle(rnd(0, 6.28f)) * rnd(from, to); };
    auto up = [&](Element e, int many, float wide, float lo, float hi, float size, float life) { // thrown up, falling back outwards
        for (int i = 0; i < many; ++i) emit(e, at(around(0, 0.35f), 0.3f), at(dirFromAngle(rnd(0, 6.28f)) * rnd(0.2f, 1.f) * wide, rnd(lo, hi)), size * rnd(0.7f, 1.3f), life * rnd(0.8f, 1.2f));
    };
    auto lumps = [&](int many, float speed, float size, float heat) { // whole stones that fly far
        for (int i = 0; i < many; ++i) {
            Chunk q;
            const vec2 d = spoke(i, many, rnd(0, 0.8f));
            q.pos = at(pos + d * 0.3f, 0.4f);
            q.vel = at(d * speed * rnd(0.55f, 1.f), speed * rnd(0.8f, 1.35f));
            q.size = size * rnd(0.6f, 1.3f);
            q.spin = rnd(5, 14);
            q.life = rnd(1.3f, 2.2f);
            q.gravity = 21;
            q.color = {0.24f, 0.18f, 0.15f};
            q.heat = heat;
            chunk(q);
        }
    };
    if (stage == 0) { // what all have in common
        flash(at(pos, 1.2f), color, tune(k + "light") * b.share, 6 + r * 2.2f, 0.32f);
        areaSound(b.type, pos);
        if (const float thump = tune(k + "thump") * b.share; thump > 0) {
            sound("thump", Sound::Thump, pos, thump);
            m_audio.duck(0.5f * thump, tune("sound.duckRecover"));
        }
        if (const float t = tune(k + "trauma") * b.share; t > 0) {
            addTrauma(pos, t);
            if (const float far = glm::length(focus - pos); far > 0.3f) addKick(pos, (focus - pos) / far, t * 0.7f);
        }
        if (b.life && b.type != Element::Life) burst(Element::Life, pos, r, 0.7f);
    }
    switch (b.type) {
    case Element::Fire: // a fireball that rolls up into a cloud of smoke, and glowing lumps far around
        if (stage == 0) {
            burst(Element::Fire, pos, r, 1.3f);
            for (int i = 0; i < n(20); ++i) { // the ball itself
                Chunk q;
                q.kind = Chunk::Flame;
                q.pos = at(around(0, 0.5f), rnd(0.2f, 0.9f));
                q.vel = at(dirFromAngle(rnd(0, 6.28f)) * rnd(0.5f, 3.5f), rnd(1.5f, high));
                q.life = rnd(0.32f, 0.62f);
                q.size = rnd(0.45f, 0.85f);
                q.spin = rnd(-5, 5);
                q.drag = 2.4f;
                chunk(q);
            }
            lumps(n(8), 7.5f, 0.15f, 2.2f);
            for (int i = 0; i < n(26); ++i) ember(c, dirFromAngle(rnd(0, 6.28f)), 13);
            mark(9, pos, r * 0.9f, 4.5f, 1);
            sound("blast", Sound::Blast, pos, 1.25f * b.share, 0.85f);
            sound("meteorHit", Sound::MeteorHit, pos, 0.6f * b.share, 1.15f);
        } else if (stage == 1) {
            up(Element::Fire, n(12), 1.2f, 3, high * 1.2f, 0.75f, 0.5f);
            dust(pos, n(12), r * 3.4f, 0.8f);
        } else if (stage <= 4) smoke(at(pos, 0.9f + 0.7f * float(stage)), glm::vec3(stage == 2 ? 0.30f : 0.13f, stage == 2 ? 0.13f : 0.11f, 0.10f), n(4), 1.6f, 1.5f, 1.2f, 0.5f);
        break;
    case Element::Water: // a geyser, a wave that runs out along the ground, and rain
        if (stage == 0) {
            burst(Element::Water, pos, r, 1.1f);
            sound("splash", Sound::Splash, pos, 1.3f * b.share, 0.8f);
            for (float d : {0.f, 0.5f}) ripple(pos + vec2(d, 0), 1.2f);
        }
        if (stage <= 2) up(Element::Water, n(13), 1.4f + 0.7f * float(stage), high * 0.8f, high * 1.75f, 0.40f, 1.3f);
        if (stage == 1) for (int i = 0; i < n(16); ++i) emit(Element::Water, at(pos + spoke(i, 16) * r * 0.45f, 0.3f), at(spoke(i, 16) * r * 2.2f, rnd(3, 5)), 0.36f, 0.6f);
        if (stage >= 3) { // comes down again, all over the wet ground
            for (int i = 0; i < n(16); ++i) emit(Element::Water, at(pos + dirFromAngle(rnd(0, 6.28f)) * r * std::sqrt(rnd()), rnd(4, 6)), {0, rnd(-6, -3), 0}, 0.24f, 0.8f);
            if (stage == 4) sound("waterHit", Sound::WaterHit, pos, 0.7f * b.share, 0.8f);
        }
        break;
    case Element::Cold: { // ring after ring of ice shoots out of the ground. Low in the middle, so whoever is frozen stays visible
        if (stage == 0) {
            burst(Element::Cold, pos, r, 1.2f);
            sound("freeze", Sound::FreezeSolid, pos, 0.8f * b.share, 0.85f);
            sound("iceShatter", Sound::IceShatter, pos, 1.1f * b.share, 0.7f);
            for (int ring = 0; ring < 3; ++ring) {
                const int many = 5 + ring * 4;
                const float far = r * (0.50f + 0.23f * float(ring));
                for (int i = 0; i < many; ++i) {
                    const vec2 d = spoke(i, many, float(ring) * 0.35f + rnd(-0.1f, 0.1f));
                    spike(true, pos + d * far, d * 1.5f, high * (0.26f + 0.30f * float(ring)) * rnd(0.75f, 1.15f), rnd(1.0f, 1.35f), 0.05f * float(ring));
                }
            }
        } else if (stage == 1) scatter(Element::Ice, at(pos, 0.7f), {0, 0}, n(26), 8.5f, 0.34f, 0.7f);
        else if (stage <= 3) for (int i = 0; i < n(8); ++i) emit(Element::Cold, at(around(0.4f, r), rnd(0.2f, 0.7f)), {0, rnd(0.3f, 1), 0}, 0.75f, 0.9f);
        break;
    }
    case Element::Lightning: // out of the sky, along the ground, and it crackles on for a moment
        if (stage <= 1) {
            for (int i = 0; i < 3 - stage; ++i) strike(at(around(0.4f, 1.8f), high), at(around(0, 0.2f), 0.1f), color, 0.19f - 0.05f * float(stage), 0.03f * float(i));
        }
        if (stage == 0) {
            column(pos, 0.9f, high, {1.0f, 1.1f, 2.0f}, 0.26f);
            scatter(Element::Lightning, c, {0, 0}, n(34), 10, 0.42f, 0.55f);
            groundMark(Element::Lightning, pos, 2.6f);
            mark(8, pos, 1.5f, 5, 0.9f);
            warp(at(pos, 1), 3.2f, 0.26f, 0.35f);
            chips(c, {0, 0}, n(10), 7, 0.10f, 0.6f);
            sound("thunderbolt", Sound::LightningCast, pos, 0.8f * b.share, 0.75f);
            sound("blast", Sound::Blast, pos, 0.6f * b.share, 1.3f);
        }
        if (stage >= 1 && stage <= 4)
            for (int i = 0, many = std::max(1, n(7) - stage); i < many; ++i) { // it runs out
                const vec2 d = spoke(i, many, float(stage) * 0.7f + rnd(0, 0.4f)), far = pos + d * (0.9f + 0.55f * float(stage)) * rnd(0.8f, 1.1f);
                if (hole(far) > 0) strike(at(pos + d * (0.3f + 0.35f * float(stage)), 0.25f), at(far, 0.12f), color, 0.065f - 0.008f * float(stage), rnd(0, 0.05f));
            }
        break;
    case Element::Steam: // the lid flies off, a jet shoots up, and a cloud rolls over the ground
        if (stage == 0) {
            burst(Element::Steam, pos, r, 1.2f);
            lumps(n(9), 6.5f, 0.13f, 0.7f);
            mark(9, pos, r * 0.75f, 4, 0.5f);
            sound("blast", Sound::Blast, pos, 0.8f * b.share, 0.7f);
            sound("debris", Sound::Debris, pos, 0.8f * b.share);
        }
        if (stage <= 3)
            for (int i = 0; i < n(11); ++i) { // the jet: fast, and it opens at the top
                Particle p;
                p.shape = ShapeCloud;
                p.pos = at(around(0, 0.25f), 0.3f);
                p.vel = at(dirFromAngle(rnd(0, 6.28f)) * rnd(0.1f, 1.5f), high * rnd(1.4f, 2.9f));
                p.color = glm::mix(glm::vec3(0.78f, 0.80f, 0.84f), glm::vec3(1.1f, 0.68f, 0.42f), stage == 0 ? 0.7f : 0.25f * rnd());
                p.life = rnd(0.5f, 0.95f);
                p.size = 0.32f;
                p.endSize = rnd(1.1f, 1.9f);
                p.drag = 3.4f;
                p.alpha = 0.6f;
                p.additive = 0.05f;
                p.lit = 0.8f;
                p.rotation = rnd(0, 6);
                p.spin = rnd(-1, 1);
                add(p);
            }
        if (stage == 1 || stage == 2)
            for (int i = 0; i < n(14); ++i) emit(Element::Steam, at(pos + spoke(i, 14) * 0.5f, 0.35f), at(spoke(i, 14, rnd(0, 0.3f)) * r * 3.2f, 0.3f), 0.62f, 0.8f);
        break;
    case Element::Life: // the flower throws its petals, and a soft wave goes out
        if (stage == 0) {
            burst(Element::Life, pos, r, 0.8f);
            column(pos, 0.8f, high, {0.35f, 1.3f, 0.35f}, 0.7f);
            for (int i = 0; i < n(26); ++i) {
                Chunk q;
                const vec2 d = spoke(i, 13, rnd(0, 0.4f));
                q.kind = Chunk::Leaf;
                q.pos = at(pos + d * 0.25f, 0.5f);
                q.vel = at(d * rnd(2.5f, 6.5f), rnd(3, 6.5f));
                q.color = i % 3 ? glm::vec3(1.25f, 0.85f, 0.95f) : glm::vec3(1.2f, 1.05f, 0.35f); // blossom, not leaves
                q.size = rnd(0.16f, 0.27f);
                q.life = rnd(1.0f, 1.7f);
                q.gravity = 4.5f;
                q.drag = 1.7f;
                q.spin = rnd(-6, 6);
                chunk(q);
            }
            sound("sanctuary", Sound::Heal, pos, 0.8f * b.share, 1.1f);
        } else if (stage == 2) for (int i = 0; i < n(14); ++i) emit(Element::Life, at(around(0.3f, r * 0.9f), 0.15f), {0, rnd(1.2f, 2.4f), 0}, 0.28f, 0.9f);
        break;
    default: // Arcane: pulls everything in for a blink, then tears the air apart
        if (stage == 0) {
            warp(at(pos, 0.9f), r * 1.5f, -0.45f, 0.10f);
            for (int i = 0; i < n(28); ++i) {
                const vec2 d = spoke(i, 28, rnd(0, 0.2f));
                emit(Element::Arcane, at(pos + d * r, rnd(0.2f, 1.6f)), at(d * -r / 0.09f, 0), 0.42f, 0.10f);
            }
        } else if (stage == 1) {
            burst(Element::Arcane, pos, r, 1.6f);
            column(pos, 1.5f, high, {1.7f, 0.18f, 1.25f}, 0.5f);
            warp(at(pos, 0.9f), r * 1.9f, 0.42f, 0.45f);
            flash(at(pos, 1.6f), {0.95f, 0.10f, 0.62f}, tune(k + "light") * 0.8f * b.share, 12, 0.35f);
            chips(c, {0, 0}, n(14), 9, 0.12f, 0);
            for (int i = 0; i < 9; ++i) strike(c, at(pos + spoke(i, 9, rnd(0, 0.4f)) * r * 0.96f, 0.2f), {0.9f, 0.06f, 0.55f}, 0.09f, rnd(0, 0.04f));
            mark(9, pos, r * 0.7f, 3.5f, 0);
            dust(pos, n(8), r * 3, 0.7f);
            sound("blast", Sound::Blast, pos, 1.1f * b.share, 0.75f);
            sound("vortex", Sound::TeleportIn, pos, 0.7f * b.share, 0.6f);
        } else if (stage <= 4) up(Element::Arcane, n(9), 1.8f, 2, 5, 0.42f, 0.8f); // signs drift away
        break;
    }
}

// What a blast is while it spreads: a wave with a front that stops exactly where the damage stops
void Fx::drawBlasts(SceneFrame& f) const {
    for (const Blast& b : m_blasts) {
        if (b.type == Element::Water) { // the jet stands for a moment, then it sinks back
            const float h = tune("mines.water.height") * smooth(0, 0.14f, b.age) * (1 - smooth(0.42f, 0.95f, b.age)), out = 1 - smooth(0.6f, 0.95f, b.age);
            if (h > 0.2f)
                for (int i = 0; i < 5; ++i) {
                    const vec2 side = spoke(i, 10) * (i ? 0.75f : 0.95f), lean = spoke(i, 5, 0.4f) * (i ? 0.55f : 0.f);
                    const float u = float(2 * (i + int(b.pos.x * 7) % 9 + 9)), top = h * (i ? 0.72f : 1.f);
                    fxQuad(f, at(b.pos - side, 0.05f), at(b.pos + lean - side * 1.5f, top), at(b.pos + lean + side * 1.5f, top), at(b.pos + side, 0.05f), 14, {u + 0.04f, -1}, {u + 0.99f, 1}, glm::vec4(1.1f, 1.1f, 1.1f, 0.95f * out));
                }
        }
        const bool arcane = b.type == Element::Arcane, bolt = b.type == Element::Lightning;
        const float reach = bolt ? 2.6f : b.radius, late = arcane ? kStages[1] : 0.f, t = (b.age - late) / (b.type == Element::Life ? 0.6f : 0.36f);
        if (t < 0 || t >= 1) continue;
        const float front = std::max(0.1f, reach * (1 - (1 - t) * (1 - t))), out = 1 - t * t;
        const glm::vec3 color = lightColor(b.type);
        fxRing(f, b.pos, front * 0.4f, front, 19, glm::vec4(color * 1.9f, 0.95f * out), 0.08f);
        // An upright part gives it height. top: how far the upper edge leans in
        auto wall = [&](float height, float top, float pattern, glm::vec4 c, bool byHeight) {
            constexpr int n = 28;
            for (int i = 0; i < n; ++i) {
                const float a0 = 2 * kPi * float(i) / n, a1 = 2 * kPi * float(i + 1) / n;
                const vec2 d0 = dirFromAngle(a0), d1 = dirFromAngle(a1);
                if (hole(b.pos + d0 * front) < 0) continue;
                fxQuad(f, at(b.pos + d0 * front, 0.05f), at(b.pos + d1 * front, 0.05f), at(b.pos + d1 * front * top, height), at(b.pos + d0 * front * top, height), pattern, {a0, byHeight ? 0.f : 1.f}, {a1, byHeight ? height : 0.f}, c);
            }
        };
        switch (b.type) {
        case Element::Water: wall(1.5f * (1 - t) + 0.15f, 1.12f, 20, glm::vec4(0.05f, 0.26f, 1.05f, 0.95f * out), true); break;
        case Element::Cold: wall(1.1f * (1 - t) + 0.2f, 0.9f, 21, glm::vec4(0.75f, 0.95f, 1.1f, 0.8f * out), true); break;
        case Element::Life: wall(0.8f, 0.92f, 19, glm::vec4(0.35f, 1.5f, 0.40f, 0.45f * out), false); break;
        case Element::Steam: break; // the cloud says it all
        default: wall((arcane ? 2.6f : 1.7f) * (0.4f + 0.6f * t), 0.55f, 19, glm::vec4(color * (arcane ? 2.4f : 1.8f), 0.6f * out), false); break;
        }
    }
}

} // namespace wz
