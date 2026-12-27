// Turns SDL events into game actions and 60 Hz input commands.
#pragma once
#include "core.hpp"
#include "settings.hpp"
#include <utility>

union SDL_Event;

namespace wz {

class Input {
public:
    // uiHasMouse/uiHasKeyboard: ignore presses (releases always count, so nothing gets stuck).
    void handle(const SDL_Event& e, const Bindings& keys, bool uiHasMouse, bool uiHasKeyboard);
    void press(Action a, bool down); // also used by scripted demos
    void releaseAll();
    bool down(Action a) const { return m_down[size_t(a)]; }
    bool tapped(Action a) { return std::exchange(m_tapped[size_t(a)], false); } // since the last call, also if it is up again by now

    // Collects what happened since the last call into one input command.
    InputCmd take(glm::vec2 aim);

private:
    std::array<bool, kActionCount> m_down{}, m_tapped{};
    std::vector<Element> m_presses;
    u8 m_pulses = 0;
    bool m_castAsArea = false; // this press of Cast was an area cast, so it is not held
    bool m_castSent = false;   // Cast was held in the last command
    int m_castTicks = 0;       // keeps very short clicks visible for one tick
};

} // namespace wz
