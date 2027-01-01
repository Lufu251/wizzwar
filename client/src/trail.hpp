// The way through the menus: every screen remembers where the player came from.
#pragma once
#include <algorithm>
#include <vector>

namespace wz {

enum class Screen { Main, Friends, Learn, Play, Night, Host, Internet, Maps, Training, Tutorial, Connect, Settings, Spellbook, Magicks, Wizard };

class Trail {
public:
    Screen now() const { return m_way.empty() ? Screen::Main : m_way.back(); } // Main: the main menu, the lobby or the pause menu
    void open(Screen s) { // a screen that is already open somewhere below comes back up, so nobody walks in circles
        if (s == Screen::Main) return home();
        m_way.erase(std::find(m_way.begin(), m_way.end(), s), m_way.end());
        m_way.push_back(s);
    }
    bool back() { // false: nothing is open
        if (m_way.empty()) return false;
        m_way.pop_back();
        return true;
    }
    void home() { m_way.clear(); }

private:
    std::vector<Screen> m_way;
};

} // namespace wz
