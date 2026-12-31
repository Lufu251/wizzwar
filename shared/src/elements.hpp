// Pure rules for combining elements. No tuning values live here, only the rules themselves.
#pragma once
#include "types.hpp"
#include <string_view>

namespace wz {

const char* elementName(Element e);
Element elementFromName(std::string_view name);
const char* magickName(Magick m);
const char* magickKey(Magick m); // in data and settings files
Magick magickFromKey(std::string_view key);

bool areOpposites(Element a, Element b);

// Adds an element to the queue, applying cancels and merges.
// Returns false if nothing changed because the queue was full.
bool pushElement(ElementSet& queue, Element e);

// The highest-priority element decides what a forward cast looks like.
Form forwardForm(const ElementSet& s);

// Which structure a Shield cast makes, given what else is in the spell.
StructureKind shieldStructure(const ElementSet& s);

// What kind of mine a spell makes: its element next to Arcane or Life, or that one if there is no other.
Element mineElement(const ElementSet& s);

// The spell without its Shield elements.
ElementSet withoutShield(const ElementSet& s);
ElementSet wallExtras(const ElementSet& s); // what bursts out of a wall of Earth or Ice when it breaks: all that is neither

// Order-independent comparison.
bool sameElements(const ElementSet& a, const ElementSet& b);

} // namespace wz
