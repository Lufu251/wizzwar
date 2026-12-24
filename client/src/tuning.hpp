// Numbers for effects, light, shake and sound, read from data/effects.
#pragma once
#include "json_util.hpp"
#include <glm/glm.hpp>
#include <unordered_map>

namespace wz {

class Tuning {
public:
    explicit Tuning(const std::filesystem::path& dir);
    // Value by path, e.g. tune("fire.light.power"). A key that is not in the file counts as 0 and is reported once.
    float operator()(std::string_view key) const;
    glm::vec3 vec(std::string_view key) const; // [x, y, z]
    const json& arena(const std::string& id) const; // null if this map has no mood of its own

    // Reads the files again if they changed. Keeps the old values if the new ones have a mistake.
    // Returns true if something new was loaded.
    bool reloadIfChanged();
    std::string error; // why the last reload was refused
    int generation = 0; // goes up with every load

private:
    void load();
    struct Hash {
        using is_transparent = void;
        size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
    };
    std::filesystem::path m_dir;
    std::filesystem::file_time_type m_stamp[2]{};
    std::unordered_map<std::string, float, Hash, std::equal_to<>> m_values;
    mutable std::unordered_map<std::string, bool, Hash, std::equal_to<>> m_reported;
    json m_arenas;
};

} // namespace wz
