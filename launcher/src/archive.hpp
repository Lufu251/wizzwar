// Unpacks the package of a release: .zip or .tar.gz.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace wz::launcher {

// Names in the files and in our own lists are always UTF-8 with /
inline std::string toUtf8(const std::filesystem::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
inline std::filesystem::path fromUtf8(std::string_view s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

struct FileInfo {
    std::uint64_t size = 0;
    std::string sha256;
    bool operator==(const FileInfo&) const = default;
};
using FileList = std::map<std::string, FileInfo>; // by its place in the game's folder

// How far it is. May throw to stop everything
using Progress = std::function<void(std::uint64_t done, std::uint64_t total)>;

// Puts the content of the one folder in the package into `to`. Throws if anything is wrong with the package, also if a file wants to lie elsewhere
FileList unpack(std::string_view package, const std::filesystem::path& to, const Progress& progress = {});
void writeFile(const std::filesystem::path& file, std::string_view content); // throws if not all of it could be written

} // namespace wz::launcher
