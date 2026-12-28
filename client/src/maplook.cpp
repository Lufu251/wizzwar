#include "maplook.hpp"
#include "log.hpp"
#include <chrono>
#include <glm/gtc/quaternion.hpp>

namespace wz {

static glm::vec3 at(vec2 p, float y) { return {p.x, y, p.y}; }
using Clock = std::chrono::steady_clock;

void MapLook::make(const std::function<Bounds(const std::string&)>& bounds, const std::atomic<bool>& stop) {
    auto start = Clock::now();
    const ArenaTheme& t = arena.theme;
    mood.moon = t.sunColor * 0.8f;
    mood.moonDir = t.sunDir;
    mood.ambient = t.ambient * 0.8f;
    mood.skyTop = t.skyTop;
    mood.skyBottom = t.skyBottom;
    mood.groundA = t.groundA;
    mood.groundB = t.groundB;
    try {
        ground = std::make_unique<Ground>(arena, entry);
        dressing = dress(arena, entry, bounds, *ground);
        grow(stop);
    } catch (const std::exception& e) {
        report = std::format("arenas.json, {}: {}\n", arena.id, e.what());
        static const json none;
        ground = std::make_unique<Ground>(arena, none);
        dressing = dress(arena, none, [](const std::string&) { return Bounds{}; }, *ground);
        grow(stop);
    }
    if (stop) return;
    readMood();
    took = std::chrono::duration<float, std::milli>(Clock::now() - start).count();
}

// Paints the ground and grows the plants
void MapLook::grow(const std::atomic<bool>& stop) {
    meshes = {};
    foliage.clear();
    gapWalls = -1;
    surfaces.clear();
    auto add = [&](const std::vector<Vertex>& v, const std::vector<uint32_t>& idx) {
        meshes.parts.push_back({uint32_t(meshes.indices.size()), uint32_t(idx.size()), int32_t(meshes.vertices.size())});
        meshes.vertices.insert(meshes.vertices.end(), v.begin(), v.end());
        meshes.indices.insert(meshes.indices.end(), idx.begin(), idx.end());
        return int(meshes.parts.size() - 1);
    };
    picture = ground->paint(22, &stop);
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    ground->walls(v, idx);
    if (!v.empty()) gapWalls = add(v, idx);
    if (ground->mixed())
        for (GapFill f : {GapFill::Void, GapFill::Water, GapFill::Lava}) {
            v.clear(), idx.clear();
            ground->surface(f, v, idx);
            if (!v.empty()) surfaces.push_back({f, add(v, idx)});
        }
    for (const Patch& p : ground->foliage(plants, &stop)) foliage.push_back({add(p.v, p.idx), p.mid});
}

void MapLook::readMood() {
    const json& j = entry;
    Mood& m = mood;
    if (j.is_null()) return; // an arena without a mood of its own keeps the plain daylight of the map file
    try {
        auto vec = [](const json& v) { return glm::vec3(v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>()); };
        m.moon = vec(j.at("moon").at("color"));
        m.moonDir = vec(j.at("moon").at("dir"));
        m.ambient = vec(j.at("ambient"));
        m.skyTop = vec(j.at("sky").at("top"));
        m.skyBottom = vec(j.at("sky").at("bottom"));
        m.groundA = vec(j.at("ground").at("a"));
        m.groundB = vec(j.at("ground").at("b"));
        const json &mist = j.at("mist"), &g = j.at("grade"), &w = j.at("wizard"), &dust = j.at("dust");
        m.fog = glm::vec4(vec(mist.at("color")), mist.at("density").get<float>());
        m.mistRate = mist.value("wisps", 0.f);
        m.mistAlpha = mist.value("wispAlpha", 0.f);
        m.fog2 = {mist.at("falloff").get<float>(), mist.at("spellGlow").get<float>(), mist.at("drift").get<float>(), mist.at("scale").get<float>()};
        m.exposure = g.at("exposure");
        m.contrast = g.at("contrast");
        m.saturation = g.at("saturation");
        m.lift = vec(g.at("lift"));
        m.gain = vec(g.at("gain"));
        m.vignette = g.at("vignette");
        m.bloom = j.at("bloom").at("strength");
        m.bloomThreshold = j.at("bloom").at("threshold");
        m.occlusion = j.at("occlusion");
        if (j.contains("scenery")) m.scenery = vec(j.at("scenery"));
        m.character = glm::vec4(vec(w.at("fill")), w.at("rim").get<float>());
        m.dustRate = dust.at("rate");
        m.dustColor = vec(dust.at("color"));
        auto fire = [&](const json& d, glm::vec3 pos) { return Mood::Fire{pos, vec(d.at("color")), d.at("power").get<float>(), d.at("radius").get<float>(), d.value("size", 0.45f), false, pos + glm::vec3(0, 0.35f, 0)}; };
        for (const json& torch : j.at("torches"))
            for (const Prop& p : arena.props)
                if (p.model == torch.at("model").get<std::string>()) {
                    auto place = [&](const char* key) { return at(p.pos, p.y) + glm::angleAxis(p.rotation, glm::vec3(0, 1, 0)) * vec(torch.at(key)) * p.scale; };
                    m.fires.push_back(fire(torch, place("offset")));
                    if (torch.contains("light")) m.fires.back().lightPos = place("light");
                }
        if (j.contains("water")) m.water = vec(j["water"]);
        if (j.contains("abyss")) m.abyss = vec(j["abyss"]);
        if (j.contains("weather")) {
            static const std::map<std::string, Weather> kinds = {{"snow", Weather::Snow}, {"leaves", Weather::Leaves}, {"ash", Weather::Ash}, {"embers", Weather::Embers}, {"fireflies", Weather::Fireflies}, {"pollen", Weather::Pollen}};
            m.weather = kinds.at(j["weather"].at("kind").get<std::string>());
            m.weatherRate = j["weather"].at("rate");
            m.weatherColor = vec(j["weather"].at("color"));
        }
        for (const Gap& g : arena.gaps) { // lava lights its banks
            if (g.fill != GapFill::Lava) continue;
            vec2 h = g.zone.isCircle ? vec2(0) : g.zone.box.half;
            int nx = int(h.x / 3.5f), nz = int(h.y / 3.5f);
            for (int z = -nz; z <= nz; ++z)
                for (int x = -nx; x <= nx; ++x) {
                    vec2 p = g.zone.box.pos + dirToWorld(g.zone.box, vec2(nx ? h.x * 0.85f * float(x) / float(nx) : 0, nz ? h.y * 0.85f * float(z) / float(nz) : 0));
                    if (std::none_of(m.glows.begin(), m.glows.end(), [&](const Mood::Fire& o) { return glm::length(vec2(o.pos.x, o.pos.z) - p) < 4.2f; })) m.glows.push_back({at(p, 0.5f), {1.0f, 0.30f, 0.06f}, 7, 9, 0});
                }
        }
        if (j.contains("ambience")) {
            static const std::map<std::string, Sound> sounds = {{"wind", Sound::Ambience}, {"water", Sound::AmbienceWater}, {"garden", Sound::AmbienceGarden}, {"cave", Sound::AmbienceCave}, {"heights", Sound::AmbienceHeights}, {"lava", Sound::AmbienceLava}, {"snow", Sound::AmbienceSnow}, {"field", Sound::AmbienceField}};
            m.ambience = sounds.at(j["ambience"].get<std::string>());
        }
        for (const GlowSpot& g : dressing.lights) m.glows.push_back({g.pos, g.color, g.power, g.radius, 0});
        for (const json& d : j.at("decor")) {
            std::string kind = d.at("kind");
            vec2 at0(d.at("pos").at(0).get<float>(), d.at("pos").at(1).get<float>());
            int copies = j.value("mirror", false) && glm::length(at0) > 0.01f ? arena.symmetry : 1;
            for (int i = 0; i < copies; ++i) {
                float turn = 2 * kPi * float(i) / float(arena.symmetry), c = std::cos(turn), sn = std::sin(turn);
                glm::vec3 pos(at0.x * c - at0.y * sn, d.value("y", 0.f), at0.x * sn + at0.y * c);
                if (kind == "brazier") {
                    m.fires.push_back(fire(d, pos + glm::vec3(0, 0.25f, 0)));
                    m.fires.back().bowl = d.value("bowl", true);
                } else if (kind == "crystal") m.crystals.push_back({pos, vec(d.at("color")), d.at("power").get<float>(), d.at("radius").get<float>(), d.at("size").get<float>()});
                else if (kind == "rune") m.runes.push_back({pos, vec(d.at("color")), 0, 0, d.at("size").get<float>()});
                else if (kind == "glow") m.glows.push_back({pos, vec(d.at("color")), d.at("power").get<float>(), d.at("radius").get<float>(), 0});
                else if (kind == "wisp") m.wisps.push_back({pos, vec(d.at("color")), d.at("power").get<float>(), d.at("radius").get<float>(), d.at("size").get<float>()});
                else throw std::runtime_error("unknown decor \"" + kind + "\"");
            }
        }
    } catch (const std::exception& e) {
        report += std::format("arenas.json, {}: {}\n", arena.id, e.what());
    }
}

// ---------------------------------------------------------------- the maps in memory

MapLooks::~MapLooks() {
    if (m_job) m_stopped.push_back(std::move(m_job));
    for (auto& j : m_stopped) j->stop = true;
    for (auto& j : m_stopped) j->thread.join();
}

std::shared_ptr<const MapLook> MapLooks::find(const Arena& a, const json& entry, float plants) {
    auto it = std::find_if(m_ready.begin(), m_ready.end(), [&](const auto& l) { return l->isFor(a, entry, plants); });
    if (it == m_ready.end()) return nullptr;
    std::rotate(it, it + 1, m_ready.end());
    return m_ready.back();
}

void MapLooks::start(const Arena& a, const json& entry, float plants, bool later) {
    if (m_job) {
        m_job->stop = true;
        m_stopped.push_back(std::move(m_job));
    }
    std::erase_if(m_stopped, [](auto& j) {
        if (!j->done) return false;
        j->thread.join();
        return true;
    });
    m_job = std::make_unique<Job>();
    m_job->look = std::make_shared<MapLook>(a, entry, plants);
    m_job->later = later;
    m_job->thread = std::thread([this, &job = *m_job] {
        try {
            job.look->make(m_bounds, job.stop);
            if (!job.stop) job.send = m_upload(job.look->picture, job.look->meshes);
        } catch (...) {
            job.error = std::current_exception();
        }
        job.done = true;
    });
}

// The job is done: its result goes to the graphics card and into memory
std::shared_ptr<const MapLook> MapLooks::finish() {
    std::unique_ptr<Job> job = std::move(m_job);
    job->thread.join();
    if (job->error) std::rethrow_exception(job->error);
    auto start = Clock::now();
    MapLook& l = *job->look;
    if (job->send) l.card = job->send();
    std::string plural;
    while (!l.report.empty()) { // line by line
        size_t end = l.report.find('\n');
        logInfo("{}", l.report.substr(0, end));
        l.report.erase(0, end + 1);
    }
    logInfo("map {}: ground {} x {}, {} patches of plants, {} vertices, made in {:.0f} ms, sent in {:.0f} ms", l.arena.id, l.picture.w, l.picture.h, l.foliage.size(), l.meshes.vertices.size(), l.took,
            std::chrono::duration<float, std::milli>(Clock::now() - start).count());
    std::shared_ptr<const MapLook> made = job->look;
    // Giving back this much memory takes longer than sending the map, so the next thread does it
    job->done = false;
    job->thread = std::thread([&job = *job, picture = std::move(l.picture), meshes = std::move(l.meshes)]() mutable {
        job.send = {};
        picture = {};
        meshes = {};
        job.done = true;
    });
    m_stopped.push_back(std::move(job));
    // An older version of the same map is of no use any more. Whoever still shows one keeps it for as long as needed
    std::erase_if(m_ready, [&](const auto& o) { return o->arena.id == l.arena.id; });
    m_ready.push_back(made);
    size_t others = size_t(std::count_if(m_ready.begin(), m_ready.end(), [&](const auto& o) { return o->arena.id != always; }));
    for (auto it = m_ready.begin(); others > kKept;) {
        if ((*it)->arena.id == always) ++it;
        else it = m_ready.erase(it), --others;
    }
    return m_ready.back();
}

std::shared_ptr<const MapLook> MapLooks::get(const Arena& a, const json& entry, float plants, bool wait) {
    if (auto l = find(a, entry, plants)) return l;
    if (!m_job || !m_job->look->isFor(a, entry, plants)) start(a, entry, plants, false);
    m_job->later = false;
    return wait || m_job->done ? finish() : nullptr;
}

void MapLooks::prepare(const Arena& a, const json& entry, float plants) {
    if (m_job && !m_job->later) return;
    if (find(a, entry, plants)) return;
    if (!m_job || !m_job->look->isFor(a, entry, plants)) start(a, entry, plants, true);
    else if (m_job->done) finish();
}

} // namespace wz
