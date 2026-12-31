#include "gallery.hpp"
#include <SDL3/SDL.h>
#include <format>
#include <imgui.h>

namespace wz {

using Show = Gallery::Show;

// Nobody has to wait or walk for long, so that all eight are on the screen most of the time
static GameData rules(GameData gd, const Show& show) {
    if (show.kind == Show::Fight) gd.tdm.respawnDelay = 1;
    if (show.kind != Show::Spells) gd.countdown = 0;
    return gd;
}
static std::vector<Match::Entrant> entrants(const Show& show) {
    std::vector<Match::Entrant> v;
    for (int i = 0; i < (show.kind == Show::Spells ? 1 : std::clamp(show.wizards, 1, kMaxPlayers)); ++i) {
        const u32 seed = show.seed * 100 + u32(i);
        if (show.kind == Show::Match) v.push_back({u8(i), u8(isNight(show.mode) ? 0 : i % 2), botMagicks(seed, 3), BotLevel::Hard});
        else v.push_back({u8(i), u8(i % 2)});
    }
    return v;
}

Gallery::Gallery(const GameData& gd, const Arena& arena, Scene& scene, const Show& show)
    : m_scene(scene), m_show(show),
      m_match(rules(gd, show), arena, show.kind == Show::Spells ? Mode::Sandbox : show.kind == Show::Match ? show.mode : Mode::TeamDeathmatch, {10000, 100000, 0, 100000}, entrants(show), show.seed) {
    m_match.botsAlone = true;
    if (show.kind != Show::Spells)
        for (const Match::Entrant& p : entrants(show)) {
            RosterEntry& e = m_fighters.emplace_back();
            e.slot = p.slot;
            e.team = p.team;
        }
    if (show.kind == Show::Match || show.kind == Show::Stage) {
        m_match.tick();
        m_now = m_before = makeSnapshot(m_match, 0);
        return;
    }
    if (show.kind == Show::Fight) {
        for (float r = 0; r < arena.extent() && m_ring == vec2(0) && (r > 0 || arena.blocked({0, 0}, 1.2f)); r += 1) // the free place closest to the middle
            for (int i = 0; i < 24 && m_ring == vec2(0); ++i)
                if (vec2 p = dirFromAngle(2 * kPi * float(i) / 24) * r; !arena.blocked(p, 1.2f)) m_ring = p;
        for (u8 i = 0; i < kMaxPlayers; ++i) {
            m_bots.emplace_back(show.seed * 100 + i);
            m_down[i] = true; // to be placed in the ring
        }
        m_match.tick();
        m_now = m_before = makeSnapshot(m_match, 0);
        return;
    }
    for (int i = 0; i < 3; ++i) spell.add(Element::Fire);
    m_match.tick();
    m_now = m_before = makeSnapshot(m_match, 0);
    restart();
}

// Puts everybody back in place for the next repetition.
void Gallery::restart() {
    m_time = 0;
    m_pressed = m_released = false;
    World& w = m_match.world;
    w.clearSpells();
    // A clear lane: wizard on the left, the first dummy in the line of fire, a second one behind it
    vec2 from{-2.2f, -7.f};
    int n = 0;
    m_target = kNoActor;
    for (u8 i = 0; i < kMaxActors; ++i) {
        Actor& a = w.actors[i];
        if (!a.used) continue;
        vec2 pos = i == 0 ? from : n == 0 ? from + (mirror ? vec2(4, distance) : vec2(distance, 0)) : n == 1 ? from + vec2(distance + 1.8f, 1.5f) : a.core.pos;
        if (i != 0) {
            if (n == 0) m_target = i;
            ++n;
        }
        if (i == 0 || n <= 2 || !a.core.alive) {
            bool respawn = !a.core.alive;
            if (respawn) w.spawn(i, {pos, kPi});
            a.core.pos = pos;
            a.history.fill(pos);
            a.core.push = {};
            a.core.facing = i == 0 ? 0 : kPi;
        }
        a.health = i == 0 ? m_match.gd.wizard.health : lethal ? 1.f : m_match.gd.sandbox.dummyHealth;
        a.wet = a.burn = a.core.chill = a.core.freeze = a.core.haste = a.freezeImmune = a.frost = a.regenTime = a.protect = a.core.cooldown = 0;
        a.resistMask = 0;
        a.core.queue.clear();
        a.core.cast = CastState::None;
        a.core.castWant = 0;
        a.core.magickCd = {};
        a.shownDamage = 0;
        a.sustained = {};
    }
    if (mirror) w.structures.push_back({60000, 0, StructureKind::Barrier, {}, {from + vec2(4, 0), kPi / 4, {m_match.gd.barriers.carriedHalf, m_match.gd.barrier.halfThickness}}, m_match.gd.barrier.health, 20});
    for (int i = 0; i < walls; ++i) {
        float a = 2 * kPi * float(i) / float(walls);
        w.structures.push_back({u16(60001 + i), 0, StructureKind::SolidWall, {}, {from + vec2(distance, 0) + dirFromAngle(a) * 4.5f, a + kPi / 2, {m_match.gd.barriers.carriedHalf, m_match.gd.barrier.halfThickness}}, 1e6f, 60});
        w.structures.back().spell.add(Element::Earth);
    }
    bool projectile = forwardForm(spell) == Form::Projectile;
    float charge = spell.has(Element::Earth) ? m_match.gd.rock.chargeTime : m_match.gd.shards.chargeTime;
    m_hold = cast != Forward ? 0.05f : projectile ? std::max(0.04f, strength * (charge + 0.12f)) : std::max(0.1f, strength * 3.f);
}

void Gallery::stepFight() {
    for (u8 i = 0; i < kMaxPlayers; ++i) {
        Actor& a = m_match.world.actors[i];
        if (m_down[i] && a.core.alive) // back again: into the ring instead of the long way from the start
            for (int k = 0; k < 16; ++k)
                if (vec2 p = m_ring + dirFromAngle(kPi / 4 * float(i) + 0.4f * float(k)) * (8.f - 0.4f * float(k)); !m_match.arena.blocked(p, 0.8f)) {
                    a.core.pos = p;
                    a.history.fill(p);
                    break;
                }
        m_down[i] = !a.core.alive;
        vec2 enemy = m_ring;
        float best = 1e9f;
        for (const Actor& o : m_match.world.actors)
            if (float d = glm::length(o.core.pos - a.core.pos); o.used && o.core.alive && o.team != a.team && d < best) best = d, enemy = o.core.pos;
        InputCmd in = m_bots[i].next(a.core.pos, m_ring, enemy);
        in.seq = m_seq + 1;
        in.viewTick = m_match.world.tick;
        m_match.applyInput(i, in);
    }
    ++m_seq;
}

void Gallery::stepStage() {
    constexpr float kShow = 0.35f; // time to look at the queued elements
    ++m_seq;
    for (const RosterEntry& p : m_fighters) {
        Actor& a = m_match.world.actors[p.slot];
        InputCmd in;
        in.seq = m_seq;
        in.viewTick = m_match.world.tick;
        in.aim = a.core.pos + dirFromAngle(a.core.facing) * 5.f;
        for (const Cue& c : cues) {
            if (c.who != p.slot || m_time < c.from - kShow || m_time > c.until) continue;
            in.aim = c.aim;
            if (m_time < c.from) a.core.queue = c.spell; // already combined, so not typed again
            else if (c.button == BtnCast || c.button == BtnMove || m_time < c.from + kDt) in.buttons |= c.button; // the others: one press
        }
        m_match.applyInput(p.slot, in);
    }
}
void Gallery::put(u8 who, vec2 at, float health) {
    Actor& a = m_match.world.actors[who];
    if (!a.used) return;
    a.core.pos = at;
    a.core.facing = angleOf(-at);
    a.history.fill(at);
    a.health = health;
    a.protect = 0;
    m_now = m_before = makeSnapshot(m_match, 0);
}
void Gallery::skip(float seconds) {
    for (int i = 0; i < int(seconds / kDt); ++i) {
        m_match.tick();
        m_match.world.events.clear();
    }
    m_now = m_before = makeSnapshot(m_match, 0);
}

void Gallery::push(vec2 from, vec2 speed) {
    for (u8 i = 1; i < kMaxActors; ++i) {
        Actor& a = m_match.world.actors[i];
        if (!a.used || !a.core.alive) continue;
        a.core.pos = from;
        a.core.push = speed;
        a.history.fill(from);
        return;
    }
}
void Gallery::step() {
    constexpr float kStart = 0.45f; // time to look at the queued elements
    if (m_show.kind == Show::Fight) stepFight();
    else if (m_show.kind == Show::Stage) stepStage();
    else if (m_show.kind == Show::Spells) {
        InputCmd in;
        in.seq = ++m_seq;
        in.viewTick = m_match.world.tick;
        in.aim = m_match.world.actors[0].core.pos + vec2(cast == MagickCast ? distance : 12.f, 0);
        if (running && !m_pressed && !spell.empty()) {
            m_match.world.actors[0].core.queue = spell; // already combined, so not typed again
            m_pressed = true;
        } else if (running && m_time > kStart && m_time < kStart + m_hold) {
            in.buttons = cast == Forward ? BtnCast : m_released ? 0 : cast == SelfCast ? BtnSelf : BtnMagick;
            m_released = true;
        }
        m_match.applyInput(0, in);
    }
    m_match.tick();
    m_time += kDt;
    m_before = std::move(m_now);
    m_now = makeSnapshot(m_match, 0);
    for (const GameEvent& e : m_match.world.events) m_scene.fx.onEvent(e, kNoActor - 1); // nobody's own casts: everything arrives as events
    m_match.world.events.clear();
    if (m_show.kind == Show::Spells && running && m_time > kStart + m_hold + pause + (cast == MagickCast ? 3.5f : 0.f)) restart();
}

void Gallery::update(float dt) {
    if (freeCamera) {
        glm::vec3 f = m_camera.forward(), side = glm::normalize(glm::cross(f, glm::vec3(0, 1, 0)));
        glm::vec3 go = f * float(m_keys[0] - m_keys[1]) + side * float(m_keys[3] - m_keys[2]) + glm::vec3(0, 1, 0) * float(m_keys[5] - m_keys[4]);
        m_camera.eye += go * dt * 7.f;
        m_camera.eye.y = std::max(m_camera.eye.y, 0.3f);
    }
    if (paused) return;
    m_acc += dt * speed;
    while (m_acc >= kDt) {
        m_acc -= kDt;
        step();
    }
}

WorldView Gallery::view() const {
    WorldView v;
    float t = m_acc / kDt;
    v.phase = Phase::Playing;
    v.actors = m_now.actors;
    for (ActorState& a : v.actors)
        for (const ActorState& b : m_before.actors)
            if (b.id == a.id && glm::length(a.pos - b.pos) < 2) {
                a.pos = glm::mix(b.pos, a.pos, t);
                a.facing = b.facing + wrapAngle(a.facing - b.facing) * t;
                if (a.cast == b.cast) a.castTime = glm::mix(b.castTime, a.castTime, t);
            }
    if (!v.actors.empty()) v.actors[0].facing += turn * kPi / 180;
    if (shields) { // one wizard for every shield a wizard can have on themselves
        ActorState like = v.actors.empty() ? ActorState{} : v.actors[0];
        v.actors.clear();
        using enum Element;
        for (Element e : {Life, Water, Lightning, Cold, Ice, Fire, Earth, Arcane, Steam}) {
            ActorState a = like;
            size_t i = v.actors.size();
            a.id = u8(i);
            a.pos = i < 5 ? vec2(-8.f + 4.f * float(i), -3.5f) : vec2(-4.8f + 3.2f * float(i - 5), 1.f); // the front row looks out of the gaps
            a.facing = kPi / 2;
            a.status = StAlive;
            a.queue = a.spell = {};
            a.cast = CastState::None;
            a.resistMask = u16(1u << int(e));
            v.actors.push_back(a);
        }
    }
    if (empty) v.actors.clear();
    v.projectiles = m_now.projectiles;
    for (ProjectileState& p : v.projectiles) p.pos -= p.vel * (1 - t) * kDt;
    v.structures = m_now.structures;
    v.safeRadius = circle;
    v.points = m_match.mode == Mode::Capture ? m_match.points : points;
    if (victory) v.phase = Phase::RoundEnd, v.winner = 0;
    return v;
}

void Gallery::draw(float dt, float shakeScale) {
    SceneContext c;
    c.slot = u8(follow);
    c.watch = watch;
    c.mode = m_match.mode;
    c.roster = &m_fighters;
    m_scene.previewLook = m_show.kind == Show::Spells ? look : -1;
    m_scene.previewWear = wear;
    m_scene.mapPicture = empty;
    m_scene.build(view(), c, paused ? 0.f : dt * speed, shakeScale, freeCamera ? &m_camera : nullptr);
    m_scene.previewLook = -1;
    m_scene.mapPicture = false;
}

void Gallery::handle(const SDL_Event& e, bool uiMouse, bool uiKeys) {
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_RIGHT && !uiMouse) m_looking = true;
    if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_RIGHT) m_looking = false;
    if (e.type == SDL_EVENT_MOUSE_MOTION && m_looking && freeCamera) {
        m_camera.yaw += e.motion.xrel * 0.005f;
        m_camera.pitch = glm::clamp(m_camera.pitch - e.motion.yrel * 0.005f, -1.5f, 1.2f);
    }
    if (e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP) return;
    bool down = e.type == SDL_EVENT_KEY_DOWN && !uiKeys;
    static constexpr SDL_Scancode k[6] = {SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_Q, SDL_SCANCODE_E};
    for (int i = 0; i < 6; ++i)
        if (e.key.scancode == k[i]) m_keys[i] = down;
    if (!down || e.key.repeat) return;
    if (e.key.scancode == SDL_SCANCODE_SPACE) paused = !paused;
    if (e.key.scancode == SDL_SCANCODE_C) freeCamera = !freeCamera;
    if (e.key.scancode == SDL_SCANCODE_PERIOD && paused) step(); // one tick at a time
}

void Gallery::panel(Tuning& tune, const FrameTimes& times) {
    ImGui::SetNextWindowPos({16, 16}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Spell gallery", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13);
    bool again = false;
    static constexpr const char* names[] = {"Water", "Life", "Shield", "Cold", "Lightning", "Arcane", "Earth", "Fire"};
    auto preset = [&](const char* label, std::initializer_list<Element> l, int form, float s, float d) {
        if (ImGui::Button(label)) {
            spell.clear();
            for (Element e : l) pushElement(spell, e); // combines like the real keys
            cast = form;
            strength = s;
            distance = d;
            running = again = true;
        }
    };
    using enum Element;
    if (ImGui::BeginCombo("Arena", arena().title.c_str())) {
        for (const std::string& m : maps)
            if (ImGui::Selectable(m.c_str(), m == arena().id)) otherArena = m;
        ImGui::EndCombo();
    }
    ImGui::SliderFloat("Shrinking circle", &circle, 0, 20, circle > 0 ? "%.0f" : "off");
    ImGui::TextUnformatted("Examples:");
    preset("Fire spray", {Fire, Fire, Fire}, Forward, 0.6f, 4);
    ImGui::SameLine();
    preset("Earth, full charge", {Earth, Earth, Earth}, Forward, 1, 7);
    ImGui::SameLine();
    preset("Earth, tap", {Earth}, Forward, 0, 7);
    preset("Water", {Water, Water}, Forward, 0.6f, 4);
    ImGui::SameLine();
    preset("Steam", {Water, Fire}, Forward, 0.6f, 4);
    ImGui::SameLine();
    preset("Cold", {Cold, Cold}, Forward, 0.6f, 4);
    ImGui::SameLine();
    preset("Ice shards", {Water, Cold}, Forward, 1, 6);
    preset("Lightning", {Lightning, Lightning}, Forward, 0, 5);
    ImGui::SameLine();
    preset("Arcane beam", {Arcane, Arcane}, Forward, 0.6f, 6);
    ImGui::SameLine();
    preset("Life beam", {Life, Life}, Forward, 0.6f, 6);
    preset("Shield wall", {Shield}, Forward, 0, 5);
    ImGui::SameLine();
    preset("Ice wall", {Shield, Water, Cold}, Forward, 0, 5);
    ImGui::SameLine();
    preset("Shield circle", {Shield}, SelfCast, 0, 5);
    preset("Arcane mines", {Shield, Arcane}, Forward, 0, 2.6f);
    ImGui::SameLine();
    preset("Healing mines", {Shield, Life}, Forward, 0, 2.6f);
    ImGui::SameLine();
    preset("Fire mines", {Shield, Arcane, Fire}, Forward, 0, 2.6f);
    ImGui::SameLine();
    preset("Geyser mines", {Shield, Arcane, Water}, Forward, 0, 2.6f);
    preset("Freezing mines", {Shield, Arcane, Cold}, Forward, 0, 2.6f);
    ImGui::SameLine();
    preset("Lightning mines", {Shield, Arcane, Lightning}, Forward, 0, 2.6f);
    ImGui::SameLine();
    preset("Steam mines", {Shield, Arcane, Water, Fire}, Forward, 0, 2.6f);
    for (int i = 0; i < kMagickCount; ++i) {
        if (i % 4) ImGui::SameLine();
        if (!ImGui::Button(magickName(Magick(i)))) continue;
        spell = m_match.gd.magickElements[size_t(i)];
        cast = MagickCast;
        strength = 0;
        distance = 5;
        running = again = true;
    }
    ImGui::Separator();
    ImGui::TextUnformatted("Any spell: click elements, Clear starts over");
    for (int i = 0; i < kBasicElementCount; ++i) {
        if (i % 4) ImGui::SameLine();
        if (ImGui::Button(names[i], {ImGui::GetFontSize() * 5.6f, 0})) {
            if (spell.n == kQueueSize) spell.clear();
            pushElement(spell, Element(i));
            again = true;
        }
    }
    std::string now;
    for (int i = 0; i < spell.n; ++i) now += (i ? " + " : "") + std::string(elementName(spell.e[size_t(i)]));
    ImGui::Text("Spell: %s", now.empty() ? "(none)" : now.c_str());
    ImGui::SameLine();
    if (ImGui::Button("Clear")) spell.clear();
    again |= ImGui::Combo("Cast", &cast, "Forward\0On myself\0Magick\0");
    again |= ImGui::SliderFloat("Strength", &strength, 0, 1, "%.2f");
    again |= ImGui::SliderFloat("Distance", &distance, 1.5f, 12, "%.1f");
    ImGui::SliderFloat("Pause between", &pause, 0.2f, 5, "%.1f s");
    again |= ImGui::Checkbox("Lethal hits", &lethal);
    ImGui::SameLine();
    again |= ImGui::Checkbox("Barrier that reflects", &mirror);
    ImGui::SameLine();
    ImGui::Checkbox("Repeat", &running);
    ImGui::SameLine();
    ImGui::Checkbox("Victory", &victory);
    ImGui::SliderInt("Look of the wizard", &look, 0, kMaxPlayers - 1);
    ImGui::Separator();
    ImGui::SliderFloat("Speed", &speed, 0.05f, 1, "%.2fx");
    for (float s : {1.f, 0.5f, 0.2f, 0.1f}) {
        if (ImGui::Button(std::format("{:.0f} %", s * 100).c_str())) speed = s;
        ImGui::SameLine();
    }
    ImGui::Checkbox("Paused (Space)", &paused);
    ImGui::Checkbox("Free camera (C): W A S D, Q/E down/up, right mouse to look", &freeCamera);
    ImGui::Separator();
    if (!tune.error.empty()) ImGui::TextColored({1, 0.4f, 0.3f, 1}, "%s", tune.error.c_str());
    else ImGui::TextDisabled("data/effects is read again when a file is saved");
    ImGui::Text("GPU %.2f ms, %d lights, %d meshes, %d particles", double(times.gpuTotal), times.lights, times.meshes, times.particles);
    if (ImGui::Button("Close (F4)")) close = true;
    ImGui::PopItemWidth();
    ImGui::End();
    if (again) restart();
}

} // namespace wz
