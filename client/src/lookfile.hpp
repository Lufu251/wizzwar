// The chosen look in settings.json.
#pragma once
#include "json_util.hpp"
#include "looks.hpp"
#include <algorithm>
#include <optional>

namespace wz {

// Nothing if there is none, as in files of older versions, or if it makes no sense
inline std::optional<WizardLook> readLook(const json& settings) {
    const json p = settings.is_object() ? settings.value("look", json()) : json();
    if (!p.is_object()) return {};
    try {
        auto part = [&](const char* key, int n) { return std::clamp(wholeNumber(p.at(key)), 0, n - 1); };
        return WizardLook{part("hat", kHats), part("emblem", kEmblems), part("robe", kRobes), part("staff", kStaffs)};
    } catch (const std::exception&) {
        return {};
    }
}
inline json writeLook(const WizardLook& l) { return {{"hat", l.hat}, {"emblem", l.emblem}, {"robe", l.robe}, {"staff", l.staff}}; }

} // namespace wz
