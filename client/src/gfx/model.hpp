// glTF loading and skeletal animation (CPU side).
#pragma once
#include <filesystem>
#include <future>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace wz {

struct Vertex {
    glm::vec3 pos, normal;
    glm::vec2 uv;
    glm::u8vec4 joints{0};
    glm::u8vec4 weights{0}; // 0..255
};

struct MapMeshes { // all meshes of one map in one piece. Their colours are in the vertices
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    struct Part { uint32_t first, count; int32_t offset; };
    std::vector<Part> parts;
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
enum class Part { Original, Cloth, ClothDark, Trim, Leather, Wood, Crystal, Accent }; // what our own wizard parts are made of
enum class Wear { Always, Hat, Emblem, Robe, Staff };
struct ModelPrimitive {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    int node = 0;
    bool skinned = false;
    Part part = Part::Original;
    Wear wear = Wear::Always;  // which choice of the player it belongs to
    int variant = 0;           // and which of the possibilities it is
    int image = -1;            // index into ModelData::images
    glm::vec4 baseColor{1};
    glm::vec3 emissive{0};
};
struct ImageData { int w = 0, h = 0; uint64_t id = 0; std::vector<unsigned char> rgba; }; // id: the same for the same picture
// Almost all models share a few textures. Each is unpacked once, however many files contain it. Usable from several threads.
class ImageCache {
public:
    std::shared_ptr<const ImageData> get(const unsigned char* file, size_t size); // null if it cannot be read
private:
    std::mutex m_mutex;
    std::map<uint64_t, std::shared_future<std::shared_ptr<const ImageData>>> m_images;
};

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
    std::vector<std::shared_ptr<const ImageData>> images;
    std::vector<int> jointNodes;
    std::vector<glm::mat4> inverseBind;
    std::vector<Animation> animations;
    glm::vec3 boundsMin{0}, boundsMax{0};

    int findNode(const std::string& name) const;
    int findAnimation(const std::string& name) const; // -1 if missing
};

// Throws std::runtime_error if the file cannot be used.
ModelData loadGltf(const std::filesystem::path& file, ImageCache& images);

using Pose = std::vector<Trs>; // one per node

void restPose(const ModelData& m, Pose& out);
// Blends an animation into the pose. mask (optional, one float per node) scales the weight.
void applyAnimation(const ModelData& m, int anim, float time, bool loop, float weight, Pose& pose, const std::vector<float>* mask = nullptr);
void globalTransforms(const ModelData& m, const Pose& pose, std::vector<glm::mat4>& out);
// 1 for the node and everything below it, 0 elsewhere.
std::vector<float> subtreeMask(const ModelData& m, const std::string& root);

} // namespace wz
