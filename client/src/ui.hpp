// All screens and the HUD, drawn with Dear ImGui.
#pragma once
#include "input.hpp"
#include "net/rejoin.hpp"
#include "net/session.hpp"
#include "net/training.hpp"
#include "scene.hpp"
#include "settings.hpp"
#include "spectator.hpp"
#include "tutorial.hpp"
#include <imgui.h>

struct SDL_Window;

namespace wz {

enum class Screen { Main, Training, Connect, Settings, Spellbook, Magicks };

struct KillEntry { std::string killer, victim; ImU32 killerColor, victimColor; float age = 0; bool fell = false; std::string news = {}; }; // news: only a message

class Ui {
public:
    Ui(Settings& settings, Session& session, Training& training, RejoinFile& rejoin, Scene& scene, Audio& audio, const std::filesystem::path& assetDir);
    ~Ui();

    void begin(SDL_Window* window, glm::vec2 size, float dt); // starts the ImGui frame
    ImDrawData* end();
    void handle(const union SDL_Event& e, SDL_Window* window);

    void menus();                                  // everything outside of a match
    void hud(const WorldView& v, const Input& in, float dt);
    void mapLoading(bool title);                   // instead of the scene, while its map is being made
    const Arena* nextMap();                        // that will probably be played next: null if unknown, or if the server has another version of it
    void pauseMenu();
    void lostConnection();                         // over the frozen match, while the session tries to come back
    void onEvent(const GameEvent& e, const Session& s);
    void onMatchStart();
    void onElements(const InputCmd& in); // elements just pressed, before the simulation gets them
    void onCast(const CastEvent& c); // our own casts and failures
    Spectator spectator;
    Tutorial tutorial;
    bool offerTutorial = false;      // to somebody who starts the game for the first time. Reset when they have decided
    float finale = 0;                // slow motion after the deciding kill: the results wait for it

    bool wantsMouse() const;
    bool wantsKeyboard() const;

    Screen screen = Screen::Main;
    int mapDebug = 0; // 1 collision and water, 2 also spawns, camera and circle, 3 what can be seen from the cursor
    void mapOverlay();
    bool paused = false, showDebug = false;
    bool quit = false, graphicsChanged = false, settingsChanged = false; // read and reset by the app
    int rebinding = -1; // action waiting for a key
    std::string password;
    std::optional<Settings::Preset> advice; // this preset would run better here. Reset when the player has decided

private:
    std::filesystem::path m_mapDir, m_pictureDir;
    std::map<std::string, std::unique_ptr<ImTextureData>> m_pictures; // null = there is none
    std::map<std::string, std::pair<std::unique_ptr<Arena>, u64>> m_mapFiles; // our own copies, with their checksums
    // ui_common.cpp
    void style();
    bool button(const char* label, glm::vec2 size, bool primary = false);
    void title(const char* text, float size);
    bool beginPanel(const char* id, float w, float h, float yCenter = 0.5f);
    void endPanel();
    void note(const std::string& text, ImVec4 color = {0.75f, 0.75f, 0.85f, 1});
    void text(ImDrawList* d, ImFont* f, float size, glm::vec2 pos, ImU32 col, const std::string& s, float alignX = 0, bool outline = true);
    void icon(ImDrawList* d, Element e, glm::vec2 center, float r, float alpha = 1);
    void slot(ImDrawList* d, Element e, glm::vec2 center, float r, float alpha = 1); // icon on a dark tile
    float px(float v) const { return v * m_scale; }
    // ui_menu.cpp
    void mainMenu();
    void trainingMenu();
    void trainingPanel();
    void startTutorial();
    void tutorialMenu();                         // while paused
    void lesson(ImDrawList* d); // what to do now
    float keyText(ImDrawList* d, glm::vec2 pos, float size, float width, ImU32 col, const std::string& s); // with the player's keys for {names}. Returns the height; d may be null
    bool mapCard(const std::string& id, const std::string& title, const std::string& info, bool marked, bool mine); // true: clicked
    const Arena* mapFile(const std::string& id);
    void mapPreview(const std::string& id, glm::vec2 size);
    ImTextureData* picture(const std::filesystem::path& file, float width); // null = there is none
    ImTextureData* mapPicture(const std::string& id, float width) { return picture(m_pictureDir / "maps" / (id + ".jpg"), width); } // made by scripts/map_pictures.sh. Maps made by players have none
    void connectMenu();
    void settingsMenu();
    void spellbook();
    const GameData* rules();     // of the server we are on, otherwise of the files next to the game. null = damaged
    MagickSet taken();           // the chosen magicks for which there is a slot
    void chooseMagicks();
    bool magickCard(Magick m, const GameData& gd, bool chosen, bool room); // true: clicked
    void magickRow(const char* label); // what is chosen, and the way to choose something else
    void lobby();
    void runningMatch(); // the lobby, while others play
    void voting();
    void connecting();
    // ui_hud.cpp
    void overhead(ImDrawList* d, const WorldView& v);
    void scoreHeader(ImDrawList* d, const WorldView& v);
    void points(ImDrawList* d, const WorldView& v, glm::vec2 mid);
    void playerPanel(ImDrawList* d, const WorldView& v);
    void messages(ImDrawList* d, const WorldView& v);
    void connectionNews();
    void scoreboard(const WorldView& v);
    void debugOverlay(ImDrawList* d);
    void onElement(Element e, ElementSet& queue);
    void sideMasks(ImDrawList* d);
    void edges(ImDrawList* d, glm::vec3 color, float alpha, float width);
    void feedback(ImDrawList* d, const WorldView& v, float dt);
public:
    FrameTimes times; // for the overlay
    float cpuGame = 0, cpuScene = 0;
    std::array<float, 240> frameTimes{}; // the last ones, in milliseconds
    size_t frames = 0;
private:
    ImU32 nameColor(u8 slot, float alpha = 1) const;

    Settings& m_settings;
    Session& m_session;
    Training& m_training;
    RejoinFile& m_rejoin;
    Scene& m_scene;
    Audio& m_audio;
    ImFont *m_body = nullptr, *m_title = nullptr;
    glm::vec2 m_size{1280, 720};
    float m_scale = 1, m_time = 0, m_fps = 60;
    std::vector<KillEntry> m_kills;
    Phase m_lastPhase = Phase::Lobby;
    int m_lastBeep = 0, m_lobbyBeep = 0;
    int m_lastMatch = 0;
    std::map<std::string, float> m_panelNeed; // height of what is in a panel, at scale 1
    std::string m_panel;                      // the open one
    float m_wantedScale = 1;
    float m_scoreHeight = 0; // of the table of results, in the last frame
    float m_hurt = 0, m_lastHealth = 0, m_goTime = 10;
    // Element queue: how fresh each slot is, a merge or cancel that is still visible, a refused cast
    float m_pop[kQueueSize]{};
    struct { Element a = Element::None, b = Element::None; float age = 10; int slot = 0; bool merged = false; } m_mix;
    ElementSet m_cleared; // what the clear button threw away
    float m_clearAge = 10;
    float m_deny = 0, m_denyAge = 10;
    float m_recoverFrom = 0; // length of the pause after the last cast
    Magick m_denyMagick = Magick::None;
    std::string m_denyText;
    // Moments
    std::string m_moment, m_momentSmall, m_killer;
    ImU32 m_momentColor = 0;
    float m_momentAge = 10, m_sinceKill = 100, m_beat = 0, m_spawnGlow = 0, m_healthTrail = 0, m_bigAge = 10;
    int m_series = 0;
    bool m_lived = false; // have we been on the field in this match?
    std::map<u8, std::string> m_lost; // whose connection is lost, by slot
    std::string m_lastBig;
    bool m_textInput = false, m_connectAttempted = false;
    int m_settingsTab = 0;
    std::string m_chosenMap; // for training
    std::unique_ptr<GameData> m_ownRules; // see rules()
    bool m_ownRulesRead = false;
    int m_lessonStep = 0, m_lessonTask = 0; // in the last frame
    std::optional<RejoinFile::Found> m_return; // a match to go back to
    float m_returnAge = 100; // since we looked for it
};

inline ImVec2 im(glm::vec2 v) { return {v.x, v.y}; }
ImU32 toU32(glm::vec3 linear, float alpha = 1); // linear colour to ImGui

} // namespace wz
