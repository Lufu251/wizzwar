#include "core.hpp"

namespace wz {

static float approach(float v, float dt) { return std::max(0.f, v - dt); }
static constexpr float kClosestWall = 1.1f; // between a wizard and the middle of the wall they raise
static constexpr float kKeepSide = 3; // how much longer the way around something may be before a wizard who already took it turns back

void tickCoreStatus(PlayerCore& p) {
    p.haste = approach(p.haste, kDt);
    p.chill = approach(p.chill, kDt);
    p.freeze = approach(p.freeze, kDt);
}

float moveSpeedScale(const PlayerCore& p, const GameData& gd) {
    float s = 1;
    if (p.haste > 0) s *= gd.haste.speedScale;
    if (p.chill > 0) s *= gd.chilled.speedScale;
    if (p.cast == CastState::Charging) s *= p.spell.has(Element::Earth) ? gd.rock.moveSpeedScale : gd.shards.moveSpeedScale;
    if (p.cast == CastState::Beam) s *= gd.beam.moveSpeedScale;
    if (p.cast == CastState::Spray) s *= gd.spray.moveSpeedScale;
    return s;
}

static vec2 teleportTarget(const PlayerCore& p, vec2 aim, const StepEnv& env) {
    vec2 d = aim - p.pos;
    float len = std::min(glm::length(d), env.gd.teleportRange);
    if (len < 0.01f) return p.pos;
    d = glm::normalize(d);
    // Walk back from the wanted spot until there is room to stand.
    for (float t = len; t > 0; t -= 0.25f) {
        vec2 q = p.pos + d * t;
        if (env.arena.blocked(q, env.gd.wizard.radius)) continue;
        bool free = true;
        for (const Obb& w : env.walls) free = free && distanceTo(w, q) > env.gd.wizard.radius;
        if (free) return q;
    }
    return p.pos;
}

// The wizard closest to the cursor, within reach. nullptr = nobody
static const vec2* swapTarget(const PlayerCore& p, vec2 aim, const StepEnv& env) {
    const vec2* best = nullptr;
    float most = env.gd.swap.aimRadius;
    for (const vec2& o : env.others)
        if (float d = glm::length(o - aim); d <= most && glm::length(o - p.pos) <= env.gd.swap.range) most = d, best = &o;
    return best;
}
void applySwap(std::vector<vec2>& others, const CastEvent& c) {
    if (c.kind != CastKind::Magick || c.magick != Magick::Swap) return;
    auto far = [&](vec2 a) { return glm::length(a - c.target); };
    auto it = std::min_element(others.begin(), others.end(), [&](vec2 a, vec2 b) { return far(a) < far(b); });
    if (it != others.end()) *it = c.pos;
}

// The surfaces that a wizard touches, as directions pointing away from them.
struct Touching {
    std::array<vec2, 12> normals;
    int n = 0;
    // The one that a step along "dir" runs into the hardest, or nullptr if the way is free.
    const vec2* against(vec2 dir) const {
        const vec2* worst = nullptr;
        float into = -0.01f;
        for (int i = 0; i < n; ++i)
            if (float d = glm::dot(dir, normals[size_t(i)]); d < into) into = d, worst = &normals[size_t(i)];
        return worst;
    }
};
static Touching touching(vec2 pos, const StepEnv& env) {
    const float reach = env.gd.wizard.radius + 0.06f;
    Touching t;
    auto look = [&](vec2 m, float gap) { // m points from the surface to the wizard
        float len = glm::length(m);
        if (len >= 1e-4f && gap <= reach && t.n < int(t.normals.size())) t.normals[size_t(t.n++)] = m / len;
    };
    auto box = [&](const Obb& b) {
        vec2 l = toLocal(b, pos), m = dirToWorld(b, l - glm::clamp(l, -b.half, b.half));
        look(m, glm::length(m));
    };
    for (const Obstacle& ob : env.arena.obstacles) {
        if (ob.isCircle) look(pos - ob.box.pos, glm::length(pos - ob.box.pos) - ob.radius);
        else box(ob.box);
    }
    for (const Obb& b : env.walls) box(b);
    return t;
}
static void pushOutOfMap(vec2& pos, float r, const StepEnv& env, bool overGaps = false) {
    for (const Obstacle& ob : env.arena.obstacles) {
        if (ob.gap && overGaps) continue;
        if (ob.isCircle) pushOutCircle(ob.box.pos, ob.radius, pos, r);
        else pushOut(ob.box, pos, r);
    }
    env.arena.clampInside(pos, r);
}
static void pushOutOfAll(vec2& pos, float r, const StepEnv& env, bool overGaps = false) {
    for (const Obb& b : env.walls) pushOut(b, pos, r);
    pushOutOfMap(pos, r, env, overGaps);
}

// Feels its way along the obstacle on one side. Returns how long the whole way to the aim is, or "limit" if it is too long.
// first: where the first step leads
static float wayAround(vec2 pos, vec2 aim, float side, float limit, const StepEnv& env, vec2& first) {
    constexpr float kStep = 0.2f;
    const float r = env.gd.wizard.radius;
    vec2 p = pos;
    int free = 0; // steps without touching anything. A single one can be the joint between two walls
    for (float walked = 0; walked + glm::length(aim - p) < limit; walked += kStep) {
        vec2 to = aim - p;
        float len = glm::length(to);
        if (len < r) return walked;
        Touching t = touching(p, env);
        const vec2* n = t.against(to / len);
        if (!n) {
            if (++free > 3) return walked + len; // straight on from here
            p += to / len * kStep;
            pushOutOfAll(p, r, env);
            continue;
        }
        free = 0;
        vec2 heading = vec2(-n->y, n->x) * side;
        if (const vec2* m = t.against(heading)) heading = vec2(-m->y, m->x) * side; // the next piece of the same wall
        vec2 before = p;
        p += heading * kStep;
        pushOutOfAll(p, r, env);
        if (walked == 0) first = p - pos;
        if (glm::length(p - before) < kStep * 0.3f) return limit; // wedged, or at the edge of the map
    }
    return limit;
}

// Turns a walking direction that runs into something into one that slides along it. If the cursor is behind something small,
// the wizard walks around it on the shorter side. Returns a direction with a length of 0..1.
// It weighs everything the wizard touches at once: taking the surfaces in turns makes them tremble where two walls meet.
static vec2 steer(vec2 pos, vec2 vel, vec2 dir, vec2 aim, const StepEnv& env) {
    const auto& w = env.gd.wizard;
    const Touching t = touching(pos, env);
    const vec2* n = t.against(dir);
    if (!n) return dir;
    auto slide = [&](vec2 want) { // along one of the surfaces, into none of them, as close to "want" as possible
        std::pair<vec2, float> best{vec2(0), 0.f};
        for (int i = 0; i < t.n; ++i)
            for (float side : {1.f, -1.f}) {
                vec2 d = vec2(-t.normals[size_t(i)].y, t.normals[size_t(i)].x) * side;
                if (float gain = glm::dot(d, want); gain > best.second && !t.against(d)) best = {d, gain};
            }
        return best;
    };
    if (w.cornerAssist > 0 && glm::length(aim - pos) > w.radius) {
        const vec2 left{-n->y, n->x};
        const float limit = glm::length(aim - pos) + w.cornerAssist;
        // No change of mind halfway: the side already taken may be a bit longer than allowed, and much longer than the other
        const float along = glm::dot(vel, left), limitA = limit + (along > 0.5f ? 0.5f : 0.f), limitB = limit + (along < -0.5f ? 0.5f : 0.f);
        vec2 firstA{0}, firstB{0};
        float a = wayAround(pos, aim, 1, limitA, env, firstA), b = wayAround(pos, aim, -1, limitB, env, firstB);
        if (a < limitA || b < limitB) {
            if (along > 0.5f && a < limitA) a -= kKeepSide;
            if (along < -0.5f && b < limitB) b -= kKeepSide;
            vec2 around = a < limitA && (b >= limitB || a <= b) ? firstA : firstB;
            around /= std::max(glm::length(around), 1e-4f);
            if (!t.against(around)) return around;
            if (auto [next, gain] = slide(around); gain > 0.12f) return next;
        }
    }
    // Otherwise never away from the cursor. In a corner there may be no such way: stand still
    auto [next, gain] = slide(dir);
    float speed = std::min(1.f, gain * w.slideBoost);
    return speed < 0.05f ? vec2(0) : next * speed;
}

static void move(PlayerCore& p, const InputCmd& in, const StepEnv& env) {
    const auto& w = env.gd.wizard;
    vec2 toAim = in.aim - p.pos;
    float dist = glm::length(toAim);

    if (dist > 0.05f) {
        float rate = env.turn * w.turnRate;
        if (p.cast == CastState::Beam) rate = std::min(rate, env.gd.beam.turnRate);
        if (p.cast == CastState::Spray) rate = std::min(rate, env.gd.spray.turnRate);
        if (p.cast == CastState::Charging) rate = std::min(rate, w.chargeTurnRate);
        float diff = wrapAngle(angleOf(toAim) - p.facing);
        p.facing = wrapAngle(p.facing + glm::clamp(diff, -rate * kDt, rate * kDt));
    }
    vec2 want{0};
    float top = w.moveSpeed * env.speed * moveSpeedScale(p, env.gd);
    if ((in.buttons & BtnMove) && dist > 0.1f) want = steer(p.pos, p.vel, toAim / dist, in.aim, env) * std::min(top, dist * 12); // eases in to the cursor
    bool brake = glm::dot(want, want) < 0.01f || glm::dot(want, p.vel) < 0;
    float change = std::max(top, w.moveSpeed) / (brake ? w.stopTime : w.accelTime) * kDt;
    if (!env.arena.ice.empty() && env.arena.onIce(p.pos)) change /= w.iceSlide;
    vec2 d = want - p.vel;
    float len = glm::length(d);
    p.vel = len <= change ? want : p.vel + d / len * change;
    p.pos += p.vel * kDt;
}

static void collide(PlayerCore& p, const StepEnv& env) {
    const auto& w = env.gd.wizard;
    float r = w.radius, decay = w.knockbackDecay;
    // Only a strong push carries over an edge. Walking, sliding and being shoved aside never do.
    bool flying = !env.arena.gaps.empty() && glm::dot(p.push, p.push) >= w.fallPush * w.fallPush;
    if (!env.arena.ice.empty() && env.arena.onIce(p.pos)) decay *= w.iceKnockbackDecay;
    p.pos += p.push * kDt;
    if (flying && env.arena.overGap(p.pos)) {
        p.fell = true;
        return;
    }
    p.push *= std::exp(-decay * kDt);
    if (glm::dot(p.push, p.push) < 0.01f) p.push = {};

    for (vec2 o : env.others) { // soft: only move half of the overlap per tick
        vec2 q = p.pos;
        if (pushOutCircle(o, r, q, r)) p.pos = glm::mix(p.pos, q, 0.5f);
    }
    if (env.walls.empty()) {
        for (int i = 0; i < 2; ++i) pushOutOfMap(p.pos, r, env, flying);
        return;
    }
    auto deepest = [&](vec2 at) { // how far the wizard is inside a spell wall
        float d = 0;
        for (const Obb& b : env.walls) d = std::max(d, r - distanceTo(b, at));
        return d;
    };
    const vec2 before = p.pos;
    bool settled = false;
    for (int i = 0; i < 8 && !settled; ++i) {
        pushOutOfAll(p.pos, r, env, flying);
        settled = deepest(p.pos) < 0.01f;
    }
    if (settled || deepest(p.pos) < 0.15f) {
        // Someone a wall was raised on is shoved out quickly, but not in a single jump
        vec2 shove = p.pos - before;
        float len = glm::length(shove), most = 0.12f + glm::length(p.vel + p.push) * kDt;
        if (len <= most) return;
        p.pos = before + shove / len * most;
        for (int i = 0; i < 2; ++i) pushOutOfMap(p.pos, r, env, flying);
        return;
    }
    // No room between the walls, or between them and the map: the spell walls give way until there is.
    p.pos = before;
    for (int i = 0; i < 2; ++i) pushOutOfMap(p.pos, r, env, flying);
}

static void advance(PlayerCore& p, const InputCmd& in, const StepEnv& env, std::vector<CastEvent>& out) {
    const GameData& gd = env.gd;
    p.cooldown = approach(p.cooldown, kDt);
    for (float& c : p.magickCd) c = approach(c, kDt);
    if (!p.alive || p.fell) return;

    auto emit = [&](CastKind k, const ElementSet& s, float charge = 0) -> CastEvent& {
        CastEvent e{k, s, charge, p.pos, p.facing};
        e.seq = p.castSeq;
        return out.emplace_back(e);
    };
    auto endCast = [&](float cd) {
        p.cast = CastState::None;
        p.spell.clear();
        p.castTime = 0;
        p.cooldown = std::max(p.cooldown, cd);
    };

    bool held = in.buttons & BtnCast;
    bool pressed = held && !p.castHeld;
    p.castHeld = held;

    auto fail = [&](CastFail why, Magick m = Magick::None) {
        CastEvent& e = emit(CastKind::Fail, p.queue);
        e.fail = why;
        e.magick = m;
    };
    auto stopWaiting = [&] { // the elements pressed in the meantime start the next spell
        p.castWant = 0;
        for (int i = 0; i < p.laterCount; ++i) pushElement(p.queue, p.later[i]);
        p.laterCount = 0;
    };
    if (in.buttons & BtnClear) { // forget everything that is not cast yet. What was pressed in the same tick comes after it
        p.queue.clear();
        p.castWant = 0;
        p.laterCount = 0;
    }
    // A held button waits as long as it takes, everything else only for a moment
    if (p.castWant > 0 && !(p.wantButton == BtnCast && held) && (p.castWant = approach(p.castWant, kDt)) <= 0) {
        Magick m = p.wantButton == BtnMagick ? gd.findMagick(p.queue) : Magick::None;
        fail(m != Magick::None && p.magickCd[int(m)] > 0 ? CastFail::MagickCooldown : CastFail::TooEarly, m);
        stopWaiting();
    }
    for (int i = 0; i < in.pressCount; ++i) {
        if (p.castWant <= 0) pushElement(p.queue, in.presses[i]);
        else if (p.laterCount < kMaxLaterElements) p.later[p.laterCount++] = in.presses[i];
    }
    u8 want = pressed ? u8(BtnCast) : u8(0);
    for (u8 b : {u8(BtnArea), u8(BtnSelf), u8(BtnMagick)})
        if (in.buttons & b) want = b;
    if (want) {
        const float buffer = gd.wizard.inputBuffer;
        float wait = std::max(p.cooldown, p.freeze);
        Magick m = want == BtnMagick ? gd.findMagick(p.queue) : Magick::None;
        if (p.castWant > 0 && p.laterCount > 0) fail(CastFail::TooEarly); // only one spell can wait
        else if (p.queue.empty()) fail(CastFail::EmptyQueue);
        else if (want == BtnMagick && m == Magick::None) fail(CastFail::NoMagick);
        else if (want == BtnMagick && !hasMagick(p.magicks, m)) fail(CastFail::NotTaken, m);
        else if (want == BtnMagick && p.magickCd[int(m)] > buffer) fail(CastFail::MagickCooldown, m);
        else if (want != BtnCast && wait > buffer) fail(CastFail::TooEarly);
        else {
            p.castWant = std::max(buffer, kDt);
            p.wantButton = want;
        }
    }

    if (p.freeze > 0) {
        if (p.cast == CastState::Beam || p.cast == CastState::Spray) emit(CastKind::SustainEnd, p.spell);
        if (p.cast != CastState::None) endCast(gd.castCooldown);
        p.vel = {};
        collide(p, env);
        return;
    }

    move(p, in, env);

    // Continue a cast in progress
    if (p.cast == CastState::Charging) {
        p.castTime += kDt;
        if (!held) {
            float full = p.spell.has(Element::Earth) ? gd.rock.chargeTime : gd.shards.chargeTime;
            emit(CastKind::Projectile, p.spell, glm::clamp(p.castTime / full, 0.f, 1.f));
            endCast(gd.castCooldown);
        }
    } else if (p.cast != CastState::None) {
        p.castTime += kDt;
        float limit = p.cast == CastState::Beam ? gd.beam.maxDuration : gd.spray.maxDuration;
        if (!held || p.castTime >= limit) {
            emit(CastKind::SustainEnd, p.spell);
            endCast(gd.castCooldown);
        }
    }

    // Start a new one
    Magick magick = p.castWant > 0 && p.wantButton == BtnMagick ? gd.findMagick(p.queue) : Magick::None;
    if (!hasMagick(p.magicks, magick)) magick = Magick::None;
    bool swapped = false;
    if (p.cast == CastState::None && p.cooldown <= 0 && p.castWant > 0 && (magick == Magick::None || p.magickCd[int(magick)] <= 0)) {
        if (p.wantButton == BtnMagick) {
            const vec2* other = magick == Magick::Swap ? swapTarget(p, in.aim, env) : nullptr;
            if (magick == Magick::Swap && !other) fail(CastFail::NoTarget, magick);
            else if (Magick m = magick; m != Magick::None) {
                ++p.castSeq;
                CastEvent& e = emit(CastKind::Magick, p.queue);
                e.magick = m;
                p.queue.clear();
                p.magickCd[int(m)] = gd.magickCooldown[int(m)];
                p.cooldown = gd.castCooldown;
                if (m == Magick::Teleport) {
                    e.target = teleportTarget(p, in.aim, env);
                    p.pos = e.target;
                    p.push = {};
                } else if (m == Magick::Swap) {
                    e.target = *other;
                    p.pos = *other;
                    p.push = {};
                    swapped = true;
                } else if (float range = gd.magickRange(m); range > 0) {
                    vec2 d = in.aim - p.pos;
                    float len = glm::length(d);
                    e.target = len > range ? p.pos + d / len * range : in.aim;
                    env.arena.clampInside(e.target, 0);
                } else {
                    e.target = p.pos;
                    if (m == Magick::Haste) p.haste = gd.haste.duration;
                }
            }
        } else if (p.wantButton == BtnSelf) {
            ++p.castSeq;
            emit(CastKind::Self, p.queue);
            p.queue.clear();
            p.cooldown = gd.self.cooldown;
        } else if (p.wantButton == BtnArea && !p.queue.has(Element::Shield)) { // walls and mines always stand towards the cursor
            ++p.castSeq;
            emit(CastKind::Area, p.queue);
            p.queue.clear();
            p.cooldown = gd.area.cooldown;
        } else {
            ++p.castSeq;
            ElementSet s = p.queue;
            p.queue.clear();
            switch (forwardForm(s)) {
            case Form::Barrier: emit(CastKind::Structure, s); p.cooldown = gd.castCooldown; break;
            case Form::Lightning: emit(CastKind::Lightning, s); p.cooldown = gd.lightning.cooldown; break;
            case Form::Projectile: p.cast = CastState::Charging; p.spell = s; p.castTime = 0; break;
            case Form::Beam: p.cast = CastState::Beam; p.spell = s; p.castTime = 0; emit(CastKind::SustainStart, s); break;
            case Form::Spray: p.cast = CastState::Spray; p.spell = s; p.castTime = 0; emit(CastKind::SustainStart, s); break;
            case Form::None: break;
            }
        }
        stopWaiting();
    }
    if (!swapped) collide(p, env); // for this tick the other wizard is still in the list at the same place
}

void stepCore(PlayerCore& p, const InputCmd& in, const StepEnv& env, std::vector<CastEvent>& out) {
    advance(p, in, env, out);
    if (p.noCooldowns) p.cooldown = 0, p.magickCd = {};
}

StructurePlan planStructure(const ElementSet& spell, vec2 pos, float facing, bool circle, const GameData& gd, const Arena& arena, bool capture) {
    StructurePlan plan{shieldStructure(spell), withoutShield(spell), {}};
    const auto& d = gd.structure(plan.kind);
    bool mines = plan.kind == StructureKind::Mine;
    // Whether a wall can stand here: within the map, not over a hole, not inside or behind a building. Solid walls need room between low cover too
    auto room = [&](vec2 at) {
        vec2 q = at;
        arena.clampInside(q, 0);
        if (glm::length(q - at) > 1e-4f || arena.overGap(at)) return false;
        if (plan.kind == StructureKind::SolidWall ? arena.blocked(at, 0) : arena.hitsTall(at, 0)) return false;
        return arena.lineOfSight(pos, at);
    };
    auto place = [&](vec2 at, float angle, float halfLen) {
        if (mines) {
            bool onPoint = capture && std::any_of(arena.points.begin(), arena.points.end(), [&](vec2 p) { return glm::length(p - at) < gd.capture.radius; });
            if (!onPoint && !arena.blocked(at, 0.2f)) plan.boxes.push_back({at, angle, {halfLen, d.halfThickness}});
            return;
        }
        // Keep the parts of the piece that have room. They end right at the obstacle, so nobody slips past
        constexpr float kGrain = 0.05f, kShortest = 0.6f;
        const vec2 along = dirFromAngle(angle);
        const int n = int(std::ceil(2 * halfLen / kGrain));
        int from = -1;
        for (int i = 0; i <= n + 1; ++i) {
            bool free = i <= n && room(at + along * (-halfLen + 2 * halfLen * float(i) / float(n)));
            if (free && from < 0) from = i;
            if (free || from < 0) continue;
            float a = -halfLen + 2 * halfLen * float(from) / float(n), b = -halfLen + 2 * halfLen * float(i - 1) / float(n);
            from = -1;
            if (b - a >= std::min(kShortest, 2 * halfLen - kGrain) && plan.boxes.size() < 16) plan.boxes.push_back({at + along * ((a + b) / 2), angle, {(b - a) / 2, d.halfThickness}});
        }
    };
    float r = circle ? gd.barriers.circleRadius : d.radius;
    if (!circle && !mines) { // something is in the way: closer to the caster
        float closer = r;
        while (closer - 0.1f > kClosestWall && !room(pos + dirFromAngle(facing) * closer)) closer -= 0.1f;
        if (room(pos + dirFromAngle(facing) * closer)) r = closer; // otherwise only the sides can stand
    }
    // An odd number for the half circle: one piece faces the cursor squarely, so a beam from there goes back to where it came from
    const int n = circle ? 8 : mines ? gd.mines.count : 5;
    const float step = (circle ? 2 * kPi : kPi) / float(n), half = mines ? d.halfThickness : r * std::tan(step / 2) * 0.98f;
    for (int i = 0; i < n; ++i) {
        const float a = facing + step * (circle ? float(i) : float(i) - float(n - 1) * 0.5f);
        place(pos + dirFromAngle(a) * r, wrapAngle(a + kPi / 2), half); // wrapped: snapshots hold no more than one turn
    }
    return plan;
}

bool pathClear(vec2 a, vec2 b, const Arena& arena, std::span<const Obb> walls) {
    vec2 d = b - a;
    float len = glm::length(d);
    if (len < 0.05f) return true;
    d /= len;
    // Start slightly off the surface that was hit, so a blast on a wall is not blocked by that wall.
    if (!arena.lineOfSight(a + d * std::min(0.05f, len), b)) return false;
    for (const Obb& w : walls)
        if (distanceTo(w, a) > 0.1f && rayObb(a, d, len, w)) return false;
    return true;
}

std::vector<BeamLeg> traceBeam(vec2 from, vec2 dir, u8 caster, const GameData& gd, const Arena& arena, std::span<const BeamWall> walls, std::span<const BeamTarget> targets) {
    std::vector<BeamLeg> path;
    float left = gd.beam.range;
    int last = -1; // flat, so the next leg cannot meet the same barrier again
    for (int bounce = 0;; ++bounce) {
        BeamLeg leg;
        leg.from = from;
        if (last >= 0) leg.mirrorOwner = walls[size_t(last)].owner;
        float d = arena.raycast(from, dir, left);
        for (int i = 0; i < int(walls.size()); ++i)
            if (i != last)
                if (auto t = rayObb(from, dir, d, walls[size_t(i)].box); t && *t < d) d = *t, leg.wall = i;
        for (const BeamTarget& a : targets) {
            if (a.id == caster && (bounce == 0 || glm::dot(from - a.pos, dir) > 0)) continue; // leaving the caster, not hitting them
            if (auto t = rayCircle(from, dir, d, a.pos, gd.wizard.radius * a.size + gd.beam.width); t && *t < d) d = *t, leg.target = a.id, leg.wall = -1;
        }
        leg.to = from + dir * d;
        left -= d;
        leg.bounces = leg.wall >= 0 && walls[size_t(leg.wall)].mirror && d > 0 && bounce < gd.beam.maxReflections && left > 0.05f;
        path.push_back(leg);
        if (!leg.bounces) return path;
        const Obb& b = walls[size_t(leg.wall)].box;
        vec2 l = toLocal(b, leg.to), gap = b.half - glm::abs(l);
        vec2 n = dirToWorld(b, gap.x < gap.y ? vec2(std::copysign(1.f, l.x), 0) : vec2(0, std::copysign(1.f, l.y)));
        dir = glm::normalize(dir - n * (2 * glm::dot(dir, n)));
        from = leg.to;
        last = leg.wall;
    }
}

std::vector<LightningBolt> planLightning(const CastEvent& c, const GameData& gd, const Arena& arena, std::span<const Obb> walls, std::span<const LightningTarget> targets) {
    const auto& L = gd.lightning;
    std::vector<LightningBolt> path;
    std::vector<bool> done(targets.size());
    vec2 from = c.pos;
    float scale = L.damageScale;
    for (int n = 0; n < L.maxTargets; ++n) {
        int best = -1;
        float bestD = 1e9f;
        for (size_t i = 0; i < targets.size(); ++i) {
            if (done[i]) continue;
            vec2 d = targets[i].pos - from;
            float len = glm::length(d);
            if (n == 0) {
                if (len > L.range + gd.wizard.radius * targets[i].size) continue;
                float slack = std::asin(std::min(1.f, gd.wizard.radius * targets[i].size / std::max(len, 0.01f)));
                if (std::abs(wrapAngle(angleOf(d) - c.facing)) > L.cone / 2 + slack) continue;
            } else if (len > L.jumpRange) continue;
            if (len < bestD && pathClear(from, targets[i].pos, arena, walls)) {
                best = int(i);
                bestD = len;
            }
        }
        if (best < 0) {
            if (n > 0) break; // nothing there at all: fizzle into the first wall
            vec2 dir = dirFromAngle(c.facing);
            float d = arena.raycast(from, dir, L.range);
            int wall = -1;
            for (size_t i = 0; i < walls.size(); ++i)
                if (auto t = rayObb(from, dir, d, walls[i]); t && *t < d) d = *t, wall = int(i);
            path.push_back({from, from + dir * d, kNoActor, wall, scale});
            break;
        }
        done[size_t(best)] = true;
        path.push_back({from, targets[size_t(best)].pos, targets[size_t(best)].id, -1, scale});
        from = targets[size_t(best)].pos;
        scale *= L.jumpFalloff;
    }
    return path;
}

Flight flyOn(vec2 pos, vec2 vel, float radius, const GameData& gd, const Arena& arena, std::span<const Obb> walls, std::span<const LightningTarget> targets) {
    const float speed = glm::length(vel);
    const vec2 dir = vel / speed;
    Flight f{speed * kDt};
    f.stop = arena.hitsTall(pos, radius * 0.5f);
    if (f.stop) f.dist = 0;
    if (const float d = arena.raycast(pos, dir, f.dist, radius * 0.5f); d < f.dist) f.dist = d, f.stop = true;
    for (size_t i = 0; i < walls.size(); ++i)
        if (auto t = rayObb(pos, dir, f.dist, walls[i], radius)) f.dist = *t, f.wall = int(i), f.stop = true;
    for (const LightningTarget& a : targets)
        if (auto t = rayCircle(pos, dir, f.dist, a.pos, radius + gd.wizard.radius * a.size)) f.dist = *t, f.victim = a.id, f.wall = -1, f.stop = true;
    return f;
}

std::vector<Shot> projectileShots(const CastEvent& c, const GameData& gd) {
    std::vector<Shot> v;
    if (c.spell.has(Element::Earth)) {
        const auto& r = gd.rock;
        vec2 d = dirFromAngle(c.facing);
        v.push_back({c.pos + d * 0.9f, d * glm::mix(r.speedMin, r.speedMax, c.charge), r.radius, r.lifetime,
                     glm::mix(r.damageScaleMin, r.damageScaleMax, c.charge), ProjectileKind::Rock});
    } else {
        const auto& s = gd.shards;
        int n = s.count + s.countPerExtraIce * (c.spell.count(Element::Ice) - 1);
        float spread = glm::mix(s.spreadMax, s.spreadMin, c.charge);
        for (int i = 0; i < n; ++i) {
            float a = c.facing + (n > 1 ? spread * (float(i) / float(n - 1) - 0.5f) : 0.f);
            vec2 d = dirFromAngle(a);
            v.push_back({c.pos + d * 0.9f, d * glm::mix(s.speedMin, s.speedMax, c.charge), s.radius, s.lifetime,
                         glm::mix(s.damageScaleMin, s.damageScaleMax, c.charge), ProjectileKind::Shard});
        }
    }
    return v;
}

} // namespace wz
