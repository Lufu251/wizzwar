// What GitHub says about a release: its number, its package for this computer, and what is new.
// The launcher does not update itself, so what it expects here has to stay true for every later release (see docs/building.md).
#pragma once
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wz::launcher {

struct Version {
    int major = 0, minor = 0, patch = 0;
    auto operator<=>(const Version&) const = default;
};
std::optional<Version> parseVersion(std::string_view s); // "2.6.0" or "v2.6.0"
std::string toText(const Version& v);

#ifdef _WIN32
constexpr const char* kSystem = "windows-x64.zip";
#else
constexpr const char* kSystem = "linux-x64.tar.gz";
#endif

struct Release {
    Version version;
    std::string url; // of the package. Empty: there is none for this system (yet)
    std::uint64_t size = 0;
    std::string sha256; // empty if GitHub did not say
    std::string notes;  // Markdown
};
Release parseRelease(const std::string& answer, std::string_view system = kSystem); // throws if it is not a release

// The part of the notes that is worth showing, ready to be drawn
struct NoteLine {
    enum Kind { Text, Heading, Bullet } kind = Text;
    int depth = 0; // of a bullet inside another one
    struct Piece { std::string text; bool strong = false; };
    std::vector<Piece> pieces;
    std::string text() const;
};
std::vector<NoteLine> readNotes(const std::string& markdown); // without everything from "Download" on

} // namespace wz::launcher
