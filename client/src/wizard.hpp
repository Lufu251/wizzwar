// Our wizard: the KayKit Mage's skeleton, face, arms and boots with a robe, sleeves, hat and staff of our own.
#pragma once
#include "gfx/model.hpp"
#include <set>

namespace wz {

// Cloth that swings: a joint whose tip lags behind and springs back.
struct Dangle {
    int node;
    glm::vec3 tip;       // in the joint's own space
    float stiffness, damping, limit; // limit = largest swing in radians
};
struct DangleState { glm::vec3 pos{0}, vel{0}; };

constexpr int kLooks = 8;
// Which of the looks a player gets. The first four and any four of one team differ in hat, emblem and metal.
constexpr int hatOf(int look) { return (look + look / 4) % 4; }

// Adds the new parts and joints to the loaded Mage. Returns the swinging joints, parents first.
std::vector<Dangle> dressWizard(ModelData& mage);
// Nodes of the original model that the new parts replace
const std::set<std::string>& replacedMageParts();
constexpr const char* kStaffTipNode = "wz_staff_tip";

// Moves the tips and bends the joints. globals are in model space, base takes them to the world.
void swing(const ModelData& m, const std::vector<Dangle>& dangles, const Pose& pose, const glm::mat4& base, float dt, std::vector<DangleState>& state, std::vector<glm::mat4>& globals);

} // namespace wz
