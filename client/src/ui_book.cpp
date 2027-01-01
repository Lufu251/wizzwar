#include "log.hpp"
#include "ui.hpp"
#include <bit>
#include <format>

// The spellbook, and choosing magicks. All numbers come from the rules, see mixture.hpp
namespace wz {

using namespace look;
using enum Element;

static std::string capital(std::string s) {
    if (!s.empty()) s[0] = char(std::toupper(s[0]));
    return s;
}

std::string Ui::countdownTitle(const char* otherwise) const {
    const std::optional<double> startsIn = m_session.state == Session::State::Lobby ? m_session.startsIn() : std::nullopt;
    return startsIn ? std::format("The match starts in {}", std::max(0, int(std::ceil(*startsIn)))) : otherwise;
}

const GameData* Ui::rules() {
    if (m_session.state != Session::State::Offline && m_session.rules) return m_session.rules.get();
    if (!m_ownRulesRead) {
        m_ownRulesRead = true;
        try {
            m_ownRules = std::make_unique<GameData>(parseGameData(loadBalanceText(m_mapDir.parent_path() / "balance")));
        } catch (const std::exception& e) {
            logInfo("the rules cannot be shown: {}", e.what());
        }
    }
    return m_ownRules.get();
}
MagickSet Ui::taken() {
    const GameData* gd = rules();
    return gd ? gd->allowedMagicks(m_settings.magicks) : m_settings.magicks;
}

// ---------------------------------------------------------------- magicks to take along

void Ui::magickRow(const char* label, bool look, float column) { // look: with a button for the looks of the wizard
    const GameData* gd = rules();
    if (!gd) return;
    const float w = look ? 160 : 120, h = 40, top = ImGui::GetCursorPosY(), left = ImGui::GetCursorPosX();
    row(label, 0, h);
    // Its elements and its name, one magick after the other, in as many lines as it takes
    const float x0 = left + (column > 0 ? px(column) : wide(m_body, px(body), label) + px(24)), x1 = ImGui::GetContentRegionMax().x - px((look ? 2 * w + 10 : w) + 14), line = px(36), r = px(13);
    const ImVec2 window = ImGui::GetWindowPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    float x = x0, y = top + px(5);
    const MagickSet set = taken();
    for (int i = 0; i < kMagickCount; ++i) {
        if (!hasMagick(set, Magick(i))) continue;
        const ElementSet& e = gd->magickElements[size_t(i)];
        const float icons = mix(nullptr, e, {}, r) + px(8), all = icons + wide(m_body, px(small), magickName(Magick(i)));
        if (x > x0 && x + all > x1) x = x0, y += line;
        const glm::vec2 at{window.x + x, window.y - ImGui::GetScrollY() + y + px(15)};
        mix(d, e, at, r);
        text(d, m_body, px(small), {at.x + icons, at.y - px(10)}, gold, magickName(Magick(i)), 0, false);
        x += all + px(24);
    }
    if (!set) text(d, m_body, px(small), {window.x + x0, window.y - ImGui::GetScrollY() + y + px(5)}, warn, "None", 0, false);
    ImGui::SetCursorPosY(y + line);
    const float end = ImGui::GetCursorPosY();
    if (look) {
        ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - px(w), top});
        if (button("Your wizard", {w, h})) trail.open(Screen::Wizard);
    }
    ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - px(look ? 2 * w + 10 : w), top});
    if (button("Change###magicks", {w, h})) trail.open(Screen::Magicks);
    ImGui::SetCursorPos({left, std::max(end, ImGui::GetCursorPosY())});
    ImGui::Dummy({0, 0});
}

constexpr glm::vec2 kMagickCard{286, 164};
bool Ui::magickCard(Magick m, const GameData& gd, bool chosen, bool room) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const glm::vec2 o{corner.x, corner.y}, s{px(kMagickCard.x), px(kMagickCard.y)};
    const bool clicked = this->card(magickName(m), kMagickCard, chosen, chosen || room);
    const ElementSet& e = gd.magickElements[size_t(m)];
    mix(d, e, o + glm::vec2(px(inside), px(32)), px(17));
    text(d, m_body, px(small), o + glm::vec2(s.x - px(inside), px(22)), soft, std::format("{:.0f} s", gd.magickCooldown[size_t(m)]), 1, false);
    text(d, m_title, px(strong), o + glm::vec2(px(inside), px(58)), chosen ? goldLit : white, magickName(m), 0, false);
    std::string t = magickText(m);
    t[0] = char(std::toupper(t[0]));
    d->AddText(m_body, px(small), im(o + glm::vec2(px(inside), px(90))), chosen ? bright : soft, t.c_str(), nullptr, s.x - px(2 * inside - 4));
    if (chosen) { // a tick, so that it is not only the colour
        const ImVec2 c{o.x + s.x - px(24), o.y + px(70)}, tick[] = {{c.x - px(6), c.y}, {c.x - px(1), c.y + px(5)}, {c.x + px(7), c.y - px(6)}};
        d->AddCircleFilled(c, px(13), gold, 24);
        d->AddPolyline(tick, 3, onGold, 0, px(3));
    }
    return clicked;
}

// Before a fight: which magicks to take along
void Ui::chooseMagicks() {
    const GameData* gd = rules();
    if (!gd) return void(back());
    if (beginPanel("##magicks", 1260, 0)) {
        title(countdownTitle("Choose your magicks").c_str());
        MagickSet set = taken();
        const int n = std::popcount(set), slots = gd->magickSlots;
        keyNote(std::format("{} of {} chosen. ", n, slots) + (n < slots ? "Click a magick to take it along." : "Click one of yours to make room for another.") + " In a fight, queue its elements and press {magick}. The seconds say how long you wait until the next one.");
        for (int i = 0; i < kMagickCount; ++i) {
            if (i % 4) ImGui::SameLine(0, px(gap));
            if (!magickCard(Magick(i), *gd, hasMagick(set, Magick(i)), n < slots)) continue;
            m_settings.magicks = MagickSet(set ^ magickBit(Magick(i)));
            settingsChanged = true;
        }
        ImGui::Spacing();
        if (m_session.state == Session::State::Match && m_session.matchInfo.mode != Mode::Sandbox) note("Counts from the next match on.");
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2 / m_scale;
        if (button("Spellbook", {half, 56})) trail.open(Screen::Spellbook);
        ImGui::SameLine();
        if (button("Done", {half, 56}, true)) back();
    }
    endPanel();
}

// ---------------------------------------------------------------- the spellbook

void Ui::spellbook() {
    if (!beginPanel("##book", 1240, 1000)) return endPanel();
    title(countdownTitle("Spellbook").c_str());
    static constexpr const char* names[] = {"Mixing table", "Elements", "Magicks", "Effects", "How to cast"};
    const bool other = tabs(names, 5, m_bookTab);
    ImGui::BeginChild("body", {0, -px(72)}, ImGuiChildFlags_NavFlattened);
    if (other) ImGui::SetScrollY(0);
    if (const GameData* gd = rules()) {
        if (m_bookTab == 0) bookMix(*gd);
        else if (m_bookTab == 1) bookElements(*gd);
        else if (m_bookTab == 2) bookMagicks(*gd);
        else if (m_bookTab == 3) bookEffects(*gd);
        else bookBasics();
    } else note("The rules are missing or damaged: the folder data/balance next to the game.", bad);
    ImGui::Dummy({1, 1});
    ImGui::EndChild();
    if (button("Close", {-1, 56}, true)) back();
    endPanel();
}

// One way to cast the mix: a drawing, a name and what it does
void Ui::outcomeCard(const Outcome& r, const ElementSet& s, const char* how, glm::vec2 size) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float w = px(size.x), h = px(size.y), pad = px(inside);
    plate(d, {o.x, o.y, o.x + w, o.y + h}, look::card, lineSoft);
    keyText(d, {o.x + pad, o.y + px(12)}, px(small), w - 2 * pad, soft, how);
    d->AddRectFilled({o.x + pad, o.y + px(50)}, {o.x + w - pad, o.y + px(160)}, ink, px(cornerSmall));
    shapeSign(d, r.shape, s, {o.x + w / 2, o.y + px(105)}, px(48), r.circle);
    text(d, m_title, px(strong), {o.x + pad, o.y + px(170)}, gold, fit(m_title, px(strong), r.name, w - 2 * pad), 0, false);
    float y = o.y + px(205);
    const size_t numbers = size_t(r.damage >= 0.5f) + size_t(r.healing >= 0.5f); // these come first
    const float room = w - 2 * pad - px(18);
    auto needs = [&](float size) { // with this size of the text
        float all = 0;
        for (const std::string& f : r.facts) all += m_body->CalcTextSizeA(size, FLT_MAX, room, f.c_str()).y + px(4);
        return all;
    };
    const float letters = y + needs(px(strong)) <= o.y + h - px(6) ? px(strong) : y + needs(px(body)) <= o.y + h - px(6) ? px(body) : px(small);
    for (size_t i = 0; i < r.facts.size(); ++i) {
        const float tall = m_body->CalcTextSizeA(letters, FLT_MAX, room, r.facts[i].c_str()).y;
        if (y + tall > o.y + h - px(6)) break;
        d->AddNgonFilled({o.x + pad + px(5), y + letters * 0.55f}, px(4), i < numbers ? gold : line, 4);
        d->AddText(m_body, letters, {o.x + pad + px(18), y}, i < numbers ? white : bright, r.facts[i].c_str(), nullptr, room);
        y += tall + px(4);
    }
    ImGui::Dummy({w, h});
}

void Ui::bookMix(const GameData& gd) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float full = ImGui::GetContentRegionAvail().x / m_scale;
    // The elements to choose from
    const float tile = (full - 7 * gap) / 8;
    for (int i = 0; i < kBasicElementCount; ++i) {
        if (i) ImGui::SameLine(0, px(gap));
        const ImVec2 o = ImGui::GetCursorScreenPos();
        if (this->card(elementName(Element(i)), {tile, 84}, false)) pushElement(m_bookMix, Element(i));
        icon(d, Element(i), {o.x + px(tile / 2), o.y + px(32)}, px(21));
        text(d, m_body, px(small), {o.x + px(tile / 2), o.y + px(57)}, white, capital(elementName(Element(i))), 0.5f, false);
    }
    // What is in the pot
    ImVec2 o = ImGui::GetCursorScreenPos();
    const float r = px(27), mid = o.y + px(36), middle = o.x + px(full) / 2;
    for (int i = 0; i < kQueueSize; ++i) slot(d, i < m_bookMix.n ? m_bookMix.e[size_t(i)] : None, {middle + float(i - 1) * r * 2.25f, mid}, r);
    if (!m_bookMix.empty()) {
        ImGui::SetCursorScreenPos({middle + r * 4, mid - px(22)});
        if (button("Start over", {150, 44})) m_bookMix.clear();
    }
    ImGui::SetCursorScreenPos({o.x, o.y + px(76)});
    ImGui::Dummy({1, 1});

    if (m_bookMix.empty()) {
        note("Click up to three elements to see what comes out. Or begin with one of these:");
        struct Idea { std::vector<Element> elements; bool self = false; };
        static const Idea ideas[] = {
            {{Fire, Arcane}}, {{Water, Cold}}, {{Earth, Fire}}, {{Lightning, Lightning}}, {{Shield, Earth}}, {{Shield, Arcane, Fire}}, {{Arcane, Cold}, true}, {{Life, Life}, true}, {{Shield, Fire}, true}};
        const float w = (full - 2 * gap) / 3;
        int n = 0;
        for (const auto& [elements, self] : ideas) {
            ElementSet s;
            for (Element e : elements) pushElement(s, e);
            if (s.empty()) continue;
            const Outcome r = self ? castOnSelf(s, gd) : castForward(s, gd);
            if (n % 3) ImGui::SameLine(0, px(gap));
            const ImVec2 c = ImGui::GetCursorScreenPos();
            ImGui::PushID(n++);
            if (this->card("idea", {w, 132}, false)) m_bookMix = s;
            ImGui::PopID();
            shapeSign(d, r.shape, s, {c.x + px(72), c.y + px(66)}, px(32));
            float x = c.x + px(144);
            for (size_t i = 0; i < elements.size(); ++i) slot(d, elements[i], {x + px(15) + float(i) * px(34), c.y + px(32)}, px(15));
            text(d, m_title, px(body), {x, c.y + px(56)}, white, fit(m_title, px(body), r.name, px(w - 156)), 0, false);
            if (!r.facts.empty()) d->AddText(m_body, px(small), {x, c.y + px(82)}, soft, r.facts[0].c_str(), nullptr, px(w - 152));
        }
        return;
    }
    const float w = (full - gap) / 2, h = 400;
    outcomeCard(castForward(m_bookMix, gd), m_bookMix, "Forward: {cast}", {w, h});
    ImGui::SameLine(0, px(gap));
    outcomeCard(castOnSelf(m_bookMix, gd), m_bookMix, "Around and on yourself: {self}", {w, h});
    // Magicks: this one, or those that are not far
    const Magick m = gd.findMagick(m_bookMix);
    o = ImGui::GetCursorScreenPos();
    const float bar = px(96);
    if (m != Magick::None) {
        plate(d, {o.x, o.y, o.x + px(full), o.y + bar}, raised, gold);
        shapeSign(d, SpellShape::Magick, m_bookMix, {o.x + px(52), o.y + bar / 2}, px(34));
        keyText(d, {o.x + px(100), o.y + px(14)}, px(small), px(300), soft, "Magick: {magick}");
        text(d, m_title, px(look::heading), {o.x + px(100), o.y + px(48)}, goldLit, magickName(m), 0, false);
        std::string t = magickText(m), facts;
        t[0] = char(std::toupper(t[0]));
        for (const std::string& f : magickFacts(m, gd)) facts += (facts.empty() ? "" : "   ") + f;
        const float x = o.x + px(330);
        text(d, m_body, px(body), {x, o.y + px(16)}, white, fit(m_body, px(body), t, o.x + px(full) - x - px(inside)), 0, false);
        text(d, m_body, px(small), {x, o.y + px(52)}, soft, facts + (hasMagick(taken(), m) ? "   You take it along" : "   Not among those you take along"), 0, false);
        ImGui::Dummy({px(full), bar});
        return;
    }
    const std::vector<Magick> close = magicksWith(m_bookMix, gd);
    if (close.empty()) return note("No magick begins with these elements.");
    note("Magicks that begin like this:");
    ImGui::SameLine(0, px(16));
    for (size_t i = 0; i < std::min<size_t>(close.size(), 4); ++i) {
        if (i) ImGui::SameLine(0, px(18));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ElementSet& e = gd.magickElements[size_t(close[i])];
        const float icons = mix(nullptr, e, {}, px(12)) + px(7), all = icons + wide(m_body, px(small), magickName(close[i]));
        if (at.x + all > o.x + px(full)) break;
        ImGui::PushID(int(i));
        if (ImGui::InvisibleButton("magick", {all, px(28)}, ImGuiButtonFlags_EnableNav)) m_bookMix = e, m_audio.play(Sound::Click);
        const float shine = feel();
        ImGui::PopID();
        mix(d, e, {at.x, at.y + px(13)}, px(12));
        text(d, m_body, px(small), {at.x + icons, at.y + px(3)}, mixed(bright, gold, shine), magickName(close[i]), 0, false);
    }
}

void Ui::bookElements(const GameData&) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    static constexpr const char* what[kElementCount] = {
        "Pushes away and makes wet. Puts out fire.",
        "Heals whoever it hits by the same amount: friend, enemy or you.",
        "Barriers, walls and mines. On yourself: protection.",
        "Slows down. Whoever is wet freezes bit by bit.",
        "Jumps from wizard to wizard. Much worse for the wet.",
        "Hard damage in a beam. Mines that explode.",
        "Heavy rocks. The hardest single hit, even more so on the frozen.",
        "Burns on after the hit. Dries the wet.",
        "Water and Fire. Hurts and makes wet at once.",
        "Water and Cold. A spread of sharp shards.",
    };
    const float full = ImGui::GetContentRegionAvail().x / m_scale, w = (full - gap) / 2;
    for (int i = 0; i < kElementCount; ++i) {
        if (i % 2) ImGui::SameLine(0, px(gap));
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const Element e = Element(i);
        plate(d, {o.x, o.y, o.x + px(w), o.y + px(96)}, look::card, faded(of(e), 0.55f));
        slot(d, e, {o.x + px(50), o.y + px(48)}, px(32));
        text(d, m_title, px(strong), {o.x + px(98), o.y + px(10)}, of(e), capital(elementName(e)), 0, false);
        const float right = o.x + px(w - inside);
        if (e == Steam || e == Ice) { // two others make it
            const Element b = e == Steam ? Fire : Cold;
            slot(d, Water, {right - px(62), o.y + px(24)}, px(14));
            text(d, m_title, px(small), {right - px(38), o.y + px(14)}, soft, "+", 0.5f, false);
            slot(d, b, {right - px(14), o.y + px(24)}, px(14));
        } else {
            const std::string k = bindingName(m_settings.keys[size_t(i)]);
            const float kw = std::max(wide(m_body, px(small), k) + px(18), px(32));
            plate(d, {right - kw, o.y + px(9), right, o.y + px(38)}, raised, line, 6);
            text(d, m_body, px(small), {right - kw / 2, o.y + px(13)}, white, k, 0.5f, false);
        }
        d->AddText(m_body, px(small), {o.x + px(98), o.y + px(42)}, bright, what[i], nullptr, px(w - 112));
        ImGui::Dummy({px(w), px(96)});
    }
    ImGui::Spacing();
    this->heading("These cancel each other");
    ImVec2 o = ImGui::GetCursorScreenPos();
    float x = o.x;
    for (auto [a, b] : {std::pair{Water, Lightning}, {Earth, Lightning}, {Life, Arcane}, {Cold, Fire}, {Shield, Shield}}) {
        const float r = px(20);
        slot(d, a, {x + r, o.y + r}, r);
        slot(d, b, {x + 3.7f * r, o.y + r}, r);
        d->AddLine({x + 2.15f * r, o.y + 0.45f * r}, {x + 2.55f * r, o.y + 1.55f * r}, bad, px(3));
        x += px(150);
    }
    ImGui::SetCursorScreenPos({x, o.y});
    ImGui::BeginGroup();
    keyNote("Use that to fix a wrong key. {clear} throws all of them away.");
    ImGui::EndGroup();
}

void Ui::bookMagicks(const GameData& gd) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float full = ImGui::GetContentRegionAvail().x / m_scale, w = (full - gap) / 2, top = ImGui::GetCursorPosY();
    const MagickSet set = taken();
    const ImVec2 words = ImGui::GetCursorScreenPos();
    keyText(d, {words.x, words.y + px(3)}, px(body), px(full - 240), soft, std::format("Queue these elements and press {{magick}}. You can take {} magicks into a fight: yours have a golden frame. The order of the elements does not matter.", gd.magickSlots));
    ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - px(210), top + px(8)});
    if (button("Choose", {204, 48})) trail.open(Screen::Magicks);
    ImGui::SetCursorPosY(top + px(76));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {px(gap), px(7)});
    for (int i = 0; i < kMagickCount; ++i) {
        if (i % 2) ImGui::SameLine(0, px(gap));
        const Magick m = Magick(i);
        const bool mine = hasMagick(set, m);
        const ImVec2 o = ImGui::GetCursorScreenPos();
        plate(d, {o.x, o.y, o.x + px(w), o.y + px(99)}, look::card, mine ? gold : lineSoft);
        const float icons = mix(d, gd.magickElements[size_t(i)], {o.x + px(inside), o.y + px(27)}, px(16));
        text(d, m_title, px(strong), {o.x + px(inside) + icons + px(14), o.y + px(14)}, mine ? goldLit : white, magickName(m), 0, false);
        std::string t = magickText(m), facts;
        t[0] = char(std::toupper(t[0]));
        for (const std::string& f : magickFacts(m, gd)) facts += (facts.empty() ? "" : "   ") + f;
        text(d, m_body, px(small), {o.x + px(inside), o.y + px(48)}, bright, fit(m_body, px(small), t, px(w - 2 * inside)), 0, false);
        text(d, m_body, px(small), {o.x + px(inside), o.y + px(71)}, soft, facts, 0, false);
        ImGui::Dummy({px(w), px(99)});
    }
    ImGui::PopStyleVar();
}

void Ui::bookEffects(const GameData& gd) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    keyNote("Each effect stands next to your elements while it lasts, with a ring that runs out: bad ones to the left, good ones to the right.");
    const float full = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {px(gap), px(5)});
    for (int i = 0; i < kEffects; ++i) {
        const Effect::Kind k = Effect::Kind(i);
        const float seconds[] = {gd.wet.duration, gd.burning.duration, 0, 0, gd.haste.duration, gd.ward.resistanceDuration, gd.ward.healDuration, 0};
        static_assert(std::size(seconds) == kEffects);
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float h = px(61);
        plate(d, {o.x, o.y, o.x + full, o.y + h}, look::card, faded(helps(k) ? good : bad, 0.6f));
        const glm::vec2 c{o.x + px(40), o.y + h / 2};
        d->AddCircleFilled(im(c), px(25), ink, 36);
        ring(d, c, px(25), 0.7f, k == Effect::Kind::Haste ? gold : k == Effect::Kind::Safe ? bright : of(effectElement(k)), px(4));
        effectSign(d, {k, 1, 1, u16(k == Effect::Kind::Resist ? 1 << int(Fire) : 0)}, c, px(15));
        text(d, m_title, px(strong), {o.x + px(84), o.y + px(seconds[i] > 0 ? 7 : 18)}, white, effectName(k), 0, false);
        if (seconds[i] > 0) text(d, m_body, px(small), {o.x + px(84), o.y + px(36)}, soft, std::format("{:.0f} seconds", seconds[i]), 0, false);
        const float x = o.x + px(230), room = o.x + full - x - px(inside), tall = keyText(nullptr, {}, px(small), room, bright, effectText(k));
        keyText(d, {x, o.y + (h - tall) / 2 + px(5)}, px(small), room, bright, effectText(k));
        ImGui::Dummy({full, h});
    }
    ImGui::PopStyleVar();
}

void Ui::bookBasics() {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float full = ImGui::GetContentRegionAvail().x;
    this->heading("Three steps");
    keyNote("1.  Queue up to three elements.   2.  Aim with the cursor; {move} walks towards it.   3.  Cast in one of three ways:", bright);
    auto line = [&](const char* t) { keyNote(t, bright); };
    line("{cast}: forward. Hold it to charge rocks and shards, or to keep a beam or spray going.");
    line("{self}: a burst all around you that never hurts you. On yourself, Life heals, Water and Cold put out your flames, Fire dries and warms you, and Shield protects.");
    line("{magick}: a magick, if the elements are one that you took along.");
    note("Friends are hurt like enemies, and so are you: by your own mines, storms, walls that burst and beams that come back. Only what starts at your own body spares you: spells cast forward or on yourself. A rock with other elements bursts where it lands, and then you are no exception.");
    ImGui::Spacing();
    this->heading("The strongest element decides what flies");
    struct Row { std::vector<Element> elements; SpellShape shape; const char* text; };
    static const Row rows[] = {
        {{Shield}, SpellShape::Barrier, "Barrier: sends beams back and stops sprays. With Earth or Ice a solid wall, with Arcane or Life mines, otherwise a storm wall. All in a half circle. You have one set of walls and one of mines: new ones replace the old ones."},
        {{Earth, Ice}, SpellShape::Rock, "One heavy rock, or a spread of ice shards. The longer you hold it, the harder."},
        {{Arcane, Life}, SpellShape::Beam, "A long beam. Arcane hurts, Life heals. Barriers send it back, also at you."},
        {{Lightning}, SpellShape::Lightning, "Never misses, and jumps on to others close by, friends too."},
        {{Water, Fire, Cold, Steam}, SpellShape::Spray, "A short cone right in front of you, for as long as you hold it. Barriers stop it. It sets off all mines, yours too."},
    };
    for (const Row& r : rows) {
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float h = px(76);
        ElementSet s;
        for (Element e : r.elements)
            if (s.n < kQueueSize) s.add(e);
        plate(d, {o.x, o.y, o.x + full, o.y + h}, look::card, lineSoft);
        float x = o.x + px(28);
        for (Element e : r.elements) slot(d, e, {x, o.y + h / 2}, px(16)), x += px(38);
        shapeSign(d, r.shape, s, {o.x + px(260), o.y + h / 2}, px(32));
        const float left = o.x + px(350), room = o.x + full - left - px(inside), tall = m_body->CalcTextSizeA(px(small), FLT_MAX, room, r.text).y;
        d->AddText(m_body, px(small), {left, o.y + (h - tall) / 2}, bright, r.text, nullptr, room);
        ImGui::Dummy({full, h});
    }
    ImGui::Spacing();
    note("The other elements add their damage and effects, and the same element twice or three times is stronger.");
    note("Sprays also put out storm walls and dangerous ground: Water and Cold end Fire, Fire ends Water and Cold, Water ends Lightning, Cold ends Steam. A solid wall with such an element breaks: Ice melts in Fire, and any Water brings down stone at once. Rain works like Water.");
    ImGui::Spacing();
    this->heading("For your team");
    line("{ping} shows your team the place at the cursor. Hold it for danger, help me, attack and defend.");
    line("Hold {emote} to say hello, thanks, sorry and more. {board} shows everybody's score.");
}

} // namespace wz
