// All screens and the HUD, drawn with Dear ImGui.
#pragma once
#include "damage.hpp"
#include "effects.hpp"
#include "hudlayout.hpp"
#include "input.hpp"
#include "mixture.hpp"
#include "news.hpp"
#include "net/lan.hpp"
#include "net/rejoin.hpp"
#include "net/session.hpp"
#include "net/training.hpp"
#include "scene.hpp"
#include "settings.hpp"
#include "spectator.hpp"
#include "style.hpp"
#include "trail.hpp"
#include "tutorial.hpp"
#include "wheel.hpp"
#include <map>
#include <functional>
#include <imgui.h>

struct SDL_Window;

namespace wz {

inline ImVec2 im(glm::vec2 v) { return {v.x, v.y}; }
inline ImVec4 vec(look::Colour c) { return ImGui::ColorConvertU32ToFloat4(c); }
ImU32 toU32(glm::vec3 linear, float alpha = 1); // linear colour to ImGui

struct KillEntry { // one line at the upper right
    std::string killer, victim;
    ImU32 killerColor = 0, victimColor = 0;
    float age = 0;
    bool fell = false, team = false;
    int mine = 0;          // 1 we did it, -1 it was us
    SpellName spell = {};
    std::string news = {}; // only a message
    ImU32 newsColor = 0;   // 0 = the usual one
};
constexpr float kPingStays = 5, kEmoteStays = 3, kCardStays = 7; // seconds
const char* signalText(Signal s);
std::string clock(float seconds); // 1:05
inline std::string shownName(const RosterEntry& p) { return p.bot == BotLevel::None ? p.name : p.name + " (bot)"; } // in lists. Above the heads the name alone
struct PingMark { u8 by = 0; Signal kind{}; vec2 pos{0}; float age = 0; };
struct EmoteMark { Signal kind{}; float age = 0; };

class Ui {
public:
    Ui(Settings& settings, Session& session, Training& training, RejoinFile& rejoin, Scene& scene, Audio& audio, const std::filesystem::path& assetDir);
    ~Ui();

    void begin(SDL_Window* window, glm::vec2 size, float dt); // starts the ImGui frame
    ImDrawData* end();
    void handle(const union SDL_Event& e, SDL_Window* window);

    void menus();                                  // everything outside of a match
    void hud(const WorldView& v, Input& in, float dt);
    bool choosing() const { return m_pingWheel.held() || m_emoteWheel.held(); } // the mouse points at a wheel, not into the fight
    vec2 aim{0};                                   // where the player points at, set by the app
    void curtain(float dark); // 0..1, over the world and under the interface
    void mapLoading(bool title);                   // instead of the scene, while its map is being made
    const Arena* nextMap();                        // that will probably be played next: null if unknown, or if the server has another version of it
    void pauseMenu();
    void resume();                                 // closes the pause menu
    void lostConnection();                         // over the frozen match, while the session tries to come back
    void onEvent(const GameEvent& e, const Session& s);
    void onMatchStart();
    void onMatchLeft();
    static std::string wizardCount(int n);         // "alone", "with 3 wizards"
    bool nightRecord(const WorldView& v) const;    // the night that is over went further than all before
    void letGo() { m_pingWheel.cancel(), m_emoteWheel.cancel(); } // the window has lost the focus: nothing was chosen
    void onElements(const InputCmd& in); // elements just pressed, before the simulation gets them
    void onCast(const CastEvent& c); // our own casts and failures
    Spectator spectator;
    Tutorial tutorial;
    void startFirstMatch(); // after the tutorial, against easy bots
    bool offerTutorial = false;      // to somebody who starts the game for the first time. Reset when they have decided
    float finale = 0;                // slow motion after the deciding kill: the results wait for it

    bool wantsMouse() const;
    bool wantsKeyboard() const;

    void showTab(int n) { m_settingsTab = glm::clamp(n, 0, 3), m_hostTab = glm::clamp(n, 0, 2); }
    void showBook(int tab, const ElementSet& mix) { m_bookTab = glm::clamp(tab, 0, 4), m_bookMix = mix; }
    unsigned m_surprise = 0;
    Trail trail;                                   // which screen is open
    bool back();                                   // Esc and all buttons like "Back": one step. false: there is nothing to leave
    int mapDebug = 0; // 1 collision and water, 2 also spawns, camera and circle, 3 what can be seen from the cursor
    void mapOverlay();
    bool paused = false, showDebug = false;
    bool quit = false, graphicsChanged = false, settingsChanged = false; // read and reset by the app
    int rebinding = -1; // action waiting for a key
    std::string password;
    std::optional<WizardLook> stage() const;     // the wizard to show beside the menu
    float stageMiddle = 0.3f;                    // where it stands: 0 left, 1 right
    void askToLeave() { m_askLeave = true; }     // for scripts
    void joining() { m_connectAttempted = true; } // from the command line: if it fails, the screen says why
    std::optional<Settings::Preset> advice; // this preset would run better here. Reset when the player has decided

private:
    std::filesystem::path m_mapDir, m_pictureDir;
    std::map<std::string, std::unique_ptr<ImTextureData>> m_pictures; // null = there is none
    std::map<std::string, std::pair<std::unique_ptr<Arena>, u64>> m_mapFiles; // our own copies, with their checksums
    // ui_common.cpp
    void style();
    bool beginPanel(const char* id, float w, float h, float yCenter = 0.5f, float xCenter = 0.5f);
    void endPanel();
    float px(float v) const { return v * m_scale; }
    // ui_widgets.cpp: everything menus and HUD are made of
    // Three weights: gold is what to press next, and there is one of it. calm: the way back and what is seldom needed
    bool button(const char* label, glm::vec2 size, bool primary = false, bool calm = false);
    bool calmButton(const char* label, glm::vec2 size) { return button(label, size, false, true); }
    // The foot of every screen: the way back at the lower left, and what the screen is for at the lower right, in gold. Everything else stands in between
    bool footBack(const char* label = "Back", float width = 180);
    bool footMore(const char* label, float width = 240);
    bool footMain(const char* label, float width = 320);
    bool twoLines(const char* label, const char* more, glm::vec2 size, bool primary = false); // a button that says what is behind it
    bool cross(const char* id, float size, const char* tip, bool sure = false); // takes something away. size in pixels
    void title(const char* text, float size = look::title);
    void heading(const char* text);
    void note(const std::string& text, ImU32 color = look::soft);
    bool tabs(const char* const* names, int count, int& now); // true: another one
    void toRight(float width, float height, bool down = false); // moves the cursor so that something of this size ends at the right
    float feel();                                // for the item just made: a quiet tick when the mouse reaches it. Returns how much it shines, 0 to 1
    void play(const std::string& name, Sound s, float volume = 1, float pitch = 1); // one of our own sounds, as loud as "sound" in effects.json says
    bool card(const char* id, glm::vec2 size, bool chosen, bool room = true, bool mine = false); // the ground of something to click on. room: it can be chosen
    int choice(const char* id, const char* const* names, int n, int now, float width = -1, int columns = 0); // one of several, side by side on a dark ground. Returns which
    bool segment(const char* name, glm::vec2 size, bool on, bool mine = false); // one of them, in pixels. mine: white frame
    void track(glm::vec2 size);                  // their ground, in pixels
    int stepper(const char* id, int now, int least, int most, const std::string& words, float width = -1); // a number, one more or one less
    void row(const char* label, float column = 130, float height = 46, ImU32 color = look::bright); // what comes next in a menu is this. height: 40 for a field
    void section(const char* text, const std::string& more = ""); // a part of a menu. more: at the right end
    void middle(const std::string& text, ImU32 color = look::soft); // a note in the middle, if it fits into one line
    std::string fit(ImFont* f, float size, const std::string& s, float width); // shortened with "..." if it is too long
    float wide(ImFont* f, float size, const std::string& s) const { return f->CalcTextSizeA(size, FLT_MAX, 0, s.c_str()).x; }
    void text(ImDrawList* d, ImFont* f, float size, glm::vec2 pos, ImU32 col, const std::string& s, float alignX = 0, bool outline = true);
    float keyText(ImDrawList* d, glm::vec2 pos, float size, float width, ImU32 col, const std::string& s, bool measure = false); // with the player's keys for {names}. Returns the height, or the width of a single line to measure it; d may be null
    void tick(ImDrawList* d, glm::vec2 centre, float radius); // done
    void keyNote(const std::string& s, ImU32 col = look::soft); // the same in a menu
    std::string keyName(Action a) const { return shortKey(bindingName(m_settings.keys[size_t(a)])); }
    void plate(ImDrawList* d, const Box& b, ImU32 fill = look::plate, ImU32 edge = look::faded(look::lineSoft, 0.8f), float corner = look::corner);
    void bar(ImDrawList* d, const Box& b, float part, ImU32 col, float trail = 0, bool fromRight = false); // how much is left of something, with depth. trail: what has just gone
    void frame(ImDrawList* d, const Box& b);     // of a panel: ink, a fine golden line and a rune in every corner
    void icon(ImDrawList* d, Element e, glm::vec2 center, float r, float alpha = 1);
    void slot(ImDrawList* d, Element e, glm::vec2 center, float r, float alpha = 1); // icon on a dark tile
    float mix(ImDrawList* d, const ElementSet& s, glm::vec2 left, float r, float alpha = 1, bool magick = false); // tiles in a row. Returns the width; d may be null
    void ring(ImDrawList* d, glm::vec2 c, float r, float part, ImU32 col, float thick); // runs out clockwise
    void teamSign(ImDrawList* d, int team, glm::vec2 c, float r, ImU32 col); // a moon or a sun, or an eye
    static constexpr int kSpectators = 2;        // as a team for this
    void effectSign(ImDrawList* d, const Effect& e, glm::vec2 c, float r);
    void pingSign(ImDrawList* d, Signal s, glm::vec2 c, float r);
    void shapeSign(ImDrawList* d, SpellShape s, const ElementSet& e, glm::vec2 c, float r, bool circle = false); // how a spell looks, as a small drawing
    // ui_match.cpp
    void scoreboard(const WorldView& v);
    void summary(const WorldView& v);
    void summaryButtons();
    void leaveMatch();                           // to the main menu
    void wizardMenu();                           // name and look
    void playerTable(const WorldView& v, bool details, bool narrow = false); // narrow: something else is beside it
    void killFeed(ImDrawList* d, float dt);
    void tellKill(const KillEntry& k);
    void deathCard(ImDrawList* d, const WorldView& v, const ActorState& me);
    void banner(ImDrawList* d, const WorldView& v, float dt);
    void personal(ImDrawList* d, const WorldView& v, float dt);
    void matchNews(const WorldView& v);          // what changes while the clock runs
    void nightNews(const WorldView& v);
    // ui_night.cpp
    std::vector<std::pair<std::string, std::string>> comesNext(int wave, Twist twist) const; // what is new or special in a wave, and what helps against it
    void nightBest(const WorldView& v);
    std::pair<std::string, bool> nightGoal(const WorldView& v) const; // the wave to beat. true: that is done
    const NightRecord* firstHere(int group) const; // the best night of this server
    void nightList(int group, int mark, int rows);
    std::string nameOf(u8 id) const;             // of a wizard or an enemy
    void connectionNews();
    void signals(ImDrawList* d, const WorldView& v, Input& in, float dt);
    void wheel(ImDrawList* d, const Wheel& w, bool pings);
    void sendSignal(Signal s);
    void deny(const std::string& why, Magick m = Magick::None);
    // ui_book.cpp
    void spellbook();
    void bookMix(const GameData& gd);
    void bookElements(const GameData& gd);
    void bookMagicks(const GameData& gd);
    void bookEffects(const GameData& gd);
    void bookBasics();
    void outcomeCard(const Outcome& o, const ElementSet& s, const char* how, glm::vec2 size);
    const GameData* rules();     // of the server we are on, otherwise of the files next to the game. null = damaged
    MagickSet taken();           // the chosen magicks for which there is a slot
    void chooseMagicks();
    bool magickCard(Magick m, const GameData& gd, bool chosen, bool room); // true: clicked
    void magickRow(const char* label, bool look = false, float column = 0); // what is chosen, and the way to choose something else
    std::string countdownTitle(const char* otherwise) const; // of screens that can be open while the lobby counts down
    // ui_menu.cpp
    void mainMenu();
    void friendsMenu();
    void learnMenu();
    bool beginColumn(const char* id, float header);
    void endColumn();
    bool notice();
    void entry(const char* label, const char* more, Screen to, float height, bool primary = false);
    std::map<Screen, Screen> m_cameFrom; // which entry was opened last in a menu
    void playMenu();                             // against bots, also to change a match that runs
    std::vector<std::string> mapList(bool night); // night: those of The Long Night, which no other mode uses
    std::pair<std::string, std::string> mapWords(const std::string& id);
    std::optional<std::string> mapGrid(const std::vector<std::string>& maps, const std::function<bool(const std::string&)>& chosen, int rowsInView, bool several); // several: with ticks. "" is a map by chance
    enum class MapsFor { Play, Host, Practice };
    std::vector<std::string> mapsFor(MapsFor who);
    std::string playMap();
    void mapChoice(std::string& map, MapsFor who, float height = 316);
    void mapsMenu();
    void startPlaying(const PlaySetup& setup);
    void serverSettings();                       // before a game is opened
    void openGame();
    void spectators();
    void internetPage();                         // how friends from elsewhere get in
    std::vector<std::string> ownPlaces();        // what friends in the same network have to enter
    void invite();
    void lanGames();
    int others() const { // people, also those who only watch
        const auto& r = m_session.roster;
        return int(std::count_if(r.players.begin(), r.players.end(), [&](const RosterEntry& p) { return p.bot == BotLevel::None && p.slot != m_session.slot; }) + std::count_if(r.watchers.begin(), r.watchers.end(), [&](const RosterEntry& p) { return p.slot != m_session.slot; }));
    }
    int playing() const { return int(std::count_if(m_session.roster.players.begin(), m_session.roster.players.end(), [](const RosterEntry& p) { return p.bot == BotLevel::None; })); } // people with a place to play
    bool roomToPlay() const { return playing() < m_session.roster.maxPlayers; }
    bool roomToWatch() const { return m_session.roster.watchers.size() < m_session.roster.watchPlaces; }
    std::string whoWatches() const; // empty = nobody
    std::string sideName(int team) const; // at the beginning of a sentence, seen from our side if we have one
    void askLeave();
    void trainingMenu();
    void trainingPanel();
    void practiceOptions(TrainingOptions& o);
    void startPractice();
    void startTutorial(int step = 0);
    void lessonsMenu();
    void tutorialMenu();                         // while paused
    bool mapCard(const std::string& id, const std::string& title, const std::string& info, bool marked); // true: clicked
    bool mapTile(const std::string& id, const std::string& title, const std::string& info, glm::vec2 size, bool marked, bool mine); // the same, lower. mine: white frame
    void mapTags(glm::vec2 at, bool next, bool mine);
    const Arena* mapFile(const std::string& id);
    void mapPreview(const std::string& id, glm::vec2 size);
    ImTextureData* picture(const std::filesystem::path& file, float width); // null = there is none
    ImTextureData* mapPicture(const std::string& id, float width) { return picture(m_pictureDir / "maps" / (id + ".jpg"), width); } // made by scripts/map_pictures.sh. Maps made by players have none
    void connectMenu();
    void settingsMenu();
    void join(std::string host, int port);
    void recentServers();
    void lobby();
    void lobbyRow(const RosterEntry& p, const std::string& state, ImU32 color, int ready); // ready: 1 yes, 0 no, -1 does not matter
    float meetingPlace();
    void people(bool show); // the left side of the lobby. show: only bots play
    void voting();          // the right side
    void runningMatch();    // the same, while others play
    void connecting();
    // ui_hud.cpp
    void overhead(ImDrawList* d, const WorldView& v);
    void scoreHeader(ImDrawList* d, const WorldView& v);
    void points(ImDrawList* d, const WorldView& v);
    void bossBar(ImDrawList* d, const WorldView& v);
    void enemySigns(ImDrawList* d, const WorldView& v); // where the last ones are
    void skull(ImDrawList* d, glm::vec2 c, float r, ImU32 col);
    void playerPanel(ImDrawList* d, const ActorState& me);
    void effectChips(ImDrawList* d);
    void elementKeys(ImDrawList* d);
    void magickCards(ImDrawList* d, const GameData& gd);
    void damageArcs(ImDrawList* d, const ActorState& me);
    void watching(ImDrawList* d, const WorldView& v);
    void lesson(ImDrawList* d, const WorldView& v);  // of the tutorial: what to do now
    void debugOverlay(ImDrawList* d);
    void onElement(Element e, ElementSet& queue);
    void sideMasks(ImDrawList* d);
    bool offScreen(ImDrawList* d, vec2 place, float r, const std::function<void(glm::vec2, float)>& symbol, ImU32 col); // false: it can be seen
    void groundRing(ImDrawList* d, vec2 place, float radius, ImU32 col, ImU32 fill = 0);
    void edges(ImDrawList* d, glm::vec3 color, float alpha, float width);
    void feedback(ImDrawList* d, const WorldView& v, float dt);
    void learned(int what); // a hint is not needed any more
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
    std::map<std::string, PanelFit> m_panelFit;
    std::map<std::string, std::pair<int, float>> m_panelSeen; // the last frame it was open, and for how long: panels fade in
    ImGuiID m_hovered = 0, m_hoveredBefore = 0; // the button under the mouse
    bool m_menu = false, m_askLeave = false;    // a menu is open: the keyboard works in it. "Leave the match?" is open
    bool m_askWatch = false;                    // it is about watching instead
    float m_wantedScale = 1;
    HudLayout m_hud;         // of this frame
    std::array<float, 4> m_veil{}; // how far each part of the HUD has made way for our wizard: top, middle, keys, magicks
    // Element queue: how fresh each slot is, a merge or cancel that is still visible, a refused cast
    float m_pop[kQueueSize]{};
    struct { Element a = Element::None, b = Element::None; float age = 10; int slot = 0; bool merged = false; } m_mix;
    ElementSet m_cleared; // what the clear button threw away
    float m_clearAge = 10;
    float m_deny = 0, m_denyAge = 10;
    float m_magickReady[kMagickCount]{}; // -1 while a magick cools down, then the seconds since it is ready
    float m_recoverFrom = 0; // length of the pause after the last cast
    Magick m_denyMagick = Magick::None;
    // What has happened to us and to the match
    Effects m_effects;
    DamageLog m_damage;
    Lane m_banner{1, 1.2f}, m_personal{3, 0.9f};
    DeathStory m_death;
    SpellName m_deathSpell;
    u8 m_deathBy = kNoActor;
    float m_respawnFull = 0;         // how long we were to wait
    std::vector<Blow> m_blows;       // the last ones before we died
    float m_deadFor = 0, m_cardTop = 0; // m_cardTop: of the card about our death, in pixels
    bool m_castDown = false;
    bool m_burning = false, m_outside = false, m_wet = false, m_frozen = false; // in the newest state
    float m_sinceKill = 100, m_beat = 0, m_spawnGlow = 0, m_healthTrail = 0, m_lastHealth = 0, m_sinceHurt = 10, m_bigAge = 10;
    int m_series = 0;
    int m_leader = -1;               // team, once somebody was ahead
    float m_sinceLead = 100, m_lastTimer = 0;
    int m_lastAlive = 0;
    std::array<bool, kMaxActors> m_rivals{};     // the bots of practice, which are not in the roster
    std::array<Foe, kMaxActors> m_foes{};        // what the enemies are, also just after they fell
    int m_lastLeft = 0, m_lastState = 0;         // The Long Night: enemies left, and what the Lich was doing
    bool m_toldPoint = false, m_toldShrink = false;
    int m_nightFrom = 0, m_nightWave = 0;        // the wave we came in, 0 = not yet. The one that is announced
    std::array<NightBest, kMaxPlayers> m_bestBefore{}; // as it was before this night
    std::array<int, kMaxPlayers> m_hereBefore{};       // same: the best waves of the server
    // Signals
    Wheel m_pingWheel{kPings - 1}, m_emoteWheel{kEmotes};
    vec2 m_pingAt{0};
    std::vector<PingMark> m_pings;
    std::map<u8, EmoteMark> m_emotes;
    float m_signalTokens = kSignalBurst;
    // Spellbook
    int m_bookTab = 0;
    ElementSet m_bookMix;
    bool m_lived = false; // have we been on the field in this match?
    std::map<u8, std::string> m_lost; // whose connection is lost, by slot
    std::string m_lastBig;
    bool m_textInput = false, m_connectAttempted = false;
    int m_settingsTab = 0, m_hostTab = 0;
    int m_nextStep = 0;        // what we said on the results screen: 1 = the next match, 2 = to the lobby
    bool m_fromResults = false; // a menu that was opened there leads back there
    std::map<u8, std::pair<std::string, BotLevel>> m_seats; // who was on which place in the last frame
    bool m_remembered = false; // this server is in the list of recent ones
    std::vector<u32> m_addresses; // of this computer
    float m_addressAge = 100, m_copied = 100; // seconds
    std::unique_ptr<LanSearch> m_lan;         // while the list is open
    bool m_askPassword = false;                   // the cursor goes to the password
    std::string m_passwordFor;                    // the server that it was typed for: no other one gets it
    MapsFor m_mapsFor = MapsFor::Play; // the list of maps is open for
    float m_columnScale = 1, m_practiceHeight = 0, m_playHeight = 0; // of the interface before a column made it smaller. How high the options of the practice are
    const char* m_column = "";  // its window
    u32 m_rightFrom = 0;        // what was selected there when somebody wanted to go further to the right
    bool m_noMaps = false;      // no map is ticked at the moment
    std::unique_ptr<GameData> m_ownRules; // see rules()
    bool m_ownRulesRead = false;
    static constexpr int kFirstMatch = Tutorial::kSteps; // bit in Settings::lessons
    bool m_firstMatch = false;  // the running match is the one after the tutorial
    int m_lessonStep = 0, m_lessonTask = 0; // in the last frame
    std::optional<RejoinFile::Found> m_return; // a match to go back to
    float m_returnAge = 100; // since we looked for it
};

} // namespace wz
