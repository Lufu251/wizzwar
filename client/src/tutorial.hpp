// The lessons for new players: what to do, and whether it is done. No rendering and no interface code, so the tests can play it.
#pragma once
#include "net/session.hpp"
#include "net/training.hpp"

namespace wz {

class Tutorial {
public:
    enum class Step { Walk, Cast, Around, Mix, Soak, Reflect, Magick, Fight, Count };
    static constexpr int kSteps = int(Step::Count);
    static constexpr float kHintAfter = 20, kPraise = 1.6f; // seconds
    static constexpr const char* kMap = "pumpkin_hollow";

    // In all texts {name} stands for a key: {move} {cast} {area} {self} {magick} {clear} or an element such as {fire}
    struct Task { const char* text; const char* hint; int count = 1; };

    void start(Training& t, const std::string& playerName); // begins with the first step. Training::error says if it could not
    void leave(Training& t);                                // the options for the training are as before again
    void update(Training& t, const Session& s, const WorldView& v, float dt); // every frame while a match is shown
    void onEvent(const GameEvent& e, const Session& s);
    void onElements(const ElementSet& before, const ElementSet& after); // one was pressed

    void repeat();
    void skip();

    bool on() const { return m_on; }
    bool finished() const { return m_on && m_step == kSteps; }
    int step() const { return m_step; }
    const char* title() const;
    std::vector<Task> tasks() const;
    int task() const { return m_task; }   // the one that is next, tasks().size() when all are done
    int count() const { return m_count; } // how often that one has been done
    bool praise() const { return m_task == int(tasks().size()) && !finished(); } // the step is done, the next one comes in a moment
    const char* hint() const { return m_time > kHintAfter && !praise() && !finished() ? tasks()[size_t(m_task)].hint : nullptr; }
    std::optional<vec2> marker() const;   // where to walk

private:
    void go(int step);
    void done(int task, int times = 1); // counts only if that task is the next one
    TrainingOptions options() const;

    bool m_on = false, m_sent = false;
    int m_step = 0, m_task = 0, m_count = 0;
    float m_time = 0;   // since something was done
    float m_quiet = 0;  // what still comes from the step before does not count
    float m_wet = 100;  // seconds since the dummy was wet
    int m_standing = 0; // dummies in the fight, once all are there
    TrainingOptions m_before;
};

} // namespace wz
