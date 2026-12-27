#include "music.hpp"
#include "parallel.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <random>
#include <vector>

namespace wz {
namespace {

constexpr int kRate = 48000;

// ---------------------------------------------------------------- the instruments

enum Instrument { Strings, Choir, Horn, Harp, Celesta, Spiccato, BigDrum, Tom, Tick, InstrumentCount };

struct Note { // one recorded pitch
    std::vector<int16_t> data;
    float pitch = 60; // MIDI number
    bool loops = false;
};
struct Bank { std::vector<Note> notes; };

float hertz(float midi) { return 440 * std::pow(2.f, (midi - 69) / 12); }

void store(Note& n, const std::vector<float>& x) {
    float peak = 1e-6f;
    for (float v : x) peak = std::max(peak, std::abs(v));
    n.data.resize(x.size());
    for (size_t i = 0; i < x.size(); ++i) n.data[i] = int16_t(std::lround(x[i] / peak * 32000));
}

void inverseFft(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double angle = 2 * 3.14159265358979 / double(len);
        std::vector<std::complex<float>> w(len / 2);
        for (size_t k = 0; k < len / 2; ++k) w[k] = {float(std::cos(angle * double(k))), float(std::sin(angle * double(k)))};
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) {
                std::complex<float> u = a[i + k], v = a[i + k + len / 2] * w[k];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    }
}

float bump(float x, float at, float width) { float d = (x - at) / width; return std::exp(-d * d); }

// Many players on the same note: every overtone is a small band of frequencies with random phases. All of them fit a whole
// number of times into the sample, so its end leads into its beginning without a seam.
Note ensemble(Instrument kind, float pitch, u32 seed) {
    constexpr size_t kSize = 1 << 17;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> phase(0, 2 * kPi);
    std::vector<float> level(kSize / 2, 0.f);
    const float f0 = hertz(pitch), binHz = float(kRate) / kSize;
    const float cents = kind == Strings ? 34.f : kind == Choir ? 42.f : 14.f;
    for (int n = 1; f0 * float(n) < 9000; ++n) {
        const float f = f0 * float(n);
        float a;
        if (kind == Strings) a = std::pow(float(n), -0.85f) / (1 + std::pow(f / 3200, 3.f)) * (1 + 0.5f * bump(f, 480, 160) + 0.35f * bump(f, 1100, 300));
        else if (kind == Choir) a = std::pow(float(n), -0.6f) * (0.10f + bump(f, 430, 190) + 0.55f * bump(f, 950, 210) + 0.13f * bump(f, 2700, 380)) + (n == 1 ? 0.35f : 0.f);
        else a = std::pow(float(n), -0.35f) / (1 + std::pow(f / 900, 3.2f)); // horns: round and dark
        const float width = std::max(0.6f, (std::pow(2.f, cents / 1200) - 1) * f / binHz); // wider the higher
        const float centre = f / binHz;
        for (int b = std::max(1, int(centre - 3 * width)); b <= int(centre + 3 * width) && b < int(kSize / 2); ++b)
            level[size_t(b)] += a * bump(float(b), centre, width) / std::sqrt(width);
    }
    std::vector<std::complex<float>> s(kSize);
    for (size_t b = 1; b < kSize / 2; ++b) s[b] = std::polar(level[b], phase(rng));
    inverseFft(s);
    std::vector<float> x(kSize);
    for (size_t i = 0; i < kSize; ++i) x[i] = s[i].real();
    Note note;
    note.pitch = pitch;
    note.loops = true;
    store(note, x);
    return note;
}

// A plucked string: a burst of noise that runs around in circles and gets duller each time
Note pluck(float pitch, u32 seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(-1, 1);
    const float f0 = hertz(pitch), period = kRate / f0 - 0.5f;
    const size_t n = size_t(period);
    const float part = period - float(n), tune = (1 - part) / (1 + part);
    std::vector<float> ring(n + 1);
    float soft = 0;
    for (float& r : ring) r = soft += (u(rng) - soft) * std::min(0.9f, 0.16f + f0 / 2600); // a finger, not a plectrum
    float mean = 0;
    for (float r : ring) mean += r / float(ring.size());
    for (float& r : ring) r -= mean;
    const float seconds = glm::clamp(3.4f - (pitch - 38) * 0.045f, 1.1f, 3.4f);
    const float loss = std::pow(0.001f, 1 / (f0 * seconds * 1.15f));
    std::vector<float> x(size_t(seconds * kRate));
    float last = 0, in = 0, out = 0;
    size_t k = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        float v = ring[k], low = 0.5f * (v + last) * loss;
        last = v;
        out = tune * low + in - tune * out; // the part of the period between two samples
        in = low;
        ring[k] = out;
        if (++k >= n) k = 0;
        float t = float(i) / kRate;
        x[i] = v * std::min(1.f, t * 500) * std::min(1.f, (seconds - t) * 6);
    }
    Note note;
    note.pitch = pitch;
    store(note, x);
    return note;
}

Note celesta(float pitch) { // struck metal over a wooden box
    const float f0 = hertz(pitch), seconds = 2.6f;
    std::vector<float> x(size_t(seconds * kRate));
    struct { float ratio, level, decay; } parts[] = {{1, 1, 1.5f}, {1.002f, 0.35f, 1.1f}, {2.003f, 0.20f, 2.6f}, {4.02f, 0.16f, 6}, {6.7f, 0.05f, 16}};
    for (size_t i = 0; i < x.size(); ++i) {
        float t = float(i) / kRate, v = 0;
        for (auto& p : parts)
            if (f0 * p.ratio < 12000) v += p.level * std::sin(2 * kPi * std::fmod(f0 * p.ratio * t, 1.f)) * std::exp(-t * p.decay);
        x[i] = v * std::min(1.f, t * 700) * std::min(1.f, (seconds - t) * 5);
    }
    Note note;
    note.pitch = pitch;
    store(note, x);
    return note;
}

Note drum(Instrument kind) {
    std::mt19937 rng(77);
    std::uniform_real_distribution<float> u(-1, 1);
    const float seconds = kind == BigDrum ? 1.7f : kind == Tom ? 0.9f : 0.25f;
    std::vector<float> x(size_t(seconds * kRate));
    float a = 0, b = 0, body = 0, over = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        float t = float(i) / kRate, v, noise = u(rng);
        auto low = [&](float& y, float in, float hz) { return y += (in - y) * std::min(1.f, 2 * kPi * hz / kRate); };
        if (kind == Tick) { // a fingertip on a small frame drum
            body += 236 * (1 + 0.5f * std::exp(-t * 90)) / kRate;
            v = std::sin(2 * kPi * body) * std::exp(-t * 34) + low(a, noise, 1900) * std::exp(-t * 70) * 1.1f;
        } else {
            const float hz = kind == BigDrum ? 49.f : 88.f, slow = kind == BigDrum ? 3.1f : 6.5f;
            body += hz * (1 + 1.1f * std::exp(-t * 26)) / kRate;
            over += hz * 1.59f * (1 + 0.6f * std::exp(-t * 30)) / kRate;
            v = std::sin(2 * kPi * body) * std::exp(-t * slow) + 0.42f * std::sin(2 * kPi * over) * std::exp(-t * slow * 2.6f)
              + low(b, low(a, noise, 750 * std::exp(-t * 16) + 90), 900) * std::exp(-t * 13) * 2.2f; // the skin
        }
        x[i] = v * std::min(1.f, t * 900) * std::min(1.f, (seconds - t) * 8);
    }
    Note note;
    note.pitch = 60;
    store(note, x);
    return note;
}

// ---------------------------------------------------------------- the score

struct Chord { int bass; std::array<int, 4> tones; int count; }; // pitch classes, 0 = C
constexpr Chord Dm{2, {2, 5, 9, 4}, 4}, Bb{10, {10, 2, 5, 9}, 4}, Gm{7, {7, 10, 2, 9}, 4}, A{9, {9, 1, 4}, 3}, Asus{9, {9, 2, 4}, 3}, C{0, {0, 4, 7, 2}, 4}, F{5, {5, 9, 0, 7}, 4},
    Bbm{10, {10, 1, 5}, 3}, Eb{3, {3, 7, 10, 2}, 4}, DmF{5, {2, 5, 9}, 3}, CE{4, {0, 4, 7}, 3}, D{2, {2, 6, 9}, 3};
bool same(const Chord& a, const Chord& b) { return a.bass == b.bass && a.tones == b.tones; }

struct Step { int pitch; float beats; }; // pitch 0 = rest
struct Phrase { std::array<Chord, 8> chords; std::array<Step, 28> melody; }; // eight bars; beats 0 = end

// In three, for the menu and the lobby. All of it is original and stays close to D minor, with a few steps aside.
const Phrase kCalm[] = {
    {{Dm, Dm, Bb, Bb, Gm, Gm, Asus, A},
     {{{69, 1}, {74, 1}, {76, 1}, {77, 2}, {76, 1}, {74, 2}, {77, 1}, {81, 3}, {79, 1}, {82, 1}, {81, 1}, {79, 2}, {74, 1}, {76, 2}, {74, 1}, {73, 3}}}},
    {{Dm, CE, F, Bb, Gm, DmF, Bb, A},
     {{{77, 1.5f}, {76, 0.5f}, {74, 1}, {76, 2}, {79, 1}, {81, 2}, {84, 1}, {82, 2}, {81, 1}, {79, 1}, {82, 1}, {79, 1}, {81, 2}, {77, 1}, {79, 1}, {77, 1}, {74, 1}, {76, 3}}}},
    {{Bb, C, Dm, Dm, Bb, C, F, A},
     {{{74, 1}, {77, 1}, {82, 1}, {81, 1}, {79, 2}, {77, 2}, {81, 1}, {86, 3}, {86, 1}, {84, 1}, {82, 1}, {79, 2}, {84, 1}, {81, 3}, {73, 1}, {76, 1}, {81, 1}}}},
    {{Dm, Bbm, Dm, Bbm, Gm, Eb, Asus, A}, // the step aside
     {{{81, 2}, {77, 1}, {77, 2}, {73, 1}, {81, 2}, {74, 1}, {77, 1}, {82, 1}, {85, 1}, {86, 2}, {82, 1}, {79, 2}, {82, 1}, {81, 2}, {79, 1}, {76, 3}}}},
};
// In four, for matches. The first one is the calm theme again.
const Phrase kFight[] = {
    {{Dm, Dm, Bb, Bb, Gm, Gm, Asus, A},
     {{{69, 2}, {74, 1}, {76, 1}, {77, 3}, {76, 1}, {74, 2}, {77, 2}, {81, 4}, {79, 2}, {82, 1}, {81, 1}, {79, 3}, {74, 1}, {76, 2}, {74, 2}, {73, 4}}}},
    {{Dm, C, Bb, A, Dm, C, Bb, A},
     {{{74, 1.5f}, {76, 0.5f}, {77, 2}, {76, 2}, {72, 2}, {74, 1.5f}, {72, 0.5f}, {70, 2}, {69, 4}, {77, 1.5f}, {79, 0.5f}, {81, 2}, {79, 2}, {76, 2}, {77, 2}, {74, 2}, {76, 2}, {73, 2}}}},
    {{Bb, C, Dm, F, Gm, Bb, Asus, A},
     {{{74, 2}, {77, 2}, {79, 3}, {76, 1}, {77, 2}, {74, 2}, {81, 4}, {82, 2}, {81, 1}, {79, 1}, {77, 2}, {74, 2}, {76, 4}, {69, 4}}}},
    {{Dm, Bbm, Dm, Bbm, Gm, Eb, Asus, A},
     {{{81, 4}, {77, 2}, {73, 2}, {81, 3}, {74, 1}, {73, 4}, {74, 2}, {79, 2}, {75, 3}, {79, 1}, {81, 2}, {76, 2}, {73, 4}}}},
};

// The Long Night: darker, with bells
const Phrase kNight[] = {
    {{Dm, Dm, Gm, Dm, Bb, Gm, A, A},
     {{{74, 3}, {77, 1}, {76, 2}, {74, 2}, {70, 3}, {74, 1}, {69, 4}, {77, 3}, {74, 1}, {79, 2}, {77, 2}, {76, 4}, {73, 4}}}},
    {{Dm, Eb, Dm, Eb, Gm, Bbm, A, A},
     {{{81, 2}, {79, 2}, {79, 3}, {75, 1}, {77, 2}, {74, 2}, {75, 4}, {74, 2}, {79, 2}, {77, 3}, {73, 1}, {76, 2}, {73, 2}, {69, 4}}}},
    {{Bb, Dm, C, Gm, Bb, Dm, Eb, A},
     {{{77, 4}, {81, 3}, {77, 1}, {79, 4}, {74, 2}, {70, 2}, {74, 2}, {77, 2}, {81, 4}, {79, 2}, {75, 2}, {73, 4}}}},
    {{Dm, Dm, Bbm, Bbm, Dm, Dm, Asus, A},
     {{{69, 1.5f}, {74, 0.5f}, {77, 2}, {81, 4}, {82, 3}, {77, 1}, {73, 4}, {74, 1.5f}, {77, 0.5f}, {81, 2}, {86, 4}, {81, 2}, {79, 2}, {76, 2}, {73, 2}}}},
};
// For the Lich: half a tone up and down again, without rest
const Phrase kLich[] = {
    {{Dm, Eb, Dm, Eb, Bbm, Dm, Eb, A},
     {{{74, 1}, {75, 1}, {74, 2}, {79, 2}, {75, 2}, {77, 1}, {79, 1}, {77, 2}, {75, 4}, {73, 2}, {77, 2}, {81, 4}, {82, 2}, {79, 2}, {81, 2}, {73, 2}}}},
    {{Dm, Bbm, Eb, A, Dm, Bbm, Eb, A},
     {{{81, 3}, {77, 1}, {85, 2}, {82, 2}, {79, 3}, {75, 1}, {76, 2}, {73, 2}, {81, 3}, {86, 1}, {85, 4}, {87, 2}, {82, 2}, {81, 4}}}},
    {{Gm, Eb, Bbm, A, Gm, Eb, A, A},
     {{{74, 2}, {70, 2}, {79, 4}, {77, 2}, {73, 2}, {76, 4}, {82, 2}, {79, 2}, {87, 3}, {86, 1}, {85, 4}, {81, 2}, {73, 2}}}},
    {{Dm, Dm, Eb, Eb, Bbm, Bbm, A, A},
     {{{74, 4}, {69, 2}, {74, 2}, {75, 4}, {79, 2}, {75, 2}, {77, 4}, {73, 2}, {77, 2}, {76, 2}, {79, 2}, {81, 4}}}},
};

constexpr int kMaxNotes = 220;
struct Voice {
    const Note* note = nullptr; // null = free
    double pos = 0;
    float rate = 1, left = 0, right = 0, send = 0;
    int wait = 0;               // samples until it begins
    float env = 0, attack = 0, release = 0; // steps per sample; release: factor per sample
    int hold = 0;               // samples until it is let go
    float cut = 1, y = 0;       // makes quiet notes duller
};

// A large, dark hall
struct Hall {
    static constexpr int kLines = 8, kSize = 8192;
    static constexpr int length[kLines] = {1687, 2053, 2389, 2861, 3323, 3889, 4513, 5227};
    std::array<std::array<float, kSize>, kLines> line{};
    std::array<float, kLines> damp{}, gain{};
    std::array<float, 2048> early{};
    float high = 0;
    u32 at = 0;
    Hall() {
        for (int i = 0; i < kLines; ++i) gain[size_t(i)] = std::pow(0.001f, float(length[i]) / (3.1f * kRate)); // 3.1 seconds until it is gone
    }
    void run(float in, float& l, float& r) {
        high += (in - high) * 0.021f; // deep notes would only make mud
        in -= high;
        early[at & 2047] = in;
        in = early[(at - 1100) & 2047];
        float v[kLines], sum = 0;
        for (int i = 0; i < kLines; ++i) {
            float x = line[size_t(i)][(at - u32(length[i])) & (kSize - 1)];
            damp[size_t(i)] += (x - damp[size_t(i)]) * 0.42f;
            v[i] = damp[size_t(i)] * gain[size_t(i)];
            sum += v[i];
        }
        sum *= 2.f / kLines;
        for (int i = 0; i < kLines; ++i) line[size_t(i)][at & (kSize - 1)] = v[i] - sum + in * (i % 2 ? 0.35f : -0.35f);
        ++at;
        l += v[0] + v[2] - v[4] + v[6];
        r += v[1] - v[3] + v[5] + v[7];
    }
};

} // namespace

// ---------------------------------------------------------------- playing it

struct Music::Impl {
    std::array<Bank, InstrumentCount> bank;
    std::atomic<bool> ready{false};
    std::atomic<int> want{0}; // mood * 4 + level
    std::atomic<int> sounding{0};

    // From here on only the thread that renders
    std::array<Voice, kMaxNotes> voice;
    Hall hall;
    std::mt19937 rng;
    Tune mood = Tune::Silent;
    int level = 0;
    int untilBar = 0;        // samples until the next bar has to be written
    int sinceBeat = 0;       // samples since the last beat
    int bar = 0, part = 0;   // bar of the phrase, phrases since the beginning
    const Phrase* phrase = nullptr;
    const Phrase* before = nullptr;
    struct { int pattern = 0, lead = 0; bool melody = true, still = false; } arrangement;

    float beatSeconds() const { return 60.f / (mood == Tune::Calm ? 78.f : mood == Tune::Night ? 92.f : mood == Tune::Lich ? 124.f : 106.f); }
    int beats() const { return mood == Tune::Calm ? 3 : 4; }
    float random(float a, float b) { return a + (b - a) * float(rng() >> 8) / float(1 << 24); }
    bool chance(float p) { return random(0, 1) < p; }

    struct How { float seconds = 0, attack = 0.004f, release = 0.3f, pan = 0, send = 0.3f; };
    // at: seconds after the beginning of the bar
    void note(Instrument i, float pitch, float at, float loud, How how) {
        const Note* best = nullptr;
        for (const Note& n : bank[size_t(i == Spiccato ? Strings : i)].notes)
            if (!best || std::abs(n.pitch - pitch) < std::abs(best->pitch - pitch)) best = &n;
        if (!best) return;
        const bool wide = i == Strings || i == Choir; // two places in the room
        for (int side = wide ? -1 : 0; side <= 1; side += 2) {
            Voice* v = nullptr;
            for (Voice& o : voice)
                if (!o.note) { v = &o; break; }
            if (!v) return; // all desks are taken: nobody misses one more note
            *v = {};
            v->note = best;
            v->rate = i >= BigDrum ? std::pow(2.f, (pitch - 60) / 12) : std::pow(2.f, (pitch - best->pitch) / 12 + random(-3, 3) / 1200);
            if (best->loops) v->pos = random(0, 0.999f) * double(best->data.size());
            float pan = glm::clamp(how.pan + float(side) * 0.62f, -0.9f, 0.9f), g = loud * (wide ? 0.72f : 1.f) / 32000;
            v->left = g * std::sqrt(0.5f * (1 - pan));
            v->right = g * std::sqrt(0.5f * (1 + pan));
            v->send = how.send;
            v->wait = std::max(0, int((at + random(0, 0.011f)) * kRate));
            v->attack = 1 / std::max(1.f, how.attack * kRate);
            v->hold = how.seconds > 0 ? int(how.seconds * kRate) : 1 << 30;
            v->release = std::pow(0.001f, 1 / (std::max(0.02f, how.release) * kRate));
            v->cut = i >= BigDrum ? 1.f : glm::clamp(0.10f + loud * (i == Spiccato ? 0.7f : 1.8f), 0.14f, 0.8f);
            if (side == 0) break;
        }
    }
    void hush(float seconds) { // lets go of everything
        for (Voice& v : voice) {
            if (!v.note) continue;
            if (v.wait > 0) v.note = nullptr;
            else {
                v.hold = 0;
                v.release = std::pow(0.001f, 1 / (seconds * kRate));
            }
        }
    }
    static int within(int pitchClass, int from) { return from + ((pitchClass - from) % 12 + 12) % 12; } // the one at or above "from"

    void chordOn(Instrument i, const Chord& c, float at, float seconds, float loud, int from, How how, int tones = 3) {
        how.seconds = seconds;
        for (int k = 0; k < std::min(tones, c.count); ++k) note(i, float(within(c.tones[size_t(k)], from)), at + (i == Choir ? 0.03f * float(k) : 0.f), loud, how);
    }
    int lasts() const { // how many bars this chord stays
        int n = 1;
        while (bar + n < 8 && same(phrase->chords[size_t(bar + n)], phrase->chords[size_t(bar)])) ++n;
        return n;
    }
    bool fresh() const { return bar == 0 || !same(phrase->chords[size_t(bar - 1)], phrase->chords[size_t(bar)]); }

    // The notes of the melody that begin in this bar
    template <class F> void melody(F&& f) {
        float t = 0;
        const float from = float(bar * beats()), to = from + float(beats());
        for (const Step& s : phrase->melody) {
            if (s.beats <= 0 || t >= to) break;
            if (t >= from && s.pitch) f(s.pitch, t - from, s.beats);
            t += s.beats;
        }
    }

    void nextPhrase() {
        const Phrase* all = mood == Tune::Calm ? kCalm : mood == Tune::Night ? kNight : mood == Tune::Lich ? kLich : kFight;
        phrase = part == 0 ? all : before;
        while (part > 0 && phrase == before) phrase = &all[chance(0.25f) ? 0 : rng() % 4];
        before = phrase;
        arrangement.pattern = int(rng() % 3);
        arrangement.lead = part == 0 ? 0 : int(rng() % 3);
        arrangement.still = mood == Tune::Calm && part % 5 == 4; // now and then hardly anything happens
        arrangement.melody = part == 0 || (!arrangement.still && chance(mood == Tune::Calm ? 0.68f : 0.6f));
        ++part;
    }

    void calmBar() {
        const float beat = beatSeconds();
        const Chord& c = phrase->chords[size_t(bar)];
        const float swell = 0.85f + 0.15f * std::sin(kPi * float(bar) / 7); // each phrase breathes
        if (fresh()) {
            const float len = float(lasts()) * 3 * beat;
            chordOn(Strings, c, 0, len - 0.2f, 0.062f * swell, 53, {.attack = 1.0f, .release = 1.9f, .send = 0.42f}, 4);
            note(Strings, float(within(c.bass, 36)), 0, 0.085f * swell, {.seconds = len - 0.2f, .attack = 0.7f, .release = 1.6f, .send = 0.15f});
            if (arrangement.lead == 2 || arrangement.still) chordOn(Choir, c, 0.1f, len - 0.4f, 0.050f * swell, 57, {.attack = 1.5f, .release = 2.2f, .send = 0.6f});
        }
        // The harp
        const int root = within(c.bass, 38), third = within(c.tones[1], 57), fifth = within(c.tones[2], 50);
        const int wave[3][6] = {{root, fifth, root + 12, third, fifth + 12, third}, {root, 0, fifth, root + 12, third, 0}, {root, 0, fifth, 0, third, 0}};
        for (int i = 0; i < 6; ++i) {
            int p = wave[size_t(arrangement.pattern)][size_t(i)];
            if (!p || (arrangement.still && i > 0) || (i > 2 && chance(0.10f))) continue;
            note(Harp, float(p), float(i) * beat / 2, (i ? 0.165f : 0.23f) * swell * random(0.8f, 1.1f), {.pan = -0.25f + 0.08f * float(i), .send = 0.32f});
        }
        if (arrangement.melody) {
            melody([&](int p, float at, float beats) {
                const float loud = (at < 0.1f ? 0.135f : 0.115f) * swell * random(0.9f, 1.08f);
                if (arrangement.lead == 1) note(Horn, float(p - 12), at * beat, loud * 0.9f, {.seconds = beats * beat * 0.92f, .attack = 0.09f, .release = 0.5f, .pan = 0.2f, .send = 0.45f});
                else note(Celesta, float(p), at * beat, loud, {.pan = 0.22f, .send = 0.5f});
                if (arrangement.lead == 2 && beats >= 2) note(Celesta, float(p + 12), at * beat + 0.02f, loud * 0.3f, {.pan = 0.35f, .send = 0.7f});
            });
        } else if (chance(arrangement.still ? 0.6f : 0.4f)) { // a few lights in the dark
            for (int i = 0, n = 1 + int(rng() % 3); i < n; ++i)
                note(Celesta, float(within(c.tones[size_t(rng() % 3)], 74 + int(rng() % 8))), beat * (0.5f * float(rng() % 3) + float(i)), 0.06f * random(0.7f, 1.1f), {.pan = random(-0.6f, 0.6f), .send = 0.8f});
        }
    }

    void matchBar() {
        const float beat = beatSeconds(), six = beat / 4;
        const Chord& c = phrase->chords[size_t(bar)];
        const int root = within(c.bass, 38), fifth = within(c.tones[2], root), third = within(c.tones[1], root);
        const bool last = bar == 7;
        if (fresh()) {
            const float len = float(lasts()) * 4 * beat;
            chordOn(Strings, c, 0, len - 0.15f, level == 0 ? 0.052f : 0.060f, 53, {.attack = 0.45f, .release = 0.9f, .send = 0.35f});
            note(Strings, float(within(c.bass, 36)), 0, 0.085f, {.seconds = len - 0.15f, .attack = 0.25f, .release = 0.6f, .send = 0.1f});
            if (level == 2 || (level == 1 && arrangement.lead == 2)) chordOn(Choir, c, 0, len - 0.2f, level == 2 ? 0.080f : 0.055f, 60, {.attack = 0.5f, .release = 1.1f, .send = 0.55f});
        }
        // Something that keeps running: the harp when it is quiet, the low strings when it is not
        if (level == 0) {
            const int wave[3][8] = {{root, 0, fifth, 0, root + 12, 0, fifth, 0}, {root, 0, 0, fifth, 0, 0, root + 12, 0}, {root, fifth, root + 12, 0, third + 12, 0, root + 12, fifth}};
            for (int i = 0; i < 8; ++i)
                if (int p = wave[size_t(arrangement.pattern)][size_t(i)]) note(Harp, float(p), float(i) * beat / 2, (i ? 0.17f : 0.24f) * random(0.85f, 1.1f), {.pan = -0.2f, .send = 0.25f});
        } else {
            const int run[2][8] = {{root, root, fifth, root, root, third, root, fifth}, {root, fifth, root + 12, fifth, root, fifth, third, fifth}};
            for (int i = 0; i < 8; ++i) {
                const float loud = (i % 3 == 0 && i < 7 ? 0.36f : 0.21f) * (level == 2 ? 1.15f : 1.f) * random(0.9f, 1.05f);
                const int p = run[size_t(arrangement.pattern % 2)][size_t(i)];
                note(Spiccato, float(p), float(i) * beat / 2, loud, {.seconds = 0.085f, .attack = 0.012f, .release = 0.20f, .pan = 0.28f, .send = 0.22f});
                if (level == 2) note(Spiccato, float(p + 12), float(i) * beat / 2 + six, loud * 0.45f, {.seconds = 0.05f, .attack = 0.010f, .release = 0.14f, .pan = -0.3f, .send = 0.25f});
            }
        }
        // Drums: three, three, two
        auto hit = [&](Instrument i, int at, float loud, float pitch = 60) { note(i, pitch, float(at) * six, loud * random(0.88f, 1.08f), {.pan = i == Tick ? 0.35f : i == Tom ? -0.2f : 0.f, .send = i == BigDrum ? 0.14f : 0.24f}); };
        if (level == 0) {
            if (bar % 2 == 0) hit(BigDrum, 0, 0.26f);
            if (bar % 4 == 3) hit(BigDrum, 12, 0.17f);
            for (int at : {4, 10, 12})
                if (chance(0.75f)) hit(Tick, at, 0.10f);
        } else {
            hit(BigDrum, 0, level == 2 ? 0.42f : 0.34f);
            hit(BigDrum, 6, level == 2 ? 0.30f : 0.22f);
            if (level == 2 || bar % 2) hit(BigDrum, 12, level == 2 ? 0.34f : 0.24f);
            for (int at = 0; at < 16; at += level == 2 ? 1 : 2)
                if (at % 4 && chance(level == 2 ? 0.8f : 0.6f)) hit(at % 2 ? Tick : Tom, at, (at % 2 ? 0.095f : 0.12f) * (level == 2 ? 1.2f : 1.f), at % 8 > 4 ? 63.f : 60.f);
            if (last) // towards the next phrase
                for (int at = 8; at < 16; at += level == 2 ? 1 : 2) hit(Tom, at, 0.07f + 0.013f * float(at - 8), 57.f + float(at - 8) * 0.7f);
        }
        if (!arrangement.melody || (level == 0 && arrangement.lead != 0)) {
            if (level < 2 && bar % 4 == 2 && chance(0.6f)) note(Celesta, float(within(c.tones[size_t(rng() % 3)], 74)), beat * float(1 + rng() % 3), 0.055f, {.pan = 0.4f, .send = 0.8f});
            return;
        }
        melody([&](int p, float at, float beats) {
            const float len = beats * beat;
            if (level == 0) note(Celesta, float(p), at * beat, 0.085f, {.pan = 0.25f, .send = 0.55f});
            else {
                note(Horn, float(p - 12), at * beat, level == 2 ? 0.165f : 0.125f, {.seconds = len * 0.9f, .attack = 0.05f, .release = 0.35f, .pan = -0.15f, .send = 0.35f});
                if (level == 2) note(Strings, float(p), at * beat, 0.070f, {.seconds = len * 0.92f, .attack = 0.08f, .release = 0.4f, .send = 0.4f});
            }
        });
    }

    void bell(float at, float pitch, float loud) { note(Celesta, pitch, at, loud, {.pan = 0.1f, .send = 0.75f}); } // far below its range it sounds like a church

    void pauseBar() { // between two waves: held notes, a slow pulse, and the bell far away
        const float beat = beatSeconds();
        const Chord& c = phrase->chords[size_t(bar)];
        const int root = within(c.bass, 38);
        if (fresh()) {
            const float len = float(lasts()) * 4 * beat;
            chordOn(Strings, c, 0, len - 0.2f, 0.056f, 53, {.attack = 1.1f, .release = 1.8f, .send = 0.45f});
            note(Strings, float(within(c.bass, 36)), 0, 0.080f, {.seconds = len - 0.2f, .attack = 0.8f, .release = 1.5f, .send = 0.15f});
            if (bar >= 4) chordOn(Choir, c, 0.2f, len - 0.4f, 0.046f, 57, {.attack = 1.6f, .release = 2.0f, .send = 0.6f});
        }
        if (bar % 4 == 0) bell(0, 50, 0.20f);
        note(BigDrum, 60, 0, 0.17f, {.send = 0.2f});
        note(BigDrum, 60, 0.34f, 0.11f, {.send = 0.2f}); // a heart
        const int wave[4] = {root, within(c.tones[2], root), root + 12, within(c.tones[1], root + 12)};
        for (int i = 0; i < 4; ++i) note(Harp, float(wave[i]), float(i) * beat, (i ? 0.15f : 0.21f) * random(0.85f, 1.1f), {.pan = -0.25f + 0.1f * float(i), .send = 0.4f});
        if (chance(0.45f)) note(Celesta, float(within(c.tones[size_t(rng() % 3)], 76)), beat * (1.5f + float(rng() % 3)), 0.060f, {.pan = random(-0.6f, 0.6f), .send = 0.8f});
    }

    void lichBar() {
        const float beat = beatSeconds(), six = beat / 4;
        const Chord& c = phrase->chords[size_t(bar)];
        const int root = within(c.bass, 38), fifth = within(c.tones[2], root);
        const bool wild = level >= 2;
        if (fresh()) {
            const float len = float(lasts()) * 4 * beat;
            chordOn(Choir, c, 0, len - 0.12f, wild ? 0.085f : 0.068f, 57, {.attack = 0.18f, .release = 0.8f, .send = 0.5f});
            chordOn(Strings, c, 0, len - 0.12f, 0.056f, 53, {.attack = 0.10f, .release = 0.6f, .send = 0.35f});
            note(Strings, float(within(c.bass, 36)), 0, 0.10f, {.seconds = len - 0.12f, .attack = 0.08f, .release = 0.5f, .send = 0.1f});
        }
        if (bar % 4 == 0) bell(0, 50, 0.24f), bell(0, 51, 0.09f); // cracked
        const int run[8] = {root, root, root + 1, root, fifth, root, root + 1, root};
        for (int i = 0; i < 8; ++i) {
            const float loud = (i % 2 == 0 ? 0.33f : 0.22f) * random(0.92f, 1.05f);
            note(Spiccato, float(run[i]), float(i) * beat / 2, loud, {.seconds = 0.08f, .attack = 0.010f, .release = 0.18f, .pan = 0.28f, .send = 0.22f});
            if (wild) note(Spiccato, float(run[i] + 12), float(i) * beat / 2 + six, loud * 0.55f, {.seconds = 0.05f, .attack = 0.010f, .release = 0.14f, .pan = -0.3f, .send = 0.25f});
        }
        auto hit = [&](Instrument i, int at, float loud, float pitch = 60) { note(i, pitch, float(at) * six, loud * random(0.9f, 1.06f), {.pan = i == Tick ? 0.35f : i == Tom ? -0.2f : 0.f, .send = i == BigDrum ? 0.14f : 0.24f}); };
        for (int at : {0, 6, 10}) hit(BigDrum, at, at ? 0.27f : 0.40f, 58);
        if (wild) hit(BigDrum, 14, 0.24f, 58);
        for (int at = 2; at < 16; at += wild ? 2 : 4) hit(Tom, at, at % 4 == 2 ? 0.13f : 0.09f, 62);
        if (bar % 4 == 3)
            for (int at = 10; at < 16; ++at) hit(Tom, at, 0.07f + 0.018f * float(at - 10), 56.f + float(at - 10));
        if (!arrangement.melody) return;
        melody([&](int p, float at, float beats) {
            const float len = beats * beat;
            note(Horn, float(p - 12), at * beat, 0.150f, {.seconds = len * 0.9f, .attack = 0.04f, .release = 0.3f, .pan = -0.15f, .send = 0.35f});
            if (wild) note(Choir, float(p), at * beat, 0.070f, {.seconds = len * 0.92f, .attack = 0.08f, .release = 0.4f, .send = 0.5f});
        });
    }

    void ending(bool won) {
        const float beat = beatSeconds();
        const Chord chords[2][3] = {{Gm, Eb, Dm}, {Bb, C, D}};
        const float at[2][3] = {{0, 3, 6}, {0, 2, 4}}, len[2][3] = {{3, 3, 6}, {2, 2, 7}};
        for (int i = 0; i < 3; ++i) {
            const Chord& c = chords[won][i];
            const float t = at[won][i] * beat, s = len[won][i] * beat, end = i == 2 ? 2.8f : 0.7f, k = won ? 1.f : 0.7f;
            chordOn(Strings, c, t, s, 0.085f * k, 53, {.attack = won ? 0.06f : 0.3f, .release = end, .send = 0.4f});
            if (won) chordOn(Strings, c, t, s, 0.050f, 65, {.attack = 0.08f, .release = end, .send = 0.45f});
            chordOn(Choir, c, t, s, 0.090f * k, 57, {.attack = won ? 0.15f : 0.6f, .release = end, .send = 0.6f});
            note(Strings, float(within(c.bass, 36)), t, 0.12f * k, {.seconds = s, .attack = 0.05f, .release = end, .send = 0.12f});
            note(BigDrum, 60, t, (won ? 0.40f : 0.24f), {.send = 0.2f});
        }
        if (won) {
            const Step tune[] = {{74, 1}, {77, 1}, {79, 1}, {76, 1}, {78, 7}};
            float t = 0;
            for (const Step& s : tune) {
                note(Horn, float(s.pitch - 12), t, 0.17f, {.seconds = s.beats * beat * 0.95f, .attack = 0.04f, .release = 1.4f, .pan = -0.1f, .send = 0.4f});
                t += s.beats * beat;
            }
            const int run[] = {62, 66, 69, 74, 78, 81, 86, 90};
            for (int i = 0; i < 8; ++i) note(i < 4 ? Harp : Celesta, float(run[i]), 4 * beat + float(i) * beat / 4, 0.12f, {.pan = -0.4f + 0.1f * float(i), .send = 0.6f});
            for (int i = 0; i < 6; ++i) note(Tom, 60, (3 + float(i) / 6) * beat, 0.06f + 0.022f * float(i), {.send = 0.25f});
        } else {
            const Step tune[] = {{70, 1}, {69, 1}, {67, 1}, {67, 2}, {63, 1}, {62, 6}};
            float t = 0;
            for (const Step& s : tune) {
                note(Horn, float(s.pitch), t, 0.12f, {.seconds = s.beats * beat * 0.95f, .attack = 0.08f, .release = 1.2f, .pan = 0.1f, .send = 0.5f});
                t += s.beats * beat;
            }
            note(Celesta, 81, 7.5f * beat, 0.07f, {.pan = 0.3f, .send = 0.8f});
            note(Celesta, 74, 8.5f * beat, 0.06f, {.pan = -0.3f, .send = 0.8f});
        }
    }

    void write() { // the next bar
        if (mood == Tune::Won || mood == Tune::Lost) {
            ending(mood == Tune::Won);
            untilBar = 1 << 30;
            return;
        }
        if (!phrase || bar == 8) {
            nextPhrase();
            bar = 0;
        }
        if (mood == Tune::Calm) calmBar();
        else if (mood == Tune::Lich) lichBar();
        else if (mood == Tune::Night && level == 0) pauseBar();
        else {
            if (mood == Tune::Night && bar % 8 == 0) bell(0, 50, 0.17f);
            matchBar();
        }
        ++bar;
        untilBar = int(beatSeconds() * float(beats()) * kRate);
    }

    void follow() { // changes of mood, checked every few milliseconds
        const int w = want.load(std::memory_order_relaxed);
        const Tune next = Tune(w / 4);
        level = w % 4;
        if (next == mood) return;
        const bool end = next == Tune::Won || next == Tune::Lost, running = isFight(mood);
        const int beat = int(beatSeconds() * kRate);
        if (end && running && sinceBeat % beat > 64) return; // wait for the beat
        if (isFight(next) && running && untilBar > 0) return; // or for the end of the bar
        hush(end ? 0.7f : isFight(next) && running ? 1.1f : mood == Tune::Silent ? 0.1f : 2.2f);
        mood = next;
        phrase = nullptr;
        before = nullptr;
        bar = part = 0;
        untilBar = mood == Tune::Silent ? 1 << 30 : end || running ? 0 : kRate / 3;
        sinceBeat = 0;
    }

    void block(float* out, int frames, float volume) {
        float l[64]{}, r[64]{}, wet[64]{};
        int n = 0;
        for (Voice& v : voice) {
            if (!v.note) continue;
            ++n;
            int i = std::min(v.wait, frames);
            v.wait -= i;
            const std::vector<int16_t>& s = v.note->data;
            for (; i < frames; ++i) {
                size_t k = size_t(v.pos);
                if (k + 1 >= s.size()) {
                    if (!v.note->loops) { v.note = nullptr; break; }
                    if (k >= s.size()) v.pos -= double(s.size()), k = size_t(v.pos);
                }
                const float f = float(v.pos - double(k)), a = s[k], b = s[k + 1 < s.size() ? k + 1 : 0];
                v.y += (a + (b - a) * f - v.y) * v.cut;
                if (v.hold > 0) {
                    --v.hold;
                    v.env = std::min(1.f, v.env + v.attack);
                } else if ((v.env *= v.release) < 0.0005f) { v.note = nullptr; break; }
                const float shape = v.env * v.env * (3 - 2 * v.env), x = v.y * shape;
                l[i] += x * v.left;
                r[i] += x * v.right;
                wet[i] += x * (v.left + v.right) * v.send;
                v.pos += double(v.rate);
            }
        }
        for (int i = 0; i < frames; ++i) {
            hall.run(wet[i], l[i], r[i]);
            out[i * 2] += l[i] * volume;
            out[i * 2 + 1] += r[i] * volume;
        }
        sounding.store(n, std::memory_order_relaxed);
    }
};

Music::Music(u32 seed) : m(std::make_unique<Impl>()) { m->rng.seed(seed); m->untilBar = 1 << 30; }
Music::~Music() = default;

void Music::prepare() {
    struct Job { Instrument kind; float pitch; };
    std::vector<Job> jobs;
    for (int p = 36; p <= 84; p += 6) jobs.push_back({Strings, float(p)});
    for (int p = 57; p <= 81; p += 6) jobs.push_back({Choir, float(p)});
    for (int p = 57; p <= 75; p += 6) jobs.push_back({Horn, float(p)});
    for (int p = 38; p <= 80; p += 5) jobs.push_back({Harp, float(p)});
    for (int p = 72; p <= 98; p += 5) jobs.push_back({Celesta, float(p)});
    for (Instrument i : {BigDrum, Tom, Tick}) jobs.push_back({i, 60});
    std::vector<Note> notes(jobs.size());
    parallel(jobs.size(), [&](size_t i) {
        const Job& j = jobs[i];
        notes[i] = j.kind <= Horn ? ensemble(j.kind, j.pitch, u32(i + 1)) : j.kind == Harp ? pluck(j.pitch, u32(i + 1)) : j.kind == Celesta ? celesta(j.pitch) : drum(j.kind);
    });
    for (size_t i = 0; i < jobs.size(); ++i) m->bank[size_t(jobs[i].kind)].notes.push_back(std::move(notes[i]));
    m->ready = true;
}
bool Music::ready() const { return m->ready; }
void Music::play(Tune mood, int level) { m->want = int(mood) * 4 + glm::clamp(level, 0, 2); }

void Music::render(float* out, u32 frames, float volume) {
    if (!m->ready) return;
    for (u32 done = 0; done < frames;) {
        m->follow();
        if (m->untilBar <= 0) m->write();
        const int n = int(std::min({frames - done, 64u, u32(m->untilBar)}));
        m->block(out + done * 2, n, volume);
        m->untilBar -= n;
        m->sinceBeat += n;
        done += u32(n);
    }
}
size_t Music::memory() const {
    size_t n = 0;
    for (const Bank& b : m->bank)
        for (const Note& x : b.notes) n += x.data.size() * sizeof(int16_t);
    return n;
}
int Music::voices() const { return m->sounding; }

} // namespace wz
