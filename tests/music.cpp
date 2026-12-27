// Writes the music of the game into a file, to listen to it without playing.
//   wizzwar_music OUT.wav SECONDS MOOD[LEVEL]...      each mood lasts SECONDS: calm, match0-2, night0-2, lich1-2, won, lost
#include "music.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
using namespace wz;

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fputs("wizzwar_music OUT.wav SECONDS calm|match0-2|night0-2|lich1-2|won|lost...\n", stderr);
        return 2;
    }
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    Music music(7);
    auto t = Clock::now();
    music.prepare();
    std::printf("notes: %.0f ms, %.1f MB\n", ms(Clock::now() - t), double(music.memory()) / 1e6);
    const int seconds = std::atoi(argv[2]);
    std::vector<float> all;
    int most = 0;
    t = Clock::now();
    for (int i = 3; i < argc; ++i) {
        std::string a = argv[i];
        int level = a.starts_with("match") || a.starts_with("night") || a.starts_with("lich") ? a.back() - '0' : 0;
        Tune mood = a == "calm" ? Tune::Calm : a == "won" ? Tune::Won : a == "lost" ? Tune::Lost : a == "silent" ? Tune::Silent : a.starts_with("night") ? Tune::Night : a.starts_with("lich") ? Tune::Lich : Tune::Match;
        music.play(mood, level);
        const size_t n = size_t(mood == Tune::Won || mood == Tune::Lost ? 11 : seconds) * 48000, from = all.size();
        all.resize(from + n * 2);
        for (size_t k = 0; k < n; k += 480) music.render(&all[from + k * 2], 480, 1), most = std::max(most, music.voices());
    }
    const double length = double(all.size()) / 96000, took = ms(Clock::now() - t);
    float peak = 0;
    for (float x : all) peak = std::max(peak, std::abs(x));
    std::printf("%.0f s of music in %.0f ms (%.2f %% of one core), at most %d voices, peak %.2f\n", length, took, took / length / 10, most, double(peak));
    std::ofstream f(argv[1], std::ios::binary);
    auto u = [&](unsigned v, int bytes) { for (int i = 0; i < bytes; ++i) f.put(char(v >> (8 * i))); };
    const unsigned size = unsigned(all.size() * 2);
    f << "RIFF"; u(36 + size, 4); f << "WAVEfmt "; u(16, 4); u(1, 2); u(2, 2); u(48000, 4); u(192000, 4); u(4, 2); u(16, 2); f << "data"; u(size, 4);
    for (float x : all) u(unsigned(int(std::max(-1.f, std::min(1.f, x)) * 32767)) & 0xffff, 2);
    return f ? 0 : 1;
}
