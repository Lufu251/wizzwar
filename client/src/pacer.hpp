// The frame limit. Frames follow a fixed schedule, so a wait that took a little too long is made up for by the next one.
#pragma once
#include <algorithm>

namespace wz {

class FramePacer {
public:
    // Seconds to wait until the next frame may start. now: seconds on any clock, limit: frames per second, 0 = none
    double wait(double now, int limit) {
        if (limit <= 0) {
            m_next = now;
            return 0;
        }
        const double period = 1.0 / limit;
        m_next = std::min(m_next + period, now + period); // a lower limit or another clock never makes anyone wait longer than one frame
        if (m_next < now) m_next = now;                   // after a long frame it starts again: nobody races to catch up
        return m_next - now;
    }

private:
    double m_next = 0;
};

} // namespace wz
