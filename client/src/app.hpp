// Ties everything together: window, frame loop, scripted demo runs.
#pragma once
#include "ui.hpp"
#include <memory>

namespace wz {

struct AppOptions {
    std::filesystem::path base;     // where assets/ and shaders/ live
    std::string connect, password;  // host[:port], joins right away
    std::string name;
    std::filesystem::path script;   // scripted run, see README
    bool headless = false;          // render without a window
    int width = 1600, height = 900;
    bool validation = false;
    int lagMs = -1;
    float loss = 0;
    std::filesystem::path effects;  // folder with effects.json, default data/effects next to the program; watched while playing
    bool gallery = false;           // start in the spell gallery
    int fps = 0;                    // frame limit of a scripted run, 0 = 120
    float step = 0;                 // seconds that every frame of a scripted run counts, however long it took. 0 = real time
};

int runApp(const AppOptions& opt); // returns the process exit code

} // namespace wz
