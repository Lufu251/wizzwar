// The music: a small orchestra whose notes are made once, and a score that plays them live. Nothing in here is a recording,
// so there is no loop that could be heard. No sound device and no interface code, so the tests can run it.
#pragma once
#include "types.hpp"
#include <memory>

namespace wz {

enum class Tune { Silent, Calm, Match, Won, Lost, Night, Lich }; // Won and Lost are short endings, after them it is quiet
inline bool isFight(Tune t) { return t == Tune::Match || t == Tune::Night || t == Tune::Lich; }

class Music {
public:
    explicit Music(u32 seed = 1);
    ~Music();
    Music(const Music&) = delete;

    void prepare();     // makes the notes of all instruments. Takes a moment, so call it from a thread of its own
    bool ready() const; // nothing is played before that

    // What to play from now on. level: how tense a match is, 0..2. At night 0 is the pause between two waves. A new level begins with the next bar, an ending with the next beat.
    void play(Tune mood, int level = 0);

    // Adds "frames" stereo samples at 48 kHz to "out". Never allocates or waits, for the thread of the sound device.
    void render(float* out, u32 frames, float volume);

    size_t memory() const; // bytes used by the notes
    int voices() const;    // sounding right now

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace wz
