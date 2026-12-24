#pragma once
#include <chrono>
#include <cstdio>
#include <ctime>
#include <format>
#include <string>

namespace wz {
template <class... T> void logInfo(std::format_string<T...> f, T&&... args) {
    std::time_t t = std::time(nullptr);
    char buf[16];
    std::strftime(buf, sizeof buf, "%H:%M:%S", std::localtime(&t));
    std::string s = std::format(f, std::forward<T>(args)...);
    std::printf("[%s] %s\n", buf, s.c_str());
    std::fflush(stdout);
}
} // namespace wz
