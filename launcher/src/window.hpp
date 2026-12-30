// How the launcher looks. Draws one state and says what was pressed; knows nothing about downloads.
#pragma once
#include "updater.hpp"
#include <SDL3/SDL.h>
#include <imgui.h>

namespace wz::launcher {

constexpr int kWidth = 900, kHeight = 640; // everything below is measured in this size and grows with the window

enum class Press { Nothing, Play, TryAgain, Check, Repair, Leave };

class Window {
public:
    explicit Window(SDL_Renderer* renderer);
    ~Window();
    void handle(const SDL_Event& e, float density); // density: pixels per unit of the window
    Press draw(const State& s, float dt);           // the whole picture

private:
    float px(float v) const { return v * m_scale; }
    bool button(const char* label, float x, float y, float w, float h, bool primary);
    void text(ImFont* f, float size, float x, float y, ImU32 colour, const std::string& s, float align = 0);
    std::string fit(float size, const std::string& s, float width) const; // shorter, with dots
    void banner();
    void fade();
    void notes(const State& s);
    void differences(const State& s);
    void render(ImDrawData* d);
    void updateTexture(ImTextureData& t);

    SDL_Renderer* m_renderer;
    SDL_Texture* m_banner = nullptr;
    ImFont *m_body = nullptr, *m_title = nullptr;
    float m_scale = 1, m_looking = 0, m_bar = 0; // m_bar: where the lowest part begins
    std::string m_notesFrom;
    std::vector<NoteLine> m_notes;
};

} // namespace wz::launcher
