#include "ui.hpp"
#include <imgui_internal.h> // the state of single items

// What menus and HUD are made of. All colours and sizes come from style.hpp
namespace wz {

using namespace look;

// ---------------------------------------------------------------- items to click on

void Ui::play(const std::string& name, Sound s, float volume, float pitch) { m_audio.play(s, volume * m_scene.fx.tune("sound." + name + ".volume"), pitch); }

float Ui::feel() {
    const ImGuiID id = ImGui::GetItemID();
    const bool hover = ImGui::IsItemHovered();
    if (hover) {
        const ImVec2 moved = ImGui::GetIO().MouseDelta; // not for a menu that opens under a resting mouse
        if (m_hoveredBefore != id && (moved.x != 0 || moved.y != 0)) play("hover", Sound::Click, 1, 1.7f);
        m_hovered = id;
    }
    float& shine = *ImGui::GetStateStorage()->GetFloatRef(id);
    return shine += (float(hover) - shine) * std::min(1.f, ImGui::GetIO().DeltaTime * 18);
}

bool Ui::button(const char* label, glm::vec2 size, bool primary, bool calm) {
    const float shine = *ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID(label));
    const Colour now = calm ? faded(raised, shine) : mixed(primary ? gold : raised, primary ? goldLit : lit, shine);
    ImGui::PushStyleColor(ImGuiCol_Button, now);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, now);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, primary ? goldDeep : look::card);
    ImGui::PushStyleColor(ImGuiCol_Text, primary ? onGold : calm ? mixed(soft, white, shine) : white);
    // A long text gets smaller instead of being cut off
    const char* end = ImGui::FindRenderedTextEnd(label);
    const float room = (size.x > 0 ? px(size.x) : size.x < 0 ? ImGui::GetContentRegionAvail().x + size.x : 1e6f) - px(20), needs = wide(m_title, px(strong), std::string(label, end));
    ImGui::PushFont(m_title, px(strong) * glm::clamp(room / std::max(needs, 1.f), 0.6f, 1.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {px(8), ImGui::GetStyle().FramePadding.y});
    const bool hit = ImGui::Button(label, {size.x > 0 ? px(size.x) : size.x, px(size.y)});
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    const float alpha = ImGui::GetStyle().Alpha;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (primary) d->AddRect({a.x + px(3), a.y + px(3)}, {b.x - px(3), b.y - px(3)}, faded(onGold, 0.35f * alpha), px(6), px(1.2f));
    else d->AddRect(a, b, faded(mixed(line, gold, shine), (0.5f + 0.5f * shine) * alpha), px(cornerSmall), px(1.5f));
    feel();
    if (hit) play("click", Sound::Click);
    return hit;
}

bool Ui::twoLines(const char* label, const char* more, glm::vec2 size, bool primary) {
    ImGui::PushID(label);
    const bool hit = button("##two", size, primary);
    ImGui::PopID();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float x = (a.x + b.x) / 2, y = (a.y + b.y) / 2;
    text(d, m_title, px(look::heading), {x, y - px(32)}, primary ? onGold : white, label, 0.5f, false);
    text(d, m_body, px(small), {x, y + px(2)}, primary ? faded(onGold, 0.85f) : soft, fit(m_body, px(small), more, b.x - a.x - px(16)), 0.5f, false);
    return hit;
}

bool Ui::footBack(const char* label, float width) {
    ImGui::Dummy({1, px(4)});
    return calmButton(label, {width, 58});
}
bool Ui::footMore(const char* label, float width) {
    ImGui::SameLine();
    return button(label, {width, 58});
}
bool Ui::footMain(const char* label, float width) {
    ImGui::SameLine(ImGui::GetContentRegionMax().x - px(width));
    return button(label, {width, 58}, true);
}

bool Ui::cross(const char* id, float size, const char* tip, bool sure) {
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton(id, {size, size}, ImGuiButtonFlags_EnableNav);
    const ImU32 col = sure ? bad : mixed(quiet, bad, feel());
    const ImVec2 mid{o.x + size / 2, o.y + size / 2};
    for (float side : {-1.f, 1.f}) ImGui::GetWindowDrawList()->AddLine({mid.x - px(7), mid.y - side * px(7)}, {mid.x + px(7), mid.y + side * px(7)}, col, px(3));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    if (hit) play("click", Sound::Click);
    return hit;
}

bool Ui::card(const char* id, glm::vec2 size, bool chosen, bool room, bool mine) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos(), e{o.x + px(size.x), o.y + px(size.y)};
    const bool clicked = ImGui::InvisibleButton(id, {px(size.x), px(size.y)}, ImGuiButtonFlags_EnableNav);
    const float shine = room ? feel() : 0.f;
    if (chosen) d->AddRect({o.x - px(2), o.y - px(2)}, {e.x + px(2), e.y + px(2)}, faded(gold, 0.25f), px(corner + 2), px(5));
    d->AddRectFilled(o, e, chosen ? raised : mixed(look::card, raised, shine), px(corner));
    d->AddRect({o.x + px(1), o.y + px(1)}, {e.x - px(1), e.y - px(1)}, mine ? white : chosen ? gold : mixed(lineSoft, line, shine), px(corner), px(mine || chosen ? 3.f : 1.3f));
    if (clicked && room) play("click", Sound::Click);
    return clicked && room;
}

bool Ui::tabs(const char* const* names, int count, int& now) {
    const int before = now;
    const float w = ImGui::GetContentRegionAvail().x / float(count), h = px(48);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddLine({o.x, o.y + h}, {o.x + w * float(count), o.y + h}, faded(goldDeep, 0.6f), px(1.5f));
    for (int i = 0; i < count; ++i) {
        ImGui::SetCursorScreenPos({o.x + w * float(i), o.y});
        ImGui::PushID(names[i]);
        if (ImGui::InvisibleButton("tab", {w, h}, ImGuiButtonFlags_EnableNav) && now != i) now = i, play("click", Sound::Click);
        const float shine = feel();
        const bool on = now == i;
        const float x = o.x + w * float(i);
        if (on || shine > 0.02f) d->AddRectFilled({x + px(4), o.y + px(3)}, {x + w - px(4), o.y + h}, on ? raised : faded(raised, shine * 0.6f), px(cornerSmall), ImDrawFlags_RoundCornersTop);
        if (on) d->AddRectFilled({x + px(4), o.y + h - px(4)}, {x + w - px(4), o.y + h}, gold);
        text(d, m_title, px(strong), {x + w / 2, o.y + px(11)}, on ? gold : mixed(soft, white, shine), names[i], 0.5f, false);
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos({o.x, o.y + h + px(gap)});
    ImGui::Dummy({0, 0});
    return now != before;
}

void Ui::toRight(float w, float h, bool down) {
    const ImVec2 most = ImGui::GetContentRegionMax();
    ImGui::SetCursorPosX(most.x - px(w));
    if (down) ImGui::SetCursorPosY(most.y - px(h));
}

// ---------------------------------------------------------------- text

bool Ui::segment(const char* name, glm::vec2 size, bool on, bool mine) {
    const ImVec2 o = ImGui::GetCursorScreenPos(), e{o.x + size.x, o.y + size.y};
    const bool hit = ImGui::InvisibleButton(name, im(size), ImGuiButtonFlags_EnableNav);
    const float shine = feel(), alpha = ImGui::GetStyle().Alpha, in = px(3);
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (on || shine > 0.02f) d->AddRectFilled({o.x + in, o.y + in}, {e.x - in, e.y - in}, faded(on ? raised : look::card, alpha * (on ? 1.f : shine)), px(cornerSmall - 2));
    if (on || mine) d->AddRect({o.x + in, o.y + in}, {e.x - in, e.y - in}, faded(mine ? white : gold, alpha), px(cornerSmall - 2), px(mine ? 3.f : 2.f));
    const float needs = wide(m_title, px(strong), name), t = px(strong) * glm::clamp((size.x - px(18)) / std::max(needs, 1.f), 0.6f, 1.f);
    text(d, m_title, t, {(o.x + e.x) / 2, (o.y + e.y - t) / 2}, faded(on ? gold : mixed(soft, white, shine), alpha), name, 0.5f, false);
    if (hit) play("click", Sound::Click);
    return hit;
}

void Ui::track(glm::vec2 size) { // the dark ground that belongs to things in a row
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float alpha = ImGui::GetStyle().Alpha;
    plate(ImGui::GetWindowDrawList(), {o.x, o.y, o.x + size.x, o.y + size.y}, faded(ink, alpha), faded(lineSoft, 0.8f * alpha), cornerSmall);
}

int Ui::choice(const char* id, const char* const* names, int n, int now, float width, int columns) {
    if (columns <= 0) columns = n;
    ImGui::PushID(id);
    const float room = width < 0 ? ImGui::GetContentRegionAvail().x : px(width), h = px(46);
    const int rows = (n + columns - 1) / columns;
    track({room, h * float(rows)});
    float longest = 0, all = 0; // where they are too narrow for the longest name, a short one gives it room
    for (int i = 0; i < n; ++i) longest = std::max(longest, wide(m_title, px(strong), names[i])), all += wide(m_title, px(strong), names[i]);
    const bool even = rows > 1 || longest + px(24) < room / float(columns);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    ImGui::BeginGroup();
    for (int i = 0; i < n; ++i) {
        if (i % columns) ImGui::SameLine();
        if (segment(names[i], {even ? room / float(columns) : wide(m_title, px(strong), names[i]) + (room - all) / float(n), h}, now == i)) now = i;
    }
    ImGui::PopStyleVar(); // what follows keeps its distance
    ImGui::EndGroup();
    ImGui::PopID();
    return now;
}

int Ui::stepper(const char* id, int now, int least, int most, const std::string& words, float width) {
    ImGui::PushID(id);
    const float h = px(46), w = width < 0 ? ImGui::GetContentRegionAvail().x : px(width), alpha = ImGui::GetStyle().Alpha;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    track({w, h});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true); // goes on while it is held
    ImGui::BeginGroup();
    for (int side : {-1, 1}) {
        const bool end = side < 0 ? now <= least : now >= most;
        if (side > 0) ImGui::SameLine(0, w - 2 * h);
        const ImVec2 p = ImGui::GetCursorScreenPos(), c{p.x + h / 2, p.y + h / 2};
        ImGui::BeginDisabled(end);
        const bool hit = ImGui::InvisibleButton(side < 0 ? "less" : "more", {h, h}, ImGuiButtonFlags_EnableNav);
        const float shine = end ? 0 : feel(), a = end ? 0.35f * alpha : alpha, r = h / 2 - px(5);
        ImGui::EndDisabled();
        d->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, faded(mixed(raised, lit, shine), a), px(cornerSmall - 2));
        d->AddLine({c.x - px(7), c.y}, {c.x + px(7), c.y}, faded(white, a), px(3));
        if (side > 0) d->AddLine({c.x, c.y - px(7)}, {c.x, c.y + px(7)}, faded(white, a), px(3));
        if (hit) now += side, play("click", Sound::Click);
    }
    ImGui::PopItemFlag();
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    const float size = px(strong) * std::min(1.f, (w - 2 * h - px(12)) / std::max(wide(m_title, px(strong), words), 1.f));
    text(d, m_title, size, {o.x + w / 2, o.y + (h - size) / 2}, faded(gold, alpha), words, 0.5f, false);
    ImGui::PopID();
    return now;
}

void Ui::row(const char* label, float column, float height, ImU32 color) {
    const ImVec2 at = ImGui::GetCursorPos();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    text(ImGui::GetWindowDrawList(), m_body, px(body), {o.x, o.y + px(height - body) / 2 - px(1)}, faded(color, ImGui::GetStyle().Alpha), label, 0, false);
    ImGui::SetCursorPos({at.x + px(column), at.y});
}

void Ui::section(const char* t, const std::string& more) {
    if (ImGui::GetCursorPosY() > px(120)) ImGui::Dummy({1, px(2)});
    ImGui::PushFont(m_title, px(strong));
    ImGui::TextColored(vec(gold), "%s", t);
    ImGui::PopFont();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float right = ImGui::GetWindowPos().x + ImGui::GetContentRegionMax().x, y = (a.y + b.y) / 2 + px(1), side = more.empty() ? 0 : wide(m_body, px(small), more) + px(14);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const Colour full = faded(goldDeep, 0.6f), none = faded(goldDeep, more.empty() ? 0.f : 0.6f);
    d->AddRectFilledMultiColor({b.x + px(14), y}, {right - side, y + px(1.5f)}, full, none, none, full);
    if (!more.empty()) text(d, m_body, px(small), {right, a.y + px(1)}, soft, more, 1, false);
}

void Ui::middle(const std::string& t, ImU32 color) {
    const float w = ImGui::CalcTextSize(t.c_str()).x;
    if (w < ImGui::GetContentRegionAvail().x) ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w) / 2);
    note(t, color);
}

void Ui::title(const char* t, float size) {
    ImGui::PushFont(m_title, px(size));
    const float w = ImGui::CalcTextSize(t).x;
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_Text, gold);
    ImGui::TextUnformatted(t);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    // A line that fades out to both sides, with a star in the middle
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float x = (a.x + b.x) / 2, y = b.y + px(2), half = px(150);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const Colour full = faded(goldDeep, 0.9f), none = faded(goldDeep, 0);
    d->AddRectFilledMultiColor({x - half, y}, {x - px(12), y + px(2)}, none, full, full, none);
    d->AddRectFilledMultiColor({x + px(12), y}, {x + half, y + px(2)}, full, none, none, full);
    d->AddNgonFilled({x, y + px(1)}, px(5), gold, 4);
    ImGui::Dummy({1, px(4)});
}
void Ui::heading(const char* t) {
    ImGui::PushFont(m_title, px(look::heading));
    ImGui::PushStyleColor(ImGuiCol_Text, gold);
    ImGui::TextUnformatted(t);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
void Ui::note(const std::string& t, ImU32 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(t.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

std::string Ui::fit(ImFont* f, float size, const std::string& s, float width) {
    if (wide(f, size, s) <= width) return s;
    std::string t = s;
    while (!t.empty() && wide(f, size, t + "...") > width) {
        while (!t.empty() && (t.back() & 0xC0) == 0x80) t.pop_back(); // a whole letter, not half of an umlaut
        if (!t.empty()) t.pop_back();
    }
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t + "...";
}

void Ui::text(ImDrawList* d, ImFont* f, float size, glm::vec2 pos, ImU32 col, const std::string& s, float alignX, bool outline) {
    ImVec2 e = f->CalcTextSizeA(size, FLT_MAX, 0, s.c_str());
    ImVec2 p{std::round(pos.x - e.x * alignX), std::round(pos.y)};
    if (outline) {
        const float a = float(col >> IM_COL32_A_SHIFT) / 255;
        float o = std::max(1.f, size / 14);
        if (size < px(strong)) { // small text turns muddy with a full outline: use a soft plate instead
            d->AddRectFilled({p.x - px(7), p.y - px(1)}, {p.x + e.x + px(7), p.y + e.y + px(1)}, faded(plateSoft, a), px(7));
        } else
            for (ImVec2 k : {ImVec2(-o, 0), ImVec2(o, 0), ImVec2(0, -o), ImVec2(0, o), ImVec2(o * 0.7f, o * 0.9f), ImVec2(-o * 0.7f, o * 0.9f)}) d->AddText(f, size, {p.x + k.x, p.y + k.y}, faded(ink, 0.82f * a), s.c_str());
    }
    d->AddText(f, size, p, col, s.c_str());
}

float Ui::keyText(ImDrawList* d, glm::vec2 pos, float size, float width, ImU32 col, const std::string& s, bool measure) {
    static constexpr std::pair<const char*, Action> names[] = {{"move", Action::Move}, {"cast", Action::Cast}, {"self", Action::SelfCast}, {"magick", Action::Magick}, {"clear", Action::Clear}, {"ping", Action::Ping}, {"emote", Action::Emote}, {"board", Action::Scoreboard}};
    struct Part { std::string text; bool key = false; Element element = Element::None; float width = 0; };
    const float space = size * 0.28f, line = size * 1.62f, pad = size * 0.36f, sign = size * 0.62f, alpha = float(col >> IM_COL32_A_SHIFT) / 255;
    glm::vec2 at{0, 0};
    for (size_t i = 0; i < s.size();) { // one word after the other. A key and the comma behind it are one word
        std::vector<Part> word;
        float w = 0;
        for (; i < s.size() && s[i] != ' ';) {
            Part p;
            const size_t end = s[i] == '{' ? s.find('}', i) : std::min(s.find_first_of(" {", i), s.size());
            if (s[i] == '{' && end != std::string::npos) {
                const std::string name = s.substr(i + 1, end - i - 1);
                Action a = Action::Water;
                p.element = elementFromName(name);
                if (p.element != Element::None) a = Action(int(p.element));
                else
                    for (auto [n, x] : names)
                        if (name == n) a = x;
                p.key = true;
                p.text = bindingName(m_settings.keys[size_t(a)]);
                p.width = wide(m_body, size, p.text) + 2 * pad + (p.element != Element::None ? 2 * sign + pad * 0.7f : 0);
                i = end + 1;
            } else {
                const size_t stop = end == std::string::npos ? s.size() : end;
                p.text = s.substr(i, stop - i);
                p.width = wide(m_body, size, p.text);
                i = stop;
            }
            w += p.width;
            word.push_back(p);
        }
        while (i < s.size() && s[i] == ' ') ++i;
        if (at.x > 0 && at.x + w > width) at = {0, at.y + line};
        for (const Part& p : word) {
            const glm::vec2 q = pos + at;
            if (d && p.key) {
                const Colour edge = p.element != Element::None ? of(p.element) : line;
                d->AddRectFilled({q.x, q.y - size * 0.10f}, {q.x + p.width, q.y + size * 1.28f}, faded(raised, alpha), size * 0.3f);
                d->AddRect({q.x, q.y - size * 0.10f}, {q.x + p.width, q.y + size * 1.28f}, faded(edge, alpha), size * 0.3f, std::max(1.f, px(1.5f)));
                float x = q.x + pad;
                if (p.element != Element::None) {
                    icon(d, p.element, {x + sign, q.y + size * 0.59f}, sign, alpha);
                    x += 2 * sign + pad * 0.7f;
                }
                d->AddText(m_body, size, {x, q.y}, faded(white, alpha), p.text.c_str());
            } else if (d) d->AddText(m_body, size, {q.x, q.y}, col, p.text.c_str());
            at.x += p.width;
        }
        at.x += space;
    }
    return measure ? std::max(0.f, at.x - space) : at.y + line;
}
void Ui::tick(ImDrawList* d, glm::vec2 c, float r) {
    const ImVec2 p[] = {{c.x - r * 0.6f, c.y}, {c.x - r * 0.1f, c.y + r * 0.5f}, {c.x + r * 0.7f, c.y - r * 0.6f}};
    d->AddPolyline(p, 3, good, 0, r * 0.34f);
}
void Ui::keyNote(const std::string& s, ImU32 col) {
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = keyText(ImGui::GetWindowDrawList(), {o.x, o.y + px(3)}, px(body), w, col, s);
    ImGui::Dummy({w, h});
}

// ---------------------------------------------------------------- grounds and frames

void Ui::plate(ImDrawList* d, const Box& b, ImU32 fill, ImU32 edge, float round) {
    d->AddRectFilled({b.x0, b.y0}, {b.x1, b.y1}, fill, px(round));
    if (const float h = b.height(), a = float(fill >> IM_COL32_A_SHIFT) / 255; h > px(40) && a > 0.5f) { // lit from above, darker at the foot, like the panels
        const float in = px(round) * 0.45f, top = px(2);
        const Colour light = faded(white, 0.085f * a), dark = faded(night, 0.42f * a);
        d->AddRectFilledMultiColor({b.x0 + in, b.y0 + top}, {b.x1 - in, b.y0 + h * 0.55f}, light, light, faded(white, 0), faded(white, 0));
        d->AddRectFilledMultiColor({b.x0 + in, b.y1 - h * 0.35f}, {b.x1 - in, b.y1 - top}, faded(night, 0), faded(night, 0), dark, dark);
        d->AddLine({b.x0 + px(round) * 0.8f, b.y0 + px(2.2f)}, {b.x1 - px(round) * 0.8f, b.y0 + px(2.2f)}, faded(white, 0.16f * a), px(1.2f));
    }
    if (edge >> IM_COL32_A_SHIFT) d->AddRect({b.x0, b.y0}, {b.x1, b.y1}, edge, px(round), px(1.4f));
}

void Ui::bar(ImDrawList* d, const Box& b, float part, ImU32 col, float trail, bool fromRight) {
    const float h = b.height(), r = std::min(h * 0.5f, px(7)), a = float(col >> IM_COL32_A_SHIFT) / 255, w = b.width();
    d->AddRectFilled({b.x0, b.y0}, {b.x1, b.y1}, faded(night, 0.92f * a), r);
    d->AddLine({b.x0 + r, b.y0 + px(1)}, {b.x1 - r, b.y0 + px(1)}, faded(rgba(0, 0, 0), 0.55f * a), px(1.5f)); // a groove
    auto at = [&](float k, Colour c) -> Box {
        const Box f = fromRight ? Box{b.x1 - w * k, b.y0, b.x1, b.y1} : Box{b.x0, b.y0, b.x0 + w * k, b.y1};
        d->AddRectFilled({f.x0, f.y0}, {f.x1, f.y1}, c, std::min(r, f.width() * 0.5f));
        return f;
    };
    if (trail > part + 0.005f) at(std::min(trail, 1.f), faded(healthLost, a));
    if (part <= 0.01f) return;
    const Box f = at(std::min(part, 1.f), mixed(col, rgba(0, 0, 0, int(255 * a)), 0.30f)); // the dark foot
    const float in = std::min(r, f.width() * 0.5f);
    d->AddRectFilled({f.x0, f.y0}, {f.x1, f.y1 - h * 0.24f}, col, in);
    if (f.width() > 3 * r) d->AddRectFilled({f.x0 + r * 0.7f, f.y0 + h * 0.13f}, {f.x1 - r * 0.7f, f.y0 + h * 0.34f}, faded(white, 0.34f * a), h * 0.1f); // a shine
}

void Ui::frame(ImDrawList* d, const Box& b) {
    const float r = px(16);
    for (int i = 5; i > 0; --i) d->AddRect({b.x0 - px(float(i) * 3), b.y0 - px(float(i) * 3)}, {b.x1 + px(float(i) * 3), b.y1 + px(float(i) * 3)}, faded(night, 0.10f), r + px(float(i) * 3), px(6)); // a soft shadow
    d->AddRectFilled({b.x0, b.y0}, {b.x1, b.y1}, faded(panel, 0.97f), r);
    // Light falls in from above
    const float glow = std::min(px(220), b.height() * 0.5f);
    d->AddRectFilledMultiColor({b.x0 + px(5), b.y0 + r}, {b.x1 - px(5), b.y0 + r + glow}, faded(raised, 0.45f), faded(raised, 0.45f), faded(raised, 0), faded(raised, 0));
    d->AddRectFilled({b.x0 + px(5), b.y0 + px(5)}, {b.x1 - px(5), b.y0 + r}, faded(raised, 0.45f), r - px(5), ImDrawFlags_RoundCornersTop);
    d->AddRect({b.x0, b.y0}, {b.x1, b.y1}, goldDeep, r, px(2.2f));
    const float in = px(8);
    d->AddRect({b.x0 + in, b.y0 + in}, {b.x1 - in, b.y1 - in}, faded(goldDeep, 0.32f), r - px(5), px(1.2f));
    // A small rune in every corner
    for (int i = 0; i < 4; ++i) {
        const float sx = i % 2 ? -1.f : 1.f, sy = i / 2 ? -1.f : 1.f;
        const glm::vec2 c{(i % 2 ? b.x1 : b.x0) + sx * px(17), (i / 2 ? b.y1 : b.y0) + sy * px(17)};
        d->AddCircleFilled(im(c), px(8), panel, 16);
        d->AddCircle(im(c), px(6.5f), faded(gold, 0.75f), 16, px(1.3f));
        d->AddNgonFilled(im(c), px(3), faded(gold, 0.9f), 4);
        d->AddLine({c.x + sx * px(11), c.y}, {c.x + sx * px(30), c.y}, faded(gold, 0.55f), px(1.3f));
        d->AddLine({c.x, c.y + sy * px(11)}, {c.x, c.y + sy * px(30)}, faded(gold, 0.55f), px(1.3f));
    }
}

void Ui::ring(ImDrawList* d, glm::vec2 c, float r, float part, ImU32 col, float thick) {
    if (part <= 0) return;
    if (part >= 0.999f) return d->AddCircle(im(c), r, col, 40, thick);
    d->PathArcTo(im(c), r, -kPi / 2 + 2 * kPi * (1 - part), 1.5f * kPi, 40);
    d->PathStroke(col, 0, thick);
}

// ---------------------------------------------------------------- symbols

// Same silhouettes as in particle.frag.
void Ui::icon(ImDrawList* d, Element e, glm::vec2 c, float r, float alpha) {
    const Colour col = faded(of(e), alpha);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y - y * r); };
    auto thick = [&](float w) { return std::max(1.5f, w * r); };
    switch (e) {
    case Element::Water:
        d->AddCircleFilled(P(0, -0.25f), 0.55f * r, col, 20);
        d->AddTriangleFilled(P(-0.5f, -0.03f), P(0, 0.9f), P(0.5f, -0.03f), col);
        break;
    case Element::Life:
        d->AddRectFilled(P(-0.24f, 0.8f), P(0.24f, -0.8f), col, r * 0.1f);
        d->AddRectFilled(P(-0.8f, 0.24f), P(0.8f, -0.24f), col, r * 0.1f);
        break;
    case Element::Shield: d->AddNgon({c.x, c.y}, 0.72f * r, col, 6, thick(0.3f)); break;
    case Element::Cold:
        for (int i = 0; i < 3; ++i) {
            float a = float(i) * kPi / 3 + kPi / 6;
            d->AddLine(P(std::cos(a) * 0.85f, std::sin(a) * 0.85f), P(-std::cos(a) * 0.85f, -std::sin(a) * 0.85f), col, thick(0.22f));
        }
        break;
    case Element::Lightning: {
        ImVec2 z[] = {P(0.3f, 0.9f), P(-0.32f, 0.02f), P(0.28f, 0.1f), P(-0.3f, -0.9f)};
        d->AddPolyline(z, 4, col, 0, thick(0.27f));
        break;
    }
    case Element::Arcane: {
        ImVec2 s[8];
        for (int i = 0; i < 8; ++i) {
            float a = kPi / 2 - float(i) * kPi / 4, k = i % 2 ? 0.3f : 0.95f;
            s[i] = P(std::cos(a) * k, std::sin(a) * k);
        }
        d->AddConcavePolyFilled(s, 8, col);
        break;
    }
    case Element::Earth: d->AddNgonFilled({c.x, c.y}, 0.78f * r, col, 5); break;
    case Element::Fire:
        d->AddCircleFilled(P(0, -0.32f), 0.52f * r, col, 20);
        d->AddTriangleFilled(P(-0.5f, -0.2f), P(0.18f, 0.95f), P(0.5f, -0.2f), col);
        d->AddTriangleFilled(P(-0.52f, -0.25f), P(-0.38f, 0.45f), P(0.1f, -0.2f), col);
        break;
    case Element::Steam: d->AddCircle({c.x, c.y}, 0.58f * r, col, 20, thick(0.34f)); break;
    case Element::Ice: {
        ImVec2 q[] = {P(0, 0.95f), P(0.42f, 0), P(0, -0.95f), P(-0.42f, 0)};
        d->AddConvexPolyFilled(q, 4, col);
        break;
    }
    default: break;
    }
}
void Ui::slot(ImDrawList* d, Element e, glm::vec2 c, float r, float alpha) {
    const float round = r * 0.35f;
    d->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, faded(look::plate, alpha), round);
    if (e == Element::None) {
        d->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, faded(line, 0.85f * alpha), round, std::max(1.f, r * 0.07f));
        d->AddNgonFilled({c.x, c.y}, r * 0.14f, faded(line, 0.7f * alpha), 4);
        return;
    }
    d->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, faded(of(e), alpha), round, std::max(1.f, r * 0.1f));
    icon(d, e, c, r * 0.68f, alpha);
}
float Ui::mix(ImDrawList* d, const ElementSet& s, glm::vec2 left, float r, float alpha, bool magick) {
    const float step = 2.2f * r, w = s.n ? float(s.n - 1) * step + 2 * r : 0;
    if (!d) return w;
    for (int i = 0; i < s.n; ++i) slot(d, s.e[size_t(i)], {left.x + r + float(i) * step, left.y}, r, alpha);
    if (magick && s.n) d->AddRect({left.x - px(3), left.y - r - px(3)}, {left.x + w + px(3), left.y + r + px(3)}, faded(gold, alpha), r * 0.45f, px(1.8f));
    return w;
}

void Ui::teamSign(ImDrawList* d, int team, glm::vec2 c, float r, ImU32 col) {
    if (team == kSpectators) { // an eye
        const float w = r * 1.1f, turn = std::asin(w / (r * 1.45f)), down = r * 1.45f * std::cos(turn);
        for (float side : {-1.f, 1.f}) {
            const float middle = side * kPi / 2;
            d->PathArcTo({c.x, c.y - side * down}, r * 1.45f, middle - turn, middle + turn, 16);
            d->PathStroke(col, 0, r * 0.2f);
        }
        d->AddCircleFilled(im(c), r * 0.34f, col, 16);
        return;
    }
    if (look::side(team) == 0) { // a moon. The signs go with the colours
        constexpr int n = 14;
        ImVec2 p[2 * n];
        for (int i = 0; i < n; ++i) {
            const float k = float(i) / (n - 1), a = 0.72f + (2 * kPi - 1.44f) * k; // around the outside, and back along the inside
            p[i] = {c.x + r * std::cos(a - 0.35f), c.y + r * std::sin(a - 0.35f)};
        }
        const glm::vec2 from{p[n - 1].x, p[n - 1].y}, to{p[0].x, p[0].y}, mid = (from + to) * 0.5f, out = glm::normalize(c - mid);
        for (int i = 0; i < n; ++i) {
            const float k = float(i) / (n - 1);
            const glm::vec2 q = glm::mix(from, to, k) + out * (std::sin(k * kPi) * r * 0.95f);
            p[n + i] = im(q);
        }
        d->AddConcavePolyFilled(p, 2 * n, col);
        return;
    }
    d->AddCircleFilled(im(c), r * 0.5f, col, 20);
    for (int i = 0; i < 8; ++i) {
        const glm::vec2 a = dirFromAngle(float(i) * kPi / 4), side{-a.y, a.x};
        d->AddTriangleFilled(im(c + a * r), im(c + a * r * 0.62f + side * r * 0.17f), im(c + a * r * 0.62f - side * r * 0.17f), col);
    }
}

void Ui::effectSign(ImDrawList* d, const Effect& e, glm::vec2 c, float r) {
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    switch (e.kind) {
    case Effect::Kind::Haste: // two chevrons
        for (float x : {-0.45f, 0.25f}) {
            const ImVec2 p[] = {P(x - 0.2f, -0.65f), P(x + 0.35f, 0), P(x - 0.2f, 0.65f)};
            d->AddPolyline(p, 3, gold, 0, r * 0.32f);
        }
        break;
    case Effect::Kind::Safe: // a bubble
        d->AddCircle(im(c), r * 0.75f, team(side(0)).text, 24, r * 0.2f);
        d->PathArcTo(im(c), r * 0.42f, kPi, 1.5f * kPi, 10);
        d->PathStroke(white, 0, r * 0.16f);
        break;
    case Effect::Kind::Resist: {
        const ImVec2 shape[] = {P(-0.95f, -0.9f), P(0.95f, -0.9f), P(0.95f, 0.2f), P(0, 1.05f), P(-0.95f, 0.2f)};
        ElementSet s;
        for (int i = 0; i < kElementCount; ++i)
            if (e.mask >> i & 1) s.add(Element(i));
        d->AddPolyline(shape, 5, s.n ? of(s.e[0]) : of(Element::Shield), ImDrawFlags_Closed, r * 0.17f);
        if (e.mask & kWardTwice) { // one more around it: the strong one
            const ImVec2 outer[] = {P(-1.28f, -1.2f), P(1.28f, -1.2f), P(1.28f, 0.35f), P(0, 1.45f), P(-1.28f, 0.35f)};
            d->AddPolyline(outer, 5, s.n ? of(s.e[0]) : of(Element::Shield), ImDrawFlags_Closed, r * 0.13f);
        }
        if (s.n == 1) icon(d, s.e[0], {c.x, c.y - r * 0.1f}, r * 0.6f);
        else
            for (int i = 0; i < s.n; ++i) icon(d, s.e[size_t(i)], {c.x + (float(i) - float(s.n - 1) / 2) * r * 0.75f, c.y - r * 0.15f}, r * 0.4f);
        break;
    }
    default: icon(d, effectElement(e.kind), c, r); break;
    }
}

void Ui::pingSign(ImDrawList* d, Signal s, glm::vec2 c, float r) {
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    static constexpr Colour cols[kPings] = {gold, bad, good, warn, rgba(150, 190, 255)};
    const Colour col = isPing(s) ? cols[size_t(s)] : soft;
    d->AddCircleFilled(im(c), r, look::plate, 28);
    d->AddCircle(im(c), r, col, 28, r * 0.12f);
    switch (s) {
    case Signal::Look: { // an eye
        constexpr int n = 9;
        ImVec2 p[2 * n];
        for (int i = 0; i < n; ++i) {
            const float x = -0.66f + 1.32f * float(i) / (n - 1), y = 0.38f * std::cos(x / 0.66f * kPi / 2);
            p[i] = P(x, -y), p[2 * n - 1 - i] = P(x, y);
        }
        d->AddPolyline(p, 2 * n, col, ImDrawFlags_Closed, r * 0.13f);
        d->AddCircleFilled(im(c), r * 0.2f, col, 14);
        break;
    }
    case Signal::Danger:
        d->AddRectFilled(P(-0.13f, -0.62f), P(0.13f, 0.16f), col, r * 0.1f);
        d->AddCircleFilled(P(0, 0.46f), r * 0.16f, col, 14);
        break;
    case Signal::Help:
        d->AddRectFilled(P(-0.17f, -0.6f), P(0.17f, 0.6f), col, r * 0.08f);
        d->AddRectFilled(P(-0.6f, -0.17f), P(0.6f, 0.17f), col, r * 0.08f);
        break;
    case Signal::Attack: // two swords
        for (float x : {-1.f, 1.f}) {
            d->AddLine(P(-0.5f * x, -0.55f), P(0.42f * x, 0.42f), col, r * 0.15f);
            d->AddLine(P(0.14f * x, 0.48f), P(0.48f * x, 0.12f), col, r * 0.13f);
        }
        break;
    case Signal::Defend: {
        const ImVec2 p[] = {P(-0.48f, -0.5f), P(0, -0.62f), P(0.48f, -0.5f), P(0.42f, 0.18f), P(0, 0.62f), P(-0.42f, 0.18f)};
        d->AddConvexPolyFilled(p, 6, col);
        break;
    }
    default: break;
    }
}

// The caster at the left, what comes out to the right, or both in the middle
void Ui::shapeSign(ImDrawList* d, SpellShape s, const ElementSet& set, glm::vec2 c, float r, bool circle) {
    Element first = Element::None, second = Element::None; // the colours: what shapes the spell, and what comes along
    for (Element e : {Element::Earth, Element::Ice, Element::Arcane, Element::Life, Element::Lightning, Element::Fire, Element::Steam, Element::Water, Element::Cold})
        if (set.has(e)) (first == Element::None ? first : second) = e, second = second == Element::None && first != e ? e : second;
    const Colour a = first == Element::None ? of(Element::Shield) : of(first), b = second == Element::None ? a : of(second), shield = of(Element::Shield);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    auto wizard = [&](float x) { // seen from above: a hat
        d->AddCircleFilled(P(x, 0), r * 0.2f, faded(soft, 0.95f), 20);
        d->AddCircleFilled(P(x, 0), r * 0.09f, panel, 12);
    };
    switch (s) {
    case SpellShape::Rock:
        wizard(-1.5f);
        for (int i = 0; i < 4; ++i) d->AddCircleFilled(P(-0.9f + 0.42f * float(i), 0), r * (0.05f + 0.035f * float(i)), faded(a, 0.25f + 0.13f * float(i)), 12);
        d->AddNgonFilled(P(1.05f, 0), r * 0.42f, a, 7);
        if (b != a) d->AddCircle(P(1.05f, 0), r * 0.62f, faded(b, 0.8f), 24, r * 0.09f);
        break;
    case SpellShape::Shards:
        wizard(-1.5f);
        for (int i = -2; i <= 2; ++i) {
            const float t = float(i) * 0.24f, x = std::cos(t), y = std::sin(t);
            const ImVec2 q[] = {P(-1.5f + 2.9f * x, 2.9f * y), P(-1.5f + 2.45f * x - 0.09f * y, 2.45f * y + 0.09f * x), P(-1.5f + 2.05f * x, 2.05f * y), P(-1.5f + 2.45f * x + 0.09f * y, 2.45f * y - 0.09f * x)};
            d->AddConvexPolyFilled(q, 4, i % 2 ? b : a);
            d->AddLine(P(-1.5f + 0.7f * x, 0.7f * y), P(-1.5f + 1.9f * x, 1.9f * y), faded(a, 0.25f), r * 0.05f);
        }
        break;
    case SpellShape::Beam:
        wizard(-1.5f);
        d->AddLine(P(-1.2f, 0), P(1.6f, 0), faded(a, 0.3f), r * 0.42f);
        d->AddLine(P(-1.2f, 0), P(1.6f, 0), a, r * 0.2f);
        d->AddLine(P(-1.2f, 0), P(1.6f, 0), mixed(b, white, 0.6f), r * 0.07f);
        break;
    case SpellShape::Lightning: {
        wizard(-1.5f);
        const ImVec2 z[] = {P(-1.2f, 0), P(-0.8f, -0.25f), P(-0.55f, 0.15f), P(-0.05f, -0.1f), P(0.3f, 0.3f), P(0.55f, -0.35f), P(1.2f, -0.55f)};
        d->AddPolyline(z, 7, faded(a, 0.35f), 0, r * 0.26f);
        d->AddPolyline(z, 7, a, 0, r * 0.1f);
        d->AddCircle(P(0.0f, -0.08f), r * 0.17f, soft, 16, r * 0.06f);
        d->AddCircle(P(1.3f, -0.58f), r * 0.17f, soft, 16, r * 0.06f);
        break;
    }
    case SpellShape::Spray:
        wizard(-1.5f);
        for (int i = 0; i < 26; ++i) {
            const float t = std::fmod(float(i) * 0.381966f, 1.f), way = 0.5f + 2.3f * std::sqrt(float(i + 1) / 26), turn = (t - 0.5f) * 0.62f;
            d->AddCircleFilled(P(-1.5f + way * std::cos(turn), way * std::sin(turn)), r * (0.07f + 0.035f * way), faded(i % 3 ? a : b, 0.95f - 0.22f * way), 12);
        }
        break;
    case SpellShape::Barrier: case SpellShape::Wall: case SpellShape::StormWall: {
        if (circle) {
            wizard(0);
            d->AddCircle(P(0, 0), r * 0.9f, faded(shield, 0.35f), 40, r * 0.3f);
            d->AddCircle(P(0, 0), r * 0.9f, shield, 40, r * 0.12f);
            break;
        }
        wizard(-0.6f);
        if (s == SpellShape::Barrier) {
            for (bool glow : {true, false}) {
                d->PathArcTo(P(-0.6f, 0), r, -kPi / 2, kPi / 2, 24);
                d->PathStroke(faded(shield, glow ? 0.35f : 1.f), 0, r * (glow ? 0.32f : 0.12f));
            }
            const ImVec2 back[] = {P(1.6f, -0.6f), P(0.5f, 0), P(1.6f, 0.6f)};
            d->AddPolyline(back, 3, faded(of(Element::Arcane), 0.8f), 0, r * 0.07f);
        } else
            for (int i = -2; i <= 2; ++i) {
                const glm::vec2 t = dirFromAngle(float(i) * kPi / 5);
                if (s == SpellShape::Wall) d->AddNgonFilled(P(-0.6f + t.x, t.y), r * 0.29f, i % 2 ? mixed(a, night, 0.25f) : a, 6);
                else d->AddCircle(P(-0.6f + t.x, t.y), r * 0.2f, i % 2 ? b : a, 14, r * 0.1f);
            }
        break;
    }
    case SpellShape::Mines:
        wizard(-0.6f);
        for (int i = -2; i <= 2; ++i) {
            const float x = -0.6f + std::cos(float(i) * kPi / 5), y = std::sin(float(i) * kPi / 5);
            d->AddCircleFilled(P(x, y), r * 0.21f, faded(b, 0.35f), 18);
            d->AddCircle(P(x, y), r * 0.21f, b, 18, r * 0.06f);
            d->AddCircleFilled(P(x, y), r * 0.08f, a, 12);
        }
        break;
    case SpellShape::Burst:
        wizard(0);
        d->AddCircleFilled(P(0, 0), r * 0.98f, faded(a, 0.16f), 40);
        for (int i = 0; i < 12; ++i) {
            const glm::vec2 t = dirFromAngle(float(i) * kPi / 6);
            d->AddLine(P(t.x * 0.42f, t.y * 0.42f), P(t.x * 0.82f, t.y * 0.82f), i % 2 ? b : a, r * 0.1f);
        }
        d->AddCircle(P(0, 0), r * 0.98f, a, 40, r * 0.07f);
        break;
    case SpellShape::Self:
        wizard(0);
        for (int i = 0; i < 6; ++i) {
            const glm::vec2 t = dirFromAngle(float(i) * kPi / 3 + 0.5f);
            const ImVec2 q[] = {P(t.x * 0.36f, t.y * 0.36f), P(t.x * 0.75f - t.y * 0.14f, t.y * 0.75f + t.x * 0.14f), P(t.x * 0.75f + t.y * 0.14f, t.y * 0.75f - t.x * 0.14f)};
            d->AddTriangleFilled(q[0], q[1], q[2], i % 2 ? b : a);
        }
        break;
    case SpellShape::Shield:
        wizard(0);
        d->AddCircleFilled(P(0, 0), r * 0.72f, faded(first == Element::None ? shield : a, 0.2f), 32);
        d->AddCircle(P(0, 0), r * 0.72f, first == Element::None ? shield : a, 32, r * 0.1f);
        d->AddCircle(P(0, 0), r * 0.9f, faded(shield, 0.6f), 32, r * 0.05f);
        break;
    case SpellShape::Magick: {
        d->AddCircle(P(0, 0), r * 0.85f, gold, 32, r * 0.07f);
        ImVec2 q[10];
        for (int i = 0; i < 10; ++i) {
            const float t = -kPi / 2 + float(i) * kPi / 5, k = i % 2 ? 0.3f : 0.72f;
            q[i] = P(std::cos(t) * k, std::sin(t) * k);
        }
        d->AddConcavePolyFilled(q, 10, goldLit);
        break;
    }
    default: break;
    }
}

} // namespace wz
