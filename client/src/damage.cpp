#include "damage.hpp"
#include "elements.hpp"

namespace wz {

// The colour that stands for a mix: whatever hurts most
static Element strongest(const ElementSet& s) {
    using enum Element;
    for (Element e : {Arcane, Lightning, Fire, Ice, Cold, Steam, Earth, Water, Life, Shield})
        if (s.has(e)) return e;
    return None;
}

void DamageLog::onEvent(const GameEvent& e, u8 me, bool burning, bool outside) {
    if (e.actor != me) return;
    if (e.type == EventType::Respawn) return clear();
    auto add = [&](Blow b) {
        for (Blow& o : m_blows)
            if (o.by == b.by && o.way == b.way && o.age < 2 && sameElements(o.elems, b.elems)) {
                o.amount += b.amount;
                o.age = 0;
                return;
            }
        m_blows.push_back(b);
        if (m_blows.size() > 24) m_blows.erase(m_blows.begin());
    };
    if (e.type == EventType::Hit) {
        const float amount = float(e.value) / 10;
        m_told += amount;
        const bool flames = e.elems.n == 1 && e.elems.has(Element::Fire) && glm::length(e.pos2) < 0.01f; // the last flicker
        const vec2 from = glm::length(e.pos2) > 0.01f ? -glm::normalize(e.pos2) : vec2(0);
        add({e.other, flames ? Blow::Way::Burning : Blow::Way::Spell, e.elems, amount, from, 0});
        // What we do to ourselves comes from nowhere, but our own beam may come back from somewhere
        if (from == vec2(0) || (e.other == me && !(e.flags & HitSustained) && e.a <= 0)) return;
        const float angle = angleOf(from);
        for (Arc& a : m_arcs)
            if (std::abs(wrapAngle(a.angle - angle)) < 0.45f && a.age < 0.6f) {
                a.amount += amount;
                a.angle = angle;
                a.element = strongest(e.elems);
                a.age = 0;
                return;
            }
        m_arcs.push_back({angle, amount, strongest(e.elems), 0});
        if (m_arcs.size() > 8) m_arcs.erase(m_arcs.begin());
    } else if (e.type == EventType::Damage) {
        const float rest = float(e.value) / 10 - m_told;
        m_told = 0;
        if (rest < 0.3f || (!burning && !outside)) return;
        ElementSet fire;
        fire.add(Element::Fire);
        if (outside) add({kNoActor, Blow::Way::Circle, {}, rest, {0, 0}, 0});
        else add({e.other, Blow::Way::Burning, fire, rest, {0, 0}, 0});
    }
}

void DamageLog::update(float dt) {
    for (Blow& b : m_blows) b.age += dt;
    for (Arc& a : m_arcs) a.age += dt;
    std::erase_if(m_blows, [](const Blow& b) { return b.age > kStory; });
    std::erase_if(m_arcs, [](const Arc& a) { return a.age > kArcStays; });
}

std::vector<Blow> DamageLog::story(size_t most) const {
    std::vector<Blow> v;
    for (auto it = m_blows.rbegin(); it != m_blows.rend(); ++it) {
        auto same = std::find_if(v.begin(), v.end(), [&](const Blow& o) { return o.by == it->by && o.way == it->way && sameElements(o.elems, it->elems); });
        if (same == v.end()) v.push_back(*it);
        else same->amount += it->amount, same->age = std::min(same->age, it->age);
    }
    std::stable_sort(v.begin(), v.end(), [](const Blow& a, const Blow& b) { return a.age < b.age; });
    if (v.size() > most) v.resize(most);
    return v;
}

static const char* tipFor(const SpellName& s, bool frozen, bool wet) {
    using enum Element;
    if (s.way == Way::Magick)
        switch (s.magick) {
        case Magick::MeteorStorm: return "The rocks fall inside the circle on the ground only. Run out of it at once.";
        case Magick::FrostNova: return "It only freezes the wet, close to the caster. Dry yourself with {fire}, or put {shield} {cold} on yourself.";
        case Magick::Thunderbolt: return "It strikes a moment after it is cast. Leave the mark on the ground, and dry yourself with {fire}.";
        case Magick::Blizzard: return "It freezes whoever is wet and stays in it. Leave the storm, or use {shield} {cold} on yourself.";
        case Magick::Vortex: return "It pulls you in and bursts at the end. Walk outwards as soon as it appears.";
        case Magick::Earthquake: return "It throws everyone around the caster. Keep away from edges when somebody comes close.";
        default: return "Magicks can be seen coming: look at the elements above their heads.";
        }
    if (s.elems.has(Shield)) {
        const StructureKind k = shieldStructure(s.elems);
        if (k == StructureKind::Mine) return "Mines lie on the ground. Walk around them, or set them off with a spray, or a spell cast around you: {self}.";
        if (k == StructureKind::StormWall) return "Storm walls hurt whoever stands in them. Go around, or put them out: {water} ends Fire and Lightning, {fire} ends Cold and Water.";
        return "Every piece of a wall with other elements bursts when it breaks or its time is up. Do not stand close to them.";
    }
    if (frozen) return "A frozen wizard is an easy target. When ice grows on you, {fire} on yourself stops it.";
    if (s.way == Way::Self) return "Bursts reach only a few steps. Keep your distance, and hit from further away.";
    switch (forwardForm(s.elems)) {
    case Form::Projectile: return s.elems.has(Earth) ? "Rocks fly straight. Step aside or raise a wall: {shield} {earth}." : "Ice shards spread out. A wall stops them: {shield} {earth}.";
    case Form::Beam: return "A barrier sends beams back to where they came from: {shield} and {cast}.";
    case Form::Lightning: return wet ? "Lightning hurts much more while you are wet. Dry yourself with {fire}." : "Lightning cannot pass a wall: {shield} {earth}. {shield} {lightning} on yourself also helps.";
    case Form::Spray: return "A barrier stops sprays: {shield} and {cast}. They do not reach far either: step back.";
    default: return "";
    }
}

DeathStory deathStory(const GameEvent& e, u8 me, const std::function<std::string(u8)>& name, bool frozen, bool wet) {
    DeathStory r;
    const SpellName spell = unpackCause(e.value, e.elems);
    const std::string title = spellTitle(spell), with = title.empty() ? "" : " with " + title;
    const bool other = e.other != kNoActor && e.other != me;
    r.own = !other;
    if (other) r.who = name(e.other);
    if (e.flags & DeathFell) {
        r.how = other ? "pushed you over the edge" + with : "You fell over the edge";
        r.tip = other ? "Rocks, water and quakes throw you. Fight with your back to something solid." : "The dark ground is a hole. Barriers and walls cannot carry you either.";
    } else if (e.flags & DeathOutside) {
        r.how = other ? "hurt you" + with + ", the circle did the rest" : "The shrinking circle got you";
        r.tip = "Outside of the circle you lose health all the time, and more and more. Go to the middle early.";
    } else if (e.flags & DeathBomb && !(e.flags & DeathOwn)) {
        r.how = other ? "blew up beside you" : "A fallen champion blew up beside you";
        r.tip = "Champions burst a moment after they fall. Run out of the ring on the ground.";
    } else if (!other && spell.known && !(e.flags & (DeathOwn | DeathReflected | DeathBurned))) { // of nobody: they belong to the night
        const bool star = spell.way == Way::Magick, ground = spell.way == Way::Self; // what a champion has left behind
        r.how = star ? "A falling star hit you" : ground ? "You stood where a champion fell" : title.empty() ? "You stepped on a mine" : "You stepped on a " + title;
        r.tip = star ? "The circles on the ground show where they fall. Lure the dead into them." : ground ? "The ground stays dangerous for a few seconds. Walk around it." : tipFor(spell, frozen, wet);
    } else if (!other) {
        r.how = e.flags & DeathReflected ? "Your own beam came back" : e.flags & DeathBurned ? (e.flags & DeathOwn ? "You burned in your own fire" : "You burned to death") : title.empty() ? "You defeated yourself" : "Your own " + title + " hit you";
        r.tip = e.flags & DeathReflected ? "Barriers glow golden. Let go of {cast} before your beam touches one." : e.flags & DeathBurned ? "{water} on yourself puts out the flames." : "Many spells hit their caster too. Keep some distance to where they land.";
    } else if (e.flags & DeathOwn) {
        r.how = "hurt you" + with + ", your own spell did the rest";
        r.tip = "When you are nearly down, heal first: {life} on yourself with {self}.";
    } else if (e.flags & DeathReflected) {
        r.how = "sent a beam at you with a barrier";
        r.tip = "Beams bounce off golden barriers. Do not stand where they point.";
    } else if (e.flags & DeathBurned) {
        r.how = title.empty() ? "burned you down" : "burned you down" + with;
        r.tip = "Flames go on after the hit. {water} on yourself puts them out.";
    } else {
        r.how = "defeated you" + with;
        r.tip = spell.known ? tipFor(spell, frozen, wet) : "";
    }
    return r;
}

} // namespace wz
