#pragma once

#include "minigame.hpp"
#include "motion.hpp"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace partyboard::n64 {

// An old minigame on a thread of its own: while this game shows its pictures, the old program calculates the next step.
// What a step has made can be fetched before the next one begins, so it always takes the same number of steps until
// something is seen, however fast the PC is.
class Runner {
public:
    explicit Runner(std::unique_ptr<Minigame> game);
    explicit Runner(std::function<std::unique_ptr<Minigame>()> make); // that is a part of the first step
    ~Runner();

    // Lets it do some steps. whole: also the sum of all of its memory, after the last one. dark: without a picture
    void start(int steps, bool whole = false, bool dark = false);
    bool busy();
    // Until it has done them. False if the last one was the end.
    bool wait();
    void leave(); // not all of the steps any more
    uint64_t sum() const { return m_sum; } // after wait()
    SceneMotion &motion() { return m_motion[m_shown]; } // the picture of the steps before the last wait(), also while it goes on
    // Only between wait() and start()
    Minigame &game() { return *m_game; }

private:
    void work();

    std::function<std::unique_ptr<Minigame>()> m_make;
    std::unique_ptr<Minigame> m_game;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    int m_steps = 0;
    bool m_whole = false, m_dark = false, m_on = true;
    SceneMotion m_motion[2]; // the one that is shown, and the next one
    int m_shown = 0;
    bool m_next = false; // that is there
    std::atomic<bool> m_end = false;
    uint64_t m_sum = 0;
    std::thread m_thread; // the last one: it uses all the others
};

} // namespace partyboard::n64
