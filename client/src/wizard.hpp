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

// Adds the new parts and joints to the loaded Mage, with every hat, emblem, robe and staff there is (see looks.hpp). Returns the swinging joints, parents first.
// lich: the same robe on a skeleton, with a crown instead of the hats and no emblem.
std::vector<Dangle> dressWizard(ModelData& mage, bool lich = false);
// Nodes of the original model that the new parts replace
const std::set<std::string>& replacedMageParts(); // also those of the skeleton under the robe of the Lich
constexpr const char* kStaffTipNode = "wz_staff_tip";

// Moves the tips and bends the joints. globals are in model space, base takes them to the world.
void swing(const ModelData& m, const std::vector<Dangle>& dangles, const Pose& pose, const glm::mat4& base, float dt, std::vector<DangleState>& state, std::vector<glm::mat4>& globals);

} // namespace wz
