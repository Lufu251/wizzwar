#pragma once
#include <chrono>
#include <cstdio>
#include <ctime>
#include <format>
#include <string>

namespace wz {
template <class... T> void logInfo(std::format_string<T...> f, T&&... args) {
    std::time_t t = std::time(nullptr);
    std::tm now{}; // not std::localtime: in training the server logs from its own thread
#ifdef _WIN32
    localtime_s(&now, &t);
#else
    localtime_r(&t, &now);
#endif
    char buf[16];
    std::strftime(buf, sizeof buf, "%H:%M:%S", &now);
    std::string s = std::format(f, std::forward<T>(args)...);
    std::printf("[%s] %s\n", buf, s.c_str());
    std::fflush(stdout);
}
} // namespace wz
