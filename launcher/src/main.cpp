// Wizzwar Launcher: gets the newest release from GitHub and starts it.
#include "files.hpp"
#include "system.hpp"
#include "window.hpp"
#include <SDL3/SDL_main.h>
#include <chrono>
#include <cstring>

using namespace wz::launcher;
namespace fs = std::filesystem;

static const char* kUsage =
    "wizzwar-launcher [options]\n"
    "  --root DIR             debug: install into this folder and leave the menu of the desktop alone\n"
    "  --api URL              debug: where the releases are\n"
    "  --picture STATE FILE   debug: draw one state without a window: looking, first, downloading, installing, ready, updated, offline, nothing, failed, checking, different\n"
    "  --size WxH             debug: of the picture\n";

static void complain(const std::string& s) {
    std::fprintf(stderr, "%s\n", s.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Wizzwar", s.c_str(), nullptr);
}

// Starts the game and looks after it for a moment. Empty: it runs
static std::string startGame(const Game& game) {
    std::error_code ec;
#ifndef _WIN32
    fs::permissions(game.program(), fs::perms::owner_exec, fs::perm_options::add, ec);
#endif
    const std::string program = toUtf8(game.program()), folder = toUtf8(game.folder());
    const char* args[] = {program.c_str(), nullptr};
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args);
    SDL_SetStringProperty(p, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, folder.c_str());
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_Process* run = SDL_CreateProcessWithProperties(p);
    SDL_DestroyProperties(p);
    if (!run) return std::string("Wizzwar cannot be started: ") + SDL_GetError() + "\nChoose Repair in the launcher.";
    int code = 0;
    bool over = false;
    for (int i = 0; i < 15 && !over; ++i) SDL_Delay(100), over = SDL_WaitProcess(run, false, &code);
    SDL_DestroyProcess(run); // the game goes on
    return over && code ? "Wizzwar has stopped right after the start.\nIf this happens again, choose Repair in the launcher. The game needs a graphics card and driver with Vulkan 1.3." : "";
}

static State example(const std::string& name) {
    State s;
    s.version = Version{2, 6, 0};
    s.notes = "## What's new\n\nRocks hit what you see them hit, bots protect themselves, and everybody votes on how strong they are.\n\n**Rocks and ice shards**\n- **A hit on your screen is a hit.** Rocks and shards could strike a running wizard, "
              "do no damage and fly on to somebody behind them. In our tests that happened to 8 of 20 throws without any lag, and to 16 of 20 with a ping of 100 ms. Now it is none.\n- **Fairer to dodge.** Now you nearly always see it reach you first.\n"
              "  - `voteBots` in *server.json* covers both, see [hosting](docs/hosting.md)\n\n**Bots**\n- **They notice what happens to them.** They answer a beam with a barrier, and put out their fire with water.\n\n## Download\n\n| a | b |\n";
    s.kind = State::Ready;
    if (name == "looking") s.kind = State::Looking;
    else if (name == "first") s.kind = State::Downloading, s.version.reset(), s.next = Version{2, 6, 0}, s.done = 4200000, s.total = 13653304;
    else if (name == "downloading") s.kind = State::Downloading, s.next = Version{2, 7, 0}, s.done = 9100000, s.total = 13653304;
    else if (name == "installing") s.kind = State::Installing, s.next = Version{2, 7, 0}, s.done = 7, s.total = 9;
    else if (name == "updated") s.message = "Updated to 2.6.0.", s.more = "2 files that you changed are still in use. If something does not work, choose Repair.";
    else if (name == "offline") s.kind = State::Offline, s.message = "No connection to GitHub.", s.more = "Could not resolve hostname";
    else if (name == "nothing") s.kind = State::Offline, s.version.reset(), s.notes.clear(), s.message = "No connection to GitHub.", s.more = "Could not resolve hostname";
    else if (name == "failed") s.kind = State::Failed, s.message = "Cannot replace the folder /home/somebody/.local/share/Wizzwar/game. Close Wizzwar and every window that shows this folder, then try again.";
    else if (name == "checking") s.kind = State::Checking, s.done = 6, s.total = 9;
    else if (name == "different") s.kind = State::Different, s.differences = {{"assets/models/wizard.glb", true}, {"data/balance/bots.json", false}, {"data/server.json", false}};
    else s.message = "You have the newest version.";
    return s;
}
static int picture(const std::string& state, const char* file, int w, int h) {
    SDL_Surface* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if (!renderer) return std::fprintf(stderr, "%s\n", SDL_GetError()), 1;
    {
        Window window(renderer);
        for (int i = 0; i < 3; ++i) window.draw(example(state), 0.02f);
        SDL_FlushRenderer(renderer);
    }
    const bool ok = SDL_SavePNG(surface, file);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    return ok ? 0 : 1;
}

static int run(fs::path root, const std::string& api) {
    const bool real = root.empty();
    if (real) root = homeFolder();
    fs::create_directories(root);
    const auto lock = Lock::take(root);
    if (!lock) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Wizzwar", "The launcher is already open.", nullptr);
        return 0;
    }
    if (real) try {
        settleDown(root, WZ_VERSION, files::licenses, {{32, files::icon32}, {48, files::icon48}, {64, files::icon64}, {128, files::icon128}, {256, files::icon256}});
    } catch (const std::exception& e) { // it works without
        std::fprintf(stderr, "no menu entry: %s\n", e.what());
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(std::string("cannot open a window: ") + SDL_GetError());
    struct Quit { ~Quit() { SDL_Quit(); } } quit;
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    float size = std::max(1.f, SDL_GetDisplayContentScale(display));
    if (SDL_Rect room; SDL_GetDisplayUsableBounds(display, &room)) size = std::min({size, float(room.w) * 0.95f / kWidth, float(room.h) * 0.9f / kHeight});
    SDL_Window* w = nullptr;
    SDL_Renderer* r = nullptr;
    if (!SDL_CreateWindowAndRenderer("Wizzwar", int(kWidth * size), int(kHeight * size), SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &w, &r)) throw std::runtime_error(std::string("cannot open a window: ") + SDL_GetError());
    SDL_SetWindowMinimumSize(w, 540, 384);
    SDL_SetRenderVSync(r, 1);
    if (SDL_IOStream* f = SDL_IOFromConstMem(files::icon64.data(), files::icon64.size()))
        if (SDL_Surface* icon = SDL_LoadPNG_IO(f, true)) SDL_SetWindowIcon(w, icon), SDL_DestroySurface(icon);

    {
        Window window(r);
        Updater updater(root, api, get, isRunning);
        updater.update();
        auto last = std::chrono::steady_clock::now();
        int soon = 3; // pictures without waiting: after an event the interface needs more than one until everything has settled
        for (bool open = true; open;) {
            SDL_Event e;
            const bool busy = updater.state().busy();
            if (busy) soon = 3;
            else if (soon) --soon;
            if (SDL_WaitEventTimeout(&e, busy ? 30 : soon ? 10 : 1000)) do {
                soon = 3;
                if (e.type == SDL_EVENT_QUIT) open = false;
                window.handle(e, SDL_GetWindowPixelDensity(w));
            } while (SDL_PollEvent(&e));
            const auto now = std::chrono::steady_clock::now();
            const Press p = window.draw(updater.state(), std::chrono::duration<float>(now - last).count());
            last = now;
            SDL_RenderPresent(r);
            if (p == Press::TryAgain) updater.update();
            else if (p == Press::Check) updater.check();
            else if (p == Press::Repair) updater.repair();
            else if (p == Press::Leave) updater.enough();
            else if (p == Press::Play) {
                const std::string problem = startGame(updater.game());
                if (problem.empty()) open = false;
                else complain(problem);
            }
        }
        SDL_HideWindow(w); // whatever is still going on ends in the next moment
    }
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(w);
    return 0;
}

int main(int argc, char** argv) {
    fs::path root;
    std::string api = "https://api.github.com/repos/Lufu251/wizzwar/releases", state;
    const char* file = nullptr;
    int w = kWidth, h = kHeight;
    for (int i = 1; i < argc; ++i) {
        auto is = [&](const char* n, int values) { return !std::strcmp(argv[i], n) && i + values < argc; };
        if (is("--root", 1)) root = fs::absolute(fromUtf8(argv[++i]));
        else if (is("--api", 1)) api = argv[++i];
        else if (is("--picture", 2)) state = argv[++i], file = argv[++i];
        else if (is("--size", 1) && std::sscanf(argv[i + 1], "%dx%d", &w, &h) == 2) ++i;
        else return std::fputs(kUsage, stderr), 2;
    }
    SDL_SetAppMetadata("Wizzwar", WZ_VERSION, "wizzwar"); // the same name as wizzwar.desktop, so that desktops put the two together
    try {
        return file ? picture(state, file, w, h) : run(root, api);
    } catch (const std::exception& e) {
        complain(std::string("The launcher cannot go on: ") + e.what());
        return 1;
    }
}
