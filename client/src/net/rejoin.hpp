// Remembers the place in a match in a small file, so that a player can come back even after the game has crashed.
#pragma once
#include "session.hpp"
#include <filesystem>

namespace wz {

class RejoinFile {
public:
    explicit RejoinFile(std::filesystem::path file) : m_file(std::move(file)) {} // empty: remembers nothing

    void update(const Session& s, double now); // every frame: writes the file during a match and removes it after a goodbye
    struct Found { Place place; double secondsLeft; };
    std::optional<Found> find(); // a match that ended without a goodbye and still has time left
    void remove();

private:
    void write(const Place& p);
    std::filesystem::path m_file;
    Token m_written;
    bool m_mine = false; // the file belongs to the match of this program
    double m_touched = 0;
};

} // namespace wz
