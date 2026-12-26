#include "ui.hpp"
#include "conductor.hpp"
#include <bit>
#include <format>

namespace wz {

static std::string clock(float s) {
    int t = int(std::ceil(std::max(0.f, s)));
    return std::format("{}:{:02}", t / 60, t % 60);
}

ImU32 Ui::nameColor(u8 slot, float alpha) const {
    const RosterEntry* p = m_session.known(slot);
    return toU32(glm::mix(playerColor(slot, p ? p->team : 0, m_session.matchInfo.mode), glm::vec3(1), 0.25f), alpha);
}

void Ui::onMatchStart() {
    m_kills.clear();
    m_lastPhase = Phase::Lobby;
    m_hurt = 0;
    m_goTime = 10;
    paused = false;
    finale = 0;
    m_momentAge = m_mix.age = m_denyAge = 10;
    m_deny = 0;
    m_series = 0;
    m_sinceKill = 100;
    m_killer.clear();
    m_lived = false;
    m_lost.clear();
    spectator.reset();
    m_lastHealth = m_healthTrail = 0;
    std::fill(std::begin(m_magickReady), std::end(m_magickReady), 10.f);
}

// The part of the queue that the next element goes to: while a cast waits for its turn, that is the spell after it.
static ElementSet openQueue(const PlayerCore& p) {
    if (p.castWant <= 0) return p.queue;
    ElementSet s;
    for (int i = 0; i < p.laterCount; ++i) pushElement(s, p.later[i]);
    return s;
}

void Ui::onElements(const InputCmd& in) {
    if (m_lastPhase == Phase::MatchEnd) return; // nothing to fight for any more
    if (in.buttons & BtnClear && m_session.self.alive) {
        const PlayerCore& p = m_session.self;
        if (p.queue.n + p.laterCount > 0) m_audio.play(Sound::Cancel, m_scene.fx.tune("sound.element.volume") * 1.15f);
        m_cleared = p.queue;
        m_clearAge = 0;
    }
    if (in.pressCount == 0) return;
    if (!m_session.self.alive) {
        m_audio.play(Sound::Deny, 0.6f * m_scene.fx.tune("sound.deny.volume"));
        return;
    }
    ElementSet q = in.buttons & BtnClear ? ElementSet{} : openQueue(m_session.self);
    for (int i = 0; i < in.pressCount; ++i) onElement(in.presses[i], q);
}

void Ui::onElement(Element e, ElementSet& queue) {
    float volume = m_scene.fx.tune("sound.element.volume");
    const ElementSet before = queue;
    bool ok = pushElement(queue, e);
    const ElementSet& after = queue;
    tutorial.onElements(before, after);
    if (!ok) { // no room
        m_deny = 1;
        m_denyAge = 0;
        m_denyText = "Three elements at most";
        m_denyMagick = Magick::None;
        m_audio.play(Sound::Deny, m_scene.fx.tune("sound.deny.volume"));
        return;
    }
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
    if (c.kind != CastKind::Fail || m_lastPhase == Phase::MatchEnd) return;
    m_deny = 1;
    m_denyMagick = c.magick;
    if (m_denyAge > 0.12f) m_audio.play(Sound::Deny, m_scene.fx.tune("sound.deny.volume"));
    m_denyAge = 0;
    switch (c.fail) {
    case CastFail::EmptyQueue: m_denyText = "No elements"; break;
    case CastFail::TooEarly: m_denyText = "Too early"; break;
    case CastFail::NoMagick: m_denyText = "Not a magick"; break;
    case CastFail::MagickCooldown: m_denyText = std::format("{} in {:.0f} s", magickName(c.magick), std::ceil(m_session.self.magickCd[size_t(c.magick)])); break;
    case CastFail::NotTaken: m_denyText = std::format("You did not take {} along", magickName(c.magick)); break;
    case CastFail::NoTarget: m_denyText = "Nobody there to swap with"; break;
    }
}

void Ui::onEvent(const GameEvent& e, const Session& s) {
    const u8 me = s.slot;
    tutorial.onEvent(e, s);
    if (e.type == EventType::Respawn && e.actor == me) m_spawnGlow = 1, m_killer.clear();
    if (e.type == EventType::PointTaken || e.type == EventType::PointLost) {
        const RosterEntry* p = s.known(me);
        if (!p || !s.arena) return;
        bool taken = e.type == EventType::PointTaken, ours = e.flags == p->team, good = taken == ours;
        std::string which = s.arena->points.size() < 2 ? "The point" : std::format("Point {}", char('A' + e.value % 26));
        m_moment = "";
        m_momentSmall = which + (taken ? ours ? " is ours" : " was taken by the enemy" : ours ? " is slipping away" : " is neutral again");
        m_momentColor = good ? IM_COL32(120, 255, 150, 255) : IM_COL32(255, 120, 105, 255);
        m_momentAge = 0;
        if (taken || ours) m_audio.play(good ? Sound::PointTaken : Sound::PointLost, 0.8f);
        return;
    }
    if (e.type != EventType::Death) return;
    if (e.actor == me) {
        const RosterEntry* by = s.known(e.other);
        m_killer = by && e.other != me ? "Defeated by " + by->name : "";
        m_series = 0;
    } else if (e.other == me) {
        const RosterEntry *a = s.known(me), *b = s.known(e.actor);
        bool friendly = a && b && isTeamMode(s.matchInfo.mode) && a->team == b->team;
        if (friendly && (e.flags & DeathReflected)) return; // an accident without a penalty
        m_series = friendly ? 0 : m_sinceKill < m_scene.fx.tune("moments.multiKill") ? m_series + 1 : 1;
        if (!friendly) m_sinceKill = 0;
        static constexpr const char* series[] = {"", "", "Double kill!", "Triple kill!", "Quadruple kill!", "Unstoppable!"};
        m_moment = friendly ? "Team kill!" : series[std::min(m_series, 5)];
        m_momentSmall = (friendly ? "That was " : "You defeated ") + (b ? b->name : std::string("a dummy"));
        m_momentColor = friendly ? IM_COL32(255, 110, 95, 255) : IM_COL32(255, 215, 100, 255);
        m_momentAge = 0;
        if (friendly) m_audio.play(Sound::Deny, 0.6f, 0.8f);
        else {
            m_audio.play(Sound::Kill, 0.9f, 1 + 0.09f * float(std::min(m_series, 6) - 1));
            if (m_series > 1) m_audio.play(Sound::MultiKill, 0.7f, 1 + 0.06f * float(std::min(m_series, 6) - 2));
        }
    }
    KillEntry k;
    auto name = [&](u8 id) { const RosterEntry* p = s.known(id); return p ? p->name : std::string("Training dummy"); };
    k.victim = name(e.actor);
    k.fell = e.flags & DeathFell;
    k.victimColor = nameColor(e.actor);
    if (e.other != kNoActor && e.other != e.actor) {
        k.killer = name(e.other);
        k.killerColor = nameColor(e.other);
        const RosterEntry *a = s.known(e.other), *b = s.known(e.actor);
        if (a && b && isTeamMode(s.matchInfo.mode) && a->team == b->team) k.team = true;
    }
    k.mine = e.actor == me ? -1 : e.other == me ? 1 : 0;
    m_kills.push_back(k);
    if (m_kills.size() > 6) m_kills.erase(m_kills.begin());
}

// Who lost the connection, who is back and who has given up: found by comparing the list of players
void Ui::connectionNews() {
    auto tell = [&](const std::string& news) {
        m_kills.push_back({.news = news});
        if (m_kills.size() > 6) m_kills.erase(m_kills.begin());
    };
    for (const RosterEntry& p : m_session.roster.players)
        if (p.lostFor && p.playing && m_lost.emplace(p.slot, p.name).second) tell(p.name + " lost the connection");
    std::erase_if(m_lost, [&](const auto& l) {
        const RosterEntry* p = m_session.player(l.first);
        bool same = p && p->name == l.second;
        if (same && p->lostFor) return false;
        tell(l.second + (same ? " is back" : " did not come back"));
        return true;
    });
}

void Ui::overhead(ImDrawList* d, const WorldView& v) {
    if (!m_scene.ready()) return;
    for (const ActorState& a : v.actors) {
        if (!(a.status & StAlive)) continue;
        bool visible, me = a.id == m_session.slot, dummy = a.status & StDummy;
        glm::vec2 p = m_scene.project(at(a.pos, 3.0f), m_size, &visible);
        if (!visible || p.x < -200 || p.x > m_size.x + 200 || p.y < -100 || p.y > m_size.y + 100) continue;
        const RosterEntry* r = m_session.player(a.id);
        float max = m_session.gd ? (dummy ? m_session.gd->sandbox.dummyHealth : m_session.gd->wizard.health) : 100;
        float w = px(me ? 92 : 78), h = px(9), k = glm::clamp(a.health / max, 0.f, 1.f);
        ImU32 col = dummy ? IM_COL32(210, 210, 200, 255) : nameColor(a.id);
        d->AddRectFilled({p.x - w / 2 - 2, p.y - 2}, {p.x + w / 2 + 2, p.y + h + 2}, IM_COL32(18, 12, 34, 220), h * 0.5f);
        if (k > 0) d->AddRectFilled({p.x - w / 2, p.y}, {p.x - w / 2 + w * k, p.y + h}, col, h * 0.4f);
        if (a.ward > 0) d->AddRectFilled({p.x - w / 2, p.y - px(5)}, {p.x - w / 2 + w * glm::clamp(a.ward / max, 0.f, 1.f), p.y - px(1)}, toU32(elementColor(Element::Shield)), 2);
        for (int i = 1; i < 4; ++i) d->AddLine({p.x - w / 2 + w * float(i) / 4, p.y}, {p.x - w / 2 + w * float(i) / 4, p.y + h}, IM_COL32(18, 12, 34, 130));
        float y = p.y - px(26);
        if (!me && r) text(d, m_body, px(17), {p.x, y}, col, r->name, 0.5f);
        // Queue: what this wizard is about to cast. Friends and enemies alike, so you can counter it.
        const ElementSet& q = a.cast != CastState::None ? a.spell : a.queue;
        float s = px(me ? 15 : 12);
        if (q.n > 0)
            for (int i = 0; i < q.n; ++i) slot(d, q.e[size_t(i)], {p.x + (float(i) - float(q.n - 1) / 2) * s * 2.25f, (me ? p.y : y) - s - px(6)}, s, a.cast != CastState::None ? 0.6f : 1.f);
        if (dummy && q.n > 0 && a.cast == CastState::None) // here it comes
            text(d, m_title, px(38) * (1 + 0.12f * std::sin(m_time * 14)), {p.x, y - px(76)}, IM_COL32(255, 170, 60, 255), "!", 0.5f);
        // Statuses to the right of the bar, as symbols
        float x = p.x + w / 2 + px(13);
        auto st = [&](u8 bit, Element e) {
            if (a.status & bit) {
                icon(d, e, {x, p.y + h / 2}, px(9));
                x += px(20);
            }
        };
        st(StWet, Element::Water);
        st(StBurning, Element::Fire);
        if (a.status & StFrozen) st(StFrozen, Element::Ice);
        else st(StChilled, Element::Cold);
        // Shields on themselves to the left of the bar: the symbol of the element in the outline of a shield
        x = p.x - w / 2 - px(17);
        for (int e = 0; e < kElementCount; ++e)
            if (a.resistMask >> e & 1) {
                float r = px(12), cy = p.y + h / 2;
                ImVec2 shape[] = {{x - r, cy - r}, {x + r, cy - r}, {x + r, cy + r * 0.25f}, {x, cy + r * 1.2f}, {x - r, cy + r * 0.25f}};
                d->AddConvexPolyFilled(shape, 5, IM_COL32(18, 12, 34, 235));
                d->AddPolyline(shape, 5, toU32(elementColor(Element(e))), ImDrawFlags_Closed, px(2));
                icon(d, Element(e), {x, cy - r * 0.1f}, r * 0.62f);
                x -= px(29);
            }
    }
    for (const FloatText& t : m_scene.fx.texts) {
        bool visible;
        glm::vec2 p = m_scene.project(t.pos, m_size, &visible);
        if (!visible || t.value < 1) continue;
        int alpha = int(255 * glm::clamp((1 - t.age) * 2.5f, 0.f, 1.f));
        ImU32 col = t.heal ? IM_COL32(110, 255, 120, alpha) : t.mine ? IM_COL32(255, 95, 85, alpha) : IM_COL32(255, 235, 150, alpha);
        text(d, m_title, px(24 + std::min(t.value, 50.f) * 0.35f), p, col, std::format("{}{:.0f}", t.heal ? "+" : "", t.value), 0.5f);
    }
}

void Ui::scoreHeader(ImDrawList* d, const WorldView& v) {
    float cx = m_size.x / 2, y = px(14);
    auto box = [&](float x0, float x1, ImU32 col) { d->AddRectFilled({x0, y}, {x1, y + px(56)}, col, px(12)); };
    Mode mode = m_session.matchInfo.mode;
    if (isTeamMode(mode)) {
        box(cx - px(190), cx - px(66), IM_COL32(40, 90, 235, 235));
        box(cx + px(66), cx + px(190), IM_COL32(225, 50, 45, 235));
        box(cx - px(60), cx + px(60), IM_COL32(24, 18, 44, 235));
        text(d, m_title, px(38), {cx - px(128), y + px(8)}, IM_COL32_WHITE, std::to_string(v.teamScore[0]), 0.5f);
        text(d, m_title, px(38), {cx + px(128), y + px(8)}, IM_COL32_WHITE, std::to_string(v.teamScore[1]), 0.5f);
        text(d, m_title, px(30), {cx, y + px(12)}, v.phase == Phase::Playing && v.timer < 30 ? IM_COL32(255, 200, 80, 255) : IM_COL32_WHITE, v.phase == Phase::Playing ? clock(v.timer) : "-", 0.5f);
        text(d, m_body, px(16), {cx, y + px(60)}, IM_COL32(220, 215, 240, 230), mode == Mode::Capture ? std::format("First to {}", m_session.matchInfo.scoreToWin) : std::format("First to {} kills", m_session.matchInfo.killsToWin), 0.5f);
        points(d, v, {cx, y + px(108)});
        const RosterEntry* me = m_session.player(m_session.slot);
        if (me) text(d, m_body, px(16), {cx + (me->team ? px(128) : -px(128)), y + px(60)}, IM_COL32(255, 240, 200, 255), "Your team", 0.5f);
    } else if (mode == Mode::LastWizardStanding) {
        box(cx - px(110), cx + px(110), IM_COL32(24, 18, 44, 235));
        text(d, m_title, px(32), {cx, y + px(11)}, IM_COL32_WHITE, std::format("Round {}", v.round), 0.5f);
        if (v.phase == Phase::Playing)
            text(d, m_body, px(18), {cx, y + px(60)}, v.timer > 0 ? IM_COL32(220, 215, 240, 230) : IM_COL32(255, 130, 240, 255), v.timer > 0 ? "Circle shrinks in " + clock(v.timer) : "The circle is shrinking!", 0.5f);
        const auto& all = m_session.roster.players;
        float x = cx - float(std::count_if(all.begin(), all.end(), [](const RosterEntry& p) { return p.playing; }) - 1) * px(46) / 2; // round wins
        for (const RosterEntry& p : all) {
            if (!p.playing) continue; // in the lobby
            bool alive = std::any_of(v.actors.begin(), v.actors.end(), [&](const ActorState& a) { return a.id == p.slot && (a.status & StAlive); });
            d->AddCircleFilled({x, y + px(104)}, px(18), nameColor(p.slot, alive ? 1.f : 0.3f), 24);
            text(d, m_title, px(20), {x, y + px(94)}, IM_COL32_WHITE, std::to_string(p.score), 0.5f);
            x += px(46);
        }
    } else {
        box(cx - px(130), cx + px(130), IM_COL32(24, 18, 44, 235));
        text(d, m_title, px(32), {cx, y + px(11)}, IM_COL32_WHITE, tutorial.on() ? "Tutorial" : m_training.active() ? "Training" : "Sandbox", 0.5f);
        text(d, m_body, px(18), {cx, y + px(60)}, IM_COL32(220, 215, 240, 230), tutorial.on() ? "Esc: repeat, skip or leave" : m_training.active() ? "Esc: dummies, cooldowns and other maps" : "Practise on the dummies. A match starts once friends join.", 0.5f);
    }
}

// One symbol per point: the colour shows who holds it, the arc how far it is taken.
void Ui::points(ImDrawList* d, const WorldView& v, glm::vec2 mid) {
    const Arena* a = m_scene.arena();
    if (!a) return;
    size_t n = std::min(v.points.size(), a->points.size());
    glm::vec4 f = commonFrame(m_size);
    for (size_t i = 0; i < n; ++i) {
        const PointState& p = v.points[i];
        ImU32 team = p.hold < 0 ? IM_COL32(60, 120, 255, 255) : IM_COL32(245, 65, 55, 255), neutral = IM_COL32(150, 145, 165, 255);
        ImU32 fill = p.owner == kNoActor ? IM_COL32(40, 34, 60, 235) : p.owner ? IM_COL32(190, 40, 36, 245) : IM_COL32(36, 80, 215, 245);
        std::string name(1, n < 2 ? '*' : char('A' + i));
        auto symbol = [&](glm::vec2 c, float r) {
            d->AddCircleFilled(im(c), r, fill, 32);
            d->AddCircle(im(c), r, p.contested && std::fmod(m_time, 0.4f) < 0.2 ? IM_COL32(255, 205, 80, 255) : neutral, 32, px(3));
            if (std::abs(p.hold) > 0.01f) {
                d->PathArcTo(im(c), r, -kPi / 2, -kPi / 2 + 2 * kPi * std::abs(p.hold), 32);
                d->PathStroke(team, 0, px(5));
            }
            text(d, m_title, r * 1.25f, {c.x, c.y - r * 0.66f}, IM_COL32_WHITE, name, 0.5f);
        };
        symbol(mid + glm::vec2((float(i) - float(n - 1) / 2) * px(64), 0), px(24));
        // An arrow at the edge of the picture if the point is out of sight
        bool front;
        glm::vec2 s = m_scene.project(at(a->points[i], 0), m_size, &front), c{f.x + f.z / 2, f.y + f.w / 2}, half{f.z / 2 - px(60), f.w / 2 - px(150)};
        glm::vec2 off = (front ? s - c : c - s);
        float over = std::max(std::abs(off.x) / half.x, std::abs(off.y) / half.y);
        if (over <= 1.1f && front) continue;
        glm::vec2 dir = glm::normalize(off), at = c + off / over, side{-dir.y, dir.x};
        symbol(at, px(19));
        glm::vec2 tip = at + dir * px(36), foot = at + dir * px(25);
        d->AddTriangleFilled(im(tip), im(foot + side * px(9)), im(foot - side * px(9)), neutral);
    }
}

void Ui::playerPanel(ImDrawList* d, const WorldView& v) {
    const ActorState* me = nullptr;
    for (const ActorState& a : v.actors)
        if (a.id == m_session.slot) me = &a;
    if (!me || !m_session.gd) return;
    if (spectator.on() && finale <= 0) { // nothing to do but watch
        const u8 id = spectator.watching();
        const RosterEntry* p = m_session.known(id);
        if (id != kNoActor) text(d, m_title, px(34), {m_size.x / 2, m_size.y - px(92)}, nameColor(id), "Watching " + (p ? p->name : std::string("somebody")), 0.5f);
        auto key = [&](Action a) { return bindingName(m_settings.keys[size_t(a)]); };
        if (v.phase == Phase::Playing && std::count_if(v.actors.begin(), v.actors.end(), [](const ActorState& a) { return a.status & StAlive; }) > 1)
            text(d, m_body, px(18), {m_size.x / 2, m_size.y - px(48)}, IM_COL32(220, 215, 240, 230), std::format("{}: next wizard   {}: previous wizard", key(Action::Cast), key(Action::Move)), 0.5f);
        return;
    }
    const GameData& gd = *m_session.gd;
    float cx = m_size.x / 2, bottom = m_size.y - px(22);

    // Health
    float w = px(420), h = px(32), k = glm::clamp(me->health / gd.wizard.health, 0.f, 1.f);
    glm::vec2 p{cx - w / 2, bottom - h};
    d->AddRectFilled({p.x - 4, p.y - 4}, {p.x + w + 4, p.y + h + 4}, IM_COL32(18, 12, 34, 235), px(12));
    ImU32 hc = k > 0.5f ? IM_COL32(80, 210, 95, 255) : k > 0.25f ? IM_COL32(245, 190, 60, 255) : IM_COL32(240, 70, 60, 255);
    if (m_healthTrail > k + 0.005f) d->AddRectFilled({p.x, p.y}, {p.x + w * m_healthTrail, p.y + h}, IM_COL32(255, 235, 215, 190), px(9)); // what the last hit took
    if (k > 0.01f) d->AddRectFilled({p.x, p.y}, {p.x + w * k, p.y + h}, hc, px(9));
    if (float low = m_scene.fx.tune("moments.lowHealth"); k < low && k > 0) d->AddRect({p.x - 4, p.y - 4}, {p.x + w + 4, p.y + h + 4}, IM_COL32(255, 70, 60, int(120 + 135 * std::max(0.f, 1 - m_beat * 2.5f))), px(12), px(3));
    if (me->ward > 0) d->AddRectFilled({p.x, p.y}, {p.x + w * glm::clamp(me->ward / gd.wizard.health, 0.f, 1.f), p.y + px(7)}, toU32(elementColor(Element::Shield)), px(4));
    text(d, m_title, px(24), {cx, p.y + px(3)}, IM_COL32_WHITE, std::format("{:.0f}{}", std::ceil(me->health), me->ward > 0 ? std::format("  +{:.0f}", me->ward) : ""), 0.5f);

    // Element queue
    float s = px(29), qy = p.y - s - px(18);
    const PlayerCore& core = m_session.self;
    bool waiting = core.castWant > 0; // the cast comes in a moment
    float shiver = std::sin(m_denyAge * 55) * px(7) * m_deny;
    for (int i = 0; i < kQueueSize; ++i) {
        float pop = waiting ? 0 : m_pop[i];
        glm::vec2 c{cx + float(i - 1) * s * 2.2f + shiver, qy - px(9) * pop};
        slot(d, i < core.queue.n ? core.queue.e[size_t(i)] : Element::None, c, s * (1 + 0.38f * pop));
        if (pop > 0.05f && i < core.queue.n) {
            float r = s * (1.15f + 0.7f * (1 - std::min(pop, 1.f)));
            d->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, toU32(elementColor(core.queue.e[size_t(i)]), 0.8f * std::min(pop, 1.f)), r * 0.35f, px(3));
        }
        if (m_deny > 0.05f) d->AddRect({c.x - s, c.y - s}, {c.x + s, c.y + s}, IM_COL32(255, 80, 70, int(230 * m_deny)), s * 0.35f, px(3));
        if (waiting && i < core.queue.n) d->AddRect({c.x - s, c.y - s}, {c.x + s, c.y + s}, IM_COL32(255, 255, 255, 200), s * 0.35f, px(3));
    }
    if (waiting) { // already typed for the spell after this one
        ElementSet later = openQueue(core);
        for (int i = 0; i < later.n; ++i) slot(d, later.e[size_t(i)], {cx + s * 4.1f + float(i) * s * 1.35f, qy}, s * 0.6f, 0.85f);
    }
    if (m_mix.age < 0.32f) { // two elements meet: they melt together, or blow each other away
        float t = m_mix.age / 0.32f, side = m_mix.merged ? s * 1.5f * (1 - t) : s * (0.4f + 2.0f * t), fade = m_mix.merged ? 1 - t * t : 1 - t;
        glm::vec2 c{cx + float(m_mix.slot - 1) * s * 2.2f, qy - s * (m_mix.merged ? 0.f : 1.2f * std::sin(t * kPi))};
        icon(d, m_mix.a, {c.x - side, c.y}, s * 0.62f * (1 - 0.4f * t), fade);
        icon(d, m_mix.b, {c.x + side, c.y}, s * 0.62f * (1 - 0.4f * t), fade);
        if (!m_mix.merged) d->AddCircle({c.x, qy}, s * (0.5f + 1.1f * t), IM_COL32(225, 220, 245, int(170 * (1 - t))), 24, px(3));
    }
    if (m_clearAge < 0.35f) // everything was cleared: the elements scatter
        for (int i = 0; i < m_cleared.n; ++i) {
            float t = m_clearAge / 0.35f, side = float(i - 1) + (i == 1 ? 0.15f : 0.f);
            icon(d, m_cleared.e[size_t(i)], {cx + float(i - 1) * s * 2.2f + side * s * 1.6f * t, qy - s * 1.5f * std::sin(t * kPi * 0.6f)}, s * 0.62f * (1 - 0.6f * t), 1 - t);
        }
    if (const Binding& b = m_settings.keys[size_t(Action::Clear)]; core.queue.n > 0 && !waiting && b.code) // how to start over
        text(d, m_body, px(15), {cx - s * 3.75f, qy - px(9)}, IM_COL32(200, 192, 225, 190), std::format("{}: clear", bindingName(b)), 1.f);
    // Pause until the next cast
    m_recoverFrom = core.cooldown > 0 ? std::max(m_recoverFrom, core.cooldown) : 0;
    if (core.cooldown > 0) {
        float half = s * 3.2f, y = qy + s + px(5), k = core.cooldown / m_recoverFrom;
        d->AddRectFilled({cx - half, y}, {cx + half, y + px(6)}, IM_COL32(18, 12, 34, 220), px(3));
        d->AddRectFilled({cx - half * k, y}, {cx + half * k, y + px(6)}, IM_COL32(235, 225, 255, 230), px(3));
    }
    Magick match = gd.findMagick(core.queue);
    if (!hasMagick(core.magicks, match)) match = Magick::None;
    if (m_denyAge < 0.9f) {
        text(d, m_title, px(22), {cx, qy - s - px(33)}, IM_COL32(255, 150, 135, int(255 * std::min(1.f, (0.9f - m_denyAge) * 4))), m_denyText, 0.5f);
    } else if (match != Magick::None) {
        bool ready = core.magickCd[size_t(match)] <= 0;
        text(d, m_title, px(24), {cx, qy - s - px(34)}, ready ? IM_COL32(255, 215, 100, 255) : IM_COL32(170, 160, 190, 255),
             std::format("{}: {}", bindingName(m_settings.keys[size_t(Action::Magick)]), magickName(match)), 0.5f);
    } else if (core.queue.n > 0) {
        static constexpr const char* forms[] = {"Shield", "Projectile", "Beam", "Lightning", "Spray", ""};
        const char* n = forms[size_t(forwardForm(core.queue))];
        if (core.queue.has(Element::Shield)) {
            static constexpr const char* st[] = {"Barrier", "Wall", "Storm wall"};
            static constexpr const char* mines[kElementCount] = {"Geyser mines", "Healing mines", "", "Freezing mines", "Lightning mines", "Arcane mines", "", "Fire mines", "Steam mines", ""};
            StructureKind kind = shieldStructure(core.queue);
            n = kind == StructureKind::Mine ? mines[size_t(mineElement(core.queue))] : st[size_t(kind)];
        }
        text(d, m_body, px(18), {cx, qy - s - px(28)}, IM_COL32(230, 225, 250, 235), n, 0.5f);
    }

    // Element keys, left
    float r = px(24), x0 = px(44), y0 = m_size.y - px(140);
    for (int i = 0; i < kBasicElementCount; ++i) {
        glm::vec2 c{x0 + float(i % 4) * r * 2.35f + (i >= 4 ? r * 0.6f : 0), y0 + float(i / 4) * r * 2.9f};
        slot(d, Element(i), c, r);
        text(d, m_title, px(17), {c.x, c.y + r - px(5)}, IM_COL32_WHITE, bindingName(m_settings.keys[size_t(i)]), 0.5f);
    }

    magickCards(d, gd, match);
}

// The magicks at the lower right: what to queue, and how long until the next one
void Ui::magickCards(ImDrawList* d, const GameData& gd, Magick match) {
    const PlayerCore& core = m_session.self;
    const float cw = px(112), ch = px(84), y = m_size.y - px(22) - ch;
    int place = std::popcount(core.magicks);
    if (place) text(d, m_body, px(15), {m_size.x - px(30), y - px(29)}, IM_COL32(200, 192, 225, 220), std::format("Magicks: queue, then {}", bindingName(m_settings.keys[size_t(Action::Magick)])), 1);
    for (int i = 0; i < kMagickCount; ++i) {
        if (!hasMagick(core.magicks, Magick(i))) continue;
        const float x = m_size.x - px(22) - float(place--) * (cw + px(8)) + px(8), cd = core.magickCd[size_t(i)];
        float& ready = m_magickReady[i];
        ready = cd > 0 ? -1 : ready < 0 ? 0 : ready + ImGui::GetIO().DeltaTime;
        d->AddRectFilled({x, y}, {x + cw, y + ch}, IM_COL32(24, 18, 44, 230), px(10));
        const ElementSet& e = gd.magickElements[size_t(i)];
        for (int j = 0; j < e.n; ++j) icon(d, e.e[size_t(j)], {x + cw / 2 + (float(j) - float(e.n - 1) / 2) * px(29), y + px(30)}, px(14), cd > 0 ? 0.35f : 1.f);
        const std::string name = magickName(Magick(i));
        const float room = cw - px(12), wide = m_body->CalcTextSizeA(px(16), FLT_MAX, 0, name.c_str()).x;
        text(d, m_body, px(16) * std::min(1.f, room / wide), {x + cw / 2, y + px(55)}, cd > 0 ? IM_COL32(185, 176, 208, 255) : IM_COL32_WHITE, name, 0.5f, false);
        if (cd > 0) {
            const float f = glm::clamp(cd / std::max(gd.magickCooldown[size_t(i)], 0.1f), 0.f, 1.f);
            d->AddRectFilled({x, y + ch * (1 - f)}, {x + cw, y + ch}, IM_COL32(10, 6, 20, 120), px(10));
            text(d, m_title, px(30), {x + cw / 2, y + px(13)}, IM_COL32_WHITE, std::format("{:.0f}", std::ceil(cd)), 0.5f);
        } else if (ready < 0.6f) { // here again
            const float k = 1 - ready / 0.6f, grow = px(10) * (1 - k);
            d->AddRectFilled({x, y}, {x + cw, y + ch}, IM_COL32(255, 225, 130, int(120 * k * k)), px(10));
            d->AddRect({x - grow, y - grow}, {x + cw + grow, y + ch + grow}, IM_COL32(255, 215, 100, int(230 * k)), px(10) + grow, px(3));
        }
        if (m_denyMagick == Magick(i) && m_deny > 0.05f) d->AddRect({x, y}, {x + cw, y + ch}, IM_COL32(255, 80, 70, int(255 * m_deny)), px(10), px(4));
        if (match == Magick(i) && cd <= 0) d->AddRect({x, y}, {x + cw, y + ch}, IM_COL32(255, 205, 80, 255), px(10), px(3));
    }
}

void Ui::messages(ImDrawList* d, const WorldView& v) {
    const ActorState* me = nullptr;
    for (const ActorState& a : v.actors)
        if (a.id == m_session.slot) me = &a;
    Mode mode = m_session.matchInfo.mode;
    std::string big, small;
    ImU32 col = IM_COL32_WHITE;
    auto playerName = [&](u8 id) { const RosterEntry* p = m_session.known(id); return p ? p->name : std::string("Nobody"); };

    switch (v.phase) {
    case Phase::Countdown:
        big = std::to_string(std::max(1, int(std::ceil(v.timer))));
        small = mode == Mode::LastWizardStanding && m_session.connected() < 2 ? "Waiting for the others to come back" : mode == Mode::LastWizardStanding ? "Be the last wizard alive" : mode == Mode::Capture ? "Stand in the circles to hold them. Friendly fire is on" : "Friendly fire is on";
        break;
    case Phase::Playing:
        if (m_goTime < 1 && !tutorial.on()) {
            big = "Fight!";
            col = IM_COL32(255, 215, 100, int(255 * std::min(1.f, (1 - m_goTime) * 3)));
        }
        if (me && (me->status & StAlive)) m_lived = true;
        else if (me && !m_lived) { // joined or came back while the match is running
            big = "Get ready";
            col = IM_COL32(255, 215, 100, 255);
            small = mode == Mode::LastWizardStanding ? "You join in the next round" : std::format("You join in {:.0f}", std::ceil(v.respawnIn));
        } else if (me) {
            big = "You are down";
            col = IM_COL32(255, 120, 110, 255);
            small = (m_killer.empty() ? "" : m_killer + ".  ") + (mode == Mode::LastWizardStanding ? "Watching until the next round" : std::format("Back in {:.0f}", std::ceil(v.respawnIn)));
        }
        break;
    case Phase::RoundEnd:
        big = v.winner == kNoActor ? "Nobody survived" : v.winner == m_session.slot ? "You win the round!" : playerName(v.winner) + " wins the round";
        if (v.winner != kNoActor) col = nameColor(v.winner);
        if (mode == Mode::LastWizardStanding && v.timer <= 0 && m_session.connected() < 2) small = "Waiting for the others to come back";
        break;
    case Phase::MatchEnd:
        if (v.winner == kNoActor) big = "Draw";
        else if (isTeamMode(mode)) {
            big = v.winner == 0 ? "Blue team wins!" : "Red team wins!";
            col = v.winner == 0 ? IM_COL32(120, 165, 255, 255) : IM_COL32(255, 120, 105, 255);
        } else {
            big = playerName(v.winner) + " wins the match!";
            col = nameColor(v.winner);
        }
        break;
    default: break;
    }
    if (finale > 0) return; // first the last blow, then the result
    if (big != m_lastBig) m_lastBig = big, m_bigAge = 0;
    float punch = 1 + 0.45f * std::exp(-m_bigAge * 13);
    if (!big.empty()) text(d, m_title, px(84) * punch, {m_size.x / 2, m_size.y * 0.2f - px(42) * (punch - 1)}, col, big, 0.5f);
    if (!small.empty()) text(d, m_body, px(26), {m_size.x / 2, m_size.y * 0.2f + px(92)}, IM_COL32(235, 230, 250, 255), small, 0.5f);
    if (v.safeRadius > 0 && v.phase == Phase::Playing && me && (me->status & StAlive) && m_scene.arena() && glm::length(me->pos - m_scene.arena()->safeCenter(v.safeRadius, v.round)) > v.safeRadius)
        text(d, m_title, px(36), {m_size.x / 2, m_size.y * 0.33f}, IM_COL32(255, 130, 240, 255), "Get back into the circle!", 0.5f);
}

void Ui::scoreboard(const WorldView& v) {
    // At the end it stands below the line that says who won, if there is room
    const float middle = v.phase != Phase::MatchEnd ? 0.45f : std::max(0.45f, (std::min(m_size.y * 0.2f + px(104), m_size.y - m_scoreHeight - px(12)) + m_scoreHeight / 2) / m_size.y);
    if (!beginPanel("##score", 760, 0, middle)) return endPanel();
    m_scoreHeight = ImGui::GetWindowHeight();
    Mode mode = m_session.matchInfo.mode;
    title(m_session.roster.mapTitle.c_str(), 38);
    std::vector<RosterEntry> list = m_session.roster.players;
    std::erase_if(list, [](const RosterEntry& p) { return !p.playing; }); // in the lobby
    std::sort(list.begin(), list.end(), [&](const RosterEntry& a, const RosterEntry& b) {
        if (isTeamMode(mode) && a.team != b.team) return a.team < b.team;
        if (a.score != b.score) return a.score > b.score;
        return a.kills != b.kills ? a.kills > b.kills : a.deaths < b.deaths;
    });
    const bool rounds = mode == Mode::LastWizardStanding, teams = isTeamMode(mode);
    auto number = [&](const std::string& t, ImVec4 color) { // in the next column, at its right side
        ImGui::TableNextColumn();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(t.c_str()).x - px(10)));
        ImGui::TextColored(color, "%s", t.c_str());
    };
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {px(10), px(4)});
    if (ImGui::BeginTable("t", rounds ? 5 : 4, ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn("Wizard", ImGuiTableColumnFlags_WidthStretch);
        for (const char* c : {"Rounds", "Kills", "Deaths", "Ping"})
            if (rounds || c[0] != 'R') ImGui::TableSetupColumn(c, ImGuiTableColumnFlags_WidthFixed, px(c[0] == 'P' ? 112.f : 88.f));
        ImGui::PushFont(m_body, px(17));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextColored(look::quiet, teams ? " " : "Wizard");
        if (rounds) number("Rounds", look::quiet);
        for (const char* c : {"Kills", "Deaths", "Ping"}) number(c, look::quiet);
        ImGui::PopFont();
        int team = -1;
        for (const RosterEntry& p : list) {
            if (teams && p.team != team) {
                team = p.team;
                ImGui::TableNextRow();
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, team ? IM_COL32(225, 50, 45, 70) : IM_COL32(40, 90, 235, 80));
                ImGui::TableNextColumn();
                ImGui::PushFont(m_title, px(23));
                ImGui::TextColored(team ? look::red : look::blue, "%s team: %d", team ? "Red" : "Blue", v.teamScore[team]);
                ImGui::PopFont();
            }
            ImGui::TableNextRow();
            if (p.slot == m_session.slot) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(255, 205, 80, 38));
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, nameColor(p.slot));
            ImGui::TextUnformatted(fit(m_body, px(20), p.name + (p.slot == m_session.slot ? "  (you)" : ""), ImGui::GetContentRegionAvail().x).c_str());
            ImGui::PopStyleColor();
            if (rounds) number(std::to_string(p.score), look::bright);
            number(std::to_string(p.kills), look::bright);
            number(std::to_string(p.deaths), look::bright);
            if (p.lostFor) number(std::format("lost, {} s", p.lostFor), look::warn);
            else number(std::format("{} ms", p.ping), p.ping < 70 ? look::good : p.ping < 140 ? look::warn : look::bad);
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    if (v.phase == Phase::MatchEnd && !m_session.awards.empty()) {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        for (const Award& a : m_session.awards) {
            const RosterEntry* p = m_session.known(a.slot);
            if (!p) continue;
            ImGui::PushFont(m_title, px(21));
            ImGui::TextColored({1, 0.84f, 0.42f, 1}, "%s", awardTitle(a.kind));
            ImGui::PopFont();
            ImGui::SameLine(px(270));
            ImGui::PushStyleColor(ImGuiCol_Text, nameColor(a.slot));
            ImGui::TextUnformatted(fit(m_body, px(20), p->name, px(185)).c_str());
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::TextUnformatted(awardText(a).c_str());
        }
    }
    if (v.phase == Phase::MatchEnd && v.timer > 0) {
        ImGui::Spacing();
        const std::string t = std::format("Back to the lobby in {:.0f}", std::ceil(v.timer));
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(t.c_str()).x) / 2);
        note(t);
    }
    endPanel();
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
        legend += "   arrows: spawns (blue, red: teams, white: everyone)   green: camera   violet: end of the circle";
        auto spawns = [&](const std::vector<Spawn>& v, ImU32 c) {
            for (const Spawn& s : v) {
                outline(true, {s.pos, 0, vec2(0.6f)}, c, 0.06f);
                line(s.pos, s.pos + dirFromAngle(s.facing) * 1.6f, c, 3);
            }
        };
        spawns(a->ffaSpawns, IM_COL32(255, 255, 255, 220));
        spawns(a->teamSpawns[0], IM_COL32(110, 155, 255, 255));
        spawns(a->teamSpawns[1], IM_COL32(255, 110, 100, 255));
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
    text(d, m_body, px(17), {m_size.x / 2, m_size.y - px(26)}, IM_COL32(230, 230, 245, 255), legend, 0.5f);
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
        text(d, m_body, px(17), {px(16), y}, IM_COL32(200, 255, 200, 255), l);
        y += px(22);
    }
}

// Wider or taller screens show no more of the battle than others.
void Ui::sideMasks(ImDrawList* d) {
    glm::vec4 f = commonFrame(m_size);
    ImU32 dark = IM_COL32(7, 5, 15, 255), clear = IM_COL32(7, 5, 15, 0);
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

// Everything that fades: pops, refused casts, kills, low health.
void Ui::feedback(ImDrawList* d, const WorldView& v, float dt) {
    const Tuning& tune = m_scene.fx.tune;
    for (float& p : m_pop) p *= std::exp(-dt * 13);
    m_mix.age += dt;
    m_clearAge += dt;
    m_deny *= std::exp(-dt * 7);
    m_denyAge += dt;
    m_momentAge += dt;
    m_sinceKill += dt;
    m_bigAge += dt;
    m_beat += dt;
    m_spawnGlow = std::max(0.f, m_spawnGlow - dt * 1.4f);
    if (m_spawnGlow > 0) edges(d, {0.30f, 0.50f, 1.0f}, 0.45f * m_spawnGlow * m_spawnGlow, 260);

    const ActorState* me = nullptr;
    for (const ActorState& a : v.actors)
        if (a.id == m_session.slot) me = &a;
    if (me && m_session.gd) {
        float k = me->health / m_session.gd->wizard.health, low = tune("moments.lowHealth");
        m_healthTrail = k >= m_healthTrail ? k : std::max(k, m_healthTrail - dt * (m_hurt > 0.15f ? 0.1f : 0.8f));
        if ((me->status & StAlive) && k < low && v.phase == Phase::Playing && m_session.state == Session::State::Match) {
            if (m_beat > 0.62f + 0.45f * k / low) {
                m_beat = 0;
                m_audio.play(Sound::Heartbeat, tune("sound.heartbeat.volume"));
            }
            edges(d, {0.75f, 0.01f, 0.01f}, 0.16f + 0.26f * std::exp(-m_beat * 5), 210);
        }
    }
    if (m_momentAge < 1.6f && v.phase != Phase::MatchEnd) {
        float a = std::min(1.f, (1.6f - m_momentAge) * 3), punch = 1 + 0.5f * std::exp(-m_momentAge * 14), y = m_size.y * 0.2f;
        ImU32 col = (m_momentColor & ~IM_COL32_A_MASK) | (ImU32(255 * a) << IM_COL32_A_SHIFT);
        if (!m_moment.empty()) text(d, m_title, px(46) * punch, {m_size.x / 2, y - px(23) * (punch - 1)}, col, m_moment, 0.5f);
        text(d, m_body, px(23), {m_size.x / 2, y + px(54)}, IM_COL32(240, 235, 250, int(255 * a)), m_momentSmall, 0.5f);
    }
}

float Ui::keyText(ImDrawList* d, glm::vec2 pos, float size, float width, ImU32 col, const std::string& s) {
    static constexpr std::pair<const char*, Action> names[] = {{"move", Action::Move}, {"cast", Action::Cast}, {"area", Action::AreaModifier}, {"self", Action::SelfCast}, {"magick", Action::Magick}, {"clear", Action::Clear}};
    struct Part { std::string text; bool key = false; Element element = Element::None; float width = 0; };
    const float space = size * 0.28f, line = size * 1.62f, pad = size * 0.36f, sign = size * 0.62f;
    auto wide = [&](const std::string& t) { return m_body->CalcTextSizeA(size, FLT_MAX, 0, t.c_str()).x; };
    glm::vec2 at{0, 0};
    for (size_t i = 0; i < s.size();) { // one word after the other. A key and the comma behind it are one word
        std::vector<Part> word;
        float w = 0;
        for (; i < s.size() && s[i] != ' ';) {
            Part p;
            const size_t end = s[i] == '{' ? s.find('}', i) : std::min(s.find_first_of(" {", i), s.size());
            if (s[i] == '{' && end != std::string::npos) {
                const std::string name = s.substr(i + 1, end - i - 1);
                Action a = Action::Water;
                p.element = elementFromName(name);
                if (p.element != Element::None) a = Action(int(p.element));
                else
                    for (auto [n, x] : names)
                        if (name == n) a = x;
                p.key = true;
                p.text = bindingName(m_settings.keys[size_t(a)]);
                p.width = wide(p.text) + 2 * pad + (p.element != Element::None ? 2 * sign + pad * 0.7f : 0);
                i = end + 1;
            } else {
                const size_t stop = end == std::string::npos ? s.size() : end;
                p.text = s.substr(i, stop - i);
                p.width = wide(p.text);
                i = stop;
            }
            w += p.width;
            word.push_back(p);
        }
        while (i < s.size() && s[i] == ' ') ++i;
        if (at.x > 0 && at.x + w > width) at = {0, at.y + line};
        for (const Part& p : word) {
            const glm::vec2 q = pos + at;
            if (d && p.key) {
                const ImU32 edge = p.element != Element::None ? toU32(elementColor(p.element)) : IM_COL32(150, 140, 190, 255);
                d->AddRectFilled({q.x, q.y - size * 0.10f}, {q.x + p.width, q.y + size * 1.28f}, IM_COL32(52, 42, 88, 255), size * 0.3f);
                d->AddRect({q.x, q.y - size * 0.10f}, {q.x + p.width, q.y + size * 1.28f}, edge, size * 0.3f, std::max(1.f, px(1.5f)));
                float x = q.x + pad;
                if (p.element != Element::None) {
                    icon(d, p.element, {x + sign, q.y + size * 0.59f}, sign);
                    x += 2 * sign + pad * 0.7f;
                }
                d->AddText(m_body, size, {x, q.y}, IM_COL32_WHITE, p.text.c_str());
            } else if (d) d->AddText(m_body, size, {q.x, q.y}, col, p.text.c_str());
            at.x += p.width;
        }
        at.x += space;
    }
    return at.y + line;
}

void Ui::lesson(ImDrawList* d) {
    // What has changed since the last frame
    if (tutorial.step() != m_lessonStep || tutorial.task() != m_lessonTask) {
        const bool further = tutorial.step() == m_lessonStep && tutorial.task() > m_lessonTask;
        if (further && tutorial.praise()) {
            static constexpr const char* praise[] = {"Well done!", "Great!", "That is it!", "Perfect!"};
            m_moment = praise[m_lessonStep % 4];
            m_momentSmall = "";
            m_momentColor = IM_COL32(120, 255, 150, 255);
            m_momentAge = 0;
        }
        if (further) m_audio.play(Sound::PointTaken, tutorial.praise() ? 0.8f : 0.5f, tutorial.praise() ? 1.f : 1.2f);
        if (tutorial.finished() && m_lessonStep != tutorial.step()) paused = true; // shows the end
        m_lessonStep = tutorial.step();
        m_lessonTask = tutorial.task();
    }
    if (tutorial.finished()) return;

    if (const auto m = tutorial.marker(); m && m_scene.ready()) { // where to go
        for (float grow : {0.f, std::fmod(m_time * 0.8f, 1.f)}) {
            constexpr int n = 40;
            ImVec2 p[n];
            bool all = true;
            for (int i = 0; i < n; ++i) {
                bool visible;
                p[i] = im(m_scene.project(at(*m + dirFromAngle(2 * kPi * float(i) / n) * (1.1f + 0.6f * grow), 0.05f), m_size, &visible));
                all &= visible;
            }
            if (!all) continue;
            if (grow == 0) d->AddConvexPolyFilled(p, n, IM_COL32(255, 212, 92, 60));
            d->AddPolyline(p, n, IM_COL32(255, 222, 120, int(255 * (1 - grow))), ImDrawFlags_Closed, px(4));
        }
        bool visible;
        const glm::vec2 tip = m_scene.project(at(*m, 1.0f + 0.25f * std::sin(m_time * 5)), m_size, &visible);
        if (visible) d->AddTriangleFilled({tip.x - px(17), tip.y - px(26)}, {tip.x + px(17), tip.y - px(26)}, im(tip), IM_COL32(255, 212, 92, 255));
    }

    // The panel at the upper left
    const std::vector<Tutorial::Task> tasks = tutorial.tasks();
    const float x = px(22), y = px(22), w = std::min(px(470), m_size.x / 2 - px(164)), pad = px(20), size = px(19), indent = px(34), inner = w - 2 * pad;
    const char* hint = tutorial.hint();
    auto content = [&](ImDrawList* o) { // null: only measures
        float at = y + pad * 0.7f;
        if (o) {
            text(o, m_body, px(16), {x + pad, at}, IM_COL32(190, 184, 215, 255), std::format("Step {} of {}", tutorial.step() + 1, Tutorial::kSteps), 0, false);
            for (int i = 0; i < Tutorial::kSteps; ++i) o->AddCircleFilled({x + w - pad - px(16) * float(Tutorial::kSteps - 1 - i), at + px(11)}, px(5), i < tutorial.step() ? IM_COL32(110, 230, 130, 255) : i == tutorial.step() ? IM_COL32(255, 212, 92, 255) : IM_COL32(80, 70, 115, 255), 16);
        }
        at += px(24);
        if (o) text(o, m_title, px(30), {x + pad, at}, IM_COL32(255, 212, 92, 255), tutorial.title(), 0, false);
        at += px(46);
        for (int i = 0; i < int(tasks.size()); ++i) {
            if (i > tutorial.task()) break; // one thing at a time
            const bool done = i < tutorial.task();
            const glm::vec2 c{x + pad + px(11), at + size * 0.62f};
            if (o) {
                o->AddCircle(im(c), px(10), done ? IM_COL32(110, 230, 130, 255) : IM_COL32(150, 140, 190, 255), 24, px(2.5f));
                if (done) {
                    const ImVec2 tick[] = {{c.x - px(5), c.y}, {c.x - px(1), c.y + px(4)}, {c.x + px(6), c.y - px(5)}};
                    o->AddPolyline(tick, 3, IM_COL32(110, 230, 130, 255), 0, px(3));
                }
            }
            at += keyText(o, {x + pad + indent, at}, size, inner - indent, done ? IM_COL32(150, 145, 175, 255) : IM_COL32(240, 235, 250, 255), tasks[size_t(i)].text);
            if (tasks[size_t(i)].count > 1 && !done) {
                if (o) text(o, m_title, px(22), {x + pad + indent, at}, IM_COL32(255, 212, 92, 255), std::format("{} of {}", tutorial.count(), tasks[size_t(i)].count), 0, false);
                at += px(32);
            }
            at += px(8);
        }
        if (hint) at += keyText(o, {x + pad + indent, at}, px(17), inner - indent, IM_COL32(255, 205, 110, 255), hint) + px(6);
        return at + pad * 0.4f;
    };
    const float bottom = content(nullptr);
    d->AddRectFilled({x, y}, {x + w, bottom}, IM_COL32(24, 18, 44, 238), px(14));
    d->AddRect({x, y}, {x + w, bottom}, IM_COL32(107, 87, 184, 230), px(14), px(2));
    content(d);
}

// Who has defeated whom, at the upper right. One line each: name, symbol, name
void Ui::killFeed(ImDrawList* d, float dt) {
    constexpr float kStays = 6, kFades = 0.5f;
    const float size = px(19), h = px(32), pad = px(12), sign = px(15), most = px(210);
    float y = px(18);
    auto wide = [&](const std::string& t) { return m_body->CalcTextSizeA(size, FLT_MAX, 0, t.c_str()).x; };
    for (KillEntry& k : m_kills) {
        k.age += dt;
        const float a = glm::clamp((kStays - k.age) / kFades, 0.f, 1.f) * std::min(1.f, k.age / 0.1f);
        auto col = [&](ImU32 c) { return (c & ~IM_COL32_A_MASK) | (ImU32(float(c >> IM_COL32_A_SHIFT) * a) << IM_COL32_A_SHIFT); };
        const std::string left = fit(m_body, size, k.killer, most), right = k.news.empty() ? fit(m_body, size, k.victim, most) : k.news;
        const float symbol = k.news.empty() ? 2 * sign + px(8) : 0, w = wide(left) + (left.empty() ? 0 : px(8)) + symbol + wide(right) + 2 * pad, x1 = m_size.x - px(22);
        float x = x1 - w;
        d->AddRectFilled({x, y}, {x1, y + h}, col(IM_COL32(18, 12, 34, 215)), px(9));
        if (k.mine) d->AddRect({x, y}, {x1, y + h}, col(k.mine > 0 ? IM_COL32(255, 205, 80, 255) : IM_COL32(255, 95, 85, 255)), px(9), px(2));
        x += pad;
        const float line = y + (h - size) / 2 - px(1);
        if (!left.empty()) {
            d->AddText(m_body, size, {x, line}, col(k.killerColor), left.c_str());
            x += wide(left) + px(8);
        }
        if (k.news.empty()) {
            const glm::vec2 c{x + sign, y + h / 2};
            const ImU32 light = col(k.team ? IM_COL32(255, 90, 80, 255) : IM_COL32(225, 220, 240, 255)), dark = col(IM_COL32(18, 12, 34, 255));
            if (k.fell) { // a ledge and the way down
                d->AddLine({c.x - px(12), c.y - px(5)}, {c.x - px(2), c.y - px(5)}, light, px(3));
                d->AddLine({c.x + px(5), c.y - px(9)}, {c.x + px(5), c.y + px(3)}, light, px(3));
                d->AddTriangleFilled({c.x - px(1), c.y + px(2)}, {c.x + px(5), c.y + px(10)}, {c.x + px(11), c.y + px(2)}, light);
            } else { // a skull
                d->AddCircleFilled({c.x, c.y - px(2)}, px(9), light, 24);
                d->AddRectFilled({c.x - px(5), c.y + px(3)}, {c.x + px(5), c.y + px(10)}, light, px(2));
                for (float s : {-1.f, 1.f}) d->AddCircleFilled({c.x + s * px(3.6f), c.y - px(1.5f)}, px(2.5f), dark, 12);
                for (float s : {-1.f, 1.f}) d->AddLine({c.x + s * px(1.7f), c.y + px(6)}, {c.x + s * px(1.7f), c.y + px(10)}, dark, px(1.2f));
            }
            x += symbol;
        }
        d->AddText(m_body, size, {x, line}, col(k.news.empty() ? k.victimColor : IM_COL32(255, 215, 130, 255)), right.c_str());
        if (k.team) text(d, m_body, px(15), {x1 - w - px(14), y + px(5)}, col(IM_COL32(255, 130, 120, 255)), "Team kill", 1);
        y += h + px(5);
    }
    std::erase_if(m_kills, [](const KillEntry& k) { return k.age > kStays; });
}

void Ui::hud(const WorldView& v, const Input& in, float dt) {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    sideMasks(d);
    // Sounds that follow the clock
    if (v.phase == Phase::Countdown) {
        int n = int(std::ceil(v.timer));
        if (n != m_lastBeep && n > 0) m_audio.play(Sound::Beep);
        m_lastBeep = n;
    }
    if (v.phase != m_lastPhase) {
        if (v.phase == Phase::Playing) {
            m_goTime = 0;
            m_audio.play(Sound::Go);
        }
        if ((v.phase == Phase::RoundEnd || v.phase == Phase::MatchEnd) && !(v.phase == Phase::MatchEnd && m_lastPhase == Phase::RoundEnd)) {
            const RosterEntry* me = m_session.player(m_session.slot);
            bool won = v.winner != kNoActor && v.winner == (isTeamMode(m_session.matchInfo.mode) ? (me ? me->team : kNoActor) : m_session.slot);
            if (!m_audio.hasMusic() || !Conductor::decided(v, Conductor::stage(m_session))) m_audio.play(won || v.winner == kNoActor ? Sound::Win : Sound::Lose); // the music has an ending of its own
        }
        m_lastPhase = v.phase;
        m_lastBeep = 0;
    }
    m_goTime += dt;

    for (const ActorState& a : v.actors)
        if (a.id == m_session.slot) {
            if (a.health < m_lastHealth) m_hurt = std::min(1.f, m_hurt + (m_lastHealth - a.health) * 0.03f);
            m_lastHealth = a.health;
        }
    m_hurt = std::max(0.f, m_hurt - dt * 1.5f);
    if (m_hurt > 0) { // red edges
        edges(d, {0.72f, 0.01f, 0.01f}, 0.47f * m_hurt, 170);
    }
    feedback(d, v, dt);
    glm::vec4 f = commonFrame(m_size);
    d->PushClipRect({f.x, f.y}, {f.x + f.z, f.y + f.w}, true);
    overhead(d, v);
    d->PopClipRect();
    playerPanel(d, v);
    scoreHeader(d, v);
    if (tutorial.on()) lesson(d);
    messages(d, v);

    connectionNews();
    killFeed(d, dt);

    if (in.down(Action::Scoreboard) || (v.phase == Phase::MatchEnd && finale <= 0)) scoreboard(v);
    if (showDebug) debugOverlay(d);
}

} // namespace wz
