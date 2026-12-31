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

// Whether an element ends what another one has left standing or burning: the same as on wizards, where Water and Cold put out flames and Fire dries and warms.
bool putsOut(Element spray, Element what);
int putsOut(const ElementSet& spray, const ElementSet& what); // how many elements of the spray do so to any of these

// The elements that a Shield on oneself is against, one bit per element. Life is no part of it, that is a heal shield.
constexpr u16 kWardTwice = 1u << 15; // the same element twice: nearly nothing of it gets through
u16 wardMask(const ElementSet& spell);
enum class Guard : u8 { None, Half, Full };
Guard guardOf(u16 ward, Element against);

// Order-independent comparison.
bool sameElements(const ElementSet& a, const ElementSet& b);

} // namespace wz
