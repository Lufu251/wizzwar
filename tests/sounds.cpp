// Measures how loud every sound of the game seems with the sliders as they are at the start.
//   wizzwar_sounds [EFFECTS.json]     a table: group, entry, loudness in LUFS, distance to the middle of its group
#include "json_util.hpp"
#include "loudness.hpp"
#include "music.hpp"
#include "parallel.hpp"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
using namespace wz;

int main(int argc, char** argv) {
    const std::filesystem::path file = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path(WZ_DATA_DIR) / "effects/effects.json";
    const json volumes = parseJson(readTextFile(file), file.string()).at("sound");
    const std::vector<Cue>& all = cues();
    std::vector<double> loud(all.size());
    parallel(all.size(), [&](size_t i) { loud[i] = volumes.contains(all[i].name) ? heard(all[i], volumes[all[i].name].at("volume").get<float>(), synth(all[i].sound)) : -99; });
    std::map<Group, std::vector<double>> groups;
    for (size_t i = 0; i < all.size(); ++i)
        if (!all[i].quiet && loud[i] > -90) groups[all[i].group].push_back(loud[i]);
    for (auto& [g, x] : groups) std::sort(x.begin(), x.end());
    for (size_t i = 0; i < all.size(); ++i) {
        const double middle = groups[all[i].group][groups[all[i].group].size() / 2];
        std::printf("%-13s %-14s %3d  %6.1f  %+5.1f%s\n", groupName(all[i].group), all[i].name, int(all[i].sound), loud[i], loud[i] - middle, all[i].quiet ? "  (quiet on purpose)" : loud[i] - middle > 3 ? "  LOUD" : loud[i] - middle < -6 ? "  faint" : "");
    }
    for (auto& [g, x] : groups) std::printf("%-13s middle %6.1f  from %6.1f to %6.1f\n", groupName(g), x[x.size() / 2], x.front(), x.back());
    struct Mood { const char* name; Tune tune; int level; };
    static constexpr Mood moods[] = {{"calm", Tune::Calm, 0}, {"match0", Tune::Match, 0}, {"match1", Tune::Match, 1}, {"match2", Tune::Match, 2}, {"night0", Tune::Night, 0}, {"night1", Tune::Night, 1}, {"night2", Tune::Night, 2},
                                     {"lich1", Tune::Lich, 1}, {"lich2", Tune::Lich, 2}, {"won", Tune::Won, 0}, {"lost", Tune::Lost, 0}};
    double result[std::size(moods)];
    parallel(std::size(moods), [&](size_t i) {
        Music music(7);
        music.prepare();
        music.play(moods[i].tune, moods[i].level);
        const int seconds = moods[i].tune == Tune::Won || moods[i].tune == Tune::Lost ? 6 : 30;
        std::vector<float> out(size_t(seconds) * kSoundRate * 2);
        for (size_t k = 0; k + 960 <= out.size(); k += 960) music.render(&out[k], 480, kMaster * kMusic * kMusicLevel);
        KWeight w[2];
        double sum = 0;
        for (size_t k = 0; k < out.size(); ++k) {
            const double y = w[k % 2].run(double(out[k] * kOutput));
            sum += y * y;
        }
        result[i] = lufs(sum / (double(out.size()) / 2));
    });
    for (size_t i = 0; i < std::size(moods); ++i) std::printf("%-13s %-14s      %6.1f\n", "music", moods[i].name, result[i]);
}
