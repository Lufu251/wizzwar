#include "model.hpp"
#include <algorithm>
#include <cgltf.h>
#include <cstring>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <stb_image.h>
#include <stdexcept>

namespace wz {

glm::mat4 Trs::matrix() const { return glm::translate(glm::mat4(1), t) * glm::mat4_cast(r) * glm::scale(glm::mat4(1), s); }

int ModelData::findNode(const std::string& name) const {
    for (size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].name == name) return int(i);
    return -1;
}
int ModelData::findAnimation(const std::string& name) const {
    for (size_t i = 0; i < animations.size(); ++i)
        if (animations[i].name == name) return int(i);
    return -1;
}

std::shared_ptr<const ImageData> ImageCache::get(const unsigned char* file, size_t size) {
    uint64_t id = 1469598103934665603ull; // FNV-1a
    for (size_t i = 0; i < size; ++i) id = (id ^ file[i]) * 1099511628211ull;
    std::promise<std::shared_ptr<const ImageData>> mine;
    std::shared_future<std::shared_ptr<const ImageData>> image;
    bool first;
    {
        std::lock_guard lock(m_mutex);
        auto [it, added] = m_images.try_emplace(id);
        if ((first = added)) it->second = mine.get_future().share();
        image = it->second;
    }
    if (first) {
        auto d = std::make_shared<ImageData>();
        int parts = 0;
        unsigned char* px = stbi_load_from_memory(file, int(size), &d->w, &d->h, &parts, 4);
        if (px) d->rgba.assign(px, px + size_t(d->w) * size_t(d->h) * 4);
        stbi_image_free(px);
        d->id = id;
        mine.set_value(px ? d : nullptr);
    }
    return image.get();
}

ModelData loadGltf(const std::filesystem::path& file, ImageCache& images) {
    cgltf_options opt{};
    cgltf_data* raw = nullptr;
    std::string path = file.string();
    if (cgltf_parse_file(&opt, path.c_str(), &raw) != cgltf_result_success) throw std::runtime_error("cannot read " + path);
    std::unique_ptr<cgltf_data, void (*)(cgltf_data*)> data(raw, cgltf_free);
    if (cgltf_load_buffers(&opt, raw, path.c_str()) != cgltf_result_success || cgltf_validate(raw) != cgltf_result_success)
        throw std::runtime_error("broken glTF file " + path);

    ModelData m;
    // Nodes, parents first
    std::map<const cgltf_node*, int> index;
    std::vector<const cgltf_node*> order;
    auto visit = [&](auto&& self, const cgltf_node* n, int parent) -> void {
        ModelNode node;
        node.name = n->name ? n->name : "";
        node.parent = parent;
        if (n->has_matrix) {
            glm::mat4 mat = glm::make_mat4(n->matrix);
            node.rest.t = glm::vec3(mat[3]);
            node.rest.s = {glm::length(glm::vec3(mat[0])), glm::length(glm::vec3(mat[1])), glm::length(glm::vec3(mat[2]))};
            node.rest.r = glm::quat_cast(glm::mat3(glm::vec3(mat[0]) / node.rest.s.x, glm::vec3(mat[1]) / node.rest.s.y, glm::vec3(mat[2]) / node.rest.s.z));
        } else {
            if (n->has_translation) node.rest.t = glm::make_vec3(n->translation);
            if (n->has_rotation) node.rest.r = glm::quat(n->rotation[3], n->rotation[0], n->rotation[1], n->rotation[2]);
            if (n->has_scale) node.rest.s = glm::make_vec3(n->scale);
        }
        int id = int(m.nodes.size());
        index[n] = id;
        m.nodes.push_back(node);
        order.push_back(n);
        for (size_t i = 0; i < n->children_count; ++i) self(self, n->children[i], id);
    };
    for (size_t i = 0; i < raw->nodes_count; ++i)
        if (!raw->nodes[i].parent) visit(visit, &raw->nodes[i], -1);

    for (size_t i = 0; i < raw->images_count; ++i) {
        const cgltf_image& im = raw->images[i];
        std::shared_ptr<const ImageData> image;
        if (im.buffer_view) image = images.get(cgltf_buffer_view_data(im.buffer_view), im.buffer_view->size);
        else if (im.uri) {
            std::ifstream f(file.parent_path() / im.uri, std::ios::binary);
            const std::string bytes{std::istreambuf_iterator<char>(f), {}};
            image = images.get(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
        }
        if (!image) throw std::runtime_error("cannot read a texture of " + path);
        m.images.push_back(std::move(image));
    }

    std::vector<glm::mat4> globals;
    Pose rest;
    restPose(m, rest);
    globalTransforms(m, rest, globals);
    m.boundsMin = glm::vec3(1e9f);
    m.boundsMax = glm::vec3(-1e9f);
    for (size_t ni = 0; ni < order.size(); ++ni) {
        const cgltf_node* n = order[ni];
        if (!n->mesh) continue;
        for (size_t pi = 0; pi < n->mesh->primitives_count; ++pi) {
            const cgltf_primitive& p = n->mesh->primitives[pi];
            if (p.type != cgltf_primitive_type_triangles) continue;
            ModelPrimitive out;
            out.node = int(ni);
            out.skinned = n->skin != nullptr;
            const cgltf_accessor* pos = cgltf_find_accessor(&p, cgltf_attribute_type_position, 0);
            if (!pos) continue;
            const cgltf_accessor* nrm = cgltf_find_accessor(&p, cgltf_attribute_type_normal, 0);
            const cgltf_accessor* uv = cgltf_find_accessor(&p, cgltf_attribute_type_texcoord, 0);
            const cgltf_accessor* jnt = cgltf_find_accessor(&p, cgltf_attribute_type_joints, 0);
            const cgltf_accessor* wgt = cgltf_find_accessor(&p, cgltf_attribute_type_weights, 0);
            out.vertices.resize(pos->count);
            for (size_t v = 0; v < pos->count; ++v) {
                Vertex& x = out.vertices[v];
                cgltf_accessor_read_float(pos, v, &x.pos.x, 3);
                x.normal = {0, 1, 0};
                x.uv = {0, 0};
                if (nrm) cgltf_accessor_read_float(nrm, v, &x.normal.x, 3);
                if (uv) cgltf_accessor_read_float(uv, v, &x.uv.x, 2);
                if (out.skinned && jnt && wgt) {
                    cgltf_uint j[4]{};
                    float w[4]{};
                    cgltf_accessor_read_uint(jnt, v, j, 4);
                    cgltf_accessor_read_float(wgt, v, w, 4);
                    float sum = std::max(w[0] + w[1] + w[2] + w[3], 1e-6f);
                    int left = 255;
                    for (int k = 0; k < 4; ++k) {
                        x.joints[k] = uint8_t(std::min<cgltf_uint>(j[k], 255));
                        int q = std::min(left, int(w[k] / sum * 255 + 0.5f));
                        x.weights[k] = uint8_t(q);
                        left -= q;
                    }
                    x.weights[0] = uint8_t(x.weights[0] + left);
                }
                glm::vec3 g = out.skinned ? x.pos : glm::vec3(globals[ni] * glm::vec4(x.pos, 1));
                m.boundsMin = glm::min(m.boundsMin, g);
                m.boundsMax = glm::max(m.boundsMax, g);
            }
            if (p.indices) {
                out.indices.resize(p.indices->count);
                for (size_t k = 0; k < p.indices->count; ++k) out.indices[k] = uint32_t(cgltf_accessor_read_index(p.indices, k));
            } else {
                out.indices.resize(pos->count);
                for (size_t k = 0; k < pos->count; ++k) out.indices[k] = uint32_t(k);
            }
            if (p.material) {
                const auto& pbr = p.material->pbr_metallic_roughness;
                out.baseColor = glm::make_vec4(pbr.base_color_factor);
                out.emissive = glm::make_vec3(p.material->emissive_factor);
                if (pbr.base_color_texture.texture && pbr.base_color_texture.texture->image) out.image = int(pbr.base_color_texture.texture->image - raw->images);
            }
            m.primitives.push_back(std::move(out));
        }
    }
    if (m.primitives.empty()) throw std::runtime_error("no triangles in " + path);

    if (raw->skins_count > 0) { // all KayKit characters have exactly one skin
        const cgltf_skin& s = raw->skins[0];
        if (s.joints_count > 128) throw std::runtime_error("too many joints in " + path);
        for (size_t i = 0; i < s.joints_count; ++i) {
            m.jointNodes.push_back(index.at(s.joints[i]));
            glm::mat4 ib(1);
            if (s.inverse_bind_matrices) cgltf_accessor_read_float(s.inverse_bind_matrices, i, glm::value_ptr(ib), 16);
            m.inverseBind.push_back(ib);
        }
    }

    for (size_t i = 0; i < raw->animations_count; ++i) {
        const cgltf_animation& a = raw->animations[i];
        Animation out;
        out.name = a.name ? a.name : "";
        for (size_t c = 0; c < a.channels_count; ++c) {
            const cgltf_animation_channel& ch = a.channels[c];
            if (!ch.target_node || ch.target_path > cgltf_animation_path_type_scale || ch.target_path == cgltf_animation_path_type_invalid) continue;
            AnimChannel o;
            o.node = index.at(ch.target_node);
            o.path = ch.target_path == cgltf_animation_path_type_translation ? AnimChannel::Translation : ch.target_path == cgltf_animation_path_type_rotation ? AnimChannel::Rotation : AnimChannel::Scale;
            o.step = ch.sampler->interpolation == cgltf_interpolation_type_step;
            bool cubic = ch.sampler->interpolation == cgltf_interpolation_type_cubic_spline;
            size_t n = ch.sampler->input->count;
            o.times.resize(n);
            o.values.resize(n);
            for (size_t k = 0; k < n; ++k) {
                cgltf_accessor_read_float(ch.sampler->input, k, &o.times[k], 1);
                cgltf_accessor_read_float(ch.sampler->output, cubic ? k * 3 + 1 : k, &o.values[k].x, o.path == AnimChannel::Rotation ? 4 : 3);
            }
            if (n == 0) continue;
            out.duration = std::max(out.duration, o.times.back());
            out.channels.push_back(std::move(o));
        }
        m.animations.push_back(std::move(out));
    }
    return m;
}

void restPose(const ModelData& m, Pose& out) {
    out.resize(m.nodes.size());
    for (size_t i = 0; i < out.size(); ++i) out[i] = m.nodes[i].rest;
}

void applyAnimation(const ModelData& m, int anim, float time, bool loop, float weight, Pose& pose, const std::vector<float>* mask) {
    if (anim < 0 || weight <= 0) return;
    const Animation& a = m.animations[size_t(anim)];
    float t = a.duration <= 0 ? 0 : loop ? std::fmod(std::max(time, 0.f), a.duration) : std::clamp(time, 0.f, a.duration);
    for (const AnimChannel& c : a.channels) {
        float w = weight * (mask ? (*mask)[size_t(c.node)] : 1.f);
        if (w <= 0) continue;
        size_t k = size_t(std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin());
        size_t k0 = k > 0 ? k - 1 : 0, k1 = std::min(k, c.times.size() - 1);
        float span = c.times[k1] - c.times[k0];
        float f = span > 0 && !c.step ? std::clamp((t - c.times[k0]) / span, 0.f, 1.f) : 0.f;
        glm::vec4 v0 = c.values[k0], v1 = c.values[k1];
        Trs& n = pose[size_t(c.node)];
        if (c.path == AnimChannel::Rotation) {
            glm::quat q = glm::slerp(glm::quat(v0.w, v0.x, v0.y, v0.z), glm::quat(v1.w, v1.x, v1.y, v1.z), f);
            n.r = w >= 1 ? q : glm::slerp(n.r, q, w);
        } else {
            glm::vec3 v = glm::mix(glm::vec3(v0), glm::vec3(v1), f);
            glm::vec3& dst = c.path == AnimChannel::Translation ? n.t : n.s;
            dst = glm::mix(dst, v, std::min(w, 1.f));
        }
    }
}

void globalTransforms(const ModelData& m, const Pose& pose, std::vector<glm::mat4>& out) {
    out.resize(m.nodes.size());
    for (size_t i = 0; i < out.size(); ++i) {
        int p = m.nodes[i].parent;
        out[i] = p >= 0 ? out[size_t(p)] * pose[i].matrix() : pose[i].matrix();
    }
}

std::vector<float> subtreeMask(const ModelData& m, const std::string& root) {
    std::vector<float> v(m.nodes.size(), 0.f);
    int r = m.findNode(root);
    for (size_t i = 0; i < v.size(); ++i)
        if (int(i) == r || (m.nodes[i].parent >= 0 && v[size_t(m.nodes[i].parent)] > 0)) v[i] = 1;
    return v;
}

} // namespace wz
