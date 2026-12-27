// Messages that wait for their turn, so that none ever takes the place of another one. No rendering.
#pragma once
#include "style.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace wz {

struct News {
    std::string text;
    look::Colour colour = look::bright;
    float stays = 2.5f;  // seconds, if nothing else wants the place
    int weight = 0;      // the heavier ones are told first
    std::string key = {}; // a message with the same key is the same message with new words
    std::string more = {}; // a second, quieter part
    float age = 0;       // since it can be seen
    float leaving = -1;  // seconds since it began to fade, -1 = not yet
};

class Lane {
public:
    static constexpr float kFades = 0.25f;
    Lane(size_t rows, float least) : m_rows(rows), m_least(least) {} // least: seconds that a message stays, however many wait

    void tell(News n) {
        for (auto* list : {&m_shown, &m_waiting})
            for (News& o : *list)
                if (!n.key.empty() && o.key == n.key && o.leaving < 0) {
                    n.age = std::min(o.age, 0.3f); // starts over, but does not jump in again
                    o = std::move(n);
                    return;
                }
        auto at = std::find_if(m_waiting.begin(), m_waiting.end(), [&](const News& o) { return o.weight < n.weight; });
        m_waiting.insert(at, std::move(n));
        fill();
    }
    void update(float dt) {
        for (News& n : m_shown) {
            n.age += dt;
            if (n.leaving >= 0) n.leaving += dt;
            else if (n.age >= n.stays) n.leaving = 0;
        }
        if (!m_waiting.empty() && m_shown.size() >= m_rows && std::none_of(m_shown.begin(), m_shown.end(), [](const News& n) { return n.leaving >= 0; }))
            for (News& n : m_shown) // the oldest makes room
                if (n.age >= m_least) {
                    n.leaving = 0;
                    break;
                }
        std::erase_if(m_shown, [](const News& n) { return n.leaving > kFades; });
        fill();
    }
    void forget(const std::string& key) { // it is no longer true
        std::erase_if(m_waiting, [&](const News& n) { return n.key == key; });
        for (News& n : m_shown)
            if (n.key == key && n.leaving < 0) n.leaving = 0;
    }
    void clear() { m_shown.clear(), m_waiting.clear(); }
    void rows(size_t n) { m_rows = n; } // more than there is room for now leave soon
    const std::vector<News>& shown() const { return m_shown; } // the oldest first
    size_t waiting() const { return m_waiting.size(); }

private:
    void fill() {
        while (m_shown.size() < m_rows && !m_waiting.empty()) {
            m_shown.push_back(std::move(m_waiting.front()));
            m_waiting.erase(m_waiting.begin());
        }
    }
    size_t m_rows;
    float m_least;
    std::vector<News> m_shown, m_waiting;
};

// How visible a message is, from 0 to 1
inline float shine(const News& n) { return n.leaving >= 0 ? std::max(0.f, 1 - n.leaving / Lane::kFades) : std::min(1.f, n.age / 0.08f); }

} // namespace wz
