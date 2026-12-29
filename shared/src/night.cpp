#include "night.hpp"
#include <algorithm>
#include <cmath>

namespace wz {

bool Night::lichComes(const GameData& gd, int wave) {
    const auto& n = gd.night;
    const int written = int(n.waves.size());
    return wave <= written ? n.waves[size_t(std::max(wave, 1) - 1)].foes[size_t(Foe::Lich)].one > 0 : (wave - written) % n.endless.lichEvery == 0;
}

Twist Night::twist(const GameData& gd, int wave) const {
    const auto& t = gd.night.twists;
    static constexpr int kKinds = int(Twist::Count) - 1;
    for (int k = std::max(0, (wave - t.from) / t.every - 1); t.from + k * t.every <= wave; ++k) {
        int at = t.from + k * t.every;
        if (lichComes(gd, at)) ++at;
        if (at != wave || lichComes(gd, at)) continue;
        auto shuffled = [&](int round) {
            std::array<Twist, kKinds> all;
            for (int i = 0; i < kKinds; ++i) all[size_t(i)] = Twist(i + 1);
            std::mt19937 rng(m_seed * 31 + u32(round));
            for (int i = kKinds - 1; i > 0; --i) std::swap(all[size_t(i)], all[size_t(rng() % u32(i + 1))]);
            return all;
        };
        auto now = shuffled(k / kKinds);
        if (k >= kKinds && shuffled(k / kKinds - 1).back() == now[0]) std::swap(now[0], now[1]); // not twice in a row
        return now[size_t(k % kKinds)];
    }
    return Twist::None;
}

NightWave Night::waveAt(const GameData& gd, int wave, int wizards, Twist twist) {
    const auto& n = gd.night;
    const auto& e = n.endless;
    const int written = int(n.waves.size()), after = std::max(0, wave - written);
    NightWave v;
    const bool lich = lichComes(gd, wave);
    const GameData::Wave& from = after == 0 ? n.waves[size_t(std::clamp(wave, 1, written) - 1)] : e.mixes[size_t(after - 1 - after / e.lichEvery) % e.mixes.size()];
    const float times = 1 + e.count * float(after);
    for (int f = 1; f < kFoeCount; ++f) {
        const int c = from.foes[size_t(f)].with(wizards);
        v.foes[size_t(f)] = after == 0 ? c : c > 0 ? std::max(1, int(std::lround(float(c) * times * (lich ? 0.4f : 1.f)))) : 0; // a Lich brings its own
    }
    v.phases = after == 0 ? from.phases : 3;
    if (after > 0) v.foes[size_t(Foe::Lich)] = lich;
    if (twist == Twist::Horde)
        for (int f = 1; f < int(Foe::Lich); ++f) v.foes[size_t(f)] = int(std::ceil(float(v.foes[size_t(f)]) * n.twists.hordeCount));
    if (twist == Twist::Minefield) { // every second one is a Sapper
        int more = 0;
        for (Foe f : {Foe::Thrower, Foe::Frostbinder, Foe::Rusher}) more += v.foes[size_t(f)] / 2, v.foes[size_t(f)] -= v.foes[size_t(f)] / 2;
        v.foes[size_t(Foe::Sapper)] += more;
    }
    while (v.all() > e.most) --*std::max_element(v.foes.begin(), v.foes.end());

    v.power.health = std::pow(1 + e.health, float(after));
    v.power.damage = std::pow(1 + e.damage, float(after));
    v.power.speed = std::min(e.speedMost, 1 + e.speed * float(after));
    v.power.pause = std::max(e.pauseLeast, 1 - e.pause * float(after));
    v.power.warning = std::max(e.warningLeast, 1 - e.warning * float(after));
    v.power.lead = e.lead * float(after);
    if (twist == Twist::Horde) v.power.health *= n.twists.hordeHealth, v.power.speed *= n.twists.hordeSpeed;
    v.atOnce = std::min(n.atOnce.with(wizards) + int(e.atOnce * float(after)) + (twist == Twist::Horde ? 2 : 0), kMaxDummies);
    if (wave >= e.championsFrom && !lich && twist != Twist::Horde) v.champions = std::min(v.all(), e.champions.with(wizards) + int(e.championsMore * float(wave - e.championsFrom)));
    return v;
}

void Night::begin(World& w, Foes& foes, int wave, int wizards) {
    const auto& n = w.gd.night;
    m_twist = twist(w.gd, wave);
    m_wizards = wizards;
    const NightWave v = waveAt(w.gd, wave, wizards, m_twist);
    m_waiting.clear();
    for (int f = 1; f < int(Foe::Lich); ++f) m_waiting.insert(m_waiting.end(), size_t(v.foes[size_t(f)]), {Foe(f), false});
    std::shuffle(m_waiting.begin(), m_waiting.end(), m_rng);
    for (int i = 0; i < v.champions && !m_waiting.empty(); ++i) m_waiting[size_t(i) * m_waiting.size() / size_t(v.champions)].champion = true; // spread over the wave
    m_waiting.insert(m_waiting.end(), size_t(v.foes[size_t(Foe::Lich)]), {Foe::Lich, false}); // comes first
    m_power = v.power;
    m_lich = lichStrength(w.gd, wizards);
    m_phases = v.phases;
    m_atOnce = v.atOnce;
    m_between = glm::mix(n.between.x, n.between.y, float(std::clamp(wizards, 1, kMaxPlayers) - 1) / float(kMaxPlayers - 1)) * v.power.pause * (m_twist == Twist::Horde ? 0.6f : 1.f);
    m_next = 0.8f;
    m_star = 2;
    foes.power = v.power;
    foes.calls = {Foe::Thrower, Foe::Thrower, Foe::Frostbinder, Foe::Sapper};
    if (wave > int(n.waves.size())) foes.calls.insert(foes.calls.end(), {Foe::Mender, Foe::Rusher});
    foes.callsChampions = wave > int(n.waves.size()) + n.endless.lichEvery; // from its second visit after that
    w.sight = m_twist == Twist::Mist ? n.twists.mist : 0;
    if (m_twist == Twist::Minefield) layMines(w);
}

void Night::end(World& w) {
    w.sight = 0;
    std::erase_if(w.structures, [](const Structure& s) { return s.owner == kNoActor || s.kind == StructureKind::Bomb; });
    std::erase_if(w.meteors, [](const Meteor& m) { return m.owner == kNoActor; });
    m_twist = Twist::None;
}

// Around the middle, never right next to somebody or to each other
void Night::layMines(World& w) {
    static constexpr Element kinds[] = {Element::Arcane, Element::Fire, Element::Cold, Element::Lightning, Element::Steam};
    std::uniform_real_distribution<float> u(-1, 1);
    std::vector<vec2> laid;
    const vec2 half = w.arena.round ? vec2(w.arena.radius) : w.arena.half;
    const int want = w.gd.night.twists.mines + m_wizards;
    for (int tries = 0; tries < 400 && int(laid.size()) < want; ++tries) {
        const vec2 p = vec2(u(m_rng), u(m_rng)) * half * 0.85f;
        if (w.arena.blocked(p, 1)) continue;
        if (std::any_of(laid.begin(), laid.end(), [&](vec2 o) { return glm::length(o - p) < 3; })) continue;
        if (std::any_of(w.arena.graves.begin(), w.arena.graves.end(), [&](vec2 o) { return glm::length(o - p) < 2.5f; })) continue;
        if (std::any_of(w.actors.begin(), w.actors.end(), [&](const Actor& a) { return a.used && a.core.alive && glm::length(a.core.pos - p) < 3.5f; })) continue;
        ElementSet spell;
        spell.add(Element::Arcane);
        if (const Element e = kinds[m_rng() % std::size(kinds)]; e != Element::Arcane) spell.add(e);
        w.layMine(p, spell, 600);
        laid.push_back(p);
    }
}

void Night::stars(World& w) {
    const auto& t = w.gd.night.twists;
    if ((m_star -= kDt) > 0) return;
    m_star = t.starPause / (1 + 0.15f * float(m_wizards - 1));
    std::uniform_real_distribution<float> u(-1, 1);
    vec2 at = vec2(u(m_rng), u(m_rng)) * (w.arena.round ? vec2(w.arena.radius) : w.arena.half) * 0.9f;
    std::vector<vec2> who;
    for (const Actor& a : w.actors)
        if (a.used && a.core.alive) who.push_back(a.core.pos); // the dead are not spared
    if (!who.empty() && m_rng() % 10 < 7) at = who[m_rng() % who.size()] + vec2(u(m_rng), u(m_rng)) * 2.5f;
    w.arena.clampInside(at, 0);
    w.dropMeteor(at, t.starFall);
}

// Restless dead: once more where they fell, with less health. Not those who were burning or frozen when it happened
void Night::getUp(World& w, Foes& foes) {
    static constexpr float kLies = 2;
    for (u8 id = kMaxPlayers; id < kMaxActors; ++id) {
        Actor& a = w.actors[id];
        if (!a.used || a.core.alive) continue;
        if (!a.stays && !a.raised && !a.core.fell) {
            FoePower p = a.power;
            p.health *= w.gd.night.twists.risenHealth;
            foes.rise(w, {a.foe, a.core.pos, kLies, p, false, Element::None, true});
        }
        a.stays = true;
    }
}

// A free one, not right next to a wizard
vec2 Night::grave(const World& w, const Foes& foes) {
    std::vector<vec2> good;
    vec2 best = w.arena.graves[0];
    float furthest = -1;
    for (vec2 g : w.arena.graves) {
        if (std::any_of(foes.rising.begin(), foes.rising.end(), [&](const Foes::Rising& r) { return glm::length(r.pos - g) < 1; })) continue;
        float d = 1000;
        for (u8 i = 0; i < kMaxPlayers; ++i)
            if (const Actor& a = w.actors[i]; a.used && a.core.alive) d = std::min(d, glm::length(a.core.pos - g));
        if (d > furthest) furthest = d, best = g;
        if (d > 7 && d < 26) good.push_back(g);
    }
    return good.empty() ? best : good[m_rng() % good.size()];
}

void Night::step(World& w, Foes& foes) {
    if (m_twist == Twist::Restless) getUp(w, foes);
    if (m_twist == Twist::Stars) stars(w);
    if ((m_next -= kDt) > 0 || m_waiting.empty()) return;
    if (foes.room(w) <= 0 || Foes::up(w) + int(foes.rising.size()) >= m_atOnce) return;
    const Next n = m_waiting.back();
    m_waiting.pop_back();
    Foes::Rising r{n.kind, n.kind == Foe::Lich ? w.arena.altar : grave(w, foes), w.gd.night.rise * (n.kind == Foe::Lich ? 1.6f : 1.f), m_power};
    if (n.kind == Foe::Lich) r.power.health *= m_lich;
    if (n.champion) Foes::makeChampion(w.gd, r, m_rng);
    foes.rise(w, r);
    m_next = m_between;
}

} // namespace wz
