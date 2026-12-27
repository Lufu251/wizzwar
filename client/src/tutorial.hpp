// The lessons for new players: what to do, and whether it is done. No rendering and no interface code, so the tests can play it.
#pragma once
#include "net/session.hpp"
#include "net/training.hpp"

namespace wz {

class Tutorial {
public:
    enum class Step { Walk, Cast, Around, Mix, Soak, Reflect, Walls, Mines, Friends, Magick, Edges, Fight, Count };
    enum class At { Nothing, Place, Dummy, Friend }; // what the arrow in the world points at
    static constexpr int kSteps = int(Step::Count);
    static constexpr float kHintAfter = 20, kPraise = 1.6f; // seconds

    // In all texts {name} stands for a key: {move} {cast} {area} {self} {magick} {clear} or an element such as {fire}
    struct Task {
        const char* text;
        const char* hint;            // after a while without success
        int count = 1;               // how often
        std::vector<Element> mix = {}; // to be pressed,
        const char* then = "";       // and what follows. Both are shown next to the wizard
        At at = At::Nothing;
    };

    void start(Training& t, const std::string& playerName, int step = 0); // Training::error says if it could not
    void travel(Training& t); // every frame, when nothing uses the match any more: some lessons are on another map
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
    static const char* name(int step);
    const char* map() const;
    int learned() const { return m_learned; } // one bit for each lesson that was done, not skipped
    std::string prompt(const ElementSet& queue) const; // the keys to press next, in the form of the texts
    const ActorState* target(const WorldView& v, vec2 from) const;
    bool friendly(u8 id) const;
    bool oops() const { return m_oops > 0; } // a friend was hit a moment ago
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
    std::string m_player;
    int m_learned = 0;
    std::vector<Obb> m_walls;
    vec2 m_friend{0};
    float m_oops = 0;
    u32 m_hitFriend = 0;
};

} // namespace wz
