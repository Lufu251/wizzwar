#include "renderer.hpp"
#include "camera.hpp"
#include "log.hpp"
#include "parallel.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>
#include <stdexcept>
#include <thread>

namespace wz {

static constexpr VkFormat kFineHdr = VK_FORMAT_R16G16B16A16_SFLOAT, kSmallHdr = VK_FORMAT_B10G11R11_UFLOAT_PACK32, kDepth = VK_FORMAT_D32_SFLOAT;
static constexpr uint32_t kMaxTextures = 64, kGroundTexture = kMaxTextures - 1, kFieldTexture = kMaxTextures - 2; // the last two belong to the map: the painted ground, and how it shines
static constexpr int kBloomLevels = 5;
static constexpr int kTilesX = 48, kTilesY = 27;
static constexpr uint32_t kLightShadowTile = 512;
static constexpr VkFormat kSingle = VK_FORMAT_R8_UNORM;

const char* passName(Pass p) {
    static constexpr const char* n[] = {"moon shadows", "spell shadows", "scene", "occlusion", "effects", "bloom", "grading + UI"};
    return n[int(p)];
}

struct SceneUniform { // layout matches common.glsl
    glm::mat4 viewProj, lightViewProj, invViewProj;
    glm::vec4 camPos, camRight, camUp, sunDir, sunColor, ambient, skyTop, skyBottom, params, viewport, safeZone, fog, fog2, grid, character;
    glm::vec4 peek[kMaxPeeks];
    glm::vec4 ground, movers[kMaxMovers], ripples[kMaxRipples], bodies[kMaxBodies];
};
struct GpuInstance {
    glm::mat4 model;
    glm::vec4 tint, glow;
    glm::uvec4 misc;
};

enum class Blend { None, Premultiplied, Add, Alpha };
enum class Layout { None, Mesh, Fx, Ui };

struct Renderer::PipelineDesc {
    const char *vert, *frag;
    Layout input = Layout::None;
    VkFormat color = VK_FORMAT_UNDEFINED; // the one of m_hdr
    bool depth = false, depthWrite = false;
    Blend blend = Blend::None;
    int samples = 1;
    bool shadow = false;
    uint32_t possible = ~0u, always = 0; // for mesh.frag
    bool nearer = false;                 // only what is really nearer is drawn, not what is at the same depth
};
// What needs different parts of mesh.frag. Only Cut and Any can leave out pixels, which slows down everything behind them.
enum MeshKind { Scenery, Cut, Any, TheGround, PlantsKind, Below, MeshKinds };
struct GpuLight { glm::vec4 posRadius, color; };

Renderer::Renderer(SDL_Window* window, VkExtent2D headlessSize, const GraphicsOptions& opt, const std::filesystem::path& shaderDir, bool validation)
    : m_dev(window, headlessSize, opt.vsync, validation), m_shaderDir(shaderDir), m_opt(opt) {
    VkSampleCountFlags counts = m_dev.props.limits.framebufferColorSampleCounts & m_dev.props.limits.framebufferDepthSampleCounts;
    for (int s : {2, 4, 8})
        if (counts & VkSampleCountFlags(s)) m_maxMsaa = s;
    m_opt.msaa = std::min(m_opt.msaa, m_maxMsaa);

    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCheck(vkCreateSampler(m_dev.device, &si, nullptr, &m_linear), "vkCreateSampler");
    VkSamplerCreateInfo sh = si;
    sh.compareEnable = VK_TRUE;
    sh.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    vkCheck(vkCreateSampler(m_dev.device, &sh, nullptr, &m_shadowSampler), "vkCreateSampler");
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    vkCheck(vkCreateSampler(m_dev.device, &si, nullptr, &m_nearest), "vkCreateSampler");

    createLayouts();
    unsigned char white[4] = {255, 255, 255, 255};
    m_textures.push_back(m_dev.createTexture(white, 1, 1, true));
    createShadowMap();
    createPipelines();
    VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qi.queryCount = kFramesInFlight * (kPassCount + 1);
    vkCheck(vkCreateQueryPool(m_dev.device, &qi, nullptr, &m_queries), "vkCreateQueryPool");
}

Renderer::~Renderer() {
    m_dev.waitIdle();
    m_dev.finishLater(); // some of it belongs into the pool below
    destroyTargets();
    destroyPipelines();
    VkDevice d = m_dev.device;
    for (auto& [id, t] : m_uiTextures) m_dev.destroy(t.image);
    for (Image& t : m_textures) m_dev.destroy(t);
    m_dev.destroy(m_shadow);
    m_dev.destroy(m_lightShadow);
    vkDestroyQueryPool(d, m_queries, nullptr);
    m_dev.destroy(m_vertexBuffer);
    m_dev.destroy(m_indexBuffer);
    for (FrameData& f : m_frames) {
        f.map.reset();
        m_dev.destroy(f.scene);
        for (Growable* g : {&f.instances, &f.joints, &f.particles, &f.fx, &f.lights, &f.tiles, &f.uiVertices, &f.uiIndices}) m_dev.destroy(g->buf);
    }
    for (VkSampler s : {m_linear, m_nearest, m_shadowSampler}) vkDestroySampler(d, s, nullptr);
    vkDestroyPipelineLayout(d, m_layout, nullptr);
    vkDestroyDescriptorSetLayout(d, m_sceneLayout, nullptr);
    vkDestroyDescriptorSetLayout(d, m_imageLayout, nullptr);
    vkDestroyDescriptorPool(d, m_pool, nullptr);
}

void Renderer::createLayouts() {
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 512}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pi.maxSets = 256;
    pi.poolSizeCount = 3;
    pi.pPoolSizes = sizes;
    vkCheck(vkCreateDescriptorPool(m_dev.device, &pi, nullptr, &m_pool), "vkCreateDescriptorPool");

    constexpr VkShaderStageFlags VF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutBinding b[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VF, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VF, nullptr},
        {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VF, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxTextures, VF, nullptr},
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VF, nullptr},
        {5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VF, nullptr},
        {6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VF, nullptr},
        {7, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VF, nullptr},
        {8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VF, nullptr},
    };
    VkDescriptorBindingFlags flags[9]{};
    flags[3] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    VkDescriptorSetLayoutBindingFlagsCreateInfo fi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, 9, flags};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &fi, 0, 9, b};
    vkCheck(vkCreateDescriptorSetLayout(m_dev.device, &li, nullptr, &m_sceneLayout), "vkCreateDescriptorSetLayout");
    VkDescriptorSetLayoutBinding one{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &one};
    vkCheck(vkCreateDescriptorSetLayout(m_dev.device, &li, nullptr, &m_imageLayout), "vkCreateDescriptorSetLayout");

    VkDescriptorSetLayout sets[] = {m_sceneLayout, m_imageLayout, m_imageLayout};
    VkPushConstantRange pr{VF, 0, 128};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 3;
    pl.pSetLayouts = sets;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pr;
    vkCheck(vkCreatePipelineLayout(m_dev.device, &pl, nullptr, &m_layout), "vkCreatePipelineLayout");

    for (FrameData& f : m_frames) {
        f.scene = m_dev.createBuffer(sizeof(SceneUniform), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true);
        f.instances.usage = f.joints.usage = f.particles.usage = f.lights.usage = f.tiles.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        f.fx.usage = f.uiVertices.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        f.uiIndices.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_pool, 1, &m_sceneLayout};
        vkCheck(vkAllocateDescriptorSets(m_dev.device, &ai, &f.set), "vkAllocateDescriptorSets");
        VkDescriptorBufferInfo bi{f.scene.handle, 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = f.set;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        w.pBufferInfo = &bi;
        vkUpdateDescriptorSets(m_dev.device, 1, &w, 0, nullptr);
    }
}

VkDescriptorSet Renderer::imageSet(VkImageView view, VkImageLayout layout, VkSampler sampler) {
    ++m_sets;
    VkDescriptorSet s;
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_pool, 1, &m_imageLayout};
    vkCheck(vkAllocateDescriptorSets(m_dev.device, &ai, &s), "vkAllocateDescriptorSets");
    VkDescriptorImageInfo ii{sampler, view, layout};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = s;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(m_dev.device, 1, &w, 0, nullptr);
    return s;
}

void Renderer::freeSet(VkDescriptorSet s) {
    --m_sets;
    vkFreeDescriptorSets(m_dev.device, m_pool, 1, &s);
}

// ---------------------------------------------------------------- pipelines

VkShaderModule Renderer::shader(const std::string& name) {
    auto path = m_shaderDir / (name + ".spv");
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("missing shader " + path.string());
    std::vector<uint32_t> code(size_t(f.tellg()) / 4);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(code.data()), std::streamsize(code.size() * 4));
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, code.size() * 4, code.data()};
    VkShaderModule m;
    vkCheck(vkCreateShaderModule(m_dev.device, &ci, nullptr, &m), "vkCreateShaderModule");
    return m;
}

VkPipeline Renderer::makePipeline(const PipelineDesc& d) {
    const uint32_t values[] = {d.possible, d.always, m_opt.fine}; // constants of mesh.frag
    const VkSpecializationMapEntry entries[] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
    const VkSpecializationInfo constants{3, entries, sizeof values, values};
    std::vector<VkPipelineShaderStageCreateInfo> stages;
    auto stage = [&](const char* name, VkShaderStageFlagBits bit) {
        VkPipelineShaderStageCreateInfo s{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        s.stage = bit;
        s.module = shader(name);
        s.pName = "main";
        if (bit == VK_SHADER_STAGE_FRAGMENT_BIT && d.input == Layout::Mesh) s.pSpecializationInfo = &constants;
        stages.push_back(s);
    };
    stage(d.vert, VK_SHADER_STAGE_VERTEX_BIT);
    if (d.frag) stage(d.frag, VK_SHADER_STAGE_FRAGMENT_BIT);

    VkVertexInputBindingDescription bind{0, 0, VK_VERTEX_INPUT_RATE_VERTEX};
    std::vector<VkVertexInputAttributeDescription> attr;
    if (d.input == Layout::Mesh) {
        bind.stride = sizeof(Vertex);
        attr = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, pos)}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)}, {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
                {3, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(Vertex, joints)}, {4, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vertex, weights)}};
    } else if (d.input == Layout::Fx) {
        bind.stride = sizeof(FxVertex);
        attr = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(FxVertex, pos)}, {1, 0, VK_FORMAT_R32_SFLOAT, offsetof(FxVertex, pattern)}, {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(FxVertex, uv)},
                {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(FxVertex, color)}};
    } else if (d.input == Layout::Ui) {
        bind.stride = sizeof(ImDrawVert);
        attr = {{0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ImDrawVert, pos)}, {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ImDrawVert, uv)}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(ImDrawVert, col)}};
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    if (!attr.empty()) {
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bind;
        vi.vertexAttributeDescriptionCount = uint32_t(attr.size());
        vi.pVertexAttributeDescriptions = attr.data();
    }
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1;
    if (d.shadow) {
        rs.depthBiasEnable = VK_TRUE;
        rs.depthBiasConstantFactor = 1.5f;
        rs.depthBiasSlopeFactor = 2.0f;
    }
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VkSampleCountFlagBits(d.samples);
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = d.depth;
    ds.depthWriteEnable = d.depthWrite;
    ds.depthCompareOp = d.nearer ? VK_COMPARE_OP_LESS : VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState ba{};
    ba.colorWriteMask = 0xf;
    ba.blendEnable = d.blend != Blend::None;
    ba.srcColorBlendFactor = d.blend == Blend::Alpha ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
    ba.dstColorBlendFactor = d.blend == Blend::Add ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    VkPipelineColorBlendStateCreateInfo bl{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    bl.attachmentCount = d.shadow ? 0 : 1;
    bl.pAttachments = &ba;
    VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dyn};
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ri.colorAttachmentCount = d.shadow ? 0 : 1;
    const VkFormat color = d.color ? d.color : m_hdr;
    ri.pColorAttachmentFormats = &color;
    ri.depthAttachmentFormat = d.depth ? kDepth : VK_FORMAT_UNDEFINED;

    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri};
    ci.stageCount = uint32_t(stages.size());
    ci.pStages = stages.data();
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &bl;
    ci.pDynamicState = &dy;
    ci.layout = m_layout;
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = vkCreateGraphicsPipelines(m_dev.device, VK_NULL_HANDLE, 1, &ci, nullptr, &p);
    for (auto& s : stages) vkDestroyShaderModule(m_dev.device, s.module, nullptr);
    vkCheck(r, "vkCreateGraphicsPipelines");
    return p;
}

void Renderer::createPipelines() {
    auto start = std::chrono::steady_clock::now();
    int ms = m_opt.msaa;
    VkFormatProperties small{}; // not every card can draw into it
    vkGetPhysicalDeviceFormatProperties(m_dev.gpu, kSmallHdr, &small);
    m_hdr = !m_opt.fine && small.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT ? kSmallHdr : kFineHdr;
    VkFormat out = m_dev.targetFormat();
    const std::pair<VkPipeline*, PipelineDesc> list[] = {
        {&m_shadowPipe, {.vert = "shadow.vert", .frag = nullptr, .input = Layout::Mesh, .depth = true, .depthWrite = true, .shadow = true}},
        {&m_pointShadowPipe, {.vert = "shadow_point.vert", .frag = nullptr, .input = Layout::Mesh, .depth = true, .depthWrite = true, .shadow = true}},
        {&m_aoPipe, {.vert = "fullscreen.vert", .frag = "ao.frag", .color = kSingle}},
        {&m_aoBlurPipe, {.vert = "fullscreen.vert", .frag = "ao_blur.frag", .color = kSingle}},
        {&m_meshPipes[Scenery], {.vert = "mesh.vert", .frag = "mesh.frag", .input = Layout::Mesh, .depth = true, .depthWrite = true, .samples = ms, .possible = kMaterials}},
        {&m_meshPipes[Cut], {.vert = "mesh.vert", .frag = "mesh.frag", .input = Layout::Mesh, .depth = true, .depthWrite = true, .samples = ms, .possible = MeshProp | kMaterials}},
        {&m_meshPipes[Any], {.vert = "mesh.vert", .frag = "mesh.frag", .input = Layout::Mesh, .depth = true, .depthWrite = true, .samples = ms}},
        {&m_meshPipes[TheGround], {.vert = "mesh.vert", .frag = "mesh.frag", .input = Layout::Mesh, .depth = true, .depthWrite = true, .samples = ms, .possible = 0, .always = MeshGround, .nearer = true}}, // it comes last, but what lies on it wins
        {&m_meshPipes[PlantsKind], {.vert = "mesh.vert", .frag = "mesh.frag", .input = Layout::Mesh, .depth = true, .depthWrite = false, .samples = ms, .possible = 0, .always = MeshPainted | MeshFoliage}}, // no depth, so that they get no outlines
        {&m_meshPipes[Below], {.vert = "mesh.vert", .frag = "mesh.frag", .input = Layout::Mesh, .depth = true, .depthWrite = true, .samples = ms, .possible = MeshPainted | MeshAbyss | MeshWater, .always = MeshBelow}}, // leaves nothing out, so the card can skip all of it that the ground covers
        {&m_skyPipe, {.vert = "fullscreen.vert", .frag = "sky.frag", .depth = true, .samples = ms}},
        {&m_outlinePipe, {.vert = "fullscreen.vert", .frag = "outline.frag", .depth = true, .blend = Blend::Premultiplied}},
        {&m_particlePipe, {.vert = "particle.vert", .frag = "particle.frag", .depth = true, .blend = Blend::Premultiplied}},
        {&m_fxPipe, {.vert = "fx.vert", .frag = "fx.frag", .input = Layout::Fx, .depth = true, .blend = Blend::Premultiplied}},
        {&m_downPipe, {.vert = "fullscreen.vert", .frag = "bloom_down.frag"}},
        {&m_upPipe, {.vert = "fullscreen.vert", .frag = "bloom_up.frag", .blend = Blend::Add}},
        {&m_postPipe, {.vert = "fullscreen.vert", .frag = "post.frag", .color = out}},
        {&m_uiPipe, {.vert = "ui.vert", .frag = "ui.frag", .input = Layout::Ui, .color = out, .blend = Blend::Alpha}},
    };
    std::vector<std::exception_ptr> errors(std::size(list));
    parallel(std::size(list), [&](size_t i) { // takes long when the driver does not know them yet
        try {
            *list[i].first = makePipeline(list[i].second);
        } catch (...) {
            errors[i] = std::current_exception();
        }
    });
    for (const std::exception_ptr& e : errors)
        if (e) std::rethrow_exception(e);
    pipelineTime = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
}
Renderer::Memory Renderer::memory() const {
    VmaTotalStatistics s{};
    vmaCalculateStatistics(m_dev.allocator, &s);
    return {s.total.statistics.allocationBytes, s.total.statistics.allocationCount, m_sets, m_dev.swapchains};
}
void Renderer::destroyPipelines() {
    for (VkPipeline* p : {&m_pointShadowPipe, &m_aoPipe, &m_aoBlurPipe, &m_shadowPipe, &m_meshPipes[0], &m_meshPipes[1], &m_meshPipes[2], &m_meshPipes[3], &m_meshPipes[4], &m_meshPipes[5], &m_skyPipe, &m_outlinePipe, &m_particlePipe, &m_fxPipe, &m_downPipe, &m_upPipe, &m_postPipe, &m_uiPipe}) {
        vkDestroyPipeline(m_dev.device, *p, nullptr);
        *p = VK_NULL_HANDLE;
    }
}

// ---------------------------------------------------------------- render targets

void Renderer::createShadowMap() {
    m_dev.destroy(m_shadow);
    uint32_t s = uint32_t(std::max(m_opt.shadowSize, 1));
    m_shadow = m_dev.createImage({s, s}, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    m_dev.destroy(m_lightShadow);
    uint32_t l = m_opt.lightShadows > 0 ? kLightShadowTile * 4 : 4;
    m_lightShadow = m_dev.createImage({l, l}, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    for (FrameData& f : m_frames) {
        for (auto [binding, view] : {std::pair{4u, m_shadow.view}, std::pair{8u, m_lightShadow.view}}) {
            VkDescriptorImageInfo ii{m_shadowSampler, view, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = f.set;
            w.dstBinding = binding;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            w.pImageInfo = &ii;
            vkUpdateDescriptorSets(m_dev.device, 1, &w, 0, nullptr);
        }
    }
}

void Renderer::createTargets(VkExtent2D window) {
    m_dev.waitIdle();
    destroyTargets();
    m_window = window;
    m_size = {std::max(16u, uint32_t(float(window.width) * m_opt.renderScale)), std::max(16u, uint32_t(float(window.height) * m_opt.renderScale))};
    if (m_opt.msaa > 1) {
        auto s = VkSampleCountFlagBits(m_opt.msaa);
        m_msColor = m_dev.createImage(m_size, m_hdr, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, s);
        m_msDepth = m_dev.createImage(m_size, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, s);
    }
    m_color = m_dev.createImage(m_size, m_hdr, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    m_depth = m_dev.createImage(m_size, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    m_colorSet = imageSet(m_color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_linear);
    m_depthSet = imageSet(m_depth.view, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL, m_nearest);
    VkExtent2D half{std::max(1u, m_size.width / 2), std::max(1u, m_size.height / 2)};
    for (auto [image, set] : {std::pair{&m_ao, &m_aoSet}, std::pair{&m_aoBlur, &m_aoBlurSet}}) {
        *image = m_dev.createImage(half, kSingle, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        *set = imageSet(image->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_linear);
    }
    for (int i = 0; i < kBloomLevels; ++i) {
        VkExtent2D e{std::max(1u, m_size.width >> (i + 1)), std::max(1u, m_size.height >> (i + 1))};
        m_bloom.push_back(m_dev.createImage(e, m_hdr, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
        m_bloomSets.push_back(imageSet(m_bloom.back().view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_linear));
    }
}
void Renderer::destroyTargets() {
    for (Image* i : {&m_msColor, &m_msDepth, &m_color, &m_depth, &m_ao, &m_aoBlur}) m_dev.destroy(*i);
    for (Image& i : m_bloom) m_dev.destroy(i);
    m_bloom.clear();
    for (VkDescriptorSet s : m_bloomSets) freeSet(s);
    m_bloomSets.clear();
    for (VkDescriptorSet* s : {&m_colorSet, &m_depthSet, &m_aoSet, &m_aoBlurSet}) {
        if (*s) freeSet(*s);
        *s = VK_NULL_HANDLE;
    }
}

void Renderer::setOptions(const GraphicsOptions& o) {
    m_dev.waitIdle();
    GraphicsOptions old = m_opt;
    m_opt = o;
    m_opt.msaa = std::clamp(m_opt.msaa, 1, m_maxMsaa);
    m_opt.renderScale = std::clamp(m_opt.renderScale, 0.5f, 1.f);
    m_dev.setVsync(m_opt.vsync);
    m_opt.lightShadows = std::clamp(m_opt.lightShadows, 0, kMaxLightShadows);
    if (m_opt.shadowSize != old.shadowSize || (m_opt.lightShadows > 0) != (old.lightShadows > 0)) createShadowMap();
    if (m_opt.msaa != old.msaa || m_opt.fine != old.fine) {
        destroyPipelines();
        createPipelines();
    }
    m_window = {}; // recreates the targets on the next frame
}

// ---------------------------------------------------------------- meshes and textures

uint32_t Renderer::addTexture(const ImageData& img) {
    if (auto it = m_textureById.find(img.id); it != m_textureById.end()) return it->second;
    if (m_textures.size() >= kFieldTexture) {
        logInfo("too many textures; using white");
        return 0;
    }
    m_textures.push_back(m_dev.createTexture(img.rgba.data(), uint32_t(img.w), uint32_t(img.h), true));
    return m_textureById[img.id] = uint32_t(m_textures.size() - 1);
}

static glm::vec4 outline(const std::vector<Vertex>& v) { // a ball around all of it
    if (v.empty()) return {};
    glm::vec3 lo = v[0].pos, hi = lo;
    for (const Vertex& x : v) lo = glm::min(lo, x.pos), hi = glm::max(hi, x.pos);
    glm::vec3 mid = (lo + hi) * 0.5f;
    float r = 0;
    for (const Vertex& x : v) r = std::max(r, glm::length(x.pos - mid));
    return {mid, r};
}

GpuModel Renderer::addModel(ModelData data) {
    GpuModel g;
    std::vector<uint32_t> tex;
    for (const auto& i : data.images) tex.push_back(addTexture(*i));
    data.images.clear();
    for (ModelPrimitive& p : data.primitives) {
        Prim r{uint32_t(m_indices.size()), uint32_t(p.indices.size()), int32_t(m_vertices.size()), p.image >= 0 ? tex[size_t(p.image)] : 0, p.baseColor, p.emissive, outline(p.vertices)};
        if (p.skinned) r.ball = {0, 1.2f, 0, 4.5f}; // in any pose, with staff and hat
        m_vertices.insert(m_vertices.end(), p.vertices.begin(), p.vertices.end());
        m_indices.insert(m_indices.end(), p.indices.begin(), p.indices.end());
        g.prims.push_back(uint32_t(m_prims.size()));
        m_prims.push_back(r);
        p.vertices = {};
        p.indices = {};
    }
    g.data = std::move(data);
    return g;
}

uint32_t Renderer::addMesh(const std::vector<Vertex>& v, const std::vector<uint32_t>& i, glm::vec3 color) {
    m_prims.push_back({uint32_t(m_indices.size()), uint32_t(i.size()), int32_t(m_vertices.size()), 0, glm::vec4(color, 1), glm::vec3(0), outline(v)});
    m_vertices.insert(m_vertices.end(), v.begin(), v.end());
    m_indices.insert(m_indices.end(), i.begin(), i.end());
    return uint32_t(m_prims.size() - 1);
}

struct MapOnCard {
    Buffer vertices, indices;
    Image ground, field;
    glm::vec2 half{1};
    std::vector<MapMeshes::Part> parts;
};

constexpr VkDeviceSize kPieceOfMap = 4 << 20;

std::function<std::shared_ptr<const MapOnCard>()> Renderer::addMap(const Picture& ground, const Picture& field, glm::vec2 half, const MapMeshes& m) {
    // Frames keep the map they show until they are finished, so the last owner can always destroy it at once
    std::shared_ptr<MapOnCard> c(new MapOnCard, [this](MapOnCard* c) {
        m_dev.destroy(c->vertices);
        m_dev.destroy(c->indices);
        m_dev.destroy(c->ground);
        m_dev.destroy(c->field);
        delete c;
    });
    c->half = half;
    c->parts = m.parts;
    // The card reads the data from buffers that are filled here. They are small, because the driver lets nobody draw while it makes or frees one
    struct Piece { Buffer buf; int what; VkDeviceSize to, size; };
    std::shared_ptr<std::vector<Piece>> pieces(new std::vector<Piece>, [this](std::vector<Piece>* v) {
        for (Piece& p : *v) m_dev.destroy(p.buf), std::this_thread::sleep_for(std::chrono::microseconds(200));
        delete v;
    });
    struct Source { const void* data; VkDeviceSize size, unit; }; // only whole units (rows of a picture) go into a piece
    const Source sources[4] = {{ground.rgba, VkDeviceSize(ground.w) * ground.h * 4, VkDeviceSize(ground.w) * 4}, {field.rgba, VkDeviceSize(field.w) * field.h * 4, VkDeviceSize(field.w) * 4},
                               {m.vertices.data(), m.vertices.size() * sizeof(Vertex), sizeof(Vertex)}, {m.indices.data(), m.indices.size() * sizeof(uint32_t), sizeof(uint32_t)}};
    for (int i = 0; i < 4; ++i) {
        const Source& from = sources[i];
        const VkDeviceSize most = std::max<VkDeviceSize>(kPieceOfMap / from.unit, 1) * from.unit;
        for (VkDeviceSize at = 0; at < from.size; at += most) {
            const VkDeviceSize n = std::min(most, from.size - at);
            pieces->push_back({m_dev.createBuffer(n, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, true), i, at, n});
            std::memcpy(pieces->back().buf.mapped, static_cast<const char*>(from.data) + at, n);
        }
    }
    const auto picture = [&](const Picture& p, VkFormat f) { return m_dev.createImage({uint32_t(p.w), uint32_t(p.h)}, f, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT); };
    c->ground = picture(ground, VK_FORMAT_R8G8B8A8_SRGB);
    c->field = picture(field, VK_FORMAT_R8G8B8A8_UNORM);
    if (!m.vertices.empty()) {
        c->vertices = m_dev.createBuffer(sources[2].size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
        c->indices = m_dev.createBuffer(sources[3].size, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
    }
    return [this, c, pieces]() -> std::shared_ptr<const MapOnCard> {
        m_dev.immediate([&](VkCommandBuffer cb) {
            for (Image* i : {&c->ground, &c->field}) transition(cb, i->handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            for (const Piece& p : *pieces)
                if (p.what < 2) {
                    const Image& i = p.what ? c->field : c->ground;
                    const uint32_t row = i.extent.width * 4;
                    VkBufferImageCopy r{};
                    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    r.imageOffset = {0, int32_t(p.to / row), 0};
                    r.imageExtent = {i.extent.width, uint32_t(p.size / row), 1};
                    vkCmdCopyBufferToImage(cb, p.buf.handle, i.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
                } else {
                    const VkBufferCopy r{0, p.to, p.size};
                    vkCmdCopyBuffer(cb, p.buf.handle, (p.what == 2 ? c->vertices : c->indices).handle, 1, &r);
                }
            for (Image* i : {&c->ground, &c->field}) transition(cb, i->handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        });
        return c;
    };
}

void Renderer::uploadMeshes() {
    m_vertexBuffer = m_dev.createFilled(m_vertices.data(), m_vertices.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    m_indexBuffer = m_dev.createFilled(m_indices.data(), m_indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);

    std::vector<VkDescriptorImageInfo> infos;
    for (Image& t : m_textures) infos.push_back({m_linear, t.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
    for (FrameData& f : m_frames) {
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = f.set;
        w.dstBinding = 3;
        w.descriptorCount = uint32_t(infos.size());
        w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w.pImageInfo = infos.data();
        vkUpdateDescriptorSets(m_dev.device, 1, &w, 0, nullptr);
    }
    logInfo("{} meshes, {} vertices, {} textures", m_prims.size(), m_vertices.size(), m_textures.size());
    m_vertices = {};
    m_indices = {};
}

// Copies per-frame data, growing the buffer if needed. binding >= 0 also updates the scene descriptor set.
// Safe because beginFrame() has already waited for the last use of this frame's buffers.
void Renderer::write(Growable& g, const void* data, VkDeviceSize size, int binding) {
    VkDeviceSize need = std::max<VkDeviceSize>(size, 256);
    if (g.buf.size < need) {
        m_dev.destroy(g.buf);
        g.buf = m_dev.createBuffer(need * 3 / 2, g.usage, true);
        if (binding >= 0) {
            VkDescriptorBufferInfo bi{g.buf.handle, 0, VK_WHOLE_SIZE};
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = m_frames[m_dev.frameIndex()].set;
            w.dstBinding = uint32_t(binding);
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            w.pBufferInfo = &bi;
            vkUpdateDescriptorSets(m_dev.device, 1, &w, 0, nullptr);
        }
    }
    if (size) std::memcpy(g.buf.mapped, data, size);
}

// ---------------------------------------------------------------- frame

static void setViewport(VkCommandBuffer c, VkExtent2D e) {
    VkViewport v{0, 0, float(e.width), float(e.height), 0, 1};
    VkRect2D s{{0, 0}, e};
    vkCmdSetViewport(c, 0, 1, &v);
    vkCmdSetScissor(c, 0, 1, &s);
}

static VkRenderingAttachmentInfo attachment(VkImageView view, VkImageLayout layout, VkAttachmentLoadOp load, VkAttachmentStoreOp store) {
    VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    a.imageView = view;
    a.imageLayout = layout;
    a.loadOp = load;
    a.storeOp = store;
    return a;
}

void Renderer::fullscreen(VkCommandBuffer c, VkPipeline p, VkImageView target, VkExtent2D size, VkDescriptorSet a, VkDescriptorSet b, const void* push, uint32_t pushSize, bool load) {
    auto att = attachment(target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE);
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = size;
    ri.layerCount = ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;
    vkCmdBeginRendering(c, &ri);
    setViewport(c, size);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 1, &a, 0, nullptr);
    if (b) vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 2, 1, &b, 0, nullptr);
    if (push) vkCmdPushConstants(c, m_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, pushSize, push);
    vkCmdDraw(c, 3, 1, 0, 0);
    vkCmdEndRendering(c);
}

void Renderer::stamp(VkCommandBuffer c, Pass p) {
    vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_queries, uint32_t(m_dev.frameIndex() * (kPassCount + 1) + int(p) + 1));
}

// The fence of this frame slot has been waited for, so its previous numbers are ready.
void Renderer::readTimes() {
    FrameData& f = m_frames[m_dev.frameIndex()];
    if (!f.timed) return;
    std::array<uint64_t, kPassCount + 1> t{};
    if (vkGetQueryPoolResults(m_dev.device, m_queries, uint32_t(m_dev.frameIndex() * (kPassCount + 1)), kPassCount + 1, sizeof t, t.data(), 8, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    float ms = m_dev.props.limits.timestampPeriod * 1e-6f;
    for (size_t i = 0; i < size_t(kPassCount); ++i) m_times.gpu[i] = float(t[i + 1] - t[i]) * ms;
    m_times.gpuTotal = float(t.back() - t.front()) * ms;
}

// Keeps the lights that matter most. Those with a shadow come first, so that light i uses shadow slot i.
Renderer::LightView Renderer::chooseLights(const SceneFrame& s) const {
    LightView v;
    auto weight = [&](const PointLight& l) {
        float d = glm::length(l.pos - s.focus);
        return l.importance * std::max(l.color.r, std::max(l.color.g, l.color.b)) * l.radius / (6 + d);
    };
    v.chosen = s.lights;
    auto better = [&](const PointLight& a, const PointLight& b) { return weight(a) > weight(b); };
    std::sort(v.chosen.begin(), v.chosen.end(), better);
    if (v.chosen.size() > size_t(kMaxLights)) v.chosen.resize(size_t(kMaxLights));
    int slots = std::min(m_opt.lightShadows, kMaxLightShadows);
    for (size_t i = 0; i < v.chosen.size() && v.shadowed < slots; ++i) // sorted, so the best ones get the slots
        if (v.chosen[i].shadow) std::swap(v.chosen[i], v.chosen[size_t(v.shadowed++)]);
    return v;
}

bool Renderer::render(const SceneFrame& s, ImDrawData* ui, VkExtent2D windowSize) {
    if (!m_dev.beginFrame(windowSize)) return false;
    VkCommandBuffer c = m_dev.cmd();
    auto cpuStart = std::chrono::steady_clock::now();
    readTimes();
    FrameData& f = m_frames[m_dev.frameIndex()];
    VkExtent2D ext = m_dev.extent();
    if (ext.width != m_window.width || ext.height != m_window.height) createTargets(ext);
    if (f.map != s.map) { // this frame's last use of the old one is over
        f.map = s.map;
        if (f.map) {
            const VkDescriptorImageInfo ii[2] = {{m_linear, f.map->field.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, {m_linear, f.map->ground.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
            VkWriteDescriptorSet d{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            d.dstSet = f.set;
            d.dstBinding = 3;
            d.dstArrayElement = kFieldTexture; // and the ground after it
            d.descriptorCount = 2;
            d.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            d.pImageInfo = ii;
            vkUpdateDescriptorSets(m_dev.device, 1, &d, 0, nullptr);
        }
    }
    auto prim = [&](uint32_t id) { // of the models, then of the map
        if (id < m_prims.size()) return m_prims[id];
        const MapMeshes::Part& p = f.map->parts[id - m_prims.size()];
        return Prim{p.first, p.count, p.offset, 0, glm::vec4(1), glm::vec3(0)};
    };

    // Light camera: a box around the focus, moved in whole texels so shadows do not shimmer
    glm::vec3 sun = glm::normalize(s.sunDir);
    const float range = s.shadowRange;
    glm::mat4 lightView = glm::lookAt(-sun * 60.f, glm::vec3(0), std::abs(sun.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0));
    glm::vec3 center = glm::vec3(lightView * glm::vec4(s.focus, 1));
    float texel = 2 * range / float(std::max(1, m_opt.shadowSize));
    center.x = std::floor(center.x / texel) * texel;
    center.y = std::floor(center.y / texel) * texel;
    glm::mat4 lightProj = glm::ortho(center.x - range, center.x + range, center.y - range, center.y + range, -center.z - 60.f, -center.z + 60.f);

    glm::mat4 proj = s.proj;
    proj[1][1] *= -1; // Vulkan's y axis points down
    SceneUniform u{};
    u.viewProj = proj * s.view;
    u.lightViewProj = lightProj * lightView;
    u.invViewProj = glm::inverse(u.viewProj);
    u.camPos = glm::vec4(s.eye, 1);
    u.camRight = {s.view[0][0], s.view[1][0], s.view[2][0], 0};
    u.camUp = {s.view[0][1], s.view[1][1], s.view[2][1], s.fadeFrom};
    u.sunDir = glm::vec4(sun, s.sightFrom.x);
    u.sunColor = glm::vec4(s.sunColor, s.sightFrom.y);
    u.ambient = glm::vec4(s.ambient, 0);
    u.skyTop = glm::vec4(s.skyTop, s.sight);
    u.skyBottom = glm::vec4(s.skyBottom, 0);
    u.params = {s.time, s.nearZ, s.farZ, m_opt.outlines ? 0.85f : 0.f};
    u.viewport = {float(m_size.width), float(m_size.height), 1.f / float(m_size.width), 1.f / float(m_size.height)};
    u.safeZone = {s.safeRadius, 0, s.safeCenter.x, s.safeCenter.y};
    u.fog = s.fog;
    u.fog2 = s.fog2;
    u.character = s.character;
    for (size_t i = 0; i < std::min(s.peeks.size(), size_t(kMaxPeeks)); ++i) u.peek[i] = glm::vec4(s.peeks[i].pos, s.peeks[i].radius);
    u.safeZone.y = float(std::min(s.peeks.size(), size_t(kMaxPeeks)));
    for (size_t i = 0, n = 0; i < s.bodies.size() && n < size_t(kMaxBodies); ++i) {
        const glm::vec4 p = u.viewProj * glm::vec4(s.bodies[i].pos, 1);
        if (p.w < s.nearZ || std::abs(p.x) > p.w * 1.3f || std::abs(p.y) > p.w * 1.3f) continue;
        const float metre = std::abs(s.proj[1][1]) * 0.5f * u.viewport.y / p.w * s.bodies[i].radius;
        u.bodies[n++] = {(p.x / p.w * 0.5f + 0.5f) * u.viewport.x, (p.y / p.w * 0.5f + 0.5f) * u.viewport.y, 0.66f * metre, 1.05f * metre};
    }
    u.ground = {f.map ? f.map->half : glm::vec2(1), s.lava, float(std::min(s.movers.size(), size_t(kMaxMovers)))};
    for (size_t i = 0; i < std::min(s.movers.size(), size_t(kMaxMovers)); ++i) u.movers[i] = glm::vec4(s.movers[i].pos, s.movers[i].radius);
    for (size_t i = 0; i < std::min(s.ripples.size(), size_t(kMaxRipples)); ++i) u.ripples[i] = s.ripples[i];
    LightView lv = chooseLights(s);
    u.grid = {kTilesX, kTilesY, float(lv.chosen.size()), 0};
    std::memcpy(f.scene.mapped, &u, sizeof u);

    // Which lights reach which part of the screen
    if (m_tileProj != proj) { // the way from the eye through each tile
        m_tileProj = proj;
        m_tileWays.clear();
        m_tileSize = 0;
        const glm::mat4 back = glm::inverse(proj);
        auto way = [&](float x, float y) {
            glm::vec4 p = back * glm::vec4(x / kTilesX * 2 - 1, y / kTilesY * 2 - 1, 0.5f, 1);
            return glm::normalize(glm::vec3(p) / p.w);
        };
        for (int y = 0; y < kTilesY; ++y)
            for (int x = 0; x < kTilesX; ++x) {
                m_tileWays.push_back(way(float(x) + 0.5f, float(y) + 0.5f));
                for (int k = 0; k < 4; ++k) m_tileSize = std::max(m_tileSize, glm::length(m_tileWays.back() - way(float(x + (k & 1)), float(y + (k >> 1)))) * 1.01f + 1e-3f);
            }
    }
    std::vector<GpuLight> lights;
    std::vector<uint64_t> tiles(size_t(kTilesX) * kTilesY);
    for (size_t i = 0; i < lv.chosen.size(); ++i) {
        const PointLight& l = lv.chosen[i];
        lights.push_back({glm::vec4(l.pos, l.radius), glm::vec4(l.color, int(i) < lv.shadowed ? float(i) : -1.f)});
        glm::vec3 c = glm::vec3(s.view * glm::vec4(l.pos, 1));
        int x0 = 0, x1 = kTilesX - 1, y0 = 0, y1 = kTilesY - 1;
        if (-c.z - l.radius > s.nearZ) { // bounds of the sphere's box; otherwise the light surrounds the camera
            glm::vec2 lo(1e9f), hi(-1e9f);
            for (int k = 0; k < 8; ++k) {
                glm::vec4 p = proj * glm::vec4(c + glm::vec3(k & 1 ? 1 : -1, k & 2 ? 1 : -1, k & 4 ? 1 : -1) * l.radius, 1);
                glm::vec2 q = glm::vec2(p) / p.w * 0.5f + 0.5f;
                lo = glm::min(lo, q);
                hi = glm::max(hi, q);
            }
            x0 = std::max(0, int(std::floor(lo.x * kTilesX)));
            x1 = std::min(kTilesX - 1, int(std::floor(hi.x * kTilesX)));
            y0 = std::max(0, int(std::floor(lo.y * kTilesY)));
            y1 = std::min(kTilesY - 1, int(std::floor(hi.y * kTilesY)));
        }
        // Only a circle of it is lit, with room for the size of a tile
        float dist = glm::length(c), least = -2; // cosine of the angle to the middle of the light
        if (dist > l.radius * 1.001f) least = std::cos(std::min(3.14f, std::asin(l.radius / dist) + m_tileSize));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (size_t t = size_t(y) * kTilesX + size_t(x); glm::dot(m_tileWays[t], c) >= least * dist) tiles[t] |= uint64_t(1) << i;
    }
    write(f.lights, lights.data(), lights.size() * sizeof(GpuLight), 6);
    write(f.tiles, tiles.data(), tiles.size() * 8, 7);

    // Group instances of the same mesh; shadow casters first inside each group
    m_sorted.clear();
    for (size_t i = 0; i < s.meshes.size(); ++i) {
        // The ground comes after what stands on it, and then what lies below its holes: hidden pixels are not computed that way.
        // Plants are last because they leave no depth. They were sorted from north to south when they were made, the camera never turns
        const MeshInstance& m = s.meshes[i];
        uint64_t rank = m.flags & MeshFoliage ? 3 : m.flags & (MeshBelow | MeshPainted) ? 2 : m.flags & MeshGround ? 1 : 0;
        m_sorted.push_back({rank << 40 | uint64_t(m.prim) << 1 | uint64_t(!m.shadow), uint32_t(i)});
    }
    std::sort(m_sorted.begin(), m_sorted.end());
    // Everything is left out that cannot be seen by whoever looks: the camera, the moon, each direction of a spell light
    const ViewSides view(s.proj * s.view), moon(u.lightViewProj);
    const glm::vec3 fall = sun / std::max(0.2f, -sun.y); // the way of a shadow, for each unit of height
    constexpr float kLowest = -8;                        // of anything a shadow can fall on
    std::vector<GpuInstance> gpu;
    gpu.reserve(m_sorted.size() * 3);
    std::vector<Batch> seen, moonlit;
    std::array<std::array<std::vector<Batch>, 4>, kMaxLightShadows> spellLit;
    static const glm::vec3 dirs[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    std::array<std::array<glm::mat4, 4>, kMaxLightShadows> faces;
    std::array<std::array<ViewSides, 4>, kMaxLightShadows> faceSides;
    for (size_t i = 0; i < size_t(lv.shadowed); ++i)
        for (size_t k = 0; k < 4; ++k) {
            const PointLight& l = lv.chosen[i]; // same numbers as spellShadow() in mesh.frag
            faces[i][k] = glm::perspective(glm::radians(90.f), 1.f, 0.2f, l.radius) * glm::lookAt(l.pos, l.pos + dirs[k], {0, 1, 0});
            faceSides[i][k] = ViewSides(faces[i][k]);
        }
    auto inTheWay = [&](glm::vec3 at, float r) { // of the view to a hidden wizard, see mesh.frag
        for (size_t i = 0; i < std::min(s.peeks.size(), size_t(kMaxPeeks)); ++i) {
            glm::vec3 to = s.peeks[i].pos - s.eye, d = at - s.eye;
            float len = std::max(glm::length(to), 1e-3f), along = glm::clamp(glm::dot(d, to) / len, 0.f, len);
            if (glm::length(d - to / len * along) < s.peeks[i].radius * 1.1f + r) return true;
        }
        return false;
    };
    std::vector<GpuInstance> group;
    std::vector<glm::vec4> balls;
    std::vector<uint32_t> near_;
    for (size_t from = 0, to; from < m_sorted.size(); from = to) { // one mesh after the other
        const uint32_t id = s.meshes[m_sorted[from].second].prim;
        const Prim p = prim(id);
        group.clear();
        balls.clear();
        uint32_t casters = 0; // they come first
        for (to = from; to < m_sorted.size() && s.meshes[m_sorted[to].second].prim == id; ++to) {
            const MeshInstance& m = s.meshes[m_sorted[to].second];
            glm::vec4 tint = m.tint;
            if (!(m.flags & (MeshRecolor | MeshGround | MeshAbyss)) && p.texture == 0) tint = m.tint.a > 0 ? glm::vec4(glm::vec3(p.color) * glm::mix(glm::vec3(1), glm::vec3(m.tint), m.tint.a), 1) : glm::vec4(glm::vec3(p.color), 1);
            group.push_back({m.model, tint, glm::vec4(m.glow + (m.flags & MeshGround ? glm::vec3(0) : p.emissive), 0), {p.texture, m.firstJoint, m.flags, std::bit_cast<uint32_t>(m.param)}});
            float size = std::sqrt(std::max({glm::dot(m.model[0], m.model[0]), glm::dot(m.model[1], m.model[1]), glm::dot(m.model[2], m.model[2])}));
            balls.push_back({glm::vec3(m.model * glm::vec4(glm::vec3(p.ball), 1)), p.ball.w * size + (m.flags & MeshFoliage ? 1.5f : 0.f)}); // plants bend
            casters += m.shadow;
        }
        for (size_t k = 0; k < group.size(); ++k) {
            glm::vec3 at(balls[k]);
            if (!view.sees(at, balls[k].w)) continue;
            const uint32_t flags = group[k].misc.z;
            int kind = flags & MeshFoliage ? PlantsKind : flags & MeshGround ? TheGround : flags & MeshBelow ? Below : flags & ~(MeshProp | kMaterials) ? Any : flags & MeshProp && inTheWay(at, balls[k].w) ? Cut : Scenery;
            if (seen.empty() || seen.back().prim != id || seen.back().kind != kind) seen.push_back({id, uint32_t(gpu.size()), 0, kind});
            ++seen.back().count;
            gpu.push_back(group[k]);
        }
        auto first = uint32_t(gpu.size());
        for (size_t k = 0; k < casters && m_opt.shadowSize > 0; ++k) {
            glm::vec3 at(balls[k]);
            float r = balls[k].w;
            if (moon.sees(at, r) && view.sees(at, at + fall * std::max(0.f, at.y - kLowest), r * 1.5f)) gpu.push_back(group[k]);
        }
        if (uint32_t count = uint32_t(gpu.size()) - first) moonlit.push_back({id, first, count});
        for (size_t i = 0; casters && i < size_t(lv.shadowed); ++i) {
            const PointLight& l = lv.chosen[i];
            near_.clear(); // to this light
            for (uint32_t k = 0; k < casters; ++k) {
                float d = glm::length(glm::vec3(group[k].model[3]) - l.pos);
                if (d < l.radius + 2.5f && d > 0.8f && glm::length(glm::vec3(balls[k]) - l.pos) < l.radius * 1.5f + balls[k].w) near_.push_back(k);
            }
            for (size_t f = 0; !near_.empty() && f < 4; ++f) {
                auto first = uint32_t(gpu.size());
                for (uint32_t k : near_)
                    if (faceSides[i][f].sees(glm::vec3(balls[k]), balls[k].w)) gpu.push_back(group[k]);
                if (uint32_t count = uint32_t(gpu.size()) - first) spellLit[i][f].push_back({id, first, count});
            }
        }
    }
    m_times.lights = int(lv.chosen.size());
    m_times.shadowed = lv.shadowed;
    m_times.meshes = int(m_sorted.size());
    m_times.particles = int(s.particles.size());
    write(f.instances, gpu.data(), gpu.size() * sizeof(GpuInstance), 1);
    write(f.joints, s.joints.data(), s.joints.size() * sizeof(glm::mat4), 2);
    write(f.particles, s.particles.data(), s.particles.size() * sizeof(ParticleInstance), 5);
    write(f.fx, s.fx.data(), s.fx.size() * sizeof(FxVertex), -1);
    if (ui) updateUiTextures(ui);

    uint32_t firstQuery = uint32_t(m_dev.frameIndex() * (kPassCount + 1));
    vkCmdResetQueryPool(c, m_queries, firstQuery, kPassCount + 1);
    vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_queries, firstQuery);
    f.timed = true;

    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 0, 1, &f.set, 0, nullptr);
    auto drawMeshes = [&](const std::vector<Batch>& list, const VkPipeline* pipes = nullptr) { // pipes: one for each kind
        VkDeviceSize zero = 0;
        VkBuffer bound = VK_NULL_HANDLE;
        int kind = -1;
        for (const Batch& b : list) {
            if (pipes && b.kind != kind) vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes[kind = b.kind]);
            const bool ofMap = b.prim >= m_prims.size();
            if (VkBuffer v = ofMap ? f.map->vertices.handle : m_vertexBuffer.handle; v != bound) {
                vkCmdBindVertexBuffers(c, 0, 1, &v, &zero);
                vkCmdBindIndexBuffer(c, ofMap ? f.map->indices.handle : m_indexBuffer.handle, 0, VK_INDEX_TYPE_UINT32);
                bound = v;
            }
            const Prim p = prim(b.prim);
            vkCmdDrawIndexed(c, p.indexCount, b.count, p.firstIndex, p.vertexOffset, b.first);
        }
    };

    // 1. Shadow map
    transition(c, m_shadow.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    {
        auto d = attachment(m_shadow.view, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE);
        d.clearValue.depthStencil.depth = 1;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea.extent = m_shadow.extent;
        ri.layerCount = 1;
        ri.pDepthAttachment = &d;
        vkCmdBeginRendering(c, &ri);
        if (m_opt.shadowSize > 0) {
            setViewport(c, m_shadow.extent);
            vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipe);
            drawMeshes(moonlit);
        }
        vkCmdEndRendering(c);
    }
    transition(c, m_shadow.handle, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);

    stamp(c, Pass::SunShadow);

    // Shadows of the strongest spell lights: four directions each, all in one image
    transition(c, m_lightShadow.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    if (m_opt.lightShadows > 0) {
        auto d = attachment(m_lightShadow.view, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE);
        d.clearValue.depthStencil.depth = 1;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea.extent = m_lightShadow.extent;
        ri.layerCount = 1;
        ri.pDepthAttachment = &d;
        vkCmdBeginRendering(c, &ri);
        vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pointShadowPipe);
        for (int i = 0; i < lv.shadowed; ++i) {
            for (int k = 0; k < 4; ++k) {
                VkViewport vp{float(k) * kLightShadowTile, float(i) * kLightShadowTile, float(kLightShadowTile), float(kLightShadowTile), 0, 1};
                VkRect2D sc{{k * int32_t(kLightShadowTile), i * int32_t(kLightShadowTile)}, {kLightShadowTile, kLightShadowTile}};
                vkCmdSetViewport(c, 0, 1, &vp);
                vkCmdSetScissor(c, 0, 1, &sc);
                vkCmdPushConstants(c, m_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(glm::mat4), &faces[size_t(i)][size_t(k)]);
                drawMeshes(spellLit[size_t(i)][size_t(k)]);
            }
        }
        vkCmdEndRendering(c);
    }
    transition(c, m_lightShadow.handle, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    stamp(c, Pass::LightShadows);

    // 2. Opaque scene
    bool ms = m_opt.msaa > 1;
    transition(c, m_color.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    transition(c, m_depth.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    if (ms) {
        transition(c, m_msColor.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        transition(c, m_msDepth.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    {
        VkAttachmentStoreOp store = ms ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
        auto col = attachment(ms ? m_msColor.view : m_color.view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_DONT_CARE, store);
        auto dep = attachment(ms ? m_msDepth.view : m_depth.view, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_CLEAR, store);
        dep.clearValue.depthStencil.depth = 1;
        if (ms) {
            col.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            col.resolveImageView = m_color.view;
            col.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            dep.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
            dep.resolveImageView = m_depth.view;
            dep.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        }
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea.extent = m_size;
        ri.layerCount = ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &col;
        ri.pDepthAttachment = &dep;
        vkCmdBeginRendering(c, &ri);
        setViewport(c, m_size);
        drawMeshes(seen, m_meshPipes);
        vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyPipe); // drawn at the far plane, behind everything
        vkCmdDraw(c, 3, 1, 0, 0);
        vkCmdEndRendering(c);
    }

    // 3. Outlines and see-through effects; reads the depth it also tests against
    transition(c, m_color.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    transition(c, m_depth.handle, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    stamp(c, Pass::Scene);
    for (Image* i : {&m_ao, &m_aoBlur}) {
        transition(c, i->handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if (m_opt.ao) fullscreen(c, i == &m_ao ? m_aoPipe : m_aoBlurPipe, i->view, i->extent, i == &m_ao ? m_depthSet : m_aoSet, VK_NULL_HANDLE, nullptr, 0, false);
        transition(c, i->handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    stamp(c, Pass::Ao);
    {
        auto col = attachment(m_color.view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE);
        auto dep = attachment(m_depth.view, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_NONE);
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea.extent = m_size;
        ri.layerCount = ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &col;
        ri.pDepthAttachment = &dep;
        vkCmdBeginRendering(c, &ri);
        setViewport(c, m_size);
        vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 1, &m_depthSet, 0, nullptr); // soft edges of effects read it too
        if (m_opt.outlines || m_opt.ao) {
            vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_outlinePipe);
            vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 2, 1, &m_aoBlurSet, 0, nullptr);
            float ao = m_opt.ao ? s.aoStrength : 0;
            vkCmdPushConstants(c, m_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &ao);
            // The fullscreen triangle sits on the far plane; a zero-depth viewport puts it in front of everything.
            VkViewport front{0, 0, float(m_size.width), float(m_size.height), 0, 0};
            vkCmdSetViewport(c, 0, 1, &front);
            vkCmdDraw(c, 3, 1, 0, 0);
            setViewport(c, m_size);
        }
        if (!s.fx.empty()) {
            vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_fxPipe);
            VkDeviceSize zero = 0;
            vkCmdBindVertexBuffers(c, 0, 1, &f.fx.buf.handle, &zero);
            vkCmdDraw(c, uint32_t(s.fx.size()), 1, 0, 0);
        }
        if (!s.particles.empty()) {
            vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_particlePipe);
            vkCmdDraw(c, uint32_t(s.particles.size()) * 6, 1, 0, 0);
        }
        vkCmdEndRendering(c);
    }
    transition(c, m_color.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    stamp(c, Pass::Effects);

    // 4. Bloom: shrink, then blur back up
    for (int i = 0; i < kBloomLevels; ++i) {
        Image& b = m_bloom[size_t(i)];
        transition(c, b.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        float threshold = i == 0 ? s.bloomThreshold : 0.f;
        if (m_opt.bloom || i == 0) fullscreen(c, m_downPipe, b.view, b.extent, i == 0 ? m_colorSet : m_bloomSets[size_t(i - 1)], VK_NULL_HANDLE, &threshold, 4, false);
        transition(c, b.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (!m_opt.bloom) break;
    }
    for (int i = kBloomLevels - 2; m_opt.bloom && i >= 0; --i) {
        Image& b = m_bloom[size_t(i)];
        transition(c, b.handle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        fullscreen(c, m_upPipe, b.view, b.extent, m_bloomSets[size_t(i + 1)], VK_NULL_HANDLE, nullptr, 0, true);
        transition(c, b.handle, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }

    stamp(c, Pass::Bloom);

    // 5. Tone mapping and UI into the window
    transition(c, m_dev.targetImage(), VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    glm::vec4 post[8] = {{s.exposure, m_opt.bloom ? s.bloom * m_opt.bloomAmount : 0.f, s.saturation, s.fade}, {s.lift, s.contrast}, {s.gain, s.vignette}, {1 / std::clamp(m_opt.brightness, 0.5f, 2.f), float(ext.width) / float(ext.height), 0, 0}};
    int warps = 0;
    for (const SceneFrame::Warp& w : s.warps) {
        glm::vec4 p = proj * s.view * glm::vec4(w.pos, 1);
        if (warps == 4 || p.w < s.nearZ) continue;
        post[4 + warps++] = {p.x / p.w * 0.5f + 0.5f, p.y / p.w * 0.5f + 0.5f, w.radius * std::abs(proj[1][1]) / p.w * 0.5f, w.strength};
    }
    fullscreen(c, m_postPipe, m_dev.targetView(), ext, m_colorSet, m_bloomSets[0], post, sizeof post, false);
    if (ui) {
        transition(c, m_dev.targetImage(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        drawUi(c, ui);
    }
    stamp(c, Pass::Post);
    m_times.cpuRecord = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - cpuStart).count();
    m_dev.endFrame();
    return true;
}

// ---------------------------------------------------------------- Dear ImGui

void Renderer::updateUiTextures(ImDrawData* ui) {
    if (!ui->Textures) return;
    for (ImTextureData* t : *ui->Textures) {
        if (t->Status == ImTextureStatus_WantDestroy && t->UnusedFrames > 0) {
            if (auto it = m_uiTextures.find(uint64_t(t->TexID)); it != m_uiTextures.end()) {
                UiTexture old = it->second;
                m_uiTextures.erase(it);
                m_dev.later([this, old]() mutable {
                    freeSet(old.set);
                    m_dev.destroy(old.image);
                });
            }
            t->SetTexID(ImTextureID_Invalid);
            t->SetStatus(ImTextureStatus_Destroyed);
            continue;
        }
        if (t->Status != ImTextureStatus_WantCreate && t->Status != ImTextureStatus_WantUpdates) continue;
        VkCommandBuffer c = m_dev.cmd();
        VkExtent2D size{uint32_t(t->Width), uint32_t(t->Height)};
        VkImageLayout from = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        if (t->Status == ImTextureStatus_WantCreate) {
            UiTexture n;
            n.image = m_dev.createImage(size, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
            n.set = imageSet(n.image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m_linear);
            t->SetTexID(ImTextureID(m_nextUiTexture));
            m_uiTextures[m_nextUiTexture++] = n;
            from = VK_IMAGE_LAYOUT_UNDEFINED;
        }
        const UiTexture& dst = m_uiTextures.at(uint64_t(t->TexID));
        // New glyphs are rare, so simply send the whole atlas again.
        Buffer staging = m_dev.createBuffer(VkDeviceSize(size.width) * size.height * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        auto* out = static_cast<unsigned char*>(staging.mapped);
        size_t count = size_t(size.width) * size.height;
        if (t->BytesPerPixel == 4) std::memcpy(out, t->GetPixels(), count * 4);
        else
            for (size_t i = 0; i < count; ++i) {
                out[i * 4] = out[i * 4 + 1] = out[i * 4 + 2] = 255;
                out[i * 4 + 3] = static_cast<unsigned char*>(t->GetPixels())[i];
            }
        transition(c, dst.image.handle, from, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy r{};
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        r.imageExtent = {size.width, size.height, 1};
        vkCmdCopyBufferToImage(c, staging.handle, dst.image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        transition(c, dst.image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        m_dev.later([this, staging]() mutable { m_dev.destroy(staging); });
        t->SetStatus(ImTextureStatus_OK);
    }
}

void Renderer::drawUi(VkCommandBuffer c, ImDrawData* ui) {
    static_assert(sizeof(ImDrawIdx) == 2);
    if (ui->TotalVtxCount == 0) return;
    FrameData& f = m_frames[m_dev.frameIndex()];
    std::vector<ImDrawVert> v;
    std::vector<ImDrawIdx> i;
    v.reserve(size_t(ui->TotalVtxCount));
    i.reserve(size_t(ui->TotalIdxCount));
    for (const ImDrawList* l : ui->CmdLists) {
        v.insert(v.end(), l->VtxBuffer.begin(), l->VtxBuffer.end());
        i.insert(i.end(), l->IdxBuffer.begin(), l->IdxBuffer.end());
    }
    write(f.uiVertices, v.data(), v.size() * sizeof(ImDrawVert), -1);
    write(f.uiIndices, i.data(), i.size() * sizeof(ImDrawIdx), -1);

    VkExtent2D ext = m_dev.extent();
    auto att = attachment(m_dev.targetView(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE);
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = ext;
    ri.layerCount = ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;
    vkCmdBeginRendering(c, &ri);
    setViewport(c, ext);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_uiPipe);
    VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(c, 0, 1, &f.uiVertices.buf.handle, &zero);
    vkCmdBindIndexBuffer(c, f.uiIndices.buf.handle, 0, VK_INDEX_TYPE_UINT16);
    float push[4] = {2 / ui->DisplaySize.x, 2 / ui->DisplaySize.y, -1, -1};
    vkCmdPushConstants(c, m_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
    int32_t baseV = 0;
    uint32_t baseI = 0;
    for (const ImDrawList* l : ui->CmdLists) {
        for (const ImDrawCmd& cmd : l->CmdBuffer) {
            if (cmd.UserCallback) continue;
            float x0 = std::max(cmd.ClipRect.x, 0.f), y0 = std::max(cmd.ClipRect.y, 0.f);
            float x1 = std::min(cmd.ClipRect.z, float(ext.width)), y1 = std::min(cmd.ClipRect.w, float(ext.height));
            auto it = m_uiTextures.find(uint64_t(cmd.GetTexID()));
            if (x1 <= x0 || y1 <= y0 || it == m_uiTextures.end()) continue;
            VkRect2D sc{{int32_t(x0), int32_t(y0)}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
            vkCmdSetScissor(c, 0, 1, &sc);
            vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout, 1, 1, &it->second.set, 0, nullptr);
            vkCmdDrawIndexed(c, cmd.ElemCount, 1, baseI + cmd.IdxOffset, baseV + int32_t(cmd.VtxOffset), 0);
        }
        baseV += l->VtxBuffer.Size;
        baseI += uint32_t(l->IdxBuffer.Size);
    }
    vkCmdEndRendering(c);
}

} // namespace wz
