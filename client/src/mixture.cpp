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
static float healOf(const ElementSet& s, const GameData& gd, float scale) { return gd.elements[size_t(Life)].heal * gd.stack(s.count(Life)) * scale; }

static std::string number(float v) { return std::format("{:.0f}", std::round(v)); }
static std::string metres(float v) { return std::format("{:.0f} m", std::round(v)); }

// What the elements leave on whoever is hit
static void addEffects(Outcome& o, const ElementSet& s, const GameData& gd) {
    if (s.has(Fire)) o.facts.push_back(std::format("Burns: {} more in {:.0f} s", number(gd.burning.dps * gd.burning.duration), gd.burning.duration));
    if (s.has(Water) || s.has(Steam)) o.facts.push_back("Makes wet: lightning hurts more, cold freezes");
    if (s.has(Cold)) o.facts.push_back("Chills, and freezes the wet");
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

static Outcome shield(const ElementSet& s, const GameData& gd, bool ring) {
    Outcome o;
    const ElementSet rest = withoutShield(s);
    const StructureKind kind = shieldStructure(s);
    const auto& d = gd.structure(kind);
    SpellName n{Way::Forward, Magick::None, s, true};
    o.name = spellTitle(n);
    const char* where = ring ? "All around you" : "In front of you";
    switch (kind) {
    case StructureKind::Barrier:
        o.shape = SpellShape::Barrier;
        o.facts = {"Sends beams back, all else passes", std::format("{}, {:.0f} s", where, d.duration), "Outlasts any single beam"};
        break;
    case StructureKind::SolidWall: {
        o.shape = SpellShape::Wall;
        o.facts = {"Stops wizards and every spell", std::format("{}, {:.0f} s", where, d.duration), "Only rocks need long to break it"};
        ElementSet extra;
        for (int i = 0; i < rest.n; ++i)
            if (rest.e[size_t(i)] != Earth && rest.e[size_t(i)] != Ice) extra.add(rest.e[size_t(i)]);
        if (!extra.empty()) o.facts.push_back(damageOf(extra, gd, d.damageScale) >= 0.5f ? std::format("{} damage per second to whoever touches it", number(damageOf(extra, gd, d.damageScale))) : "Works on whoever touches it");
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
        o.facts = {std::format("{} mines, {:.0f} s", ring ? "A ring of" : std::to_string(gd.mines.count), d.duration)};
        if (type.fieldDuration > 0) o.facts.push_back(std::format("The ground stays dangerous for {:.0f} s", type.fieldDuration));
        if (type.freeze > 0) o.facts.push_back("Freezes, wet or not");
        if (type.knockback > 0) o.facts.push_back("Throws everyone away");
        if (type.bolts > 0) o.facts.push_back(std::format("Strikes up to {} wizards, you too", type.bolts));
        if (s.has(Life)) o.facts.push_back(harm.empty() ? "Heals whoever steps on one, enemies too" : "Heals and harms everyone, you too");
    }
    }
    addNumbers(o);
    return o;
}

Outcome castForward(const ElementSet& s, const GameData& gd) {
    Outcome o;
    if (s.empty()) return o;
    if (s.has(Shield)) return shield(s, gd, false);
    o.name = spellTitle({Way::Forward, Magick::None, s, true});
    switch (forwardForm(s)) {
    case Form::Projectile:
        if (s.has(Earth)) {
            o.shape = SpellShape::Rock;
            o.damage = damageOf(s, gd, gd.rock.damageScaleMin);
            o.damageMost = damageOf(s, gd, gd.rock.damageScaleMax);
            o.healing = healOf(s, gd, gd.rock.damageScaleMax);
            o.facts = {std::format("Hold to charge, up to {:.1f} s: harder and faster", gd.rock.chargeTime)};
            if (s.count(Earth) < s.n) o.facts.push_back("The other elements burst where it lands, on you too");
        } else {
            o.shape = SpellShape::Shards;
            const int count = gd.shards.count + gd.shards.countPerExtraIce * (s.count(Ice) - 1);
            ElementSet extra;
            for (int i = 0; i < s.n; ++i)
                if (s.e[size_t(i)] != Ice) extra.add(s.e[size_t(i)]);
            const float each = gd.elements[size_t(Ice)].damage + damageOf(extra, gd, gd.shards.extraElementScale);
            o.damage = each * gd.shards.damageScaleMin * float(count);
            o.damageMost = each * gd.shards.damageScaleMax * float(count);
            o.healing = healOf(s, gd, gd.shards.extraElementScale * gd.shards.damageScaleMax * float(count));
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
        o.facts = {std::format("Jumps to {} wizards, friends too", gd.lightning.maxTargets), std::format("Always hits, up to {}. Then {:.1f} s pause", metres(gd.lightning.range), gd.lightning.cooldown)};
        break;
    case Form::Spray:
        o.shape = SpellShape::Spray;
        o.sustained = true;
        o.damage = o.damageMost = damageOf(s, gd, gd.spray.damageScale);
        o.facts = {std::format("Hold it, up to {:.0f} s. Reaches {}", gd.spray.maxDuration, metres(gd.sprayRange(s)))};
        if (s.has(Water)) o.facts.push_back("Pushes away");
        break;
    default: break;
    }
    addEffects(o, s, gd);
    addNumbers(o);
    return o;
}

Outcome castAround(const ElementSet& s, const GameData& gd) {
    Outcome o;
    if (s.empty()) return o;
    if (s.has(Shield)) return shield(s, gd, true);
    o.shape = SpellShape::Burst;
    o.name = "Burst";
    o.damage = damageOf(s, gd, gd.area.damageScale * 0.5f); // half at the rim
    o.damageMost = damageOf(s, gd, gd.area.damageScale);
    o.healing = healOf(s, gd, gd.area.damageScale);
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
        o.shape = SpellShape::Shield;
        ElementSet against;
        for (int i = 0; i < rest.n; ++i)
            if (rest.e[size_t(i)] != Life && !against.has(rest.e[size_t(i)])) against.add(rest.e[size_t(i)]);
        if (rest.empty()) {
            o.name = "Ward";
            o.facts = {std::format("Takes the next {} damage", number(gd.ward.absorb)), std::format("For {:.0f} s", gd.ward.duration)};
        }
        if (rest.has(Life)) {
            o.name = "Healing shield";
            o.sustained = true;
            o.healing = healOf(s, gd, gd.ward.healPerSecondScale);
            o.facts = {std::format("For {:.0f} s", gd.ward.healDuration)};
        }
        if (!against.empty()) {
            if (o.name.empty()) o.name = "Resistance";
            std::string names;
            for (int i = 0; i < against.n; ++i) names += (i ? " and " : "") + std::string(elementName(against.e[size_t(i)]));
            o.facts.push_back(std::format("{:.0f} % less damage from {}", gd.ward.resistance * 100, names));
            o.facts.push_back(std::format("None of its effects, for {:.0f} s", gd.ward.resistanceDuration));
        }
        addNumbers(o);
        return o;
    }
    o.shape = SpellShape::Self;
    o.name = s.has(Life) ? "Heal yourself" : "On yourself";
    o.healing = healOf(s, gd, gd.self.healScale);
    o.damage = o.damageMost = damageOf(s, gd, gd.self.damageScale);
    if (s.has(Life)) o.facts.push_back("Weaker each time, until you have rested");
    if (s.has(Water) || s.has(Cold)) o.facts.push_back("Puts out flames");
    if (s.has(Fire)) o.facts.push_back("Dries you if you are wet, otherwise burns you");
    if (s.has(Water) || s.has(Steam)) o.facts.push_back("Makes you wet");
    if (s.count(Life) < s.n) o.facts.push_back("Yes, it hurts you");
    o.facts.push_back("A weak burst for whoever stands next to you");
    addNumbers(o);
    return o;
}

const char* magickText(Magick m) {
    static constexpr const char* n[] = {
        "jump towards the cursor",
        "run faster for a few seconds",
        "burning rocks rain down at the cursor, on you too",
        "freezes everyone around you",
        "trade places with the wizard at the cursor",
        "after a moment, lightning strikes the cursor. Worst for the wet. You too",
        "a cold storm that chills, and freezes the wet. You too",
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
