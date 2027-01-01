#include "audio.hpp"
#include "voices.hpp"
#include "log.hpp"
#include "parallel.hpp"
#include <atomic>
#include <cmath>
#include <miniaudio.h>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

namespace wz {

static constexpr int kRate = kSoundRate;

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
        float g = vol * effects * heardAt(glm::length(d));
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
        for (uint32_t i = 0; i < frames * 2; ++i) out[i] = std::tanh(out[i] * kOutput); // soft limit for busy fights
    }
    void add(Voice v) {
        std::lock_guard lock(mutex);
        if (!addVoice(voices, v)) ++dropped;
    }
};

Audio::Audio() : m(std::make_unique<Impl>()) {
    m->making = std::thread([&bank = m->bank] {
        parallel(bank.size(), [&](size_t i) {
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
    v.left = v.right = volume * kOwnSound * (isUi(s) ? m->ui : m->effects);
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
