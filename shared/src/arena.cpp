#include "arena.hpp"
#include "find.hpp"
#include "json_util.hpp"

namespace wz {

void Arena::clampInside(vec2& p, float r) const {
    if (round) {
        float len = glm::length(p), lim = radius - r;
        if (len > lim) p *= lim / len;
    } else {
        p = glm::clamp(p, -half + r, half - r);
    }
}

float Arena::raycast(vec2 o, vec2 d, float maxDist, float grow) const {
    float best = maxDist;
    for (const Obstacle& ob : obstacles) {
        if (ob.low) continue;
        auto t = ob.isCircle ? rayCircle(o, d, best, ob.box.pos, ob.radius + grow) : rayObb(o, d, best, ob.box, grow);
        if (t) best = std::min(best, *t);
    }
    // Arena edge
    if (round) {
        float b = glm::dot(o, d), c = glm::dot(o, o) - radius * radius;
        best = std::min(best, std::max(0.f, -b + std::sqrt(std::max(0.f, b * b - c))));
    } else {
        for (int i = 0; i < 2; ++i)
            if (std::abs(d[i]) > 1e-6f) best = std::min(best, std::max(0.f, ((d[i] > 0 ? half[i] : -half[i]) - o[i]) / d[i]));
    }
    return best;
}

bool Arena::lineOfSight(vec2 a, vec2 b) const {
    vec2 d = b - a;
    float len = glm::length(d);
    if (len < 1e-4f) return true;
    d /= len;
    for (const Obstacle& ob : obstacles) {
        if (ob.low) continue;
        if (ob.isCircle ? rayCircle(a, d, len, ob.box.pos, ob.radius) : rayObb(a, d, len, ob.box)) return false;
    }
    return true;
}

static bool overlaps(const Obstacle& ob, vec2 p, float r) {
    return ob.isCircle ? glm::length(p - ob.box.pos) < ob.radius + r : distanceTo(ob.box, p) < r;
}

bool Arena::blocked(vec2 p, float r) const {
    vec2 q = p;
    clampInside(q, r);
    if (glm::length(q - p) > 1e-4f) return true;
    for (const Obstacle& ob : obstacles)
        if (overlaps(ob, p, r)) return true;
    return false;
}

bool Arena::hitsTall(vec2 p, float r) const {
    for (const Obstacle& ob : obstacles)
        if (!ob.low && overlaps(ob, p, r)) return true;
    return false;
}

vec2 Arena::safeCenter(float now, int round) const {
    float turn = 2 * kPi * float(std::max(0, round - 1) % symmetry) / float(symmetry), c = std::cos(turn), s = std::sin(turn);
    vec2 end{safeEnd.x * c - safeEnd.y * s, safeEnd.x * s + safeEnd.y * c};
    return end * glm::clamp(1 - now / std::max(safeRadius, 0.01f), 0.f, 1.f);
}

static bool inside(const Zone& z, vec2 p) { return z.isCircle ? glm::length(p - z.box.pos) < z.box.half.x : distanceTo(z.box, p) <= 0; }
bool Arena::inWater(vec2 p) const {
    return std::any_of(water.begin(), water.end(), [&](const Zone& z) { return inside(z, p); });
}
bool Arena::onIce(vec2 p) const {
    return std::any_of(ice.begin(), ice.end(), [&](const Zone& z) { return inside(z, p); });
}
bool Arena::overGap(vec2 p) const {
    return std::any_of(gaps.begin(), gaps.end(), [&](const Gap& g) { return inside(g.zone, p); });
}
GapFill Arena::gapFill(vec2 p) const {
    GapFill fill = GapFill::Void;
    float best = 1e9f;
    for (const Gap& g : gaps)
        if (float d = g.zone.isCircle ? glm::length(p - g.zone.box.pos) - g.zone.box.half.x : distanceTo(g.zone.box, p); d < best) best = d, fill = g.fill;
    return fill;
}

u64 mapChecksum(const std::string& text) {
    u64 h = 14695981039346656037ull;
    for (char c : text)
        if (c != '\r') h = (h ^ u8(c)) * 1099511628211ull;
    return h;
}

static vec2 readVec2(const json& j, float lim = 200) {
    if (!j.is_array() || j.size() < 2) throw std::runtime_error("expected [x, z]");
    vec2 v{j[0].get<float>(), j[1].get<float>()};
    if (!(std::abs(v.x) <= lim && std::abs(v.y) <= lim)) throw std::runtime_error("position out of range");
    return v;
}
static glm::vec3 readVec3(const json& parent, const char* key) {
    const json& j = child(parent, key);
    if (!j.is_array() || j.size() != 3) throw std::runtime_error(std::string("\"") + key + "\" needs 3 numbers");
    return glm::clamp(glm::vec3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>()), glm::vec3(-20), glm::vec3(20));
}
static vec2 rotate(vec2 p, float a) { return {p.x * std::cos(a) - p.y * std::sin(a), p.x * std::sin(a) + p.y * std::cos(a)}; }

static std::string modelName(const json& j) {
    std::string n = child(j, "model").get<std::string>();
    // Maps can come from a server, so only plain names are allowed, never paths.
    if (n.empty() || n.size() > 64 || n.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        throw std::runtime_error("bad model name \"" + n + "\"");
    return n;
}

Arena parseArena(const std::string& id, const std::string& text) {
    try {
        json j = parseJson(text, "map");
        Arena a;
        a.id = id;
        a.checksum = mapChecksum(text);
        a.title = plainText(child(j, "title").get<std::string>(), 48);
        std::string mode = child(j, "mode").get<std::string>();
        if (mode != "tdm" && mode != "lws" && mode != "capture" && mode != "night") throw std::runtime_error("\"mode\" must be \"tdm\", \"lws\", \"capture\" or \"night\"");
        a.defaultMode = mode == "night" ? Mode::LongNight : mode == "lws" ? Mode::LastWizardStanding : mode == "capture" ? Mode::Capture : Mode::TeamDeathmatch;

        const json& b = child(j, "bounds");
        if (b.contains("circle")) {
            a.round = true;
            a.radius = num(b, "circle", 5, 100);
            a.half = vec2(a.radius);
            a.safeRadius = a.radius + 1;
        } else {
            a.half = readVec2(child(b, "rect"), 100);
            if (a.half.x < 5 || a.half.y < 5) throw std::runtime_error("bounds are too small");
            a.safeRadius = glm::length(a.half) + 1;
        }

        int sym = j.value("symmetry", 1);
        if (sym < 1 || sym > 8) throw std::runtime_error("\"symmetry\" must be 1-8");

        a.symmetry = sym;
        auto shape = [](const json& s) { // {"box": [x, z]} or {"circle": r}, "pos", "rot"
            Zone z;
            z.box.pos = readVec2(child(s, "pos"));
            z.box.angle = -s.value("rot", 0.f) * kPi / 180;
            z.isCircle = s.contains("circle");
            z.box.half = z.isCircle ? vec2(num(s, "circle", 0.05f, 40)) : glm::max(readVec2(child(s, "box")), vec2(0.05f));
            return z;
        };
        auto mirrored = [&](const json& s, auto&& out) {
            Zone z = shape(s);
            int n = s.value("mirror", true) && glm::length(z.box.pos) > 0.01f ? sym : 1;
            for (int i = 0; i < n; ++i) {
                Zone q = z;
                float turn = 2 * kPi * float(i) / float(sym);
                q.box.pos = rotate(z.box.pos, turn);
                q.box.angle += turn;
                out(q);
            }
        };
        if (j.contains("blocks")) {
            if (j["blocks"].size() > 500) throw std::runtime_error("too many blocks");
            for (const json& b : j["blocks"])
                mirrored(b, [&](const Zone& z) {
                    Block k;
                    k.kind = b.value("kind", "wall").substr(0, 32);
                    k.isCircle = z.isCircle;
                    k.box = z.box;
                    k.height = b.contains("h") ? num(b, "h", 0.1f, 12) : 2.6f;
                    a.blocks.push_back(k);
                    Obstacle o;
                    o.isCircle = z.isCircle;
                    o.radius = z.box.half.x;
                    o.box = z.box;
                    o.low = b.value("low", false);
                    a.obstacles.push_back(o);
                });
        }
        if (j.contains("water")) {
            if (j["water"].size() > 50) throw std::runtime_error("too much water");
            for (const json& w : j["water"]) mirrored(w, [&](const Zone& z) { a.water.push_back(z); });
        }
        if (j.contains("ice")) {
            if (j["ice"].size() > 50) throw std::runtime_error("too much ice");
            for (const json& w : j["ice"]) mirrored(w, [&](const Zone& z) { a.ice.push_back(z); });
        }
        if (j.contains("gaps")) {
            if (j["gaps"].size() > 100) throw std::runtime_error("too many gaps");
            for (const json& g : j["gaps"]) {
                std::string fill = g.value("fill", "void");
                if (fill != "void" && fill != "water" && fill != "lava") throw std::runtime_error("\"fill\" of a gap must be \"void\", \"water\" or \"lava\"");
                mirrored(g, [&](const Zone& z) {
                    a.gaps.push_back({z, fill == "lava" ? GapFill::Lava : fill == "water" ? GapFill::Water : GapFill::Void});
                    Obstacle o;
                    o.isCircle = z.isCircle;
                    o.radius = z.box.half.x;
                    o.box = z.box;
                    o.low = o.gap = true;
                    a.obstacles.push_back(o);
                });
            }
        }
        if (j.contains("border") && a.round) { // the same as a ring of straight pieces
            const json& b = j["border"];
            float h = num(b, "h", 0.1f, 12), t = 0.6f;
            int n = int(std::ceil(2 * kPi * a.radius / 4.5f));
            for (int i = 0; i < n; ++i) {
                float turn = 2 * kPi * float(i) / float(n);
                Block k;
                k.kind = b.value("kind", "wall").substr(0, 32);
                k.solid = false;
                k.box = {dirFromAngle(turn) * (a.radius + t), turn, {t, (a.radius + t) * std::tan(kPi / float(n)) + 0.1f}};
                k.height = glm::mix(h, std::min(h, 0.8f), glm::clamp(std::sin(turn) * 2.2f, 0.f, 1.f));
                a.blocks.push_back(k);
            }
        }
        if (j.contains("border") && !a.round) { // the wall around the map; low towards the camera
            const json& b = j["border"];
            Block k;
            k.kind = b.value("kind", "wall").substr(0, 32);
            k.solid = false;
            float h = num(b, "h", 0.1f, 12), t = 0.6f;
            for (int side = 0; side < 4; ++side) {
                bool along = side < 2;
                float sign = side % 2 ? 1.f : -1.f;
                k.box = {along ? vec2(0, sign * (a.half.y + t)) : vec2(sign * (a.half.x + t), 0), 0, along ? vec2(a.half.x + 2 * t, t) : vec2(t, a.half.y)};
                k.height = side == 1 ? std::min(h, 0.8f) : h;
                a.blocks.push_back(k);
            }
        }
        a.cameraHalf = j.contains("camera") ? readVec2(j["camera"]) : a.half;
        if (j.contains("safeEnd")) a.safeEnd = readVec2(j["safeEnd"]);
        if (j.contains("players")) {
            vec2 p = readVec2(j["players"]);
            a.minPlayers = int(p.x);
            a.maxPlayers = int(p.y);
            if (a.minPlayers < 1 || a.maxPlayers > kMaxPlayers || a.minPlayers > a.maxPlayers) throw std::runtime_error("\"players\" must be [least, most], within 1-8");
        }
        std::string size = j.value("size", "duel");
        if (size != "duel" && size != "medium" && size != "large") throw std::runtime_error("\"size\" must be \"duel\", \"medium\" or \"large\"");
        a.size = size == "duel" ? MapSize::Duel : size == "medium" ? MapSize::Medium : MapSize::Large;

        const json& props = child(j, "props");
        if (props.size() > 500) throw std::runtime_error("too many props");
        for (const json& p : props) {
            Prop base;
            base.model = modelName(p);
            base.pos = readVec2(child(p, "pos"));
            base.y = p.value("y", 0.f);
            base.rotation = p.value("rot", 0.f) * kPi / 180;
            base.scale = glm::clamp(p.value("scale", 1.f), 0.01f, 50.f);
            int copies = p.value("mirror", true) && glm::length(base.pos) > 0.01f ? sym : 1;
            for (int i = 0; i < copies; ++i) {
                float turn = 2 * kPi * float(i) / float(sym);
                Prop q = base;
                q.pos = rotate(base.pos, turn);
                q.rotation = base.rotation - turn;
                a.props.push_back(q);
                if (!p.contains("collider")) continue;
                const json& c = p["collider"];
                Obstacle o;
                o.low = p.value("low", false);
                o.box.pos = q.pos;
                if (c.contains("offset")) o.box.pos += rotate(readVec2(c["offset"]), -q.rotation);
                o.box.angle = -q.rotation;
                if (c.contains("circle")) {
                    o.isCircle = true;
                    o.radius = num(c, "circle", 0.05f, 30);
                    o.box.half = vec2(o.radius);
                } else {
                    o.box.half = glm::max(readVec2(child(c, "box")), vec2(0.05f));
                }
                a.obstacles.push_back(o);
            }
        }

        auto spawns = [&](const char* key, int copies, float step, auto&& out) {
            for (const json& s : child(j, key))
                for (int i = 0; i < copies; ++i) {
                    float f = s.size() > 2 ? s[2].get<float>() * kPi / 180 : 0.f;
                    out(i, Spawn{rotate(readVec2(s), step * i), f + step * i});
                }
        };
        spawns("teamSpawns", 2, kPi, [&](int i, Spawn s) { a.teamSpawns[i].push_back(s); });
        spawns("ffaSpawns", sym, 2 * kPi / sym, [&](int, Spawn s) { a.ffaSpawns.push_back(s); });
        spawns("dummies", 1, 0, [&](int, Spawn s) { a.dummySpawns.push_back(s); });
        if (j.contains("sandbox")) spawns("sandbox", 1, 0, [&](int, Spawn s) { a.sandboxSpawns.push_back(s); });
        else a.sandboxSpawns = a.teamSpawns[0];
        if (a.sandboxSpawns.empty()) throw std::runtime_error("\"sandbox\" needs a spawn");
        if (a.teamSpawns[0].size() < 4) throw std::runtime_error("needs at least 4 \"teamSpawns\"");
        if (a.ffaSpawns.size() < kMaxPlayers) throw std::runtime_error("needs at least 8 free-for-all spawns after mirroring");
        auto check = [&](const std::vector<Spawn>& v, const char* what) {
            for (const Spawn& s : v)
                if (a.blocked(s.pos, 0.6f))
                    throw std::runtime_error(std::string(what) + " spawn at " + std::to_string(s.pos.x) + ", " + std::to_string(s.pos.y) + " is inside an obstacle");
        };
        if (a.defaultMode == Mode::LongNight) {
            spawns("graves", 1, 0, [&](int, Spawn s) { a.graves.push_back(s.pos); });
            a.altar = readVec2(child(j, "altar"));
            if (a.graves.size() < kMaxDummies || a.graves.size() > 40) throw std::runtime_error("needs 8 to 40 \"graves\"");
            for (vec2 g : a.graves)
                if (a.blocked(g, 0.7f)) throw std::runtime_error("the grave at " + std::to_string(g.x) + ", " + std::to_string(g.y) + " has no room for anybody to climb out");
            if (a.blocked(a.altar, 1.2f)) throw std::runtime_error("\"altar\" needs 1.2 units of free ground around it");
        }
        check(a.teamSpawns[0], "team");
        check(a.teamSpawns[1], "team");
        check(a.ffaSpawns, "ffa");
        check(a.dummySpawns, "dummy");
        check(a.sandboxSpawns, "sandbox");

        const json& points = child(j, "points");
        if (points.size() != 1 && points.size() != kMaxPoints) throw std::runtime_error("\"points\" needs 1 or 3 places");
        for (const json& p : points) {
            a.points.push_back(readVec2(p));
            if (a.blocked(a.points.back(), 1.6f)) // something may stand right in the middle, with room to walk all around it
                for (int i = 0; i < 24; ++i)
                    if (a.blocked(a.points.back() + dirFromAngle(2 * kPi * float(i) / 24) * 2.5f, 0.7f)) throw std::runtime_error("a capture point needs 1.6 units of free ground around it, or room to walk around whatever stands on it");
        }

        if (a.blocked(a.safeEnd, 1.6f)) throw std::runtime_error("\"safeEnd\" needs 1.6 units of free ground around it, the shrinking circle closes there");

        const json& t = child(j, "theme");
        a.theme = {readVec3(t, "skyTop"), readVec3(t, "skyBottom"), readVec3(t, "groundA"), readVec3(t, "groundB"),
                   readVec3(t, "sunColor"), readVec3(t, "ambient"), readVec3(t, "sunDir"), "", 4};
        if (t.contains("floor")) {
            a.theme.floorModel = modelName(t["floor"]);
            a.theme.floorTile = num(t["floor"], "tile", 0.5f, 50);
        }
        return a;
    } catch (const std::exception& e) {
        throw std::runtime_error("map \"" + id + "\": " + e.what());
    }
}

} // namespace wz
