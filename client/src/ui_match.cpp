#include "ui.hpp"
#include <format>

// News, results and signals: everything about the match and the other wizards
namespace wz {

using namespace look;

std::string clock(float s) {
    const int t = int(std::ceil(std::max(0.f, s)));
    return std::format("{}:{:02}", t / 60, t % 60);
}
const char* signalText(Signal s) {
    static constexpr const char* n[] = {"Look here", "Danger", "Help me", "Attack", "Defend", "Hello!", "Thanks!", "Sorry!", "Well played!", "Haha!", "Help!"};
    static_assert(std::size(n) == size_t(Signal::Count));
    return s < Signal::Count ? n[size_t(s)] : "";
}

static bool sameTeam(const Session& s, u8 a, u8 b) {
    const RosterEntry *p = s.known(a), *q = s.known(b);
    return p && q && hasFriends(s.matchInfo.mode) && (isNight(s.matchInfo.mode) || p->team == q->team);
}

std::string Ui::nameOf(u8 id) const {
    if (const RosterEntry* p = m_session.known(id)) return p->name;
    if (id < m_rivals.size() && m_rivals[id]) return kBotNames[size_t(id - kMaxPlayers) % std::size(kBotNames)];
    const Foe f = id < m_foes.size() ? m_foes[id] : Foe::None;
    return f == Foe::None ? "Training dummy" : f == Foe::Lich ? "The Lich" : foeName(f);
}

// ---------------------------------------------------------------- what happens

void Ui::onEvent(const GameEvent& e, const Session& s) {
    const u8 me = s.slot;
    tutorial.onEvent(e, s);
    m_damage.onEvent(e, me, m_burning, m_outside);
    if (e.type == EventType::Respawn && e.actor == me) m_spawnGlow = 1;
    if (e.type == EventType::PointTaken || e.type == EventType::PointLost) {
        const RosterEntry* p = s.known(me);
        if (!p || !s.arena) return;
        const bool taken = e.type == EventType::PointTaken, ours = e.flags == p->team, fine = taken == ours;
        const std::string which = s.arena->points.size() < 2 ? "The point" : std::format("Point {}", char('A' + e.value % 26));
        m_banner.tell({.text = which + (taken ? ours ? " is ours" : " was taken by the enemy" : ours ? " is slipping away" : " is neutral again"), .colour = fine ? good : bad, .stays = 2, .weight = taken ? 1 : 0, .key = "point" + std::to_string(e.value)});
        if (taken || ours) play(fine ? "pointTaken" : "pointLost", fine ? Sound::PointTaken : Sound::PointLost);
        return;
    }
    if (e.type != EventType::Death) return;
    auto name = [&](u8 id) { return nameOf(id); };
    const bool foe = isNight(s.matchInfo.mode) && e.actor >= kMaxPlayers, lich = foe && e.actor < m_foes.size() && m_foes[e.actor] == Foe::Lich;
    if (e.actor == me) {
        m_death = deathStory(e, me, name, m_frozen, m_wet);
        m_deathSpell = unpackCause(e.value, e.elems);
        m_deathBy = e.other;
        m_blows.clear();
        for (const Blow& b : m_damage.story(10)) { // several dummies are one: nobody can tell them apart
            auto same = std::find_if(m_blows.begin(), m_blows.end(), [&](const Blow& o) { return o.way == b.way && sameElements(o.elems, b.elems) && (o.by == b.by || (!s.known(o.by) && !s.known(b.by) && nameOf(o.by) == nameOf(b.by))); });
            if (same != m_blows.end()) same->amount += b.amount;
            else if (m_blows.size() < 4) m_blows.push_back(b);
        }
        m_series = 0;
        m_personal.forget("outside");
    } else if (e.other == me) {
        const bool friendly = sameTeam(s, me, e.actor);
        if (!friendly || !(e.flags & DeathReflected)) { // a reflected beam is an accident without a penalty
            m_series = friendly ? 0 : m_sinceKill < m_scene.fx.tune("moments.multiKill") ? m_series + 1 : 1;
            if (!friendly) m_sinceKill = 0;
            static constexpr const char* series[] = {"", "", "Double kill!", "Triple kill!", "Quadruple kill!", "Unstoppable!"};
            News n;
            n.weight = 2;
            if (friendly) {
                const int penalty = s.matchInfo.mode == Mode::TeamDeathmatch && s.gd ? s.gd->tdm.teamKillPenalty : 0;
                n.text = penalty ? std::format("Team kill: -{}", penalty) : "Team kill!";
                n.more = name(e.actor) + " was on your side";
                n.colour = bad;
            } else {
                n.text = m_series > 1 ? series[std::min(m_series, 5)] : "You defeated " + name(e.actor);
                if (m_series > 1) n.more = name(e.actor);
                n.colour = gold;
            }
            if (!foe || lich || m_series > 1) m_personal.tell(n); // there are many of them
            if (friendly) play("deny", Sound::Deny, 1.5f, 0.8f);
            else {
                play("kill", Sound::Kill, 1, 1 + 0.09f * float(std::min(m_series, 6) - 1));
                if (m_series > 1) play("multiKill", Sound::MultiKill, 1, 1 + 0.06f * float(std::min(m_series, 6) - 2));
            }
        }
    }
    if (foe && !lich) return; // and here only what happens to wizards
    KillEntry k;
    k.victim = name(e.actor);
    k.victimColor = nameColor(e.actor);
    k.fell = e.flags & DeathFell;
    k.spell = unpackCause(e.value, e.elems);
    if (e.other != kNoActor && e.other != e.actor) {
        k.killer = name(e.other);
        k.killerColor = nameColor(e.other);
        k.team = sameTeam(s, e.other, e.actor);
    }
    k.mine = e.actor == me ? -1 : e.other == me ? 1 : 0;
    tellKill(k);
}

void Ui::tellKill(const KillEntry& k) {
    m_kills.push_back(k);
    if (m_kills.size() > 5) m_kills.erase(m_kills.begin()); // as many as there is room for
}

// Who lost the connection, who is back and who has given up: found by comparing the list of players
void Ui::connectionNews() {
    auto tell = [&](const std::string& news) { tellKill({.news = news}); };
    for (const RosterEntry& p : m_session.roster.players)
        if (p.lostFor && p.playing && m_lost.emplace(p.slot, p.name).second) tell(p.name + " lost the connection");
    // Who plays on for whom
    for (const RosterEntry& p : m_session.roster.players) {
        if (!p.playing) continue;
        const auto [it, fresh] = m_seats.try_emplace(p.slot, p.name, p.bot);
        const auto before = std::exchange(it->second, {p.name, p.bot});
        if (!fresh && before.first != p.name && before.second != p.bot && !m_lost.contains(p.slot)) tell(p.name + (p.bot == BotLevel::None ? " takes over from " : " plays on for ") + before.first);
    }
    std::erase_if(m_lost, [&](const auto& l) {
        const RosterEntry* p = m_session.player(l.first);
        const bool same = p && p->name == l.second;
        if (same && p->lostFor) return false;
        tell(l.second + (same ? " is back" : " did not come back"));
        return true;
    });
}

std::string Ui::sideName(int t) const {
    const RosterEntry* me = m_session.player(m_session.slot);
    if (!m_session.watching()) return duel() ? t == (me ? me->team : 0) ? "You" : "Your rival" : t == (me ? me->team : 0) ? "Your team" : "The enemy team";
    for (const RosterEntry& p : m_session.roster.players)
        if (duel() && p.team == t) return p.name;
    return std::format("The {}{} team", char(std::tolower(look::team(t).name[0])), look::team(t).name + 1);
}

// How the match goes, compared with the frame before
void Ui::matchNews(const WorldView& v) {
    const Mode mode = m_session.matchInfo.mode;
    if (v.phase != Phase::Playing || mode == Mode::Sandbox) return void(m_lastTimer = 0);
    if (isNight(mode)) return nightNews(v);
    const auto passed = [&](float at) { return m_lastTimer > at && v.timer <= at; };
    if (isTeamMode(mode)) {
        const RosterEntry* p = m_session.player(m_session.slot);
        const int mine = p ? p->team : -1;
        for (auto [at, text] : {std::pair{60.f, "One minute left"}, {30.f, "30 seconds left"}, {10.f, "10 seconds left"}})
            if (passed(at)) m_banner.tell({.text = text, .colour = warn, .stays = 2, .weight = 2, .key = "time"});
        const int goal = mode == Mode::Capture ? m_session.matchInfo.scoreToWin : m_session.matchInfo.killsToWin;
        const int now = v.teamScore[0] == v.teamScore[1] ? -1 : v.teamScore[1] > v.teamScore[0];
        if (now >= 0 && now != m_leader) { // only when it turns, and not all the time in a close match
            if (m_leader >= 0 && m_sinceLead > 8) m_banner.tell({.text = sideName(now) + (duel() && now == mine ? " take the lead" : " takes the lead"), .colour = look::team(now).text, .stays = 2, .key = "lead"}), m_sinceLead = 0;
            m_leader = now;
        }
        for (int t = 0; t < 2 && !m_toldPoint; ++t) {
            const int left = goal - v.teamScore[t];
            if (goal < 3 || left <= 0 || left > (mode == Mode::Capture ? goal / 10 : 1)) continue;
            m_toldPoint = true;
            const std::string who = sideName(t);
            m_banner.tell({.text = mode == Mode::Capture ? who + " has almost won" : who + (duel() && t == mine ? " need one more kill" : " needs one more kill"), .colour = look::team(t).text, .stays = 2.5f, .weight = 3});
        }
    } else {
        int alive = 0;
        for (const ActorState& a : v.actors) alive += (a.status & StAlive) != 0;
        if (alive == 2 && m_lastAlive > 2) m_banner.tell({.text = "Only two wizards left", .colour = bright, .stays = 2});
        m_lastAlive = alive;
        if (passed(10)) m_banner.tell({.text = "The circle shrinks soon: go to the middle", .colour = strange, .stays = 2.5f, .weight = 1, .key = "circle"});
        if (v.timer <= 0 && m_lastTimer > 0 && !m_toldShrink) m_toldShrink = true, m_banner.tell({.text = "The circle is shrinking", .colour = strange, .stays = 2, .weight = 2, .key = "circle"});
        if (!m_toldPoint) {
            m_toldPoint = true;
            for (const RosterEntry& p : m_session.roster.players)
                if (p.playing && m_session.matchInfo.roundsToWin > 1 && p.score == m_session.matchInfo.roundsToWin - 1)
                    m_banner.tell({.text = p.slot == m_session.slot ? "Win this round, and you win the match" : p.name + " needs only this round", .colour = nameColor(p.slot), .stays = 2.5f, .weight = 2});
        }
    }
    m_lastTimer = v.timer;
}

// ---------------------------------------------------------------- messages

// The state of the match. In a fight one line that comes and goes, before and after it large and for as long as it is true
void Ui::banner(ImDrawList* d, const WorldView& v, float dt) {
    if (v.phase == Phase::MatchEnd) return void(m_banner.clear()); // the summary says it
    m_banner.update(dt);
    const Mode mode = m_session.matchInfo.mode;
    const ActorState* me = nullptr;
    for (const ActorState& a : v.actors)
        if (a.id == m_session.slot) me = &a;
    std::string big, small;
    Colour col = white;
    if (v.phase == Phase::Countdown) {
        big = std::to_string(std::max(1, int(std::ceil(v.timer))));
        const int rounds = m_session.matchInfo.roundsToWin, kills = m_session.matchInfo.killsToWin, score = m_session.matchInfo.scoreToWin;
        small = isNight(mode) ? "How many waves can you survive? Whoever falls returns after the wave. Spells hurt friends too"
              : mode == Mode::LastWizardStanding && m_session.connected() < 2 ? "Waiting for the others to come back"
              : mode == Mode::LastWizardStanding ? std::format("Be the last one standing. {} {} to win the match", rounds, rounds == 1 ? "round" : "rounds")
              : mode == Mode::Capture ? std::format("Stand in the circles to hold them. First to {}. Spells hurt friends too", score)
              : duel() ? std::format("First to {}", kills)
                                      : std::format("First to {} kills. Spells hurt friends too", kills);
    } else if (v.phase == Phase::RoundEnd && isNight(mode)) { // first the good news, then what comes next
        const float pause = m_session.gd ? m_session.gd->night.pause : 12, since = pause - v.timer;
        const auto next = comesNext(v.round + 1, v.twist);
        if (since < 3.5f || next.empty()) {
            if (since < 4.5f) big = std::format("Wave {} survived!", v.round), small = "Everybody is back, with full health", col = gold;
        } else { // one after the other
            const auto& [what, help] = next[std::min(size_t((since - 3.5f) / std::max(pause - 3.5f, 0.1f) * float(next.size())), next.size() - 1)];
            big = "Next: " + what, small = help, col = v.twist != Twist::None && what == twistName(v.twist) ? strange : bright;
        }
    } else if (v.phase == Phase::RoundEnd) {
        const RosterEntry* p = v.winner == kNoActor ? nullptr : m_session.known(v.winner);
        big = v.winner == kNoActor ? "Nobody survived" : v.winner == m_session.slot ? "You win the round!" : (p ? p->name : std::string("Somebody")) + " wins the round";
        if (v.winner != kNoActor) col = nameColor(v.winner);
        if (v.timer <= 0 && m_session.connected() < 2) small = "Waiting for the others to come back";
        else if (p) small = std::format("{} of {} rounds won", p->score, m_session.matchInfo.roundsToWin);
    } else if (me && !(me->status & StAlive) && !m_lived) { // joined or came back while the match is running
        big = "Get ready";
        col = gold;
        small = isNight(mode) ? "You join when this wave is over" : mode == Mode::LastWizardStanding ? "You join in the next round" : std::format("You join in {:.0f}", std::ceil(v.respawnIn));
    }
    if (finale > 0) return; // first the last blow, then the result
    const Box& b = m_hud.banner;
    const float cx = b.middle().x;
    if (big != m_lastBig) m_lastBig = big, m_bigAge = 0;
    if (!big.empty()) {
        const float punch = 1 + 0.45f * std::exp(-m_bigAge * 13), size = px(huge) * std::min(1.f, b.width() / wide(m_title, px(huge), big));
        text(d, m_title, size * punch, {cx, b.y0 - size * 0.5f * (punch - 1)}, col, big, 0.5f);
        if (!small.empty()) text(d, m_body, px(strong) * std::min(1.f, m_hud.frame.width() * 0.94f / wide(m_body, px(strong), small)), {cx, b.y0 + size + px(8)}, white, small, 0.5f);
        return;
    }
    for (const News& n : m_banner.shown()) {
        const float a = shine(n), pop = 1 + 0.35f * std::exp(-n.age * 14), size = px(34) * std::min(1.f, b.width() / (wide(m_title, px(34), n.text) + px(60))) * pop, half = wide(m_title, size, n.text) / 2 + px(30), y = b.y0 + px(12), h = px(48);
        // A dark ribbon that fades out to both sides
        const Colour full = faded(plateSoft, a), none = faded(plateSoft, 0);
        d->AddRectFilled({cx - half * 0.7f, y}, {cx + half * 0.7f, y + h}, full);
        d->AddRectFilledMultiColor({cx - half * 1.15f, y}, {cx - half * 0.7f, y + h}, none, full, full, none);
        d->AddRectFilledMultiColor({cx + half * 0.7f, y}, {cx + half * 1.15f, y + h}, full, none, none, full);
        text(d, m_title, size, {cx, y + h / 2 - size / 2}, faded(n.colour, a), n.text, 0.5f);
    }
}

// What concerns only us, above the queue. The newest one is at the bottom, close to where one looks
void Ui::personal(ImDrawList* d, const WorldView& v, float dt) {
    if (m_outside) m_personal.tell({.text = "Get back into the circle!", .colour = strange, .stays = 0.6f, .weight = 5, .key = "outside"});
    if (v.phase == Phase::MatchEnd) m_personal.clear();
    m_personal.rows(m_hud.compact ? 2 : 3);
    m_personal.update(dt);
    const float row = px(40), cx = m_hud.news.middle().x, size = px(strong), quietSize = px(body);
    float y = std::min(m_hud.news.y1, m_cardTop - px(8));
    for (auto n = m_personal.shown().rbegin(); n != m_personal.shown().rend(); ++n) {
        const float a = shine(*n);
        y -= row * (n->leaving >= 0 ? a : 1);
        const float gap = n->more.empty() ? 0 : px(14), w1 = wide(m_title, size, n->text), w2 = n->more.empty() ? 0 : wide(m_body, quietSize, n->more), k = std::min(1.f, m_hud.news.width() / (w1 + gap + w2));
        const float x = cx - (w1 + gap + w2) * k / 2, pop = 1 + 0.25f * std::exp(-n->age * 14);
        text(d, m_title, size * k * pop, {x + w1 * k / 2, y + px(5)}, faded(n->colour, a), n->text, 0.5f);
        if (!n->more.empty()) text(d, m_body, quietSize * k, {x + (w1 + gap) * k, y + px(8)}, faded(white, a), n->more);
    }
}

// Who has defeated whom with what, at the upper right. One line each: name, spell, name
void Ui::killFeed(ImDrawList* d, float dt) {
    constexpr float kStays = 7, kFades = 0.5f;
    const Box& b = m_hud.feed;
    const float size = px(small), h = px(33), pad = px(10), gap = px(8), sign = px(14), tile = px(11.5f);
    float y = b.y0;
    for (KillEntry& k : m_kills) {
        k.age += dt;
        const float a = glm::clamp((kStays - k.age) / kFades, 0.f, 1.f) * std::min(1.f, k.age / 0.1f), mid = y + h / 2, line = mid - size / 2;
        if (!k.news.empty()) {
            const std::string t = fit(m_body, size, k.news, b.width() - 2 * pad);
            plate(d, {b.x1 - wide(m_body, size, t) - 2 * pad, y, b.x1, y + h}, faded(look::plate, a), 0, cornerSmall);
            text(d, m_body, size, {b.x1 - pad, line}, faded(k.newsColor ? k.newsColor : goldLit, a), t, 1, false);
            y += h + px(6);
            continue;
        }
        const bool magick = k.spell.known && k.spell.way == Way::Magick;
        const ElementSet elems = k.spell.known ? k.spell.elems : ElementSet{};
        const float spell = elems.empty() ? 2 * sign : mix(nullptr, elems, {}, tile), fall = k.fell ? 2 * sign : 0;
        const std::string tag = k.team ? "own team" : "";
        const float extra = tag.empty() ? 0 : wide(m_body, size, tag) + gap;
        const float room = b.width() - 2 * pad - spell - fall - extra - 2 * gap, half = k.killer.empty() ? room : room / 2;
        std::string left = k.killer, right = k.victim; // a short name leaves its room to a long one
        if (wide(m_body, size, left) + wide(m_body, size, right) > room) {
            left = fit(m_body, size, left, std::max(half, room - wide(m_body, size, right)));
            right = fit(m_body, size, right, room - wide(m_body, size, left));
        }
        const float lw = wide(m_body, size, left), w = (left.empty() ? 0 : lw + gap) + spell + fall + gap + wide(m_body, size, right) + extra + 2 * pad;
        float x = b.x1 - w;
        plate(d, {x, y, b.x1, y + h}, faded(look::plate, a), faded(k.mine > 0 && !k.team ? gold : k.mine < 0 || k.team ? bad : lineSoft, a * (k.mine || k.team ? 1.f : 0.6f)), cornerSmall);
        x += pad;
        if (!left.empty()) {
            text(d, m_body, size, {x, line}, faded(k.killerColor, a), left, 0, false);
            x += lw + gap;
        }
        const Colour light = faded(bright, a);
        if (!elems.empty()) x += mix(d, elems, {x, mid}, tile, a, magick);
        else if (!k.fell) { // nobody knows with what: a skull
            const glm::vec2 c{x + sign, mid};
            d->AddCircleFilled({c.x, c.y - px(2)}, px(9), light, 24);
            d->AddRectFilled({c.x - px(5), c.y + px(3)}, {c.x + px(5), c.y + px(10)}, light, px(2));
            for (float s : {-1.f, 1.f}) d->AddCircleFilled({c.x + s * px(3.6f), c.y - px(1.5f)}, px(2.5f), faded(ink, a), 12);
            for (float s : {-1.f, 1.f}) d->AddLine({c.x + s * px(1.7f), c.y + px(6)}, {c.x + s * px(1.7f), c.y + px(10)}, faded(ink, a), px(1.2f));
            x += 2 * sign;
        } else x += sign;
        if (k.fell) { // a ledge and the way down
            const glm::vec2 c{x + (elems.empty() ? 0 : sign + px(2)), mid};
            d->AddLine({c.x - px(12), c.y - px(5)}, {c.x - px(2), c.y - px(5)}, light, px(3));
            d->AddLine({c.x + px(5), c.y - px(9)}, {c.x + px(5), c.y + px(3)}, light, px(3));
            d->AddTriangleFilled({c.x - px(1), c.y + px(2)}, {c.x + px(5), c.y + px(10)}, {c.x + px(11), c.y + px(2)}, light);
            x = c.x + sign;
        }
        x += gap;
        text(d, m_body, size, {x, line}, faded(k.victimColor, a), right, 0, false);
        if (!tag.empty()) text(d, m_body, size, {b.x1 - pad, line}, faded(bad, a), tag, 1, false);
        y += h + px(6);
    }
    std::erase_if(m_kills, [](const KillEntry& k) { return k.age > kStays; });
}

// Who, with what, the last hits, what to do about it, and when it goes on. Below the fight, which one wants to watch now
void Ui::deathCard(ImDrawList* d, const WorldView& v, const ActorState&) {
    const Box& b = m_hud.death;
    const bool back = v.respawnIn > 0 || (m_session.matchInfo.mode != Mode::LastWizardStanding && !isNight(m_session.matchInfo.mode));
    const float pad = px(18), r = px(40), left = b.x0 + pad + 2 * r + px(20), right = b.x1 - pad, room = right - left, size = px(small);
    const float in = std::min(1.f, m_deadFor / 0.15f);
    // The spell at the upper right
    const float tile = px(14), spell = m_deathSpell.elems.empty() ? 0 : mix(nullptr, m_deathSpell.elems, {}, tile) + px(14);
    const std::string who = m_death.who, how = m_death.how.empty() ? "You are down" : m_death.how;
    const float head = px(strong);
    std::string name = who.empty() ? "" : fit(m_title, head, who, room * 0.45f);
    const float nw = name.empty() ? 0 : wide(m_title, head, name) + px(9), hw = wide(m_title, head, how);
    const bool twoLines = nw + hw > room - spell; // the name in the first line, the deed in the second
    auto content = [&](ImDrawList* o, float y) { // null: only measures
        const float a = in;
        const Colour col = m_deathBy == kNoActor ? bright : nameColor(m_deathBy);
        if (o) {
            if (!name.empty()) text(o, m_title, head, {left, y}, faded(col, a), name, 0, false);
            if (spell > 0) mix(o, m_deathSpell.elems, {right - spell + px(14), y + head / 2}, tile, a, m_deathSpell.way == Way::Magick);
        }
        if (twoLines && !name.empty()) y += px(30);
        const float x = twoLines ? left : left + nw, most = twoLines && !name.empty() ? room : room - spell - (twoLines ? 0 : nw), k = std::min(1.f, most / hw);
        if (o) text(o, m_title, head * k, {x, y + head * (1 - k) / 2}, faded(white, a), how, 0, false);
        y += px(38);
        // The last hits, the newest first
        if (!m_blows.empty()) {
            float at = left;
            if (o) text(o, m_body, size, {at, y}, faded(quiet, a), "Last hits", 0, false);
            at += wide(m_body, size, "Last hits") + px(14);
            for (const Blow& w : m_blows) {
                const RosterEntry* p = w.by == m_deathBy || w.by == kNoActor ? nullptr : m_session.known(w.by); // whoever is in the first line is not named again
                const std::string amount = std::format("{:.0f}", std::max(1.f, w.amount)), by = w.way == Blow::Way::Burning ? "flames" : w.way == Blow::Way::Circle ? "circle" : w.by == m_session.slot ? "you" : p ? fit(m_body, size, p->name, px(120)) : "";
                const float icons = w.way == Blow::Way::Circle ? 0 : mix(nullptr, w.elems, {}, px(11)), w1 = wide(m_title, px(body), amount), wide2 = by.empty() ? 0 : wide(m_body, size, by) + px(6);
                if (at + icons + px(6) + w1 + wide2 > right) break;
                if (o && icons > 0) mix(o, w.elems, {at, y + size / 2}, px(11), a);
                at += icons + (icons > 0 ? px(6) : 0);
                if (o) text(o, m_title, px(body), {at, y - px(1)}, faded(bad, a), amount, 0, false);
                at += w1;
                if (o && !by.empty()) text(o, m_body, size, {at + px(6), y}, faded(soft, a), by, 0, false);
                at += wide2 + px(20);
            }
            y += px(32);
        }
        if (!m_death.tip.empty()) y += keyText(o, {left, y + px(3)}, size, room, faded(goldLit, a), m_death.tip) + px(2);
        return y;
    };
    const float tall = std::max(content(nullptr, 0) + 2 * px(14), 2 * r + 2 * pad), bottom = b.y1 + (1 - in) * px(20);
    m_cardTop = bottom - tall;
    plate(d, {b.x0, m_cardTop, b.x1, bottom}, faded(look::plate, in), faded(m_death.own ? line : bad, 0.8f * in));
    content(d, m_cardTop + px(14));
    // When it goes on
    const glm::vec2 c{b.x0 + pad + r, (m_cardTop + bottom) / 2 - px(10)};
    d->AddCircleFilled(im(c), r - px(6), faded(ink, in), 40);
    if (back) {
        const float full = std::max(m_respawnFull = m_deadFor < 0.1f ? v.respawnIn : std::max(m_respawnFull, v.respawnIn), 0.1f);
        d->AddCircle(im(c), r - px(6), faded(line, 0.5f * in), 40, px(6));
        ring(d, c, r - px(6), glm::clamp(v.respawnIn / full, 0.f, 1.f), faded(gold, in), px(6));
        text(d, m_title, px(number), {c.x, c.y - px(19)}, faded(white, in), std::format("{:.0f}", std::ceil(v.respawnIn)), 0.5f, false);
        text(d, m_body, size, {c.x, c.y + r - px(1)}, faded(soft, in), "Back in", 0.5f, false);
    } else {
        d->AddCircle(im(c), r - px(6), faded(line, 0.7f * in), 40, px(4));
        icon(d, Element::Arcane, c, px(20), 0.9f * in);
        text(d, m_body, size, {c.x, c.y + r - px(1)}, faded(soft, in), isNight(m_session.matchInfo.mode) ? "Next wave" : "Out", 0.5f, false);
    }
}

// ---------------------------------------------------------------- pings and emotes

void Ui::sendSignal(Signal s) {
    const Mode mode = m_session.matchInfo.mode;
    if (isPing(s) && !hasFriends(mode) && mode != Mode::Sandbox) return deny("Pings are for teams");
    if (m_signalTokens < 1) return deny("Not so fast"); // the server would ignore it
    m_signalTokens -= 1;
    m_session.signal(s, m_pingAt);
}

void Ui::signals(ImDrawList* d, const WorldView& v, Input& in, float dt) {
    m_signalTokens = std::min(kSignalBurst, m_signalTokens + dt * kSignalsPerSecond);
    // What has arrived
    for (const SignalMsg& s : m_session.takeSignals()) {
        const bool mine = s.slot == m_session.slot;
        const RosterEntry* p = m_session.known(s.slot);
        if (isPing(s.kind)) {
            if (!mine && !m_settings.showPings) continue;
            std::erase_if(m_pings, [&](const PingMark& o) { return o.by == s.slot; }); // one place per wizard
            m_pings.push_back({s.slot, s.kind, s.pos, 0});
            play("signal", s.kind == Signal::Danger ? Sound::Deny : Sound::PointTaken, 1, s.kind == Signal::Danger ? 1.4f : 1.5f);
        } else {
            if (!mine && !m_settings.showEmotes) continue;
            m_emotes[s.slot] = {s.kind, 0};
            play("signal", Sound::AddLife, 1, 1.25f);
            const bool seen = std::any_of(v.actors.begin(), v.actors.end(), [&](const ActorState& a) { return a.id == s.slot && (a.status & StAlive); });
            if (!seen && p && v.phase != Phase::MatchEnd) tellKill({.news = p->name + ": " + signalText(s.kind), .newsColor = nameColor(s.slot)}); // there is no head to put it next to
        }
    }
    std::erase_if(m_emotes, [&](auto& e) { return (e.second.age += dt) > kEmoteStays * (v.phase == Phase::MatchEnd ? 2.f : 1.f); });
    std::erase_if(m_pings, [&](PingMark& p) { return (p.age += dt) > kPingStays; });
    for (const PingMark& p : m_pings) {
        if (!m_scene.ready() || v.phase == Phase::MatchEnd) continue;
        const float fade = std::min(1.f, (kPingStays - p.age) * 2), wave = std::fmod(p.age, 1.f);
        const ImU32 col = nameColor(p.by);
        if (offScreen(d, p.pos, px(24), [&](glm::vec2 c, float r) { pingSign(d, p.kind, c, r); }, col)) continue;
        groundRing(d, p.pos, 0.9f, faded(col, fade));
        groundRing(d, p.pos, 0.9f + 1.4f * wave, faded(col, fade * (1 - wave)));
        bool visible;
        const glm::vec2 foot = m_scene.project(at(p.pos, 0.1f), m_size, &visible), c = foot - glm::vec2(0, px(76 + 22 * std::exp(-p.age * 9)));
        if (!visible) continue;
        d->AddTriangleFilled(im(foot - glm::vec2(0, px(16))), {c.x - px(11), c.y + px(20)}, {c.x + px(11), c.y + px(20)}, faded(col, fade));
        pingSign(d, p.kind, c, px(25));
        const RosterEntry* who = m_session.known(p.by);
        text(d, m_body, px(small), {c.x, c.y - px(52)}, faded(white, fade), std::string(signalText(p.kind)) + (who && p.by != m_session.slot ? ", " + who->name : ""), 0.5f);
    }
    // The keys. Pressed while a menu was open: forgotten
    const bool ping = in.tapped(Action::Ping), emote = in.tapped(Action::Emote), free = !paused && !m_session.watching() && m_session.state == Session::State::Match && v.phase != Phase::Lobby && !ImGui::GetIO().WantTextInput;
    if (!free) return m_pingWheel.cancel(), m_emoteWheel.cancel();
    const ImVec2 m = ImGui::GetMousePos();
    const glm::vec2 mouse = ImGui::IsMousePosValid(&m) ? glm::vec2(m.x, m.y) : m_size * 0.5f;
    if (ping && !m_pingWheel.held() && !m_emoteWheel.held()) m_pingAt = aim; // it stays there while the mouse chooses
    if (v.phase != Phase::MatchEnd) {
        if (const auto c = m_pingWheel.update(dt, ping && !m_emoteWheel.held(), in.down(Action::Ping), mouse, px(46)); c && (c->tap || c->item >= 0)) sendSignal(c->tap ? Signal::Look : Signal(1 + c->item));
        if (m_pingWheel.visible()) wheel(d, m_pingWheel, true);
    } else m_pingWheel.cancel();
    if (const auto c = m_emoteWheel.update(dt, emote && !m_pingWheel.held(), in.down(Action::Emote), mouse, px(46))) {
        if (c->tap) m_personal.tell({.text = std::format("Hold {} to choose an emote", keyName(Action::Emote)), .colour = bright, .stays = 1.6f, .key = "deny"});
        else if (c->item >= 0) sendSignal(Signal(kPings + c->item));
    }
    if (m_emoteWheel.visible()) wheel(d, m_emoteWheel, false);
}

void Ui::wheel(ImDrawList* d, const Wheel& w, bool pings) {
    const int count = pings ? kPings - 1 : kEmotes;
    const float in = std::min(1.f, std::max(0.f, w.since()) / 0.1f), r = px(pings ? 112 : 128) * (0.8f + 0.2f * in), size = px(body);
    const glm::vec2 room{r + px(110), r + px(50)}, c = glm::clamp(w.from(), glm::min(room, m_size * 0.5f), glm::max(m_size - room, m_size * 0.5f));
    d->AddCircleFilled(im(c), r + px(36), faded(plateSoft, 0.6f * in), 48);
    d->AddCircle(im(c), px(46), faded(w.item() < 0 ? gold : line, in), 40, px(2));
    text(d, m_body, px(small), {c.x, c.y - px(10)}, faded(w.item() < 0 ? white : quiet, in), "Cancel", 0.5f, false);
    for (int i = 0; i < count; ++i) {
        const Signal s = Signal(pings ? 1 + i : kPings + i);
        const bool on = w.item() == i;
        const glm::vec2 p = c + Wheel::direction(i, count) * r;
        const std::string t = signalText(s);
        const float sign = pings ? px(19) : 0, half = wide(m_title, size, t) / 2 + px(14) + (pings ? sign + px(4) : 0), h = px(on ? 25 : 22);
        plate(d, {p.x - half, p.y - h, p.x + half, p.y + h}, faded(on ? lit : panel, in), faded(on ? gold : line, in), 22);
        if (pings) pingSign(d, s, {p.x - half + px(6) + sign, p.y}, sign);
        text(d, m_title, size, {p.x + (pings ? sign + px(2) : 0), p.y - size / 2}, faded(on ? goldLit : white, in), t, 0.5f, false);
    }
}

// ---------------------------------------------------------------- tables and results

static std::vector<RosterEntry> ranking(const Session& s) {
    std::vector<RosterEntry> list = s.roster.players;
    std::erase_if(list, [](const RosterEntry& p) { return !p.playing; }); // in the lobby
    const bool teams = isTeamMode(s.matchInfo.mode);
    std::sort(list.begin(), list.end(), [&](const RosterEntry& a, const RosterEntry& b) {
        if (teams && a.team != b.team) return a.team < b.team;
        if (a.score != b.score) return a.score > b.score;
        return a.kills != b.kills ? a.kills > b.kills : a.deaths < b.deaths;
    });
    return list;
}

void Ui::playerTable(const WorldView& v, bool details, bool narrow) {
    const Mode mode = m_session.matchInfo.mode;
    const bool rounds = mode == Mode::LastWizardStanding, teams = isTeamMode(mode) && !duel();
    details &= !m_session.lines.empty();
    auto lineOf = [&](u8 slot) -> const MatchLine* {
        for (const MatchLine& l : m_session.lines)
            if (l.slot == slot) return &l;
        return nullptr;
    };
    struct Column { const char* name; float width; };
    std::vector<Column> columns;
    if (rounds) columns.push_back({"Rounds", 96});
    columns.push_back({"Kills", 84});
    columns.push_back({"Deaths", 92});
    if (details) {
        columns.push_back({"Damage", 104});
        if (hasFriends(mode)) columns.push_back({"Healed", 100});
        if (mode == Mode::Capture) columns.push_back({"On points", 120});
    }
    if (!narrow) columns.push_back({"Ping", details ? 104.f : 130.f});
    auto number = [&](const std::string& t, Colour color) { // in the next column, at its right side
        ImGui::TableNextColumn();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(t.c_str()).x));
        ImGui::TextColored(vec(color), "%s", t.c_str());
    };
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {px(10), px(4)});
    if (ImGui::BeginTable("t", 1 + int(columns.size()), ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn("Wizard", ImGuiTableColumnFlags_WidthStretch);
        for (const Column& c : columns) ImGui::TableSetupColumn(c.name, ImGuiTableColumnFlags_WidthFixed, px(c.width));
        ImGui::PushFont(m_body, px(small));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextColored(vec(quiet), teams ? " " : "Wizard");
        for (const Column& c : columns) number(c.name, quiet);
        ImGui::PopFont();
        int team = -1;
        for (const RosterEntry& p : ranking(m_session)) {
            if (teams && p.team != team) {
                team = p.team;
                ImGui::TableNextRow();
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, faded(look::team(team).fill, 0.42f));
                ImGui::TableNextColumn();
                const ImVec2 o = ImGui::GetCursorScreenPos();
                teamSign(ImGui::GetWindowDrawList(), team, {o.x + px(12), o.y + px(13)}, px(11), look::team(team).text);
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + px(32));
                ImGui::PushFont(m_title, px(strong));
                ImGui::TextColored(vec(look::team(team).text), "%s: %d", look::teamTitle(team).c_str(), v.teamScore[team & 1]);
                ImGui::PopFont();
            }
            const bool me = p.slot == m_session.slot;
            ImGui::TableNextRow();
            if (me) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, faded(gold, 0.16f));
            ImGui::TableNextColumn();
            const auto e = m_emotes.find(p.slot);
            const std::string says = e != m_emotes.end() ? signalText(e->second.kind) : "";
            const float room = ImGui::GetContentRegionAvail().x - (says.empty() ? 0 : wide(m_title, px(body), says) + px(24));
            ImGui::PushStyleColor(ImGuiCol_Text, nameColor(p.slot));
            ImGui::TextUnformatted(fit(m_body, px(body), shownName(p) + (me ? "  (you)" : ""), room).c_str());
            ImGui::PopStyleColor();
            if (!says.empty()) {
                ImGui::SameLine(0, px(12));
                const ImVec2 o = ImGui::GetCursorScreenPos();
                plate(ImGui::GetWindowDrawList(), {o.x, o.y - px(2), o.x + wide(m_title, px(body), says) + px(16), o.y + px(25)}, lit, nameColor(p.slot), cornerSmall);
                text(ImGui::GetWindowDrawList(), m_title, px(body), {o.x + px(8), o.y}, white, says, 0, false);
                ImGui::Dummy({1, px(body)});
            }
            if (rounds) number(std::to_string(p.score), white);
            number(std::to_string(p.kills), white);
            number(std::to_string(p.deaths), white);
            if (details) {
                const MatchLine* l = lineOf(p.slot);
                number(l ? std::to_string(l->damage) : "-", bright);
                if (hasFriends(mode)) number(l ? std::to_string(l->healed) : "-", bright);
                if (mode == Mode::Capture) number(l ? std::format("{} s", l->onPoint) : "-", bright);
            }
            if (narrow) continue;
            if (p.bot != BotLevel::None) number(botLevelName(p.bot), quiet);
            else if (p.lostFor) number(std::format("lost, {} s", p.lostFor), warn);
            else number(std::format("{} ms", p.ping), p.ping < 70 ? good : p.ping < 140 ? warn : bad);
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
}

void Ui::scoreboard(const WorldView& v) {
    if (beginPanel("##score", 800, 0, 0.47f)) {
        title(m_session.roster.mapTitle.c_str(), number);
        const MatchStartMsg& m = m_session.matchInfo;
        const std::string goal = duel() ? std::format("Duel: first to {}", m.killsToWin) : m.mode == Mode::TeamDeathmatch ? std::format("{}: first to {} kills. A team kill costs a point", modeTitle(m.mode), m.killsToWin) : m.mode == Mode::Capture ? std::format("{}: hold the circles, first to {}", modeTitle(m.mode), m.scoreToWin)
                               : m.mode == Mode::LastWizardStanding ? std::format("{}: first to {} rounds", modeTitle(m.mode), m.roundsToWin) : isNight(m.mode) ? std::format("The Long Night: wave {}, {} enemies defeated", std::max(v.round, 1), v.felled) : "Practice: nothing counts";
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(goal.c_str()).x) / 2);
        note(goal);
        ImGui::Spacing();
        playerTable(v, false);
        if (const std::string w = whoWatches(); !w.empty()) middle(w + ".");
    }
    endPanel();
}

// Always a next step. Together with others it begins once everybody has chosen, or when the time is up
void Ui::summaryButtons() {
    m_menu = true;
    const bool night = isNight(m_session.matchInfo.mode);
    const float third = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3 / m_scale;
    if (duel() && !m_session.watching()) {
        const float quarter = (ImGui::GetContentRegionAvail().x - 3 * ImGui::GetStyle().ItemSpacing.x) / 4 / m_scale;
        if (calmButton("Main menu", {quarter, 58})) return leaveMatch();
        ImGui::SameLine();
        if (button("Change the duel", {quarter, 58})) paused = m_fromResults = true, trail.open(Screen::Play);
        ImGui::SameLine();
        const RosterEntry* rival = nullptr;
        for (const RosterEntry& p : m_session.roster.players)
            if (p.bot != BotLevel::None) rival = &p;
        const BotLevel now = rival ? rival->bot : m_settings.play.bots;
        const bool harder = now != BotLevel::Hard;
        if (button(harder ? "Stronger bot" : "Weaker bot", {quarter, 58})) {
            m_settings.play.bots = BotLevel(int(now) + (harder ? 1 : -1));
            PlaySetup again = m_settings.play;
            again.duel = true;
            again.map = m_session.matchInfo.mapId; // the same one, but whoever wants another every time keeps that
            return startPlaying(again);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(m_nextStep != 0);
        if (button("Rematch", {quarter, 58}, true)) m_nextStep = 1, m_session.setReady(true);
        ImGui::EndDisabled();
        return;
    }
    if (m_training.playing()) {
        if (calmButton("Main menu", {third, 58})) return leaveMatch();
        ImGui::SameLine();
        if (m_firstMatch) {
            if (button("Host a game for friends", {third, 58})) {
                leaveMatch();
                return trail.open(Screen::Host);
            }
        } else if (button(night ? "Change the group" : duel() ? "Change the duel" : "Change the match", {third, 58})) {
            paused = m_fromResults = true;
            trail.open(night ? Screen::Night : Screen::Play);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(m_nextStep != 0);
        if (button(night ? "Try again" : m_firstMatch || m_settings.play.map.empty() ? "Next match" : "Play again", {third, 58}, true)) m_nextStep = 1, m_session.setReady(true);
        ImGui::EndDisabled();
        return;
    }
    int here = 0, ready = 0;
    for (const RosterEntry& p : m_session.roster.players)
        if (p.playing && p.bot == BotLevel::None && !p.lostFor) ++here, ready += p.ready;
    const bool show = here == 0; // then those who watch decide when it goes on
    if (show)
        for (const RosterEntry& p : m_session.roster.watchers)
            if (!p.lostFor) ++here, ready += p.ready;
    if (calmButton(m_training.hosting() ? "End the game" : "Leave", {third, 58})) {
        if (!m_training.hosting() || !others()) return leaveMatch();
        paused = m_askLeave = m_fromResults = true; // that would be the end for the others too
    }
    if (m_session.watching() && !show) { // the next one starts without us
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + px(18));
        return note("It goes on when the players are ready.");
    }
    ImGui::SameLine();
    if (button(m_nextStep == 2 ? "Waiting for the others" : night ? "Back to the lobby" : "To the lobby", {third, 58})) m_nextStep = 2, m_session.toLobby();
    ImGui::SameLine();
    if (button((m_nextStep == 1 ? std::format("Ready ({} of {})###next", ready, here) : std::string(night && m_session.roster.mode == Mode::LongNight ? "Try again###next" : "Ready for the next match###next")).c_str(), {third, 58}, m_nextStep != 1)) {
        m_nextStep = m_nextStep == 1 ? 0 : 1;
        m_session.setReady(m_nextStep == 1);
    }
}

void Ui::summary(const WorldView& v) {
    const Mode mode = m_session.matchInfo.mode;
    const bool teams = isTeamMode(mode);
    const RosterEntry* me = m_session.player(m_session.slot);
    if (!beginPanel("##summary", isNight(mode) && m_session.records.on ? 1280 : 1080, 0, 0.5f)) return endPanel();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float middle = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() / 2;
    // Who won, and what that means for us
    std::string who = "Draw";
    Colour col = bright;
    bool won = false;
    const bool night = isNight(mode);
    if (night) {
        won = nightRecord(v);
        who = std::format("You reached wave {}", v.round);
        col = won ? gold : bright;
    } else if (v.winner != kNoActor && teams) {
        who = (me && me->team != v.winner ? "The enemy team" : look::teamTitle(v.winner)) + " wins!";
        col = look::team(v.winner).text;
        won = me && me->team == v.winner;
        if (duel()) who = won ? "You win the duel!" : sideName(v.winner) + " wins the duel";
        if (duel() && !won && !m_session.watching())
            for (const RosterEntry& p : m_session.roster.players)
                if (p.slot != m_session.slot) who = p.name + " wins the duel";
    } else if (v.winner != kNoActor) {
        const RosterEntry* p = m_session.known(v.winner);
        won = v.winner == m_session.slot;
        who = won ? "You win the match!" : (p ? p->name : std::string("Somebody")) + " wins the match!";
        col = nameColor(v.winner);
    }
    ImVec2 o = ImGui::GetCursorScreenPos();
    const float size = px(54) * std::min(1.f, ImGui::GetContentRegionAvail().x / (wide(m_title, px(54), who) + px(150)));
    text(d, m_title, size, {middle, o.y}, col, who, 0.5f, false);
    if (teams && v.winner != kNoActor)
        for (float side : {-1.f, 1.f}) teamSign(d, v.winner, {middle + side * (wide(m_title, size, who) / 2 + px(38)), o.y + size / 2}, px(20), col);
    ImGui::Dummy({1, px(56)});
    std::string result = teams ? std::format("{}  {} : {}", v.winner == kNoActor ? "Nobody" : won ? "Victory" : "Defeat", v.teamScore[0], v.teamScore[1]) : won ? "Victory" : v.winner == kNoActor ? "Nobody" : "Defeat";
    if (m_session.watching()) result = teams ? std::format("{} : {}", v.teamScore[0], v.teamScore[1]) : std::format("After {} {}", v.round, v.round == 1 ? "round" : "rounds");
    else if (duel()) result = std::format("{} : {}", v.teamScore[me ? me->team & 1 : 0], v.teamScore[me ? 1 - (me->team & 1) : 1]);
    if (night) {
        const int before = !m_session.watching() && v.group > 0 && v.group <= kMaxPlayers ? m_bestBefore[size_t(v.group - 1)].wave : 0;
        result = std::format("{} enemies defeated in {}", v.felled, clock(float(m_session.fought)));
        if (won) result = (m_session.records.place == 0 ? "The best night on this server!  " : before ? "Your new best!  " : "") + result;
        else if (before) result += std::format(".  Your best {}: wave {}", wizardCount(v.group), before);
    }
    o = ImGui::GetCursorScreenPos();
    text(d, m_title, px(look::heading), {middle, o.y - px(4)}, won ? gold : soft, v.winner == kNoActor && teams ? std::format("{} : {}", v.teamScore[0], v.teamScore[1]) : result, 0.5f, false);
    ImGui::Dummy({1, px(34)});

    // Our own numbers
    const MatchLine* mine = nullptr;
    for (const MatchLine& l : m_session.lines)
        if (l.slot == m_session.slot) mine = &l;
    if (me && mine) {
        struct Tile { const char* name; std::string value; };
        std::vector<Tile> tiles = {{"Kills", std::to_string(me->kills)}, {"Deaths", std::to_string(me->deaths)}, {"Damage", std::to_string(mine->damage)}};
        if (hasFriends(mode)) tiles.push_back({"Healed", std::to_string(mine->healed)});
        if (mode == Mode::Capture) tiles.push_back({"On points", std::format("{} s", mine->onPoint)});
        else tiles.push_back({"Longest life", std::format("{} s", mine->longestLife)});
        if (!hasFriends(mode)) tiles.push_back({"Froze", std::to_string(mine->freezes)});
        const float full = ImGui::GetContentRegionAvail().x, between = px(gap), best = mine->best ? px(290) : 0, h = px(92), w = (full - best - (best > 0 ? between : 0) - between * float(tiles.size() - 1)) / float(tiles.size());
        o = ImGui::GetCursorScreenPos();
        float x = o.x;
        for (const Tile& t : tiles) {
            plate(d, {x, o.y, x + w, o.y + h}, look::card, lineSoft);
            text(d, m_title, px(number), {x + w / 2, o.y + px(12)}, white, t.value, 0.5f, false);
            text(d, m_body, px(small), {x + w / 2, o.y + px(58)}, soft, t.name, 0.5f, false);
            x += w + between;
        }
        if (best > 0) {
            const SpellName s = unpackCause(mine->best, mine->bestElements);
            plate(d, {x, o.y, x + best, o.y + h}, raised, gold);
            text(d, m_body, px(small), {x + px(inside), o.y + px(8)}, soft, "Your best spell", 0, false);
            const float icons = mix(d, s.elems, {x + px(inside), o.y + px(58)}, px(15), 1, s.way == Way::Magick), left = x + px(inside) + icons + px(12), room = x + best - px(8) - left;
            text(d, m_title, px(body), {left, o.y + px(34)}, goldLit, fit(m_title, px(body), spellTitle(s), room), 0, false);
            text(d, m_body, px(small), {left, o.y + px(60)}, white, std::format("{} damage", mine->bestDamage), 0, false);
        }
        ImGui::Dummy({full, h});
        ImGui::Spacing();
    }

    // Who did something remarkable
    std::vector<Award> awards = m_session.awards;
    std::erase_if(awards, [&](const Award& a) { return !m_session.known(a.slot); });
    if (!awards.empty()) {
        const float full = ImGui::GetContentRegionAvail().x, between = px(gap), w = std::min((full - between * float(awards.size() - 1)) / float(awards.size()), px(420)), h = px(122);
        o = ImGui::GetCursorScreenPos();
        float x = o.x + (full - w * float(awards.size()) - between * float(awards.size() - 1)) / 2;
        for (const Award& a : awards) {
            const bool own = a.slot == m_session.slot;
            plate(d, {x, o.y, x + w, o.y + h}, own ? raised : look::card, own ? gold : faded(goldDeep, 0.8f));
            d->AddNgonFilled({x + px(20), o.y + px(23)}, px(7), gold, 4);
            text(d, m_title, px(body), {x + px(34), o.y + px(12)}, gold, fit(m_title, px(body), awardTitle(a.kind), w - px(44)), 0, false);
            text(d, m_body, px(small), {x + px(inside), o.y + px(40)}, nameColor(a.slot), fit(m_body, px(small), m_session.known(a.slot)->name, w - px(28)), 0, false);
            d->AddText(m_body, px(small), {x + px(inside), o.y + px(66)}, bright, awardText(a).c_str(), nullptr, w - px(24));
            x += w + between;
        }
        ImGui::Dummy({full, h});
        ImGui::Spacing();
    }
    if (night && m_session.records.on) { // beside each other: who did what, and the best nights here
        const float full = ImGui::GetContentRegionAvail().x, left = full * 0.63f;
        ImGui::BeginGroup();
        ImGui::PushItemWidth(left);
        if (ImGui::BeginTable("both", 2, ImGuiTableFlags_None, {full, 0})) {
            ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthFixed, left);
            ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            playerTable(v, true, true);
            ImGui::TableNextColumn();
            ImGui::PushFont(m_body, px(small));
            note(std::format("The best nights here {}", wizardCount(v.group)));
            ImGui::PopFont();
            nightList(v.group, m_session.records.wizards == v.group && m_session.records.place != kNoPlace ? m_session.records.place : -1, kNightsKept);
            ImGui::EndTable();
        }
        ImGui::PopItemWidth();
        ImGui::EndGroup();
    } else playerTable(v, true);
    ImGui::Spacing();
    if (m_firstMatch && m_training.playing()) {
        if (!(m_settings.lessons >> kFirstMatch & 1)) m_settings.lessons |= 1 << kFirstMatch, settingsChanged = true;
        const char* t = "Your first match is done. Play on, or invite your friends.";
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(t).x) / 2);
        note(t, gold);
    }
    summaryButtons();
    std::string foot = v.timer > 0 && !m_training.playing() ? std::format("Back to the lobby in {:.0f}", std::ceil(v.timer)) : "";
    if (m_settings.keys[size_t(Action::Emote)].code && !m_session.watching()) foot += (foot.empty() ? "" : "     ") + std::format("Hold {}: emotes", keyName(Action::Emote));
    if (!foot.empty()) {
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(foot.c_str()).x) / 2);
        note(foot);
    }
    endPanel();
}

} // namespace wz
