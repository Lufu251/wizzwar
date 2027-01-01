// Decides which music fits what is happening. No sound and no rendering, so the tests can run it.
#pragma once
#include "music.hpp"
#include "net/session.hpp"

namespace wz {

class Conductor {
public:
    struct Stage { // the goals of the running match
        Mode mode = Mode::TeamDeathmatch;
        int goal = 0;          // kills, score or rounds to win
        float safeRadius = 0;  // of the whole map, Last Wizard Standing
        int best = 0;          // most rounds won by one wizard, Last Wizard Standing
        bool proud = false;    // The Long Night: it went further than ever before
        int match = 0;         // which match this is: a new one starts quietly
        u8 slot = 0, team = 0; // us
        bool watching = false; // we are on no side: whoever wins, it is a good end
    };
    struct Choice {
        Tune mood = Tune::Silent;
        int level = 0; // 0 quiet, 1 the fight is on, 2 it is about to be decided
        bool operator==(const Choice&) const = default;
    };

    Choice menu(); // also the lobby
    Choice match(const WorldView& v, const Stage& s);
    static Stage stage(const Session& s);

    // Whether this moment decides the match; "won" also for a draw
    static bool decided(const WorldView& v, const Stage& s);
    static bool won(const WorldView& v, const Stage& s);

private:
    int tension(const WorldView& v, const Stage& s) const;
    int m_match = -1, m_round = 0, m_level = 0;
    bool m_boss = false;  // the Lich has come
    int m_started = 0;    // wizards at the beginning of the round
    float m_longest = 0;  // the most time that was left
};

} // namespace wz
