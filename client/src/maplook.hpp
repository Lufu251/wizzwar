// Everything that is prepared to draw one map: painted ground, plants, masonry and light.
// It is made in another thread, and the last few maps stay in memory.
#pragma once
#include "audio.hpp"
#include "dressing.hpp"
#include "ground.hpp"
#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <thread>

namespace wz {

using nlohmann::json;
struct MapOnCard; // see renderer.hpp
enum class Weather : u8 { None, Snow, Leaves, Ash, Embers, Fireflies, Pollen };

struct Mood { // from data/effects/arenas.json
    struct Fire { glm::vec3 pos, color; float power, radius, size; bool bowl = false; glm::vec3 lightPos{0}; };
    glm::vec3 moon{1}, moonDir{0, -1, 0}, ambient{0.3f}, skyTop{0}, skyBottom{0}, groundA{0.2f}, groundB{0.2f}, lift{0}, gain{1}, dustColor{1}, scenery{1};
    glm::vec4 fog{0}, fog2{1, 0.04f, 0.1f, 0.15f}, character{0.1f, 0.1f, 0.1f, 0.4f};
    float exposure = 0.75f, contrast = 0.1f, saturation = 1.2f, vignette = 0.35f, bloom = 0.2f, bloomThreshold = 1.3f, occlusion = 0.6f, dustRate = 0, mistRate = 0, mistAlpha = 0;
    std::vector<Fire> fires, crystals, runes, wisps, glows;
    glm::vec3 water{0.02f, 0.10f, 0.14f}, abyss{0.03f, 0.03f, 0.05f};
    Sound ambience = Sound::Ambience;
    Weather weather = Weather::None;
    float weatherRate = 0;
    glm::vec3 weatherColor{1};
};

// All of it can be used in another thread, so it works on its own copies.
struct MapLook {
    MapLook(const Arena& a, const json& entry, float plants) : arena(a), entry(entry), plants(plants) {}
    void make(const std::function<Bounds(const std::string&)>& bounds, const std::atomic<bool>& stop); // bounds: see dress(). Incomplete if it was stopped
    bool isFor(const Arena& a, const json& e, float p) const { return a.id == arena.id && a.checksum == arena.checksum && p == plants && e == entry; }

    const Arena arena;
    const json entry;   // of the map in data/effects/arenas.json
    const float plants; // amount, by preset
    Mood mood;
    Dressing dressing;
    std::unique_ptr<Ground> ground;
    GroundPicture picture; // this and the meshes are given away when they are sent to the graphics card
    MapMeshes meshes;
    int gapWalls = -1; // the inside of the holes: a part of the meshes, -1 = there are none
    std::vector<std::pair<GapFill, int>> surfaces; // what fills the holes, if that is not the same everywhere: parts of the meshes
    struct Plants { int mesh; vec2 mid; };
    std::vector<Plants> foliage;
    std::string report; // for the log, one line each
    float took = 0;     // milliseconds
    std::shared_ptr<const MapOnCard> card;

private:
    void grow(const std::atomic<bool>& stop);
    void readMood();
};

// The maps in memory, and the thread that makes the next one.
class MapLooks {
public:
    static constexpr size_t kKept = 3; // the last ones that were shown or prepared
    // Called in the thread that makes the map. What it returns is called by the main thread and gives the finished map
    using Upload = std::function<std::function<std::shared_ptr<const MapOnCard>()>(const GroundPicture&, const MapMeshes&)>;
    MapLooks(std::function<Bounds(const std::string&)> bounds, Upload upload) : m_bounds(std::move(bounds)), m_upload(std::move(upload)) {}
    ~MapLooks();
    MapLooks(const MapLooks&) = delete;

    // To show it now. Null while it is being made; ask again in the next frame.
    std::shared_ptr<const MapLook> get(const Arena& a, const json& entry, float plants, bool wait);
    // To show it later: made only while there is nothing to make for get().
    void prepare(const Arena& a, const json& entry, float plants);
    // Nothing is needed now: what get() began is as urgent as what prepare() asks for
    void nothingToShow() { if (m_job) m_job->later = true; }
    std::string always; // id of a map that stays in memory

private:
    struct Job {
        std::shared_ptr<MapLook> look;
        std::function<std::shared_ptr<const MapOnCard>()> send;
        bool later = false;
        std::atomic<bool> stop{false}, done{false};
        std::exception_ptr error;
        std::thread thread;
    };
    std::shared_ptr<const MapLook> find(const Arena& a, const json& entry, float plants);
    void start(const Arena& a, const json& entry, float plants, bool later);
    std::shared_ptr<const MapLook> finish();

    std::function<Bounds(const std::string&)> m_bounds;
    Upload m_upload;
    std::unique_ptr<Job> m_job;
    std::vector<std::unique_ptr<Job>> m_stopped; // not needed any more, but still running for a moment
    std::vector<std::shared_ptr<const MapLook>> m_ready; // the last used one at the end
};

} // namespace wz
