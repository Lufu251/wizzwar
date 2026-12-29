#pragma once
#include "gfx/renderer.hpp"
#include "keys.hpp"
#include "recent.hpp"
#include "protocol.hpp"
#include <filesystem>
#include <optional>
#include <string>

namespace wz {

const char* actionName(Action a);

std::string bindingName(const Binding& b); // uses the player's keyboard layout

Bindings defaultBindings();

struct NightBest { int wave = 0, felled = 0; }; // how far the player got in The Long Night

struct PracticeSetup { // what the player has practised last
    enum Kind { Duel, Bots, Dummies, Dead };
    int kind = Duel;
    BotLevel level = BotLevel::Normal; // of the rival in a duel
    std::string map;                   // empty = any
    TrainingOptions options;
};

struct Settings {
    std::string name = "Wizard", address = "";
    int port = 27500;
    std::vector<RecentServer> servers; // where the player has been
    PlaySetup play;                    // the last match against bots
    PlaySetup night{1, BotLevel::Normal, u8(Mode::LongNight), ""}; // the last night without other people
    PracticeSetup practice;
    std::array<NightBest, kMaxPlayers> nights{}; // [size of the group - 1], on whatever server
    std::string lastMap = "pumpkin_hollow"; // of the last match, behind the menu
    HostSetup host;                    // the last game that friends could join. The password is not stored
    GraphicsOptions gfx;
    bool fullscreen = false;
    int fpsLimit = 0; // 0 = none
    float flash = 1; // brightness of short flashes
    float uiScale = 1, cameraShake = 1, cameraShift = 1, masterVolume = 0.7f, effectsVolume = 1, uiVolume = 0.8f, musicVolume = 0.6f;
    int teamColours = 0;     // look::teamColours
    bool showKeys = true;    // the elements with their keys, at the lower left
    bool showPings = true, showEmotes = true; // of the others
    enum Learned { Clearing = 1, Magicks = 2 };
    int lessons = 0;         // of the tutorial: one bit for each that was done, the last one for the first match
    int learned = 0;         // what the player has done before: the hints for it are gone
    Bindings keys = defaultBindings();
    std::optional<WizardLook> look;      // nothing: every game gives out another one
    u16 lookCode() const { return look ? packLook(*look) : u16(0); }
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
