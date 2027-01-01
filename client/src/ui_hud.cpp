#include "ui.hpp"
#include "conductor.hpp"
#include "night.hpp"
#include <bit>
#include <format>

// What lies over the fight and belongs to our own wizard. Where everything goes is in hudlayout.hpp, news and results are in ui_match.cpp
namespace wz {

using namespace look;

static const ActorState* find(const WorldView& v, u8 id) {
    for (const ActorState& a : v.actors)
        if (a.id == id) return &a;
    return nullptr;
}

ImU32 Ui::nameColor(u8 slot, float alpha) const {
    const RosterEntry* p = m_session.known(slot);
    if (!p && !(slot < m_rivals.size() && m_rivals[slot])) return faded(soft, alpha); // a dummy
    return toU32(glm::mix(playerColor(slot, p ? p->team : 0, m_session.matchInfo.mode), glm::vec3(1), 0.28f), alpha);
}

void Ui::onMatchStart() {
    m_kills.clear();
    m_lastPhase = Phase::Lobby;
    paused = m_askLeave = false;
    m_askWatch = false;
    rebinding = -1; // the keys are for the fight now
    finale = 0;
    m_mix.age = m_denyAge = 10;
    m_deny = 0;
    m_series = 0;
    m_sinceKill = m_sinceLead = 100;
    m_lived = false;
    m_lost.clear();
    m_seats.clear();
    m_nextStep = 0;
    m_fromResults = false;
    spectator.reset();
    m_lastHealth = m_healthTrail = 0;
    m_effects.clear();
    m_damage.clear();
    m_banner.clear();
    m_personal.clear();
    m_blows.clear();
    m_death = {};
    m_deathSpell = {};
    m_deadFor = 0;
    m_leader = -1;
    m_lastTimer = 0;
    m_lastAlive = m_lastLeft = m_lastState = 0;
    m_foes = {};
    m_rivals = {};
    m_toldPoint = m_toldShrink = false;
    m_nightFrom = m_nightWave = 0;
    m_pings.clear();
    m_emotes.clear();
    m_pingWheel.cancel();
    m_emoteWheel.cancel();
    std::fill(std::begin(m_magickReady), std::end(m_magickReady), 10.f);
}

void Ui::onMatchLeft() { paused = m_askLeave = m_askWatch = m_fromResults = false; }

// The part of the queue that the next element goes to: while a cast waits for its turn, that is the spell after it.
static ElementSet openQueue(const PlayerCore& p) {
    if (p.castWant <= 0) return p.queue;
    ElementSet s;
    for (int i = 0; i < p.laterCount; ++i) pushElement(s, p.later[i]);
    return s;
}

void Ui::learned(int what) {
    if (m_settings.learned & what) return;
    m_settings.learned |= what;
    settingsChanged = true;
}

// Something the player wanted is not possible: why
void Ui::deny(const std::string& why, Magick m) {
    m_deny = 1;
    m_denyMagick = m;
    if (m_denyAge > 0.12f) m_audio.play(Sound::Deny, m_scene.fx.tune("sound.deny.volume"));
    m_denyAge = 0;
    m_personal.tell({.text = why, .colour = bad, .stays = 1.2f, .weight = 1, .key = "deny"});
}

void Ui::onElements(const InputCmd& in) {
    if (m_lastPhase == Phase::MatchEnd || m_session.watching()) return; // nothing to fight for any more
    const PlayerCore& p = m_session.self;
    const bool cast = in.buttons & BtnCast;
    if (cast && !m_castDown && p.alive && p.freeze > 0) deny("Frozen: you cannot cast");
    m_castDown = cast;
    if (in.buttons & BtnClear && p.alive) {
        if (p.queue.n + p.laterCount > 0) {
            m_audio.play(Sound::Cancel, m_scene.fx.tune("sound.element.volume") * 1.15f);
            learned(Settings::Clearing);
        }
        m_cleared = p.queue;
        m_clearAge = 0;
    }
    if (in.pressCount == 0) return;
    if (!p.alive) {
        m_audio.play(Sound::Deny, 0.6f * m_scene.fx.tune("sound.deny.volume"));
        return;
    }
    ElementSet q = in.buttons & BtnClear ? ElementSet{} : openQueue(p);
    for (int i = 0; i < in.pressCount; ++i) onElement(in.presses[i], q);
}

void Ui::onElement(Element e, ElementSet& queue) {
    const float volume = m_scene.fx.tune("sound.element.volume");
    const ElementSet before = queue;
    const bool ok = pushElement(queue, e);
    const ElementSet& after = queue;
    tutorial.onElements(before, after);
    if (!ok) return deny("Three elements at most");
    if (after.n > before.n) {
        m_pop[after.n - 1] = 1;
        m_audio.play(Sound(int(Sound::AddWater) + int(e)), volume);
        return;
    }
    int i = 0;
    while (i < after.n && after.e[size_t(i)] == before.e[size_t(i)]) ++i;
    m_mix = {before.e[size_t(i)], e, 0, i, after.n == before.n};
    if (m_mix.merged) m_pop[i] = 1.4f;
    m_audio.play(!m_mix.merged ? Sound::Cancel : after.e[size_t(i)] == Element::Ice ? Sound::MergeIce : Sound::MergeSteam, volume * 1.15f);
}

void Ui::onCast(const CastEvent& c) {
    if (m_lastPhase == Phase::MatchEnd) return;
    if (c.kind == CastKind::Magick) learned(Settings::Magicks);
    if (c.kind != CastKind::Fail) return;
    const PlayerCore& p = m_session.self;
    switch (c.fail) {
    case CastFail::EmptyQueue: deny("Choose elements first"); break;
    case CastFail::TooEarly: deny(p.freeze > 0 ? "Frozen: you cannot cast" : "Too early", c.magick); break;
    case CastFail::NoMagick: deny("These elements are not a magick"); break;
    case CastFail::MagickCooldown: deny(std::format("{} is ready in {:.0f} s", magickName(c.magick), std::ceil(p.magickCd[size_t(c.magick)])), c.magick); break;
    case CastFail::NotTaken: deny(std::format("You did not take {} along", magickName(c.magick)), c.magick); break;
    case CastFail::NoTarget: deny("Nobody there to swap with", c.magick); break;
    }
}

// ---------------------------------------------------------------- above the wizards

// Everything drawn while this lives becomes more transparent
struct Veil {
    ImDrawList* d;
    int from;
    float keep;
    Veil(ImDrawList* list, float amount, float left) : d(list), from(list->VtxBuffer.Size), keep(1 - amount * (1 - left)) {}
    ~Veil() {
        if (keep < 0.995f)
            for (int i = from; i < d->VtxBuffer.Size; ++i) d->VtxBuffer[i].col = faded(d->VtxBuffer[i].col, keep);
    }
    Veil(const Veil&) = delete;
};

void Ui::overhead(ImDrawList* d, const WorldView& v) {
    if (!m_scene.ready()) return;
    const bool teams = isTeamMode(m_session.matchInfo.mode);
    for (const ActorState& a : v.actors) {
        if (!(a.status & StAlive)) continue;
        bool visible;
        const bool me = a.id == m_session.slot, dummy = a.status & StDummy;
        if (a.foe != Foe::None && m_scene.frame.sight > 0 && glm::length(a.pos - m_scene.frame.sightFrom) > m_scene.frame.sight) continue; // lost in the mist
        const bool lich = a.foe == Foe::Lich && isNight(m_session.matchInfo.mode); // its health is at the top
        const glm::vec2 p = m_scene.project(at(a.pos, 3.0f * (m_session.gd ? m_session.gd->foeSize(a.foe, a.aspect) : 1)), m_size, &visible);
        if (!visible || p.x < -200 || p.x > m_size.x + 200 || p.y < -100 || p.y > m_size.y + 100) continue;
        const RosterEntry* r = m_session.player(a.id);
        const float max = a.foe != Foe::None ? std::max<float>(a.most, 1) : m_session.gd ? (dummy ? m_session.gd->sandbox.dummyHealth : m_session.gd->wizard.health) : 100;
        const float w = px(me ? 100 : 84), h = px(11), k = glm::clamp(a.health / max, 0.f, 1.f);
        const bool ally = tutorial.friendly(a.id);
        const ImU32 col = ally ? good : dummy ? soft : nameColor(a.id);
        const float x0 = p.x - w / 2;
        if (!lich) {
        d->AddRectFilled({x0 - px(3), p.y - px(3)}, {x0 + w + px(3), p.y + h + px(3)}, look::plate, h * 0.7f);
        if (me) d->AddRect({x0 - px(3), p.y - px(3)}, {x0 + w + px(3), p.y + h + px(3)}, gold, h * 0.7f, px(1.8f));
        bar(d, {x0, p.y, x0 + w, p.y + h}, k, col);
        for (int i = 1; i < 4; ++i) d->AddLine({x0 + w * float(i) / 4, p.y}, {x0 + w * float(i) / 4, p.y + h}, faded(ink, 0.6f), px(1));
        }
        const ElementSet& q = a.cast != CastState::None ? a.spell : a.queue;
        float y = p.y - px(9); // from here on upwards
        if (ally) y -= px(small + 3), text(d, m_body, px(small), {p.x, y}, col, "Friend", 0.5f);
        if (const std::string name = r ? r->name : a.id < m_rivals.size() && m_rivals[a.id] ? nameOf(a.id) : ""; !me && !name.empty()) {
            y -= px(small + 3);
            text(d, m_body, px(small), {p.x + (teams ? px(9) : 0), y}, col, name, 0.5f);
            if (teams && r) teamSign(d, r->team, {p.x - wide(m_body, px(small), r->name) / 2 - px(8), y + px(small) / 2}, px(8), col);
        }
        // Queue: what this wizard is about to cast. Friends and enemies alike, so you can counter it.
        const float s = px(me ? 15 : a.foe != Foe::None ? 17 : 13);
        if (q.n > 0) {
            mix(d, q, {p.x - mix(nullptr, q, {}, s) / 2, y - s - px(4)}, s, a.cast != CastState::None ? 0.65f : 1.f);
            y -= 2 * s + px(8);
        }
        if (me) { // here you are
            const float bob = px(3) * std::sin(m_time * 4);
            const ImVec2 mark[] = {{p.x - px(16), y - px(21) + bob}, {p.x + px(16), y - px(21) + bob}, {p.x, y - px(3) + bob}};
            d->AddTriangleFilled(mark[0], mark[1], mark[2], gold);
            d->AddTriangle(mark[0], mark[1], mark[2], ink, px(2.5f));
        }
        if (dummy && q.n > 0 && a.cast == CastState::None) // here it comes
            text(d, m_title, px(number) * (1 + 0.12f * std::sin(m_time * 14)), {p.x, y - px(40)}, warn, "!", 0.5f);
        if (lich) continue;
        // What is on them: bad things to the right of the bar, good ones to the left
        const float sign = px(12), mid = p.y + h / 2;
        float right = x0 + w + px(6) + sign, left = x0 - px(6) - sign;
        auto st = [&](Effect::Kind kind, u16 mask = 0) {
            float& x = helps(kind) ? left : right;
            d->AddCircleFilled({x, mid}, sign, look::plate, 24);
            effectSign(d, {kind, 1, 1, mask}, {x, mid}, sign * 0.72f);
            x += (helps(kind) ? -1.f : 1.f) * (2 * sign + px(3));
        };
        if (a.status & StWet) st(Effect::Kind::Wet);
        if (a.status & StBurning) st(Effect::Kind::Burning);
        if (a.status & StFrozen) st(Effect::Kind::Frozen);
        else if (a.status & StChilled) {
            const float x = right;
            st(Effect::Kind::Chilled);
            if (a.frost > 0) ring(d, {x, mid}, sign, float(a.frost) / 255, of(Element::Ice), px(3)); // full: frozen
        }
        if (const u16 resist = a.resistMask & u16(~(1u << int(Element::Life)))) st(Effect::Kind::Resist, resist);
        if (a.resistMask >> int(Element::Life) & 1) st(Effect::Kind::Healing);
        if (a.aspect != Element::None) st(Effect::Kind::Resist, u16(1u << int(a.aspect))); // a champion
        if (a.status & StHaste) st(Effect::Kind::Haste);
        if (a.status & StProtected) st(Effect::Kind::Safe);
        if (auto e = m_emotes.find(a.id); e != m_emotes.end()) { // beside the head, so that the queue stays readable
            const std::string t = signalText(e->second.kind);
            const float size = px(strong), in = std::min(1.f, e->second.age / 0.12f), half = size * 0.72f;
            const glm::vec2 from{right + px(12), p.y - px(34)};
            const float len = wide(m_title, size, t) + px(26);
            const float fade = std::min(1.f, (kEmoteStays - e->second.age) * 3);
            d->AddTriangleFilled({from.x - px(12), from.y + half + px(10)}, {from.x + px(6), from.y + half * 0.2f}, {from.x + px(24), from.y + half - px(2)}, faded(col, fade));
            plate(d, {from.x, from.y - half * in, from.x + len * in, from.y + half * in}, faded(panel, fade), faded(col, fade));
            if (in >= 1) text(d, m_title, size, {from.x + px(13), from.y - size * 0.5f}, faded(white, fade), t, 0, false);
        }
    }
    for (const FloatText& t : m_scene.fx.texts) {
        bool visible;
        const glm::vec2 p = m_scene.project(t.pos, m_size, &visible) + glm::vec2(t.actor % 2 ? -px(66) : px(66), 0); // beside the wizard: above it are its bar and its elements
        if (!visible || (t.value < 1 && !t.guarded)) continue;
        const float alpha = glm::clamp((1 - t.age) * 2.5f, 0.f, 1.f);
        if (t.guarded) {
            text(d, m_title, px(strong), p, faded(soft, alpha), "Protected", 0.5f);
            continue;
        }
        text(d, m_title, px(strong + std::min(t.value, 50.f) * 0.35f), p, faded(t.heal ? good : t.mine ? bad : goldLit, alpha), std::format("{}{:.0f}", t.heal ? "+" : "", t.value), 0.5f);
    }
}

// Where it came from: an arc around our wizard, in the colour of the element
void Ui::damageArcs(ImDrawList* d, const ActorState& me) {
    bool visible;
    const glm::vec2 c = m_scene.project(at(me.pos, 0.9f), m_size, &visible);
    if (!visible) return;
    for (const DamageLog::Arc& a : m_damage.arcs()) {
        const glm::vec2 towards = m_scene.project(at(me.pos + dirFromAngle(a.angle) * 1.5f, 0.9f), m_size, &visible) - c;
        if (!visible || glm::length(towards) < 0.01f) continue;
        const float turn = std::atan2(towards.y, towards.x), strength = std::min(a.amount, 40.f) / 40;
        const float fade = std::min(1.f, (DamageLog::kArcStays - a.age) * 1.8f), pop = std::exp(-a.age * 12);
        const float r = px(104 + 14 * pop), half = 0.24f + 0.3f * strength, thick = px(6 + 11 * strength);
        auto arc = [&](float more, ImU32 col) {
            d->PathArcTo(im(c), r, turn - half - more / r * 0.5f, turn + half + more / r * 0.5f, 28);
            d->PathStroke(col, 0, thick + more);
        };
        arc(px(6), faded(ink, 0.75f * fade));
        arc(0, faded(mixed(of(a.element), white, 0.6f * pop), fade));
        const glm::vec2 dir{std::cos(turn), std::sin(turn)}, side{-dir.y, dir.x}, foot = c + dir * (r + thick * 0.5f + px(1)); // points at the attacker
        const float tip = px(12 + 8 * strength);
        d->AddTriangleFilled(im(foot + dir * (tip + px(4))), im(foot + side * (tip + px(4)) - dir * px(2)), im(foot - side * (tip + px(4)) - dir * px(2)), faded(ink, 0.75f * fade));
        d->AddTriangleFilled(im(foot + dir * tip), im(foot + side * tip), im(foot - side * tip), faded(of(a.element), fade));
    }
}

// ---------------------------------------------------------------- the score

void Ui::scoreHeader(ImDrawList* d, const WorldView& v) {
    const float cx = m_size.x / 2, y = m_hud.score.y0, h = px(58), low = y + h + px(5);
    const Mode mode = m_session.matchInfo.mode;
    auto below = [&](const std::string& t, ImU32 col = bright) { // one line under the boxes
        const float w = wide(m_body, px(small), t) + px(24), k = std::min(1.f, m_hud.score.width() / w);
        plate(d, {cx - w * k / 2, low, cx + w * k / 2, low + px(28)}, plateSoft, 0, cornerSmall);
        text(d, m_body, px(small) * k, {cx, low + px(4)}, col, t, 0.5f, false);
    };
    if (isTeamMode(mode)) {
        const RosterEntry* me = m_session.player(m_session.slot);
        const int goal = std::max<int>(mode == Mode::Capture ? m_session.matchInfo.scoreToWin : m_session.matchInfo.killsToWin, 1);
        for (int t = 0; t < 2; ++t) {
            const float side = t ? 1.f : -1.f;
            const Box b = t ? Box{cx + px(66), y, m_hud.score.x1, y + h} : Box{m_hud.score.x0, y, cx - px(66), y + h};
            const bool mine = me && me->team == t;
            plate(d, b, faded(look::team(t).fill, 0.94f), mine ? 0 : faded(look::team(t).text, 0.6f));
            if (mine) d->AddRect({b.x0 - px(1), b.y0 - px(1)}, {b.x1 + px(1), b.y1 + px(1)}, gold, px(corner), px(4));
            teamSign(d, t, {(t ? b.x1 : b.x0) - side * px(28), y + px(24)}, px(14), white);
            text(d, m_title, px(number), {b.middle().x - side * px(8), y + px(4)}, white, std::to_string(v.teamScore[t]), 0.5f);
            // How far it still is
            const float x0 = b.x0 + px(12), x1 = b.x1 - px(12), k = glm::clamp(float(v.teamScore[t]) / float(goal), 0.f, 1.f), by = b.y1 - px(13);
            bar(d, {x0, by - px(1), x1, by + px(7)}, k, white, 0, !t); // both grow away from the clock
            if (mine) {
                const Box label{b.middle().x - px(46), low, b.middle().x + px(46), low + px(28)};
                plate(d, label, plateSoft, 0, cornerSmall);
                text(d, m_body, px(small), {label.middle().x, low + px(4)}, gold, "You", 0.5f, false);
            }
        }
        plate(d, {cx - px(60), y, cx + px(60), y + h});
        const bool late = v.phase == Phase::Playing && v.timer < 30;
        text(d, m_title, px(34), {cx, y + px(12)}, late ? warn : white, v.phase == Phase::Playing ? clock(v.timer) : v.phase == Phase::MatchEnd ? "End" : "Ready", 0.5f, false);
        below(mode == Mode::Capture ? std::format("First to {}", goal) : std::format("First to {} kills", goal));
    } else if (mode == Mode::LastWizardStanding) {
        const std::string t = std::format("Round {}", v.round);
        const float half = px(118);
        plate(d, {cx - half, y, cx + half, y + h});
        text(d, m_title, px(34), {cx, y + px(12)}, white, t, 0.5f, false);
        const std::string goal = std::format("First to {} rounds", m_session.matchInfo.roundsToWin);
        if (v.phase != Phase::Playing) below(goal);
        else if (v.timer > 0) below(std::format("{}.  Circle shrinks in {}", goal, clock(v.timer)), v.timer < 10 ? warn : bright);
        else below("The circle is shrinking: go to the middle", strange);
    } else if (isNight(mode)) {
        // One plate: the wave, and below it what counts now. How far it went before is for the pause between two waves
        const auto [goal, beaten] = nightGoal(v);
        const std::string special = v.twist == Twist::None ? "" : std::string(twistName(v.twist)) + ":  ", before = goal.empty() ? "" : "   " + goal;
        std::string now = goal;
        Colour col = beaten ? gold : soft;
        if (v.phase == Phase::RoundEnd) now = std::format("Next wave in {:.0f}", std::ceil(v.timer)) + before, col = v.timer < 4 ? warn : good;
        else if (v.phase == Phase::Playing) now = special + (v.foesLeft == 1 ? "one enemy left" : std::format("{} enemies left", v.foesLeft)), col = bright;
        else if (v.phase == Phase::Countdown) now = "The bell is about to ring";
        const float half = std::min(m_hud.score.width() / 2, std::max(px(150), wide(m_body, px(small), now) / 2 + px(18)));
        plate(d, {cx - half, y, cx + half, y + px(62)}, look::plate, beaten && !goal.empty() ? gold : faded(lineSoft, 0.8f));
        if (now.empty()) text(d, m_title, px(34), {cx, y + px(14)}, white, std::format("Wave {}", std::max(v.round, 1)), 0.5f, false);
        else {
            const float size = px(small) * std::min(1.f, (2 * half - px(20)) / wide(m_body, px(small), now));
            text(d, m_title, px(30), {cx, y + px(3)}, white, std::format("Wave {}", std::max(v.round, 1)), 0.5f, false);
            text(d, m_body, size, {cx, y + px(35)}, col, now, 0.5f, false);
        }
    } else if (!tutorial.on() || tutorial.finished()) {
        plate(d, {cx - px(130), y, cx + px(130), y + h});
        text(d, m_title, px(34), {cx, y + px(12)}, white, tutorial.on() ? "Tutorial" : m_training.practising() ? "Practice" : "Sandbox", 0.5f, false);
        if (!tutorial.on()) below(m_training.practising() ? "Esc: dummies, bots, enemies and maps" : "A match starts once friends join");
    }
    points(d, v);
}

void Ui::skull(ImDrawList* d, glm::vec2 c, float r, ImU32 col) {
    d->AddCircleFilled({c.x, c.y - r * 0.2f}, r, col, 28);
    d->AddRectFilled({c.x - r * 0.55f, c.y + r * 0.35f}, {c.x + r * 0.55f, c.y + r * 1.1f}, col, r * 0.2f);
    for (float s : {-1.f, 1.f}) d->AddCircleFilled({c.x + s * r * 0.4f, c.y - r * 0.15f}, r * 0.28f, ink, 14);
    for (float s : {-1.f, 1.f}) d->AddLine({c.x + s * r * 0.19f, c.y + r * 0.68f}, {c.x + s * r * 0.19f, c.y + r * 1.1f}, ink, std::max(1.f, r * 0.13f));
}

// The Lich: how much is left of it, and where it changes
void Ui::bossBar(ImDrawList* d, const WorldView& v) {
    if (m_hud.boss.empty()) return;
    for (const ActorState& a : v.actors) {
        if (a.foe != Foe::Lich || !(a.status & StAlive)) continue;
        const Box& b = m_hud.boss;
        const float k = glm::clamp(a.health / std::max<float>(a.most, 1), 0.f, 1.f), x0 = b.x0 + px(48), x1 = b.x1 - px(14), y0 = b.y1 - px(18), y1 = b.y1 - px(8);
        const bool raising = a.state & FoeRaising;
        const int phases = m_session.gd ? Night::waveAt(*m_session.gd, v.round, 1).phases : 1; // it gets worse below two thirds and one third
        plate(d, b, faded(panel, 0.94f), raising ? good : strange);
        skull(d, {b.x0 + px(25), b.middle().y}, px(12), bright);
        text(d, m_title, px(body), {x0, b.y0 + px(4)}, white, "The Lich", 0, false);
        const char* now = raising ? "calls the dead: hit it now!" : a.state & FoeBroken ? "is dazed: hit it now!" : "";
        text(d, m_body, px(small), {x1, b.y0 + px(5)}, raising ? good : warn, now, 1, false);
        bar(d, {x0, y0 - px(2), x1, y1}, k, strange);
        for (float part : {2.f / 3, 1.f / 3})
            if (phases > (part > 0.5f ? 1 : 2)) d->AddLine({x0 + (x1 - x0) * part, y0 - px(2)}, {x0 + (x1 - x0) * part, y1 + px(2)}, white, px(2));
        return;
    }
}

// Nobody has to search for the last ones, or for the Lich
void Ui::enemySigns(ImDrawList* d, const WorldView& v) {
    if (v.phase != Phase::Playing) return;
    for (const ActorState& a : v.actors) {
        if (a.foe == Foe::None || !(a.status & StAlive) || (v.foesLeft > 3 && a.foe != Foe::Lich)) continue;
        const ImU32 col = a.foe == Foe::Lich ? strange : bright;
        offScreen(d, a.pos, px(20), [&](glm::vec2 c, float r) {
            d->AddCircleFilled(im(c), r + px(2), look::plate, 32);
            d->AddCircle(im(c), r, col, 32, px(2.5f));
            skull(d, c, r * 0.55f, col);
        }, col);
    }
}

// One symbol per point: the colour shows who holds it, the arc how far it is taken. Or everyone who plays for themselves.
void Ui::points(ImDrawList* d, const WorldView& v) {
    if (m_hud.second.empty()) return;
    const glm::vec2 mid = m_hud.second.middle();
    if (const Mode mode = m_session.matchInfo.mode; mode == Mode::LastWizardStanding || isNight(mode)) {
        const auto& all = m_session.roster.players;
        const float step = px(56), top = m_hud.second.y0;
        float x = mid.x - float(std::count_if(all.begin(), all.end(), [](const RosterEntry& p) { return p.playing; }) - 1) * step / 2;
        for (const RosterEntry& p : all) {
            if (!p.playing) continue; // in the lobby
            const ActorState* a = find(v, p.slot);
            const bool alive = a && (a->status & StAlive), me = p.slot == m_session.slot;
            const glm::vec2 c{x, top + px(22)};
            const float r = px(19);
            d->AddCircleFilled(im(c), r + px(2), look::plate, 32);
            d->AddCircleFilled(im(c), r, alive ? toU32(playerColor(p.slot, p.team, m_session.matchInfo.mode) * 0.62f) : raised, 32);
            if (me) d->AddCircle(im(c), r + px(2), gold, 32, px(3.5f));
            auto letters = [](const std::string& s, bool last) { // the first letter or the last one, also if it is an umlaut
                size_t from = last ? s.size() - !s.empty() : 0, to = last ? s.size() : 1;
                while (last && from > 0 && (s[from] & 0xC0) == 0x80) --from;
                while (!last && to < s.size() && (s[to] & 0xC0) == 0x80) ++to;
                return s.substr(from, to - from);
            };
            std::string initial = letters(p.name, false);
            if (p.name.size() > initial.size() && std::any_of(all.begin(), all.end(), [&](const RosterEntry& o) { return o.slot != p.slot && o.playing && letters(o.name, false) == initial; })) initial += letters(p.name, true); // "Bot 1" and "Bot 2"
            const float size = px(strong) * std::min(1.f, px(30) / wide(m_title, px(strong), initial));
            text(d, m_title, size, {c.x, c.y - size / 2}, alive ? white : quiet, initial, 0.5f, false);
            if (!alive) d->AddLine({c.x - r * 0.7f, c.y + r * 0.7f}, {c.x + r * 0.7f, c.y - r * 0.7f}, bad, px(3.5f));
            x += step;
            if (isNight(mode)) continue;
            // Rounds that they have won
            const int goal = std::max<int>(m_session.matchInfo.roundsToWin, 1);
            if (goal <= 5)
                for (int i = 0; i < goal; ++i) {
                    const ImVec2 dot{c.x + (float(i) - float(goal - 1) / 2) * px(12), top + px(56)};
                    d->AddCircleFilled(dot, px(5.5f), look::plate, 14);
                    if (i < p.score) d->AddCircleFilled(dot, px(4), gold, 12);
                    else d->AddCircle(dot, px(3.5f), quiet, 12, px(1.2f));
                }
            else text(d, m_body, px(small), {c.x, top + px(46)}, white, std::to_string(p.score), 0.5f);
        }
        return;
    }
    const Arena* a = m_scene.arena();
    if (!a) return;
    const size_t n = std::min(v.points.size(), a->points.size());
    for (size_t i = 0; i < n; ++i) {
        const PointState& p = v.points[i];
        const std::string name(1, n < 2 ? '*' : char('A' + i));
        auto symbol = [&](glm::vec2 c, float r) {
            d->AddCircleFilled(im(c), r + px(2), look::plate, 32);
            if (p.owner != kNoActor) d->AddCircleFilled(im(c), r, look::team(p.owner).fill, 32);
            const bool blink = p.contested && std::fmod(m_time, 0.4f) < 0.2;
            d->AddCircle(im(c), r, blink ? warn : faded(quiet, 0.8f), 32, px(3));
            if (std::abs(p.hold) > 0.01f) {
                d->PathArcTo(im(c), r, -kPi / 2, -kPi / 2 + 2 * kPi * std::abs(p.hold), 32);
                d->PathStroke(blink ? warn : look::team(p.hold < 0 ? 0 : 1).text, 0, px(5.5f));
            }
            text(d, m_title, r * 1.25f, {c.x, c.y - r * 0.66f}, white, name, 0.5f);
            if (p.owner != kNoActor) { // whose it is, also without colours
                const glm::vec2 at = c + glm::vec2(r * 0.85f, r * 0.75f);
                d->AddCircleFilled(im(at), px(10), look::plate, 20);
                teamSign(d, p.owner, at, px(7.5f), look::team(p.owner).text);
            }
        };
        symbol(mid + glm::vec2((float(i) - float(n - 1) / 2) * px(74), 0), px(24));
        if (v.phase == Phase::MatchEnd) continue;
        offScreen(d, a->points[i], px(22), symbol, quiet);
    }
}

// A sign at the edge of the picture for a place that is out of sight. false: it can be seen
bool Ui::offScreen(ImDrawList* d, vec2 place, float r, const std::function<void(glm::vec2, float)>& symbol, ImU32 col) {
    bool front;
    const glm::vec2 s = m_scene.project(at(place, 0), m_size, &front), c = m_hud.frame.middle(), off = front ? s - c : c - s;
    const Box in{m_hud.frame.x0 + r, m_hud.frame.y0 + r, m_hud.frame.x1 - r, m_hud.frame.y1 - r};
    if (front && in.holds(s)) return false;
    const glm::vec2 at = m_hud.atEdge(off, r * 1.75f), dir = glm::length(off) > 0.001f ? glm::normalize(off) : glm::vec2(0, -1), side{-dir.y, dir.x};
    symbol(at, r);
    const glm::vec2 tip = at + dir * r * 1.8f, foot = at + dir * r * 1.25f;
    d->AddTriangleFilled(im(tip), im(foot + side * r * 0.45f), im(foot - side * r * 0.45f), col);
    return true;
}

// ---------------------------------------------------------------- lower middle: health, queue, effects

void Ui::playerPanel(ImDrawList* d, const ActorState& me) {
    const GameData& gd = *m_session.gd;
    const PlayerCore& core = m_session.self;

    // Health
    const Box& b = m_hud.health;
    const float w = b.width() - px(8), k = glm::clamp(me.health / gd.wizard.health, 0.f, 1.f), x0 = b.x0 + px(4), y0 = b.y0 + px(4), y1 = b.y1 - px(4);
    const float low = m_scene.fx.tune("moments.lowHealth");
    plate(d, b, look::plate, k < low && k > 0 ? faded(bad, 0.45f + 0.55f * std::max(0.f, 1 - m_beat * 2.5f)) : line, 11);
    bar(d, {x0, y0, x0 + w, y1}, k, k > 0.5f ? healthHigh : k > 0.25f ? healthMiddle : healthLow, m_healthTrail); // with what the last hit took
    for (int i = 1; i < 4; ++i) d->AddLine({x0 + w * float(i) / 4, y0 + px(2)}, {x0 + w * float(i) / 4, y1 - px(2)}, faded(ink, 0.45f), px(1.5f)); // quarters, like above the heads
    text(d, m_title, px(strong), {b.middle().x, b.middle().y - px(13)}, white, std::format("{:.0f}", std::ceil(me.health)), 0.5f);

    // Element queue
    const float cx = m_hud.queue.middle().x, qy = m_hud.queue.middle().y, s = m_hud.slot;
    const bool waiting = core.castWant > 0; // the cast comes in a moment
    const float shiver = std::sin(m_denyAge * 55) * px(7) * m_deny;
    for (int i = 0; i < kQueueSize; ++i) {
        const float pop = waiting ? 0 : m_pop[i];
        const glm::vec2 c{cx + float(i - 1) * s * 2.2f + shiver, qy - px(9) * pop};
        slot(d, i < core.queue.n ? core.queue.e[size_t(i)] : Element::None, c, s * (1 + 0.38f * pop));
        if (pop > 0.05f && i < core.queue.n) {
            const float r = s * (1.15f + 0.7f * (1 - std::min(pop, 1.f)));
            d->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, faded(of(core.queue.e[size_t(i)]), 0.8f * std::min(pop, 1.f)), r * 0.35f, px(3));
        }
        if (m_deny > 0.05f) d->AddRect({c.x - s, c.y - s}, {c.x + s, c.y + s}, faded(bad, 0.9f * m_deny), s * 0.35f, px(3));
        if (waiting && i < core.queue.n) d->AddRect({c.x - s, c.y - s}, {c.x + s, c.y + s}, faded(white, 0.8f), s * 0.35f, px(3));
    }
    if (waiting) { // already typed for the spell after this one
        const ElementSet later = openQueue(core);
        for (int i = 0; i < later.n; ++i) slot(d, later.e[size_t(i)], {cx + float(i - 1) * s * 1.3f, qy - s * 1.75f}, s * 0.55f, 0.9f);
    }
    if (m_mix.age < 0.32f) { // two elements meet: they melt together, or blow each other away
        const float t = m_mix.age / 0.32f, side = m_mix.merged ? s * 1.5f * (1 - t) : s * (0.4f + 2.0f * t), fade = m_mix.merged ? 1 - t * t : 1 - t;
        const glm::vec2 c{cx + float(m_mix.slot - 1) * s * 2.2f, qy - s * (m_mix.merged ? 0.f : 1.2f * std::sin(t * kPi))};
        icon(d, m_mix.a, {c.x - side, c.y}, s * 0.62f * (1 - 0.4f * t), fade);
        icon(d, m_mix.b, {c.x + side, c.y}, s * 0.62f * (1 - 0.4f * t), fade);
        if (!m_mix.merged) d->AddCircle({c.x, qy}, s * (0.5f + 1.1f * t), faded(bright, 0.67f * (1 - t)), 24, px(3));
    }
    if (m_clearAge < 0.35f) // everything was cleared: the elements scatter
        for (int i = 0; i < m_cleared.n; ++i) {
            const float t = m_clearAge / 0.35f, side = float(i - 1) + (i == 1 ? 0.15f : 0.f);
            icon(d, m_cleared.e[size_t(i)], {cx + float(i - 1) * s * 2.2f + side * s * 1.6f * t, qy - s * 1.5f * std::sin(t * kPi * 0.6f)}, s * 0.62f * (1 - 0.6f * t), 1 - t);
        }
    // Pause until the next cast
    m_recoverFrom = core.cooldown > 0 ? std::max(m_recoverFrom, core.cooldown) : 0;
    if (core.cooldown > 0) {
        const float half = s * 3.2f, y = m_hud.queue.y1 + px(5), part = core.cooldown / m_recoverFrom;
        d->AddRectFilled({cx - half, y}, {cx + half, y + px(7)}, look::plate, px(3.5f));
        d->AddRectFilled({cx - half * part, y}, {cx + half * part, y + px(7)}, bright, px(3.5f));
    }
    // What the elements would do
    Magick match = gd.findMagick(core.queue);
    if (!hasMagick(core.magicks, match)) match = Magick::None;
    const glm::vec2 h = m_hud.hint.middle();
    if (const Effect* ice = m_effects.find(Effect::Kind::Frozen)) { // neither walking nor casting: nothing else matters now
        const Box q = m_hud.queue;
        const Colour cold = of(Element::Ice);
        d->AddRectFilled({q.x0 - px(4), q.y0 - px(4)}, {q.x1 + px(4), q.y1 + px(4)}, faded(mixed(ink, cold, 0.25f), 0.88f), px(corner));
        d->AddRect({q.x0 - px(4), q.y0 - px(4)}, {q.x1 + px(4), q.y1 + px(4)}, cold, px(corner), px(3));
        const std::string t = "Frozen";
        const float r = s * 0.62f, len = 2 * r + px(12) + wide(m_title, px(look::heading), t), x = cx - len / 2 + r;
        ring(d, {x, qy}, r, ice->left / ice->full, cold, px(5));
        text(d, m_title, px(small), {x, qy - px(10)}, white, std::format("{:.0f}", std::ceil(ice->left)), 0.5f, false);
        text(d, m_title, px(look::heading), {x + r + px(12), qy - px(15)}, white, t, 0, false);
    } else if (match != Magick::None && !waiting) {
        const bool ready = core.magickCd[size_t(match)] <= 0;
        const std::string t = std::format("{}: {}", keyName(Action::Magick), magickName(match));
        text(d, m_title, px(strong), {h.x, h.y - px(13)}, ready ? gold : soft, ready ? t : std::format("{} in {:.0f} s", magickName(match), std::ceil(core.magickCd[size_t(match)])), 0.5f);
    } else if (core.queue.n > 0 && !waiting) {
        std::string t = spellTitle({Way::Forward, Magick::None, core.queue, true});
        if (core.queue.has(Element::Shield) && shieldStructure(core.queue) == StructureKind::Mine) t += "s";
        if (!(m_settings.learned & Settings::Clearing) && m_settings.keys[size_t(Action::Clear)].code) t += std::format("     {}: clear", keyName(Action::Clear)); // how to start over
        text(d, m_body, px(body), {h.x, h.y - px(11)}, white, t, 0.5f);
    }
}

// What is on us and for how long: bad things to the left of the queue, good ones to the right
void Ui::effectChips(ImDrawList* d) {
    for (bool help : {false, true}) {
        std::vector<Effect> list;
        for (const Effect& e : m_effects.all())
            if (helps(e.kind) == help && e.kind != Effect::Kind::Frozen) list.push_back(e); // that one covers the queue
        if (list.empty()) continue;
        const HudLayout::Cells cells = m_hud.cells(help ? m_hud.help : m_hud.harm, int(list.size()), !help);
        for (size_t i = 0; i < std::min(list.size(), cells.at.size()); ++i) {
            const Effect& e = list[i];
            const Box& b = cells.at[i];
            const Colour col = e.kind == Effect::Kind::Safe ? bright : e.kind == Effect::Kind::Haste ? gold : e.kind == Effect::Kind::Resist ? of(Element(std::countr_zero(e.mask))) : of(effectElement(e.kind));
            const float fresh = std::max(0.f, 1 - (e.full - e.left) / 0.3f), r = px(17), h = b.height();
            plate(d, b, look::plate, mixed(help ? faded(good, 0.75f) : faded(bad, 0.9f), white, fresh));
            const glm::vec2 c{b.x0 + (cells.names ? px(24) : px(21)), b.y0 + h / 2};
            d->AddCircle(im(c), r, faded(col, 0.25f), 36, px(4));
            ring(d, c, r, e.left / e.full, col, px(4));
            effectSign(d, e, c, r * (0.62f + 0.3f * fresh));
            const std::string left = e.left < 9.95f ? std::format("{:.0f}", std::ceil(e.left)) : std::format("{:.0f}", e.left);
            if (cells.names) {
                const float room = b.x1 - c.x - r - px(12);
                text(d, m_body, px(small) * std::min(1.f, room / wide(m_body, px(small), effectName(e.kind))), {c.x + r + px(7), b.y0 + px(3)}, white, effectName(e.kind), 0, false);
                text(d, m_body, px(small), {c.x + r + px(7), b.y0 + px(22)}, help ? good : warn, left + " s", 0, false);
            } else text(d, m_title, px(small), {b.x1 - px(4), b.y0 + h / 2 - px(10)}, white, left, 1, false);
        }
    }
}

void Ui::elementKeys(ImDrawList* d) {
    const Box& b = m_hud.keys;
    if (b.empty()) return;
    const float r = m_hud.keySize, row = 2 * r + px(23);
    for (int i = 0; i < kBasicElementCount; ++i) {
        const glm::vec2 c{b.x0 + r + float(i % 4) * r * 2.4f + (i >= 4 ? r * 0.6f : 0), b.y0 + r + float(i / 4) * row};
        slot(d, Element(i), c, r);
        const std::string name = keyName(Action(i));
        const float size = px(small) * std::min(1.f, r * 2.3f / wide(m_title, px(small), name));
        text(d, m_title, size, {c.x, c.y + r + px(1)}, white, name, 0.5f); // on a small plate of its own, so that it can be read on snow
    }
}

// The magicks at the lower right: what to queue, and how long until the next one
void Ui::magickCards(ImDrawList* d, const GameData& gd) {
    Magick match = gd.findMagick(m_session.self.queue);
    if (!hasMagick(m_session.self.magicks, match)) match = Magick::None;
    const PlayerCore& core = m_session.self;
    const Box& all = m_hud.magicks;
    if (all.empty()) return;
    const float cw = m_hud.card.x, ch = m_hud.card.y, between = px(8);
    const int count = std::popcount(core.magicks), columns = m_hud.cardsPerRow;
    if (!(m_settings.learned & Settings::Magicks)) text(d, m_body, px(small), {all.x1 - px(8), all.y0 - px(30)}, white, std::format("Magicks: queue, then {}", keyName(Action::Magick)), 1);
    int place = columns * ((count + columns - 1) / columns) - count; // the last row is full, the first one starts further right
    for (int i = 0; i < kMagickCount; ++i) {
        if (!hasMagick(core.magicks, Magick(i))) continue;
        const float x = all.x0 + float(place % columns) * (cw + between), y = all.y0 + float(place / columns) * (ch + between), cd = core.magickCd[size_t(i)];
        ++place;
        const Box b{x, y, x + cw, y + ch};
        float& ready = m_magickReady[i];
        ready = cd > 0 ? -1 : ready < 0 ? 0 : ready + ImGui::GetIO().DeltaTime;
        plate(d, b);
        const ElementSet& e = gd.magickElements[size_t(i)];
        const float r = std::min(px(14), cw * 0.145f);
        for (int j = 0; j < e.n; ++j) icon(d, e.e[size_t(j)], {x + cw / 2 + (float(j) - float(e.n - 1) / 2) * r * 2.25f, y + ch * 0.34f}, r, cd > 0 ? 0.35f : 1.f);
        const std::string name = magickName(Magick(i));
        const float room = cw - px(12);
        std::vector<std::string> lines = {name};
        if (const size_t gap = name.find(' '); m_hud.compact && gap != std::string::npos) lines = {name.substr(0, gap), name.substr(gap + 1)}; // in two lines rather than tiny
        float size = px(lines.size() > 1 ? 17.f : small);
        for (const std::string& l : lines) size = std::min(size, size * room / wide(m_body, size, l));
        const float mid = y + ch * 0.75f - size * 0.5f * float(lines.size());
        for (size_t l = 0; l < lines.size(); ++l) text(d, m_body, size, {x + cw / 2, mid + size * float(l)}, cd > 0 ? soft : white, lines[l], 0.5f, false);
        if (cd > 0) {
            const float f = glm::clamp(cd / std::max(gd.magickCooldown[size_t(i)], 0.1f), 0.f, 1.f);
            d->AddRectFilled({x, y + ch * (1 - f)}, {b.x1, b.y1}, faded(night, 0.5f), px(corner));
            text(d, m_title, px(34), {x + cw / 2, y + ch * 0.34f - px(17)}, white, std::format("{:.0f}", std::ceil(cd)), 0.5f);
        } else if (ready < 0.6f) { // here again
            const float k = 1 - ready / 0.6f, grow = px(10) * (1 - k);
            d->AddRectFilled({x, y}, {b.x1, b.y1}, faded(goldLit, 0.47f * k * k), px(corner));
            d->AddRect({x - grow, y - grow}, {b.x1 + grow, b.y1 + grow}, faded(gold, 0.9f * k), px(corner) + grow, px(3));
        }
        if (m_denyMagick == Magick(i) && m_deny > 0.05f) d->AddRect({x, y}, {b.x1, b.y1}, faded(bad, m_deny), px(corner), px(4));
        if (match == Magick(i) && cd <= 0) d->AddRect({x, y}, {b.x1, b.y1}, gold, px(corner), px(3.5f));
    }
}

// Nothing to do but watch
void Ui::watching(ImDrawList* d, const WorldView& v) {
    const u8 id = spectator.watching();
    if (id == kNoActor) return;
    const RosterEntry* p = m_session.known(id);
    const float cx = m_size.x / 2, y = m_size.y - px(margin);
    const bool only = m_session.watching(), others = (only || v.phase == Phase::Playing) && std::count_if(v.actors.begin(), v.actors.end(), [](const ActorState& a) { return (a.status & StAlive) && a.id < kMaxPlayers; }) > 1;
    text(d, m_title, px(34), {cx, y - px(others ? 76 : 40)}, nameColor(id), "Watching " + (p ? p->name : std::string("somebody")), 0.5f);
    if (others) text(d, m_body, px(small), {cx, y - px(28)}, bright, std::format("{}: next wizard     {}: previous wizard", keyName(Action::Cast), keyName(Action::Move)), 0.5f);
    if (isNight(m_session.matchInfo.mode) && !only) text(d, m_body, px(small), {cx, y - px(others ? 104 : 68)}, gold, "You return when this wave is over", 0.5f);
}

// Shows what the rules know about the map, on top of what the player sees. Only where nobody can gain anything by it.
void Ui::mapOverlay() {
    const Arena* a = m_scene.arena();
    if (!mapDebug || !a) return;
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    auto line = [&](vec2 p, vec2 q, ImU32 c, float w = 2, float y = 0.05f) {
        bool in0, in1;
        glm::vec2 s = m_scene.project(at(p, y), m_size, &in0), e = m_scene.project(at(q, y), m_size, &in1);
        if (in0 && in1) d->AddLine({s.x, s.y}, {e.x, e.y}, c, px(w));
    };
    auto outline = [&](bool circle, const Obb& b, ImU32 c, float y) {
        int n = circle ? 24 : 4;
        auto corner = [&](int i) {
            i %= n;
            return circle ? b.pos + dirFromAngle(2 * kPi * float(i) / float(n)) * b.half.x : b.pos + dirToWorld(b, vec2(i == 0 || i == 3 ? -b.half.x : b.half.x, i < 2 ? -b.half.y : b.half.y));
        };
        for (int i = 0; i < n; ++i) line(corner(i), corner(i + 1), c, 2, y);
    };
    auto frame = [&](vec2 h, ImU32 c) { outline(false, {{0, 0}, 0, h}, c, 0.05f); };
    for (const Zone& w : a->water) outline(w.isCircle, w.box, IM_COL32(80, 170, 255, 255), 0.05f);
    for (const Obstacle& o : a->obstacles) outline(o.isCircle, o.box, o.gap ? IM_COL32(255, 130, 30, 255) : o.low ? IM_COL32(255, 200, 60, 255) : IM_COL32(255, 80, 70, 255), 0.05f);
    if (a->round) outline(true, {{0, 0}, 0, vec2(a->radius)}, IM_COL32(255, 80, 70, 255), 0.05f);
    else frame(a->half, IM_COL32(255, 80, 70, 255));
    for (const Zone& z : a->ice) outline(z.isCircle, z.box, IM_COL32(170, 240, 255, 255), 0.05f);
    for (vec2 p : a->points) outline(true, {p, 0, vec2(m_scene.gd ? m_scene.gd->capture.radius : 3.5f)}, IM_COL32(120, 255, 160, 255), 0.06f);
    std::string legend = "F5  red: blocks everything   yellow: blocks walking only   orange: chasm   blue: water   light blue: ice   green circle: point";
    if (mapDebug >= 2) {
        legend += "   arrows: spawns (coloured: teams, white: everyone)   green: camera   violet: end of the circle";
        auto spawns = [&](const std::vector<Spawn>& v, ImU32 c) {
            for (const Spawn& s : v) {
                outline(true, {s.pos, 0, vec2(0.6f)}, c, 0.06f);
                line(s.pos, s.pos + dirFromAngle(s.facing) * 1.6f, c, 3);
            }
        };
        spawns(a->ffaSpawns, IM_COL32(255, 255, 255, 220));
        spawns(a->teamSpawns[0], look::team(0).text);
        spawns(a->teamSpawns[1], look::team(1).text);
        frame(a->cameraHalf, IM_COL32(110, 255, 130, 255));
        for (int r = 1; r <= a->symmetry; ++r) outline(true, {a->safeCenter(0, r), 0, vec2(1.6f)}, IM_COL32(230, 90, 255, 255), 0.06f);
    }
    if (mapDebug >= 3) {
        legend += "   white area: visible from the cursor";
        ImVec2 m = ImGui::GetMousePos();
        vec2 from = m_scene.pickGround({m.x, m.y}, m_size), last{0};
        for (int i = 0; i <= 240; ++i) {
            vec2 dir = dirFromAngle(2 * kPi * float(i) / 240), p = from + dir * a->raycast(from, dir, 60);
            if (i) line(last, p, IM_COL32(255, 255, 255, 230), 2, 0.07f);
            if (i % 10 == 0) line(from, p, IM_COL32(255, 255, 255, 50), 1, 0.07f);
            last = p;
        }
    }
    text(d, m_body, px(look::small), {m_size.x / 2, m_size.y - px(30)}, look::bright, legend, 0.5f);
}

void Ui::debugOverlay(ImDrawList* d) {
    NetStats s = m_session.stats();
    std::string lag = m_settings.simulateLag ? std::format("simulated: {} ms, {} ms jitter, {:.0f}% loss", m_settings.simLatency, m_settings.simJitter, m_settings.simLoss * 100) : "no simulated lag";
    std::vector<std::string> t = {std::format("{:.0f} fps", m_fps), std::format("ping {} ms, packet loss {:.1f}%", s.ping, s.loss * 100), std::format("{} inputs in flight, last correction {:.3f}", s.pending, s.correction), lag};
    if (frames >= frameTimes.size()) {
        auto x = frameTimes;
        std::sort(x.begin(), x.end());
        t.push_back(std::format("frame  p95 {:.1f}  p99 {:.1f}  longest {:.1f} ms", x[x.size() * 95 / 100], x[x.size() * 99 / 100], x.back()));
    }
    t.push_back(std::format("CPU  game {:.2f}  scene {:.2f}  recording {:.2f} ms", cpuGame, cpuScene, times.cpuRecord));
    t.push_back(std::format("GPU  total {:.2f} ms", times.gpuTotal));
    for (int i = 0; i < kPassCount; ++i) t.push_back(std::format("       {:.2f}  {}", times.gpu[size_t(i)], passName(Pass(i))));
    t.push_back(std::format("{} lights ({} with shadows), {} meshes, {} particles", times.lights, times.shadowed, times.meshes, times.particles));
    float y = px(16);
    for (const std::string& l : t) {
        text(d, m_body, px(look::small), {px(16), y}, look::good, l);
        y += px(24);
    }
}

// Wider or taller screens show no more of the battle than others.
void Ui::sideMasks(ImDrawList* d) {
    glm::vec4 f = commonFrame(m_size);
    ImU32 dark = look::night, clear = look::faded(look::night, 0);
    float soft = px(26);
    if (f.x > 1) {
        d->AddRectFilled({0, 0}, {f.x, m_size.y}, dark);
        d->AddRectFilled({f.x + f.z, 0}, {m_size.x, m_size.y}, dark);
        d->AddRectFilledMultiColor({f.x, 0}, {f.x + soft, m_size.y}, dark, clear, clear, dark);
        d->AddRectFilledMultiColor({f.x + f.z - soft, 0}, {f.x + f.z, m_size.y}, clear, dark, dark, clear);
    }
    if (f.y > 1) {
        d->AddRectFilled({0, 0}, {m_size.x, f.y}, dark);
        d->AddRectFilled({0, f.y + f.w}, {m_size.x, m_size.y}, dark);
    }
}

void Ui::edges(ImDrawList* d, glm::vec3 color, float alpha, float width) {
    glm::vec4 f = commonFrame(m_size);
    ImU32 c = toU32(color, alpha), z = toU32(color, 0);
    float x0 = f.x, x1 = f.x + f.z, y0 = f.y, y1 = f.y + f.w, e = px(width);
    d->AddRectFilledMultiColor({x0, y0}, {x0 + e, y1}, c, z, z, c);
    d->AddRectFilledMultiColor({x1 - e, y0}, {x1, y1}, z, c, c, z);
}

// Everything that fades: pops, refused casts, low health.
void Ui::feedback(ImDrawList* d, const WorldView& v, float dt) {
    const Tuning& tune = m_scene.fx.tune;
    for (float& p : m_pop) p *= std::exp(-dt * 13);
    m_mix.age += dt;
    m_clearAge += dt;
    m_deny *= std::exp(-dt * 7);
    m_denyAge += dt;
    m_sinceKill += dt;
    m_sinceHurt += dt;
    m_sinceLead += dt;
    m_bigAge += dt;
    m_beat += dt;
    m_spawnGlow = std::max(0.f, m_spawnGlow - dt * 1.4f);
    if (m_spawnGlow > 0) edges(d, {0.30f, 0.50f, 1.0f}, 0.45f * m_spawnGlow * m_spawnGlow, 260);

    const ActorState* me = find(v, m_session.slot);
    if (!me || !m_session.gd) return;
    if (me->health < m_lastHealth - 0.01f) m_sinceHurt = 0;
    m_lastHealth = me->health;
    const float k = me->health / m_session.gd->wizard.health, low = tune("moments.lowHealth");
    m_healthTrail = k >= m_healthTrail ? k : std::max(k, m_healthTrail - dt * (m_sinceHurt < 0.35f ? 0.1f : 0.8f));
    if ((me->status & StAlive) && k < low && v.phase == Phase::Playing && m_session.state == Session::State::Match) { // the red edge means only this
        if (m_beat > 0.62f + 0.45f * k / low) {
            m_beat = 0;
            m_audio.play(Sound::Heartbeat, tune("sound.heartbeat.volume"));
        }
        edges(d, {0.75f, 0.01f, 0.01f}, 0.16f + 0.26f * std::exp(-m_beat * 5), 210);
    }
}

void Ui::lesson(ImDrawList* d, const WorldView& v) {
    // What has changed since the last frame
    if (tutorial.step() != m_lessonStep || tutorial.task() != m_lessonTask) {
        const bool further = tutorial.step() == m_lessonStep && tutorial.task() > m_lessonTask;
        if (const int all = m_settings.lessons | tutorial.learned(); all != m_settings.lessons) m_settings.lessons = all, settingsChanged = true;
        if (further) play("pointTaken", Sound::PointTaken, tutorial.praise() ? 1.f : 0.65f, tutorial.praise() ? 1.f : 1.2f);
        if (tutorial.finished() && m_lessonStep != tutorial.step()) paused = true; // shows the end
        m_lessonStep = tutorial.step();
        m_lessonTask = tutorial.task();
    }
    if (tutorial.finished()) return;
    static constexpr const char* praises[] = {"Well done!", "Great!", "That is it!", "Perfect!"};
    const std::vector<Tutorial::Task> tasks = tutorial.tasks();

    if (const auto m = tutorial.marker(); m && m_scene.ready()) { // where to go
        for (float grow : {0.f, std::fmod(m_time * 0.8f, 1.f)}) groundRing(d, *m, 1.1f + 0.6f * grow, faded(goldLit, 1 - grow), grow == 0 ? faded(gold, 0.24f) : 0);
        bool visible;
        const glm::vec2 tip = m_scene.project(at(*m, 1.0f + 0.25f * std::sin(m_time * 5)), m_size, &visible);
        if (visible) d->AddTriangleFilled({tip.x - px(17), tip.y - px(26)}, {tip.x + px(17), tip.y - px(26)}, im(tip), gold);
    }

    const ActorState* me = nullptr;
    for (const ActorState& x : v.actors)
        if (x.id == m_session.slot && x.status & StAlive) me = &x;
    if (me && m_scene.ready()) {
        const Tutorial::Task* now = tutorial.praise() ? nullptr : &tasks[size_t(tutorial.task())];
        if (const ActorState* t = tutorial.target(v, me->pos); t && t->queue.n == 0) { // whom it is about
            const ImU32 col = now->at == Tutorial::At::Friend ? good : gold;
            groundRing(d, t->pos, 0.95f + 0.08f * std::sin(m_time * 5), col);
            bool visible;
            const glm::vec2 tip = m_scene.project(at(t->pos, 3.6f), m_size, &visible) - glm::vec2(0, px(20) + px(7) * std::sin(m_time * 5));
            if (visible) d->AddTriangleFilled({tip.x - px(15), tip.y - px(23)}, {tip.x + px(15), tip.y - px(23)}, im(tip), col);
        }
        // The next keys, at the feet of the wizard, where everybody looks
        const std::string keys = m_session.self.cast == CastState::None ? tutorial.prompt(m_session.self.queue) : "";
        if (!keys.empty()) {
            const float s = px(24), w = keyText(nullptr, {}, s, 1e6f, white, keys, true), inside = px(12);
            const glm::vec2 feet = m_scene.project(at(me->pos, 0), m_size) + glm::vec2(-w / 2, px(30));
            plate(d, {feet.x - inside, feet.y - px(9), feet.x + w + inside, feet.y + s * 1.28f + px(9)}, faded(panel, 0.88f), faded(gold, 0.6f), look::cornerSmall);
            keyText(d, feet, s, 1e6f, white, keys);
        }
    }

    // One sentence at the top, in the place of the score
    const Box& b = m_hud.lesson;
    const float pad = px(18), size = px(look::strong), inner = b.width() - 2 * pad, cx = b.middle().x;
    const char* hint = tutorial.oops() ? "That hit your friend!" : tutorial.hint();
    auto content = [&](ImDrawList* o) { // null: only measures
        float at = b.y0 + px(12);
        if (o)
            for (int i = 0; i < Tutorial::kSteps; ++i) o->AddCircleFilled({cx + px(19) * (float(i) - float(Tutorial::kSteps - 1) / 2), at + px(5)}, px(i == tutorial.step() ? 6.5f : 5.f), i < tutorial.step() ? good : i == tutorial.step() ? gold : lit, 16);
        at += px(20);
        const std::string head = tutorial.praise() ? praises[m_lessonStep % 4] : tutorial.title();
        const float title = px(look::heading) * std::min(1.f, inner / wide(m_title, px(look::heading), head));
        if (o) text(o, m_title, title, {cx, at}, tutorial.praise() ? good : gold, head, 0.5f, false);
        at += px(42);
        const int i = std::min(tutorial.task(), int(tasks.size()) - 1);
        const std::string line = tasks[size_t(i)].text + (tasks[size_t(i)].count > 1 && !tutorial.praise() ? std::format("  {} of {}", tutorial.count(), tasks[size_t(i)].count) : "");
        auto centred = [&](const std::string& t, float s, ImU32 col) {
            const float w = std::min(keyText(nullptr, {}, s, 1e6f, col, t, true), inner);
            at += keyText(o, {cx - w / 2, at}, s, inner, col, t);
        };
        centred(line, size, tutorial.praise() ? quiet : bright);
        if (hint) at += px(4), centred(hint, px(small), tutorial.oops() ? look::bad : warn);
        else at += px(4);
        if (o && !hint) text(o, m_body, px(small), {cx, at}, quiet, "Esc: skip, repeat or leave", 0.5f, false);
        if (!hint) at += px(26);
        return at + px(8);
    };
    plate(d, {b.x0, b.y0, b.x1, content(nullptr)}, faded(panel, 0.95f), goldDeep);
    content(d);
}

void Ui::groundRing(ImDrawList* d, vec2 place, float radius, ImU32 col, ImU32 fill) {
    constexpr int n = 40;
    ImVec2 p[n];
    for (int i = 0; i < n; ++i) {
        bool visible;
        p[i] = im(m_scene.project(at(place + dirFromAngle(2 * kPi * float(i) / n) * radius, 0.05f), m_size, &visible));
        if (!visible) return;
    }
    if (fill) d->AddConvexPolyFilled(p, n, fill);
    d->AddPolyline(p, n, col, ImDrawFlags_Closed, px(4));
}

void Ui::hud(const WorldView& v, Input& in, float dt) {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    sideMasks(d);
    const Mode mode = m_session.matchInfo.mode;
    // Sounds that follow the clock
    if (v.phase == Phase::Countdown) {
        const int n = int(std::ceil(v.timer));
        if (n != m_lastBeep && n > 0) play("beep", Sound::Beep);
        m_lastBeep = n;
    }
    if (v.phase != m_lastPhase) {
        if (v.phase == Phase::Playing) {
            play(isNight(mode) ? "bell" : "go", isNight(mode) ? Sound::Bell : Sound::Go);
            if (isNight(mode)) {
                const bool lich = m_session.gd && Night::lichComes(*m_session.gd, v.round), special = v.twist != Twist::None;
                m_banner.tell({.text = std::format("Wave {}", v.round) + (lich ? ": the Lich is coming" : special ? std::string(": ") + twistName(v.twist) : ""), .colour = lich || special ? strange : gold, .stays = 2, .weight = 5});
            } else if (!tutorial.on() && mode != Mode::Sandbox) m_banner.tell({.text = "Fight!", .colour = gold, .stays = 0.9f, .weight = 5});
        }
        if (v.phase == Phase::Countdown) m_toldPoint = m_toldShrink = false, m_lastAlive = 0, m_banner.clear(); // a new round
        if ((v.phase == Phase::RoundEnd || v.phase == Phase::MatchEnd) && !(v.phase == Phase::MatchEnd && m_lastPhase == Phase::RoundEnd)) {
            const RosterEntry* me = m_session.player(m_session.slot);
            const bool won = v.winner != kNoActor && (m_session.watching() || v.winner == (hasFriends(mode) ? (me ? me->team : kNoActor) : m_session.slot));
            if (isNight(mode) && v.phase == Phase::RoundEnd) play("dawn", Sound::Dawn); else
            if (!m_audio.hasMusic() || !Conductor::decided(v, Conductor::stage(m_session))) play(won || v.winner == kNoActor ? "win" : "lose", won || v.winner == kNoActor ? Sound::Win : Sound::Lose); // the music has an ending of its own
        }
        if (v.phase == Phase::MatchEnd && m_askLeave) resume(); // there is nothing left to give up
        m_lastPhase = v.phase;
        m_lastBeep = 0;
    }

    // What is true for our wizard now
    const ActorState* me = find(v, m_session.slot);
    const bool alive = me && (me->status & StAlive), over = v.phase == Phase::MatchEnd;
    const Arena* arena = m_scene.arena();
    if (me) {
        m_effects.update(m_session.self, m_session.times(), me->resistMask);
        m_burning = me->status & StBurning;
        if (alive) m_wet = me->status & StWet, m_frozen = me->status & StFrozen, m_lived = true, m_deadFor = 0;
        else m_deadFor += dt;
        m_outside = alive && v.safeRadius > 0 && v.phase == Phase::Playing && arena && glm::length(me->pos - arena->safeCenter(v.safeRadius, v.round)) > v.safeRadius;
    }
    m_damage.update(dt);
    bool boss = false;
    for (const ActorState& a : v.actors) {
        if (a.id < m_foes.size()) m_foes[a.id] = a.foe, m_rivals[a.id] = a.id >= kMaxPlayers && !(a.status & StDummy);
        boss |= a.foe == Foe::Lich && (a.status & StAlive);
    }
    if (isNight(mode) && v.phase == Phase::RoundEnd) { // three, two, one
        const int n = int(std::ceil(v.timer));
        if (n != m_lastBeep && n > 0 && n < 4) play("beep", Sound::Beep);
        m_lastBeep = n;
    }

    // Where everything goes
    const float menuScale = m_scale;
    HudWants wants;
    wants.magicks = me && !over ? std::popcount(m_session.self.magicks) : 0;
    wants.keys = m_settings.showKeys && !over && !m_session.watching();
    wants.points = arena && isTeamMode(mode) ? int(std::min(v.points.size(), arena->points.size())) : 0;
    wants.wizards = mode == Mode::LastWizardStanding || (isNight(mode) && std::count_if(m_session.roster.players.begin(), m_session.roster.players.end(), [](const RosterEntry& p) { return p.playing; }) > 1);
    wants.rounds = !isNight(mode);
    wants.boss = boss && isNight(mode) && !over;
    m_hud = HudLayout(m_size, m_scale, wants);
    m_scale = m_hud.scale;

    // At the edge of a map the camera stops, and our wizard can walk behind the HUD: that part makes way
    Box body;
    if (alive && !over && m_scene.ready()) {
        const glm::vec2 feet = m_scene.project(at(me->pos, 0), m_size), top = m_scene.project(at(me->pos, 3.4f), m_size);
        body = {top.x - px(50), top.y, top.x + px(50), feet.y};
    }
    auto hidden = [&](std::initializer_list<Box> parts) { return std::any_of(parts.begin(), parts.end(), [&](const Box& b) { return b.overlaps(body); }); };
    const std::array<bool, 4> behind = {hidden({m_hud.score, m_hud.second, m_hud.boss}), hidden({m_hud.health, m_hud.queue}), hidden({m_hud.keys}), hidden({m_hud.magicks})};
    for (size_t i = 0; i < behind.size(); ++i) m_veil[i] = glm::clamp(m_veil[i] + (behind[i] ? dt : -dt) * 6, 0.f, 1.f);

    feedback(d, v, dt);
    const Box& f = m_hud.frame;
    d->PushClipRect({f.x0, f.y0}, {f.x1, f.y1}, true);
    if (alive && !over && m_scene.ready()) damageArcs(d, *me);
    overhead(d, v);
    d->PopClipRect();
    m_cardTop = m_size.y;
    if (me && m_session.gd && !over) {
        if (alive) {
            { Veil veil(d, m_veil[1], 0.55f); playerPanel(d, *me); }
            effectChips(d);
            { Veil veil(d, m_veil[3], 0.3f); magickCards(d, *m_session.gd); }
            if (m_settings.showKeys) { Veil veil(d, m_veil[2], 0.3f); elementKeys(d); }
        } else if (m_lived && finale <= 0) {
            if (spectator.on() && m_deadFor > kCardStays) watching(d, v);
            else deathCard(d, v, *me);
        }
    }
    if (m_session.watching() && !over && finale <= 0) watching(d, v);
    { Veil veil(d, m_veil[0], 0.3f); scoreHeader(d, v); bossBar(d, v); }
    if (isNight(mode)) enemySigns(d, v);
    if (tutorial.on()) lesson(d, v);
    if (isNight(mode) && !m_session.watching()) nightBest(v);
    if (!over) matchNews(v);
    connectionNews();
    banner(d, v, dt);
    personal(d, v, dt);
    killFeed(d, dt);
    signals(over ? ImGui::GetForegroundDrawList() : d, v, in, dt);
    m_scale = menuScale;

    if (over && finale <= 0 && !paused) summary(v);
    else if (in.down(Action::Scoreboard) && !over) scoreboard(v);
    if (showDebug) debugOverlay(d);
}

} // namespace wz
