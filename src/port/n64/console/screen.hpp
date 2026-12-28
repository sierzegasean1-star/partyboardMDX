#pragma once

#include "motion.hpp"

namespace partyboard::n64 {

// A part of the 4:3 screen of 640 x 480
struct ScreenArea { float x = 0, y = 0, width = 640, height = 480; };
// Draws the picture that the old console shows during this step with the game's own drawing functions, over the whole
// screen or so that it fills a part of it. Without one it is black. bright: 0 to 1
void draw_scene(const SceneMotion &motion, float bright, const ScreenArea *area = nullptr);
// Gives back what it has kept for that
void forget_scenes();

} // namespace partyboard::n64
