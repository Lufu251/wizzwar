#pragma once
#include "gfx/renderer.hpp"
#include "recent.hpp"
#include "types.hpp"
#include <filesystem>
#include <string>

namespace wz {

enum class Action {
    Water, Life, Shield, Cold, Lightning, Arcane, Earth, Fire, // same order as Element
    Move, Cast, AreaModifier, SelfCast, Magick, Clear, Scoreboard, Count
};
constexpr int kActionCount = int(Action::Count);
const char* actionName(Action a);

struct Binding {
    bool mouse = false;
    int code = 0; // SDL scancode or SDL mouse button. 0 = unbound
    bool operator==(const Binding&) const = default;
};
std::string bindingName(const Binding& b); // uses the player's keyboard layout

using Bindings = std::array<Binding, kActionCount>;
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
