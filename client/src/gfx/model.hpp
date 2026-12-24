// glTF loading and skeletal animation (CPU side).
#pragma once
#include <filesystem>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <vector>

namespace wz {

struct Vertex {
    glm::vec3 pos, normal;
    glm::vec2 uv;
    glm::u8vec4 joints{0};
    glm::u8vec4 weights{0}; // 0..255
};

struct Trs {
    glm::vec3 t{0};
    glm::quat r{1, 0, 0, 0};
    glm::vec3 s{1};
    glm::mat4 matrix() const;
};

struct ModelNode {
    std::string name;
    int parent = -1;
    Trs rest;
};
enum class Part { Original, Cloth, ClothDark, Trim, Leather, Wood, Crystal }; // what our own wizard parts are made of
struct ModelPrimitive {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    int node = 0;
    bool skinned = false;
    Part part = Part::Original;
    uint8_t looks = 255;       // wizard variants that wear it, one bit each
    int image = -1;            // index into ModelData::images
    glm::vec4 baseColor{1};
    glm::vec3 emissive{0};
};
struct ImageData { int w = 0, h = 0; std::vector<unsigned char> rgba; };

struct AnimChannel {
    int node;
    enum Path { Translation, Rotation, Scale } path;
    bool step;
    std::vector<float> times;
    std::vector<glm::vec4> values;
};
struct Animation {
    std::string name;
    float duration = 0;
    std::vector<AnimChannel> channels;
};

struct ModelData {
    std::vector<ModelNode> nodes; // parents come before their children
    std::vector<ModelPrimitive> primitives;
    std::vector<ImageData> images;
    std::vector<int> jointNodes;
    std::vector<glm::mat4> inverseBind;
    std::vector<Animation> animations;
    glm::vec3 boundsMin{0}, boundsMax{0};

    int findNode(const std::string& name) const;
    int findAnimation(const std::string& name) const; // -1 if missing
};

// Throws std::runtime_error if the file cannot be used.
ModelData loadGltf(const std::filesystem::path& file);

using Pose = std::vector<Trs>; // one per node

void restPose(const ModelData& m, Pose& out);
// Blends an animation into the pose. mask (optional, one float per node) scales the weight.
void applyAnimation(const ModelData& m, int anim, float time, bool loop, float weight, Pose& pose, const std::vector<float>* mask = nullptr);
void globalTransforms(const ModelData& m, const Pose& pose, std::vector<glm::mat4>& out);
// 1 for the node and everything below it, 0 elsewhere.
std::vector<float> subtreeMask(const ModelData& m, const std::string& root);

} // namespace wz
