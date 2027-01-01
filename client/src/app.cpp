#include "app.hpp"
#include "advice.hpp"
#include "conductor.hpp"
#include "gallery.hpp"
#include "pacer.hpp"
#include "log.hpp"
#include "json_util.hpp"
#include <SDL3/SDL.h>
#include <stb_image.h>
#include <deque>
#include <fstream>
#include <thread>

namespace wz {

// A line-based script that plays the game, used for automated checks and screenshots:
//   wait S | join HOST:PORT | remember FILE | loss 0-1 | training MAP | play [watch] WIZARDS|1v4 easy|normal|hard[/FRIENDS] tdm|lws|capture|night [MAP] | host PORT PLACES BOTS [PASSWORD] | results (waits for them) | dummies N stand|walk|barrier|beam|rock|spray|lightning|mixed COOLDOWNS [reset] | tutorial start|repeat|skip|leave | players N | vote MAP|- MODE|- [rematch] | votebots N [easy|normal|hard|-] [even|against] | best GROUP WAVE | lobby ready|unready|mix|join|watch|play|blue|red|wait | ready | press ACTION | hold ACTION | release ACTION | aim X Z | shot FILE | screen NAME | magicks KEY... | move X Y | down KEY | up KEY | quit
//   palette 0-2 | bind ACTION KEY | learned 0|1 (whether the hints are gone) | book TAB [ELEMENT...] | tab N (of the settings)
//   offer | preset low|medium|high | comfort FLASH SHAKE GLOW BRIGHTNESS (1 = normal) | zoom Z (gallery) | ui SCALE | debug | perf start | perf report NAME | perf memory NAME | advise low|medium | window W H | fullscreen 0|1 | minimize | restore
//   in the gallery: gallery FORM STRENGTH DISTANCE LETHAL SPEED ELEMENT... | arena ID | fight MAP SEED | walls N | clean | circle R | look 0-7 | wear HAT ROBE STAFF | turn DEGREES | victory 0|1 | mirror 0|1 | shields 0|1 | empty 0|1 | view X Z HEIGHT PITCH
class Script {
public:
    explicit Script(const std::filesystem::path& p) {
        std::istringstream in(readTextFile(p));
        for (std::string l; std::getline(in, l);)
            if (!l.empty() && l[0] != '#') m_lines.push_back(l);
    }
    std::deque<std::string> m_lines;
    float wait = 0;
    std::optional<vec2> aim; // world position
};

static std::optional<Action> actionFromName(const std::string& n) {
    static const std::pair<const char*, Action> names[] = {{"water", Action::Water}, {"life", Action::Life}, {"shield", Action::Shield}, {"cold", Action::Cold}, {"lightning", Action::Lightning},
        {"arcane", Action::Arcane}, {"earth", Action::Earth}, {"fire", Action::Fire}, {"move", Action::Move}, {"cast", Action::Cast}, {"self", Action::SelfCast},
        {"magick", Action::Magick}, {"clear", Action::Clear}, {"scoreboard", Action::Scoreboard}, {"ping", Action::Ping}, {"emote", Action::Emote}};
    for (auto& [k, a] : names)
        if (n == k) return a;
    return {};
}

static size_t programMemory() { // bytes in use, 0 where it is not known
    size_t pages = 0;
#ifdef __linux__
    std::ifstream f("/proc/self/statm");
    f >> pages >> pages;
#endif
    return pages * 4096;
}

// For the title bar and the taskbar. On Wayland not every desktop takes it from the window; those use the menu entry instead
static void setWindowIcon(SDL_Window* window, const std::filesystem::path& dir) {
    SDL_Surface* icon = nullptr;
    for (int size : {64, 16, 32, 48, 128, 256}) { // the first one counts where only one can be used
        int w = 0, h = 0, n = 0;
        stbi_uc* px = stbi_load((dir / (std::to_string(size) + ".png")).string().c_str(), &w, &h, &n, 4);
        SDL_Surface* own = px ? SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, px, w * 4) : nullptr;
        SDL_Surface* s = own ? SDL_DuplicateSurface(own) : nullptr; // with pixels of its own
        SDL_DestroySurface(own);
        stbi_image_free(px);
        if (!s) continue;
        if (!icon) icon = s;
        else {
            SDL_AddSurfaceAlternateImage(icon, s);
            SDL_DestroySurface(s);
        }
    }
    if (!icon) return;
    if (!SDL_SetWindowIcon(window, icon)) logInfo("no window icon: {}", SDL_GetError());
    SDL_DestroySurface(icon);
}

int runApp(const AppOptions& opt) {
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<float, std::milli>(b - a).count(); };
    const auto programStart = Clock::now();
    SDL_SetAppMetadata("Wizzwar", nullptr, "wizzwar"); // the same name as wizzwar.desktop, so that desktops put the two together
    if (!SDL_Init(opt.headless ? SDL_INIT_EVENTS : SDL_INIT_VIDEO)) throw std::runtime_error(std::string("cannot start SDL: ") + SDL_GetError());
    struct SdlQuit { ~SdlQuit() { SDL_Quit(); } } sdlQuit;

    std::filesystem::path settingsFile;
    Settings settings;
    bool firstStart = false;
    if (!opt.headless) { // automated runs neither read nor change the player's settings
        char* pref = SDL_GetPrefPath("Wizzwar", "Wizzwar");
        settingsFile = std::filesystem::path(pref ? pref : "") / "settings.json";
        SDL_free(pref);
        firstStart = !std::filesystem::exists(settingsFile);
        settings.load(settingsFile);
    }
    if (!opt.name.empty()) settings.name = opt.name;
    if (opt.lagMs >= 0) {
        settings.simulateLag = true;
        settings.simLatency = opt.lagMs;
        settings.simLoss = opt.loss;
    }

    Audio audio; // makes its sounds while the graphics and the models load
    SDL_Window* window = nullptr;
    if (!opt.headless) {
        window = SDL_CreateWindow("Wizzwar", opt.width, opt.height, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (!window) throw std::runtime_error(std::string("cannot open a window: ") + SDL_GetError());
        SDL_SetWindowMinimumSize(window, 800, 500);
        setWindowIcon(window, opt.base / "assets/icon");
        SDL_SetWindowFullscreen(window, settings.fullscreen);
    }
    struct WindowGuard { SDL_Window* w; ~WindowGuard() { if (w) SDL_DestroyWindow(w); } } windowGuard{window};

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    struct ImGuiGuard { ~ImGuiGuard() { ImGui::DestroyContext(); } } imguiGuard;

    Renderer renderer(window, {uint32_t(opt.width), uint32_t(opt.height)}, settings.gfx, opt.base / "shaders", opt.validation);
    const auto afterRenderer = Clock::now();
    audio.setVolumes(opt.headless ? 0 : settings.masterVolume, settings.effectsVolume, settings.uiVolume, settings.musicVolume);
    Tuning tune(opt.effects.empty() ? opt.base / "data/effects" : opt.effects);
    Scene scene(renderer, audio, tune, opt.base / "assets");
    const auto afterModels = Clock::now();
    audio.start();
    const auto afterAudio = Clock::now();
    Session session;
    Training training(session, opt.base / "data");
    if (!settingsFile.empty()) training.records = settingsFile.parent_path() / "night_records.json", training.matches = settingsFile.parent_path() / "matches";
    RejoinFile rejoin(settingsFile.empty() ? settingsFile : settingsFile.parent_path() / "rejoin.json");
    Ui ui(settings, session, training, rejoin, scene, audio, opt.base / "assets");
    Input input;
    Conductor conductor;
    bool offered = false; // the tutorial, on the first start
    float offerWait = 0;

    // An empty map behind the menus
    std::shared_ptr<Arena> menuArena;
    for (const std::string& id : {settings.lastMap, std::string("pumpkin_hollow")})
        if (!menuArena) try {
            menuArena = std::make_shared<Arena>(parseArena(id, readTextFile(opt.base / "data/maps" / (id + ".json"))));
        } catch (const std::exception& e) {
            logInfo("menu background: {}", e.what());
        }
    scene.waitForMaps = opt.headless && opt.step > 0;
    if (menuArena) scene.keepMap(*menuArena);
    scene.setArena(menuArena);

    std::unique_ptr<Script> script;
    if (!opt.script.empty()) script = std::make_unique<Script>(opt.script);
    std::unique_ptr<Gallery> gallery;
    auto openGallery = [&](const std::string& map = "", const Gallery::Show& show = {}) { // uses the running sandbox's map and balance, or the files next to the program
        try {
            std::unique_ptr<Gallery> next; // the old one stays until the new one is complete: the scene still shows its map
            if (map.empty() && session.state == Session::State::Match && session.arena && session.gd) next = std::make_unique<Gallery>(*session.gd, *session.arena, scene, show);
            else next = std::make_unique<Gallery>(parseGameData(loadBalanceText(opt.base / "data/balance")), parseArena(map.empty() ? "sunken_courtyard" : map, readTextFile(opt.base / "data/maps" / ((map.empty() ? "sunken_courtyard" : map) + ".json"))), scene, show);
            for (const auto& f : std::filesystem::directory_iterator(opt.base / "data/maps"))
                if (f.path().extension() == ".json") next->maps.push_back(f.path().stem().string());
            std::sort(next->maps.begin(), next->maps.end());
            static GameData values;
            values = session.gd && session.state == Session::State::Match ? *session.gd : parseGameData(loadBalanceText(opt.base / "data/balance"));
            scene.gd = &values;
            scene.setArena(&next->arena());
            gallery = std::move(next);
            input.releaseAll();
        } catch (const std::exception& e) {
            logInfo("spell gallery: {}", e.what());
            if (gallery) gallery->otherArena.clear();
        }
    };
    float reloadTimer = 0;
#ifdef NDEBUG
    const bool watch = !opt.effects.empty();
#else
    const bool watch = true;
#endif
    // Frame times of scripted runs: "perf start", "perf report NAME"
    constexpr size_t kColumns = kPassCount + 5; // the passes on the graphics card, then the columns named below
    static constexpr const char* kExtra[] = {"GPU total", "CPU game", "CPU scene", "CPU recording", "frame"};
    std::vector<std::array<float, kColumns>> perf;
    bool measuring = false;
    auto join = [&](std::string host) {
        int port = kDefaultPort;
        if (size_t c = host.rfind(':'); c != std::string::npos) {
            port = std::atoi(host.c_str() + c + 1);
            host.resize(c);
        }
        training.stop();
        ui.password = opt.password;
        ui.joining();
        settings.address = host;
        settings.port = glm::clamp(port, 1, 65535);
        session.connect(host, u16(settings.port), settings.name, opt.password, settings.simulateLag);
    };

    auto start = Clock::now(), last = start, frameStart = start;
    double now = 0, acc = 0, stepped = 0;
    int match = 0;
    glm::vec2 mouse{0};
    bool mouseSeen = false;
    if (opt.gallery) openGallery();
    bool running = true, connected = opt.connect.empty(), focused = true;
    bool firstPicture = true;
    FramePacer pacer;
    PresetAdvice advice;
    float hangGuard = 0, finaleTime = 0;
    float curtain = 1; // every new place comes out of the dark: 1 = black

    while (running) {
        auto t = Clock::now();
        float dt = std::chrono::duration<float>(t - last).count();
        if (measuring && !perf.empty()) perf.back()[kPassCount + 4] = ms(frameStart, t);
        ui.frameTimes[ui.frames++ % ui.frameTimes.size()] = ms(frameStart, t);
        frameStart = t;
        const bool steps = opt.headless && opt.step > 0;
        int limit = opt.headless ? (opt.fps ? opt.fps : 120) : focused ? settings.fpsLimit : 30;
        if (double wait = steps ? 0 : pacer.wait(std::chrono::duration<double>(t - start).count(), limit); wait > 0) {
            SDL_DelayPrecise(Uint64(wait * 1e9));
            t = Clock::now();
            dt = std::chrono::duration<float>(t - last).count();
        }
        last = t;
        dt = std::min(dt, 0.1f);
        now = std::chrono::duration<double>(t - start).count();
        if (steps) dt = opt.step, now = stepped += double(opt.step);

        int w = opt.width, h = opt.height;
        if (window) SDL_GetWindowSizeInPixels(window, &w, &h);
        float density = window ? SDL_GetWindowPixelDensity(window) : 1.f;

        for (SDL_Event e; SDL_PollEvent(&e);) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                focused = false;
                input.releaseAll();
                ui.letGo();
            }
            if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) focused = true;
            if (e.type == SDL_EVENT_MOUSE_MOTION) mouse = glm::vec2(e.motion.x, e.motion.y) * density, mouseSeen = true;

            if (ui.rebinding >= 0) { // the next key or button becomes the binding
                Binding b;
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) b = {false, int(e.key.scancode)};
                else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) b = {true, int(e.button.button)};
                if (b.code) {
                    if (b != Binding{false, SDL_SCANCODE_ESCAPE}) settings.keys[size_t(ui.rebinding)] = b;
                    ui.rebinding = -1;
                    ui.settingsChanged = true;
                    continue;
                }
            }
            ui.handle(e, window);
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F4) {
                bool sandbox = session.state == Session::State::Match && session.matchInfo.mode == Mode::Sandbox;
                if (gallery) gallery->close = true;
                else if (sandbox || session.state == Session::State::Offline) openGallery();
            }
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F5) ui.mapDebug = (ui.mapDebug + 1) % 4;
            if (gallery) {
                gallery->handle(e, ui.wantsMouse(), ui.wantsKeyboard());
                if (e.type == SDL_EVENT_MOUSE_WHEEL && !ui.wantsMouse()) scene.zoom(e.wheel.y);
                if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) gallery->close = true;
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F3) ui.showDebug = !ui.showDebug;
                continue;
            }
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (e.key.scancode == SDL_SCANCODE_F3) ui.showDebug = !ui.showDebug;
                if (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
                    settings.fullscreen = !settings.fullscreen;
                    ui.graphicsChanged = ui.settingsChanged = true;
                }
                if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
                    if (!ui.back() && session.state == Session::State::Match) {
                        if (ui.paused) ui.resume();
                        else ui.paused = true;
                        input.releaseAll();
                    }
                }
            }
            input.handle(e, settings.keys, ui.wantsMouse(), ui.wantsKeyboard());
        }

        if (!connected) {
            connected = true;
            join(opt.connect);
        }
        session.lag->latencyMs = settings.simLatency;
        session.lag->jitterMs = settings.simJitter;
        session.lag->loss = settings.simLoss;
        session.setLook(settings.lookCode());
        session.setMagicks(ui.tutorial.on() ? kDefaultMagicks : settings.magicks); // the lessons need some of these
        session.update(now);
        training.update();
        if (!training.hosting()) rejoin.update(session, now); // our own server would be gone after a crash
        if ((reloadTimer -= dt) <= 0 && (watch || gallery)) {
            reloadTimer = 0.4f;
            tune.reloadIfChanged();
        }

        // Entering or leaving a match
        const bool playing = session.state == Session::State::Match && session.arena;
        const bool inMatch = playing || (session.state == Session::State::Lost && session.arena); // while the connection is lost the match stands still
        if (inMatch && session.matchCounter != match) {
            match = session.matchCounter;
            gallery.reset();
            scene.gd = session.gd.get();
            scene.setArena(session.arena);
            if (session.matchInfo.mode != Mode::Sandbox) { // after the match the menu stays where we have been
                menuArena = std::make_shared<Arena>(*session.arena);
                scene.keepMap(*menuArena);
                if (settings.lastMap != menuArena->id) settings.lastMap = menuArena->id, ui.settingsChanged = true;
            }
            curtain = 1;
            ui.onMatchStart();
            ui.trail.home();
            input.releaseAll();
            acc = 0;
        } else if (gallery && gallery->close) {
            gallery.reset();
            scene.gd = inMatch ? session.gd.get() : nullptr;
            scene.setArena(inMatch ? session.arena : menuArena);
        } else if (!inMatch && !gallery && scene.arena() && scene.arena() != menuArena.get()) {
            scene.gd = nullptr;
            scene.setArena(training.practising() || training.playing() ? nullptr : menuArena); // another training map follows in a moment
            ui.onMatchLeft();
            match = 0;
            curtain = 1;
        }

        if (!inMatch && !gallery && !scene.arena() && !training.practising() && !training.playing()) scene.setArena(menuArena);

        // While waiting for a match, its map is made
        if (!playing && !gallery)
            if (const Arena* next = ui.nextMap()) scene.prepareMap(*next);

        // Scripted runs
        if (script) {
            script->wait -= dt;
            while (script->wait <= 0 && !script->m_lines.empty()) {
                std::istringstream l(script->m_lines.front());
                std::string cmd, a;
                l >> cmd;
                bool advance = true;
                if (cmd == "wait") l >> script->wait;
                else if (cmd == "ready") { // waits for the lobby, then for the match to run
                    hangGuard += dt;
                    if (session.state == Session::State::Lobby) {
                        const RosterEntry* me = session.me();
                        if (me && !me->ready) session.setReady(true);
                    }
                    advance = playing && session.view(1).phase == Phase::Playing;
                    if (!advance && (hangGuard > 40 || session.state == Session::State::Offline)) throw std::runtime_error("script: could not get into a match: " + session.error);
                } else if (cmd == "join") { l >> a; join(a); }
                else if (cmd == "remember") { l >> a; rejoin = RejoinFile(a); } // headless runs do not touch the player's own file
                else if (cmd == "loss") l >> settings.simLoss; // 1 = the cable is out. Only with --lag
                else if (cmd == "training") { l >> a; training.start(a, settings.name); if (!training.active()) throw std::runtime_error("script: " + training.error); }
                else if (cmd == "play") { // play [watch] WIZARDS easy|normal|hard[/LEVEL] tdm|lws|capture|night|- [MAP]: like the button "Fight!". WIZARDS: 8, or 1v4 for the two sides. LEVEL: of the friends, if it is another one
                    std::string many, level, m;
                    PlaySetup& p = settings.play = {};
                    l >> many;
                    if (many == "watch") p.watch = true, l >> many;
                    l >> level >> m;
                    const size_t v = many.find('v'), slash = level.find('/');
                    p.wizards = std::atoi(many.c_str());
                    const int ours = v == std::string::npos ? (p.wizards + 1) / 2 : p.wizards;
                    p.foes = v == std::string::npos ? p.wizards / 2 : std::atoi(many.c_str() + v + 1);
                    p.friends = ours - !p.watch;
                    auto named = [](const std::string& t) { return t == "easy" ? BotLevel::Easy : t == "hard" ? BotLevel::Hard : BotLevel::Normal; };
                    p.bots = named(level.substr(0, slash));
                    p.friendLevel = slash == std::string::npos ? p.bots : named(level.substr(slash + 1));
                    p.mode = modeFromKey(m);
                    if (p.mode == kNoVote) throw std::runtime_error("script: unknown mode " + m);
                    l >> p.map;
                    training.play(p, settings.name);
                    if (!training.active()) throw std::runtime_error("script: " + training.error);
                }
                else if (cmd == "host") { // host PORT PLACES BOTS [PASSWORD]: like "Host a game"
                    int bots = 0;
                    int places = kMaxPlayers;
                    l >> settings.host.port >> places >> bots >> settings.host.password;
                    settings.host.places = u8(places), settings.host.botPlaces = u8(bots);
                    training.host(settings.host, settings.name);
                    if (!training.active()) ui.trail.open(Screen::Host); // which says why
                }
                else if (cmd == "leave") ui.askToLeave(); // the question
                else if (cmd == "results") { // waits for them
                    advance = playing && session.view(1).phase == Phase::MatchEnd;
                    if (!advance && ((hangGuard += dt) > 300 || session.state == Session::State::Offline)) throw std::runtime_error("script: no results: " + session.error);
                }
                else if (cmd == "dummies") { // dummies N stand|walk|barrier|SPELL|ENEMY|easy|normal|hard COOLDOWNS [reset]: like the panel in the pause menu
                    l >> training.options.dummies >> a >> training.options.cooldowns;
                    static constexpr const char* spells[] = {"beam", "rock", "spray", "lightning", "mixed"};
                    training.options.mode = a == "walk" ? DummyMode::Walk : a == "barrier" ? DummyMode::Barrier : DummyMode::Stand;
                    for (int i = 0; i < 5; ++i)
                        if (a == spells[i]) training.options.mode = DummyMode::Cast, training.options.spell = DummySpell(i);
                    static constexpr const char* foes[] = {"-", "thrower", "frostbinder", "bulwark", "sapper", "mender", "rusher", "lich"};
                    static_assert(std::size(foes) == size_t(kFoeCount));
                    training.options.foe = Foe::None;
                    for (int i = 1; i < kFoeCount; ++i)
                        if (a == foes[i]) training.options.foe = Foe(i);
                    training.options.bot = a == "easy" ? BotLevel::Easy : a == "normal" ? BotLevel::Normal : a == "hard" ? BotLevel::Hard : BotLevel::None;
                    a.clear();
                    l >> a;
                    training.apply(a == "reset");
                }
                else if (cmd == "tutorial") {
                    l >> a;
                    if (a == "repeat") ui.tutorial.repeat();
                    else if (a == "skip") ui.tutorial.skip();
                    else if (a == "first") ui.tutorial.leave(training), ui.startFirstMatch();
                    else if (a == "leave") ui.tutorial.leave(training), training.stop();
                    else { int n = 1; l >> n; ui.tutorial.start(training, settings.name, l ? n - 1 : 0); } // start [LESSON]
                }
                else if (cmd == "behind") { // behind MAP: the map behind the menu
                    l >> a;
                    menuArena = std::make_shared<Arena>(parseArena(a, readTextFile(opt.base / "data/maps" / (a + ".json"))));
                    scene.setArena(menuArena);
                }
                else if (cmd == "offer") ui.offerTutorial = true;
                else if (cmd == "players") { // waits until this many players are on the server
                    size_t n = 0;
                    l >> n;
                    advance = session.roster.players.size() >= n;
                    if (!advance && ((hangGuard += dt) > 40 || session.state == Session::State::Offline)) throw std::runtime_error("script: not enough players: " + session.error);
                }
                else if (cmd == "vote") { // MODE: tdm, lws, capture or night. "rematch" at the end: the card of that name
                    std::string m, r;
                    l >> a >> m >> r;
                    session.vote(a == "-" ? "" : a, modeFromKey(m), r == "rematch");
                }
                else if (cmd == "votebots") { // blue|red|all N|- easy|normal|hard|-
                    std::string g, n, v;
                    l >> g >> n >> v;
                    session.voteBots(g == "blue" ? BotGroup::Blue : g == "red" ? BotGroup::Red : BotGroup::All, n == "-" ? kNoVote : u8(std::stoi(n)), v == "easy" ? BotLevel::Easy : v == "normal" ? BotLevel::Normal : v == "hard" ? BotLevel::Hard : BotLevel::None);
                }
                else if (cmd == "best") { int group = 1; l >> group; l >> settings.nights[size_t(glm::clamp(group, 1, kMaxPlayers) - 1)].wave; } // best GROUP WAVE: as if we had been there
                else if (cmd == "lobby") { // like the buttons there, without waiting for anything
                    l >> a;
                    if (a == "ready" || a == "unready") session.setReady(a == "ready");
                    else if (a == "mix") session.shuffleTeams();
                    else if (a == "join") session.joinMatch();
                    else if (a == "watch" || a == "play") session.watch(a == "watch");
                    else if (a == "blue" || a == "red") session.setTeam(a == "red");
                    else if (a == "wait") { // until we are in the lobby
                        advance = session.state == Session::State::Lobby;
                        if (!advance && ((hangGuard += dt) > 60 || session.state == Session::State::Offline)) throw std::runtime_error("script: not in the lobby: " + session.error);
                    } else throw std::runtime_error("script: lobby " + a + "?");
                }
                else if (cmd == "press" || cmd == "hold" || cmd == "release") {
                    while (l >> a) {
                        auto act = actionFromName(a);
                        if (!act) throw std::runtime_error("script: unknown action " + a);
                        if (cmd != "release") input.press(*act, true);
                        if (cmd != "hold") input.press(*act, false);
                    }
                } else if (cmd == "aim") { vec2 p; l >> p.x >> p.y; script->aim = p; }
                else if (cmd == "aimrel") { vec2 p; l >> p.x >> p.y; script->aim = session.self.pos + p; }
                else if (cmd == "shot") { l >> a; renderer.screenshot(a); script->wait = 0.05f; }
                else if (cmd == "ui") { l >> settings.uiScale; }
                else if (cmd == "palette") { l >> settings.teamColours; }
                else if (cmd == "learned") { bool on = true; l >> on; settings.learned = on ? 255 : 0; }
                else if (cmd == "tab") { int n = 0; l >> n; ui.showTab(n); }
                else if (cmd == "book") {
                    int tab = 0;
                    l >> tab;
                    ElementSet mix;
                    while (l >> a) pushElement(mix, elementFromName(a));
                    ui.showBook(tab, mix);
                } else if (cmd == "bind") {
                    l >> a;
                    const auto act = actionFromName(a);
                    std::string key;
                    std::getline(l >> std::ws, key);
                    if (!act) throw std::runtime_error("script: unknown action " + a);
                    settings.keys[size_t(*act)] = {false, int(SDL_GetScancodeFromName(key.c_str()))};
                }
                else if (cmd == "zoom") { float z; l >> z; scene.zoom(z); }
                else if (cmd == "debug") ui.showDebug = true;
                else if (cmd == "pause") ui.paused = !ui.paused;
                else if (cmd == "screen") { l >> a; if (a == "night") settings.play.mode = u8(Mode::LongNight); ui.trail.home(); ui.trail.open(a == "friends" ? Screen::Friends : a == "learn" ? Screen::Learn : a == "training" ? Screen::Training : a == "tutorial" ? Screen::Tutorial : a == "play" || a == "night" ? Screen::Play : a == "host" ? Screen::Host : a == "internet" ? Screen::Internet : a == "maps" ? Screen::Maps : a == "connect" ? Screen::Connect : a == "settings" ? Screen::Settings : a == "spellbook" ? Screen::Spellbook : a == "magicks" ? Screen::Magicks : a == "wizard" ? Screen::Wizard : Screen::Main); }
                else if (cmd == "magicks") { // magicks KEY...: the ones to take along, named as in magicks.json
                    settings.magicks = 0;
                    while (l >> a) {
                        if (magickFromKey(a) == Magick::None) throw std::runtime_error("script: unknown magick " + a);
                        settings.magicks |= magickBit(magickFromKey(a));
                    }
                }
                else if (cmd == "gfx") { GraphicsOptions& g = settings.gfx; int o, b; l >> g.msaa >> g.shadowSize >> o >> b >> g.renderScale; g.outlines = o; g.bloom = b; ui.graphicsChanged = true; }
                else if (cmd == "move" || cmd == "down" || cmd == "up") { // real input events: move X Y | down/up KEYNAME or mouse1-3
                    SDL_Event ev{};
                    if (cmd == "move") {
                        ev.type = SDL_EVENT_MOUSE_MOTION;
                        l >> ev.motion.x >> ev.motion.y;
                        script->aim.reset();
                    } else {
                        bool down = cmd == "down";
                        std::getline(l >> std::ws, a);
                        if (a.starts_with("mouse")) {
                            ev.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                            ev.button.button = Uint8(a.back() - '0');
                        } else {
                            ev.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                            ev.key.scancode = SDL_GetScancodeFromName(a.c_str());
                            ev.key.key = SDL_GetKeyFromScancode(ev.key.scancode, SDL_KMOD_NONE, true);
                        }
                    }
                    SDL_PushEvent(&ev);
                    script->wait = 0.04f;
                }
                else if (cmd == "gallery") { // gallery FORM STRENGTH DISTANCE LETHAL SPEED element...
                    if (!gallery) openGallery();
                    if (!gallery) throw std::runtime_error("script: no gallery");
                    l >> gallery->cast >> gallery->strength >> gallery->distance >> gallery->lethal >> gallery->speed;
                    gallery->spell.clear();
                    while (l >> a)
                        if (auto act = actionFromName(a); act && int(*act) < kBasicElementCount) pushElement(gallery->spell, Element(int(*act)));
                    gallery->running = true;
                    gallery->restart();
                }
                else if (cmd == "arena") { l >> a; openGallery(a); if (!gallery) throw std::runtime_error("script: there is no picture of the map " + a); }
                else if (cmd == "fight") { u32 seed; l >> a >> seed; openGallery(a, {Gallery::Show::Fight, seed}); } // eight bots that cast anything, always the same fight for the same seed
                else if (cmd == "match") { // match MAP tdm|lws|capture|night BOTS SEED: a real match between bots, always the same one for the same seed
                    std::string m;
                    int n = kMaxPlayers;
                    u32 seed = 1;
                    l >> a >> m >> n >> seed;
                    openGallery(a, {Gallery::Show::Match, seed, m == "capture" ? Mode::Capture : m == "night" ? Mode::LongNight : m == "lws" ? Mode::LastWizardStanding : Mode::TeamDeathmatch, n});
                }
                else if (cmd == "skip") { float s = 0; l >> s; gallery->skip(s); } // seconds of the match
                else if (cmd == "follow") { l >> gallery->follow; gallery->watch.reset(); }
                else if (cmd == "watch") { vec2 p; l >> p.x >> p.y; gallery->watch = p; }
                else if (cmd == "stage") { int n = 2; l >> a >> n; openGallery(a, {Gallery::Show::Stage, 1, Mode::TeamDeathmatch, n}); } // stage MAP WIZARDS: they do what the cues say
                else if (cmd == "put") { int who = 0; vec2 p; float health = 100; l >> who >> p.x >> p.y >> health; gallery->put(u8(who), p, health); } // put SLOT X Z [HEALTH]
                else if (cmd == "cue") { // cue SLOT FROM UNTIL cast|self|magick|move X Z element...
                    Gallery::Cue c;
                    int who = 0;
                    l >> who >> c.from >> c.until >> a >> c.aim.x >> c.aim.y;
                    c.who = u8(who);
                    c.button = a == "self" ? BtnSelf : a == "magick" ? BtnMagick : a == "move" ? BtnMove : BtnCast;
                    while (l >> a)
                        if (auto act = actionFromName(a); act && int(*act) < kBasicElementCount) pushElement(c.spell, Element(int(*act)));
                    gallery->cues.push_back(c);
                }
                else if (cmd == "window") { int x, y; l >> x >> y; if (window) SDL_SetWindowSize(window, x, y); }
                else if (cmd == "fullscreen") { l >> settings.fullscreen; ui.graphicsChanged = true; }
                else if (cmd == "minimize") { if (window) SDL_MinimizeWindow(window); }
                else if (cmd == "restore") { if (window) SDL_RestoreWindow(window); }
                else if (cmd == "clean") scene.fx.clear(); // nothing left of earlier spells
                else if (cmd == "walls") { l >> gallery->walls; gallery->restart(); }
                else if (cmd == "mapdebug") l >> ui.mapDebug;
                else if (cmd == "view") { vec2 p; float h, pitch; l >> p.x >> p.y >> h >> pitch; gallery->look_at(p, h, pitch); } // free camera, looks north
                else if (cmd == "shields") l >> gallery->shields; // 1: all shields on oneself side by side
                else if (cmd == "empty") l >> gallery->empty; // 1: no wizards
                else if (cmd == "mirror") l >> gallery->mirror;
                else if (cmd == "push") { vec2 p, s; l >> p.x >> p.y >> s.x >> s.y; gallery->push(p, s); } // push X Z SPEEDX SPEEDZ
                else if (cmd == "points") { // points HOLD...: -1 = blue holds it, 1 = red, in between = being taken
                    gallery->points.clear();
                    for (float h; l >> h;) gallery->points.push_back({std::abs(h) < 1 ? kNoActor : h < 0 ? u8(0) : u8(1), h, false});
                }
                else if (cmd == "circle") l >> gallery->circle;
                else if (cmd == "look") l >> gallery->look;
                else if (cmd == "wear") { WizardLook w; l >> w.hat >> w.robe >> w.staff; gallery->wear = unpackLook(packLook(w), 0); }
                else if (cmd == "turn") l >> gallery->turn;
                else if (cmd == "victory") l >> gallery->victory;
                else if (cmd == "perf") {
                    l >> a;
                    if (a == "memory") {
                        l >> a;
                        Renderer::Memory m = renderer.memory();
                        std::printf("MEMORY %s program %.1f MB graphics %.1f MB buffers+images %u descriptor sets %d sounds left out %d swapchains %d\n", a.c_str(), double(programMemory()) / 1e6, double(m.bytes) / 1e6, m.allocations, m.sets, audio.dropped(), m.swapchains);
                        std::fflush(stdout);
                    } else if (a == "start") { perf.clear(); measuring = true; }
                    else {
                        l >> a;
                        measuring = false;
                        for (size_t c = 0; c < kColumns && !perf.empty(); ++c) {
                            std::vector<float> x;
                            for (auto& p : perf) x.push_back(p[c]);
                            std::sort(x.begin(), x.end());
                            double sum = 0;
                            for (float f : x) sum += double(f);
                            auto slow = x.end() - std::upper_bound(x.begin(), x.end(), 1000.f / 60);
                            std::printf("PERF %s %-14s avg %.3f p95 %.3f p99 %.3f max %.3f over16.7 %d n %zu\n", a.c_str(), c < kPassCount ? passName(Pass(c)) : kExtra[c - kPassCount],
                                        sum / double(x.size()), double(x[x.size() * 95 / 100]), double(x[x.size() * 99 / 100]), double(x.back()), int(slow), x.size());
                        }
                        std::fflush(stdout);
                    }
                }
                else if (cmd == "preset") { l >> a; settings.applyPreset(a == "low" ? Settings::Low : a == "medium" ? Settings::Medium : Settings::High); ui.graphicsChanged = true; }
                else if (cmd == "comfort") { l >> settings.flash >> settings.cameraShake >> settings.gfx.bloomAmount >> settings.gfx.brightness; ui.graphicsChanged = true; }
                else if (cmd == "advise") { l >> a; ui.advice = a == "low" ? Settings::Low : Settings::Medium; }
                else if (cmd == "status") logInfo("state {} ping {} pos {:.1f} {:.1f} queue {} correction {:.4f}", int(session.state), session.stats().ping, session.self.pos.x, session.self.pos.y, int(session.self.queue.n), session.stats().correction);
                else if (cmd == "quit") running = false;
                else throw std::runtime_error("script: unknown command " + cmd);
                if (!advance) break;
                hangGuard = 0;
                script->m_lines.pop_front();
            }
            if (script->m_lines.empty() && script->wait <= 0 && opt.headless) running = false;
        }

        // Fixed 60 Hz input and prediction
        acc = playing ? std::min(acc + double(dt), 0.25) : 0;
        while (acc >= double(kDt)) {
            acc -= double(kDt);
            if (!ui.choosing()) ui.aim = script && script->aim ? *script->aim : scene.pickGround(mouse, {float(w), float(h)}); // while the mouse points at a wheel, the wizard goes on as before
            const vec2 aim = ui.aim;
            InputCmd cmd = input.take(aim);
            ui.onElements(cmd);
            for (const CastEvent& c : session.step(cmd)) {
                ui.onCast(c);
                if (!gallery && c.kind != CastKind::Fail) scene.fx.onOwnCast(c);
            }
        }

        // The camera leans towards the cursor, but not while it is used for a menu or a script aims by coordinates
        bool lean = playing && !gallery && mouseSeen && focused && !ui.paused && !(script && script->aim);
        if (!ui.choosing()) scene.setCursor(lean ? std::optional(mouse) : std::nullopt, {float(w), float(h)}, settings.cameraShift);

        // Draw
        auto sceneStart = Clock::now();
        ui.cpuGame = ms(t, sceneStart);
        ui.times = renderer.times();
        scene.fx.amount = settings.gfx.particles;
        scene.fx.flashScale = settings.flash;
        ui.begin(window, {float(w), float(h)}, dt);
        const bool leaving = !inMatch && (training.practising() || training.playing() || (session.startsIn().value_or(1) < 0.25 && session.roster.waitFor == kNoTeam && session.me() && (session.me()->ready || session.watching()))); // the match is about to appear
        curtain = gallery ? 0.f : glm::clamp(curtain + (leaving ? dt / 0.2f : -dt / 0.3f), 0.f, 1.f);
        Conductor::Choice music;
        if (gallery) {
            session.takeEvents();
            gallery->update(dt);
            music = {}; // here one listens to the spells
            gallery->draw(dt, settings.cameraShake);
            if (!scene.ready()) ui.mapLoading(true);
            ui.mapOverlay();
            if (!opt.headless || ui.showDebug) gallery->panel(tune, renderer.times());
            if (!gallery->otherArena.empty()) openGallery(std::string(gallery->otherArena));
        } else if (inMatch) {
            scene.resetZoom(); // the gallery may have changed it
            // Slow motion for the kill that decides the match. Only the picture is late; it catches up afterwards.
            bool over = session.view(1).phase == Phase::MatchEnd;
            if (session.matchInfo.mode == Mode::LastWizardStanding && session.view(1).phase == Phase::RoundEnd)
                for (const RosterEntry& p : session.roster.players) over = over || (p.slot == session.view(1).winner && p.score >= session.matchInfo.roundsToWin);
            float hold = tune("moments.finalHold"), ease = tune("moments.finalEase"), pace = 1;
            if (!over) finaleTime = 0;
            else if (finaleTime == 0 && session.matchInfo.mode != Mode::Capture && session.lastDeath.tick > 0 && session.newestTick() - session.lastDeath.tick < 40) {
                finaleTime = 1e-4f;
                scene.finale = {session.lastDeath.pos, true, tune("moments.finalZoom")};
                audio.duck(1, hold + ease);
                audio.play(Sound::FinalBlow, scene.fx.tune("sound.finalBlow.volume"));
            }
            if (finaleTime > 0) {
                finaleTime += dt;
                pace = glm::mix(tune("moments.finalSpeed"), 1.f, glm::smoothstep(hold, hold + ease, finaleTime));
                session.presentationLag = std::max(0.0, session.presentationLag + double(finaleTime < hold + ease ? dt * (1 - pace) : -dt * 0.3f));
            }
            ui.finale = finaleTime > 0 ? std::max(0.f, hold + ease - finaleTime) : 0;
            scene.finale.on = ui.finale > 0;
            WorldView view = session.view(float(acc / double(kDt)));
            for (const GameEvent& e : session.takeEvents()) {
                scene.fx.onEvent(e, session.slot);
                ui.onEvent(e, session);
            }
            for (u32 seq : session.takeRejectedCasts()) scene.fx.cancel(seq);
            ui.tutorial.update(training, session, view, playing && !ui.paused ? dt : 0);
            ui.spectator.update(view, session.slot, session.matchInfo.mode, input.down(Action::Cast), input.down(Action::Move), playing ? dt : 0);
            scene.build(view, {session.slot, session.matchInfo.mode, &session.everyone, ui.spectator.on() ? std::optional(ui.spectator.place()) : std::nullopt}, dt * pace, settings.cameraShake);
            if (!scene.ready()) ui.mapLoading(true), curtain = 1;
            else ui.curtain(curtain);
            if (session.matchInfo.mode == Mode::Sandbox) ui.mapOverlay();
            ui.hud(view, input, dt);
            Conductor::Stage goals = Conductor::stage(session);
            goals.proud = ui.nightRecord(view);
            music = conductor.match(view, goals);
            if (ui.tutorial.on()) music = ui.tutorial.finished() ? Conductor::Choice{Tune::Won, 0} : Tutorial::Step(ui.tutorial.step()) == Tutorial::Step::Fight ? Conductor::Choice{Tune::Night, 1} : Conductor::Choice{Tune::Match, 0};
            if (!playing) ui.lostConnection();
            else if (ui.paused) ui.pauseMenu();
            ui.tutorial.travel(training);
        } else {
            scene.buildMenu(dt, ui.stage(), ui.stageMiddle);
            music = conductor.menu();
            if (!scene.ready()) ui.mapLoading(false), curtain = 1;
            else ui.curtain(curtain);
            if (scene.ready() && firstStart) {
                if (settings.preset() == Settings::High)
                    if (auto a = advice.frame(renderer.times().gpuTotal); a && *a != PresetAdvice::High) ui.advice = Settings::Preset(*a);
                if (!offered && (offerWait += dt) > 0 && (advice.done() || offerWait > 4 || settings.preset() != Settings::High)) offered = ui.offerTutorial = true; // after the advice, so that the menu does not jump twice
            }
            ui.menus();
        }
        audio.endFrame();
        if (!firstPicture) audio.music(music.mood, music.level); // the notes are made after the first picture, so that the start is as quick as ever
        ImDrawData* draw = ui.end();
        ui.cpuScene = ms(sceneStart, Clock::now());
        if (measuring) {
            const FrameTimes& f = renderer.times();
            auto& p = perf.emplace_back();
            std::copy(f.gpu.begin(), f.gpu.end(), p.begin());
            p[kPassCount] = f.gpuTotal;
            p[kPassCount + 1] = ui.cpuGame;
            p[kPassCount + 2] = ui.cpuScene;
            p[kPassCount + 3] = f.cpuRecord;
        }
        if (!renderer.render(scene.frame, draw, {uint32_t(w), uint32_t(h)})) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (firstPicture) {
            firstPicture = false;
            logInfo("start-up: {:.0f} ms to the first picture (graphics {:.0f}, of it pipelines {:.0f}; sounds {:.0f}; models {:.0f}; first map {:.0f})", ms(programStart, Clock::now()), ms(programStart, afterRenderer), renderer.pipelineTime,
                    ms(afterModels, afterAudio), ms(afterRenderer, afterModels), ms(t, Clock::now()));
        }

        if (ui.graphicsChanged) {
            ui.graphicsChanged = false;
            renderer.setOptions(settings.gfx);
            settings.gfx.msaa = renderer.options().msaa;
            if (window) SDL_SetWindowFullscreen(window, settings.fullscreen);
        }
        if (ui.settingsChanged) {
            ui.settingsChanged = false;
            if (!settingsFile.empty()) settings.save(settingsFile);
        }
        if (ui.quit) running = false;
    }
    training.stop();
    if (session.state != Session::State::Lost) { // otherwise it is no goodbye, and starting the game again may help
        session.disconnect();
        rejoin.update(session, now);
    }
    if (opt.validation) {
        logInfo("{} validation message(s)", Device::validationErrors);
        return Device::validationErrors ? 3 : 0;
    }
    return 0;
}

} // namespace wz
