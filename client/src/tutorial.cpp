#include "tutorial.hpp"

namespace wz {

namespace {
constexpr u8 kFriend = kMaxPlayers; // the first dummy, in the lesson about friends
struct Lesson {
    const char* title;
    const char* map;
    std::vector<Tutorial::Task> tasks;
    TrainingOptions options;
};
const Lesson& lesson(int step) {
    using enum Element;
    using At = Tutorial::At;
    constexpr const char *yard = "pumpkin_hollow", *bridge = "shattered_span", *chapel = "ruined_chapel";
    auto dummies = [](int n, DummyMode mode = DummyMode::Stand, DummySpell spell = DummySpell::Mixed, bool comeBack = true, Foe foe = Foe::None) { return TrainingOptions{n, mode, true, spell, comeBack, foe}; };
    static const std::vector<Lesson> all = {
        {"Walk", yard,
         {{"Hold {move} to walk into the light.", "Your wizard walks towards the cursor while you hold {move}.", 3, {}, "", At::Place}},
         dummies(0)},
        {"Cast", yard,
         {{"Press {earth}, hold {cast} and let go: a rock.", "Aim at the dummy. The longer you hold {cast}, the harder the rock.", 1, {Earth}, "Hold {cast}", At::Dummy},
          {"Mix {fire} and {arcane}: a burning beam.", "Up to three elements make one spell. Hold {cast} and aim at the dummy.", 1, {Fire, Arcane}, "Hold {cast}", At::Dummy}},
         dummies(1)},
        {"Around and on yourself", yard,
         {{"{area} + {cast} casts all around you.", "Press {fire}, then hold {area} while you press {cast}.", 1, {Fire}, "{area} + {cast}"},
          {"{life}, then {self}: you heal yourself.", "It never hurts you. {water} also puts out flames, {fire} dries you.", 1, {Life}, "{self}"}},
         dummies(2)},
        {"Melt and cancel", yard,
         {{"{water} and {cold} melt into ice. Throw it.", "{water} and {fire} become steam the same way.", 1, {Water, Cold}, "{cast}", At::Dummy},
          {"{fire} and {cold} cancel each other.", "{clear} throws away all you have queued.", 1, {Fire, Cold}}},
         dummies(1)},
        {"Wet, then lightning", yard,
         {{"Soak the dummy with {water}.", "The spray is short. Go closer and hold {cast}.", 1, {Water}, "Hold {cast}", At::Dummy},
          {"Now {lightning}: wet wizards take far more.", "If it is dry again, soak it once more. {cold} freezes the wet.", 1, {Lightning}, "{cast}", At::Dummy}},
         dummies(1)},
        {"Send it back", yard,
         {{"{shield} makes a barrier.", "Press {shield}, then {cast}. It stands in a half circle, towards your cursor.", 1, {Shield}, "{cast}"},
          {"See {arcane} above its head? Barrier! Its beam flies back.", "Aim at the dummy and wait for the sign. It has to see you.", 1, {Shield}, "{cast}", At::Dummy}},
         dummies(1, DummyMode::Cast, DummySpell::Beam)},
        {"Walls", yard,
         {{"{shield} and {earth} make a wall.", "One set of walls stands at a time: a new one replaces it.", 1, {Shield, Earth}, "{cast}"},
          {"See {earth} above its head? Let the wall take the rock.", "Aim at the dummy. It throws only while it can see you.", 1, {Shield, Earth}, "{cast}", At::Dummy}},
         dummies(1, DummyMode::Cast, DummySpell::Rock)},
        {"Mines", yard,
         {{"{shield} and {arcane} lay mines.", "They wait for somebody. New mines replace your old ones.", 1, {Shield, Arcane}, "{cast}"},
          {"Lay them where the dummy walks.", "Mines hurt everybody who is close, you too. Aim at its way.", 1, {Shield, Arcane}, "{cast}", At::Dummy}},
         dummies(1, DummyMode::Walk)},
        {"Friends", yard,
         {{"Spells hit friends too. Hit only the other one.", "Walk to where your friend is not in the way.", 1, {Earth}, "Hold {cast}", At::Dummy},
          {"{life} heals your friend.", "Go close, aim at your friend and hold {cast}.", 1, {Life}, "Hold {cast}", At::Friend}},
         dummies(2)},
        {"Magicks", yard,
         {{"{fire} {fire} {earth}, then {magick}. Watch the sky!", "Your magicks are at the lower right. You choose them before a match.", 1, {Fire, Fire, Earth}, "{magick}"}},
         dummies(3)},
        {"Edges", bridge,
         {{"Push the dummy into the chasm with {water}.", "Get the dummy between you and the chasm. Never turn your own back to one.", 1, {Water}, "Hold {cast}", At::Dummy}},
         dummies(1)},
        {"The dead rise", chapel,
         {{"Defeat the skeletons!", "Keep moving. They show their rocks before they throw. {life} and {self} heal you.", 2, {}, "", At::Dummy}},
         dummies(2, DummyMode::Stand, DummySpell::Mixed, false, Foe::Thrower)},
    };
    return all[size_t(step)];
}
constexpr vec2 kPlaces[] = {{-1, -5}, {4, 3}, {-4, 4}}; // free ground on that map
} // namespace

const char* Tutorial::name(int step) { return lesson(step).title; }
const char* Tutorial::title() const { return m_step < kSteps ? lesson(m_step).title : "You are ready!"; }
std::vector<Tutorial::Task> Tutorial::tasks() const { return m_step < kSteps ? lesson(m_step).tasks : std::vector<Task>{}; }
TrainingOptions Tutorial::options() const { return lesson(std::min(m_step, kSteps - 1)).options; }
const char* Tutorial::map() const { return lesson(std::min(m_step, kSteps - 1)).map; }

// What to press next. Whoever has something else in the queue starts over
std::string Tutorial::prompt(const ElementSet& queue) const {
    if (!m_on || finished() || praise()) return {};
    const Task t = tasks()[size_t(m_task)];
    if (t.mix.empty()) return {};
    auto same = [](const ElementSet& a, const ElementSet& b) { return a.n == b.n && std::is_permutation(a.e.begin(), a.e.begin() + a.n, b.e.begin()); };
    std::vector<Element> order = t.mix;
    std::sort(order.begin(), order.end());
    do { // in any order
        ElementSet q;
        for (size_t i = 0; i <= order.size(); ++i) {
            if (same(q, queue)) {
                if (i == order.size()) return t.then;
                std::string s;
                for (Element e : i == 0 ? t.mix : std::vector<Element>(order.begin() + long(i), order.end())) s += std::string(s.empty() ? "" : " ") + "{" + elementName(e) + "}";
                return s;
            }
            if (i < order.size()) pushElement(q, order[i]);
        }
    } while (std::next_permutation(order.begin(), order.end()));
    return "{clear}";
}

const ActorState* Tutorial::target(const WorldView& v, vec2 from) const {
    if (!m_on || finished() || praise()) return nullptr;
    const At at = tasks()[size_t(m_task)].at;
    const ActorState* best = nullptr;
    for (const ActorState& a : v.actors) {
        if (!(a.status & StDummy) || !(a.status & StAlive) || at == At::Nothing || at == At::Place) continue;
        if (friendly(a.id) != (at == At::Friend)) continue;
        if (!best || glm::length(a.pos - from) < glm::length(best->pos - from)) best = &a;
    }
    return best;
}
bool Tutorial::friendly(u8 id) const { return m_on && Step(m_step) == Step::Friends && id == kFriend; }

std::optional<vec2> Tutorial::marker() const {
    if (!m_on || Step(m_step) != Step::Walk || praise()) return {};
    return kPlaces[size_t(std::min(m_count, 2))];
}

void Tutorial::start(Training& t, const std::string& playerName, int step) {
    leave(t);
    m_before = t.options;
    m_on = true;
    m_player = playerName;
    go(glm::clamp(step, 0, kSteps - 1));
    t.options = options();
    t.start(map(), playerName);
    if (!t.active()) leave(t);
}
void Tutorial::travel(Training& t) {
    if (!m_on || !t.active() || t.map == map()) return;
    t.options = options();
    t.start(map(), m_player);
    if (!t.active()) leave(t);
}
void Tutorial::leave(Training& t) {
    if (!m_on) return;
    m_on = false;
    t.options = m_before;
}

void Tutorial::go(int step) {
    m_step = step;
    m_task = m_count = m_standing = 0;
    m_time = 0;
    m_wet = 100;
    m_oops = 0;
    m_hitFriend = 0;
    m_sent = false;
    m_walls.clear();
}
void Tutorial::repeat() { go(std::min(m_step, kSteps - 1)); }
void Tutorial::skip() {
    if (m_step < kSteps) go(m_step + 1);
}

void Tutorial::done(int task, int times) {
    if (!m_on || finished() || praise() || !m_sent || m_quiet > 0 || task != m_task) return;
    m_time = 0;
    m_count += times;
    if (m_count < tasks()[size_t(m_task)].count) return;
    m_count = 0;
    ++m_task;
    if (praise()) m_learned |= 1 << m_step;
}

void Tutorial::update(Training& t, const Session& s, const WorldView& v, float dt) {
    if (!m_on) return;
    if (!t.active()) return leave(t);
    if (s.state != Session::State::Match || v.phase != Phase::Playing || t.map != map()) return;
    m_oops = std::max(0.f, m_oops - dt);
    if (!m_sent) { // a new step: everything as at the beginning
        m_sent = true;
        m_quiet = 0.6f;
        t.options = options();
        if (finished()) t.options.dummies = 0; // nobody disturbs the end
        t.apply(2);
        return;
    }
    if (finished()) return;
    m_time += dt;
    if (praise()) {
        if (m_time > kPraise) go(m_step + 1);
        return;
    }
    if ((m_quiet -= dt) > 0) return;

    const ActorState* me = nullptr;
    int standing = 0;
    m_wet += dt;
    for (const ActorState& a : v.actors) {
        if (a.id == s.slot) me = &a;
        if (friendly(a.id)) m_friend = a.pos;
        if (!(a.status & StDummy) || !(a.status & StAlive)) continue;
        ++standing;
        if (a.status & StWet) {
            m_wet = 0;
            if (Step(m_step) == Step::Soak) done(0);
        }
    }
    m_walls.clear();
    for (const StructureState& w : v.structures)
        if (w.kind == StructureKind::SolidWall) m_walls.push_back(w.box);
    if (const auto p = marker(); p && me && me->status & StAlive && glm::length(me->pos - *p) < 1.1f) done(0);
    if (Step(m_step) == Step::Fight) {
        const int all = tasks()[0].count;
        if (standing == all) m_standing = all; // now they are there
        if (m_standing && all - standing > m_count) done(0, all - standing - m_count);
    }
}

void Tutorial::onElements(const ElementSet& before, const ElementSet& after) {
    if (after.n < before.n && Step(m_step) == Step::Mix) done(1);
}

// Everything here has been decided by the server
void Tutorial::onEvent(const GameEvent& e, const Session& s) {
    if (!m_on || finished()) return;
    const u8 me = s.slot;
    const bool onDummy = e.type == EventType::Hit && e.actor >= kMaxPlayers && e.actor < kMaxActors, mine = onDummy && e.other == me;
    const bool cast = e.type == EventType::Cast && e.actor == me;
    switch (Step(m_step)) {
    case Step::Cast:
        if (mine && m_task == 0 && e.elems.has(Element::Earth)) done(0);
        else if (mine && std::any_of(e.elems.e.begin(), e.elems.e.begin() + e.elems.n, [&](Element x) { return x != e.elems.e[0]; })) done(1);
        break;
    case Step::Around:
        if (cast && CastKind(e.value) == CastKind::Area) done(0);
        if (cast && CastKind(e.value) == CastKind::Self && e.elems.has(Element::Life)) done(1);
        break;
    case Step::Mix:
        if (cast && (e.elems.has(Element::Ice) || e.elems.has(Element::Steam))) done(0);
        break;
    case Step::Soak:
        if (mine && ((e.elems.has(Element::Lightning) && m_wet < 1.5f) || e.flags & HitCracked)) done(1);
        break;
    case Step::Reflect:
        if (cast && CastKind(e.value) == CastKind::Structure && withoutShield(e.elems).empty()) done(0);
        if (onDummy && e.other == e.actor) done(1);
        break;
    case Step::Walls:
        if (cast && CastKind(e.value) == CastKind::Structure && shieldStructure(e.elems) == StructureKind::SolidWall) done(0);
        if (e.type == EventType::Impact && e.actor >= kMaxPlayers && e.actor < kMaxActors && e.other == kNoActor && std::any_of(m_walls.begin(), m_walls.end(), [&](const Obb& w) { return distanceTo(w, e.pos) < 0.7f; })) done(1);
        break;
    case Step::Mines:
        if (cast && CastKind(e.value) == CastKind::Structure && shieldStructure(e.elems) == StructureKind::Mine) done(0);
        if (mine && e.elems.has(Element::Arcane) && !(e.flags & HitSustained)) done(1); // not with a beam
        break;
    case Step::Friends:
        if (mine && e.actor == kFriend) m_oops = 3, m_hitFriend = e.tick;
        else if (mine && (!m_hitFriend || e.tick > m_hitFriend + 30)) done(0);
        if (cast && e.elems.has(Element::Life) && (CastKind(e.value) != CastKind::Self) && CastKind(e.value) != CastKind::Structure) {
            const vec2 to = m_friend - s.self.pos;
            const float away = glm::length(to);
            if (away < 6 && (CastKind(e.value) == CastKind::Area || away < 1 || glm::dot(to / away, dirFromAngle(e.a)) > 0.85f)) done(1);
        }
        break;
    case Step::Edges:
        if (e.type == EventType::Death && e.actor >= kMaxPlayers && e.actor < kMaxActors && e.flags & DeathFell) done(0);
        break;
    case Step::Magick:
        if (e.type == EventType::MagickCast && e.actor == me) m_quiet = 0, done(0); // also right at the start: they would have to wait for its cooldown
        break;
    default: break;
    }
}

} // namespace wz
