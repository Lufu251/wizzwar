#include "mixture.hpp"
#include "stats.hpp"
#include <format>

namespace wz {

using enum Element;

static float damageOf(const ElementSet& s, const GameData& gd, float scale) {
    float d = 0;
    for (int i = 0; i < kElementCount; ++i) d += gd.elements[size_t(i)].damage * gd.stack(s.count(Element(i)));
    return d * scale;
}
static float healOf(const ElementSet& s, const GameData& gd, float scale = 1) { return gd.elements[size_t(Life)].heal * gd.stack(s.count(Life)) * scale; }

static std::string number(float v) { return std::format("{:.0f}", std::round(v)); }
static std::string metres(float v) { return std::format("{:.0f} m", std::round(v)); }

// What the elements leave on whoever is hit
static void addEffects(Outcome& o, const ElementSet& s, const GameData& gd) {
    if (s.has(Fire)) o.facts.push_back(std::format("Burns: {} more in {:.0f} s", number(gd.burning.dps * gd.burning.duration), gd.burning.duration));
    if (s.has(Water) || s.has(Steam)) o.facts.push_back("Makes wet: lightning hurts more, cold can freeze");
    if (s.has(Cold)) o.facts.push_back(o.sustained ? std::format("Chills. The wet freeze after {:.1f} s of it", gd.frozen.buildUp) : "Chills. The wet freeze at the second hit");
    else if (s.has(Ice)) o.facts.push_back("Chills for a moment");
}
static void addNumbers(Outcome& o) {
    const char* per = o.sustained ? " per second" : "";
    std::vector<std::string> v;
    if (o.damage >= 0.5f) v.push_back(o.damageMost > o.damage + 0.5f ? std::format("{} to {} damage{}", number(o.damage), number(o.damageMost), per) : std::format("{} damage{}", number(o.damage), per));
    if (o.healing >= 0.5f) v.push_back(std::format("Heals {}{}", number(o.healing), per));
    o.facts.insert(o.facts.begin(), v.begin(), v.end());
    if (o.facts.size() > 5) o.facts.resize(5); // the rest can be found out in a training
}

static Outcome shield(const ElementSet& s, const GameData& gd, bool circle = false) {
    Outcome o;
    const ElementSet rest = withoutShield(s);
    const StructureKind kind = shieldStructure(s);
    const auto& d = gd.structure(kind);
    SpellName n{Way::Forward, Magick::None, s, true};
    o.name = spellTitle(n);
    o.circle = circle;
    const char* where = circle ? "All around you" : "Half around you";
    switch (kind) {
    case StructureKind::Barrier:
        o.shape = SpellShape::Barrier;
        o.facts = {"Sends beams back and stops sprays", std::format("{}, {:.0f} s", where, d.duration), "Rocks, ice, lightning and wizards pass"};
        break;
    case StructureKind::SolidWall: {
        o.shape = SpellShape::Wall;
        o.facts = {"Stops wizards and every spell", std::format("{}, {:.0f} s", where, d.duration), s.has(Earth) ? "Only rocks need long. Water breaks it at once" : "Fire breaks it soon, Water and Cold do nothing"};
        if (const ElementSet extra = wallExtras(s); !extra.empty()) {
            o.damage = o.damageMost = damageOf(extra, gd, d.damageScale);
            o.healing = healOf(extra, gd, gd.breaking.healScale);
            o.facts.push_back(std::format("Every piece bursts when it breaks or ends: {:.1f} m, you too", gd.breaking.radius));
        }
        break;
    }
    case StructureKind::StormWall:
        o.shape = SpellShape::StormWall;
        o.sustained = true;
        o.damage = o.damageMost = damageOf(rest, gd, d.damageScale);
        o.facts = {std::format("{}, {:.0f} s. One can walk through it", where, d.duration)};
        addEffects(o, rest, gd);
        break;
    default: {
        o.shape = SpellShape::Mines;
        const auto& type = gd.mineType(s);
        ElementSet harm;
        for (int i = 0; i < rest.n; ++i)
            if (rest.e[size_t(i)] != Life) harm.add(rest.e[size_t(i)]);
        o.damage = o.damageMost = damageOf(harm, gd, type.damageScale);
        o.healing = healOf(s, gd, gd.mines.healScale);
        o.name += "s";
        o.facts = {std::format("{} mines, {:.0f} s", gd.mines.count, d.duration), where};
        if (type.fieldDuration > 0) o.facts.push_back(std::format("The ground stays dangerous for {:.0f} s", type.fieldDuration));
        if (type.freezes) o.facts.push_back("Freezes, wet or not");
        if (type.knockback > 0) o.facts.push_back("Throws everyone away");
        if (type.bolts > 0) o.facts.push_back(std::format("Strikes up to {} wizards, you too", type.bolts));
        if (s.has(Life)) o.facts.push_back(harm.empty() ? "Each heals everyone close by, enemies too" : "Heals and harms everyone, you too");
    }
    }
    addNumbers(o);
    return o;
}

Outcome castForward(const ElementSet& s, const GameData& gd) {
    Outcome o;
    if (s.empty()) return o;
    if (s.has(Shield)) return shield(s, gd);
    o.name = spellTitle({Way::Forward, Magick::None, s, true});
    switch (forwardForm(s)) {
    case Form::Projectile:
        if (s.has(Earth)) {
            o.shape = SpellShape::Rock;
            o.damage = damageOf(s, gd, gd.rock.damageScaleMin);
            o.damageMost = damageOf(s, gd, gd.rock.damageScaleMax);
            o.healing = healOf(s, gd);
            o.facts = {std::format("Hold to charge, up to {:.1f} s: harder and faster", gd.rock.chargeTime)};
            if (s.count(Earth) < s.n) o.facts.push_back("The other elements burst where it lands, on you too");
        } else {
            o.shape = SpellShape::Shards;
            const int count = gd.shardCount(s.count(Ice));
            ElementSet extra;
            for (int i = 0; i < s.n; ++i)
                if (s.e[size_t(i)] != Ice) extra.add(s.e[size_t(i)]);
            const float each = gd.elements[size_t(Ice)].damage + damageOf(extra, gd, gd.shardShare(s.count(Ice)));
            o.damage = each * gd.shards.damageScaleMin * float(count);
            o.damageMost = each * gd.shards.damageScaleMax * float(count);
            o.healing = healOf(s, gd);
            o.facts = {std::format("If all {} shards hit", count), gd.shards.structureScale > 0 ? "Hold to charge: less spread, further" : "Hold to charge: less spread. Walls stop them"};
        }
        break;
    case Form::Beam:
        o.shape = SpellShape::Beam;
        o.sustained = true;
        o.damage = o.damageMost = damageOf(s, gd, gd.beam.damageScale);
        o.healing = healOf(s, gd, gd.beam.healScale);
        o.facts = {std::format("Hold it, up to {:.1f} s. Reaches {}", gd.beam.maxDuration, metres(gd.beam.range)), "Barriers send it back"};
        break;
    case Form::Lightning:
        o.shape = SpellShape::Lightning;
        o.damage = o.damageMost = damageOf(s, gd, gd.lightning.damageScale);
        o.facts = {std::format("Hits up to {} wizards, friends too", gd.lightning.maxTargets), std::format("Always hits, up to {}", metres(gd.lightning.range))};
        break;
    case Form::Spray:
        o.shape = SpellShape::Spray;
        o.sustained = true;
        o.damage = o.damageMost = damageOf(s, gd, gd.spray.damageScale);
        o.facts = {std::format("Hold it, up to {:.0f} s. Reaches {}", gd.spray.maxDuration, metres(gd.sprayRange(s)))};
        o.facts.push_back("Barriers stop it. Sets off mines of others");
        if (s.has(Water)) o.facts.push_back("Pushes away");
        break;
    default: break;
    }
    addEffects(o, s, gd);
    addNumbers(o);
    return o;
}

static Outcome burst(const ElementSet& s, const GameData& gd) {
    Outcome o;
    o.shape = SpellShape::Burst;
    o.name = "Burst";
    o.damage = damageOf(s, gd, gd.area.damageScale * 0.5f); // half at the rim
    o.damageMost = damageOf(s, gd, gd.area.damageScale);
    o.facts = {std::format("Everyone up to {:.1f} m away, not you", gd.area.radius)};
    addEffects(o, s, gd);
    if (s.has(Water) || s.has(Earth)) o.facts.push_back("Throws them away");
    addNumbers(o);
    return o;
}

Outcome castOnSelf(const ElementSet& s, const GameData& gd) {
    Outcome o;
    if (s.empty()) return o;
    if (s.has(Shield)) {
        const ElementSet rest = withoutShield(s);
        if (rest.empty()) return shield(s, gd, true);
        o.shape = SpellShape::Shield;
        ElementSet against;
        for (int i = 0; i < rest.n; ++i)
            if (rest.e[size_t(i)] != Life && !against.has(rest.e[size_t(i)])) against.add(rest.e[size_t(i)]);
        if (rest.has(Life)) {
            o.name = "Healing shield";
            o.sustained = true;
            o.healing = healOf(s, gd, gd.ward.healPerSecondScale);
            o.facts = {std::format("For {:.0f} s", gd.ward.healDuration)};
        }
        if (!against.empty()) {
            if (o.name.empty()) o.name = "Resistance";
            const u16 ward = wardMask(rest);
            for (Guard g : {Guard::Full, Guard::Half}) {
                std::string names;
                for (int i = 0; i < kElementCount; ++i)
                    if (guardOf(ward, Element(i)) == g) names += (names.empty() ? "" : ", ") + std::string(elementName(Element(i)));
                if (!names.empty()) o.facts.push_back(std::format("{:.0f} % less damage: {}", (g == Guard::Full ? gd.ward.resistanceTwice : gd.ward.resistance) * 100, names));
            }
            o.facts.push_back(std::format("None of their effects, for {:.0f} s", gd.ward.resistanceDuration));
        }
        addNumbers(o);
        return o;
    }
    // Everything else bursts around the caster, but Life is for them alone
    ElementSet rest;
    for (int i = 0; i < s.n; ++i)
        if (s.e[size_t(i)] != Life) rest.add(s.e[size_t(i)]);
    if (!rest.empty()) o = burst(rest, gd);
    o.shape = s.has(Life) ? SpellShape::Self : SpellShape::Burst;
    if (s.has(Life)) o.name = "Heal yourself";
    std::vector<std::string> own;
    if (s.has(Life)) {
        o.healing = healOf(s, gd);
        own.push_back(std::format("Heals {}, only you", number(o.healing)));
    }
    if (s.has(Water) || s.has(Cold)) own.push_back("Puts out your flames");
    if (s.has(Fire)) own.push_back("Dries and warms you");
    o.facts.insert(o.facts.begin(), own.begin(), own.end());
    if (o.facts.size() > 5) o.facts.resize(5);
    return o;
}

const char* magickText(Magick m) {
    static constexpr const char* n[] = {
        "jump towards the cursor",
        "run faster for a few seconds",
        "burning rocks rain down at the cursor, on you too",
        "freezes the wet around you, and chills everyone else",
        "trade places with the wizard at the cursor",
        "after a moment, lightning strikes the cursor. Worst for the wet. You too",
        "a cold storm that chills. The wet freeze if they stay in it. You too",
        "makes everyone in it wet and puts out fire",
        "pulls everyone to its middle, then bursts. You too",
        "throws everyone far away and breaks all walls, even from behind cover",
        "heals you and your friends inside. Nothing throws or freezes you there",
        "ends all walls, mines, storms and effects around you, good and bad",
    };
    static_assert(std::size(n) == size_t(kMagickCount));
    return int(m) < kMagickCount ? n[size_t(m)] : "";
}

std::vector<std::string> magickFacts(Magick m, const GameData& gd) {
    if (int(m) >= kMagickCount) return {};
    std::vector<std::string> v = {std::format("Every {:.0f} s", gd.magickCooldown[size_t(m)])};
    if (const float r = gd.magickRange(m); r > 0) v.push_back("Reaches " + metres(r));
    const ElementSet& e = gd.magickElements[size_t(m)];
    switch (m) {
    case Magick::Haste: v.push_back(std::format("Lasts {:.0f} s", gd.haste.duration)); break;
    case Magick::MeteorStorm: v.push_back(std::format("Lasts {:.0f} s", gd.meteor.duration)); break;
    case Magick::FrostNova: v.push_back(std::format("Radius {}", metres(gd.nova.radius))); v.push_back(number(damageOf(e, gd, gd.nova.damageScale)) + " damage"); break;
    case Magick::Thunderbolt: v.push_back(number(damageOf(e, gd, gd.thunderbolt.damageScale)) + " damage"); break;
    case Magick::Blizzard: v.push_back(std::format("Lasts {:.0f} s", gd.blizzard.duration)); break;
    case Magick::Rain: v.push_back(std::format("Lasts {:.0f} s", gd.rain.duration)); break;
    case Magick::Vortex: v.push_back(number(damageOf(e, gd, gd.vortex.damageScale)) + " damage"); break;
    case Magick::Earthquake: v.push_back(std::format("Radius {}", metres(gd.earthquake.radius))); break;
    case Magick::Sanctuary: v.push_back(std::format("Lasts {:.0f} s", gd.sanctuary.duration)); break;
    case Magick::Nullify: v.push_back(std::format("Radius {}", metres(gd.nullify.radius))); break;
    default: break;
    }
    return v;
}

std::vector<Magick> magicksWith(const ElementSet& s, const GameData& gd) {
    std::vector<Magick> v;
    for (int i = 0; i < kMagickCount; ++i) {
        const ElementSet& e = gd.magickElements[size_t(i)];
        bool all = true;
        for (int k = 0; k < s.n; ++k) all &= s.count(s.e[size_t(k)]) <= e.count(s.e[size_t(k)]);
        if (all) v.push_back(Magick(i));
    }
    return v;
}

} // namespace wz
