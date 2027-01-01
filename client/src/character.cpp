// Wizards and dummies: loading, animation layers, hit reactions, cloth, colours, deaths.
#include "log.hpp"
#include "scene.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace wz {

ModelData placeholderModel(glm::vec3 lo, glm::vec3 hi, glm::vec3 color);

const Scene::Character& Scene::body(const ActorState& a) const {
    switch (a.foe) {
    case Foe::Frostbinder: case Foe::Mender: return m_foes[0];
    case Foe::Bulwark: case Foe::Rusher: return m_foes[1];
    case Foe::Sapper: return m_foes[2];
    case Foe::Lich: return m_foes[3];
    default: return a.status & StDummy ? m_dummy : m_wizard;
    }
}
// Bones of different ages, so that the enemies also differ in colour. a = how strong
static glm::vec4 boneTint(Foe f) {
    switch (f) {
    case Foe::Thrower: return {1.0f, 0.80f, 0.58f, 0.75f};
    case Foe::Frostbinder: return {0.34f, 0.62f, 1.05f, 0.90f};
    case Foe::Bulwark: return {0.70f, 0.62f, 0.66f, 0.80f};
    case Foe::Sapper: return {1.15f, 0.50f, 0.42f, 0.80f};
    case Foe::Mender: return {0.55f, 1.15f, 0.60f, 0.85f};
    case Foe::Rusher: return {1.45f, 0.62f, 0.22f, 0.88f};
    case Foe::Lich: return {0.80f, 1.05f, 0.88f, 0.70f};
    default: return {0.8f, 0.8f, 0.8f, 0};
    }
}
static constexpr glm::vec3 kGrave{0.30f, 1.0f, 0.55f}; // the light of the dead
// Every kind of enemy has one colour of its own: eyes and the ring on the ground
static glm::vec3 foeAccent(Foe f) {
    switch (f) {
    case Foe::Thrower: return {1.0f, 0.62f, 0.20f};
    case Foe::Frostbinder: return {0.40f, 0.85f, 1.25f};
    case Foe::Bulwark: return {1.1f, 0.80f, 0.18f};
    case Foe::Sapper: return {1.1f, 0.08f, 0.45f};
    case Foe::Mender: return {0.25f, 1.1f, 0.25f};
    case Foe::Rusher: return {1.25f, 0.28f, 0.04f};
    default: return kGrave;
    }
}

Scene::Character Scene::loadCharacter(const std::filesystem::path& file, ModelData d, bool wizard, const Character* clips) {
    Character c;
    c.wizard = wizard;
    if (d.primitives.empty()) {
        missing.push_back(file.string());
        d = placeholderModel({-0.4f, 0, -0.4f}, {0.4f, 2, 0.4f}, {0.7f, 0.7f, 0.7f});
    }
    // Keep only the animations the game uses
    static const std::set<std::string> used = {"Idle", "Running_A", "Walking_A", "Jump_Idle", "Running_Strafe_Left", "Running_Strafe_Right", "Walking_Backwards", "Spellcasting", "Spellcast_Long", "Spellcast_Shoot", "Spellcast_Raise",
                                               "2H_Melee_Attack_Chop", "2H_Melee_Attack_Slice", "2H_Melee_Attack_Stab", "Cheer", "Death_A", "Death_B", "Hit_A", "Hit_B", "Dodge_Backward", "Dodge_Forward"};
    std::erase_if(d.animations, [](const Animation& a) { return !used.contains(a.name); });
    if (clips && d.animations.empty()) { // the same bones by name
        std::map<std::string, int> nodes;
        for (size_t i = 0; i < d.nodes.size(); ++i) nodes[d.nodes[i].name] = int(i);
        for (Animation a : clips->model.data.animations) {
            for (AnimChannel& k : a.channels) {
                auto it = nodes.find(clips->model.data.nodes[size_t(k.node)].name);
                k.node = it == nodes.end() ? -1 : it->second;
            }
            std::erase_if(a.channels, [](const AnimChannel& k) { return k.node < 0; });
            d.animations.push_back(std::move(a));
        }
    }
    if (wizard) {
        c.dangles = dressWizard(d, clips != nullptr);
        if (!c.dangles.empty()) c.hidden = replacedMageParts();
    }
    c.idle = d.findAnimation("Idle");
    c.run = d.findAnimation("Running_A");
    c.walk = d.findAnimation("Walking_A");
    c.air = d.findAnimation("Jump_Idle");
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
        if (auto it = m_looks.find(v.actor); it != m_looks.end() && it->second.alive) startAction(it->second, it->second.body ? *it->second.body : m_wizard, v, dirFromAngle(it->second.facing));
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
    case CastKind::Self:
        if (!v.spell.empty() && !v.spell.has(Element::Shield) && !v.spell.has(Element::Life)) { // a burst: staff rammed into the ground
            act(c.slam, 0.55f, 1.45f, 1.5f, 0.12f);
            l.squashVel -= 4.2f;
            l.leanVel += dir * recoil * 0.8f;
            break;
        }
        act(c.raise, 0.62f, 1.4f, 1.3f); // rises and turns once with the staff held high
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

// Larger, in the colour of its element, which circles around it: everybody sees what will come out of it
void Scene::champion(const ActorState& a, float size) {
    const glm::vec3 c = elementColor(a.aspect);
    const float pulse = 0.8f + 0.2f * std::sin(m_time * 4 + float(a.id));
    fx.light(frame, at(a.pos, 1.3f * size), c, 5.5f * pulse, 5, 0.7f, false);
    fxRing(frame, a.pos, 0.98f * size, 1.5f * size, 11, glm::vec4(c * 1.4f * pulse, 0.7f), 0.066f, true);
    fxDecal(frame, a.pos, 1.45f * size, -m_time * 0.7f, 10, glm::vec4(c * 1.3f, 0.75f), 0.072f);
    for (int i = 0; i < 5; ++i) {
        const float t = std::fmod(m_time * 0.6f + float(i) * 0.2f, 1.f), turn = m_time * 1.7f + float(i) * 1.257f;
        frame.particles.push_back({at(a.pos + dirFromAngle(turn) * (0.95f - 0.35f * t) * size, 0.15f + 2.3f * size * t), 0.36f * (1 - t) + 0.08f, glm::vec4(c * 1.7f, 0.85f * (1 - t))});
    }
}

// Somebody is about to burst around itself: how far it will reach, and how much time is left to get out
void Scene::burstRing(const ActorState& a, float since) {
    auto whole = [&](Magick m) { return sameElements(a.queue, gd->magickElements[size_t(m)]); };
    const float r = whole(Magick::FrostNova) ? gd->nova.radius : whole(Magick::Earthquake) ? gd->earthquake.radius : gd->area.radius;
    const float full = a.foe == Foe::Lich ? gd->night.burstWarning : gd->foe(a.foe).warning, k = glm::clamp(since / full, 0.f, 1.f);
    glm::vec3 c{0};
    for (int i = 0; i < a.queue.n; ++i) c += elementColor(a.queue.e[size_t(i)]) / float(a.queue.n);
    const float in = std::min(1.f, since * 6), blink = k > 0.65f ? 0.75f + 0.25f * std::sin(m_time * 34) : 1.f;
    fxRing(frame, a.pos, r - 0.12f, r, 4, glm::vec4(glm::mix(c, glm::vec3(1.6f, 0.5f, 0.2f), 0.4f) * 1.6f * blink, 0.95f * in), 0.076f);
    fxRing(frame, a.pos, 0, r * k, 6, glm::vec4(c * 0.9f, 0.30f * in), 0.068f);
    fxRing(frame, a.pos, std::max(0.f, r * k - 0.35f), r * k, 11, glm::vec4(c * 1.6f, 0.75f * in), 0.07f);
    fx.light(frame, at(a.pos, 0.8f), c, 7 * k, r * 1.3f, 0.7f, false);
}

void Scene::drawWizard(const ActorState& a, Look& l, const Character& c, glm::vec3 color, const WizardLook& look, bool me, bool victory, float dt) {
    const ModelData& d = c.model.data;
    bool alive = a.status & StAlive, frozen = a.status & StFrozen;
    vec2 dir = dirFromAngle(a.facing);
    const float size = gd->foeSize(a.foe, a.aspect);
    const bool foe = a.foe != Foe::None;
    l.body = &c;
    if (!l.seen || alive != l.alive) {
        if (alive && foe) l.born = 0;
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
            l.fallDir = l.sinceHit < 1 && glm::length(l.hitDir) > 0.1f ? glm::normalize(l.hitDir) : -dir;
            for (l.room = 0; l.room < 3 && !m_arena->blocked(a.pos + l.fallDir * (l.room + 0.25f), 0.4f);) l.room += 0.25f;
            fx.killedBy.erase(k);
        }
    }
    if (alive && l.frozen && !frozen) { // breaks out of the ice
        fx.scatter(Element::Ice, at(a.pos, 0.7f), {0, 0}, 16, 5, 0.28f, 0.6f);
        fx.sound("iceShatter", Sound::IceShatter, a.pos, 0.9f, 0.9f);
        l.squash = -0.12f, l.squashVel = 3;
    }
    l.frozen = frozen;
    l.born += dt;
    l.raising = a.state & FoeRaising ? l.raising + dt : 0.f;
    l.bursting = alive && a.state & FoeBursting ? l.bursting + dt : 0.f;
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
        if (a.foe == Foe::Lich) {} // floats
        else if (!wading && !c.wizard) fx.sound("boneStep", Sound::BoneStep, a.pos, 1, 1 / size);
        else fx.sound(wading ? "stepWater" : "step", wading ? Sound::StepWater : Sound::Step, a.pos, me ? 1.f : 0.8f);
        if (wading) fx.ripple(a.pos, 0.35f);
        else if (l.speed > 5) fx.dust(a.pos - moved * 2.f, 1, 0.5f, 0.28f, 0.45f);
    }
    if (a.queue.n > l.queued) l.queuePop = 1;
    if (alive && foe && a.queue.n > 0 && l.queued == 0) { // everyone warns in their own voice
        static constexpr Sound voices[] = {Sound::Count, Sound::FoeThrower, Sound::FoeFrost, Sound::FoeBulwark, Sound::FoeSapper, Sound::FoeFrost, Sound::FoeBulwark, Sound::LichCast};
        static constexpr float pitch[] = {1, 1, 1, 1, 1, 1.35f, 1.4f, 1};
        static_assert(std::size(voices) == size_t(kFoeCount) && std::size(pitch) == size_t(kFoeCount));
        fx.sound(a.foe == Foe::Lich ? "lichVoice" : "foeVoice", voices[size_t(a.foe)], a.pos, 1, pitch[size_t(a.foe)] * (a.aspect != Element::None ? 0.75f : 1.f));
    }
    if (alive && l.raising > 0) fx.soundLoop("lichCall", Sound::LichCall, 9100 + a.id, a.pos, std::min(1.f, l.raising * 3));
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
        applyAnimation(d, c.walk, l.runT * 1.6f, true, run * (1 - glm::smoothstep(2.2f, 3.6f, l.speed)), pose); // slow: steps instead of a run in slow motion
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
        if (l.raising > 0) both(c.cheer, 0.55f + 0.08f * std::sin(m_time * 5), std::min(1.f, l.raising * 5)); // both arms to the sky
        if (a.state & FoeBroken) both(c.hit[0], 0.18f + 0.05f * std::sin(m_time * 9), 1), lean -= dir * 0.35f;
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
        if (dt > 0) { // into the start, back when stopping: weight that has to be moved
            const vec2 vel = step < 2 ? moved / dt : vec2(0);
            l.vel = glm::mix(l.vel, vel, 1 - std::exp(-dt * 24));
            l.lag = glm::mix(l.lag, l.vel, 1 - std::exp(-dt * 7));
        }
        if (vec2 pull = (l.vel - l.lag) * 0.050f; l.sinceHit > 0.5f) lean += pull * std::min(1.f, 0.24f / std::max(glm::length(pull), 1e-3f));
    } else if (l.fell >= 0) { // legs and arms look for something to hold on to
        l.deadT += animDt;
        applyAnimation(d, c.air, l.deadT, true, 1, pose);
        applyAnimation(d, c.run, l.deadT * 2.6f, true, 0.8f, pose, &c.lowerBody);
        applyAnimation(d, c.cheer, 0.45f + 0.16f * std::sin(l.deadT * 21), false, 0.85f, pose, &c.upperBody);
    } else {
        l.deadT += animDt;
        const float t = l.deadT;
        const int back = c.thrown[glm::dot(l.fallDir, dir) < 0 ? 0 : 1];
        switch (l.death) {
        case Element::Ice: case Element::Cold: applyAnimation(d, c.idle, l.time - t, true, 1, pose); break; // stands there until it breaks
        case Element::Arcane: // torn upwards, arms wide
            applyAnimation(d, c.air, t, true, 1, pose);
            applyAnimation(d, c.cheer, 0.55f, false, std::min(1.f, t * 8), pose, &c.upperBody);
            break;
        case Element::Lightning: // every muscle at once
            applyAnimation(d, c.cheer, 0.5f + 0.10f * std::sin(m_time * 71), false, 1, pose);
            applyAnimation(d, c.die[0], std::max(0.f, t - 0.4f) * 1.5f, false, glm::smoothstep(0.4f, 0.6f, t), pose);
            break;
        case Element::Earth: applyAnimation(d, back, 0.2f, false, 1, pose); break;
        case Element::Fire: // beats at the flames, then goes down
            applyAnimation(d, c.die[l.diedForward ? 1 : 0], t * 1.1f, false, 1, pose);
            applyAnimation(d, c.cheer, 0.45f + 0.14f * std::sin(t * 24), false, 1 - glm::smoothstep(0.35f, 0.75f, t), pose, &c.upperBody);
            break;
        default: applyAnimation(d, c.die[l.diedForward ? 1 : 0], t * (l.diedForward ? 1.9f : 1.f), false, 1, pose);
        }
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
    glm::mat4 base = glm::translate(glm::mat4(1), at(a.pos, 0.04f - sink - (l.born < 0.45f ? 1.7f * size * (1 - l.born / 0.45f) * (1 - l.born / 0.45f) : 0.f)) + jitter);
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
    vec2 rest = a.pos; // where the body is
    float whirl = 0, shrink = 1;
    if (!alive && l.fell < 0 && l.death != Element::None) {
        const float t = l.deadT;
        float far_ = 0, up = 0, tip = 0;
        if (l.death == Element::Earth) far_ = 2.6f * (1 - std::exp(-t * 5)), up = std::max(0.f, 3.2f * t - 7.5f * t * t), tip = std::min(1.35f, t * 4.2f);
        else if (l.death == Element::Water || l.death == Element::Steam) far_ = 2.4f * (1 - std::exp(-t * 3.5f)); // swept away
        else if (l.death == Element::Fire) far_ = 0.7f * (1 - std::exp(-t * 3));
        else if (l.death == Element::Lightning) up = 0.35f * glm::smoothstep(0.f, 0.08f, t) * (1 - glm::smoothstep(0.38f, 0.52f, t)), jitter = t < 0.4f ? at(vec2(std::sin(m_time * 151), std::sin(m_time * 173)) * 0.05f, 0) : glm::vec3(0);
        else if (l.death == Element::Arcane) up = 1.25f * glm::smoothstep(0.f, 0.6f, t), whirl = 2.2f * t * t, shrink = 1 - 0.9f * glm::smoothstep(0.35f, 0.95f, t); // drawn into a point
        rest += l.fallDir * std::min(far_, l.room);
        base[3] = glm::vec4(at(rest, 0.04f + up) + jitter, 1);
        if (tip > 0) base = glm::rotate(base, tip, glm::vec3(l.fallDir.y, 0, -l.fallDir.x) + glm::vec3(1e-4f, 0, 0));
        if (shrink < 1) base = glm::translate(base, {0, 1 - shrink, 0});
    }
    float leap = alive ? glm::clamp(l.actT / l.spinTime, 0.f, 1.f) : 1.f, tall = alive ? 1 + l.squash : 1.f;
    base[3].y += l.hop * 4 * leap * (1 - leap);
    base = glm::rotate(base, yaw + (whirl + l.spin * (1 - (1 - leap) * (1 - leap))) * 2 * kPi, {0, 1, 0});
    base = glm::scale(base, glm::vec3((c.wizard ? 0.98f : 0.92f) * size * shrink) * glm::vec3(1 / std::sqrt(tall), tall, 1 / std::sqrt(tall)));
    if (!c.dangles.empty()) swing(d, c.dangles, pose, base, animDt, l.cloth, globals);
    l.staff = c.staffTip >= 0 ? glm::vec3(base * globals[size_t(c.staffTip)][3]) : at(a.pos + dir * 0.8f * size, 1.3f * size);

    // What the crystal shows: the elements that are queued or being cast, one after the other
    const ElementSet& magic = casting ? a.spell : a.queue;
    glm::vec3 crystal = foe ? kGrave : glm::vec3(0.55f, 0.65f, 0.85f);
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
            fx.deathByFire(rest, gone, dt);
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
            fx.deathDust(rest, l.death, gone, dt);
        }
        if (gone >= 1) return;
    }

    static constexpr glm::vec3 kMetal[4] = {{0.86f, 0.74f, 0.50f}, {0.70f, 0.76f, 0.84f}, {0.80f, 0.50f, 0.30f}, {0.90f, 0.88f, 0.78f}}; // gold, silver, copper, ivory: the metal goes with the staff
    static constexpr glm::vec3 kAccent[kRobes] = {{0.80f, 0.74f, 0.60f}, {0.016f, 0.015f, 0.022f}, {0.85f, 0.50f, 0.07f}, {0.24f, 0.10f, 0.04f}}; // ivory, black, gold, brown: the second colour goes with the robe
    auto firstJoint = uint32_t(frame.joints.size());
    for (size_t i = 0; i < d.jointNodes.size(); ++i) frame.joints.push_back(globals[size_t(d.jointNodes[i])] * d.inverseBind[i]);
    uint32_t flags = MeshCharacter | (frozen ? uint32_t(MeshFrozen) : 0u) | (gone > 0 ? uint32_t(MeshDissolve) : 0u) | (alive && (a.status & StWet) ? uint32_t(MeshWet) : 0u) | (alive && !frozen && (a.status & StChilled) ? uint32_t(MeshFrost) : 0u);
    glm::vec3 glow = glm::vec3(l.flash * 0.9f * fx.flashScale) + (a.status & StBurning ? glm::vec3(0.10f, 0.03f, 0) : glm::vec3(0));
    for (size_t i = 0; i < c.model.prims.size(); ++i) {
        const ModelPrimitive& p = d.primitives[i];
        if (p.wear == Wear::Hat ? p.variant != look.hat : p.wear == Wear::Emblem ? p.variant != look.emblem : p.wear == Wear::Robe ? p.variant != look.robe : p.wear == Wear::Staff && p.variant != look.staff) continue;
        if (p.part == Part::Original && c.hidden.contains(d.nodes[size_t(p.node)].name)) continue;
        MeshInstance m;
        m.prim = c.model.prims[i];
        m.model = p.skinned ? base : base * globals[size_t(p.node)];
        m.firstJoint = p.skinned ? firstJoint : ~0u;
        m.flags = flags;
        m.param = gone;
        m.tint = glm::vec4(color, 0);
        if (foe) m.tint = boneTint(a.foe);
        if (a.aspect != Element::None) m.tint = glm::vec4(glm::mix(glm::vec3(m.tint), elementColor(a.aspect) * 1.1f, 0.45f), 0.9f);
        if (a.foe == Foe::Mender && (d.nodes[size_t(p.node)].name == "Skeleton_Mage_Hat" || d.nodes[size_t(p.node)].name == "Skeleton_Mage_Body")) m.flags |= MeshRecolor, m.tint = {0.20f, 0.52f, 0.26f, 2}; // green: the one who heals
        if (a.foe == Foe::Frostbinder && (d.nodes[size_t(p.node)].name == "Skeleton_Mage_Hat" || d.nodes[size_t(p.node)].name == "Skeleton_Mage_Body")) m.flags |= MeshRecolor, m.tint = {0.13f, 0.34f, 0.46f, 2}; // the blue-grey of deep ice, with pale bones under it
        switch (p.part) {
        case Part::Original:
            if (c.wizard && !foe) m.flags |= MeshRecolor, m.tint = glm::vec4(color * 0.8f, 1);
            break;
        case Part::Cloth: m.tint = glm::vec4(color * 0.72f + 0.02f, 1), m.flags |= MeshCloth; break;
        case Part::ClothDark: m.tint = glm::vec4(color * 0.24f + 0.012f, 1), m.flags |= MeshCloth; break;
        case Part::Trim: m.tint = glm::vec4(kMetal[look.staff % 4] * 0.8f, 1), m.flags |= MeshMetal; break;
        case Part::Accent: m.tint = glm::vec4(kAccent[look.robe % kRobes], 1), m.flags |= MeshCloth; break;
        case Part::Leather: m.tint = glm::vec4(0.17f, 0.095f, 0.06f, 1); break;
        case Part::Wood: m.tint = glm::vec4(0.30f, 0.19f, 0.12f, 1); break;
        case Part::Crystal: m.tint = glm::vec4(0.1f, 0.1f, 0.12f, 1), m.flags |= MeshIce; break;
        }
        if (char_ > 0 || stone > 0) {
            m.flags &= ~(MeshRecolor | kMaterials);
            glm::vec3 to = stone > 0 ? stoneColor : glm::vec3(0.02f, 0.016f, 0.016f);
            m.tint = p.part == Part::Original ? glm::vec4(to * 1.6f, 1) : glm::vec4(glm::mix(glm::vec3(m.tint), to, std::max(char_, stone)), 1);
        }
        m.glow = gone > 0 ? edge : p.part == Part::Crystal && alive ? l.crystal : glow;
        if (foe && alive && d.nodes[size_t(p.node)].name.ends_with("_Eyes")) m.glow = foeAccent(a.foe) * (a.foe == Foe::Lich ? 2.2f : 2.8f), m.tint = {0, 0, 0, 1}; // burning eyes
        frame.meshes.push_back(m);
    }
    if (!alive) return;
    if (c.wizard) {
        fx.light(frame, l.staff, crystal, power, radius, me ? 0.8f : 0.6f, false);
        frame.particles.push_back({l.staff, magic.empty() ? 0.28f : 0.42f + 0.05f * float(magic.n), glm::vec4(crystal * 1.2f, magic.empty() ? 0.25f : 0.6f)});
    }

    // Ground marker: a ring for everyone, a pointer for ourselves
    glm::vec3 mark = foe ? foeAccent(a.foe) : color * (me ? 1.5f : 1.0f) + 0.04f;
    if (foe) { // teeth that point outwards: nobody takes them for a wizard, in whatever colour
        fxRing(frame, a.pos, 0, 0.84f * size, 6, glm::vec4(mark * 0.35f, 0.30f), 0.064f, true);
        fxRing(frame, a.pos, 0.80f * size, 1.16f * size, 30, glm::vec4(mark * 1.15f, 0.85f), 0.07f, true);
    } else fxRing(frame, a.pos, 0.80f * size, 0.93f * size, 4, glm::vec4(mark, me ? 0.95f : c.wizard ? 0.75f : 0.22f), 0.07f, true);
    if (c.wizard) fxRing(frame, a.pos, 0.93f * size, 1.25f * size, 11, glm::vec4(mark, me ? 0.45f : 0.3f), 0.065f, true); // soft halo
    if (a.foe == Foe::Mender) fx.light(frame, at(a.pos, 1.6f * size), elementColor(Element::Life), 2.4f + 0.5f * std::sin(m_time * 2.4f + float(a.id)), 3.4f, 0.6f, false);
    if (a.foe == Foe::Rusher) fx.light(frame, at(a.pos, 1.0f * size), {1.0f, 0.42f, 0.10f}, 2.6f + 0.8f * std::sin(m_time * 11 + float(a.id)), 3.2f, 0.6f, false);
    if (a.aspect != Element::None) champion(a, size);
    if (l.bursting > 0) burstRing(a, l.bursting);
    if (a.foe == Foe::Lich) {
        const float pulse = 0.8f + 0.2f * std::sin(m_time * 3);
        glm::vec3 aura = a.state & FoePhase3 ? glm::vec3(0.75f, 0.25f, 1.0f) : a.state & FoePhase2 ? glm::vec3(0.30f, 0.70f, 1.0f) : kGrave;
        fx.light(frame, at(a.pos, 2.2f), aura, 5 * pulse, 6, 0.7f, false);
        fxRing(frame, a.pos, 1.25f, 1.9f, 11, glm::vec4(aura * pulse, 0.5f), 0.064f, true);
        if (l.raising > 0) { // hurt it now: the ring closes until the others are there
            const float k = std::min(1.f, l.raising / gd->night.raiseTime);
            fxRing(frame, a.pos, 3.4f * (1 - k) + 1.2f, 3.4f * (1 - k) + 1.45f, 4, glm::vec4(kGrave * 1.8f, 0.95f), 0.074f, true);
            fxDecal(frame, a.pos, 2.6f, m_time * 0.9f, 10, glm::vec4(kGrave * 1.3f, 0.7f), 0.072f);
            fx.light(frame, at(a.pos, 0.6f), kGrave, 9 * (0.4f + k), 8, 0.8f, false);
            for (int i = 0; i < 5; ++i) { // souls on their way up
                const float t = std::fmod(m_time * 0.7f + float(i) * 0.2f, 1.f), turn = m_time * 2 + float(i) * 1.26f;
                frame.particles.push_back({at(a.pos + dirFromAngle(turn) * (1.7f - t), 0.2f + 3.4f * t), 0.5f * (1 - t) + 0.1f, glm::vec4(kGrave * 1.6f, 0.8f * (1 - t))});
            }
        }
        if (a.state & FoeBroken) // dazed: stars around the crown
            for (int i = 0; i < 4; ++i) frame.particles.push_back({at(a.pos + dirFromAngle(m_time * 5 + float(i) * 1.57f) * 0.8f, 3.1f), 0.3f, glm::vec4(elementColor(Element::Shield) * 1.6f, 0.9f)});
    }
    if (me) {
        vec2 side{-dir.y, dir.x};
        glm::vec3 tip = at(a.pos + dir * 1.55f, 0.08f), l1 = at(a.pos + dir * 1.10f + side * 0.28f, 0.08f), r1 = at(a.pos + dir * 1.10f - side * 0.28f, 0.08f);
        for (glm::vec3 p : {tip, l1, r1}) frame.fx.push_back({p, 4, {0, 0}, glm::vec4(mark, 0.95f)});
    }
    fx.selfShields(frame, a.id, a.pos, a.resistMask, dt);
    if (a.status & StProtected) { // bubble made of upright rings
        const int n = 14;
        for (int i = 0; i < n; ++i) {
            float a0 = 2 * kPi * float(i) / float(n), a1 = 2 * kPi * float(i + 1) / float(n);
            vec2 p = a.pos + dirFromAngle(a0) * size, q = a.pos + dirFromAngle(a1) * size;
            fxQuad(frame, at(p, 0.1f), at(q, 0.1f), at(q, 2.1f * size), at(p, 2.1f * size), 2.f, {a0, 0}, {a1, 2}, glm::vec4(0.45f, 0.55f, 0.8f, 0.35f));
        }
    }
    // Queued elements circle the wizard as small glowing shapes that everyone can see
    if (!casting)
        for (int i = 0; i < a.queue.n; ++i) {
            ParticleInstance p;
            float ang = m_time * 2.6f + float(i) * 2 * kPi / float(a.queue.n);
            Element e = a.queue.e[size_t(i)];
            p.pos = at(a.pos + dirFromAngle(ang) * 1.12f * size, 1.15f * size + 0.12f * std::sin(m_time * 3 + float(i) * 2));
            float pop = i == a.queue.n - 1 ? l.queuePop : 0;
            p.pos.y += 0.35f * pop;
            p.size = (foe ? 0.29f : 0.21f) * (1 + 1.3f * pop); // what an enemy is up to has to be seen
            p.color = glm::vec4(elementColor(e) * 2.4f, 1);
            p.shape = uint32_t(e);
            p.additive = 0.2f;
            frame.particles.push_back(p);
            frame.particles.push_back({p.pos, 0.42f, glm::vec4(elementColor(e) * 0.9f, 0.45f)});
        }
    l.frost = !alive || frozen ? 0.f : glm::mix(l.frost, float(a.frost) / 255, 1 - std::exp(-dt * 14));
    if (const float ice = frozen ? 1.f : l.frost; ice > 0.03f)
        for (int i = 0; i < 9; ++i) { // ice has grown up around the body, or is about to: the higher it stands, the closer they are to being frozen
            float ang = float(i) * kPi * 2 / 9 + 0.4f + float(a.id);
            vec2 d = dirFromAngle(ang);
            const float high = frozen ? 1.f : 0.12f + 0.55f * ice;
            fx.crystal(frame, at(a.pos + d * 0.62f, -0.15f), glm::normalize(at(-d * 0.16f, 1)), (1.2f + 0.45f * float(i * 7 % 3)) * high, 1.7f * (frozen ? 1.f : 0.5f + 0.4f * ice), {0.05f, 0.19f, 0.27f}, ang);
        }
}

} // namespace wz
