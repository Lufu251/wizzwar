#include "tuning.hpp"
#include "log.hpp"

namespace wz {

static constexpr const char* kFiles[2] = {"effects.json", "arenas.json"};

Tuning::Tuning(const std::filesystem::path& dir) : m_dir(dir) {
    try {
        load();
    } catch (const std::exception& e) {
        error = e.what();
        logInfo("effects: {}", error);
    }
}

void Tuning::load() {
    std::error_code ec;
    for (int i = 0; i < 2; ++i) m_stamp[i] = std::filesystem::last_write_time(m_dir / kFiles[i], ec);
    json effects = parseJson(readTextFile(m_dir / kFiles[0]), kFiles[0]);
    json arenas = parseJson(readTextFile(m_dir / kFiles[1]), kFiles[1]);
    decltype(m_values) values;
    auto walk = [&](auto&& self, const json& j, const std::string& path) -> void {
        if (j.is_number()) values[path] = j.get<float>();
        else if (j.is_object())
            for (auto& [k, v] : j.items()) self(self, v, path.empty() ? k : path + "." + k);
        else if (j.is_array())
            for (size_t i = 0; i < j.size(); ++i) self(self, j[i], path + "." + std::to_string(i));
        else throw std::runtime_error(std::string(kFiles[0]) + ": \"" + path + "\" must be a number");
    };
    walk(walk, effects, "");
    m_values = std::move(values);
    m_arenas = std::move(arenas);
    m_reported.clear();
    error.clear();
    ++generation;
}

bool Tuning::reloadIfChanged() {
    std::error_code ec;
    bool changed = false;
    for (int i = 0; i < 2; ++i) {
        auto t = std::filesystem::last_write_time(m_dir / kFiles[i], ec);
        changed |= !ec && t != m_stamp[i];
    }
    if (!changed) return false;
    try {
        load();
        logInfo("effects reloaded");
        return true;
    } catch (const std::exception& e) { // e.g. saved halfway through an edit
        error = e.what();
        logInfo("effects not reloaded: {}", error);
        return false;
    }
}

float Tuning::operator()(std::string_view key) const {
    if (auto it = m_values.find(key); it != m_values.end()) return it->second;
    if (m_reported.try_emplace(std::string(key), true).second && error.empty()) logInfo("effects: \"{}\" is missing in {}", key, kFiles[0]);
    return 0;
}
glm::vec3 Tuning::vec(std::string_view key) const {
    std::string k(key);
    return {(*this)(k + ".0"), (*this)(k + ".1"), (*this)(k + ".2")};
}
const json& Tuning::arena(const std::string& id) const {
    static const json none;
    return m_arenas.is_object() && m_arenas.contains(id) ? m_arenas[id] : none;
}

} // namespace wz
