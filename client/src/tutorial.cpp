#include "tutorial.hpp"

namespace wz {

namespace {
struct Lesson {
    const char* title;
    std::vector<Tutorial::Task> tasks;
    TrainingOptions options;
};
const Lesson& lesson(int step) {
    auto dummies = [](int n, DummyMode mode = DummyMode::Stand, DummySpell spell = DummySpell::Mixed, bool comeBack = true) { return TrainingOptions{n, mode, true, spell, comeBack}; };
    static const std::vector<Lesson> all = {
        {"Walk and aim",
         {{"Hold {move} to walk towards the cursor. Go to the shining circle.", "Put the cursor on the circle on the ground and keep {move} pressed until you stand in it.", 3}},
         dummies(0)},
        {"Mix and cast",
         {{"Press {earth}, then hold {cast} and let go: a rock flies at the cursor. Hit the dummy.", "Aim at the dummy with the cursor. The longer you hold {cast}, the harder and faster the rock."},
          {"Mix two or three elements, for example {fire} and {arcane}. Hold {cast} and hit the dummy.", "What you mix is what comes out. {fire} and {arcane} make a burning beam, {earth} and {fire} a burning rock."}},
         dummies(1)},
        {"Around you and on yourself",
         {{"Press any element, then {area} + {cast} to cast it all around you.", "Hold {area} while you press {cast}. This also works with two or three elements."},
          {"Press {life}, then {self} to heal yourself.", "{self} casts on yourself. Careful: other elements hurt you that way."}},
         dummies(2)},
        {"Combine and cancel",
         {{"{water} and {cold} melt together into ice. Press both, then {cast}.", "Ice takes only one of your three slots. {water} and {fire} become steam the same way."},
          {"Opposites cancel each other. Press {fire}, then {cold}.", "The other pairs are {water} and {lightning}, {earth} and {lightning}, {life} and {arcane}. {clear} throws everything away."}},
         dummies(1)},
        {"Soak them first",
         {{"Press {water} and hold {cast} to soak the dummy.", "The spray of water does not reach far. Get closer to the dummy."},
          {"Quick, while it is wet: hit it with {lightning}. Or freeze it with {cold} and smash it with {earth}.", "Lightning hurts a wet wizard much more. If the dummy is dry again, soak it with {water} once more."}},
         dummies(1)},
        {"Send it back",
         {{"Press {shield}, then {cast}: a barrier. It reflects beams.", "One {shield} alone makes the barrier. It stands where you aim, for a few seconds."},
          {"The dummy shows its elements before it casts. Raise a barrier towards it and send its beam back.", "Look at the dummy, wait until {arcane} appears above it, then press {shield} and {cast}. It must be able to see you."}},
         dummies(1, DummyMode::Cast, DummySpell::Beam)},
        {"Magicks",
         {{"Some mixes are magicks. Press {fire} {fire} {earth}, then {magick}, and watch the sky.", "Your magicks are at the bottom right, cast with {magick}, not with {cast}. Before a fight you choose which ones to take along."}},
         dummies(3)},
        {"The last test",
         {{"Three dummies fight back. Defeat them all!", "Keep moving, look at the elements above their heads, and heal yourself with {life} and {self}.", 3}},
         dummies(3, DummyMode::Fight, DummySpell::Mixed, false)},
    };
    return all[size_t(step)];
}
constexpr vec2 kPlaces[] = {{-1, -5}, {4, 3}, {-4, 4}}; // free ground on that map
} // namespace

const char* Tutorial::title() const { return m_step < kSteps ? lesson(m_step).title : "You are ready!"; }
std::vector<Tutorial::Task> Tutorial::tasks() const { return m_step < kSteps ? lesson(m_step).tasks : std::vector<Task>{}; }
TrainingOptions Tutorial::options() const { return lesson(std::min(m_step, kSteps - 1)).options; }
std::optional<vec2> Tutorial::marker() const {
    if (!m_on || Step(m_step) != Step::Walk || praise()) return {};
    return kPlaces[size_t(std::min(m_count, 2))];
}

void Tutorial::start(Training& t, const std::string& playerName) {
    leave(t);
    m_before = t.options;
    m_on = true;
    go(0);
    t.options = options();
    t.start(kMap, playerName);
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
    m_sent = false;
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
}

void Tutorial::update(Training& t, const Session& s, const WorldView& v, float dt) {
    if (!m_on) return;
    if (!t.active()) return leave(t);
    if (s.state != Session::State::Match || v.phase != Phase::Playing) return;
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
        if (!(a.status & StDummy) || !(a.status & StAlive)) continue;
        ++standing;
        if (a.status & StWet) {
            m_wet = 0;
            if (Step(m_step) == Step::Soak) done(0);
        }
    }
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
    case Step::Magick:
        if (e.type == EventType::MagickCast && e.actor == me) done(0);
        break;
    default: break;
    }
}

} // namespace wz
