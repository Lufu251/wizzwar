#include "input.hpp"
#include <SDL3/SDL.h>

namespace wz {

void Input::handle(const SDL_Event& e, const Bindings& keys, bool uiHasMouse, bool uiHasKeyboard) {
    Binding b;
    bool down = false;
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) return;
        [[fallthrough]];
    case SDL_EVENT_KEY_UP:
        b = {false, int(e.key.scancode)};
        down = e.type == SDL_EVENT_KEY_DOWN;
        if (down && uiHasKeyboard) return;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        b = {true, int(e.button.button)};
        down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (down && uiHasMouse) return;
        break;
    default: return;
    }
    if (b.code == 0) return;
    for (int i = 0; i < kActionCount; ++i)
        if (keys[size_t(i)] == b) press(Action(i), down);
}

void Input::press(Action a, bool down) {
    bool before = m_down[size_t(a)];
    m_down[size_t(a)] = down;
    if (!down || before) return;
    m_tapped[size_t(a)] = true;
    if (int(a) < kBasicElementCount) {
        if (m_presses.size() < 16) m_presses.push_back(Element(int(a)));
    } else if (a == Action::Cast) {
        m_castAsArea = m_down[size_t(Action::AreaModifier)];
        if (m_castAsArea) m_pulses |= BtnArea;
        else m_castTicks = 1;
    } else if (a == Action::SelfCast) m_pulses |= BtnSelf;
    else if (a == Action::Magick) m_pulses |= BtnMagick;
    else if (a == Action::Clear) {
        m_presses.clear(); // typed before it, but not sent yet
        m_pulses = BtnClear;
    }
}

void Input::releaseAll() {
    m_down = m_tapped = {};
    m_presses.clear();
    m_pulses = 0;
    m_castTicks = 0;
    m_castSent = false;
}

InputCmd Input::take(glm::vec2 aim) {
    InputCmd c;
    c.aim = aim;
    while (!m_presses.empty() && c.pressCount < kMaxPressesPerInput) {
        c.presses[c.pressCount++] = m_presses.front();
        m_presses.erase(m_presses.begin());
    }
    if (down(Action::Move)) c.buttons |= BtnMove;
    // Released and pressed again since the last command: the simulation must see the gap to start a new cast.
    if (m_castTicks > 0 && m_castSent) m_castSent = false;
    else {
        m_castSent = (down(Action::Cast) && !m_castAsArea) || m_castTicks > 0;
        if (m_castSent) c.buttons |= BtnCast;
        m_castTicks = 0;
    }
    c.buttons |= m_pulses;
    m_pulses = 0;
    return c;
}

} // namespace wz
