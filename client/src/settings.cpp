#include "settings.hpp"
#include "elements.hpp"
#include "find.hpp"
#include "lookfile.hpp"
#include "log.hpp"
#include "style.hpp"
#include <SDL3/SDL.h>

namespace wz {

static constexpr const char* kActionKeys[kActionCount] = {"water", "life", "shield", "cold", "lightning", "arcane", "earth", "fire",
                                                          "move", "cast", "selfCast", "magick", "clear", "scoreboard", "ping", "emote"};
const char* actionName(Action a) {
    static constexpr const char* n[kActionCount] = {"Water", "Life", "Shield", "Cold", "Lightning", "Arcane", "Earth", "Fire",
                                                    "Move (hold)", "Cast forward (hold)", "Cast on yourself", "Cast a magick", "Clear all elements", "Scoreboard (hold)", "Ping for your team", "Emotes (hold)"};
    return n[int(a)];
}

std::string bindingName(const Binding& b) {
    if (b.code == 0) return "-";
    if (b.mouse) {
        switch (b.code) {
        case SDL_BUTTON_LEFT: return "Left mouse";
        case SDL_BUTTON_MIDDLE: return "Middle mouse";
        case SDL_BUTTON_RIGHT: return "Right mouse";
        default: return "Mouse " + std::to_string(b.code);
        }
    }
    const char* n = SDL_GetKeyName(SDL_GetKeyFromScancode(SDL_Scancode(b.code), SDL_KMOD_NONE, false));
    if (n && *n) return n;
    n = SDL_GetScancodeName(SDL_Scancode(b.code));
    return n && *n ? n : "Key " + std::to_string(b.code);
}

Bindings defaultBindings() {
    auto k = [](SDL_Scancode c) { return Binding{false, int(c)}; };
    auto m = [](int b) { return Binding{true, b}; };
    return {k(SDL_SCANCODE_Q), k(SDL_SCANCODE_W), k(SDL_SCANCODE_E), k(SDL_SCANCODE_R), k(SDL_SCANCODE_A), k(SDL_SCANCODE_S), k(SDL_SCANCODE_D), k(SDL_SCANCODE_F),
            m(SDL_BUTTON_LEFT), m(SDL_BUTTON_RIGHT), m(SDL_BUTTON_MIDDLE), k(SDL_SCANCODE_SPACE), k(SDL_SCANCODE_C), k(SDL_SCANCODE_TAB), k(SDL_SCANCODE_G), k(SDL_SCANCODE_T)};
}

// Everything that is stored, listed once for both loading and saving.
template <class S, class F> static void fields(S& s, F&& f) {
    f("name", s.name);
    f("address", s.address);
    f("port", s.port);
    f("msaa", s.gfx.msaa);
    f("shadowSize", s.gfx.shadowSize);
    f("outlines", s.gfx.outlines);
    f("bloom", s.gfx.bloom);
    f("bloomAmount", s.gfx.bloomAmount);
    f("brightness", s.gfx.brightness);
    f("ambientOcclusion", s.gfx.ao);
    f("spellShadows", s.gfx.lightShadows);
    f("particles", s.gfx.particles);
    f("flash", s.flash);
    f("renderScale", s.gfx.renderScale);
    f("vsync", s.gfx.vsync);
    f("fullscreen", s.fullscreen);
    f("fpsLimit", s.fpsLimit);
    f("uiScale", s.uiScale);
    f("teamColours", s.teamColours);
    f("showKeys", s.showKeys);
    f("showPings", s.showPings);
    f("showEmotes", s.showEmotes);
    f("learned", s.learned);
    f("lessons", s.lessons);
    f("cameraShake", s.cameraShake);
    f("cameraShift", s.cameraShift);
    f("masterVolume", s.masterVolume);
    f("effectsVolume", s.effectsVolume);
    f("uiVolume", s.uiVolume);
    f("musicVolume", s.musicVolume);
    f("lastMap", s.lastMap);
    f("simulateLag", s.simulateLag);
    f("simLatency", s.simLatency);
    f("simJitter", s.simJitter);
    f("simLoss", s.simLoss);
}

// Every preset keeps all lights, marks and shapes that show danger; lower ones only drop decoration.
static GraphicsOptions withPreset(GraphicsOptions g, Settings::Preset p) {
    bool low = p == Settings::Low, high = p == Settings::High;
    g.msaa = low ? 1 : high ? 4 : 2;
    g.shadowSize = low ? 1024 : high ? 4096 : 2048;
    g.ao = !low;
    g.lightShadows = low ? 0 : high ? 4 : 2;
    g.particles = low ? 0.4f : high ? 1.f : 0.75f;
    g.fine = !low;
    return g;
}
void Settings::applyPreset(Preset p) {
    if (p != Custom) gfx = withPreset(gfx, p);
}
Settings::Preset Settings::preset() const {
    for (Preset p : {Low, Medium, High}) {
        GraphicsOptions g = withPreset(gfx, p);
        if (g.msaa == gfx.msaa && g.shadowSize == gfx.shadowSize && g.ao == gfx.ao && g.lightShadows == gfx.lightShadows && std::abs(g.particles - gfx.particles) < 0.01f) return p;
    }
    return Custom;
}

void Settings::load(const std::filesystem::path& file) {
    if (!std::filesystem::exists(file)) return;
    try {
        json j = parseJson(readTextFile(file), file.string());
        fields(*this, [&](const char* key, auto& v) {
            if (j.contains(key)) {
                try {
                    using T = std::decay_t<decltype(v)>;
                    if constexpr (std::is_same_v<T, int>) v = wholeNumber(j[key]);
                    else v = j[key].get<T>();
                } catch (const std::exception&) {}
            }
        });
        if (const json m = j.value("magicks", json()); m.is_array()) { // by name, so that new ones can be added anywhere
            MagickSet known = 0;
            for (const json& x : m)
                if (x.is_string()) known |= magickBit(magickFromKey(x.get<std::string>()));
            if (known) magicks = known;
        }
        look = readLook(j);
        if (const json p = j.value("play", json()); p.is_object()) try {
            PlaySetup s;
            s.wizards = glm::clamp(wholeNumber(p.at("wizards")), 2, kMaxPlayers);
            s.bots = BotLevel(glm::clamp(wholeNumber(p.at("bots")), int(BotLevel::Easy), int(BotLevel::Hard)));
            const int mode = wholeNumber(p.at("mode"));
            s.mode = mode > 0 && mode < kModeCount ? u8(mode) : kNoVote;
            s.map = plainText(p.value("map", ""), 64);
            if (s.duel = p.value("duel", false); s.duel) s.mode = u8(Mode::TeamDeathmatch);
            s.watch = p.value("watch", false);
            s.friends = (s.wizards - 1) / 2, s.foes = s.wizards / 2, s.friendLevel = s.bots; // from before there were sides to choose
            if (p.contains("friends")) s.friends = wholeNumber(p["friends"]), s.foes = wholeNumber(p.at("foes"));
            if (p.contains("friendBots")) s.friendLevel = BotLevel(glm::clamp(wholeNumber(p["friendBots"]), int(BotLevel::Easy), int(BotLevel::Hard)));
            s.fit();
            play = s;
        } catch (const std::exception&) {}
        if (const json p = j.value("night", json()); p.is_object()) try {
            const int wizards = glm::clamp(wholeNumber(p.at("wizards")), 1, kMaxPlayers), bots = glm::clamp(wholeNumber(p.at("bots")), int(BotLevel::Easy), int(BotLevel::Hard));
            night.wizards = wizards;
            night.bots = BotLevel(bots);
        } catch (const std::exception&) {}
        if (const json p = j.value("practice", json()); p.is_object()) try {
            PracticeSetup s;
            s.map = plainText(p.value("map", ""), 64);
            s.options.dummies = glm::clamp(wholeNumber(p.at("many")), 0, kMaxDummies);
            s.options.foe = Foe(glm::clamp(wholeNumber(p.at("foe")), 0, kFoeCount - 1));
            if (s.options.foe == Foe::None) s.options.bot = BotLevel(glm::clamp(wholeNumber(p.at("bot")), int(BotLevel::None), int(BotLevel::Hard)));
            practice = s;
        } catch (const std::exception&) {}
        if (const json m = j.value("nights", json()); m.is_array())
            for (size_t i = 0; i < std::min(m.size(), nights.size()); ++i) try {
                nights[i] = {glm::clamp(wholeNumber(m[i].at(0)), 0, 65535), glm::clamp(wholeNumber(m[i].at(1)), 0, 65535)};
            } catch (const std::exception&) {}
        if (const json p = j.value("host", json()); p.is_object()) try {
            HostSetup s;
            s.name = plainText(p.value("name", ""), 32);
            s.port = glm::clamp(wholeNumber(p.at("port")), 1, 65535);
            s.places = glm::clamp(wholeNumber(p.at("places")), 2, kMaxPlayers);
            s.play.places = u8(glm::clamp(wholeNumber(p.at("bots")), 0, kMaxPlayers));
            s.play.bots = BotLevel(glm::clamp(wholeNumber(p.at("strength")), int(BotLevel::Easy), int(BotLevel::Hard)));
            const int mode = wholeNumber(p.at("mode"));
            s.play.mode = mode > 0 && mode < kModeCount ? u8(mode) : kNoVote;
            s.play.map = plainText(p.value("map", ""), 64);
            s.play.voteBots = p.value("voteBots", true);
            s.records = p.value("records", true);
            host = s;
        } catch (const std::exception&) {}
        if (const json m = j.value("servers", json()); m.is_array())
            for (auto it = m.rbegin(); it != m.rend(); ++it) // the newest is remembered last
                if (it->is_object()) try {
                    rememberServer(servers, {plainText(it->value("name", ""), 64), plainText(it->value("address", ""), 255), wholeNumber(it->at("port"))});
                } catch (const std::exception&) {}
        if (j.contains("keys")) {
            std::array<bool, kActionCount> stored{};
            for (int i = 0; i < kActionCount; ++i)
                if (const json b = j["keys"].value(kActionKeys[i], json()); b.is_array() && b.size() == 2) try {
                    keys[size_t(i)] = {b[0].get<bool>(), glm::clamp(wholeNumber(b[1]), 0, 511)};
                    stored[size_t(i)] = true;
                } catch (const std::exception&) {} // the others still count
            avoidClashes(keys, stored);
        }
    } catch (const std::exception& e) {
        logInfo("settings: {}", e.what());
    }
    if (lastMap.empty() || lastMap.size() > 64 || !std::all_of(lastMap.begin(), lastMap.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; })) lastMap = Settings().lastMap; // a name, never a path
    port = glm::clamp(port, 1, 65535);
    if (gfx.msaa != 1 && gfx.msaa != 2 && gfx.msaa != 4 && gfx.msaa != 8) gfx.msaa = 4;
    gfx.shadowSize = glm::clamp(gfx.shadowSize, 0, 4096);
    gfx.renderScale = glm::clamp(gfx.renderScale, 0.5f, 1.f);
    gfx.lightShadows = glm::clamp(gfx.lightShadows, 0, kMaxLightShadows);
    gfx.bloomAmount = glm::clamp(gfx.bloomAmount, 0.f, 1.5f);
    gfx.brightness = glm::clamp(gfx.brightness, 0.6f, 1.6f);
    gfx.particles = glm::clamp(gfx.particles, 0.3f, 1.f);
    gfx.fine = preset() != Low;
    flash = glm::clamp(flash, 0.f, 1.f);
    fpsLimit = glm::clamp(fpsLimit, 0, 1000);
    uiScale = glm::clamp(uiScale, 0.6f, 1.6f);
    teamColours = glm::clamp(teamColours, 0, look::kTeamColours - 1);
    for (float* v : {&cameraShake, &cameraShift, &masterVolume, &effectsVolume, &uiVolume, &musicVolume}) *v = glm::clamp(*v, 0.f, 1.f);
    simLatency = glm::clamp(simLatency, 0, 1000);
    simJitter = glm::clamp(simJitter, 0, 200);
    simLoss = glm::clamp(simLoss, 0.f, 0.5f);
}

void Settings::save(const std::filesystem::path& file) const {
    json j;
    fields(*this, [&](const char* key, const auto& v) { j[key] = v; });
    j["magicks"] = json::array();
    for (int i = 0; i < kMagickCount; ++i)
        if (hasMagick(magicks, Magick(i))) j["magicks"].push_back(magickKey(Magick(i)));
    if (look) j["look"] = writeLook(*look);
    j["play"] = {{"wizards", play.wizards}, {"bots", int(play.bots)}, {"mode", play.mode == kNoVote ? 0 : int(play.mode)}, {"map", play.map}, {"duel", play.duel}, {"friends", play.friends}, {"foes", play.foes}, {"friendBots", int(play.friendLevel)}, {"watch", play.watch}};
    j["night"] = {{"wizards", night.wizards}, {"bots", int(night.bots)}};
    j["host"] = {{"name", host.name}, {"port", host.port}, {"places", host.places}, {"bots", int(host.play.places)}, {"strength", int(host.play.bots)}, {"mode", host.play.mode == kNoVote ? 0 : int(host.play.mode)}, {"map", host.play.map}, {"voteBots", host.play.voteBots != 0}, {"records", host.records}};
    j["practice"] = {{"map", practice.map}, {"many", practice.options.dummies}, {"foe", int(practice.options.foe)}, {"bot", int(practice.options.bot)}};
    j["nights"] = json::array();
    for (const NightBest& n : nights) j["nights"].push_back({n.wave, n.felled});
    j["servers"] = json::array();
    for (const RecentServer& r : servers) j["servers"].push_back({{"name", r.name}, {"address", r.address}, {"port", r.port}});
    for (int i = 0; i < kActionCount; ++i) j["keys"][kActionKeys[i]] = {keys[size_t(i)].mouse, keys[size_t(i)].code};
    // The old file stays until the new one is complete, so that nothing is lost if this fails half-way
    std::error_code ec;
    const std::filesystem::path target = std::filesystem::is_symlink(file, ec) ? std::filesystem::weakly_canonical(file, ec) : file;
    std::filesystem::path fresh = target;
    fresh += ".new";
    const std::string text = j.dump(2, ' ', false, json::error_handler_t::replace); // a damaged letter is no reason to stop
    bool written = false;
    {
        std::ofstream f(fresh);
        f << text << "\n";
        f.close();
        written = bool(f);
    }
    if (written) std::filesystem::rename(fresh, target, ec);
    if (!written || ec) {
        logInfo("cannot save {}", file.string());
        std::filesystem::remove(fresh, ec);
    }
}

} // namespace wz
