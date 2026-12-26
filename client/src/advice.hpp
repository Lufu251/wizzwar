// Finds out on the first start whether the graphics card is fast enough for the preset "High".
#pragma once
#include <algorithm>
#include <optional>
#include <vector>

namespace wz {

class PresetAdvice {
public:
    enum Answer { Low, Medium, High }; // same order as Settings::Preset
    // Call for every frame of the main menu drawn on "High", with the time the graphics card needed. Answers once, after about two seconds.
    std::optional<Answer> frame(float milliseconds) {
        if (milliseconds <= 0 || m_done || ++m_seen <= kSkip) return {}; // some cards cannot measure: no advice then
        m_times.push_back(milliseconds);
        if (m_times.size() < kFrames) return {};
        m_done = true;
        auto quarter = m_times.begin() + kFrames / 4; // cards run slowly while they have little to do, so the faster frames tell more
        std::nth_element(m_times.begin(), quarter, m_times.end());
        // Measured on an RTX 4070 at 1080p: the slowest frames (p99) of a fight with eight wizards take 1.5 to 1.8 times as long as the
        // menu, so 2 leaves some reserve. "Medium" needs about 0.85 times as much as "High". Other cards may differ
        float fight = *quarter * 2.f;
        return fight <= kGoal ? High : fight * 0.85f <= kGoal ? Medium : Low;
    }

    bool done() const { return m_done; }

private:
    static constexpr int kSkip = 30, kFrames = 90;
    static constexpr float kGoal = 1000.f / 60;
    std::vector<float> m_times;
    int m_seen = 0;
    bool m_done = false;
};

} // namespace wz
