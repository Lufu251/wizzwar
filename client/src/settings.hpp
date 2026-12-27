#pragma once
#include "gfx/renderer.hpp"
#include "keys.hpp"
#include "recent.hpp"
#include "types.hpp"
#include <filesystem>
#include <string>

namespace wz {

const char* actionName(Action a);

std::string bindingName(const Binding& b); // uses the player's keyboard layout

Bindings defaultBindings();

struct Settings {
    std::string name = "Wizard", address = "127.0.0.1";
    int port = 27500;
    std::vector<RecentServer> servers; // where the player has been
    GraphicsOptions gfx;
    bool fullscreen = false;
    int fpsLimit = 0; // 0 = none
    float flash = 1; // brightness of short flashes
    float uiScale = 1, cameraShake = 1, cameraShift = 1, masterVolume = 0.7f, effectsVolume = 1, uiVolume = 0.8f, musicVolume = 0.6f;
    int teamColours = 0;     // look::teamColours
    bool showKeys = true;    // the elements with their keys, at the lower left
    bool showPings = true, showEmotes = true; // of the others
    enum Learned { Clearing = 1, Magicks = 2 };
    int learned = 0;         // what the player has done before: the hints for it are gone
    Bindings keys = defaultBindings();
    MagickSet magicks = kDefaultMagicks; // taken into a fight, as far as the server has room for them
    bool simulateLag = false;
    int simLatency = 100, simJitter = 5;
    float simLoss = 0.02f;

    enum Preset { Low, Medium, High, Custom };
    void applyPreset(Preset p);
    Preset preset() const; // which preset the graphics options match
    void load(const std::filesystem::path& file); // keeps defaults for anything missing or invalid
    void save(const std::filesystem::path& file) const;
};

} // namespace wz
