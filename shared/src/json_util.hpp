#pragma once
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>

namespace wz {
using json = nlohmann::json;

inline std::string readTextFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + p.string());
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// JSON with // comments allowed.
inline json parseJson(const std::string& text, const std::string& what) {
    try {
        return json::parse(text, nullptr, true, true);
    } catch (const std::exception& e) {
        throw std::runtime_error(what + ": " + e.what());
    }
}

// For files that a player may edit: any number becomes the closest possible int. Throws if it is no number.
inline int wholeNumber(const json& j) {
    if (!j.is_number()) throw std::runtime_error("must be a number");
    return int(std::clamp(j.get<double>(), double(std::numeric_limits<int>::min()), double(std::numeric_limits<int>::max())));
}

inline const json& child(const json& j, const char* key) {
    if (!j.is_object() || !j.contains(key)) throw std::runtime_error(std::string("missing \"") + key + "\"");
    return j.at(key);
}

inline float num(const json& j, const char* key, float lo, float hi) {
    const json& v = child(j, key);
    if (!v.is_number()) throw std::runtime_error(std::string("\"") + key + "\" must be a number");
    float f = v.get<float>();
    if (!(f >= lo && f <= hi))
        throw std::runtime_error(std::string("\"") + key + "\" = " + std::to_string(f) + " is outside " + std::to_string(lo) + ".." + std::to_string(hi));
    return f;
}
} // namespace wz
