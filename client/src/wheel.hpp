// A key with a choice behind it: a short press does the usual thing, holding it opens a wheel to point at. No rendering.
#pragma once
#include "types.hpp"
#include <optional>

namespace wz {

class Wheel {
public:
    static constexpr float kHold = 0.18f; // seconds until it opens
    explicit Wheel(int count) : m_count(count) {}

    struct Choice { int item = -1; bool tap = false; }; // item -1 with tap = false: thought better of it
    // Every frame. pressed: since the last one, also if it is up again. reach: how far the mouse has to move to choose, in pixels
    std::optional<Choice> update(float dt, bool pressed, bool down, glm::vec2 mouse, float reach) {
        if (pressed && !m_down) m_down = true, m_time = 0, m_from = mouse, m_item = -1;
        if (!m_down) return {};
        const glm::vec2 d = mouse - m_from;
        m_item = -1;
        if (glm::length(d) >= reach) { // the first item is at the top, the others follow clockwise
            const float turn = std::atan2(d.x, -d.y) / (2 * kPi) * float(m_count);
            m_item = (int(std::floor(turn + 0.5f)) + m_count) % m_count;
        }
        if (down) {
            m_time += dt;
            return {};
        }
        m_down = false;
        if (!open() && m_item < 0) return Choice{-1, true};
        return Choice{m_item, false};
    }
    void cancel() { m_down = false; }
    bool held() const { return m_down; }
    bool open() const { return m_time >= kHold; }
    bool visible() const { return m_down && open(); }
    float since() const { return m_time - kHold; }
    int item() const { return m_item; }
    glm::vec2 from() const { return m_from; } // where the mouse was
    static glm::vec2 direction(int i, int count) { const float a = 2 * kPi * float(i) / float(count); return {std::sin(a), -std::cos(a)}; }

private:
    int m_count, m_item = -1;
    bool m_down = false;
    float m_time = 0;
    glm::vec2 m_from{0};
};

} // namespace wz
