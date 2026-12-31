#include "elements.hpp"
#include <algorithm>

namespace wz {

static constexpr const char* kNames[kElementCount] = {"water", "life",   "shield", "cold",  "lightning",
                                                      "arcane", "earth", "fire",   "steam", "ice"};

const char* elementName(Element e) { return int(e) < kElementCount ? kNames[int(e)] : "none"; }

Element elementFromName(std::string_view name) {
    for (int i = 0; i < kElementCount; ++i)
        if (name == kNames[i]) return Element(i);
    return Element::None;
}

struct MagickNames { const char *key, *name; };
static constexpr MagickNames kMagicks[] = {{"teleport", "Teleport"}, {"haste", "Haste"}, {"meteorStorm", "Meteor Storm"}, {"frostNova", "Frost Nova"},
                                           {"swap", "Swap"}, {"thunderbolt", "Thunderbolt"}, {"blizzard", "Blizzard"}, {"rain", "Rain"},
                                           {"vortex", "Vortex"}, {"earthquake", "Earthquake"}, {"sanctuary", "Sanctuary"}, {"nullify", "Nullify"}};
static_assert(std::size(kMagicks) == size_t(kMagickCount));

const char* magickName(Magick m) { return int(m) < kMagickCount ? kMagicks[int(m)].name : ""; }
const char* magickKey(Magick m) { return int(m) < kMagickCount ? kMagicks[int(m)].key : ""; }
Magick magickFromKey(std::string_view key) {
    for (int i = 0; i < kMagickCount; ++i)
        if (key == kMagicks[i].key) return Magick(i);
    return Magick::None;
}

static bool isPair(Element a, Element b, Element x, Element y) { return (a == x && b == y) || (a == y && b == x); }

bool areOpposites(Element a, Element b) {
    using enum Element;
    return isPair(a, b, Water, Lightning) || isPair(a, b, Earth, Lightning) || isPair(a, b, Life, Arcane) ||
           isPair(a, b, Cold, Fire) || (a == Shield && b == Shield);
}

static Element merged(Element a, Element b) {
    using enum Element;
    if (isPair(a, b, Water, Fire)) return Steam;
    if (isPair(a, b, Water, Cold)) return Ice;
    return None;
}

bool pushElement(ElementSet& q, Element e) {
    if (int(e) >= kBasicElementCount) return false; // Steam and Ice only come from merging
    // Newest first, so a wrong key press can be undone with its opposite.
    for (int i = q.n - 1; i >= 0; --i)
        if (areOpposites(q.e[i], e)) {
            q.removeAt(i);
            return true;
        }
    for (int i = q.n - 1; i >= 0; --i)
        if (Element m = merged(q.e[i], e); m != Element::None) {
            q.e[i] = m;
            return true;
        }
    if (q.n >= kQueueSize) return false;
    q.add(e);
    return true;
}

Form forwardForm(const ElementSet& s) {
    using enum Element;
    if (s.empty()) return Form::None;
    if (s.has(Shield)) return Form::Barrier;
    if (s.has(Earth) || s.has(Ice)) return Form::Projectile;
    if (s.has(Arcane) || s.has(Life)) return Form::Beam;
    if (s.has(Lightning)) return Form::Lightning;
    return Form::Spray;
}

StructureKind shieldStructure(const ElementSet& s) {
    using enum Element;
    if (s.has(Earth) || s.has(Ice)) return StructureKind::SolidWall;
    if (s.has(Arcane) || s.has(Life)) return StructureKind::Mine;
    if (withoutShield(s).empty()) return StructureKind::Barrier;
    return StructureKind::StormWall;
}

Element mineElement(const ElementSet& s) {
    using enum Element;
    for (int i = 0; i < s.n; ++i)
        if (s.e[i] != Shield && s.e[i] != Arcane && s.e[i] != Life) return s.e[i];
    return s.has(Life) ? Life : Arcane;
}

ElementSet withoutShield(const ElementSet& s) {
    ElementSet r;
    for (int i = 0; i < s.n; ++i)
        if (s.e[i] != Element::Shield) r.add(s.e[i]);
    return r;
}

ElementSet wallExtras(const ElementSet& s) {
    ElementSet r;
    for (int i = 0; i < s.n; ++i)
        if (s.e[i] != Element::Shield && s.e[i] != Element::Earth && s.e[i] != Element::Ice) r.add(s.e[i]);
    return r;
}

bool sameElements(const ElementSet& a, const ElementSet& b) {
    if (a.n != b.n) return false;
    auto x = a.e, y = b.e;
    std::sort(x.begin(), x.end());
    std::sort(y.begin(), y.end());
    return x == y;
}

} // namespace wz
