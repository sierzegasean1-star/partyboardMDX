#pragma once

#include "scene.hpp"

namespace partyboard::n64 {

// The old games make a new picture only for every second or third step of this one. In between, everything that moved is
// put on its way from where it was to where it is, so that it moves with every picture that the player's screen shows.
class SceneMotion {
public:
    // How it goes on after the step before, with the picture that the old console shows now, or nothing
    void follow(const SceneMotion &before, std::shared_ptr<const Scene> picture);
    // It has been drawn. If that happens again before the next step, nothing moves.
    void rest() { m_resting = true; }

    const Scene *scene() const { return m_scene.get(); }
    // Where the points of the scene are when this step begins, and when it ends
    const std::vector<ScenePoint> &from() const { return m_resting ? m_to : m_from; }
    const std::vector<ScenePoint> &to() const { return m_to; }
    // How a corner of it looks then: its place in the textures, and its color
    struct Look { float u[2][2]; uint8_t color[4]; };
    Look look_from(size_t vertex) const { return look(vertex, m_resting ? m_at : m_began); }
    Look look_to(size_t vertex) const { return look(vertex, m_at); }

private:
    struct Way { // where everything comes from
        std::vector<ScenePoint> points;
        std::vector<Look> looks; // or nothing if they stay as they are
    };
    static void find_way(const Scene &now, const SceneMotion &before, Way &way);
    Look look(size_t vertex, int at) const;

    std::shared_ptr<const Scene> m_scene;
    std::shared_ptr<const Way> m_way;
    std::vector<ScenePoint> m_from, m_to;
    int m_at = 0, m_steps = 1; // so many steps of the way are done, and so many has it
    int m_began = 0; // m_at before this step
    int m_since = 0; // steps since the last new picture
    bool m_resting = false;
};

} // namespace partyboard::n64
