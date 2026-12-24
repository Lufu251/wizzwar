// Builds the 3D picture from the current world view: map, wizards, spells, camera.
#pragma once
#include "camera.hpp"
#include "dressing.hpp"
#include "fx.hpp"
#include "ground.hpp"
#include "net/session.hpp"
#include "wizard.hpp"
#include <map>
#include <optional>
#include <set>

namespace wz {

glm::vec3 playerColor(u8 slot, u8 team, Mode mode);

struct SceneContext { // who is who
    u8 slot = 0;
    Mode mode = Mode::Sandbox;
    const std::vector<RosterEntry>* roster = nullptr;
    const RosterEntry* player(u8 id) const {
        if (roster)
            for (const RosterEntry& p : *roster)
                if (p.slot == id) return &p;
        return nullptr;
    }
};
struct FreeCamera {
    glm::vec3 eye{0, 6, 10};
    float yaw = -kPi / 2, pitch = -0.45f;
    glm::vec3 forward() const { return {std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch)}; }
};

class Scene {
public:
    Scene(Renderer& r, Audio& audio, const Tuning& tune, const std::filesystem::path& assetDir);

    void setArena(const Arena* a); // call when the map changes; may be null
    const Arena* arena() const { return m_arena; }
    // shakeScale: 0..1 from the settings. free: look from there instead of following our wizard.
    void build(const WorldView& v, const SceneContext& s, float dt, float shakeScale, const FreeCamera* free = nullptr);
    void buildMenu(float dt); // slow flight around an empty map
    void zoom(float steps) { m_rig.wantedDistance = glm::clamp(m_rig.wantedDistance - steps * 1.5f, 16.f, 34.f); }
    // Where the camera leans to: the mouse in pixels, or nothing to look straight at the wizard. strength 0..1 from the settings.
    void setCursor(std::optional<glm::vec2> mouse, glm::vec2 screen, float strength);

    glm::vec2 project(glm::vec3 world, glm::vec2 screen, bool* visible = nullptr) const;
    // The point under the mouse, on the ground or on the wizard it points at. Camera shake has no influence.
    vec2 pickGround(glm::vec2 mouse, glm::vec2 screen) const;

    SceneFrame frame;
    const GameData* gd = nullptr; // values of the running match
    Fx fx;
    struct { vec2 pos{0}; bool on = false; float zoom = 1; } finale; // the kill that decided the match
    bool mapPicture = false; // gallery: the whole map from above, with shadows and plants everywhere and little mist
    int previewLook = -1; // gallery: look and colour of our own wizard
    std::vector<std::string> missing; // model files that were replaced by placeholders

private:
    struct Look { // animation state of one wizard
        vec2 last{0};
        float speed = 0, runT = 0, castBlend = 0, hitT = 10, hitWeight = 1, deadT = 0, flash = 0, time = 0, charge = 0;
        int hitAnim = -1;
        // Gesture of the last cast: clip, position in it, playing speed, seconds since the start
        int act = -1;
        float actFrom = 0, actTo = 0, actSpeed = 1, actT = 10, actHold = 0;
        float spin = 0, spinTime = 1, hop = 0;                 // whole turns and height of a jump
        float squash = 0, squashVel = 0, twist = 0, twistVel = 0; // springs: body height, turn of the chest
        bool frozen = false, diedForward = false;
        bool alive = false, seen = false;
        CastState cast = CastState::None;
        vec2 lean{0}, leanVel{0}, stride{0}, hitDir{1, 0}; // which way the body is thrown
        float stop = 0;                                    // hit-stop, seconds left
        float sinceHit = 10, slide = 0, facing = 0, cheerT = 0;
        vec2 travel{0};
        CastState held = CastState::None; // kept while the arms come down again
        bool heldEarth = false;
        Element death = Element::None;
        int fell = -1;     // the GapFill they fell into
        vec2 fallDir{0};
        bool landed = false;
        glm::vec3 staff{0}, crystal{0};
        float walked = 0;      // since the last footstep
        int queued = 0;        // elements circling, and how fresh the last one is
        float queuePop = 0;
        float covered = 0; // 0..1, something stands between this wizard and the camera
        std::vector<DangleState> cloth;
    };
    struct Character {
        GpuModel model;
        bool wizard = false;
        int idle, run, strafe[2], back, spray, beam, raise, conjure, throwIt, slam, sweep, thrust, cheer, die[2], hit[2], thrown[2], bend[4], staffTip;
        std::vector<float> upperBody, lowerBody;
        std::vector<Dangle> dangles;
        std::set<std::string> hidden;
    };
    struct Mood { // from data/effects/arenas.json
        struct Fire { glm::vec3 pos, color; float power, radius, size; bool bowl = false; glm::vec3 lightPos{0}; };
        glm::vec3 moon{1}, moonDir{0, -1, 0}, ambient{0.3f}, skyTop{0}, skyBottom{0}, groundA{0.2f}, groundB{0.2f}, lift{0}, gain{1}, dustColor{1}, scenery{1};
        glm::vec4 fog{0}, fog2{1, 0.04f, 0.1f, 0.15f}, character{0.1f, 0.1f, 0.1f, 0.4f};
        float exposure = 0.75f, contrast = 0.1f, saturation = 1.2f, vignette = 0.35f, bloom = 0.2f, bloomThreshold = 1.3f, occlusion = 0.6f, dustRate = 0, mistRate = 0, mistAlpha = 0;
        std::vector<Fire> fires, crystals, runes, wisps, glows;
        glm::vec3 water{0.02f, 0.10f, 0.14f}, abyss{0.03f, 0.03f, 0.05f};
        Sound ambience = Sound::Ambience;
        Fx::Weather weather = Fx::Weather::None;
        float weatherRate = 0;
        glm::vec3 weatherColor{1};
    };
    Character loadCharacter(const std::filesystem::path& file, bool wizard);
    void applyHits();
    void applyCasts(u8 me);
    void startAction(Look& l, const Character& c, const CastView& v, vec2 dir);
    void readMood();
    void drawAmbience(float dt);
    const GpuModel& prop(const std::string& name);
    void makeGround();
    void camera(vec2 focus, float dt, float aspect, float shake, bool limits);
    void drawArena(float safeRadius, int round);
    void drawPoints(const WorldView& v);
    void peek(const WorldView& v, float dt);
    void drawWizard(const ActorState& a, Look& l, const Character& c, glm::vec3 color, int look, bool me, bool victory, float dt);
    void mesh(uint32_t prim, const glm::mat4& m, glm::vec3 tint, float strength = 1, glm::vec3 glow = {0, 0, 0}, uint32_t flags = 0, bool shadow = true);
    void theme();

    Renderer& m_renderer;
    Audio& m_audio;
    const Tuning& m_tune;
    Mood m_mood;
    int m_moodGeneration = -1;
    std::filesystem::path m_assets;
    std::map<std::string, GpuModel> m_props;
    Character m_wizard, m_dummy;
    uint32_t m_rock = 0, m_crystal = 0, m_ground = 0, m_farGround = 0, m_box = 0;
    std::array<uint32_t, size_t(Shape::Count)> m_shapes{};
    Dressing m_dressing;
    std::unique_ptr<Ground> m_paint;
    struct GroundPatch { uint32_t prim; vec2 mid; };
    std::vector<GroundPatch> m_foliage;
    uint32_t m_gapWalls = 0, m_abyss = 0;
    std::map<std::string, std::vector<glm::mat4>> m_restPoses; // of the props, by model
    const Arena* m_arena = nullptr;
    std::map<u8, Look> m_looks;
    std::set<u16> m_known; // structures already seen, for the grow animation
    CameraRig m_rig;
    ViewSides m_sides; // of this frame, to leave out what is off the screen
    glm::vec2 m_cursor{0};
    float m_shiftStrength = 1;
    glm::mat4 m_calmInverse{1}; // screen to world without shake, for aiming
    glm::vec3 m_calmEye{0, 20, 15};
    std::vector<vec2> m_others; // living wizards that can be pointed at
    vec2 m_focus{0};
    float m_time = 0;
    std::mt19937 m_rng{5};
};

} // namespace wz
