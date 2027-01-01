#include "audio.hpp"
#include "voices.hpp"
#include "log.hpp"
#include "parallel.hpp"
#include <atomic>
#include <cmath>
#include <functional>
#include <miniaudio.h>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

namespace wz {

static constexpr int kRate = 48000;
static constexpr float kMusicLevel = 1.5f; // so that a slider at 60 % leaves it well below a fight, and at 100 % next to it
using Samples = std::vector<float>;

// ---------------------------------------------------------------- synthesis

namespace {
thread_local std::mt19937 g_rng;
float noise() { return std::uniform_real_distribution<float>(-1, 1)(g_rng); }
float sine(float phase) { return std::sin(phase * 2 * kPi); }
float tri(float phase) { return 4 * std::abs(phase - std::floor(phase + 0.5f)) - 1; }

struct LowPass {
    float y = 0;
    float run(float x, float hz) { return y += (x - y) * std::min(1.f, 2 * kPi * hz / kRate); }
};

Samples make(float seconds, const std::function<float(float t, float dt)>& f) {
    Samples s(size_t(seconds * kRate));
    for (size_t i = 0; i < s.size(); ++i) s[i] = f(float(i) / kRate, 1.f / kRate);
    float peak = 0.001f;
    for (float x : s) peak = std::max(peak, std::abs(x));
    size_t fade = std::min<size_t>(s.size() / 4, 480);
    for (size_t i = 0; i < s.size(); ++i) {
        s[i] /= peak;
        if (i >= s.size() - fade) s[i] *= float(s.size() - i) / float(fade); // no click at the end
    }
    return s;
}
// A seamless loop: the end is cross-faded into the beginning.
Samples makeLoop(float seconds, const std::function<float(float, float)>& f) {
    Samples s = make(seconds + 0.25f, f);
    size_t n = size_t(seconds * kRate), x = s.size() - n;
    for (size_t i = 0; i < x; ++i) {
        float k = float(i) / float(x);
        s[i] = s[i] * k + s[n + i] * (1 - k);
    }
    s.resize(n);
    return s;
}
Samples sweep(float seconds, float from, float to, float decay, bool triangle = false) {
    float ph = 0;
    return make(seconds, [=](float t, float dt) mutable {
        ph += from * std::pow(to / from, t / seconds) * dt;
        return (triangle ? tri(ph) : sine(ph)) * std::exp(-t * decay);
    });
}
Samples notes(std::vector<float> hz, float each, float decay) {
    float total = each * float(hz.size()) + 0.4f;
    return make(total, [=](float t, float) {
        float v = 0;
        for (size_t i = 0; i < hz.size(); ++i) {
            float u = t - float(i) * each;
            if (u > 0) v += (tri(u * hz[i]) * 0.6f + sine(u * hz[i] * 2) * 0.3f) * std::exp(-u * decay);
        }
        return v;
    });
}
Samples boom(float seconds, float lowHz, float filterHz, float decay) {
    LowPass lp;
    float ph = 0;
    return make(seconds, [=](float t, float dt) mutable {
        ph += lowHz * (1 + 2 * std::exp(-t * 18)) * dt;
        return sine(ph) * std::exp(-t * decay) + 1.4f * lp.run(noise(), filterHz * std::exp(-t * 4) + 80) * std::exp(-t * decay * 1.3f);
    });
}

Samples synth(Sound s) {
    switch (s) {
    case Sound::Queue: return notes({660}, 0.05f, 28);
    case Sound::Merge: return notes({660, 990}, 0.05f, 22);
    case Sound::QueueFull: return sweep(0.12f, 180, 120, 14, true);
    case Sound::Rock: return boom(0.35f, 90, 1800, 10);
    case Sound::Shards: {
        LowPass lp;
        return make(0.3f, [=](float t, float) mutable { float n = noise(); return (n - lp.run(n, 2500)) * std::exp(-t * 14) + 0.3f * sine(t * 2600) * std::exp(-t * 20); });
    }
    case Sound::Lightning: {
        LowPass lp;
        return make(0.4f, [=](float t, float) mutable {
            float crackle = std::fmod(t * 47 + 3 * std::sin(t * 90), 1.f) < 0.35f ? 1.f : 0.15f;
            return lp.run(noise(), 7000) * crackle * std::exp(-t * 9) + 0.3f * tri(t * 110) * std::exp(-t * 12);
        });
    }
    case Sound::Shield: return make(0.6f, [](float t, float) { return (sine(t * 392) + 0.6f * sine(t * 588.5f) + 0.4f * sine(t * 1180)) * std::exp(-t * 6) * std::min(1.f, t * 60); });
    case Sound::Impact: return boom(0.4f, 70, 1400, 9);
    case Sound::IceImpact: return make(0.35f, [](float t, float) { return (sine(t * 2093) + sine(t * 2793) * 0.7f + sine(t * 3951) * 0.5f + noise() * 0.4f * std::exp(-t * 60)) * std::exp(-t * 16); });
    case Sound::Blast: return boom(0.8f, 55, 2200, 5);
    case Sound::Area: return boom(0.6f, 80, 3000, 7);
    case Sound::Heal: return notes({523, 659, 784}, 0.06f, 8);
    case Sound::Teleport: return make(0.45f, [ph = 0.f](float t, float dt) mutable { ph += (300 + 1500 * std::abs(t - 0.2f) * 4) * dt; return (sine(ph) + 0.4f * sine(ph * 1.5f)) * std::exp(-t * 6); });
    case Sound::Haste: return notes({440, 554, 659, 880}, 0.04f, 10);
    case Sound::MeteorFall: return make(0.7f, [ph = 0.f](float t, float dt) mutable { ph += (1400 - 1500 * t) * dt; return (sine(ph) * 0.5f + noise() * 0.15f) * std::min(1.f, t * 4); });
    case Sound::MeteorHit: return boom(0.9f, 45, 1600, 4.5f);
    case Sound::Nova: return make(0.9f, [](float t, float) { return (sine(t * 1568) + sine(t * 1976) + sine(t * 2349) * 0.6f + noise() * std::exp(-t * 10) * 1.2f) * std::exp(-t * 5); });
    case Sound::Freeze: return make(0.4f, [](float t, float) { return (sine(t * 3136) + sine(t * 2637)) * std::exp(-t * 12) + noise() * 0.5f * std::exp(-t * 40); });
    case Sound::Hurt: return sweep(0.16f, 330, 160, 14, true);
    case Sound::Death: return sweep(0.8f, 420, 60, 3.5f, true);
    case Sound::Kill: return notes({784, 1047}, 0.09f, 9);
    case Sound::Respawn: return notes({392, 523, 784}, 0.07f, 7);
    case Sound::Beep: return notes({523}, 0.1f, 12);
    case Sound::Go: return notes({1047}, 0.1f, 5);
    case Sound::Win: return notes({523, 659, 784, 1047}, 0.13f, 4);
    case Sound::Click: return notes({880}, 0.02f, 60);
    case Sound::BeamLoop: { // strained, slightly out of tune, with a buzz on top
        LowPass a;
        return makeLoop(2, [=](float t, float) mutable {
            float w = 0.4f * sine(t * 7);
            return (tri(t * 110 + w) + 0.7f * tri(t * 165.5f + w) + 0.45f * sine(t * 331 + 2 * sine(t * 23))) * (0.75f + 0.25f * sine(t * 13)) + a.run(noise(), 3000) * 0.5f * (0.5f + 0.5f * sine(t * 26));
        });
    }
    case Sound::LifeLoop: return makeLoop(2, [](float t, float) { // a soft chord that breathes
        return (sine(t * 262) + 0.8f * sine(t * 330 + 0.2f * sine(t * 5)) + 0.6f * sine(t * 392) + 0.25f * sine(t * 784) * (0.5f + 0.5f * sine(t * 3))) * (0.75f + 0.25f * sine(t * 2)); });
    case Sound::SprayLoop: {
        LowPass a, b;
        return makeLoop(1, [=](float t, float) mutable { return b.run(a.run(noise(), 2600), 2600) * (0.85f + 0.15f * sine(t * 9)); });
    }
    case Sound::ChargeLoop: return makeLoop(1, [](float t, float) { return (tri(t * 70) + 0.5f * tri(t * 105)) * (0.6f + 0.4f * sine(t * 20)); });
    // ---- layered: each of these is built from a sharp start, a body and a tail
    case Sound::FireCast: { // ignition: a dull whump, then a rush of air that closes down
        LowPass a, b;
        float ph = 0;
        return make(0.75f, [=](float t, float dt) mutable {
            ph += (70 + 90 * std::exp(-t * 16)) * dt;
            float rush = a.run(b.run(noise(), 500 + 5200 * std::exp(-t * 7)), 3800);
            return sine(ph) * std::exp(-t * 11) * 0.9f + rush * std::min(1.f, t * 45) * std::exp(-t * 5) * 2.4f;
        });
    }
    case Sound::FireLoop: { // low roar, breathing hiss and irregular crackle
        LowPass low, low2, hiss, crack;
        float pop = 0;
        return makeLoop(3, [=](float t, float) mutable {
            float n = noise(), swell = 0.75f + 0.25f * sine(t * 1.67f) * sine(t * 2.33f + 0.2f);
            if (noise() > 0.9993f) pop = 1;
            pop *= 0.9955f;
            float roar = low2.run(low.run(n, 240), 320) * 7, h = hiss.run(n, 2100) * 0.55f;
            return roar * swell + h * (1.5f - swell) + crack.run(noise(), 5200) * pop * 1.5f;
        });
    }
    case Sound::FireEnd: { // a last breath of flame
        LowPass a;
        return make(0.55f, [=](float t, float) mutable { return a.run(noise(), 2600 * std::exp(-t * 6) + 160) * std::min(1.f, t * 60) * std::exp(-t * 6); });
    }
    case Sound::FireHit: { // sizzle
        LowPass a;
        return make(0.24f, [=](float t, float) mutable { float n = noise(); return (n - a.run(n, 1900)) * std::exp(-t * 15) * (0.6f + 0.4f * tri(t * 61)); });
    }
    case Sound::EarthCharge: { // grinding stone
        LowPass a, b, g;
        return makeLoop(2, [=](float t, float) mutable {
            float grind = 0.55f + 0.45f * tri(t * 13) * tri(t * 5.5f);
            return b.run(a.run(noise(), 420), 420) * 5 * grind + sine(t * 48) * 0.55f + g.run(noise(), 2300) * 0.3f * std::max(0.f, tri(t * 27));
        });
    }
    case Sound::EarthReady: { // the boulder locks together
        LowPass a;
        return make(0.5f, [=](float t, float) mutable { return a.run(noise(), 3200) * std::exp(-t * 70) * 1.6f + sine(t * 98) * std::exp(-t * 9) + (sine(t * 294) + 0.6f * sine(t * 441)) * 0.35f * std::exp(-t * 7); });
    }
    case Sound::EarthCast: { // heave: push of air, stone scrape, low knock
        LowPass a, b;
        float ph = 0;
        return make(0.55f, [=](float t, float dt) mutable {
            ph += (52 + 80 * std::exp(-t * 22)) * dt;
            float air = a.run(noise(), 300 + 1500 * std::exp(-(t - 0.07f) * (t - 0.07f) * 220));
            return sine(ph) * std::exp(-t * 8) * 1.2f + air * std::exp(-t * 7) * 2 + b.run(noise(), 2600) * std::exp(-t * 32) * 1.1f;
        });
    }
    case Sound::EarthFly: { // heavy tumbling whoosh
        LowPass a, b;
        return makeLoop(1, [=](float t, float) mutable { return b.run(a.run(noise(), 520), 700) * (0.45f + 0.55f * std::pow(0.5f + 0.5f * sine(t * 6), 2.f)); });
    }
    case Sound::EarthImpact: { // crack first, then the body, then rubble
        LowPass a, b, r;
        float ph = 0;
        return make(1.0f, [=](float t, float dt) mutable {
            ph += (58 + 130 * std::exp(-t * 26)) * dt;
            float crack = noise() * std::exp(-t * 95) * 1.5f;
            float body = a.run(noise(), 2600 * std::exp(-t * 11) + 220) * std::exp(-t * 8) * 2.6f;
            float rubble = b.run(noise(), 1500) * (noise() > 0.2f ? 1.f : 0.f) * std::exp(-t * 5) * std::min(1.f, t * 12) * 0.55f;
            return crack + sine(ph) * std::exp(-t * 6.5f) * 1.5f + body + r.run(rubble, 1800);
        });
    }
    case Sound::Debris: { // a handful of stones landing
        struct Tick { float at, hz, amp; };
        std::vector<Tick> ticks;
        for (int i = 0; i < 13; ++i) ticks.push_back({0.04f + 0.7f * std::pow(float(i) / 13, 0.8f) + 0.03f * noise(), 420 + 700 * std::abs(noise()), 0.4f + 0.6f * std::abs(noise())});
        LowPass a;
        return make(1.0f, [=](float t, float) mutable {
            float v = 0, n = a.run(noise(), 2400);
            for (const Tick& k : ticks)
                if (float u = t - k.at; u > 0 && u < 0.12f) v += (n * 1.3f + 0.35f * sine(u * k.hz)) * std::exp(-u * 60) * k.amp;
            return v * (1.1f - t);
        });
    }
    case Sound::Thump: { // felt more than heard; the harmonics keep it audible on small speakers
        float ph = 0;
        return make(0.5f, [=](float t, float dt) mutable {
            ph += (38 + 75 * std::exp(-t * 20)) * dt;
            return std::tanh(2.4f * sine(ph)) * std::exp(-t * 7.5f) * std::min(1.f, t * 400);
        });
    }
    case Sound::BodyHit: { // cloth and body
        LowPass a;
        float ph = 0;
        return make(0.22f, [=](float t, float dt) mutable { ph += (95 + 120 * std::exp(-t * 45)) * dt; return sine(ph) * std::exp(-t * 20) + a.run(noise(), 1300) * std::exp(-t * 34) * 1.8f; });
    }
    case Sound::HitConfirm: return make(0.12f, [](float t, float) { return (sine(t * 1318) + 0.5f * sine(t * 1976)) * std::exp(-t * 42) + noise() * std::exp(-t * 220) * 0.7f; });
    case Sound::Crumble: { // a body falling apart into embers or gravel
        LowPass a, b;
        return make(1.3f, [=](float t, float) mutable {
            float grains = noise() > 0.55f - 0.3f * std::exp(-t * 3) ? 1.f : 0.f;
            return a.run(noise(), 700 + 2600 * std::exp(-t * 3)) * (0.35f + 0.65f * b.run(grains, 260)) * std::min(1.f, t * 25) * std::exp(-t * 2.6f);
        });
    }
    case Sound::Ambience: { // night wind over the walls
        LowPass a, b, c;
        return makeLoop(9, [=](float t, float) mutable {
            float gust = 0.55f + 0.3f * sine(t / 9 * 2) + 0.15f * sine(t / 9 * 5 + 0.3f);
            return b.run(a.run(noise(), 190 + 260 * gust), 460) * 4 * gust + c.run(noise(), 1100) * 0.10f * gust * gust;
        });
    }
    // ---- elements
    case Sound::WaterCast: { // a gulp, then the splash
        LowPass a, b;
        float ph = 0;
        return make(0.6f, [=](float t, float dt) mutable {
            ph += (140 + 420 * std::exp(-(t - 0.09f) * (t - 0.09f) * 300)) * dt;
            float n = noise(), splash = a.run(n, 2600) - b.run(n, 420);
            return sine(ph) * std::exp(-t * 14) * 0.7f + splash * std::min(1.f, t * 22) * std::exp(-t * 7) * 1.7f;
        });
    }
    case Sound::WaterLoop: { // rushing water with bubbles in it
        LowPass a, b;
        float ph = 0, hz = 500, amp = 0;
        return makeLoop(3, [=](float t, float dt) mutable {
            float n = noise();
            if (noise() > 0.9988f) hz = 380 + 700 * std::abs(noise()), amp = 1;
            amp *= 0.9985f;
            hz *= 1.00006f;
            ph += hz * dt;
            return (a.run(n, 1900) - b.run(n, 260)) * (1.5f + 0.3f * sine(t * 3)) + sine(ph) * amp * 0.28f;
        });
    }
    case Sound::WaterHit: {
        LowPass a, b;
        float ph = 0;
        return make(0.32f, [=](float t, float dt) mutable { float n = noise(); ph += (700 - 1500 * t) * dt; return (a.run(n, 3200) - b.run(n, 600)) * std::exp(-t * 16) * 1.8f + sine(ph) * std::exp(-t * 24) * 0.5f; });
    }
    case Sound::ColdLoop: { // thin icy wind
        LowPass a, b, c;
        return makeLoop(4, [=](float t, float) mutable {
            float n = noise(), howl = 900 + 350 * sine(t * 0.75f) + 200 * sine(t * 1.75f);
            float band = a.run(n, howl) - b.run(n, howl * 0.72f);
            return band * 6 + (n - c.run(n, 6500)) * 0.10f * (0.6f + 0.4f * sine(t * 4.25f));
        });
    }
    case Sound::ColdHit: { // frost creeping: many tiny cracks
        LowPass a;
        float amp = 0;
        return make(0.45f, [=](float t, float) mutable {
            if (std::abs(noise()) > 0.9965f - 0.004f * std::exp(-t * 8)) amp = 1;
            amp *= 0.985f;
            float n = noise();
            return (n - a.run(n, 3800)) * amp * std::exp(-t * 5) + (sine(t * 2960) + 0.6f * sine(t * 4430)) * 0.12f * std::exp(-t * 14);
        });
    }
    case Sound::ArcaneCast: { // swells backwards, then snaps
        LowPass a;
        float ph = 0;
        return make(0.6f, [=](float t, float dt) mutable {
            ph += (180 + 520 * std::min(1.f, t * 6)) * dt;
            float env = t < 0.14f ? t / 0.14f * t / 0.14f : std::exp(-(t - 0.14f) * 8);
            return (tri(ph) + 0.7f * sine(ph * 1.414f + 0.8f * sine(ph * 0.5f)) + 0.6f * sine(ph * 0.25f)) * env + a.run(noise(), 2500) * env * 0.4f;
        });
    }
    case Sound::ArcaneHit: {
        LowPass a;
        return make(0.35f, [=](float t, float) mutable { return (sine(t * 233 + 1.8f * sine(t * 329)) + 0.5f * tri(t * 699)) * std::exp(-t * 13) + a.run(noise(), 2600) * std::exp(-t * 35); });
    }
    case Sound::LifeCast: return make(0.9f, [](float t, float) { // three soft bells
        float v = 0;
        for (int i = 0; i < 3; ++i)
            if (float u = t - 0.07f * float(i); u > 0) { float f = i == 0 ? 392.f : i == 1 ? 523.f : 659.f; v += (sine(u * f) + 0.35f * sine(u * f * 2.76f) * std::exp(-u * 9)) * std::exp(-u * 5) * std::min(1.f, u * 80); }
        return v; });
    case Sound::LightningCast: { // whip crack, tearing air, a short roll of thunder
        LowPass a, b, c;
        float ph = 0;
        return make(0.9f, [=](float t, float dt) mutable {
            float n = noise(), tear = std::fmod(t * 71 + 2 * std::sin(t * 131), 1.f) < 0.4f ? 1.f : 0.12f;
            ph += (46 + 90 * std::exp(-t * 20)) * dt;
            return n * std::exp(-t * 110) * 0.6f + a.run(n, 7500) * tear * std::exp(-t * 9) * 1.1f + c.run(b.run(n, 300), 300) * 5 * std::exp(-t * 4.5f) * std::min(1.f, t * 30) + sine(ph) * std::exp(-t * 9) * 0.7f;
        });
    }
    case Sound::LightningHit: {
        LowPass a;
        return make(0.3f, [=](float t, float) mutable { float gate = tri(t * 120) > 0.1f ? 1.f : 0.2f, n = noise(); return (n - a.run(n, 1400)) * gate * std::exp(-t * 15) + 0.35f * tri(t * 100) * std::exp(-t * 18); });
    }
    case Sound::ArcLoop: { // electric crackle over a hum
        LowPass a;
        float amp = 0;
        return makeLoop(2, [=](float t, float) mutable {
            if (noise() > 0.9982f) amp = 0.5f + 0.5f * std::abs(noise());
            amp *= 0.994f;
            float n = noise();
            return (n - a.run(n, 1800)) * amp * 1.3f + (tri(t * 100) + 0.5f * tri(t * 200)) * 0.13f;
        });
    }
    case Sound::IceCast: { // a volley of glassy whistles
        LowPass a;
        return make(0.45f, [=](float t, float) mutable {
            float v = 0, n = noise();
            for (int i = 0; i < 4; ++i)
                if (float u = t - 0.022f * float(i); u > 0) v += sine(u * (2300.f + 310.f * float(i)) - 900 * u * u) * std::exp(-u * 20) * 0.35f;
            return v + (n - a.run(n, 1700)) * std::exp(-t * 17) * 0.9f;
        });
    }
    case Sound::IceCharge: { // glass under tension
        LowPass a;
        float amp = 0;
        return makeLoop(2, [=](float t, float) mutable {
            if (noise() > 0.9993f) amp = 1;
            amp *= 0.99f;
            float n = noise();
            return (sine(t * 880) + 0.7f * sine(t * 1108.5f) + 0.4f * sine(t * 1760)) * 0.22f * (0.7f + 0.3f * sine(t * 6)) + (n - a.run(n, 3500)) * amp * 0.8f;
        });
    }
    case Sound::IceShatter: { // breaking glass, pieces ring on
        struct Piece { float at, hz; };
        std::vector<Piece> p;
        for (int i = 0; i < 9; ++i) p.push_back({0.16f * std::abs(noise()) * (i > 2 ? 1.f : 0.1f), 1900 + 3200 * std::abs(noise())});
        LowPass a;
        return make(0.6f, [=](float t, float) mutable {
            float n = noise(), v = (n - a.run(n, 2200)) * std::exp(-t * 26) * 0.8f + sine(t * 190) * std::exp(-t * 30) * 0.6f;
            for (const Piece& k : p)
                if (float u = t - k.at; u > 0) v += sine(u * k.hz) * std::exp(-u * 17) * 0.24f;
            return v;
        });
    }
    case Sound::ShieldUp: { // struck gold: a gong-like fifth with a rising shimmer
        return make(0.9f, [](float t, float) {
            float body = sine(t * 294) + 0.7f * sine(t * 441) + 0.5f * sine(t * 812) * std::exp(-t * 5) + 0.35f * sine(t * 1176) * std::exp(-t * 8);
            return body * std::exp(-t * 4.5f) * std::min(1.f, t * 50) + sine(t * (900 + 900 * t)) * 0.22f * std::exp(-t * 6);
        });
    }
    case Sound::ShieldHit: return make(0.5f, [](float t, float) { return (sine(t * 587) + 0.8f * sine(t * 1631) * std::exp(-t * 9) + 0.6f * sine(t * 2390) * std::exp(-t * 16)) * std::exp(-t * 9) + noise() * std::exp(-t * 130) * 0.7f; });
    case Sound::WallGrow: { // the ground breaks open
        LowPass a, b;
        float ph = 0;
        return make(0.8f, [=](float t, float dt) mutable {
            ph += (44 + 50 * t) * dt;
            float grind = 0.5f + 0.5f * tri(t * 31), rise = std::min(1.f, t * 9);
            return b.run(a.run(noise(), 900), 1300) * 3 * grind * rise * std::exp(-t * 4.5f) + sine(ph) * rise * std::exp(-t * 5) + noise() * 0.6f * std::exp(-std::abs(t - 0.16f) * 60);
        });
    }
    case Sound::FreezeSolid: { // everything locks at once
        LowPass a;
        return make(0.7f, [=](float t, float) mutable {
            float n = noise();
            return (n - a.run(n, 2800)) * std::exp(-t * 34) * 0.7f + (sine(t * 1245) + sine(t * 1865) * 0.8f + sine(t * 2794) * 0.6f) * 0.35f * std::exp(-t * 7) + sine(t * 82) * std::exp(-t * 16);
        });
    }
    case Sound::TeleportOut: { // sucked away
        LowPass a;
        float ph = 0;
        return make(0.35f, [=](float t, float dt) mutable { ph += (1500 * std::exp(-t * 9) + 70) * dt; float env = std::min(1.f, t * 10) * (1 - t / 0.35f); return sine(ph) * env + a.run(noise(), 400 + 9000 * t) * env * 1.1f; });
    }
    case Sound::TeleportIn: { // a thunderclap with a violet tail
        LowPass a, b;
        float ph = 0;
        return make(1.0f, [=](float t, float dt) mutable {
            ph += (50 + 140 * std::exp(-t * 18)) * dt;
            float n = noise();
            return n * std::exp(-t * 90) * 0.7f + sine(ph) * std::exp(-t * 7) * 1.2f + a.run(n, 5200) * std::exp(-t * 12) + sine(t * 415 + 1.5f * sine(t * 277)) * 0.35f * std::exp(-t * 5) + b.run(n, 260) * 4 * std::exp(-t * 5);
        });
    }
    case Sound::HasteUp: { // wind and a quick run upwards
        LowPass a;
        float ph = 0;
        return make(0.7f, [=](float t, float dt) mutable { ph += 220 * std::pow(2.f, std::floor(std::min(t, 0.32f) * 25) * 0.25f) * dt; return tri(ph) * 0.5f * std::min(1.f, t * 60) * std::exp(-t * 4) + a.run(noise(), 600 + 5000 * t) * std::min(1.f, t * 8) * std::exp(-t * 5) * 1.6f; });
    }
    case Sound::MeteorCall: { // a deep horn from the sky
        LowPass a;
        return make(1.8f, [=](float t, float) mutable {
            float env = std::min(1.f, t * 4) * std::exp(-t * 1.6f), w = 0.25f * sine(t * 5);
            return (tri(t * 55 + w) + 0.8f * tri(t * 82.5f + w) + 0.5f * tri(t * 110.4f)) * env + a.run(noise(), 220) * 5 * env;
        });
    }
    case Sound::NovaBig: { // the air falls silent, then rings
        LowPass a;
        float ph = 0;
        return make(1.6f, [=](float t, float dt) mutable {
            ph += (40 + 170 * std::exp(-t * 14)) * dt;
            float n = noise();
            return sine(ph) * std::exp(-t * 5) * 1.5f + (n - a.run(n, 2400)) * std::exp(-t * 9) * 1.1f + (sine(t * 1047) + sine(t * 1568) * 0.8f + sine(t * 2093) * 0.6f + sine(t * 2637) * 0.4f) * 0.28f * std::exp(-t * 3) * std::min(1.f, t * 25);
        });
    }
    // ---- the element queue: short, quiet and all different
    case Sound::AddWater: return make(0.16f, [ph = 0.f](float t, float dt) mutable { ph += (420 + 5200 * t) * dt; return sine(ph) * std::exp(-t * 26) * std::min(1.f, t * 300); }); // drop
    case Sound::AddLife: return make(0.35f, [](float t, float) { return (sine(t * 784) + 0.4f * sine(t * 1568) + 0.2f * sine(t * 2163) * std::exp(-t * 20)) * std::exp(-t * 11) * std::min(1.f, t * 120); }); // small bell
    case Sound::AddShield: return make(0.3f, [](float t, float) { return (sine(t * 440) + 0.8f * sine(t * 1213) * std::exp(-t * 14) + 0.5f * sine(t * 1870) * std::exp(-t * 22)) * std::exp(-t * 13); }); // tapped metal
    case Sound::AddCold: return make(0.22f, [](float t, float) { return (sine(t * 2349) + 0.7f * sine(t * 3322) + noise() * 0.5f * std::exp(-t * 200)) * std::exp(-t * 24); }); // ice
    case Sound::AddLightning: {
        LowPass a;
        return make(0.14f, [=](float t, float) mutable { float n = noise(), gate = tri(t * 170) > 0 ? 1.f : 0.15f; return (n - a.run(n, 1600)) * gate * std::exp(-t * 26) + 0.4f * tri(t * 150) * std::exp(-t * 40); });
    }
    case Sound::AddArcane: return make(0.3f, [](float t, float) { return sine(t * 311 + 1.6f * sine(t * 440)) * std::min(1.f, t * 14) * std::exp(-t * 13); }); // hollow hum
    case Sound::AddEarth: {
        LowPass a;
        return make(0.2f, [=, ph = 0.f](float t, float dt) mutable { ph += (110 + 120 * std::exp(-t * 60)) * dt; return sine(ph) * std::exp(-t * 26) + a.run(noise(), 1500) * std::exp(-t * 60) * 1.6f; });
    }
    case Sound::AddFire: {
        LowPass a, b;
        return make(0.26f, [=](float t, float) mutable { return b.run(a.run(noise(), 900 + 2600 * std::exp(-t * 18)), 3000) * std::min(1.f, t * 70) * std::exp(-t * 15); }); // puff
    }
    case Sound::MergeSteam: {
        LowPass a, b;
        return make(0.45f, [=, ph = 0.f](float t, float dt) mutable { float n = noise(); ph += (300 + 1100 * t) * dt; return (b.run(n, 5200) - a.run(n, 1500)) * std::min(1.f, t * 25) * std::exp(-t * 9) * 1.5f + sine(ph) * std::exp(-t * 14) * 0.6f; });
    }
    case Sound::MergeIce: return make(0.45f, [](float t, float) {
        float v = 0;
        for (int i = 0; i < 4; ++i)
            if (float u = t - 0.035f * float(i); u > 0) v += sine(u * (1760.f + 440.f * float(i))) * std::exp(-u * 20) * 0.5f;
        return v + noise() * std::exp(-t * 90) * 0.5f; });
    case Sound::Cancel: { // two things blow each other out
        LowPass a;
        return make(0.28f, [=, ph = 0.f](float t, float dt) mutable { ph += (620 * std::exp(-t * 9) + 90) * dt; return tri(ph) * std::exp(-t * 16) * 0.8f + a.run(noise(), 1700) * std::min(1.f, t * 40) * std::exp(-t * 13); });
    }
    // ---- moments
    case Sound::Deny: { // dull double knock
        LowPass a;
        return make(0.2f, [=](float t, float) mutable { float u = t > 0.075f ? t - 0.075f : t; return a.run(tri(t * (t > 0.075f ? 131.f : 165.f)), 900) * std::exp(-u * 45); });
    }
    case Sound::ChargeReady: return make(0.4f, [](float t, float) { return (sine(t * 587) + 0.7f * sine(t * 880) + 0.35f * sine(t * 1760) * std::exp(-t * 14)) * std::exp(-t * 11) * std::min(1.f, t * 200) + noise() * std::exp(-t * 160) * 0.35f; });
    case Sound::MultiKill: return notes({784, 988, 1319}, 0.065f, 7);
    case Sound::Heartbeat: return make(0.42f, [](float t, float) { float u = t > 0.16f ? t - 0.16f : t; return std::tanh(2 * sine(u * (62 - 40 * u))) * std::exp(-u * 20) * (t > 0.16f ? 0.7f : 1.f); });
    case Sound::Lose: return notes({440, 415, 330}, 0.19f, 4);
    case Sound::FinalBlow: { // a deep strike that rings out
        LowPass a;
        return make(2.2f, [=, ph = 0.f](float t, float dt) mutable {
            ph += (36 + 90 * std::exp(-t * 12)) * dt;
            return std::tanh(2 * sine(ph)) * std::exp(-t * 2.6f) + a.run(noise(), 3000 * std::exp(-t * 5) + 120) * std::exp(-t * 4) * 1.3f + (sine(t * 147) + 0.6f * sine(t * 220.5f)) * 0.3f * std::exp(-t * 1.6f) * std::min(1.f, t * 6);
        });
    }
    case Sound::Step: {
        LowPass a;
        return make(0.09f, [=](float t, float) mutable { return a.run(noise(), 650) * std::exp(-t * 60) * std::min(1.f, t * 200) + 0.35f * sine(t * 95) * std::exp(-t * 55); });
    }
    case Sound::StepWater: { // a small splash
        LowPass a, b;
        return make(0.22f, [=](float t, float) mutable { float n = noise(); return (a.run(n, 2400) - b.run(n, 500)) * std::exp(-t * 22) * std::min(1.f, t * 60) + 0.25f * sine(t * (320 + 900 * t)) * std::exp(-t * 26); });
    }
    // ---- the places. Loops of several seconds; single sounds sit at fixed times and die away before the loop closes
    case Sound::AmbienceWater: { // water trickling through old stone, drops with an echo
        LowPass a, b, c;
        return makeLoop(11, [=](float t, float) mutable {
            float n = noise(), x = (a.run(n, 1500) - b.run(n, 420)) * (0.32f + 0.10f * sine(t / 11 * 3) + 0.06f * sine(t / 11 * 14)) + c.run(noise(), 160) * 1.3f;
            const float at[] = {0.7f, 2.9f, 3.4f, 5.6f, 7.7f, 9.1f}, hz[] = {980, 1320, 1120, 860, 1480, 1040};
            for (int i = 0; i < 6; ++i)
                for (int e = 0; e < 3; ++e)
                    if (float s = t - at[i] - 0.19f * float(e); s > 0) x += sine(s * hz[i] * (1 + 0.9f * std::min(s, 0.05f))) * std::exp(-s * 17) * 0.34f * std::pow(0.45f, float(e));
            return x;
        });
    }
    case Sound::AmbienceGarden: { // crickets in the grass, leaves, a distant bell
        LowPass a, b;
        return makeLoop(14, [=](float t, float) mutable {
            float leaves = a.run(noise(), 900) * (0.35f + 0.25f * sine(t / 14 * 3) * sine(t / 14 * 5)) + b.run(noise(), 220) * 0.8f;
            float x = leaves;
            for (int i = 0; i < 3; ++i) {
                float rate = 1.5f + 0.5f * float(i), p = t * rate + 0.3f * float(i), k = p - std::floor(p);
                float chirp = k < 0.35f ? std::pow(std::max(0.f, sine(k * 14)), 2.f) * (1 - k / 0.35f) : 0;
                x += sine(t * (3900 + 340 * float(i))) * chirp * (0.05f + 0.03f * sine(t / 14 * float(i + 1)));
            }
            for (float start : {1.5f, 4.2f})
                if (float s = t - start; s > 0) x += (sine(s * 196) + 0.6f * sine(s * 471) + 0.4f * sine(s * 392.7f) + 0.25f * sine(s * 823)) * std::exp(-s * 0.95f) * std::min(1.f, s * 60) * 0.16f;
            return x;
        });
    }
    case Sound::AmbienceCave: { // deep hum of the rock, ringing crystals
        LowPass a, b;
        return makeLoop(12, [=](float t, float) mutable {
            float x = b.run(a.run(noise(), 130), 130) * 5 + 0.22f * sine(t * 55) * (0.7f + 0.3f * sine(t / 12 * 2)) + 0.14f * sine(t * 82.5f) * (0.6f + 0.4f * sine(t / 12 * 3));
            const float at[] = {0.6f, 2.1f, 4.7f, 5.3f, 7.4f, 8.9f}, hz[] = {1174.7f, 880, 1318.5f, 1760, 987.8f, 1480};
            for (int i = 0; i < 6; ++i)
                if (float s = t - at[i]; s > 0) x += (sine(s * hz[i]) + 0.5f * sine(s * hz[i] * 2.76f) * std::exp(-s * 5)) * std::exp(-s * 1.9f) * std::min(1.f, s * 30) * 0.10f;
            return x;
        });
    }
    case Sound::AmbienceHeights: { // wind howling around high walls, a flag
        LowPass a, b, c, d;
        Samples s = makeLoop(13, [=](float t, float) mutable {
            float gust = 0.5f + 0.3f * sine(t / 13 * 2) + 0.2f * sine(t / 13 * 5 + 0.2f), n = noise();
            float hz = 420 + 260 * gust, howl = a.run(n, hz * 1.12f) - b.run(n, hz * 0.9f);
            float flap = std::pow(std::max(0.f, sine(t / 13 * 46 + 0.6f * sine(t / 13 * 7))), 8.f) * gust;
            return howl * 2.6f * gust * gust + c.run(noise(), 210) * 3 * gust + d.run(noise(), 700) * flap * 0.9f;
        });
        for (float& x : s) x *= 0.38f; // stays in the background, quieter than the other places
        return s;
    }
    case Sound::AmbienceLava: { // thick bubbling and a deep rumble
        LowPass a, b, c;
        return makeLoop(12, [=](float t, float) mutable {
            float x = b.run(a.run(noise(), 90), 90) * 7 * (0.8f + 0.2f * sine(t / 12 * 3)) + c.run(noise(), 380) * 0.45f * (0.6f + 0.4f * sine(t / 12 * 7));
            const float at[] = {0.4f, 1.5f, 1.9f, 3.6f, 4.8f, 5.1f, 6.9f, 8.3f, 8.8f, 10.2f}, hz[] = {92, 120, 78, 105, 84, 132, 96, 74, 118, 88};
            for (int i = 0; i < 10; ++i)
                if (float s = t - at[i]; s > 0) x += sine(s * hz[i] * (1 + 2.2f * std::min(s, 0.16f))) * std::exp(-s * 13) * std::min(1.f, s * 40) * 0.5f;
            return x;
        });
    }
    case Sound::AmbienceSnow: { // soft, thin wind and now and then a groan of the ice
        LowPass a, b, c;
        return makeLoop(14, [=](float t, float) mutable {
            float gust = 0.55f + 0.25f * sine(t / 14 * 2) + 0.2f * sine(t / 14 * 5 + 0.3f), n = noise(), hz = 700 + 500 * gust;
            float x = (a.run(n, hz * 1.1f) - b.run(n, hz * 0.92f)) * 2.2f * gust * gust + c.run(noise(), 260) * 1.6f * gust;
            for (float start : {3.1f, 8.6f})
                if (float s = t - start; s > 0) x += (sine(s * (150 - 34 * std::min(s, 1.f))) + 0.5f * sine(s * (311 - 90 * std::min(s, 1.f)))) * std::exp(-s * 2.6f) * std::min(1.f, s * 25) * 0.22f;
            return x;
        });
    }
    case Sound::AmbienceField: { // wind in the wheat, evening crickets, a creaking windmill
        LowPass a, b, c;
        return makeLoop(13, [=](float t, float) mutable {
            float gust = 0.5f + 0.3f * sine(t / 13 * 2) + 0.2f * sine(t / 13 * 3 + 0.4f), n = noise();
            float x = (a.run(n, 3600) - b.run(n, 1100)) * 0.7f * gust * gust + c.run(noise(), 300) * 0.9f;
            float p = t * 26 / 13, k = p - std::floor(p);
            x += k < 0.45f ? sine(t * 4300) * std::pow(std::max(0.f, sine(k * 18)), 2.f) * 0.045f : 0.f;
            for (float start : {1.2f, 5.6f, 9.9f})
                if (float s = t - start; s > 0 && s < 0.7f) x += tri(s * (210 + 60 * s) + 0.3f * sine(s * 31)) * sine(s / 1.4f) * 0.07f;
            return x;
        });
    }
    case Sound::Fall: { // whistling down into the deep
        LowPass a;
        return make(1.5f, [=, ph = 0.f](float t, float dt) mutable { ph += 900 * std::exp(-t * 1.5f) * dt; return (sine(ph) * 0.6f + a.run(noise(), 900) * 0.5f) * std::exp(-t * 2.4f) * std::min(1.f, t * 12); });
    }
    case Sound::Splash: {
        LowPass a, b;
        return make(0.9f, [=](float t, float) mutable { float n = noise(); return (a.run(n, 2800 * std::exp(-t * 2) + 300) - b.run(n, 180)) * std::exp(-t * 5.5f) * std::min(1.f, t * 70) + 0.55f * sine(t * (190 - 110 * t)) * std::exp(-t * 11); });
    }
    case Sound::LavaBurst: { // a heavy gulp, then hissing
        LowPass a, b;
        return make(1.3f, [=](float t, float) mutable { float n = noise(); return std::tanh(2.2f * sine(t * (95 - 34 * t))) * std::exp(-t * 6) + (n - a.run(n, 2600)) * 0.35f * std::exp(-t * 2.6f) * std::min(1.f, t * 9) + b.run(noise(), 420) * 1.2f * std::exp(-t * 7); });
    }
    case Sound::PointTaken: return notes({392, 523, 784}, 0.11f, 4);
    case Sound::PointLost: return notes({466, 349}, 0.15f, 4.5f);
    case Sound::BeamBounce: // struck crystal, bent upwards
        return make(0.55f, [ph = 0.f](float t, float dt) mutable { ph += (990 + 420 * (1 - std::exp(-t * 14))) * dt; return (sine(ph) + 0.6f * sine(ph * 2.41f) * std::exp(-t * 9) + 0.35f * sine(ph * 3.83f) * std::exp(-t * 18)) * std::exp(-t * 7) + noise() * std::exp(-t * 120) * 0.5f; });
    case Sound::BounceLoop: return makeLoop(2, [](float t, float) { // a wet finger on glass
        return (sine(t * 1245 + 0.5f * sine(t * 6)) + 0.6f * sine(t * 1868 + 0.4f * sine(t * 9)) + 0.25f * sine(t * 2790)) * (0.7f + 0.3f * sine(t * 11)); });
    case Sound::Bell: // a large, cracked church bell
        return make(4.5f, [](float t, float) {
            const float hit = std::min(1.f, t * 400);
            float s = 0;
            for (auto [f, a, d] : {std::array{0.5f, 0.55f, 0.55f}, {1.f, 1.f, 0.9f}, {1.19f, 0.55f, 1.2f}, {1.5f, 0.35f, 1.6f}, {2.f, 0.6f, 1.9f}, {2.51f, 0.28f, 2.8f}, {3.01f, 0.2f, 3.8f}, {4.17f, 0.12f, 6.f}})
                s += a * sine(t * 147 * f) * std::exp(-t * d);
            return s * hit * (0.93f + 0.07f * sine(t * 4.3f));
        });
    case Sound::Rise: { // earth moves, then stones roll off
        LowPass a, b;
        return make(1.8f, [=](float t, float) mutable {
            const float grow = std::min(1.f, t / 1.4f), grains = noise() > 0.9f - 0.35f * grow ? 1.f : 0.f;
            return (a.run(noise(), 120 + 160 * grow) * 3.2f + b.run(grains, 900) * 0.8f * grow + 0.25f * sine(t * (48 + 14 * grow))) * grow * (1 - std::exp(-(1.8f - t) * 7));
        });
    }
    case Sound::Bones: { // a skeleton falls apart: dry knocks of different lengths
        struct Knock { float at, pitch, loud; };
        std::array<Knock, 13> k{};
        for (size_t i = 0; i < k.size(); ++i) k[i] = {0.055f * float(i) + 0.03f * std::abs(noise()) + 0.0035f * float(i * i), 480 + 900 * std::abs(noise()), (1 - 0.055f * float(i)) * (0.55f + 0.45f * std::abs(noise()))};
        return make(1.5f, [=](float t, float) {
            float s = 0;
            for (const Knock& x : k)
                if (const float q = t - x.at; q > 0) s += x.loud * (sine(q * x.pitch) + 0.5f * sine(q * x.pitch * 2.73f)) * std::exp(-q * 48);
            return s;
        });
    }
    case Sound::LichRage: { // a hollow howl that falls
        LowPass a, b;
        return make(2.2f, [=, ph = 0.f](float t, float dt) mutable {
            ph += (210 - 95 * std::min(1.f, t / 1.6f) + 12 * sine(t * 6.5f)) * dt;
            const float voice = std::tanh(2.5f * sine(ph) + 1.2f * sine(ph * 1.502f)) + 0.6f * sine(ph * 0.5f);
            return (b.run(voice, 900) + a.run(noise(), 1500) * 0.5f) * std::min(1.f, t * 9) * std::exp(-t * 1.5f);
        });
    }
    case Sound::Dawn: return notes({294, 370, 440, 587}, 0.16f, 2.6f); // the wave is over
    case Sound::FoeThrower: { // draws breath, then a hollow grunt
        LowPass a, b;
        return make(0.75f, [=, ph = 0.f](float t, float dt) mutable {
            ph += (74 + 58 * std::min(1.f, t / 0.5f)) * dt;
            const float voice = std::tanh(3 * tri(ph) + 1.5f * sine(ph * 2.02f));
            return (b.run(voice, 520 + 700 * t) + a.run(noise(), 1100) * 0.6f) * std::min(1.f, t * 6) * (1 - std::pow(t / 0.75f, 5.f));
        });
    }
    case Sound::FoeFrost: { // a cold breath with glass in it
        LowPass a, b;
        return make(0.9f, [=](float t, float) mutable {
            const float n = noise(), breath = (a.run(n, 5200) - b.run(n, 1500 + 1500 * t)) * std::sin(kPi * t / 0.9f);
            float glass = 0;
            for (int i = 0; i < 5; ++i)
                if (const float q = t - 0.13f * float(i); q > 0) glass += sine(q * (1860 + 410 * float(i * 3 % 5))) * std::exp(-q * 13);
            return breath * 1.1f + glass * 0.28f;
        });
    }
    case Sound::FoeBulwark: // iron on iron
        return make(0.8f, [](float t, float) {
            float s = 0;
            for (auto [f, d] : {std::pair{212.f, 7.f}, {347.f, 8.f}, {561.f, 10.f}, {913.f, 13.f}, {1487.f, 18.f}}) {
                s += sine(t * f) * std::exp(-t * d);
                if (const float q = t - 0.16f; q > 0) s += 0.7f * sine(q * f * 0.94f) * std::exp(-q * d);
            }
            return s * std::min(1.f, t * 500);
        });
    case Sound::FoeSapper: // a rattling chuckle
        return make(0.62f, [ph = 0.f](float t, float dt) mutable {
            const float k = t * 9 - std::floor(t * 9);
            ph += (430 - 190 * k - 90 * t) * dt;
            return std::tanh(2 * tri(ph)) * std::exp(-k * 4.5f) * std::min(1.f, k * 18) * (1 - 0.8f * t);
        });
    case Sound::LichCast: { // two voices that do not agree
        LowPass a, b;
        return make(1.2f, [=, p = 0.f, q = 0.f](float t, float dt) mutable {
            p += (138 + 26 * t) * dt, q += (147 - 18 * t) * dt;
            const float n = noise();
            return (b.run(std::tanh(2 * sine(p) + 2 * tri(q)), 760) + a.run(n, 3200) * 0.35f * std::abs(sine(t * 5.5f))) * std::pow(std::sin(kPi * std::min(1.f, t / 1.2f)), 0.7f);
        });
    }
    case Sound::LichCall: { // the dead answer
        LowPass a;
        return makeLoop(3, [=](float t, float) mutable {
            float s = 0;
            for (float f : {98.f, 104.f, 147.f, 156.f, 196.f}) s += tri(t * f + 0.6f * sine(t * 2 / 3 + f)) * (0.7f + 0.3f * sine(t / 3 * 2 + f * 0.37f));
            return a.run(s, 620) + 0.12f * noise() * (0.5f + 0.5f * sine(t * 4 / 3));
        });
    }
    case Sound::BoneStep: return make(0.08f, [](float t, float) { return (sine(t * 640) + 0.6f * sine(t * 1530)) * std::exp(-t * 85) * std::min(1.f, t * 900) + noise() * std::exp(-t * 160) * 0.3f; });
    case Sound::Incoming: { // something is on its way
        LowPass a, b;
        return make(0.7f, [=, ph = 0.f](float t, float dt) mutable {
            const float k = t / 0.7f, n = noise(), hz = 700 + 2100 * std::sin(kPi * std::pow(k, 1.6f));
            ph += (330 + 260 * std::sin(kPi * k)) * dt;
            return ((a.run(n, hz * 1.3f) - b.run(n, hz * 0.7f)) * 1.6f + 0.16f * tri(ph)) * std::pow(std::sin(kPi * std::pow(k, 1.5f)), 1.5f);
        });
    }
    case Sound::Page: { // an old page is turned
        LowPass a, b;
        return make(0.24f, [=](float t, float) mutable { const float n = noise(); return (a.run(n, 1400 + 9000 * t) - b.run(n, 600)) * std::sin(kPi * std::min(1.f, t / 0.24f)) * (0.6f + 0.4f * std::abs(sine(t * 19))); });
    }
    default: return Samples(100, 0.f);
    }
}
bool isUi(Sound s) { return s == Sound::Click || s == Sound::Beep || s == Sound::Go || s == Sound::Win || s == Sound::Queue || s == Sound::Merge || s == Sound::QueueFull || (s >= Sound::AddWater && s <= Sound::Cancel) || s == Sound::Deny || s == Sound::Lose || s == Sound::MultiKill || s == Sound::Kill || s == Sound::PointTaken || s == Sound::PointLost || s == Sound::Bell || s == Sound::Dawn || s == Sound::Page; }
} // namespace

// ---------------------------------------------------------------- mixing

struct Audio::Impl {
    static constexpr uint32_t kBlock = 512;
    std::array<Samples, size_t(Sound::Count)> bank;
    std::vector<Voice> voices;
    std::mutex mutex;
    ma_device device{};
    bool running = false;
    int dropped = 0;
    float master = 1, effects = 1, ui = 1;
    vec2 listener{0};
    float duck = 0, duckRate = 1; // 0 = normal, 1 = loops silent
    Music music{std::random_device{}()};
    std::thread making, preparing; // the bank, and the notes of the music
    std::atomic<float> musicVolume{0}; // with the master volume
    std::array<float, kBlock * 2> score{};
    float musicGain = 0; // what was heard last
    MakeRoom room;

    void gains(vec2 pos, float vol, float& l, float& r) const {
        vec2 d = pos - listener;
        float dist = glm::length(d);
        float g = vol * effects / (1 + std::max(0.f, dist - 5) * 0.12f);
        float pan = glm::clamp(d.x / 18, -0.8f, 0.8f);
        l = g * std::sqrt(0.5f * (1 - pan));
        r = g * std::sqrt(0.5f * (1 + pan));
    }
    void mix(float* out, uint32_t frames) {
        for (uint32_t done = 0; done < frames; done += kBlock) mixBlock(out + done * 2, std::min(kBlock, frames - done));
    }
    void mixBlock(float* out, uint32_t frames) {
        const bool playing = musicVolume > 0 || musicGain > 0;
        if (playing) { // it has voices of its own, so it never takes the place of an effect
            score.fill(0);
            music.render(score.data(), frames, 1);
        }
        std::lock_guard lock(mutex);
        duck = std::max(0.f, duck - duckRate * float(frames) / kRate);
        float open = 1 - duck * (2 - duck) * 0.9f;
        for (Voice& v : voices) {
            const Samples& s = *v.samples;
            float loopGain = v.key >= 0 ? open : 1.f;
            float stepL = (v.left * loopGain - v.curL) / float(frames), stepR = (v.right * loopGain - v.curR) / float(frames);
            if (v.key < 0) { // one-shots start at full volume
                v.curL = v.left;
                v.curR = v.right;
                stepL = stepR = 0;
            }
            for (uint32_t i = 0; i < frames; ++i) {
                size_t k = size_t(v.pos);
                if (k + 1 >= s.size()) {
                    if (v.key < 0) {
                        v.alive = false;
                        break;
                    }
                    v.pos = 0;
                    k = 0;
                }
                float f = float(v.pos - double(k)), x = s[k] * (1 - f) + s[k + 1] * f;
                v.curL += stepL;
                v.curR += stepR;
                out[i * 2] += x * v.curL;
                out[i * 2 + 1] += x * v.curR;
                v.pos += v.rate;
            }
            if (v.key >= 0 && v.left == 0 && v.right == 0) v.alive = false; // faded out
        }
        std::erase_if(voices, [](const Voice& v) { return !v.alive; });
        float peak = 0;
        for (uint32_t i = 0; i < frames * 2; ++i) peak = std::max(peak, std::abs(out[i] *= master));
        const float space = room.run(peak, float(frames) / kRate);
        if (playing) {
            const float target = musicVolume * space * (1 - 0.6f * duck), step = (target - musicGain) / float(frames);
            for (uint32_t i = 0; i < frames; ++i) {
                musicGain += step;
                out[i * 2] += score[i * 2] * musicGain;
                out[i * 2 + 1] += score[i * 2 + 1] * musicGain;
            }
            musicGain = target;
        }
        for (uint32_t i = 0; i < frames * 2; ++i) out[i] = std::tanh(out[i] * 0.6f); // soft limit for busy fights
    }
    void add(Voice v) {
        std::lock_guard lock(mutex);
        if (!addVoice(voices, v)) ++dropped;
    }
};

Audio::Audio() : m(std::make_unique<Impl>()) {
    m->making = std::thread([&bank = m->bank] {
        parallel(bank.size(), [&](size_t i) {
            g_rng.seed(uint32_t(1234 + i)); // each sound comes out the same, whichever thread makes it
            bank[i] = synth(Sound(i));
        });
    });
}
void Audio::start() {
    if (m->making.joinable()) m->making.join();
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32;
    c.playback.channels = 2;
    c.sampleRate = kRate;
    c.pUserData = m.get();
    c.dataCallback = [](ma_device* d, void* out, const void*, ma_uint32 frames) { static_cast<Impl*>(d->pUserData)->mix(static_cast<float*>(out), frames); };
    if (ma_device_init(nullptr, &c, &m->device) != MA_SUCCESS) {
        logInfo("no sound device, playing without sound");
        return;
    }
    m->running = true;
    ma_device_start(&m->device);
}
Audio::~Audio() {
    if (m->running) ma_device_uninit(&m->device);
    for (std::thread* t : {&m->making, &m->preparing})
        if (t->joinable()) t->join();
}
void Audio::setVolumes(float master, float effects, float ui, float music) {
    m->musicVolume = master * music * kMusicLevel;
    std::lock_guard lock(m->mutex);
    m->master = master;
    m->effects = effects;
    m->ui = ui;
}
void Audio::setListener(vec2 pos) { m->listener = pos; }

void Audio::play(Sound s, float volume, float pitch) {
    if (!m->running) return;
    Voice v{&m->bank[size_t(s)]};
    v.own = true;
    v.rate = pitch;
    v.left = v.right = volume * 0.7f * (isUi(s) ? m->ui : m->effects);
    m->add(v);
}
void Audio::playAt(Sound s, vec2 pos, float volume, float pitch) {
    if (!m->running) return;
    Voice v{&m->bank[size_t(s)]};
    v.rate = pitch;
    m->gains(pos, volume, v.left, v.right);
    m->add(v);
}
void Audio::warn(Sound s, vec2 from, float volume, float pitch) {
    if (!m->running) return;
    Voice v{&m->bank[size_t(s)]};
    const vec2 d = from - m->listener;
    const float pan = glm::clamp(d.x / std::max(glm::length(d), 0.1f), -0.92f, 0.92f), g = volume * m->effects;
    v.own = true;
    v.rate = pitch;
    v.left = g * std::sqrt(0.5f * (1 - pan));
    v.right = g * std::sqrt(0.5f * (1 + pan));
    m->add(v);
}
void Audio::loop(int key, Sound s, vec2 pos, float volume, float pitch) {
    if (!m->running) return;
    float l, r;
    m->gains(pos, volume, l, r);
    {
        std::lock_guard lock(m->mutex);
        for (Voice& v : m->voices)
            if (v.key == key && v.samples == &m->bank[size_t(s)]) {
                v.left = l;
                v.right = r;
                v.rate = pitch;
                v.refreshed = true;
                return;
            }
    }
    Voice v{&m->bank[size_t(s)]};
    v.key = key;
    v.left = l;
    v.right = r;
    v.rate = pitch;
    m->add(v);
}
void Audio::duck(float amount, float seconds) {
    std::lock_guard lock(m->mutex);
    m->duck = std::max(m->duck, std::min(amount, 1.f));
    m->duckRate = 1 / std::max(seconds, 0.05f);
}
void Audio::music(Tune mood, int level) {
    m->music.play(mood, level);
    if (m->running && m->musicVolume > 0 && !m->preparing.joinable()) m->preparing = std::thread([this] { m->music.prepare(); });
}
bool Audio::hasMusic() const { return m->running && m->musicVolume > 0 && m->music.ready(); }
int Audio::dropped() const { return m->dropped; }
void Audio::endFrame() {
    std::lock_guard lock(m->mutex);
    for (Voice& v : m->voices) {
        if (v.key >= 0 && !v.refreshed) v.left = v.right = 0;
        v.refreshed = false;
    }
}

} // namespace wz
