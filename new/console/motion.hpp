#pragma once

#include "scene.hpp"

namespace partyboard::n64 {

// The old games make a new picture only for every second or third step of this one. In between, everything that moved is
// put on its way from where it was to where it is, so that it moves with every picture that the player's screen shows.
class SceneMotion {
public:
    // Once for each step, with the picture that the old console shows now, or nothing
    void step(std::shared_ptr<const Scene> picture);
    void clear() { *this = {}; }
    // It has been drawn. If that happens again before the next step, nothing moves.
    void rest() { m_resting = true; }

    const Scene *scene() const { return m_scene.get(); }
    // Where the points of the scene are when this step begins, and when it ends
    const std::vector<ScenePoint> &from() const { return m_resting ? m_to : m_from; }
    const std::vector<ScenePoint> &to() const { return m_to; }

private:
    void find_way();

    std::shared_ptr<const Scene> m_scene, m_before;
    std::vector<ScenePoint> m_from, m_to;
    std::vector<ScenePoint> m_start; // where the way of each point begins
    std::vector<ScenePoint> m_last; // where those of the picture before were
    int m_at = 0, m_steps = 1; // so many steps of the way are done, and so many has it
    int m_since = 0; // steps since the last new picture
    bool m_resting = false;
};

} // namespace partyboard::n64
