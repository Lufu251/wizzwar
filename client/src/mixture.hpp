// What a mix of elements does, in words and numbers from the rules: for the spellbook. No rendering, so the tests can compare it with the real thing.
#pragma once
#include "elements.hpp"
#include "gamedata.hpp"
#include <string>
#include <vector>

namespace wz {

enum class SpellShape : u8 { None, Rock, Shards, Beam, Lightning, Spray, Barrier, Wall, StormWall, Mines, Burst, Self, Shield, Magick };

struct Outcome {
    SpellShape shape = SpellShape::None;
    std::string name;
    std::vector<std::string> facts; // short lines, the most important one first
    float damage = 0, damageMost = 0; // to one wizard who is neither wet nor frozen. Per second if "sustained"
    float healing = 0;                // the same way
    bool sustained = false;
    bool circle = false; // a barrier all around instead of half around
};

Outcome castForward(const ElementSet& s, const GameData& gd);
Outcome castAround(const ElementSet& s, const GameData& gd);
Outcome castOnSelf(const ElementSet& s, const GameData& gd);

const char* magickText(Magick m); // one line for everyone who chooses. Starts with a small letter
std::vector<std::string> magickFacts(Magick m, const GameData& gd);

// What can still be reached by adding elements
std::vector<Magick> magicksWith(const ElementSet& s, const GameData& gd);

} // namespace wz
