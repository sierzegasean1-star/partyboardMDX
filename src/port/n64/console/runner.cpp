#include "runner.hpp"

namespace partyboard::n64 {

Runner::Runner(std::unique_ptr<Minigame> game)
    : m_game(std::move(game))
    , m_thread([this] { work(); })
{
}

Runner::Runner(std::function<std::unique_ptr<Minigame>()> make)
    : m_make(std::move(make))
    , m_thread([this] { work(); })
{
}

Runner::~Runner()
{
    leave();
    m_thread.join();
}

void Runner::leave()
{
    {
        const std::lock_guard lock(m_mutex);
        m_end = true;
    }
    m_changed.notify_all();
}

void Runner::start(int steps, bool whole, bool dark)
{
    {
        const std::lock_guard lock(m_mutex);
        m_steps = steps;
        m_whole = whole;
        m_dark = dark;
    }
    m_changed.notify_all();
}

bool Runner::busy()
{
    const std::lock_guard lock(m_mutex);
    return m_steps > 0;
}

bool Runner::wait()
{
    std::unique_lock lock(m_mutex);
    m_changed.wait(lock, [this] { return m_steps == 0; });
    if (m_next) m_shown = 1 - m_shown;
    m_next = false;
    return m_on;
}

void Runner::work()
{
    std::unique_lock lock(m_mutex);
    while (true) {
        m_changed.wait(lock, [this] { return m_steps > 0 || m_end; });
        if (m_end) return;
        const int steps = m_steps;
        const bool whole = m_whole, dark = m_dark;
        const int shown = m_shown;
        lock.unlock();
        bool on = true;
        if (m_game == nullptr) m_game = m_make();
        for (int i = 0; i < steps && on && !m_end; i++) on = m_game->frame();
        m_motion[1 - shown].follow(m_motion[shown], dark ? nullptr : m_game->console().picture());
        const uint64_t sum = whole ? m_game->console().sum() : 0;
        lock.lock();
        m_on = on;
        if (whole) m_sum = sum;
        m_next = true;
        m_steps = 0;
        m_changed.notify_all();
    }
}

} // namespace partyboard::n64
