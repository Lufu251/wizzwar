#include "camera.hpp"
#include <algorithm>
#include <cmath>

namespace wz {

static const float kTan = std::tan(21 * kPi / 180); // half the height of the common frame

float cameraFov(float aspect) { return 2 * std::atan(kTan * std::max(1.f, kFrameAspect / aspect)); }

glm::vec4 commonFrame(glm::vec2 s) {
    float w = std::min(s.x, s.y * kFrameAspect), h = std::min(s.y, s.x / kFrameAspect);
    return {(s.x - w) / 2, (s.y - h) / 2, w, h};
}

glm::vec3 groundInView(float d) {
    float up = std::sin(kCameraPitch), back = std::cos(kCameraPitch);
    auto z = [&](float edge) { // where the view through the upper (1) or lower (-1) edge meets the ground
        float y = -up + back * edge * kTan, k = -d * up / y;
        return d * back + (-back - up * edge * kTan) * k;
    };
    return {d * kTan * kFrameAspect, -z(1), z(-1)};
}

float farthestGround(float d, float aspect) {
    float up = std::sin(kCameraPitch), back = std::cos(kCameraPitch), t = std::tan(cameraFov(aspect) / 2);
    float y = -up + back * t; // the upper corners are always farther away than the lower ones
    if (y > -0.05f) return kFarCorner; // very tall windows see almost to the horizon
    float k = -(d * up + kLookHeight) / y;
    return std::min(kFarCorner, glm::length(vec2(k * t * aspect, d * back - (back + up * t) * k)));
}

ViewSides::ViewSides(const glm::mat4& m) {
    glm::mat4 rows = glm::transpose(m);
    for (int i = 0; i < 4; ++i) {
        side[i] = rows[3] + rows[i / 2] * (i % 2 ? -1.f : 1.f);
        side[i] /= glm::length(glm::vec3(side[i]));
    }
}

// Critically damped spring, solved exactly: the same movement at any frame rate, and never past the target.
template <class T> static void spring(T& x, T& v, T target, float speed, float dt) {
    T y = x - target, j = v + y * speed;
    float e = std::exp(-speed * dt);
    x = target + (y + j * dt) * e;
    v = (v - j * (speed * dt)) * e;
}

// Keeps x between lo and hi and slows down gently before the limit.
static float softClamp(float x, float lo, float hi) {
    if (lo >= hi) return (lo + hi) / 2;
    float k = std::min(2.5f, (hi - lo) / 2);
    if (x > hi - k) return hi - k * std::exp((hi - k - x) / k);
    if (x < lo + k) return lo + k * std::exp((x - lo - k) / k);
    return x;
}

void CameraRig::snap(vec2 target) {
    m_follow = target;
    m_followVel = {};
}

void CameraRig::update(float dt, vec2 target, glm::vec2 cursor, float strength, vec2 half) {
    if (!glide && glm::length(m_follow - target) > 12) snap(target);
    spring(m_follow, m_followVel, target, tune.followSpeed, dt);
    spring(m_distance, m_distanceVel, wantedDistance * zoom, tune.zoomSpeed, dt);

    // Only the position of the cursor on the screen counts, so the moving picture cannot feed back into itself
    float len = glm::length(cursor), out = glm::clamp((len - tune.deadZone) / (1 - tune.deadZone), 0.f, 1.f);
    vec2 want = len > 1e-4f ? cursor / len * out * strength * tune.shift * 2.f * kTan * m_distance : vec2(0);
    want.y /= std::sin(kCameraPitch); // the ground is seen at an angle
    spring(m_shift, m_shiftVel, want, tune.shiftSpeed, dt);

    m_focus = m_follow + m_shift;
    if (half.x <= 0) return;
    glm::vec3 view = groundInView(m_distance);
    m_focus.x = softClamp(m_focus.x, -half.x - tune.marginSide + view.x, half.x + tune.marginSide - view.x);
    m_focus.y = softClamp(m_focus.y + tune.south, -half.y - tune.marginTop + view.y, half.y + tune.marginBottom - view.z);
}

} // namespace wz
