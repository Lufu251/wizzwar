// Wizards and dummies: loading, animation layers, hit reactions, cloth, colours, deaths.
#include "log.hpp"
#include "scene.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace wz {

ModelData placeholderModel(glm::vec3 lo, glm::vec3 hi, glm::vec3 color);

Scene::Character Scene::loadCharacter(const std::filesystem::path& file, ModelData d, bool wizard) {
    Character c;
    c.wizard = wizard;
    if (d.primitives.empty()) {
        missing.push_back(file.string());
        d = placeholderModel({-0.4f, 0, -0.4f}, {0.4f, 2, 0.4f}, {0.7f, 0.7f, 0.7f});
    }
    // Keep only the animations the game uses
    static const std::set<std::string> used = {"Idle", "Running_A", "Running_Strafe_Left", "Running_Strafe_Right", "Walking_Backwards", "Spellcasting", "Spellcast_Long", "Spellcast_Shoot", "Spellcast_Raise",
                                               "2H_Melee_Attack_Chop", "2H_Melee_Attack_Slice", "2H_Melee_Attack_Stab", "Cheer", "Death_A", "Death_B", "Hit_A", "Hit_B", "Dodge_Backward", "Dodge_Forward"};
    std::erase_if(d.animations, [](const Animation& a) { return !used.contains(a.name); });
    if (wizard) {
        c.dangles = dressWizard(d);
        if (!c.dangles.empty()) c.hidden = replacedMageParts();
    }
    c.idle = d.findAnimation("Idle");
    c.run = d.findAnimation("Running_A");
    c.strafe[0] = d.findAnimation("Running_Strafe_Left");
    c.strafe[1] = d.findAnimation("Running_Strafe_Right");
    c.back = d.findAnimation("Walking_Backwards");
    c.spray = d.findAnimation("Spellcast_Shoot");
    c.beam = c.thrust = d.findAnimation("2H_Melee_Attack_Stab");
    c.raise = d.findAnimation("Spellcast_Raise");
    c.conjure = d.findAnimation("Spellcast_Long");
    c.throwIt = c.slam = d.findAnimation("2H_Melee_Attack_Chop");
    c.sweep = d.findAnimation("2H_Melee_Attack_Slice");
    c.cheer = d.findAnimation("Cheer");
    c.die[0] = d.findAnimation("Death_A");
    c.die[1] = d.findAnimation("Death_B");
    c.thrown[0] = d.findAnimation("Dodge_Backward");
    c.thrown[1] = d.findAnimation("Dodge_Forward");
    c.hit[0] = d.findAnimation("Hit_A");
    c.hit[1] = d.findAnimation("Hit_B");
    c.staffTip = d.findNode(kStaffTipNode);
    const char* bend[4] = {"hips", "spine", "chest", "head"};
    for (int i = 0; i < 4; ++i) c.bend[i] = d.findNode(bend[i]);
    c.upperBody = subtreeMask(d, "spine");
    c.lowerBody = c.upperBody;
    for (float& x : c.lowerBody) x = 1 - x;
    c.model = m_renderer.addModel(std::move(d));
    return c;
}

// Passes the hits of this frame on to the wizards involved. Purely visual: nothing here slows the game down.
void Scene::applyHits() {
    for (const HitView& h : fx.hits) {
        if (auto it = m_looks.find(h.victim); it != m_looks.end()) {
            Look& l = it->second;
            l.flash = std::max(l.flash, h.r.flash);
            l.leanVel += h.dir * h.r.flinch;
            l.stop = std::max(l.stop, h.r.stop);
            l.hitDir = h.dir;
            l.sinceHit = 0;
            l.squashVel -= h.r.flinch * 0.22f;
            vec2 to = dirFromAngle(l.facing);
            l.twistVel += (to.x * h.dir.y - to.y * h.dir.x) * h.r.flinch * 0.9f; // struck from the side: the chest turns with it
            if (h.r.level != HitLevel::Light) {
                l.hitAnim = glm::dot(h.dir, to) < 0 ? 0 : 1; // from the front or from behind
                l.hitT = 0;
                l.hitWeight = h.r.level == HitLevel::Medium ? 0.55f : 0.9f;
            }
        }
        if (auto it = m_looks.find(h.attacker); it != m_looks.end() && h.attacker != h.victim && h.r.level >= HitLevel::Heavy && !h.sustained)
            it->second.stop = std::max(it->second.stop, m_tune("impact.casterStop"));
    }
    fx.hits.clear();
}

void Scene::applyCasts(u8 me) {
    for (CastView v : fx.casts) {
        if (v.actor == kNoActor) v.actor = me;
        if (auto it = m_looks.find(v.actor); it != m_looks.end() && it->second.alive) startAction(it->second, m_wizard, v, dirFromAngle(it->second.facing));
    }
    fx.casts.clear();
}

// Every way of casting has its own gesture. The spell goes off at this very moment, so the clip starts just before its
// strongest pose. Seen from above the hat hides the arms: the staff, the whole body leaning, turning and jumping tell the story.
void Scene::startAction(Look& l, const Character& c, const CastView& v, vec2 dir) {
    auto act = [&](int clip, float from, float to, float speed, float hold = 0) {
        l.act = clip;
        l.actFrom = from, l.actTo = to, l.actSpeed = speed, l.actHold = hold;
        l.actT = 0;
    };
    auto leap = [&](float turns, float height, float time) { l.spin = turns, l.hop = height, l.spinTime = time; };
    float recoil = m_tune("impact.casterRecoil");
    leap(0, 0, 1);
    switch (v.kind) {
    case CastKind::Projectile:
        if (v.spell.has(Element::Earth)) { // hurled over the head
            act(c.throwIt, 0.42f, 1.25f, 1.5f);
            l.leanVel += dir * recoil * (0.6f + 0.9f * v.charge);
            l.squashVel -= 1.2f + 1.6f * v.charge;
        } else { // thrust forward, pushed back a little
            act(c.thrust, 0.46f, 1.1f, 1.7f);
            l.leanVel -= dir * recoil * (0.4f + 0.6f * v.charge);
        }
        break;
    case CastKind::Lightning:
        act(c.thrust, 0.48f, 1.1f, 1.8f);
        l.leanVel -= dir * recoil * 1.1f;
        l.squashVel += 1.4f;
        break;
    case CastKind::Structure: // draws the wall into the air
        act(c.sweep, 0.28f, 0.95f, 1.5f);
        l.twistVel += 7;
        break;
    case CastKind::Area: // staff rammed into the ground
        act(c.slam, 0.55f, 1.45f, 1.5f, 0.12f);
        l.squashVel -= 4.2f;
        l.leanVel += dir * recoil * 0.8f;
        break;
    case CastKind::Self: // rises and turns once with the staff held high
        act(c.raise, 0.62f, 1.4f, 1.3f);
        leap(1, 0.42f, 0.5f);
        l.squashVel += 1.6f;
        break;
    case CastKind::SustainStart: l.leanVel -= dir * recoil * 0.6f; break;
    case CastKind::SustainEnd: case CastKind::Fail: break;
    case CastKind::Magick:
        if (v.magick == Magick::FrostNova) act(c.slam, 0.52f, 1.45f, 1.2f, 0.25f), leap(1, 0.30f, 0.35f), l.squashVel -= 5;
        else if (v.magick == Magick::MeteorStorm) act(c.cheer, 0.55f, 1.3f, 0.8f, 0.5f), l.squashVel += 2.4f, l.leanVel -= dir * recoil;
        else if (v.magick == Magick::Haste) act(c.cheer, 0.45f, 1.2f, 1.6f), leap(2, 0.55f, 0.5f), l.squashVel += 2.5f;
        else if (v.magick == Magick::Thunderbolt || v.magick == Magick::Blizzard || v.magick == Magick::Rain) act(c.cheer, 0.55f, 1.3f, 1.1f, 0.25f), l.squashVel += 2.2f; // calls the sky
        else if (v.magick == Magick::Vortex) act(c.sweep, 0.28f, 1.05f, 1.2f), l.twistVel += 9;
        else if (v.magick == Magick::Earthquake) act(c.slam, 0.50f, 1.5f, 1.3f, 0.3f), leap(0, 0.55f, 0.3f), l.squashVel -= 7;
        else if (v.magick == Magick::Sanctuary) act(c.raise, 0.62f, 1.4f, 1.0f, 0.3f), l.squashVel += 1.6f;
        else if (v.magick == Magick::Nullify) act(c.sweep, 0.28f, 0.95f, 1.4f), leap(1, 0.25f, 0.4f), l.squashVel -= 3;
        else act(c.slam, 0.60f, 1.3f, 1.6f), l.squashVel -= 5.5f; // lands hard after teleporting or swapping
        break;
    }
}

void Scene::drawWizard(const ActorState& a, Look& l, const Character& c, glm::vec3 color, int look, bool me, bool victory, float dt) {
    const ModelData& d = c.model.data;
    bool alive = a.status & StAlive, frozen = a.status & StFrozen;
    vec2 dir = dirFromAngle(a.facing);
    if (!l.seen || alive != l.alive) {
        bool died = l.seen && !alive;
        l.last = a.pos;
        l.deadT = died ? 0.f : 10.f;
        l.speed = 0;
        l.act = l.hitAnim = -1;
        l.actT = 10;
        l.diedForward = glm::dot(l.hitDir, dir) > 0.2f && l.sinceHit < 0.5f;
        if (alive) {
            l.lean = l.leanVel = {};
            l.squash = 0.35f, l.squashVel = l.twist = l.twistVel = l.spin = l.hop = 0; // stretches into the world
            l.cloth.clear();
        }
        l.death = Element::None;
        l.fell = -1;
        if (auto f = fx.fallen.find(a.id); died && f != fx.fallen.end()) {
            l.fell = int(f->second);
            l.fallDir = l.sinceHit < 1 && glm::length(l.hitDir) > 0.1f ? l.hitDir : -dir;
            l.landed = false;
            fx.fallen.erase(f);
        }
        if (auto k = fx.killedBy.find(a.id); died && k != fx.killedBy.end()) {
            l.death = deathElement(k->second);
            fx.killedBy.erase(k);
        }
    }
    if (alive && l.frozen && !frozen) { // breaks out of the ice
        fx.scatter(Element::Ice, at(a.pos, 0.7f), {0, 0}, 16, 5, 0.28f, 0.6f);
        fx.sound("iceShatter", Sound::IceShatter, a.pos, 0.9f, 0.9f);
        l.squash = -0.12f, l.squashVel = 3;
    }
    l.frozen = frozen;
    l.facing = a.facing;
    float step = glm::length(a.pos - l.last);
    vec2 moved = a.pos - l.last;
    if (dt > 0) l.speed = glm::mix(l.speed, step < 2 ? step / dt : 0.f, 1 - std::exp(-dt * 14));
    l.last = a.pos;
    l.alive = alive;
    l.seen = true;
    l.sinceHit += dt;
    if (alive && step < 2 && l.speed > 1.5f && (l.walked += step) > 1.5f) {
        l.walked = 0;
        bool wading = m_arena->inWater(a.pos);
        fx.sound(wading ? "stepWater" : "step", wading ? Sound::StepWater : Sound::Step, a.pos, me ? 1.f : 0.8f);
        if (wading) fx.ring(a.pos, 0.95f, {0.10f, 0.20f, 0.26f}, 0.55f);
        else if (l.speed > 5) fx.dust(a.pos - moved * 2.f, 1, 0.5f, 0.28f, 0.45f);
    }
    if (a.queue.n > l.queued) l.queuePop = 1;
    l.queued = a.queue.n;
    l.queuePop *= std::exp(-dt * 11);
    if (alive && l.sinceHit < 0.7f && l.speed > 3.5f) // thrown back: heels plough through the dust
        for (l.slide += dt * l.speed * 2.2f; l.slide > 1; l.slide -= 1) fx.dust(a.pos - moved * 2.f, 1, 1.2f, 0.55f, 0.7f);

    // Hit-stop holds the pose of this wizard only
    float animDt = frozen ? 0 : dt;
    glm::vec3 jitter{0};
    if (l.stop > 0) {
        l.stop -= dt;
        animDt = 0;
        jitter = at(l.hitDir, 0) * std::sin(m_time * 140) * 0.045f;
    } else {
        l.flash = std::max(0.f, l.flash - dt * 9);
        for (float left = std::min(dt, 0.1f); left > 1e-5f; left -= 1.f / 120) { // springs back upright
            float h = std::min(left, 1.f / 120);
            l.leanVel += (-l.lean * 210.f - l.leanVel * 15.f) * h;
            l.lean += l.leanVel * h;
            l.squashVel += (-l.squash * 330.f - l.squashVel * 17.f) * h;
            l.squash = glm::clamp(l.squash + l.squashVel * h, -0.32f, 0.35f);
            l.twistVel += (-l.twist * 190.f - l.twistVel * 15.f) * h;
            l.twist = glm::clamp(l.twist + l.twistVel * h, -0.8f, 0.8f);
        }
        if (float n = glm::length(l.lean); n > 0.85f) l.lean *= 0.85f / n;
    }
    l.time += animDt;
    l.runT += animDt * l.speed / 5.5f;
    l.actT += animDt;
    l.hitT += animDt;
    l.cast = a.cast;
    bool casting = a.cast != CastState::None;
    l.castBlend = glm::clamp(l.castBlend + (casting ? animDt : -animDt) * 8, 0.f, 1.f);

    Pose pose;
    restPose(d, pose);
    vec2 lean = l.lean;
    if (alive) {
        applyAnimation(d, c.idle, l.time, true, 1, pose);
        // Legs follow the direction of travel, the body keeps facing the target
        float run = glm::clamp(l.speed / 2.5f, 0.f, 1.f);
        if (dt > 0 && step < 2 && step > 1e-4f) l.travel = glm::mix(l.travel, moved / step, 1 - std::exp(-dt * 16));
        float ahead = glm::dot(l.travel, dir), aside = l.travel.x * -dir.y + l.travel.y * dir.x;
        applyAnimation(d, c.run, l.runT, true, run, pose);
        applyAnimation(d, c.back, l.runT * 1.3f, true, run * glm::smoothstep(0.1f, 0.8f, -ahead), pose, &c.lowerBody);
        applyAnimation(d, c.strafe[aside > 0 ? 1 : 0], l.runT, true, run * glm::smoothstep(0.5f, 0.95f, std::abs(aside)), pose, &c.lowerBody);

        // Holding a spell: raised for a boulder, gathered in front for ice, levelled for beams, stretched out for sprays
        auto both = [&](int clip, float t, float w) { // legs join in when they are not busy running
            applyAnimation(d, clip, t, false, w, pose, &c.upperBody);
            applyAnimation(d, clip, t, false, w * (1 - run), pose, &c.lowerBody);
        };
        if (casting) l.held = a.cast, l.heldEarth = a.spell.has(Element::Earth);
        float tremble = 0.012f * std::sin(m_time * 53);
        switch (l.held) {
        case CastState::Charging: both(l.heldEarth ? c.raise : c.conjure, l.heldEarth ? 0.25f + std::min(a.castTime, 0.8f) * 0.65f + tremble : std::min(a.castTime, 0.9f) + tremble, l.castBlend); break;
        case CastState::Beam: both(c.beam, 0.56f + tremble, l.castBlend); break;
        case CastState::Spray: both(c.spray, 0.36f + tremble * 2, l.castBlend); break;
        default: break;
        }
        if (l.act >= 0) {
            float len = (l.actTo - l.actFrom) / l.actSpeed + l.actHold, w = glm::clamp(std::min(0.55f + l.actT * 14, (len - l.actT) * 6), 0.f, 1.f);
            if (w <= 0) l.act = -1;
            else both(l.act, l.actFrom + std::max(std::min(l.actT, 0.1f), l.actT - l.actHold) * l.actSpeed, w); // rests on the strongest pose
        }
        if (victory) {
            applyAnimation(d, c.cheer, l.time + float(a.id) * 0.37f, true, 1, pose);
            if (l.cheerT -= dt; l.cheerT < 0) {
                l.cheerT = 1.1f + 0.1f * float(a.id % 4);
                l.squashVel += 1.8f;
                l.spin = 0, l.hop = 0.4f, l.spinTime = 0.42f, l.actT = 0, l.act = -1;
                fx.scatter(Element::Shield, l.staff, {0, 0}, 7, 4, 0.13f, 0.8f);
                fx.flash(l.staff, elementColor(Element::Shield), 6, 6, 0.4f);
            }
        }
        if (l.hitAnim >= 0 && c.hit[l.hitAnim] >= 0) {
            float len = d.animations[size_t(c.hit[l.hitAnim])].duration;
            float w = glm::clamp(std::min(l.hitT * 25, (len - l.hitT) * 5), 0.f, 1.f) * l.hitWeight;
            applyAnimation(d, c.hit[l.hitAnim], l.hitT, false, w, pose, &c.upperBody);
        }
        if (l.sinceHit < 0.7f) // knocked off the feet as long as the push lasts
            applyAnimation(d, c.thrown[glm::dot(l.hitDir, dir) < 0 ? 0 : 1], 0.2f, false, glm::smoothstep(5.f, 9.f, l.speed) * 0.85f, pose);
        if (a.status & StChilled) lean += vec2(std::sin(m_time * 47), std::sin(m_time * 41 + 1)) * 0.016f; // shivers
        if (a.cast == CastState::Spray) lean -= dir * 0.10f;                                              // braces against the flames
        if (a.cast == CastState::Charging) lean -= dir * 0.13f * std::min(1.f, a.castTime);               // winds up
        if (dt > 0 && l.speed > 1 && step < 2) l.stride = glm::mix(l.stride, moved / dt * 0.018f, 1 - std::exp(-dt * 10)); // into the run
        else l.stride *= std::exp(-dt * 10);
        lean += l.stride;
    } else {
        l.deadT += animDt;
        applyAnimation(d, c.die[l.diedForward ? 1 : 0], l.deadT * (l.diedForward ? 1.9f : 1.f), false, 1, pose);
        if (l.deadT > 2.2f) return;
    }
    // Lean: tips the body towards a direction in the world
    float yaw = std::atan2(dir.x, dir.y); // glTF characters look along +z
    float sweep = a.cast == CastState::Spray ? 0.13f * std::sin(m_time * 7) : 0; // plays the stream from side to side
    if (float n = l.twist + sweep * l.castBlend; std::abs(n) > 1e-3f && c.bend[2] >= 0)
        for (int i : {1, 2}) pose[size_t(c.bend[i])].r = glm::angleAxis(-n * 0.5f, glm::vec3(0, 1, 0)) * pose[size_t(c.bend[i])].r;
    if (float n = glm::length(lean); n > 1e-3f && c.bend[0] >= 0) {
        glm::vec3 axis = glm::angleAxis(-yaw, glm::vec3(0, 1, 0)) * (glm::vec3(lean.y, 0, -lean.x) / n);
        const float share[4] = {0.30f, 0.40f, 0.35f, -0.25f};
        for (int i = 0; i < 4; ++i)
            if (c.bend[i] >= 0) pose[size_t(c.bend[i])].r = glm::angleAxis(n * share[i], axis) * pose[size_t(c.bend[i])].r;
    }
    std::vector<glm::mat4> globals;
    globalTransforms(d, pose, globals);

    float sink = alive || l.death != Element::None ? 0.f : std::max(0.f, l.deadT - 1.4f) * 1.5f;
    glm::mat4 base = glm::translate(glm::mat4(1), at(a.pos, 0.04f - sink) + jitter);
    if (l.fell >= 0 && !alive) { // over the edge: on in the direction of the push, tumbling down
        float t = l.deadT, depth = GapFill(l.fell) == GapFill::Void ? 7.f : 0.62f, y = 1.6f * t - 9 * t * t;
        vec2 on = l.fallDir * 1.5f * (1 - std::exp(-t * 3.5f));
        if (y < -depth && !l.landed) l.landed = true, fx.fell(a.pos + on, GapFill(l.fell), -depth);
        if (y < -depth - 1.7f) return;
        base[3] = glm::vec4(at(a.pos + on, y), 1);
        base = glm::translate(base, {0, 0.8f, 0});
        base = glm::rotate(base, t * 4.5f, glm::vec3(l.fallDir.y, 0, -l.fallDir.x) + glm::vec3(1e-4f, 0, 0));
        base = glm::translate(base, {0, -0.8f, 0});
    }
    float leap = alive ? glm::clamp(l.actT / l.spinTime, 0.f, 1.f) : 1.f, tall = alive ? 1 + l.squash : 1.f;
    base[3].y += l.hop * 4 * leap * (1 - leap);
    base = glm::rotate(base, yaw + l.spin * 2 * kPi * (1 - (1 - leap) * (1 - leap)), {0, 1, 0});
    base = glm::scale(base, glm::vec3(c.wizard ? 0.98f : 0.92f) * glm::vec3(1 / std::sqrt(tall), tall, 1 / std::sqrt(tall)));
    if (!c.dangles.empty()) swing(d, c.dangles, pose, base, animDt, l.cloth, globals);
    l.staff = c.staffTip >= 0 ? glm::vec3(base * globals[size_t(c.staffTip)][3]) : at(a.pos + dir * 0.8f, 1.3f);

    // What the crystal shows: the elements that are queued or being cast, one after the other
    const ElementSet& magic = casting ? a.spell : a.queue;
    glm::vec3 crystal(0.55f, 0.65f, 0.85f);
    float power = m_tune("light.staffIdle.power"), radius = m_tune("light.staffIdle.radius");
    if (!magic.empty()) {
        float x = std::fmod(m_time * 1.6f, float(magic.n));
        int i = int(x), k = (i + 1) % magic.n;
        crystal = glm::mix(elementColor(magic.e[size_t(i)]), elementColor(magic.e[size_t(k)]), glm::smoothstep(0.7f, 1.f, x - float(i)));
        power = m_tune("light.staffQueue.power") * (0.6f + 0.2f * float(magic.n)) * (casting ? 1.7f : 1.f);
        radius = m_tune("light.staffQueue.radius");
    }
    l.crystal = glm::mix(l.crystal, crystal * (magic.empty() ? 0.8f : 2.6f + 0.5f * float(magic.n)), 1 - std::exp(-dt * 12));

    // Death: burns to embers, or turns to stone and breaks
    float gone = 0, char_ = 0, stone = 0;
    glm::vec3 edge{0}, stoneColor{0.34f, 0.30f, 0.26f};
    if (!alive) {
        float all = std::max(0.2f, m_tune("death.dissolve"));
        if (l.death == Element::Fire) {
            char_ = glm::clamp(l.deadT / 0.25f, 0.f, 1.f);
            gone = glm::clamp((l.deadT - 0.15f) / all, 0.f, 1.f);
            edge = {5.0f, 1.3f, 0.18f};
            fx.deathByFire(a.pos, gone, dt);
        } else if (l.death == Element::Earth) {
            stone = 1;
            gone = glm::clamp((l.deadT - 0.05f) / (all * 0.6f), 0.f, 1.f);
        } else if (l.death == Element::Ice || l.death == Element::Cold) {
            stone = 1;
            stoneColor = {0.42f, 0.72f, 0.88f};
            edge = {0.5f, 1.4f, 1.9f};
            gone = glm::clamp((l.deadT - 0.10f) / (all * 0.45f), 0.f, 1.f);
        } else if (l.death != Element::None) {
            gone = glm::clamp((l.deadT - 0.12f) / (all * 0.8f), 0.f, 1.f);
            if (l.death == Element::Lightning) char_ = std::fmod(l.deadT, 0.09f) < 0.05f || l.deadT > 0.3f ? 1.f : 0.f, edge = {1.6f, 2.2f, 4.5f};
            else if (l.death == Element::Arcane) edge = {3.2f, 0.35f, 2.6f};
            else edge = {0.3f, 0.9f, 2.4f};
            fx.deathDust(a.pos, l.death, gone, dt);
        }
        if (gone >= 1) return;
    }

    static constexpr glm::vec3 kMetal[4] = {{0.86f, 0.74f, 0.50f}, {0.70f, 0.76f, 0.84f}, {0.80f, 0.50f, 0.30f}, {0.90f, 0.88f, 0.78f}}; // gold, silver, copper, ivory
    auto firstJoint = uint32_t(frame.joints.size());
    for (size_t i = 0; i < d.jointNodes.size(); ++i) frame.joints.push_back(globals[size_t(d.jointNodes[i])] * d.inverseBind[i]);
    uint32_t flags = MeshCharacter | (frozen ? uint32_t(MeshFrozen) : 0u) | (gone > 0 ? uint32_t(MeshDissolve) : 0u) | (alive && (a.status & StWet) ? uint32_t(MeshWet) : 0u) | (alive && !frozen && (a.status & StChilled) ? uint32_t(MeshFrost) : 0u);
    glm::vec3 glow = glm::vec3(l.flash * 0.9f * fx.flashScale) + (a.status & StBurning ? glm::vec3(0.10f, 0.03f, 0) : glm::vec3(0));
    for (size_t i = 0; i < c.model.prims.size(); ++i) {
        const ModelPrimitive& p = d.primitives[i];
        if (!(p.looks >> look & 1)) continue;
        if (p.part == Part::Original && c.hidden.contains(d.nodes[size_t(p.node)].name)) continue;
        MeshInstance m;
        m.prim = c.model.prims[i];
        m.model = p.skinned ? base : base * globals[size_t(p.node)];
        m.firstJoint = p.skinned ? firstJoint : ~0u;
        m.flags = flags;
        m.param = gone;
        m.tint = glm::vec4(color, 0);
        switch (p.part) {
        case Part::Original:
            if (c.wizard) m.flags |= MeshRecolor, m.tint = glm::vec4(color * 0.8f, 1);
            break;
        case Part::Cloth: m.tint = glm::vec4(color * 0.72f + 0.02f, 1); break;
        case Part::ClothDark: m.tint = glm::vec4(color * 0.24f + 0.012f, 1); break;
        case Part::Trim: m.tint = glm::vec4(kMetal[look % 4], 1); break;
        case Part::Leather: m.tint = glm::vec4(0.17f, 0.095f, 0.06f, 1); break;
        case Part::Wood: m.tint = glm::vec4(0.30f, 0.19f, 0.12f, 1); break;
        case Part::Crystal: m.tint = glm::vec4(0.1f, 0.1f, 0.12f, 1); break;
        }
        if (char_ > 0 || stone > 0) {
            m.flags &= ~uint32_t(MeshRecolor);
            glm::vec3 to = stone > 0 ? stoneColor : glm::vec3(0.02f, 0.016f, 0.016f);
            m.tint = p.part == Part::Original ? glm::vec4(to * 1.6f, 1) : glm::vec4(glm::mix(glm::vec3(m.tint), to, std::max(char_, stone)), 1);
        }
        m.glow = gone > 0 ? edge : p.part == Part::Crystal && alive ? l.crystal : glow;
        frame.meshes.push_back(m);
    }
    if (!alive) return;
    if (c.wizard) {
        fx.light(frame, l.staff, crystal, power, radius, me ? 0.8f : 0.6f, false);
        frame.particles.push_back({l.staff, magic.empty() ? 0.28f : 0.42f + 0.05f * float(magic.n), glm::vec4(crystal * 1.2f, magic.empty() ? 0.25f : 0.6f)});
    }

    // Ground marker: a ring for everyone, a pointer for ourselves
    glm::vec3 mark = color * (me ? 1.5f : 1.0f) + 0.04f;
    fxRing(frame, a.pos, 0.80f, 0.93f, 4, glm::vec4(mark, me ? 0.95f : c.wizard ? 0.75f : 0.22f), 0.07f, true);
    if (c.wizard) fxRing(frame, a.pos, 0.93f, 1.25f, 11, glm::vec4(mark, me ? 0.45f : 0.3f), 0.065f, true); // soft halo
    if (me) {
        vec2 side{-dir.y, dir.x};
        glm::vec3 tip = at(a.pos + dir * 1.55f, 0.08f), l1 = at(a.pos + dir * 1.10f + side * 0.28f, 0.08f), r1 = at(a.pos + dir * 1.10f - side * 0.28f, 0.08f);
        for (glm::vec3 p : {tip, l1, r1}) frame.fx.push_back({p, 4, {0, 0}, glm::vec4(mark, 0.95f)});
    }
    if (a.ward > 0 && !(a.status & StProtected)) { // a golden circle on the ground tells a ward from afar
        glm::vec3 tint = elementColor(Element::Shield);
        float pulse = 0.85f + 0.15f * std::sin(m_time * 4);
        fxRing(frame, a.pos, 1.18f, 1.30f, 4, glm::vec4(tint * 1.5f * pulse, 0.9f), 0.072f, true);
        fxRing(frame, a.pos, 1.30f, 1.80f, 11, glm::vec4(tint * 1.2f * pulse, 0.55f), 0.066f, true);
        fx.light(frame, at(a.pos, 1.4f), tint, 3.2f * pulse, 3.6f, 0.7f, false);
    }
    fx.selfShields(frame, a.id, a.pos, a.resistMask, dt);
    if (a.ward > 0 || (a.status & StProtected)) { // bubble made of upright rings
        glm::vec4 k = a.status & StProtected ? glm::vec4(0.45f, 0.55f, 0.8f, 0.35f) : glm::vec4(elementColor(Element::Shield) * 1.3f, 0.35f + 0.5f * a.ward / 30.f);
        int n = 14;
        bool ward = !(a.status & StProtected);
        float since = 1;
        if (auto w = fx.wardHit.find(a.id); w != fx.wardHit.end()) since = std::min(1.f, fx.time - w->second);
        if (ward) k = glm::vec4(kPi, 1.1f, since, 0.35f + 0.5f * a.ward / 30.f);
        for (int i = 0; i < n; ++i) {
            float a0 = 2 * kPi * float(i) / float(n), a1 = 2 * kPi * float(i + 1) / float(n);
            vec2 p = a.pos + dirFromAngle(a0) * 1.0f, q = a.pos + dirFromAngle(a1) * 1.0f;
            fxQuad(frame, at(p, 0.1f), at(q, 0.1f), at(q, 2.1f), at(p, 2.1f), ward ? 17.f : 2.f, {a0, 0}, {a1, 2}, k);
        }
    }
    // Queued elements circle the wizard as small glowing shapes that everyone can see
    if (!casting)
        for (int i = 0; i < a.queue.n; ++i) {
            ParticleInstance p;
            float ang = m_time * 2.6f + float(i) * 2 * kPi / float(a.queue.n);
            Element e = a.queue.e[size_t(i)];
            p.pos = at(a.pos + dirFromAngle(ang) * 1.12f, 1.15f + 0.12f * std::sin(m_time * 3 + float(i) * 2));
            float pop = i == a.queue.n - 1 ? l.queuePop : 0;
            p.pos.y += 0.35f * pop;
            p.size = 0.21f * (1 + 1.3f * pop);
            p.color = glm::vec4(elementColor(e) * 2.4f, 1);
            p.shape = uint32_t(e);
            p.additive = 0.2f;
            frame.particles.push_back(p);
            frame.particles.push_back({p.pos, 0.42f, glm::vec4(elementColor(e) * 0.9f, 0.45f)});
        }
    if (frozen)
        for (int i = 0; i < 9; ++i) { // ice has grown up around the body
            float ang = float(i) * kPi * 2 / 9 + 0.4f + float(a.id);
            vec2 d = dirFromAngle(ang);
            fx.crystal(frame, at(a.pos + d * 0.62f, -0.15f), glm::normalize(at(-d * 0.16f, 1)), 1.2f + 0.45f * float(i * 7 % 3), 1.7f, {0.05f, 0.19f, 0.27f}, ang);
        }
}

} // namespace wz
