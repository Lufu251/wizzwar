#include "app.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <cstring>

static const char* kUsage =
    "wizzwar [options]\n"
    "  --connect HOST[:PORT]  join a server right away\n"
    "  --password TEXT        password for --connect\n"
    "  --name NAME            your wizard's name\n"
    "  --sim-latency MS       debug: add this much ping\n"
    "  --sim-loss PERCENT     debug: lose this share of all packets\n"
    "  --size WxH             window size\n"
    "  --gallery              open the spell gallery\n"
    "  --effects DIR          debug: read effects.json and arenas.json from here and watch them\n"
    "  --fps N                debug: frame limit of a headless run\n"
    "  --step N               debug: every frame of a headless run counts 1/N s, at full speed. Always the same pictures\n"
    "  --script FILE          debug: play a scripted demo\n"
    "  --headless             debug: render without a window\n"
    "  --validation           debug: enable the Vulkan validation layers\n";

int main(int argc, char** argv) {
    wz::AppOptions o;
    const char* base = SDL_GetBasePath();
    o.base = base ? base : "";
    for (int i = 1; i < argc; ++i) {
        auto is = [&](const char* n) { return !std::strcmp(argv[i], n); };
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::fputs(kUsage, stderr);
                std::exit(2);
            }
            return argv[++i];
        };
        if (is("--connect")) o.connect = value();
        else if (is("--password")) o.password = value();
        else if (is("--name")) o.name = value();
        else if (is("--sim-latency")) o.lagMs = std::max(0, std::atoi(value()));
        else if (is("--sim-loss")) {
            o.loss = float(std::atof(value())) / 100;
            o.lagMs = std::max(0, o.lagMs);
        } else if (is("--size")) {
            if (std::sscanf(value(), "%dx%d", &o.width, &o.height) != 2 || o.width < 100 || o.height < 100) o.width = 1600, o.height = 900;
        } else if (is("--script")) o.script = value();
        else if (is("--gallery")) o.gallery = true;
        else if (is("--effects")) o.effects = value();
        else if (is("--fps")) o.fps = std::max(1, std::atoi(value()));
        else if (is("--step")) o.step = 1 / std::max(1.f, float(std::atof(value())));
        else if (is("--headless")) o.headless = true;
        else if (is("--validation")) o.validation = true;
        else {
            std::fputs(kUsage, stderr);
            return is("--help") ? 0 : 2;
        }
    }
    if (enet_initialize() != 0) {
        std::fputs("cannot start networking\n", stderr);
        return 1;
    }
    int code = 1;
    try {
        code = wz::runApp(o);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        if (!o.headless) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Wizzwar", e.what(), nullptr);
    }
    enet_deinitialize();
    return code;
}
