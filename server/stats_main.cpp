#include "summary.hpp"
#include <cstring>
#include <iostream>

static const char* kUsage =
    "wizzwar_stats FOLDER [options]     adds up the matches that a server has recorded\n"
    "  --map NAME          only this map, for example ember_rift\n"
    "  --mode MODE         only tdm, lws, capture or night\n"
    "  --since YYYY-MM-DD  only matches from this day on\n"
    "  --balance ID        only matches with this version of the balance files\n"
    "  --groups            beams, rocks, mines and so on instead of every single mix\n"
    "  --top N             length of the lists (default: 10)\n"
    "  --early             also count matches that ended early\n"
    "  --bots              also count matches with bots\n";

int main(int argc, char** argv) {
    using namespace wz;
    SummaryOptions o;
    std::string folder;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto value = [&] {
            if (i + 1 < argc) return std::string(argv[++i]);
            std::fputs(kUsage, stderr);
            std::exit(2);
        };
        if (a == "--map") o.map = value();
        else if (a == "--mode") o.mode = value();
        else if (a == "--since") o.since = value();
        else if (a == "--balance") o.balance = value();
        else if (a == "--top") o.top = std::atoi(value().c_str());
        else if (a == "--groups") o.groups = true;
        else if (a == "--early") o.early = true;
        else if (a == "--bots") o.bots = true;
        else if (a.starts_with("-") || !folder.empty()) {
            std::fputs(kUsage, stderr);
            return a == "--help" ? 0 : 2;
        } else folder = a;
    }
    if (folder.empty()) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    try {
        Summary s(o);
        int damaged = 0;
        for (const auto& f : std::filesystem::directory_iterator(folder)) {
            if (f.path().extension() != ".json") continue;
            try {
                s.add(parseJson(readTextFile(f.path()), "damaged file"));
            } catch (const std::exception& e) {
                std::cerr << "skipping " << f.path().filename().string() << ": " << e.what() << "\n";
                ++damaged;
            }
        }
        if (damaged) std::cerr << damaged << " file(s) could not be read\n\n";
        s.print(std::cout);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
