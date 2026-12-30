#include "gamedata.hpp"
#include "elements.hpp"
#include "json_util.hpp"

namespace wz {

Magick GameData::findMagick(const ElementSet& q) const {
    for (int i = 0; i < kMagickCount; ++i)
        if (sameElements(q, magickElements[i])) return Magick(i);
    return Magick::None;
}

MagickSet GameData::allowedMagicks(MagickSet wanted) const {
    MagickSet s = 0;
    int left = magickSlots;
    for (int i = 0; i < kMagickCount && left > 0; ++i)
        if (hasMagick(wanted, Magick(i))) s |= magickBit(Magick(i)), --left;
    return s;
}

float GameData::magickRange(Magick m) const {
    switch (m) {
    case Magick::Teleport: return teleportRange;
    case Magick::Swap: return swap.range;
    case Magick::MeteorStorm: return meteor.range;
    case Magick::Thunderbolt: return thunderbolt.range;
    case Magick::Blizzard: return blizzard.range;
    case Magick::Rain: return rain.range;
    case Magick::Vortex: return vortex.range;
    default: return 0;
    }
}

const GameData::StructureData& GameData::structure(StructureKind k) const {
    switch (k) {
    case StructureKind::Barrier: return barrier;
    case StructureKind::SolidWall: return solidWall;
    case StructureKind::StormWall: return stormWall;
    default: return mine;
    }
}

const GameData::MineType& GameData::mineType(const ElementSet& s) const { return mineTypes[size_t(mineElement(s))]; }

float GameData::sprayRange(const ElementSet& s) const {
    return s.has(Element::Fire) || s.has(Element::Water) || s.has(Element::Steam) ? spray.fireWaterRange : spray.range;
}

static constexpr const char* kFiles[] = {"elements", "forms", "statuses", "magicks", "match", "bots", "night"};

std::string loadBalanceText(const std::filesystem::path& dir) {
    json all = json::object();
    for (const char* f : kFiles) {
        auto path = dir / (std::string(f) + ".json");
        all[f] = parseJson(readTextFile(path), path.string());
    }
    return all.dump();
}

GameData parseGameData(const std::string& text) {
    json root = parseJson(text, "balance data");
    GameData d{};
    std::string section;
    try {
        constexpr float kDeg = kPi / 180;
        const float T = 600; // longest sensible duration
        const float R = 100; // longest sensible distance

        section = "elements";
        {
            const json& j = child(root, "elements");
            const json& st = child(j, "stacking");
            if (!st.is_array() || st.size() != 3) throw std::runtime_error("\"stacking\" needs exactly 3 numbers");
            for (int i = 0; i < 3; ++i) d.stacking[i] = glm::clamp(st[i].get<float>(), 0.f, 100.f);
            const json& els = child(j, "elements");
            for (int i = 0; i < kElementCount; ++i) {
                section = std::string("elements/") + elementName(Element(i));
                const json& e = child(els, elementName(Element(i)));
                d.elements[i] = {num(e, "damage", 0, 1000), num(e, "heal", 0, 1000), num(e, "knockback", 0, 100)};
            }
        }

        const json& f = child(root, "forms");
        section = "forms";
        d.castCooldown = num(f, "castCooldown", 0.05f, 10);
        d.maxStructures = int(num(f, "maxStructuresPerWizard", 1, 16));
        auto sec = [&](const json& parent, const char* prefix, const char* name) -> const json& {
            section = std::string(prefix) + "/" + name;
            return child(parent, name);
        };
        {
            const json& j = sec(f, "forms", "rock");
            d.rock = {num(j, "chargeTime", 0.05f, 10), num(j, "speedMin", 1, 30), num(j, "speedMax", 1, 30),
                      num(j, "damageScaleMin", 0, 50), num(j, "damageScaleMax", 0, 50), num(j, "radius", 0.1f, 1.5f),
                      num(j, "lifetime", 0.1f, 10), num(j, "splashRadius", 0, 20), num(j, "moveSpeedScale", 0, 2), num(j, "heavyCharge", 0, 1)};
        }
        {
            const json& j = sec(f, "forms", "shards");
            d.shards = {num(j, "chargeTime", 0.05f, 10), num(j, "speedMin", 1, 30), num(j, "speedMax", 1, 30),
                        num(j, "damageScaleMin", 0, 50), num(j, "damageScaleMax", 0, 50), num(j, "radius", 0.05f, 1.5f),
                        num(j, "lifetime", 0.1f, 10), int(num(j, "count", 1, 10)), int(num(j, "countPerExtraIce", 0, 5)),
                        num(j, "spreadMaxDegrees", 0, 180) * kDeg, num(j, "spreadMinDegrees", 0, 180) * kDeg,
                        num(j, "extraElementScale", 0, 10), num(j, "moveSpeedScale", 0, 2), j.contains("structureScale") ? num(j, "structureScale", 0, 50) : 0.f}; // servers before 2.5.0 do not send it
        }
        {
            const json& j = sec(f, "forms", "beam");
            d.beam = {num(j, "range", 1, R), num(j, "width", 0.01f, 5), num(j, "maxDuration", 0.1f, T), num(j, "damageScale", 0.01f, 50), num(j, "healScale", 0, 50), num(j, "structureScale", 0, 50),
                      num(j, "turnRate", 0.1f, 50), num(j, "moveSpeedScale", 0, 2), int(num(j, "maxReflections", 0, 8))};
        }
        {
            const json& j = sec(f, "forms", "lightning");
            d.lightning = {num(j, "range", 1, R), num(j, "coneDegrees", 1, 180) * kDeg, num(j, "jumpRange", 0, R),
                           int(num(j, "maxTargets", 1, 16)), num(j, "jumpFalloff", 0, 1), num(j, "damageScale", 0, 50),
                           num(j, "cooldown", 0.05f, 30)};
        }
        {
            const json& j = sec(f, "forms", "spray");
            d.spray = {num(j, "range", 1, R), num(j, "fireWaterRange", 1, R), num(j, "coneDegrees", 1, 180) * kDeg, num(j, "maxDuration", 0.1f, T), num(j, "damageScale", 0, 50),
                       num(j, "turnRate", 0.1f, 50), num(j, "moveSpeedScale", 0, 2), num(j, "knockbackPerSecond", 0, 50)};
        }
        {
            const json& j = sec(f, "forms", "area");
            d.area = {num(j, "radius", 0.5f, R), num(j, "damageScale", 0, 50), num(j, "cooldown", 0.05f, 30)};
        }
        {
            const json& j = sec(f, "forms", "self");
            d.self = {num(j, "damageScale", 0, 50), num(j, "healScale", 0, 50), num(j, "cooldown", 0.05f, 30),
                      num(j, "burstRadius", 0, 2) * d.area.radius, num(j, "burstScale", 0, 5) * d.area.damageScale,
                      num(j, "healReserve", 1, 10000), num(j, "healRecovery", 0.1f, 120)};
        }
        {
            const json& j = sec(f, "forms", "ward");
            d.ward = {num(j, "absorb", 0, 250), num(j, "duration", 0, T), num(j, "resistance", 0, 1), num(j, "resistanceDuration", 0, T),
                      num(j, "healPerSecondScale", 0, 50), num(j, "healDuration", 0, T)};
        }
        auto wall = [&](const char* name, const char* dmgKey) {
            const json& j = sec(f, "forms", name);
            return GameData::StructureData{num(j, "health", 1, 10000), num(j, "duration", 0.1f, 120), num(j, "distance", 0, 20),
                                           num(j, "halfLength", 0.2f, 10), num(j, "halfThickness", 0.05f, 2), num(j, "ringRadius", 1, 20),
                                           dmgKey ? num(j, dmgKey, 0, 50) : 0.f, j.contains("touchReach") ? num(j, "touchReach", 0, 5) : 0.f};
        };
        d.barrier = wall("barrier", nullptr);
        d.solidWall = wall("solidWall", "touchDamageScale");
        d.stormWall = wall("stormWall", "damageScale");
        d.barrier.frailty = num(sec(f, "forms", "barrier"), "beamScale", 0, 50);
        d.solidWall.frailty = num(sec(f, "forms", "solidWall"), "otherDamage", 0, 50);
        {
            const json& j = sec(f, "forms", "mines");
            d.mine = {num(j, "health", 1, 10000), num(j, "duration", 0.1f, 120), num(j, "distance", 0, 20), 0.3f, 0.3f,
                      num(j, "ringRadius", 1, 20), 0.f, 0.f};
            d.mines = {int(num(j, "count", 1, 8)), num(j, "spacing", 0.1f, 10), num(j, "healScale", 0, 50)};
            const json& types = child(j, "types");
            for (Element e : {Element::Arcane, Element::Life, Element::Fire, Element::Steam, Element::Water, Element::Cold, Element::Lightning}) {
                const json& t = sec(types, "forms/mines/types", elementName(e));
                auto& m = d.mineTypes[size_t(e)];
                m = {num(t, "triggerRadius", 0.1f, 10), num(t, "armTime", 0, 10), num(t, "blastRadius", 0.1f, 20), num(t, "damageScale", 0, 50), num(t, "knockback", 0, 20), 0, 0, 0, 0, 0};
                if (e == Element::Cold) m.freeze = num(t, "freeze", 0, 10);
                if (e == Element::Lightning) m.bolts = int(num(t, "bolts", 1, 16));
                if (e == Element::Fire || e == Element::Steam)
                    m.fieldRadius = num(t, "fieldRadius", 0.1f, 20), m.fieldDuration = num(t, "fieldDuration", 0.1f, 60), m.fieldScale = num(t, "fieldDamageScale", 0, 50);
            }
        }

        const json& s = child(root, "statuses");
        { const json& j = sec(s, "statuses", "wet"); d.wet = {num(j, "duration", 0, T), num(j, "lightningMultiplier", 0, 20)}; }
        { const json& j = sec(s, "statuses", "burning"); d.burning = {num(j, "duration", 0, T), num(j, "damagePerSecond", 0, 1000)}; }
        { const json& j = sec(s, "statuses", "chilled"); d.chilled = {num(j, "duration", 0, T), num(j, "speedScale", 0, 1)}; }
        { const json& j = sec(s, "statuses", "frozen"); d.frozen = {num(j, "duration", 0, 10), num(j, "immunity", 0, T), num(j, "earthMultiplier", 1, 10)}; }

        const json& m = child(root, "magicks");
        section = "magicks";
        d.magickSlots = int(num(m, "slots", 1, kMagickCount));
        for (int i = 0; i < kMagickCount; ++i) {
            const json& j = sec(m, "magicks", magickKey(Magick(i)));
            d.magickCooldown[i] = num(j, "cooldown", 0, T);
            const json& els = child(j, "elements");
            if (!els.is_array() || els.empty() || els.size() > kQueueSize) throw std::runtime_error("\"elements\" needs 1-3 entries");
            for (const json& e : els) {
                Element el = elementFromName(e.get<std::string>());
                if (el == Element::None) throw std::runtime_error("unknown element \"" + e.get<std::string>() + "\"");
                d.magickElements[i].add(el);
            }
            if (Magick other = d.findMagick(d.magickElements[i]); other != Magick(i)) throw std::runtime_error(std::string("\"elements\" are the same as those of ") + magickKey(other));
        }
        { const json& j = sec(m, "magicks", "teleport"); d.teleportRange = num(j, "range", 0, R); }
        { const json& j = sec(m, "magicks", "haste"); d.haste = {num(j, "duration", 0, T), num(j, "speedScale", 1, 3)}; }
        {
            const json& j = sec(m, "magicks", "meteorStorm");
            d.meteor = {num(j, "range", 0, R), num(j, "radius", 0, R), num(j, "duration", 0, 30), num(j, "interval", 0.05f, 30),
                        num(j, "fallTime", 0.05f, 10), num(j, "blastRadius", 0.1f, 20), num(j, "damageScale", 0, 50)};
        }
        { const json& j = sec(m, "magicks", "frostNova"); d.nova = {num(j, "radius", 0, R), num(j, "damageScale", 0, 50), num(j, "freezeDuration", 0, 10)}; }
        { const json& j = sec(m, "magicks", "swap"); d.swap = {num(j, "range", 0.1f, R), num(j, "aimRadius", 0.1f, R)}; }
        { const json& j = sec(m, "magicks", "thunderbolt"); d.thunderbolt = {num(j, "range", 0.1f, R), num(j, "delay", 0.05f, 10), num(j, "radius", 0.1f, 20), num(j, "damageScale", 0, 50)}; }
        { const json& j = sec(m, "magicks", "blizzard"); d.blizzard = {num(j, "range", 0.1f, R), num(j, "radius", 0.1f, R), num(j, "duration", 0.1f, 30), num(j, "damageScale", 0, 50)}; }
        { const json& j = sec(m, "magicks", "rain"); d.rain = {num(j, "range", 0.1f, R), num(j, "radius", 0.1f, R), num(j, "duration", 0.1f, 30)}; }
        {
            const json& j = sec(m, "magicks", "vortex");
            d.vortex = {num(j, "range", 0.1f, R), num(j, "radius", 0.1f, R), num(j, "duration", 0.1f, 30), num(j, "pull", 0, 20), num(j, "blastRadius", 0.1f, 20), num(j, "damageScale", 0, 50)};
        }
        { const json& j = sec(m, "magicks", "earthquake"); d.earthquake = {num(j, "radius", 0.1f, R), num(j, "damageScale", 0, 50), num(j, "knockback", 0, 20)}; }
        { const json& j = sec(m, "magicks", "sanctuary"); d.sanctuary = {num(j, "radius", 0.1f, R), num(j, "duration", 0.1f, 30), num(j, "healScale", 0, 50)}; }
        { const json& j = sec(m, "magicks", "nullify"); d.nullify = {num(j, "radius", 0.1f, R)}; }

        const json& t = child(root, "match");
        {
            const json& j = sec(t, "match", "wizard");
            d.wizard = {num(j, "health", 1, 250), num(j, "moveSpeed", 0.5f, 15), num(j, "radius", 0.2f, 1.5f), num(j, "turnRate", 1, 100),
                        num(j, "knockbackDecay", 0.5f, 50), num(j, "maxKnockback", 0, 25), num(j, "spawnProtection", 0, 30), num(j, "killCreditTime", 0, 60),
                        num(j, "accelTime", 0.01f, 1), num(j, "stopTime", 0.01f, 1), num(j, "slideBoost", 1, 5), num(j, "cornerAssist", 0, 20), num(j, "inputBuffer", 0, 1),
                        num(j, "fallPush", 0.5f, 25), num(j, "iceSlide", 1, 50), num(j, "iceKnockbackDecay", 0.05f, 1)};
        }
        {
            const json& j = sec(t, "match", "teamDeathmatch");
            d.tdm = {int(num(j, "killsToWin", 1, 1000)), num(j, "timeLimit", 10, 36000), num(j, "respawnDelay", 0, 60), int(num(j, "teamKillPenalty", 0, 100))};
        }
        {
            const json& j = sec(t, "match", "lastWizardStanding");
            d.lws = {int(num(j, "roundsToWin", 1, 100)), num(j, "shrinkStart", 0, 3600), num(j, "shrinkDuration", 1, 3600), num(j, "shrinkEndRadius", 0, R),
                     num(j, "outsideDamagePerSecond", 0, 1000), num(j, "outsideDamageGrowth", 0, 100), num(j, "roundEndDelay", 0, 60)};
        }
        {
            const json& j = sec(t, "match", "capture");
            d.capture = {int(num(j, "scoreToWin", 1, 10000)), int(num(j, "scoreToWinOnePoint", 1, 10000)), num(j, "timeLimit", 10, 36000), num(j, "respawnDelay", 0, 60),
                         num(j, "radius", 1, 10), num(j, "time", 0.1f, 60), num(j, "timeTogether", 0.1f, 60), num(j, "neutralizeScale", 0.1f, 10), num(j, "decayTime", 0.1f, 600)};
        }
        {
            const json& j = sec(t, "match", "sandbox");
            d.sandbox = {int(num(j, "dummies", 0, kMaxActors - kMaxPlayers)), num(j, "dummyHealth", 1, 250), num(j, "dummyRespawnDelay", 0, 60),
                         num(j, "dummyRegenDelay", 0, 60), num(j, "dummyRegenPerSecond", 0, 1000), num(j, "respawnDelay", 0, 60)};
        }
        section = "match";
        d.countdown = num(t, "countdown", 0, 30);
        d.matchEndDelay = num(t, "matchEndDelay", 1, 120);

        const json& bots = child(root, "bots");
        for (auto [level, name] : {std::pair{BotLevel::Easy, "easy"}, {BotLevel::Normal, "normal"}, {BotLevel::Hard, "hard"}}) {
            const json& j = sec(bots, "bots", name);
            d.bots[size_t(level)] = {num(j, "reaction", 0.05f, 2), num(j, "aimError", 0, 90) * kDeg, num(j, "pressTime", 0.02f, 2), num(j, "pause", 0, 10), int(num(j, "elements", 1, kQueueSize)),
                                     num(j, "lead", 0, 1), num(j, "combos", 0, 1), num(j, "guard", 0, 1), num(j, "magicks", 0, 1), num(j, "dodge", 0, 1), num(j, "choice", 0, 1)};
        }

        const json& night = child(root, "night");
        section = "night";
        auto head = [](const json& j, const std::string& what) { // [for one wizard, for each further one]
            if (!j.is_array() || j.size() != 2 || !j[0].is_number() || !j[1].is_number()) throw std::runtime_error("\"" + what + "\" needs two numbers");
            const GameData::Head h{j[0].get<int>(), j[1].get<float>()};
            if (h.one < 0 || h.one > 100 || !(h.more >= 0 && h.more <= 20)) throw std::runtime_error("\"" + what + "\" is out of range");
            return h;
        };
        auto pair = [](const json& j, const char* key, float lo, float hi) { // [least, most]
            const json& v = child(j, key);
            if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) throw std::runtime_error(std::string("\"") + key + "\" needs two numbers");
            const vec2 r{v[0].get<float>(), v[1].get<float>()};
            if (!(r.x >= lo && r.x <= r.y && r.y <= hi)) throw std::runtime_error(std::string("\"") + key + "\" is out of range");
            return r;
        };
        static constexpr const char* kFoes[kFoeCount] = {"", "thrower", "frostbinder", "bulwark", "sapper", "mender", "rusher", "lich"};
        for (int f = 1; f < kFoeCount; ++f) {
            const json& j = sec(child(night, "enemies"), "night/enemies", kFoes[f]);
            const vec2 pause = pair(j, "pause", 0, 60);
            d.foes[size_t(f)] = {num(j, "health", 1, 1000), num(j, "speed", 0.1f, 3), num(j, "turn", 0.01f, 5), num(j, "size", 0.5f, 2), num(j, "warning", 0.3f, 10), pause.x, pause.y, num(j, "lead", 0, 1)};
        }
        {
            const json& j = sec(night, "night", "lich");
            d.night.lichHealthMore = num(j, "healthMore", 0, 5);
            d.night.raiseTime = num(j, "raiseTime", 0.5f, 20), d.night.raisePause = num(j, "raisePause", 0, 120), d.night.raiseBreak = num(j, "raiseBreak", 0.01f, 1);
            d.night.raise = head(child(j, "raise"), "raise");
            d.night.barrierPause = num(j, "barrierPause", 1, 120), d.night.burstPause = num(j, "burstPause", 1, 120), d.night.burstWarning = num(j, "burstWarning", 0.6f, 5);
        }
        section = "night";
        d.night.pause = num(night, "pause", 1, 120), d.night.rise = num(night, "rise", 0.2f, 20);
        {
            const json& b = child(night, "between");
            if (!b.is_array() || b.size() != 2 || !b[0].is_number() || !b[1].is_number()) throw std::runtime_error("\"between\" needs two numbers");
            d.night.between = {glm::clamp(b[0].get<float>(), 0.f, 20.f), glm::clamp(b[1].get<float>(), 0.f, 20.f)};
        }
        d.night.atOnce = head(child(night, "atOnce"), "atOnce");
        if (d.night.atOnce.one < 1) throw std::runtime_error("\"atOnce\" is out of range");
        auto readWaves = [&](const json& waves, const std::string& what, std::vector<GameData::Wave>& into) {
        if (!waves.is_array() || waves.empty() || waves.size() > 50) throw std::runtime_error("\"" + what + "\" needs 1 to 50 entries");
        for (const json& w : waves) {
            GameData::Wave v;
            int all = 0;
            for (const auto& [key, value] : w.items()) {
                if (key == "phases") {
                    v.phases = int(num(w, "phases", 1, 3));
                    continue;
                }
                const auto f = std::find_if(std::begin(kFoes) + 1, std::end(kFoes), [&](const char* n) { return key == n; });
                if (f == std::end(kFoes)) throw std::runtime_error("unknown enemy \"" + key + "\"");
                v.foes[size_t(f - std::begin(kFoes))] = head(value, key);
                all += v.foes[size_t(f - std::begin(kFoes))].one;
            }
            if (all < 1) throw std::runtime_error("every wave needs an enemy");
            into.push_back(v);
        }
        };
        readWaves(child(night, "waves"), "waves", d.night.waves);
        {
            const json& j = sec(night, "night", "endless");
            auto& e = d.night.endless;
            readWaves(child(j, "mixes"), "mixes", e.mixes);
            e.count = num(j, "count", 0, 2), e.most = int(num(j, "most", 1, 200)), e.atOnce = num(j, "atOnce", 0, 2);
            e.health = num(j, "health", 0.01f, 1), e.damage = num(j, "damage", 0.01f, 1); // never 0: every night has an end
            e.speed = num(j, "speed", 0, 0.5f), e.speedMost = num(j, "speedMost", 1, 2);
            e.pause = num(j, "pause", 0, 0.5f), e.pauseLeast = num(j, "pauseLeast", 0.2f, 1);
            e.warning = num(j, "warning", 0, 0.5f), e.warningLeast = num(j, "warningLeast", 0.6f, 1);
            e.lead = num(j, "lead", 0, 0.5f), e.lichEvery = int(num(j, "lichEvery", 2, 50));
            e.championsFrom = int(num(j, "championsFrom", 1, 250)), e.champions = head(child(j, "champions"), "champions"), e.championsMore = num(j, "championsMore", 0, 2);
            e.championHealth = num(j, "championHealth", 1, 10), e.championSize = num(j, "championSize", 1, 1.6f), e.championFuse = num(j, "championFuse", 0.5f, 5);
        }
        {
            const json& j = sec(night, "night", "twists");
            auto& t = d.night.twists;
            t.from = int(num(j, "from", 1, 250)), t.every = int(num(j, "every", 1, 50)), t.mines = int(num(j, "mines", 0, 40));
            t.hordeCount = num(j, "hordeCount", 1, 4), t.hordeHealth = num(j, "hordeHealth", 0.1f, 1), t.hordeSpeed = num(j, "hordeSpeed", 1, 2);
            t.starPause = num(j, "starPause", 0.3f, 30), t.starFall = num(j, "starFall", 0.5f, 5), t.mist = num(j, "mist", 5, 40), t.risenHealth = num(j, "risenHealth", 0.1f, 1);
        }
    } catch (const std::exception& e) {
        throw std::runtime_error("balance data, " + section + ": " + e.what());
    }
    return d;
}

} // namespace wz
