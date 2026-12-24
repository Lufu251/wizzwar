// The renderer: shadow map, flat-shaded scene, outlines, effects, bloom, UI.
#pragma once
#include "device.hpp"
#include "model.hpp"
#include <array>
#include <map>
#include <memory>

struct ImDrawData;
struct ImTextureData;

namespace wz {

struct GraphicsOptions {
    int msaa = 4;           // 1, 2, 4 or 8
    int shadowSize = 4096;  // 0 = off
    bool outlines = true;
    bool bloom = true;
    bool ao = true;         // ambient occlusion
    int lightShadows = 4;   // spell lights that cast shadows, 0 to 4
    float particles = 1;    // amount of decorative particles, 0.3 to 1
    float bloomAmount = 1;  // 0 to 1.5
    float brightness = 1;   // 0.6 to 1.6
    float renderScale = 1;  // 0.5 to 1
    bool vsync = true;
};

enum MeshFlags : uint32_t { MeshRecolor = 1, MeshGround = 2, MeshFrozen = 4, MeshUnlit = 8, MeshCharacter = 16, MeshDissolve = 32, MeshFissure = 64, MeshWet = 128, MeshFrost = 256, MeshProp = 512, MeshWater = 1024,
    MeshPainted = 2048, MeshFoliage = 4096, MeshAbyss = 8192 };
constexpr int kMaxPeeks = 8, kMaxMovers = 12;
constexpr int kMaxLights = 64, kMaxLightShadows = 4;

struct MeshInstance {
    uint32_t prim = 0;
    glm::mat4 model{1};
    glm::vec4 tint{1, 1, 1, 0};
    glm::vec3 glow{0};
    uint32_t firstJoint = ~0u;
    uint32_t flags = 0;
    bool shadow = true;
    float param = 0; // see common.glsl
};
struct PointLight {
    glm::vec3 pos;
    float radius;
    glm::vec3 color;
    float importance = 1;  // decides who keeps a place, and a shadow, when there are too many
    bool shadow = false;   // may cast a shadow
};
struct ParticleInstance { // layout matches common.glsl
    glm::vec3 pos;
    float size;
    glm::vec4 color;
    float rotation = 0;
    uint32_t shape = 100;
    float additive = 1;
    float stretch = 1;
    float seed = 0, erode = 0, lit = 0, soft = 0.4f;
};
struct FxVertex {
    glm::vec3 pos;
    float pattern;
    glm::vec2 uv;
    glm::vec4 color;
};

struct SceneFrame {
    glm::mat4 view{1}, proj{1};
    glm::vec3 eye{0}, focus{0};
    float nearZ = 1, farZ = 200;
    float fadeFrom = 45;    // far scenery fades into the sky
    float shadowRange = 34; // the moon casts shadows this far around the focus
    glm::vec3 skyTop{0.2f, 0.4f, 0.8f}, skyBottom{0.7f, 0.8f, 0.9f}, sunColor{3}, ambient{0.5f}, sunDir{-0.4f, -1, -0.5f};
    glm::vec2 safeCenter{0};
    float time = 0, safeRadius = 0, saturation = 1.1f, fade = 1;
    glm::vec4 fog{0}, fog2{0.6f, 0.05f, 0.1f, 0.15f}, character{0.1f, 0.1f, 0.1f, 0.5f}; // see common.glsl
    float exposure = 1, contrast = 0, vignette = 0.35f, bloom = 0.35f, bloomThreshold = 1, aoStrength = 0.8f;
    glm::vec3 lift{0}, gain{1};
    std::vector<MeshInstance> meshes;
    std::vector<glm::mat4> joints;
    std::vector<ParticleInstance> particles;
    std::vector<FxVertex> fx; // triangle list
    std::vector<PointLight> lights;
    struct Warp { glm::vec3 pos; float radius, strength; };
    std::vector<Warp> warps; // screen distortion, the first four are used
    struct Peek { glm::vec3 pos; float radius; };
    std::vector<Peek> peeks; // props in front of these points are cut open, the first kMaxPeeks are used
    std::vector<Peek> movers; // plants bend away from these, the first kMaxMovers are used
    float lava = 0;           // 1 = the holes in the ground are filled with it
    void clear() { peeks.clear(); movers.clear(); warps.clear(); lights.clear(); meshes.clear(); joints.clear(); particles.clear(); fx.clear(); }
};

enum class Pass { SunShadow, LightShadows, Scene, Ao, Effects, Bloom, Post, Count };
constexpr int kPassCount = int(Pass::Count);
struct FrameTimes { // milliseconds
    std::array<float, size_t(kPassCount)> gpu{};
    float gpuTotal = 0;
    float cpuRecord = 0; // sorting, culling and recording commands
    int lights = 0, shadowed = 0, meshes = 0, particles = 0;
};
const char* passName(Pass p);

struct GpuModel {
    ModelData data; // vertices and pixels are dropped after upload
    std::vector<uint32_t> prims; // renderer ids, parallel to data.primitives
};

class Renderer {
public:
    Renderer(SDL_Window* window, VkExtent2D headlessSize, const GraphicsOptions& opt, const std::filesystem::path& shaderDir, bool validation);
    ~Renderer();
    Renderer(const Renderer&) = delete;

    GpuModel addModel(ModelData data);
    uint32_t addMesh(const std::vector<Vertex>& v, const std::vector<uint32_t>& i, glm::vec3 color); // plain colour
    void uploadMeshes(); // after adding models or meshes
    // Meshes that belong to the current map: everything added after keepMeshes() is dropped by dropMeshes()
    void keepMeshes() { m_kept = {m_prims.size(), m_vertices.size(), m_indices.size()}; }
    void dropMeshes();
    void setGround(const unsigned char* rgba, uint32_t w, uint32_t h, glm::vec2 half); // the painted ground covers -half to half

    void setOptions(const GraphicsOptions& o);
    const GraphicsOptions& options() const { return m_opt; }
    int maxMsaa() const { return m_maxMsaa; }
    // Returns false when the window is not visible.
    bool render(const SceneFrame& scene, ImDrawData* ui, VkExtent2D windowSize);
    void screenshot(const std::string& path) { m_dev.requestScreenshot(path); }
    VkExtent2D extent() const { return m_dev.extent(); }
    const FrameTimes& times() const { return m_times; } // of a frame that finished recently

private:
    struct Prim { uint32_t firstIndex, indexCount; int32_t vertexOffset; uint32_t texture; glm::vec4 color; glm::vec3 emissive; };
    struct Growable { Buffer buf; VkBufferUsageFlags usage; }; // host-visible, one per frame in flight
    struct FrameData { Buffer scene; Growable instances, joints, particles, fx, lights, tiles, uiVertices, uiIndices; VkDescriptorSet set = VK_NULL_HANDLE; bool timed = false; };
    struct Batch { uint32_t prim, first, count, shadowCount; bool plants = false; };
    struct LightView { std::vector<PointLight> chosen; int shadowed = 0; };
    LightView chooseLights(const SceneFrame& s) const;
    void stamp(VkCommandBuffer c, Pass p); // end of a pass
    void readTimes();
    struct UiTexture { Image image; VkDescriptorSet set; };
    struct PipelineDesc;

    void createLayouts();
    void createPipelines();
    void destroyPipelines();
    void createTargets(VkExtent2D window);
    void destroyTargets();
    void createShadowMap();
    VkPipeline makePipeline(const PipelineDesc& d);
    VkShaderModule shader(const std::string& name);
    VkDescriptorSet imageSet(VkImageView view, VkImageLayout layout, VkSampler sampler);
    uint32_t addTexture(const ImageData& img);
    void write(Growable& g, const void* data, VkDeviceSize size, int binding);
    void updateUiTextures(ImDrawData* ui);
    void drawUi(VkCommandBuffer c, ImDrawData* ui);
    void fullscreen(VkCommandBuffer c, VkPipeline p, VkImageView target, VkExtent2D size, VkDescriptorSet a, VkDescriptorSet b, const void* push, uint32_t pushSize, bool load);

    Device m_dev;
    std::filesystem::path m_shaderDir;
    GraphicsOptions m_opt;
    int m_maxMsaa = 1;

    std::vector<Vertex> m_vertices;
    std::vector<uint32_t> m_indices;
    std::vector<Prim> m_prims;
    Buffer m_vertexBuffer, m_indexBuffer;
    struct { size_t prims = 0, vertices = 0, indices = 0; } m_kept;
    Image m_ground;
    glm::vec2 m_groundHalf{1};
    std::vector<Image> m_textures;
    std::map<uint64_t, uint32_t> m_textureByHash;

    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_sceneLayout = VK_NULL_HANDLE, m_imageLayout = VK_NULL_HANDLE;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkSampler m_linear = VK_NULL_HANDLE, m_nearest = VK_NULL_HANDLE, m_shadowSampler = VK_NULL_HANDLE;
    FrameData m_frames[kFramesInFlight];

    VkPipeline m_shadowPipe = VK_NULL_HANDLE, m_meshPipe = VK_NULL_HANDLE, m_plantPipe = VK_NULL_HANDLE, m_skyPipe = VK_NULL_HANDLE, m_outlinePipe = VK_NULL_HANDLE, m_particlePipe = VK_NULL_HANDLE,
               m_fxPipe = VK_NULL_HANDLE, m_pointShadowPipe = VK_NULL_HANDLE, m_aoPipe = VK_NULL_HANDLE, m_aoBlurPipe = VK_NULL_HANDLE, m_downPipe = VK_NULL_HANDLE, m_upPipe = VK_NULL_HANDLE, m_postPipe = VK_NULL_HANDLE, m_uiPipe = VK_NULL_HANDLE;

    VkExtent2D m_window{}, m_size{}; // window size and internal render size
    Image m_msColor, m_msDepth, m_color, m_depth, m_shadow, m_lightShadow, m_ao, m_aoBlur;
    std::vector<Image> m_bloom;
    VkDescriptorSet m_colorSet = VK_NULL_HANDLE, m_depthSet = VK_NULL_HANDLE, m_aoSet = VK_NULL_HANDLE, m_aoBlurSet = VK_NULL_HANDLE;
    VkQueryPool m_queries = VK_NULL_HANDLE;
    FrameTimes m_times;
    std::vector<VkDescriptorSet> m_bloomSets;
    std::map<uint64_t, UiTexture> m_uiTextures;
    uint64_t m_nextUiTexture = 1;
    std::vector<MeshInstance> m_sorted;
};

} // namespace wz
