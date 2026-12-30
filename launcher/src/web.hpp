// Reads one address over HTTPS, with what the system brings along: WinHTTP on Windows, libcurl on Linux.
#pragma once
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>

namespace wz::launcher {

struct NoConnection : std::runtime_error { using std::runtime_error::runtime_error; };
struct Answer {
    int status = 0; // 200: all is well
    std::string body;
};
constexpr const char* kUserAgent = "wizzwar-launcher"; // GitHub wants a name

// most: more bytes than this are an error. got: how many there are so far; may throw to stop. Throws NoConnection if there is no answer
Answer get(const std::string& url, std::uint64_t most, const std::function<void(std::uint64_t)>& got);

} // namespace wz::launcher
