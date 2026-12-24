// The camera during a match: follows the wizard, leans towards the cursor, stays on the map. No rendering, so the tests can run it.
#pragma once
#include "types.hpp"

namespace wz {

constexpr float kCameraPitch = 54 * kPi / 180;
constexpr float kFrameAspect = 16.f / 9; // everyone sees this much, whatever the shape of the screen

// Vertical field of view that fits the common 16:9 picture into a screen of this shape.
float cameraFov(float aspect);
// The common picture inside the screen: x, y, width, height in pixels.
glm::vec4 commonFrame(glm::vec2 screen);

struct CameraTuning {              // data/effects/effects.json, "camera"
    float shift = 0.15f;           // how far the picture moves towards the cursor, in heights of the picture
    float deadZone = 0.2f;         // no movement while the cursor is this close to the middle (1 = the upper or lower edge)
    float shiftSpeed = 7, followSpeed = 20, zoomSpeed = 9; // springs, higher = faster
    float south = 1.4f;            // looks a little further down, where the picture shows less
    float marginSide = 4, marginTop = 3.5f, marginBottom = 6; // how far it may look past the edge of the map
};

class CameraRig {
public:
    CameraTuning tune;
    float wantedDistance = 25;
    float zoom = 1;      // multiplies the distance for a moment
    bool glide = false;  // never jumps to a target that is far away

    // cursor: from the middle of the common frame, 1 = its upper or lower edge, y down. strength: 0..1, the player's setting.
    // half: half size of the map; {0, 0} = no limits.
    void update(float dt, vec2 target, glm::vec2 cursor, float strength, vec2 half);
    void snap(vec2 target);
    vec2 focus() const { return m_focus; }
    float distance() const { return m_distance; }

private:
    vec2 m_follow{0}, m_followVel{0}, m_shift{0}, m_shiftVel{0}, m_focus{0};
    float m_distance = 25, m_distanceVel = 0;
};

// How much ground the common frame shows around the point the camera looks at: to each side, upwards, downwards.
glm::vec3 groundInView(float distance);

} // namespace wz
