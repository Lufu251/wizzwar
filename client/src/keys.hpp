// What a player can do, and the keys for it. No window library, so the tests can check it.
#pragma once
#include <array>
#include <string>
#include <utility>

namespace wz {

enum class Action {
    Water, Life, Shield, Cold, Lightning, Arcane, Earth, Fire, // same order as Element
    Move, Cast, AreaModifier, SelfCast, Magick, Clear, Scoreboard, Ping, Emote, Count
};
constexpr int kActionCount = int(Action::Count);

struct Binding {
    bool mouse = false;
    int code = 0; // SDL scancode or SDL mouse button. 0 = unbound
    bool operator==(const Binding&) const = default;
};
using Bindings = std::array<Binding, kActionCount>;

// The settings are older than some action, and the player already uses its key for something else: that one stays as it is, and the new action gets no key
inline void avoidClashes(Bindings& keys, const std::array<bool, kActionCount>& stored) {
    for (size_t i = 0; i < keys.size(); ++i)
        for (size_t k = 0; k < keys.size(); ++k)
            if (k != i && !stored[i] && keys[i].code && keys[k] == keys[i]) {
                keys[i] = {};
                break;
            }
}

// For the small signs of the HUD
inline std::string shortKey(std::string s) {
    for (const auto& [from, to] : {std::pair{"Left mouse", "LMB"}, {"Right mouse", "RMB"}, {"Middle mouse", "MMB"}, {"Mouse ", "M"}, {"Keypad ", "Num "}, {"Left ", "L "}, {"Right ", "R "}, {"Backspace", "Back"}, {"CapsLock", "Caps"}, {"PageUp", "PgUp"}, {"PageDown", "PgDn"}, {"Delete", "Del"}, {"Insert", "Ins"}, {"Return", "Enter"}})
        if (s.starts_with(from)) {
            s.replace(0, std::string(from).size(), to);
            break;
        }
    return s;
}

} // namespace wz
