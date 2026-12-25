// Which sound makes room when all places in the mix are taken. Apart from the sound device, so that it can be tested.
#pragma once
#include <vector>

namespace wz {

constexpr size_t kMaxVoices = 64;

struct Voice {
    const std::vector<float>* samples = nullptr;
    double pos = 0;
    float rate = 1, left = 0, right = 0; // target gains
    float curL = 0, curR = 0;
    int key = -1;         // >= 0: loop
    bool own = false;     // interface and feedback for the player: never gives way to anything in the world
    bool alive = true, refreshed = true;
    bool keeps() const { return own || key >= 0; }
    float weight() const { // how much of it is still to be heard: most sounds fade out towards their end
        float n = samples ? float(samples->size()) : 0.f;
        return n > 0 ? (left + right) * (1 - float(pos) / n) : 0.f;
    }
};

// Adds a voice. When all places are taken, the one that would be missed least gives way. false: that is the new one itself
inline bool addVoice(std::vector<Voice>& voices, const Voice& v) {
    if (voices.size() < kMaxVoices) {
        voices.push_back(v);
        return true;
    }
    Voice* least = nullptr;
    for (Voice& o : voices)
        if (!o.keeps() && (!least || o.weight() < least->weight())) least = &o;
    if (!least || (!v.keeps() && v.weight() <= least->weight())) return false;
    *least = v;
    return true;
}

} // namespace wz
