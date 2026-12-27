// What a wizard wears. Never its colour: that shows the team and the player, so the game decides on it.
#pragma once
#include "types.hpp"

namespace wz {

constexpr int kHats = 4, kEmblems = 8, kRobes = 4, kStaffs = 4;

struct WizardLook {
    int hat = 0, emblem = 0, robe = 0, staff = 0;
    bool operator==(const WizardLook&) const = default;
};

// In messages: 0 = nothing chosen, the place in the game decides. The rest is one number for all four parts.
constexpr u16 kLookCodes = kHats * kEmblems * kRobes * kStaffs;
constexpr bool validLook(u16 code) { return code <= kLookCodes; }
constexpr u16 packLook(const WizardLook& l) { return u16(1 + l.hat + kHats * (l.emblem + kEmblems * (l.robe + kRobes * l.staff))); }

// The first four and any four of one team differ in hat, emblem, robe and staff.
constexpr WizardLook lookOfPlace(int slot) {
    slot %= kMaxPlayers;
    return {(slot + slot / 4) % kHats, slot % kEmblems, (slot * 3 + slot / 4) % kRobes, slot % kStaffs};
}
constexpr WizardLook unpackLook(u16 code, int slot) {
    if (code == 0 || !validLook(code)) return lookOfPlace(slot);
    const int c = code - 1;
    return {c % kHats, c / kHats % kEmblems, c / (kHats * kEmblems) % kRobes, c / (kHats * kEmblems * kRobes)};
}

} // namespace wz
