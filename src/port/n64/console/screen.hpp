#pragma once

#include "scene.hpp"

namespace partyboard::n64 {

// A part of the 4:3 screen of 640 x 480
struct ScreenArea { float x = 0, y = 0, width = 640, height = 480; };
// Draws one picture of the old console with the game's own drawing functions, over the whole screen or so that it fills a
// part of it. bright: 0 to 1
void draw_scene(const Scene &scene, float bright, const ScreenArea *area = nullptr);
// Gives back what it has kept for that
void forget_scenes();

} // namespace partyboard::n64
