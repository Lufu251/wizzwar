// The installed game: unpacks a release, keeps what the player has added or changed, replaces the old version in one go and repairs it.
#pragma once
#include "archive.hpp"
#include "release.hpp"

namespace wz::launcher {

struct Installed {
    Version version;
    FileList files;    // as they came with the release
    std::string notes; // to be shown without internet
};

// root/game      what is played. game/installed.json describes it and is written last, so a folder with it is complete
// root/game.new  the next version while it is unpacked
// root/game.old  the last version while it is replaced
// root/my changes/VERSION   what the player had changed before a repair
class Game {
public:
    explicit Game(std::filesystem::path root) : m_root(std::move(root)) {}
    std::filesystem::path folder() const { return m_root / "game"; }
    std::filesystem::path program() const;

    void recover(); // finishes or undoes what was interrupted. Call it first
    std::optional<Installed> installed() const;

    struct Difference { std::string file; bool missing = false; };
    std::vector<Difference> check(const Progress& progress = {}) const; // against the files of the release. What the player has added is not listed

    struct Result {
        std::vector<std::string> kept;    // changed files that are still in use
        std::vector<std::string> setAside; // changed files that were moved to...
        std::filesystem::path aside;       // ...this folder
    };
    // repair: with the original of every file. Throws if it does not work out, and then the old version is still there
    Result install(const Release& release, std::string_view package, bool repair, const Progress& progress = {});

    std::function<void(const char* step)> before; // for the tests: stops at any step

private:
    std::filesystem::path m_root;
};

} // namespace wz::launcher
