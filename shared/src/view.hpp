// How much of a map a player sees at once. The camera of the client shows exactly this, and bots know nothing outside of it.
#pragma once
#include "types.hpp"
#include <algorithm>

namespace wz {

constexpr float kCameraPitch = 54 * kPi / 180;
constexpr float kCameraDistance = 30; // the same for everyone, so nobody sees more than the others
constexpr float kFrameAspect = 16.f / 9; // everyone sees this much, whatever the shape of the screen
constexpr float kFrameAngle = 21 * kPi / 180; // from the middle of the common picture to its upper edge

// How much ground the common picture shows around the point the camera looks at: to each side, upwards (north, smaller y), downwards.
inline glm::vec3 groundInView(float distance) {
    const float up = std::sin(kCameraPitch), back = std::cos(kCameraPitch), tan = std::tan(kFrameAngle);
    auto z = [&](float edge) { // where the view through the upper (1) or lower (-1) edge meets the ground
        float y = -up + back * edge * tan, k = -distance * up / y;
        return distance * back + (-back - up * edge * tan) * k;
    };
    return {distance * tan * kFrameAspect, -z(1), z(-1)};
}

} // namespace wz
