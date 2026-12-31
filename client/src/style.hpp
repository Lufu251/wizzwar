// How the interface looks: the only place for its colours, text sizes, distances and corners. No drawing code, so the tests can check it.
#pragma once
#include "types.hpp"
#include <algorithm>
#include <cmath>
#include <string>

namespace wz::look {

using Colour = u32; // like IM_COL32: red in the lowest byte, opacity in the highest
constexpr Colour rgba(int r, int g, int b, int a = 255) { return Colour(a) << 24 | Colour(b) << 16 | Colour(g) << 8 | Colour(r); }
constexpr Colour faded(Colour c, float a) { return (c & 0xffffffu) | Colour(float(c >> 24) * (a < 0 ? 0.f : a > 1 ? 1.f : a)) << 24; } // on top of the opacity it has
constexpr Colour mixed(Colour a, Colour b, float k) {
    k = k < 0 ? 0 : k > 1 ? 1 : k;
    Colour r = 0;
    for (int s = 0; s < 32; s += 8) r |= Colour(float(a >> s & 255) * (1 - k) + float(b >> s & 255) * k + 0.5f) << s;
    return r;
}

// ---- surfaces, from the darkest to the lightest
constexpr Colour night = rgba(9, 7, 20), ink = rgba(16, 11, 32), panel = rgba(24, 18, 46), card = rgba(38, 30, 68), raised = rgba(56, 45, 98), lit = rgba(80, 65, 136);
constexpr Colour plate = rgba(14, 10, 28, 232);   // behind everything that lies over the fight
constexpr Colour plateSoft = rgba(14, 10, 28, 205); // behind text that comes and goes
constexpr Colour line = rgba(112, 94, 176), lineSoft = rgba(84, 72, 130);

// ---- gold: what belongs to the player, what is chosen, what to press next
constexpr Colour gold = rgba(255, 212, 104), goldDeep = rgba(196, 146, 58), goldLit = rgba(255, 232, 165), onGold = rgba(38, 22, 6);

// ---- text
constexpr Colour white = rgba(255, 255, 255), bright = rgba(240, 236, 252), soft = rgba(205, 199, 228), quiet = rgba(174, 166, 206);

// ---- meaning
constexpr Colour good = rgba(126, 240, 148), warn = rgba(255, 196, 92), bad = rgba(255, 128, 112), strange = rgba(255, 150, 240);
constexpr Colour healthHigh = rgba(82, 208, 98), healthMiddle = rgba(240, 184, 58), healthLow = rgba(236, 72, 62), healthLost = rgba(255, 235, 215, 190);

// ---- text sizes at 1080p and an interface size of 100 %. Nothing is smaller than small
constexpr float small = 20, body = 22, strong = 26, heading = 30, number = 38, title = 46, huge = 84;

// ---- distances and corners
constexpr float gap = 10, inside = 14, margin = 22, corner = 12, cornerSmall = 8;

// The elements as symbols: the hue of the spell, light enough to be told apart on a dark tile
constexpr Colour element[kElementCount] = {
    rgba(92, 160, 255), rgba(116, 240, 122), rgba(255, 214, 92), rgba(188, 240, 255), rgba(176, 178, 255),
    rgba(240, 92, 196), rgba(212, 156, 98), rgba(255, 132, 52), rgba(214, 220, 232), rgba(70, 224, 230)};
constexpr Colour of(Element e) { return int(e) < kElementCount ? element[size_t(e)] : quiet; }

// ---- teams. Always shown together with a sign, a moon or a sun, for whoever cannot tell the colours apart
struct Team {
    const char* name;        // "Blue"
    Colour text, fill;       // on dark ground; as ground under white text
    glm::vec3 robe[2];       // linear, for wizards: the members of a team lie in between
    glm::vec3 mark;          // linear, brighter: circles on the ground
};
struct TeamColours { const char* name; Team team[2]; };
constexpr int kTeamColours = 3;
inline const TeamColours teamColours[kTeamColours] = {
    {"Blue and red",
     {{"Blue", rgba(138, 180, 255), rgba(38, 82, 214), {{0.04f, 0.16f, 1.0f}, {0.06f, 0.48f, 1.0f}}, {0.10f, 0.35f, 1.6f}},
      {"Red", rgba(255, 138, 124), rgba(196, 42, 38), {{1.0f, 0.04f, 0.05f}, {1.0f, 0.15f, 0.02f}}, {1.6f, 0.12f, 0.08f}}}},
    {"Blue and orange", // red-green colour blindness
     {{"Blue", rgba(138, 180, 255), rgba(28, 74, 200), {{0.02f, 0.10f, 0.90f}, {0.03f, 0.22f, 1.0f}}, {0.06f, 0.26f, 1.7f}},
      {"Orange", rgba(255, 190, 92), rgba(176, 88, 0), {{1.0f, 0.36f, 0.01f}, {1.0f, 0.50f, 0.04f}}, {1.7f, 0.66f, 0.04f}}}},
    {"Purple and yellow", // the largest difference in brightness, for whoever sees hardly any colours
     {{"Purple", rgba(208, 160, 255), rgba(112, 44, 190), {{0.20f, 0.01f, 0.62f}, {0.30f, 0.03f, 0.80f}}, {0.60f, 0.10f, 1.6f}},
      {"Yellow", rgba(250, 230, 96), rgba(132, 108, 0), {{1.0f, 0.74f, 0.03f}, {1.0f, 0.90f, 0.12f}}, {1.6f, 1.25f, 0.10f}}}},
};
inline int chosenTeamColours = 0; // from the settings. Only the main thread draws
// In a match we are always the first colour and the enemy the second one, whichever team we are in. -1 = no match: the teams have their own colours
inline int ownTeam = -1, ownSlot = -1;
inline int side(int t) { return ownTeam < 0 ? t & 1 : (t & 1) != ownTeam; }
inline const Team& team(int t) { return teamColours[size_t(glm::clamp(chosenTeamColours, 0, kTeamColours - 1))].team[side(t)]; }
inline std::string teamTitle(int t) { return ownTeam < 0 ? std::string(team(t).name) + " team" : side(t) ? "Enemy team" : "Your team"; } // the name of a colour would be wrong for one half of the players
inline int colourPlace(int slot) { return ownSlot < 0 ? slot : slot == ownSlot ? 0 : slot == 0 ? ownSlot : slot; } // everyone for themselves: we have the first colour, blue, and whoever it belongs to gets ours

// ---- how well something can be read: the contrast of the W3C, 1 to 21. 4.5 is enough for text, 3 for large text and symbols
inline float brightness(Colour c) {
    auto lin = [](u32 v) { const float x = float(v) / 255; return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c & 255) + 0.7152f * lin(c >> 8 & 255) + 0.0722f * lin(c >> 16 & 255);
}
inline Colour over(Colour top, Colour ground) { return mixed(ground | 0xff000000u, top | 0xff000000u, float(top >> 24) / 255); }
inline float contrast(Colour a, Colour b) {
    const float x = brightness(a), y = brightness(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}

} // namespace wz::look
