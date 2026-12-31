#include "fx.hpp"
#include "ground.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace wz {

glm::vec3 elementColor(Element e) {
    switch (e) {
    case Element::Water: return {0.10f, 0.38f, 1.0f};
    case Element::Life: return {0.18f, 0.95f, 0.22f};
    case Element::Shield: return {1.0f, 0.72f, 0.12f};
    case Element::Cold: return {0.50f, 0.90f, 1.0f};
    case Element::Lightning: return {0.42f, 0.56f, 1.0f};
    case Element::Arcane: return {0.50f, 0.012f, 0.30f};
    case Element::Earth: return {0.62f, 0.36f, 0.14f};
    case Element::Fire: return {1.0f, 0.22f, 0.01f};
    case Element::Steam: return {0.72f, 0.76f, 0.82f};
    case Element::Ice: return {0.05f, 0.75f, 0.80f};
    default: return {1, 1, 1};
    }
}

// Mixed spells: the element with the most striking end decides.
Element deathElement(const ElementSet& s) {
    for (Element e : {Element::Earth, Element::Ice, Element::Lightning, Element::Arcane, Element::Fire, Element::Cold, Element::Steam, Element::Water})
        if (s.has(e)) return e;
    return Element::None;
}

static glm::vec3 mainColor(const ElementSet& s) {
    glm::vec3 c{0};
    float n = 0;
    for (int i = 0; i < s.n; ++i)
        if (s.e[size_t(i)] != Element::Shield || s.n == 1) {
            c += elementColor(s.e[size_t(i)]);
            ++n;
        }
    return n > 0 ? c / n : elementColor(Element::Shield);
}

// ---------------------------------------------------------------- geometry helpers

void fxQuad(SceneFrame& f, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, float pattern, glm::vec2 uvA, glm::vec2 uvC, glm::vec4 color) {
    FxVertex va{a, pattern, uvA, color}, vb{b, pattern, {uvC.x, uvA.y}, color}, vc{c, pattern, uvC, color}, vd{d, pattern, {uvA.x, uvC.y}, color};
    f.fx.insert(f.fx.end(), {va, vb, vc, va, vc, vd});
}
void fxRibbon(SceneFrame& f, glm::vec3 a, glm::vec3 b, float width, float pattern, glm::vec4 color, float u0, float u1) {
    glm::vec3 d = b - a;
    if (glm::dot(d, d) < 1e-6f) return;
    glm::vec3 side = glm::normalize(glm::cross(d, f.eye - (a + b) * 0.5f)) * width; // faces the camera
    fxQuad(f, a - side, b - side, b + side, a + side, pattern, {u0, -1}, {u1, 1}, color);
}
void fxTail(SceneFrame& f, glm::vec3 a, glm::vec3 b, float width, float pattern, glm::vec4 color, float u0, float u1) {
    glm::vec3 d = b - a;
    if (glm::dot(d, d) < 1e-6f) return;
    glm::vec3 side = glm::normalize(glm::cross(d, f.eye - (a + b) * 0.5f)) * width;
    constexpr int n = 10;
    auto vertex = [&](int i, float v) {
        float t = float(i) / n, k = 1 - t;
        glm::vec4 c = color;
        c.a *= std::pow(k, 0.65f); // fades late, but down to nothing: the tip has to show how far it reaches
        return FxVertex{a + d * t + side * v * (0.30f + 0.70f * std::sqrt(k)), pattern, {glm::mix(u0, u1, t), v}, c};
    };
    for (int i = 0; i < n; ++i) {
        FxVertex p = vertex(i, -1), q = vertex(i + 1, -1), r = vertex(i + 1, 1), s = vertex(i, 1);
        f.fx.insert(f.fx.end(), {p, q, r, p, r, s});
    }
}
void fxRing(SceneFrame& f, vec2 c, float inner, float outer, float pattern, glm::vec4 color, float y, bool whole) {
    if (!whole) pattern += kLying;
    int n = outer > 6 ? 64 : 32;
    for (int i = 0; i < n; ++i) {
        float a0 = 2 * kPi * float(i) / float(n), a1 = 2 * kPi * float(i + 1) / float(n);
        vec2 d0 = dirFromAngle(a0), d1 = dirFromAngle(a1);
        fxQuad(f, at(c + d0 * inner, y), at(c + d1 * inner, y), at(c + d1 * outer, y), at(c + d0 * outer, y), pattern, {a0, 0}, {a1, 1}, color);
    }
}

void fxDecal(SceneFrame& f, vec2 c, float size, float angle, float pattern, glm::vec4 color, float y) {
    vec2 u = dirFromAngle(angle) * size, v(-u.y, u.x);
    fxQuad(f, at(c - u - v, y), at(c + u - v, y), at(c + u + v, y), at(c - u + v, y), pattern + kLying, {-1, -1}, {1, 1}, color);
}

// ---------------------------------------------------------------- emitters

void Fx::clear() {
    m_particles.clear();
    m_bolts.clear();
    m_rings.clear();
    m_ripples.clear();
    meteors.clear();
    texts.clear();
    m_chunks.clear();
    m_marks.clear();
    m_flashes.clear();
    m_scorchTimer.clear();
    m_charge.clear();
    hits.clear();
    killedBy.clear();
    m_blow.clear();
    fallen.clear();
    graves.clear();
    trauma = 0;
    kick = kickVel = {};
    m_runes.clear();
    m_bounces.clear();
    m_warps.clear();
    m_columns.clear();
    m_spikes.clear();
    m_storms.clear();
    m_blasts.clear();
    m_wallBursts.clear();
    m_structures.clear();
    m_trails.clear();
    m_sprayTimer.clear();
    m_tag = 0;
}
float Fx::hole(vec2 p) const { return ground ? ground->gap(p) : 99.f; }
float Fx::floorAt(glm::vec3 p) const {
    if (!ground || !ground->hasGaps()) return 0;
    return p.y < -0.05f || hole({p.x, p.z}) < 0 ? -ground->depth({p.x, p.z}) : 0.f; // what is below the ground already stays in its hole
}
int Fx::count(float perSecond, float dt) {
    float n = perSecond * dt;
    return int(n) + (rnd() < n - std::floor(n) ? 1 : 0);
}

void Fx::smoke(glm::vec3 pos, glm::vec3 color, int n, float speed, float size, float life, float alpha) {
    for (int i = 0; i < n; ++i) {
        Particle p;
        p.pos = pos;
        float a = rnd(0, 2 * kPi);
        p.vel = glm::vec3(std::cos(a), rnd(0.1f, 0.7f), std::sin(a)) * speed * rnd(0.3f, 1);
        p.color = color * rnd(0.8f, 1.1f);
        p.life = life * rnd(0.6f, 1.2f);
        p.size = size * 0.5f;
        p.endSize = size * 1.3f;
        p.shape = ShapeCloud;
        p.rotation = rnd(0, 6);
        p.drag = 2.5f;
        p.additive = 0;
        p.alpha = alpha;
        p.lit = 1;
        add(p);
    }
}
void Fx::ripple(vec2 pos, float strength) {
    if (!arena || (!arena->inWater(pos) && !(hole(pos) < 0 && ground->fill(pos) == GapFill::Water))) return;
    m_ripples.push_back({pos.x, pos.y, 0, strength});
    if (m_ripples.size() > size_t(kMaxRipples)) // the weakest one goes
        m_ripples.erase(std::min_element(m_ripples.begin(), m_ripples.end(), [](const glm::vec4& a, const glm::vec4& b) { return a.w * (1.5f - a.z) < b.w * (1.5f - b.z); }));
}
void Fx::ring(vec2 pos, float radius, glm::vec3 color, float life) {
    m_rings.push_back({pos, radius, 0, life, color, m_tag});
    ripple(pos, std::min(1.2f, 0.4f + radius * 0.2f));
}

void Fx::trail(glm::vec3 pos, const ElementSet& s, float dt, bool rock) {
    for (int k = 0; k < s.n; ++k) {
        Element e = s.e[size_t(k)];
        if (e == Element::Ice && !rock) continue;
        for (int i = count(e == Element::Earth ? 14 : 38, dt); i > 0; --i) scatter(e, pos, {0, 0}, 1, 1.3f, rock ? 0.30f : 0.20f, 0.45f);
    }
}

void Fx::status(SceneFrame& f, vec2 pos, u8 bits, float dt) {
    m_tag = 0;
    auto body = [&](float lo, float hi) { return at(pos + dirFromAngle(rnd(0, 2 * kPi)) * rnd(0.2f, 0.6f), rnd(lo, hi)); };
    if (bits & StWet) { // drips, and leaves a wet trail
        for (int i = count(11, dt); i > 0; --i) emit(Element::Water, body(0.6f, 1.9f), {0, 0, 0}, 0.17f, 0.45f);
        if (count(1.6f, dt)) mark(13, pos + vec2(rnd(-0.2f, 0.2f), rnd(-0.2f, 0.2f)), rnd(0.45f, 0.7f), 2.5f, 0);
    }
    if (bits & StBurning) {
        for (int i = count(tune("fire.burning.puffs"), dt); i > 0; --i) {
            Chunk c;
            c.kind = Chunk::Flame;
            c.pos = body(0.3f, 1.5f);
            c.vel = {0, rnd(1.4f, 2.6f), 0};
            c.life = rnd(0.3f, 0.5f);
            c.size = rnd(0.16f, 0.30f);
            c.spin = rnd(-6, 6);
            chunk(c);
        }
        float flick = 1 + tune("light.flicker") * std::sin(time * 29 + pos.x);
        light(f, at(pos, 1.7f), tune.vec("fire.light.color"), tune("fire.burning.power") * flick, tune("fire.burning.radius"), 0.8f, false);
    }
    if ((bits & StChilled) && !(bits & StFrozen)) {
        for (int i = count(9, dt); i > 0; --i) emit(Element::Cold, body(0.2f, 1.7f), {rnd(-0.3f, 0.3f), rnd(-0.5f, 0.1f), rnd(-0.3f, 0.3f)}, 0.26f, 0.7f);
        if (count(1.8f, dt)) mark(15, pos, 0.55f, 2, 0);
    }
    if ((bits & StFrozen) && count(9, dt)) emit(Element::Cold, body(0.1f, 0.6f), {rnd(-0.5f, 0.5f), 0, rnd(-0.5f, 0.5f)}, 0.4f, 0.8f);
}

// ---------------------------------------------------------------- game events

void Fx::castSound(CastKind k, const ElementSet& s, vec2 pos, float) {
    switch (k) {
    case CastKind::Projectile:
        break;
    case CastKind::Structure: {
        StructureKind kind = shieldStructure(s);
        if (kind == StructureKind::SolidWall) sound("wallGrow", Sound::WallGrow, pos, 1, s.has(Element::Earth) ? 0.85f : 1.3f);
        else sound("shieldUp", Sound::ShieldUp, pos, 1, kind == StructureKind::Barrier ? 1.f : 0.8f);
        for (int i = 0; i < s.n; ++i)
            if (s.e[size_t(i)] != Element::Shield && kind == StructureKind::StormWall) areaSound(s.e[size_t(i)], pos);
        break;
    }
    default: break;
    }
}

// Gives way to the staged spells; everything else keeps the simple version.
static bool isFireSpray(const ElementSet& s) { return forwardForm(s) == Form::Spray && s.has(Element::Fire); }

void Fx::castStart(CastKind k, const ElementSet& s, vec2 pos, float facing, float charge) {
    if (k == CastKind::Projectile && s.has(Element::Earth)) earthRelease(pos, facing, s, charge);
    if (k == CastKind::Projectile && !s.has(Element::Earth)) iceRelease(pos, facing, s, charge);
    if (k == CastKind::SustainStart && !isFireSpray(s)) { // short burst at the staff, then the stream
        vec2 d = dirFromAngle(facing);
        for (int i = 0; i < s.n; ++i) {
            Element e = s.e[size_t(i)];
            scatter(e, at(pos + d * 0.8f, 1.2f), d, 7, 5, 0.3f, 0.4f);
            if (i == 0 || e != s.e[size_t(i - 1)]) {
                if (e == Element::Lightning) sound("arcaneCast", Sound::ArcLoop, pos, 0.4f);
                else areaSound(e, pos);
            }
        }
        flash(at(pos + d, 1.4f), mainColor(s), 10, 6, 0.16f);
        if (s.has(Element::Arcane)) warp(at(pos + d * 0.8f, 1.2f), 1.5f, 0.16f, 0.25f);
    }
    if (k == CastKind::Lightning) flash(at(pos + dirFromAngle(facing) * 0.8f, 1.4f), elementColor(Element::Lightning), 12, 6, 0.12f);
    if (k == CastKind::SustainStart && isFireSpray(s)) {
        sound("fireCast", Sound::FireCast, pos, 0.7f + 0.1f * float(s.count(Element::Fire)));
        vec2 d = dirFromAngle(facing);
        flash(at(pos + d, 1.4f), tune.vec("fire.light.color"), tune("fire.release.flash"), 8, 0.18f);
        for (int i = 0; i < int(tune("fire.release.embers")); ++i) {
            Particle p;
            p.pos = at(pos + d * 0.8f, 1.2f);
            p.vel = at(dirFromAngle(facing + rnd(-0.7f, 0.7f)) * rnd(3, 12), rnd(0, 3.5f));
            p.color = {5, 1.7f, 0.3f};
            p.life = rnd(0.25f, 0.6f);
            p.size = 0.05f;
            p.endSize = 0.01f;
            p.stretch = 3;
            p.drag = 2.5f;
            p.shape = ShapeSpark;
            p.additive = 1;
            add(p);
        }
    }
    if (k == CastKind::SustainEnd && isFireSpray(s)) fireEnd(pos, facing);
    castSound(k, s, pos, charge);
}

void Fx::cancel(u32 seq) {
    if (seq == 0) return;
    auto drop = [&](auto& list) { std::erase_if(list, [&](const auto& x) { return x.tag == seq; }); };
    drop(m_particles);
    drop(m_chunks);
    drop(m_rings);
    drop(m_marks);
    drop(m_flashes);
    drop(m_bolts);
    drop(m_runes);
    drop(m_warps);
    drop(m_columns);
    drop(m_spikes);
    drop(m_storms);
}

void Fx::onOwnCast(const CastEvent& c) {
    m_tag = c.seq;
    casts.push_back({kNoActor, c.kind, c.spell, c.charge, c.magick});
    switch (c.kind) {
    case CastKind::Area: areaBurst(c.pos, c.spell, m_gd ? m_gd->area.radius : 4.6f); break;
    case CastKind::Self:
        if (c.spell.has(Element::Shield)) self(c.pos, c.spell);
        else areaBurst(c.pos, c.spell, m_gd ? m_gd->area.radius : 4.6f);
        break;
    case CastKind::Magick: magick(c.magick, c.pos, c.target); break;
    default: castStart(c.kind, c.spell, c.pos, c.facing, c.charge); break;
    }
    m_tag = 0;
}

void Fx::onEvent(const GameEvent& e, u8 me) {
    bool own = e.actor == me;
    m_tag = 0;
    switch (e.type) {
    case EventType::Cast:
        if (!own) {
            CastKind k = CastKind(std::min<u16>(e.value, u16(CastKind::Magick)));
            castStart(k, e.elems, e.pos, e.a, e.pos2.x);
            if (k != CastKind::Magick) casts.push_back({e.actor, k, e.elems, e.pos2.x, Magick::None});
        }
        break;
    case EventType::Bolt: lightningBolt(e.pos, e.pos2, e.elems, e.castSeq ? 1.f : 0.25f); break; // several mines often strike together
    case EventType::Impact: {
        bool rock = e.a > 0.5f;
        m_lastImpact = e.pos;
        m_lastImpactAt = time;
        if (own && e.other != kNoActor && (e.flags & ImpactProtected) && std::none_of(texts.begin(), texts.end(), [&](const FloatText& t) { return t.guarded && t.actor == e.other && t.age < 0.5f; }))
            texts.push_back({at(e.pos, 2.6f), 0, 0, 0, false, false, e.other, true});
        if (rock) {
            earthImpact(e.pos, e.pos2, e.elems, e.a - 1);
            break;
        }
        iceImpact(e.pos, e.pos2, e.elems);
        break;
    }
    case EventType::Area:
        if (!own) areaBurst(e.pos, e.elems, e.a);
        break;
    case EventType::Self:
        if (!own) self(e.pos, e.elems);
        break;
    case EventType::MagickCast:
        if (e.flags & MagickRunning) running(Magick(std::min<u16>(e.value, kMagickCount)), e.pos2, e.a);
        else if (!own) {
            Magick m = Magick(std::min<u16>(e.value, kMagickCount));
            magick(m, e.pos, e.pos2);
            casts.push_back({e.actor, CastKind::Magick, e.elems, 1, m});
        }
        break;
    case EventType::MeteorFall:
        meteors.push_back({e.pos, e.a, std::max(e.a, 0.05f)});
        m_audio.playAt(Sound::MeteorFall, e.pos, 0.35f, rnd(0.9f, 1.2f));
        break;
    case EventType::MeteorHit:
        if (fallsIn(e.pos, e.a)) {
            if (hole(e.pos) > -e.a) ring(e.pos, e.a, {1.9f, 0.55f, 0.08f}, 0.3f); // it still hurts whoever stands at the edge
            GapFill into = arena ? arena->gapFill(e.pos) : GapFill::Void;
            if (into == GapFill::Void) break;
            fell(e.pos, into, -ground->depth(e.pos));
        } else meteorHit(e.pos, e.a);
        std::erase_if(meteors, [&](const FallingMeteor& m) { return glm::length(m.pos - e.pos) < 0.1f; });
        break;
    case EventType::MagickHit: magickHit(Magick(std::min<u16>(e.value, kMagickCount)), e.pos, e.a); break;
    case EventType::MineBlast: mineBlast(e.pos, e.elems, e.a); break;
    case EventType::StructureBreak: structureBreak(e.pos, StructureKind(e.value), e.elems, e.flags & BreakBursts); break;
    case EventType::Damage:
    case EventType::Heal: {
        FloatText t;
        t.actor = e.actor;
        t.pos = at(e.pos + vec2(rnd(-0.5f, 0.5f), 0), 2.6f);
        t.value = float(e.value) / 10;
        t.heal = e.type == EventType::Heal;
        t.mine = own;
        // Beams and burning hit many times a second: add those up in one number
        auto same = std::find_if(texts.begin(), texts.end(), [&](const FloatText& o) { return !o.guarded && o.actor == t.actor && o.heal == t.heal && o.age < 0.45f && o.total < 1.6f; });
        if (same != texts.end()) {
            same->value += t.value;
            same->total += same->age;
            same->age = 0;
            same->pos.x = e.pos.x;
            same->pos.z = e.pos.y;
        } else texts.push_back(t);
        if (own && !t.heal) {
            m_audio.play(Sound::Hurt, 0.3f, rnd(0.9f, 1.1f));
        }
        break;
    }
    case EventType::Hit: hitEffects(e, me); break;
    case EventType::Freeze:
        scatter(Element::Cold, at(e.pos, 1), {0, 0}, 14, 3, 0.45f, 0.6f);
        scatter(Element::Ice, at(e.pos, 0.6f), {0, 0}, 8, 3.5f, 0.2f, 0.5f);
        mark(15, e.pos, 1.3f, 5, 0);
        flash(at(e.pos, 1.2f), elementColor(Element::Ice), 10, 5, 0.2f);
        sound("freeze", Sound::FreezeSolid, e.pos);
        break;
    case EventType::Death:
        if (e.flags & DeathFell) {
            killedBy.erase(e.actor);
            fallen[e.actor] = arena ? arena->gapFill(e.pos) : GapFill::Void;
            if (fallen[e.actor] == GapFill::Void) sound("fall", Sound::Fall, e.pos, 1.1f);
            break;
        }
        // The scene makes the body burn away or break; here only what flies off at once
        if (auto k = killedBy.find(e.actor); k != killedBy.end()) {
            Element by = deathElement(k->second);
            glm::vec3 c = at(e.pos, 1);
            switch (by) {
            case Element::Earth:
                chips(c, {0, 0}, int(tune("death.stoneChips")), 7, 0.16f, 0.3f);
                dust(e.pos, 14, 5, 1.1f);
                sound("crumble", Sound::Crumble, e.pos, 1, 0.85f);
                break;
            case Element::Fire: sound("crumble", Sound::Crumble, e.pos, 0.9f, 1.25f); break;
            case Element::Ice: case Element::Cold: // stands frozen for a heartbeat, then shatters
                scatter(Element::Ice, c, {0, 0}, 34, 7, 0.34f, 0.8f);
                scatter(Element::Cold, c, {0, 0}, 12, 3, 0.7f, 0.8f);
                mark(15, e.pos, 1.8f, 6, 0);
                sound("iceShatter", Sound::IceShatter, e.pos, 1.5f, 0.65f);
                break;
            case Element::Lightning:
                for (int i = 0; i < 4; ++i) strike(at(e.pos + dirFromAngle(rnd(0, 6.28f)) * 1.6f, 0.1f), at(e.pos, rnd(0.6f, 2)), elementColor(by), 0.06f, 0.05f * float(i));
                strike(at(e.pos, 8), c, elementColor(by), 0.13f, 0);
                mark(8, e.pos, 1.1f, 5, 1);
                sound("lightningHit", Sound::LightningHit, e.pos, 1.2f, 0.8f);
                break;
            case Element::Arcane:
                rune(e.pos, 1.6f, 1.6f, {1.6f, 0.14f, 1.25f});
                column(e.pos, 0.6f, 6, {1.5f, 0.2f, 1.3f}, 0.6f);
                warp(c, 2.2f, -0.3f, 0.6f);
                sound("arcaneHit", Sound::ArcaneHit, e.pos, 1.4f, 0.65f);
                break;
            default: // water and steam: bursts like a wave
                scatter(by, c, {0, 0}, 34, 6, 0.4f, 0.7f);
                groundMark(by, e.pos, 1.7f);
                sound("waterHit", Sound::WaterHit, e.pos, 1.5f, 0.7f);
                break;
            }
        } else smoke(at(e.pos, 1), {0.5f, 0.45f, 0.6f}, 14, 3, 1, 0.9f);
        if (!isWizard(e.actor)) bones(e.pos, m_blow.contains(e.actor) ? m_blow[e.actor] : vec2(0));
        m_blow.erase(e.actor);
        m_audio.playAt(isWizard(e.actor) ? Sound::Death : Sound::Bones, e.pos, isWizard(e.actor) ? 0.35f : 0.8f, rnd(0.88f, 1.12f));
        break;
    case EventType::Respawn:
        ring(e.pos, 1.8f, {0.8f, 0.9f, 1.4f}, 0.6f);
        column(e.pos, 0.7f, 5, {0.7f, 0.9f, 1.6f}, 0.6f);
        rune(e.pos, 1.5f, 1.2f, {0.5f, 0.7f, 1.4f});
        scatter(Element::Life, at(e.pos, 0.3f), {0, 0}, 14, 3, 0.26f, 0.8f);
        if (own) m_audio.play(Sound::Respawn, 0.6f);
        break;
    case EventType::Rising: // somebody is about to climb out of the ground here
        graves.push_back({e.pos, 0, std::max(e.a, 0.1f)});
        if (e.elems.n > 0) graves.back().color = lightColor(e.elems.e[0]); // a champion
        sound("rise", Sound::Rise, e.pos, 0.9f, rnd(0.9f, 1.1f));
        break;
    case EventType::FoePhase:
        ring(e.pos, 7, {0.7f, 0.4f, 1.6f}, 0.7f);
        ring(e.pos, 4, {0.4f, 1.3f, 0.8f}, 0.5f);
        column(e.pos, 1.1f, 9, {0.7f, 0.5f, 1.8f}, 0.9f);
        warp(at(e.pos, 1.5f), 4, -0.35f, 0.7f);
        trauma = std::min(1.f, trauma + 0.45f);
        m_audio.playAt(Sound::LichRage, e.pos, 1.3f);
        break;
    default: break;
    }
}

// ---------------------------------------------------------------- per frame

// The ground glows green and brighter, and a ring closes. When it is closed, somebody stands there
void Fx::drawGraves(SceneFrame& f, float dt) {
    for (const Grave& g : graves) {
        const glm::vec3 green = g.color;
        const float k = std::min(1.f, g.age / g.life), out = 1 - glm::clamp((g.age - g.life) / 0.5f, 0.f, 1.f), in = std::min(1.f, g.age * 5) * out;
        fxRing(f, g.pos, 0, 1.25f, 6, glm::vec4(green * (0.4f + 0.9f * k), 0.45f * in), 0.066f, true);
        fxRing(f, g.pos, 1.0f + 1.5f * (1 - k), 1.16f + 1.5f * (1 - k), 4, glm::vec4(green * 1.7f, 0.9f * in), 0.07f, true);
        light(f, at(g.pos, 0.5f), green, 7 * in * (0.3f + k), 6, 0.7f, false);
        for (int i = 0; i < 3; ++i) {
            const float t = std::fmod(time * 0.9f + float(i) / 3 + g.pos.x, 1.f);
            f.particles.push_back({at(g.pos + dirFromAngle(time * 1.3f + float(i) * 2.1f) * 0.6f, 0.1f + 2.2f * t), 0.42f * (1 - t) + 0.08f, glm::vec4(green * 1.4f, 0.7f * in * (1 - t))});
        }
        if (g.age < g.life && g.age > g.life * 0.45f && rnd(0, 1) < dt * 14) chips(at(g.pos + vec2(rnd(-0.6f, 0.6f), rnd(-0.6f, 0.6f)), 0.1f), {0, 0}, 1, 3, 0.11f, 0.12f); // earth flies up
    }
}

void Fx::update(float dt) {
    time += dt;
    for (Chunk& c : m_chunks) {
        c.age += dt;
        c.vel.y -= c.gravity * dt;
        c.vel *= std::exp(-c.drag * dt);
        c.pos += c.vel * dt;
        c.angle += c.spin * dt;
        if (c.pos.y > c.size * 0.6f && c.pos.y > 0.06f) continue;
        if (float floor = floorAt(c.pos); floor < 0) { // over a hole: falls on until it is swallowed
            if (c.pos.y < floor) c.age = c.life;
        } else if ((c.kind == Chunk::Stone || c.kind == Chunk::Shard) && c.gravity > 0 && c.pos.y < c.size * 0.6f) { // bounces, then lies still
            c.pos.y = c.size * 0.6f;
            c.vel = {c.vel.x * 0.55f, c.vel.y < -2.5f ? -c.vel.y * 0.36f : 0.f, c.vel.z * 0.55f};
            c.spin *= 0.5f;
        } else if (c.kind == Chunk::Drop) c.age = c.life;
    }
    std::erase_if(m_chunks, [](const Chunk& c) { return c.age >= c.life; });
    for (Mark& m : m_marks) m.age += dt;
    std::erase_if(m_marks, [](const Mark& m) { return m.age >= m.life; });
    for (Flash& x : m_flashes) x.age += dt;
    std::erase_if(m_flashes, [](const Flash& x) { return x.age >= x.life; });
    for (Grave& g : graves) g.age += dt;
    std::erase_if(graves, [](const Grave& g) { return g.age > g.life + 0.5f; });
    trauma = std::max(0.f, trauma - tune("camera.decay") * dt);
    for (float left = std::min(dt, 0.1f); left > 1e-5f; left -= 1.f / 120) { // spring that brings the camera back
        float h = std::min(left, 1.f / 120);
        kickVel += (-kick * tune("camera.kickStiffness") - kickVel * tune("camera.kickDamping")) * h;
        kick += kickVel * h;
    }
    for (Particle& p : m_particles) {
        p.age += dt;
        p.vel.y -= p.gravity * dt;
        p.vel *= std::exp(-p.drag * dt);
        p.pos += p.vel * dt;
        if (p.pos.y < 0.08f) {
            if (float floor = floorAt(p.pos); floor == 0) p.pos.y = 0.08f, p.vel.y = 0;
            else if (p.pos.y < floor) p.age = p.life;
        }
        p.rotation += p.spin * dt;
    }
    std::erase_if(m_particles, [](const Particle& p) { return p.age >= p.life; });
    for (Bolt& b : m_bolts) b.age += dt;
    std::erase_if(m_bolts, [](const Bolt& b) { return b.age > 0.28f; });
    updateShapes(dt);
    for (Ring& r : m_rings) r.age += dt;
    std::erase_if(m_rings, [](const Ring& r) { return r.age >= r.life; });
    for (glm::vec4& r : m_ripples) r.z += dt;
    std::erase_if(m_ripples, [](const glm::vec4& r) { return r.z >= 1.5f; });
    for (FloatText& t : texts) {
        t.age += dt;
        t.pos.y = std::min(t.pos.y + dt * 1.2f, 4.6f);
    }
    std::erase_if(texts, [](const FloatText& t) { return t.age > 1; });
    for (FallingMeteor& m : meteors) m.left -= dt;
    std::erase_if(meteors, [](const FallingMeteor& m) { return m.left < -0.5f; });
}

static glm::vec3 flameColor(float t) { // white-yellow, orange, red, soot
    static const glm::vec3 k[5] = {{3.6f, 2.1f, 0.55f}, {2.6f, 0.95f, 0.08f}, {1.7f, 0.30f, 0.02f}, {0.75f, 0.06f, 0.012f}, {0.09f, 0.02f, 0.02f}};
    float x = t > 0 ? std::min(t, 0.999f) * 4 : 0.f; // also for what is no number
    int i = int(x);
    return glm::mix(k[i], k[i + 1], x - float(i));
}

// A low-poly drop: flames point where they lick, water trails behind. Drawn with the effects, so it gets no ink outline.
static void blob(SceneFrame& f, const Chunk& c, float t) {
    static constexpr float g = 0.85065f, h = 0.52573f;
    static constexpr glm::vec3 k[12] = {{-h, g, 0}, {h, g, 0}, {-h, -g, 0}, {h, -g, 0}, {0, -h, g}, {0, h, g}, {0, -h, -g}, {0, h, -g}, {g, 0, -h}, {g, 0, h}, {-g, 0, -h}, {-g, 0, h}};
    static constexpr int tri[60] = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8, 3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
    bool water = c.kind == Chunk::Drop;
    float size = c.size * (water ? std::min(1.f, (1 - t) * 4) : std::min(1.f, 0.4f + t * 3) * std::sqrt(std::max(0.f, 1 - t)));
    if (size < 0.002f) return; // nothing to see, and no direction to light it from
    glm::vec3 tip = glm::normalize(water ? -c.vel + glm::vec3(0, 0.01f, 0) : c.vel * 0.22f + glm::vec3(0, 1, 0)), p[12];
    glm::mat3 turn = glm::mat3(glm::rotate(glm::mat4(1), c.angle, c.axis));
    for (int i = 0; i < 12; ++i) {
        glm::vec3 v = turn * k[i];
        float along = glm::dot(v, tip);
        glm::vec3 side = v - tip * along;
        if (along > 0) side *= 1 - 0.72f * along, along *= 2.1f; // drawn out to a point
        p[i] = c.pos + (side + tip * along) * size;
    }
    glm::vec3 toEye = glm::normalize(f.eye - c.pos);
    for (int i = 0; i < 60; i += 3) {
        glm::vec3 a = p[tri[i]], b = p[tri[i + 1]], d = p[tri[i + 2]], n = glm::cross(b - a, d - a);
        if (glm::dot(n, (a + b + d) / 3.f - c.pos) < 0) n = -n;
        float facing = glm::dot(glm::normalize(n), toEye);
        if (facing <= 0) continue;
        float low = 0.5f - 0.5f * glm::dot(glm::normalize(n), tip); // hotter at the foot than at the tip
        glm::vec4 col = water ? glm::vec4(facing > 0.82f ? glm::vec3(1.2f, 1.7f, 2.2f) : c.color * (0.6f + 0.7f * facing), 0.88f) : glm::vec4(flameColor(t * 0.8f + 0.30f * (1 - facing) + 0.16f * (1 - low)), 0.96f);
        for (glm::vec3 v : {a, b, d}) f.fx.push_back({v, 12, {0, 0}, col});
    }
}

void Fx::build(SceneFrame& f, float) {
    // Marks lie under everything else, so they go in front of what the scene has drawn so far
    std::vector<FxVertex> above;
    above.swap(f.fx);
    float y = 0.055f; // just above the tops of the floor tiles
    for (const Mark& m : m_marks) {
        float fade = std::min(1.f, (m.life - m.age) / (m.life * 0.4f)), heat = m.heat * std::exp(-m.age * 2.2f / std::max(0.1f, tune("fire.scorch.cool")));
        fxDecal(f, m.pos, m.size, m.angle, float(m.pattern), glm::vec4(m.pattern == 13 || m.pattern == 15 ? m.size : heat, m.seed, std::min(1.f, 0.35f + m.age * 9), fade), y += 0.0001f);
    }
    f.fx.insert(f.fx.end(), above.begin(), above.end());
    for (const Chunk& c : m_chunks) {
        float t = c.age / c.life;
        MeshInstance m;
        m.model = glm::rotate(glm::translate(glm::mat4(1), c.pos), c.angle, c.axis);
        if (c.kind == Chunk::Flame || c.kind == Chunk::Drop) {
            blob(f, c, t);
            continue;
        }
        if (c.kind != Chunk::Stone) {
            drawChunk(f, c, t);
            continue;
        }
        {
            m.prim = prims.rock;
            m.model = glm::scale(m.model, glm::vec3(c.size) * glm::vec3(1.2f, 0.8f, 1) * std::min(1.f, (1 - t) * 5));
            m.tint = glm::vec4(c.color, 1);
            m.glow = glm::vec3(2.4f, 0.6f, 0.08f) * c.heat * std::exp(-c.age * 3.5f);
            m.shadow = c.size > 0.08f;
        }
        f.meshes.push_back(m);
    }
    for (const Flash& x : m_flashes) {
        float t = 1 - x.age / x.life;
        f.lights.push_back({x.pos, x.radius, x.color * t * t, 1.6f, true});
    }
    f.ripples = m_ripples;
    for (const Ring& r : m_rings) {
        float t = r.age / r.life, grow = 1 - (1 - t) * (1 - t), out = std::max(0.05f, r.radius * grow);
        if (r.age >= 0) fxRing(f, r.pos, out * 0.45f, out, 19, glm::vec4(r.color, 0.9f * (1 - t * t)));
    }
    drawShapes(f);
    // Where many clouds overlap each gets thinner, so wizards stay visible in a crowded fight.
    constexpr int kCells = 24;
    constexpr float kCell = 2.5f;
    std::array<float, kCells * kCells> cover{};
    auto cloudAlpha = [](const Particle& p) { float t = p.age / p.life; return p.alpha * std::min(1.f, t * 8) * (1 - t * t * 0.9f); };
    auto cellPos = [&](const Particle& p) { return glm::clamp(vec2(p.pos.x - focus.x, p.pos.z - focus.y) / kCell + kCells * 0.5f - 0.5f, vec2(0), vec2(kCells - 1.01f)); };
    auto corners = [&](const Particle& p, auto&& fn) { // the four nearest cells and their weights
        vec2 c = cellPos(p), w = c - glm::floor(c);
        size_t i = size_t(c.y) * kCells + size_t(c.x);
        fn(cover[i], (1 - w.x) * (1 - w.y)), fn(cover[i + 1], w.x * (1 - w.y)), fn(cover[i + kCells], (1 - w.x) * w.y), fn(cover[i + kCells + 1], w.x * w.y);
    };
    for (const Particle& p : m_particles)
        if (p.shape == ShapeCloud && p.additive < 0.5f && p.age >= 0) {
            float size = glm::mix(p.size, p.endSize, p.age / p.life), a = cloudAlpha(p) * size * size / (kCell * kCell);
            corners(p, [&](float& c, float w) { c += a * w; });
        }
    float maxCover = tune("limits.smokeCover");
    for (const Particle& p : m_particles) {
        float t = p.age / p.life;
        ParticleInstance o;
        o.pos = p.pos;
        o.size = glm::mix(p.size, p.endSize, p.shape == ShapeCloud ? 1 - (1 - t) * (1 - t) : t);
        o.color = glm::vec4(p.color * (1 + p.additive * 0.8f), p.alpha * std::min(1.f, (1 - t) * 2.5f));
        o.rotation = p.rotation;
        o.shape = p.shape;
        o.additive = p.additive;
        o.stretch = p.stretch;
        o.seed = p.seed;
        o.lit = p.lit;
        if (p.shape == ShapeCloud) {
            o.erode = t * t * 0.9f;
            o.color.a = p.alpha * std::min(1.f, t * 8);
            o.soft = 0.8f;
            if (p.additive < 0.5f) {
                float here = 0;
                corners(p, [&](float& c, float w) { here += c * w; });
                if (here > maxCover) o.color.a *= maxCover / here;
            }
        }
        if (p.shape == ShapeMist) { // mist comes and goes slowly
            o.color.a = p.alpha * std::min({1.f, t * 4, (1 - t) * 3});
            o.soft = 0.8f;
        }
        if (p.shape == ShapeSpark) { // points where it flies
            glm::vec3 v = glm::mat3(f.view) * p.vel;
            o.rotation = std::atan2(-v.x, v.y);
        }
        f.particles.push_back(o);
    }
}

} // namespace wz
