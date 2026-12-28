#include "log.hpp"
#include "server.hpp"
#include <atomic>
#include <charconv>
#include <csignal>
#include <cstring>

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
        else if (!std::strcmp(argv[i], "--port")) {
            const char *text = value(), *end = text + std::strlen(text);
            const auto [stop, error] = std::from_chars(text, end, port);
            if (error != std::errc() || stop != end || port < 0 || port > 65535) {
                std::fputs("error: --port must be 0-65535\n", stderr);
                return 2;
            }
        }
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
        if (port >= 0) cfg.port = u16(port);
        if (password) cfg.password = password;
        if (cfg.password.size() > kMaxPassword) throw std::runtime_error("--password is longer than 64 characters");
        Server server(cfg, data);
        logInfo("\"{}\" is listening on UDP port {} ({} players max, {})", cfg.name, server.port(), cfg.maxPlayers, cfg.password.empty() ? "no password" : "password required");
        server.run(g_stop);
        logInfo("shutting down");
        server.shutdown("The server is shutting down.");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        code = 1;
    }
    enet_deinitialize();
    return code;
}
