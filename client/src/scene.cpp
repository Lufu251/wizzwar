#include "scene.hpp"
#include "log.hpp"
#include <chrono>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace wz {

glm::vec3 playerColor(u8 slot, u8 team, Mode mode) {
    // Linear colours. Teams stay clearly blue or red with small differences between members.
    static constexpr glm::vec3 ffa[kMaxPlayers] = {{0.10f, 0.30f, 1.0f}, {1.0f, 0.10f, 0.08f}, {0.12f, 0.75f, 0.15f}, {1.0f, 0.62f, 0.04f},
                                                   {0.60f, 0.12f, 0.95f}, {0.05f, 0.75f, 0.80f}, {1.0f, 0.25f, 0.55f}, {0.80f, 0.80f, 0.75f}};
    if (!isTeamMode(mode)) return ffa[slot % kMaxPlayers];
    float k = float(hatOf(slot % kLooks)) / 3; // differs within a team however the slots are spread
    return team == 0 ? glm::mix(glm::vec3(0.04f, 0.16f, 1.0f), glm::vec3(0.06f, 0.48f, 1.0f), k) : glm::mix(glm::vec3(1.0f, 0.04f, 0.05f), glm::vec3(1.0f, 0.15f, 0.02f), k);
}

// ---------------------------------------------------------------- loading

// A subdivided octahedron with displaced corners.
static void makeRock(std::vector<Vertex>& v, std::vector<uint32_t>& idx) {
    std::vector<glm::vec3> tri;
    glm::vec3 p[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    int f[8][3] = {{0, 2, 4}, {4, 2, 1}, {1, 2, 5}, {5, 2, 0}, {4, 3, 0}, {1, 3, 4}, {5, 3, 1}, {0, 3, 5}};
    for (auto& t : f) {
        glm::vec3 a = p[t[0]], b = p[t[1]], c = p[t[2]];
        glm::vec3 ab = glm::normalize(a + b), bc = glm::normalize(b + c), ca = glm::normalize(c + a);
        for (glm::vec3 q : {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca}) tri.push_back(q);
    }
    for (glm::vec3 q : tri) {
        float h = std::sin(q.x * 12.9f + q.y * 78.2f + q.z * 37.7f) * 43758.5f;
        q *= 0.82f + 0.3f * (h - std::floor(h));
        idx.push_back(uint32_t(v.size()));
        v.push_back({q, glm::normalize(q), {0, 0}});
    }
}
static void makeCrystal(std::vector<Vertex>& v, std::vector<uint32_t>& idx) { // six-sided, points along +y, height 1
    for (int i = 0; i < 6; ++i) {
        float a = float(i) * kPi / 3, b = float(i + 1) * kPi / 3;
        glm::vec3 p{std::cos(a) * 0.22f, 0.45f, std::sin(a) * 0.22f}, q{std::cos(b) * 0.22f, 0.45f, std::sin(b) * 0.22f};
        for (glm::vec3 x : {p, q, glm::vec3(0, 1, 0), q, p, glm::vec3(0, 0, 0)}) {
            idx.push_back(uint32_t(v.size()));
            v.push_back({x, glm::vec3(0, 1, 0), {0, 0}});
        }
    }
}
static void makeBlob(std::vector<Vertex>& v, std::vector<uint32_t>& idx) { // twenty-sided, for flames
    const float g = 0.85065f, h = 0.52573f;
    const glm::vec3 p[12] = {{-h, g, 0}, {h, g, 0}, {-h, -g, 0}, {h, -g, 0}, {0, -h, g}, {0, h, g}, {0, -h, -g}, {0, h, -g}, {g, 0, -h}, {g, 0, h}, {-g, 0, -h}, {-g, 0, h}};
    const int f[60] = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8, 3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
    for (int k : f) {
        idx.push_back(uint32_t(v.size()));
        v.push_back({p[k], p[k], {0, 0}});
    }
}
static void makeGroundMesh(std::vector<Vertex>& v, std::vector<uint32_t>& idx, float flat) { // flat: radius without hills
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> u(0, 1);
    constexpr int n = 60;
    const float cell = 3.2f * flat / 36;
    std::vector<glm::vec3> g(size_t(n + 1) * (n + 1));
    for (int z = 0; z <= n; ++z)
        for (int x = 0; x <= n; ++x) {
            glm::vec3 p{(float(x) - n / 2.f + (u(rng) - 0.5f) * 0.6f) * cell, 0, (float(z) - n / 2.f + (u(rng) - 0.5f) * 0.6f) * cell};
            float d = glm::length(glm::vec2(p.x, p.z));
            p.y = -0.02f + (d > flat ? u(rng) * std::min(2.f, (d - flat) * 0.12f) : 0.f); // gentle hills outside the map
            g[size_t(z) * (n + 1) + size_t(x)] = p;
        }
    for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x) {
            size_t a = size_t(z) * (n + 1) + size_t(x), b = a + 1, c = a + n + 1, d = c + 1;
            for (auto t : {std::array{a, c, b}, std::array{b, c, d}}) {
                float shade = u(rng);
                for (size_t k : t) {
                    idx.push_back(uint32_t(v.size()));
                    v.push_back({g[k], {0, 1, 0}, {shade, 0}});
                }
            }
        }
}

// Shown when a model file is missing, so the game stays playable.
ModelData placeholderModel(glm::vec3 lo, glm::vec3 hi, glm::vec3 color) {
    ModelData m;
    m.nodes.push_back({"placeholder", -1, {}});
    m.boundsMin = lo;
    m.boundsMax = hi;
    ModelPrimitive p;
    p.baseColor = glm::vec4(color, 1);
    int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (auto& f : faces) {
        auto base = uint32_t(p.vertices.size());
        for (int c : f) p.vertices.push_back({{c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z}, {0, 1, 0}, {0, 0}});
        for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) p.indices.push_back(base + k);
    }
    m.primitives.push_back(p);
    return m;
}

// The carved face is the only part of the pumpkin that uses the left half of the texture. It becomes a part of its own that glows.
static void lightFace(ModelData& d) {
    ModelPrimitive& body = d.primitives.at(0);
    ModelPrimitive face = body;
    std::vector<uint32_t> rest;
    face.indices.clear();
    for (size_t i = 0; i + 2 < body.indices.size(); i += 3) {
        const Vertex& v = body.vertices[body.indices[i]];
        auto& to = v.uv.x < 0.5f && v.pos.z > 0 ? face.indices : rest;
        to.insert(to.end(), {body.indices[i], body.indices[i + 1], body.indices[i + 2]});
    }
    if (face.indices.empty()) return;
    body.indices = rest;
    face.image = -1;
    face.baseColor = {0.1f, 0.05f, 0.02f, 1};
    face.emissive = {3.4f, 1.5f, 0.22f};
    d.primitives.push_back(std::move(face));
}

Scene::Scene(Renderer& r, Audio& audio, const Tuning& tune, const std::filesystem::path& assetDir) : fx(audio, gd, tune), m_renderer(r), m_audio(audio), m_tune(tune), m_assets(assetDir) {
    m_wizard = loadCharacter(assetDir / "models/wizard.glb", true);
    m_dummy = loadCharacter(assetDir / "models/dummy.glb", false);
    std::vector<Vertex> v;
    std::vector<uint32_t> i;
    makeRock(v, i);
    m_rock = r.addMesh(v, i, {1, 1, 1});
    v.clear(), i.clear();
    makeCrystal(v, i);
    m_crystal = r.addMesh(v, i, {1, 1, 1});
    v.clear(), i.clear();
    makeBlob(v, i);
    fx.prims = {m_rock, m_crystal, r.addMesh(v, i, {1, 1, 1})};
    v.clear(), i.clear();
    makeGroundMesh(v, i, 36);
    m_ground = r.addMesh(v, i, {1, 1, 1});
    v.clear(), i.clear();
    makeGroundMesh(v, i, 60);
    m_farGround = r.addMesh(v, i, {1, 1, 1});
    v.clear(), i.clear();
    for (size_t k = 0; k < m_shapes.size(); ++k) {
        if (Shape(k) == Shape::Rock) m_shapes[k] = m_rock;
        else if (Shape(k) == Shape::Blob) m_shapes[k] = fx.prims.blob;
        else {
            v.clear(), i.clear();
            makeShape(Shape(k), v, i);
            m_shapes[k] = r.addMesh(v, i, {1, 1, 1});
        }
    }
    // Load every prop now so that joining a match does not stutter
    std::error_code ec;
    for (const auto& f : std::filesystem::directory_iterator(assetDir / "models", ec)) {
        auto ext = f.path().extension();
        std::string name = f.path().stem().string();
        if ((ext == ".glb" || ext == ".gltf") && name != "wizard" && name != "dummy") {
            try {
                ModelData d = loadGltf(f.path());
                if (name.find("jackolantern") != std::string::npos) lightFace(d);
                m_props[name] = r.addModel(std::move(d));
            } catch (const std::exception& e) {
                logInfo("{}", e.what());
            }
        }
    }
    m_props["__missing"] = r.addModel(placeholderModel({-0.5f, 0, -0.5f}, {0.5f, 1.5f, 0.5f}, {1, 0.1f, 0.8f}));
    for (const auto& [name, m] : m_props) {
        Pose rest;
        restPose(m.data, rest);
        globalTransforms(m.data, rest, m_restPoses[name]);
    }
    v = {{{-1, 0, -1}, {0, 1, 0}, {0, 0}}, {{1, 0, -1}, {0, 1, 0}, {0, 0}}, {{1, 0, 1}, {0, 1, 0}, {0, 0}}, {{-1, 0, 1}, {0, 1, 0}, {0, 0}}};
    m_abyss = r.addMesh(v, {0, 1, 2, 0, 2, 3}, {1, 1, 1});
    r.keepMeshes();
    r.uploadMeshes();
}

const GpuModel& Scene::prop(const std::string& name) {
    auto it = m_props.find(name);
    return it != m_props.end() ? it->second : m_props.at("__missing");
}

void Scene::setArena(const Arena* a) {
    m_arena = a;
    m_looks.clear();
    m_known.clear();
    fx.clear();
    fx.arena = a;
    fx.ground = nullptr; // until its ground is made
    fx.walls.clear();
    m_moodGeneration = -1;
    if (!a) return;
    for (const Prop& p : a->props)
        if (!m_props.contains(p.model)) {
            std::string f = (m_assets / "models" / (p.model + ".glb")).string();
            if (std::find(missing.begin(), missing.end(), f) == missing.end()) {
                logInfo("missing model {}", f);
                missing.push_back(f);
            }
        }
}

// ---------------------------------------------------------------- drawing

void Scene::mesh(uint32_t prim, const glm::mat4& m, glm::vec3 tint, float strength, glm::vec3 glow, uint32_t flags, bool shadow) {
    MeshInstance i;
    i.prim = prim;
    i.model = m;
    i.tint = glm::vec4(tint, strength);
    i.glow = glow;
    i.flags = flags;
    i.shadow = shadow;
    frame.meshes.push_back(i);
}

// Paints the ground and grows the plants of the current map
void Scene::makeGround() {
    auto start = std::chrono::steady_clock::now();
    GroundPicture g = m_paint->paint(22);
    m_renderer.setGround(g.rgba.data(), uint32_t(g.w), uint32_t(g.h), g.half);
    m_renderer.dropMeshes();
    m_foliage.clear();
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    m_paint->walls(v, idx);
    m_gapWalls = v.empty() ? 0 : m_renderer.addMesh(v, idx, {1, 1, 1});
    for (const Patch& p : m_paint->foliage(glm::clamp(m_renderer.options().particles, 0.3f, 1.f))) m_foliage.push_back({m_renderer.addMesh(p.v, p.idx, {1, 1, 1}), p.mid});
    m_renderer.uploadMeshes();
    logInfo("ground of {}: {} x {}, {} patches of plants, {} ms", m_arena->id, g.w, g.h, m_foliage.size(), std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

void Scene::readMood() {
    m_moodGeneration = m_tune.generation;
    m_mood = {};
    const ArenaTheme& t = m_arena->theme;
    Mood& m = m_mood;
    m.moon = t.sunColor * 0.8f;
    m.moonDir = t.sunDir;
    m.ambient = t.ambient * 0.8f;
    m.skyTop = t.skyTop;
    m.skyBottom = t.skyBottom;
    m.groundA = t.groundA;
    m.groundB = t.groundB;
    const json& j = m_tune.arena(m_arena->id);
    try {
        m_paint = std::make_unique<Ground>(*m_arena, j);
        m_dressing = dress(*m_arena, j, [&](const std::string& name) { if (!m_props.contains(name)) return Bounds{};
            const ModelData& d = m_props.at(name).data;
            return Bounds{d.boundsMin, d.boundsMax};
        }, *m_paint);
        makeGround();
    } catch (const std::exception& e) {
        logInfo("arenas.json, {}: {}", m_arena->id, e.what());
        static const json none;
        m_paint = std::make_unique<Ground>(*m_arena, none);
        m_dressing = dress(*m_arena, none, [](const std::string&) { return Bounds{}; }, *m_paint);
        makeGround();
    }
    fx.ground = m_paint.get();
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
            for (const Prop& p : m_arena->props)
                if (p.model == torch.at("model").get<std::string>()) {
                    auto place = [&](const char* key) { return at(p.pos, p.y) + glm::angleAxis(p.rotation, glm::vec3(0, 1, 0)) * vec(torch.at(key)) * p.scale; };
                    m.fires.push_back(fire(torch, place("offset")));
                    if (torch.contains("light")) m.fires.back().lightPos = place("light");
                }
        if (j.contains("water")) m.water = vec(j["water"]);
        if (j.contains("abyss")) m.abyss = vec(j["abyss"]);
        if (j.contains("weather")) {
            static const std::map<std::string, Fx::Weather> kinds = {{"snow", Fx::Weather::Snow}, {"leaves", Fx::Weather::Leaves}, {"ash", Fx::Weather::Ash}, {"embers", Fx::Weather::Embers}, {"fireflies", Fx::Weather::Fireflies}, {"pollen", Fx::Weather::Pollen}};
            m.weather = kinds.at(j["weather"].at("kind").get<std::string>());
            m.weatherRate = j["weather"].at("rate");
            m.weatherColor = vec(j["weather"].at("color"));
        }
        for (const Gap& g : m_arena->gaps) { // lava lights its banks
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
        for (const GlowSpot& g : m_dressing.lights) m.glows.push_back({g.pos, g.color, g.power, g.radius, 0});
        for (const json& d : j.at("decor")) {
            std::string kind = d.at("kind");
            vec2 at0(d.at("pos").at(0).get<float>(), d.at("pos").at(1).get<float>());
            int copies = j.value("mirror", false) && glm::length(at0) > 0.01f ? m_arena->symmetry : 1;
            for (int i = 0; i < copies; ++i) {
                float turn = 2 * kPi * float(i) / float(m_arena->symmetry), c = std::cos(turn), sn = std::sin(turn);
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
        logInfo("arenas.json, {}: {}", m_arena->id, e.what());
    }
}

void Scene::theme() {
    if (m_moodGeneration != m_tune.generation) readMood();
    const Mood& m = m_mood;
    frame.skyTop = m.skyTop;
    frame.skyBottom = m.skyBottom;
    frame.sunColor = m.moon;
    frame.ambient = m.ambient;
    frame.sunDir = m.moonDir;
    frame.fog = m.fog;
    if (mapPicture) frame.fog.a *= 0.3f;
    frame.shadowRange = mapPicture ? 62.f : 34.f; // camera() widens it when more is on the screen
    frame.fog2 = m.fog2;
    frame.character = m.character;
    frame.exposure = m.exposure * (mapPicture ? 1.2f : 1.f);
    frame.contrast = m.contrast;
    frame.vignette = mapPicture ? 0.f : m.vignette;
    frame.fadeFrom = mapPicture ? 130.f : 45.f;
    frame.bloom = m.bloom;
    frame.bloomThreshold = m.bloomThreshold;
    frame.aoStrength = m.occlusion;
    frame.lift = m.lift;
    frame.gain = m.gain;
}

// Torches, crystals, runes and drifting dust. None of it can be touched.
void Scene::drawAmbience(float dt) {
    const Mood& m = m_mood;
    int n = 0;
    for (const Mood::Fire& x : m.fires) {
        ++n;
        if (x.bowl) mesh(m_rock, glm::scale(glm::translate(glm::mat4(1), x.pos - glm::vec3(0, 0.22f, 0)), glm::vec3(0.5f, 0.22f, 0.5f) * x.size), {0.09f, 0.085f, 0.10f}, 1);
        if (!m_sides.sees(x.lightPos, std::max(x.radius, 4.f))) continue; // early enough that the flame already burns when it comes into view
        float seed = float(n) * 1.7f, flick = 0.86f + 0.09f * std::sin(m_time * 9.3f + seed) + 0.05f * std::sin(m_time * 23.7f + seed * 3);
        fx.flame(frame, x.pos, x.size * 0.55f, dt);
        fx.light(frame, x.lightPos, x.color, x.power * flick, x.radius, 0.45f, false); // shadows are kept for spells
    }
    for (const Mood::Fire& x : m.crystals) {
        ++n;
        float pulse = 0.8f + 0.2f * std::sin(m_time * 1.1f + float(n) * 2);
        for (int k = 0; k < 5; ++k) {
            float a = float(k) * 1.4f + float(n);
            glm::mat4 g = glm::rotate(glm::translate(glm::mat4(1), x.pos), k ? 0.55f : 0.08f, glm::vec3(std::cos(a), 0, std::sin(a)));
            mesh(m_crystal, glm::scale(g, glm::vec3(0.9f, k ? 0.75f + 0.12f * float(k % 3) : 1.35f, 0.9f) * x.size), x.color * 0.5f, 1, x.color * pulse * 0.75f);
        }
        if (m_sides.sees(x.pos, x.radius + 1)) fx.light(frame, x.pos + glm::vec3(0, 0.9f, 0), x.color, x.power * pulse, x.radius, 0.35f, false);
    }
    for (const Mood::Fire& x : m.wisps) { // small lights that wander about
        float t = m_time * 0.35f + float(++n) * 2.1f, pulse = 0.75f + 0.25f * std::sin(m_time * 1.7f + float(n));
        glm::vec3 p = x.pos + glm::vec3(std::sin(t), 0.35f * std::sin(t * 2.3f), std::cos(t * 0.8f)) * 1.1f;
        if (!m_sides.sees(p, x.radius + x.size * 2)) continue;
        frame.particles.push_back({p, x.size * 0.35f, glm::vec4(x.color * 2.5f, 0.9f)});
        frame.particles.push_back({p, x.size * 1.6f, glm::vec4(x.color * pulse, 0.35f)});
        fx.light(frame, p, x.color, x.power * pulse, x.radius, 0.35f, false);
    }
    for (const Mood::Fire& x : m.glows) {
        ++n;
        if (m_sides.sees(x.pos, x.radius)) fx.light(frame, x.pos, x.color, x.power * (0.9f + 0.1f * std::sin(m_time * 0.9f + float(n))), x.radius, 0.35f, false);
    }
    for (const Mood::Fire& x : m.runes) fxDecal(frame, {x.pos.x, x.pos.z}, x.size, m_time * 0.05f, 10, glm::vec4(x.color, 0.75f), 0.06f);
    fx.motes(m_focus, m.dustRate, m.dustColor, dt);
    fx.mist(m_focus, m.mistRate, m.mistAlpha, dt);
    fx.weather(m.weather, m_focus, m.weatherRate, m.weatherColor, dt);
}

void Scene::drawArena(float safeRadius, int round) {
    frame.safeRadius = safeRadius;
    frame.safeCenter = m_arena->safeCenter(safeRadius, round);
    for (const Zone& z : m_arena->water) {
        glm::mat4 m = glm::rotate(glm::translate(glm::mat4(1), at(z.box.pos, 0)), -z.box.angle, {0, 1, 0});
        mesh(m_shapes[size_t(z.isCircle ? Shape::Disc : Shape::Cube)], glm::scale(m, {z.box.half.x, 0.056f, z.box.half.y}), m_mood.water, 1, {0, 0, 0}, MeshWater, false);
    }
    if (!m_arena->gaps.empty()) { // one large surface far below, seen through the holes in the ground
        GapFill fill = m_arena->gaps[0].fill;
        float deep = m_paint->depth();
        frame.lava = fill == GapFill::Lava;
        if (m_gapWalls) mesh(m_gapWalls, glm::mat4(1), {1, 1, 1}, 1, {0, 0, 0}, MeshPainted, false);
        glm::mat4 m = glm::scale(glm::translate(glm::mat4(1), {0, -deep + (deep > 2 ? 0.3f : 0.f), 0}), {m_arena->half.x + 40, 1, m_arena->half.y + 40});
        if (fill == GapFill::Water) mesh(m_abyss, m, m_mood.water * 0.32f, 1, {0, 0, 0}, MeshWater, false);
        else mesh(m_abyss, m, m_mood.abyss, 1, {0, 0, 0}, MeshAbyss, false), frame.meshes.back().param = fill == GapFill::Lava;
    }
    for (const GroundPatch& p : m_foliage)
        if (m_sides.sees(at(p.mid, 0), 7)) mesh(p.prim, glm::mat4(1), {1, 1, 1}, 1, {0, 0, 0}, MeshPainted | MeshFoliage, false);
    const ArenaTheme& t = m_arena->theme;
    MeshInstance g;
    g.prim = glm::length(m_arena->half) > 33 ? m_farGround : m_ground;
    g.tint = glm::vec4(m_mood.groundA, 0);
    g.glow = m_mood.groundB;
    g.flags = MeshGround;
    g.shadow = false;
    frame.meshes.push_back(g);
    auto place = [&](const std::string& name, const glm::mat4& base, bool shadow, glm::vec3 tint = glm::vec3(1), bool solid = true) {
        const GpuModel& m = prop(name);
        const std::vector<glm::mat4>& rest = m_restPoses.at(m_props.contains(name) ? name : "__missing");
        for (size_t i = 0; i < m.prims.size(); ++i) mesh(m.prims[i], base * rest[size_t(m.data.primitives[i].node)], m_mood.scenery * tint, 1, {0, 0, 0}, solid ? uint32_t(MeshProp) : 0u, shadow);
    };
    if (!t.floorModel.empty()) {
        int nx = std::min(60, int(std::ceil(m_arena->half.x / t.floorTile))), nz = std::min(60, int(std::ceil(m_arena->half.y / t.floorTile)));
        for (int z = -nz; z < nz; ++z)
            for (int x = -nx; x < nx; ++x) {
                vec2 c{(float(x) + 0.5f) * t.floorTile, (float(z) + 0.5f) * t.floorTile};
                float turn = float((x * 7 + z * 13) & 3) * kPi / 2; // vary the pattern
                place(t.floorModel, glm::rotate(glm::translate(glm::mat4(1), at(c, 0)), turn, {0, 1, 0}), false, {1, 1, 1}, false);
            }
    }
    glm::vec3 fall = frame.sunDir / std::max(0.2f, std::abs(frame.sunDir.y)); // the way of a shadow, for each unit of height
    float stretch = glm::length(fall), bottom = m_arena->gaps.empty() ? 0.f : m_paint->depth();
    for (const Piece& p : m_dressing.pieces) {
        glm::vec3 from(p.m[3]);
        // The shadow can be on the screen when the piece that casts it is not
        if (p.shadow ? !m_sides.sees(from, from + fall * std::max(0.f, from.y + bottom), p.reach * stretch + 2) : !m_sides.sees(from, p.reach + 1)) continue;
        if (p.model.empty()) mesh(m_shapes[size_t(p.shape)], p.m, p.color, 1, p.glow, p.prop ? uint32_t(MeshProp) : 0u, p.shadow);
        else place(p.model, p.m, p.shadow, p.color, p.prop);
    }
    for (const Prop& p : m_arena->props) {
        glm::mat4 m = glm::translate(glm::mat4(1), at(p.pos, p.y));
        m = glm::rotate(m, p.rotation, {0, 1, 0});
        place(p.model, glm::scale(m, glm::vec3(p.scale)), true);
    }
}

// The places to hold in Capture: a ring that fills up in the colour of the team that is taking it.
void Scene::drawPoints(const WorldView& v) {
    for (size_t i = 0; i < std::min(v.points.size(), m_arena->points.size()); ++i) {
        const PointState& p = v.points[i];
        vec2 at = m_arena->points[i];
        float r = gd->capture.radius, pulse = 0.85f + 0.15f * std::sin(m_time * (p.contested ? 9.f : 2.f));
        glm::vec3 team = p.hold < 0 ? glm::vec3(0.10f, 0.35f, 1.6f) : glm::vec3(1.6f, 0.12f, 0.08f), neutral{0.9f, 0.85f, 0.7f};
        glm::vec3 rim = p.contested ? glm::vec3(1.8f, 1.1f, 0.2f) : p.owner == kNoActor ? neutral : team;
        fxRing(frame, at, r - 0.14f, r, 3, glm::vec4(rim * pulse, 0.9f), 0.075f);
        if (float k = std::abs(p.hold); k > 0.01f) fxRing(frame, at, 0, (r - 0.2f) * k, 6, glm::vec4(team, p.owner == kNoActor ? 0.14f : 0.12f), 0.07f);
        fxDecal(frame, at, r * 0.62f, m_time * 0.15f, 10, glm::vec4(rim * 0.7f, 0.6f), 0.072f);
        // A crystal floats over the middle, high enough that it never looks like something to hide behind
        float y = 3.0f + 0.15f * std::sin(m_time * 1.6f + float(i));
        glm::mat4 g = glm::rotate(glm::translate(glm::mat4(1), wz::at(at, y)), m_time * (p.contested ? 3.f : 0.8f), {0, 1, 0});
        mesh(m_crystal, glm::scale(g, {2.0f, 2.2f, 2.0f}), rim * 0.4f, 1, rim * pulse * 0.6f);
        frame.particles.push_back({wz::at(at, y + 0.5f), 2.2f, glm::vec4(rim * 0.5f, 0.35f)});
        fx.light(frame, wz::at(at, 2.4f), rim, 3.2f, r * 2.2f, 0.6f, false);
    }
}

void Scene::setCursor(std::optional<glm::vec2> mouse, glm::vec2 screen, float strength) {
    m_shiftStrength = strength;
    m_cursor = mouse ? (*mouse - screen * 0.5f) / (commonFrame(screen).w * 0.5f) : glm::vec2(0);
}

void Scene::camera(vec2 focus, float dt, float aspect, float shake, bool limits) {
    CameraTuning& k = m_rig.tune;
    k = {m_tune("camera.shift"), m_tune("camera.deadZone"), m_tune("camera.shiftSpeed"), m_tune("camera.followSpeed"), m_tune("camera.zoomSpeed"), m_tune("camera.south"),
         m_tune("camera.marginSide"), m_tune("camera.marginTop"), m_tune("camera.marginBottom")};
    m_rig.zoom = finale.on ? finale.zoom : 1;
    if (!limits) k.followSpeed = 5; // glides
    m_rig.glide = !limits;
    m_rig.update(dt, focus, m_cursor, limits ? m_shiftStrength : 0, limits ? m_arena->cameraHalf : vec2(0));
    m_focus = m_rig.focus();
    glm::vec3 back = glm::vec3(0, std::sin(kCameraPitch), std::cos(kCameraPitch)) * m_rig.distance();
    frame.nearZ = 2;
    frame.farZ = 220;
    frame.proj = glm::perspective(cameraFov(aspect), aspect, frame.nearZ, frame.farZ);
    frame.shadowRange = std::max(frame.shadowRange, farthestGround(m_rig.distance(), aspect) + 1);
    m_calmEye = at(m_focus, kLookHeight) + back;
    m_calmInverse = glm::inverse(frame.proj * glm::lookAt(m_calmEye, at(m_focus, kLookHeight), {0, 1, 0}));
    // Shake: smooth noise, stronger the more has happened lately. Kick: one push away from a hit.
    float s = fx.trauma * fx.trauma * shake, t = m_time * m_tune("camera.speed");
    auto wobble = [&](float a) { return (std::sin(t * 1.0f + a) + std::sin(t * 1.73f + a * 2.1f) + 0.6f * std::sin(t * 2.9f + a * 3.7f)) / 2.6f; };
    float reach = m_tune("camera.maxOffset"), roll = wobble(5) * s * m_tune("camera.maxRoll");
    glm::vec3 offset = glm::vec3(wobble(1), wobble(3) * 0.7f, wobble(7)) * s * reach + fx.kick * shake;
    frame.focus = at(m_focus, kLookHeight) + offset;
    frame.eye = frame.focus + back;
    frame.view = glm::lookAt(frame.eye, frame.focus, {std::sin(roll), std::cos(roll), 0});
}

glm::vec2 Scene::project(glm::vec3 w, glm::vec2 screen, bool* visible) const {
    glm::vec4 p = frame.proj * frame.view * glm::vec4(w, 1);
    if (visible) *visible = p.w > 0.1f;
    return {(p.x / p.w * 0.5f + 0.5f) * screen.x, (0.5f - p.y / p.w * 0.5f) * screen.y};
}

vec2 Scene::pickGround(glm::vec2 mouse, glm::vec2 screen) const {
    glm::vec4 ndc{mouse.x / screen.x * 2 - 1, 1 - mouse.y / screen.y * 2, 1, 1};
    glm::vec4 farPoint = m_calmInverse * ndc;
    glm::vec3 eye = m_calmEye, dir = glm::normalize(glm::vec3(farPoint) / farPoint.w - eye);
    if (dir.y > -0.02f) dir.y = -0.02f;
    // Pointing at the body of a wizard means the place where they stand, not the ground behind them
    vec2 from(eye.x, eye.z), flat(dir.x, dir.z);
    float best = 0.6f;
    std::optional<vec2> body;
    for (vec2 o : m_others) {
        float t = glm::dot(o - from, flat) / std::max(glm::dot(flat, flat), 1e-6f);
        t = glm::clamp(t, (1.9f - eye.y) / dir.y, -eye.y / dir.y);
        vec2 q = from + flat * t;
        if (float d = glm::length(q - o); d < best) best = d, body = q;
    }
    if (body) return *body;
    glm::vec3 p = eye + dir * (-eye.y / dir.y);
    return glm::clamp(vec2(p.x, p.z), vec2(-120), vec2(120));
}

// Finds the wizards that are hidden behind something and opens a hole in it.
void Scene::peek(const WorldView& v, float dt) {
    for (const ActorState& a : v.actors) {
        if (!(a.status & StAlive)) continue;
        glm::vec3 chest = at(a.pos, 1.05f), d = frame.eye - chest;
        auto covers = [&](glm::vec3 lo, glm::vec3 hi, glm::vec3 pos, float rotation) {
            glm::quat turn = glm::angleAxis(-rotation, glm::vec3(0, 1, 0));
            glm::vec3 o = turn * (chest - pos), r = turn * d;
            float t0 = 0, t1 = 1;
            for (int i = 0; i < 3; ++i) {
                float k = std::abs(r[i]) > 1e-6f ? 1 / r[i] : 1e6f, x = (lo[i] - o[i]) * k, y = (hi[i] - o[i]) * k;
                t0 = std::max(t0, std::min(x, y));
                t1 = std::min(t1, std::max(x, y));
            }
            return t0 < t1;
        };
        bool hidden = false;
        for (const Prop& p : m_arena->props) {
            if (hidden) break;
            if (glm::length(p.pos - a.pos) > 14) continue;
            const ModelData& m = prop(p.model).data;
            hidden = covers(m.boundsMin * p.scale, m.boundsMax * p.scale, at(p.pos, p.y), p.rotation);
        }
        for (const Block& b : m_arena->blocks) {
            if (hidden) break;
            if (glm::length(b.box.pos - a.pos) > 14 + glm::length(b.box.half)) continue;
            hidden = covers({-b.box.half.x, 0, -b.box.half.y}, {b.box.half.x, b.height, b.box.half.y}, at(b.box.pos, 0), -b.box.angle);
        }
        for (const Bounds& b : m_dressing.covers) hidden = hidden || covers(b.lo, b.hi, {0, 0, 0}, 0);
        float& c = m_looks[a.id].covered;
        c = glm::clamp(c + (hidden ? dt : -dt) * m_tune("camera.peekSpeed"), 0.f, 1.f);
        if (c > 0) frame.peeks.push_back({chest, m_tune("camera.peekSize") * c * (2 - c)});
    }
}

void Scene::build(const WorldView& v, const SceneContext& s, float dt, float shakeScale, const FreeCamera* free) {
    m_time += dt;
    frame.clear();
    frame.time = m_time;
    if (!m_arena || !gd) return;
    theme();
    VkExtent2D e = m_renderer.extent();
    float aspect = e.height ? float(e.width) / float(e.height) : 1.6f;

    // Follow ourselves, or the nearest living wizard while waiting for the next round
    vec2 focus = m_focus - vec2(0, m_rig.tune.south);
    const ActorState *me = nullptr, *other = nullptr;
    for (const ActorState& a : v.actors) {
        if (a.id == s.slot) me = &a;
        else if ((a.status & StAlive) && (!other || glm::length(a.pos - m_focus) < glm::length(other->pos - m_focus))) other = &a;
    }
    bool spectating = me && !(me->status & StAlive) && s.mode == Mode::LastWizardStanding && v.phase == Phase::Playing;
    if (me && !spectating) focus = me->pos;
    else if (other) focus = other->pos;
    bool ending = finale.on || v.phase == Phase::MatchEnd;
    if (finale.on) focus = finale.pos;
    else if (v.phase == Phase::MatchEnd) { // a winner stands next to the table of results: ourselves if we won
        auto won = [&](const ActorState& a) {
            const RosterEntry* p = s.player(a.id);
            return (a.status & StAlive) && v.winner != kNoActor && v.winner == (isTeamMode(s.mode) ? (p ? p->team : kNoActor) : a.id);
        };
        if (!me || !won(*me))
            for (const ActorState& a : v.actors)
                if (won(a)) {
                    focus = a.pos;
                    break;
                }
        focus.x += 8.5f;
    }
    fx.focus = m_focus;
    fx.walls.clear();
    for (const StructureState& t : v.structures)
        if (t.kind == StructureKind::SolidWall) fx.walls.push_back(t.box);
    fx.update(dt);
    camera(focus, dt, aspect, shakeScale, !ending);
    m_others.clear();
    for (const ActorState& a : v.actors)
        if (a.id != s.slot && (a.status & StAlive)) m_others.push_back(a.pos);
    if (free) {
        frame.eye = free->eye;
        frame.focus = free->eye + free->forward();
        frame.view = glm::lookAt(frame.eye, frame.focus, {0, 1, 0});
        frame.nearZ = 0.2f;
        frame.proj = glm::perspective(glm::radians(42.f), aspect, frame.nearZ, frame.farZ);
        frame.focus = mapPicture ? glm::vec3(0, 1, 0) : free->eye + free->forward() * 8.f;
    }
    m_sides = ViewSides(frame.proj * frame.view);
    m_audio.setListener(m_focus);
    fx.soundLoop("ambience", m_mood.ambience, 9000, m_focus);

    for (const ActorState& a : v.actors)
        if (a.status & StAlive) frame.movers.push_back({at(a.pos, 0), 1.15f});
    for (const ProjectileState& p : v.projectiles) frame.movers.push_back({at(p.pos, 0), 1.5f});
    drawArena(v.safeRadius, v.round);
    drawPoints(v);
    if (!free) peek(v, dt);
    drawAmbience(dt);
    applyHits();
    applyCasts(s.slot);

    for (const StructureState& t : v.structures) fx.structure(frame, t, dt);

    for (const ActorState& a : v.actors) {
        bool dummy = a.status & StDummy;
        const RosterEntry* p = s.player(a.id);
        int look = (previewLook >= 0 && a.id == s.slot ? previewLook : a.id) % kLooks;
        glm::vec3 color = dummy ? glm::vec3(0.8f) : playerColor(u8(previewLook >= 0 && a.id == s.slot ? previewLook : a.id), p ? p->team : 0, s.mode);
        bool victory = !dummy && (v.phase == Phase::RoundEnd || v.phase == Phase::MatchEnd) && v.winner != kNoActor && v.winner == (isTeamMode(s.mode) ? (p ? p->team : kNoActor) : a.id);
        Look& l = m_looks[a.id];
        drawWizard(a, l, dummy ? m_dummy : m_wizard, color, look, a.id == s.slot, victory, dt);
        if (!(a.status & StAlive)) continue;
        fx.status(frame, a.pos, a.status, dt);
        fx.hasteTrail(frame, a.id, a.pos, a.status & StHaste, dt);

        vec2 dir = dirFromAngle(a.facing);
        if (a.cast == CastState::Spray) {
            if (a.spell.has(Element::Fire)) {
                fx.fireSpray(frame, a.id, a.pos, a.facing, l.staff, a.spell, a.castTime, dt);
                continue;
            }
            fx.elementSpray(frame, a.id, a.pos, a.facing, l.staff, a.spell, a.castTime, dt);
        } else if (a.cast == CastState::Beam) {
            // The same path as on the server, through the world as we see it
            std::vector<BeamWall> walls;
            for (const StructureState& t : v.structures)
                if (t.kind == StructureKind::Barrier || t.kind == StructureKind::SolidWall) walls.push_back({t.box, t.kind == StructureKind::Barrier, t.owner});
            std::vector<BeamTarget> targets;
            for (const ActorState& o : v.actors)
                if (o.status & StAlive) targets.push_back({o.id, o.pos});
            fx.beamPath(frame, a.id, traceBeam(a.pos, dir, a.id, *gd, *m_arena, walls, targets), l.staff, a.spell, a.castTime, dt);
        } else if (a.cast == CastState::Charging) {
            bool rock = a.spell.has(Element::Earth);
            float full = rock ? gd->rock.chargeTime : gd->shards.chargeTime, k = std::min(1.f, a.castTime / full);
            if (k >= 1 && l.charge < 1 && l.charge > 0) { // full: the whole wizard braces, impossible to miss
                l.squashVel += 2.6f;
                fx.sound("chargeReady", Sound::ChargeReady, a.pos, a.id == s.slot ? 1.f : 0.5f);
                fx.ring(a.pos, 1.9f, elementColor(rock ? Element::Earth : Element::Ice) * 2.2f, 0.3f);
            }
            l.charge = k;
            if (rock) {
                fx.earthCharge(frame, a.id, a.pos, a.facing, l.staff, a.spell, k, dt);
                continue;
            }
            fx.iceCharge(frame, a.id, a.pos, a.facing, l.staff, a.spell, k, dt);
        }
    }
    std::erase_if(m_looks, [&](const auto& kv) { return std::none_of(v.actors.begin(), v.actors.end(), [&](const ActorState& a) { return a.id == kv.first; }); });

    for (const ProjectileState& p : v.projectiles) {
        if (p.kind == ProjectileKind::Rock) {
            float charge = (glm::length(p.vel) - gd->rock.speedMin) / std::max(0.1f, gd->rock.speedMax - gd->rock.speedMin); // the speed tells how long it was charged
            fx.earthFly(frame, p, glm::clamp(charge, 0.f, 1.f), dt);
            continue;
        }
        fx.iceFly(frame, p, dt);
    }
    fx.drawMeteors(frame, dt);
    fx.build(frame, m_time);
    frame.fade = 1;
    frame.saturation = me && !(me->status & StAlive) && v.phase == Phase::Playing ? 0.45f : m_mood.saturation;
}

void Scene::buildMenu(float dt) {
    m_time += dt;
    frame.clear();
    frame.time = m_time;
    if (!m_arena) return;
    theme();
    fx.focus = m_focus;
    fx.update(dt);
    VkExtent2D e = m_renderer.extent();
    float a = m_time * 0.05f + 1.2f;
    frame.focus = {0, 1, 0};
    frame.eye = glm::vec3(std::cos(a) * 24, 13, std::sin(a) * 24);
    frame.view = glm::lookAt(frame.eye, frame.focus, {0, 1, 0});
    frame.nearZ = 1;
    frame.farZ = 220;
    frame.proj = glm::perspective(glm::radians(42.f), e.height ? float(e.width) / float(e.height) : 1.6f, frame.nearZ, frame.farZ);
    m_sides = ViewSides(frame.proj * frame.view);
    drawArena(0, 1);
    drawAmbience(dt);
    fx.build(frame, m_time);
    frame.fade = 0.75f;
    frame.saturation = m_mood.saturation;
}

} // namespace wz
