#include "log.hpp"
#include "server.hpp"
#include <atomic>
#include <csignal>
#include <cstring>
#include <thread>

static std::atomic<bool> g_stop{false};

static const char* kUsage =
    "wizzwar_server [options]\n"
    "  --config FILE     server settings (default: DATA/server.json)\n"
    "  --data DIR        data directory (default: data next to the program, or ./data)\n"
    "  --port N          override the UDP port\n"
    "  --password TEXT   override the password (visible to other users of this machine)\n";

int main(int argc, char** argv) {
    using namespace wz;
    namespace fs = std::filesystem;
    fs::path data, config;
    int port = -1;
    const char* password = nullptr;
    for (int i = 1; i < argc; ++i) {
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::fputs(kUsage, stderr);
                std::exit(2);
            }
            return argv[++i];
        };
        if (!std::strcmp(argv[i], "--config")) config = value();
        else if (!std::strcmp(argv[i], "--data")) data = value();
        else if (!std::strcmp(argv[i], "--port")) port = std::atoi(value());
        else if (!std::strcmp(argv[i], "--password")) password = value();
        else {
            std::fputs(kUsage, stderr);
            return std::strcmp(argv[i], "--help") ? 2 : 0;
        }
    }
    if (data.empty()) {
        fs::path beside = fs::path(argv[0]).parent_path() / "data";
        data = fs::exists(beside / "balance") ? beside : fs::path("data");
    }
    if (config.empty()) config = data / "server.json";

    if (enet_initialize() != 0) {
        std::fputs("cannot start networking\n", stderr);
        return 1;
    }
    std::signal(SIGINT, [](int) { g_stop = true; });
    std::signal(SIGTERM, [](int) { g_stop = true; });

    int code = 0;
    try {
        ServerConfig cfg = loadServerConfig(config);
        if (port >= 0) {
            if (port > 65535) throw std::runtime_error("--port must be 0-65535");
            cfg.port = u16(port);
        }
        if (password) cfg.password = password;
        Server server(cfg, data);
        logInfo("\"{}\" is listening on UDP port {} ({} players max, {})", cfg.name, server.port(), cfg.maxPlayers, cfg.password.empty() ? "no password" : "password required");

        using Clock = std::chrono::steady_clock;
        const auto step = std::chrono::nanoseconds(1'000'000'000 / kTickRate);
        auto next = Clock::now() + step;
        while (!g_stop) {
            auto now = Clock::now();
            if (now < next) {
                int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(next - now).count());
                if (ms > 0) server.pump(ms);
                else std::this_thread::sleep_until(next);
                continue;
            }
            server.pump(0);
            server.tick();
            next += step;
            if (now - next > std::chrono::milliseconds(250)) next = now; // the machine was asleep; do not try to catch up
        }
        logInfo("shutting down");
        server.shutdown("The server is shutting down.");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        code = 1;
    }
    enet_deinitialize();
    return code;
}
