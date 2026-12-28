#pragma once

// Things from the boards of the Nintendo 64 games as model files for this game: a boulder, doors, cannons, ...

#include "form.hpp"

#include <array>

namespace partyboard::n64 {

// A model file with only the pictures of form and these materials: red, green, blue, and the picture or -1
Bytes form_paint(const Form &form, const std::vector<std::array<int, 4>> &materials, bool repeat = false);

struct PropLook {
    float height = 100; // how high it is here, or how wide if it is flat; its lowest point is on the ground, its middle at 0
    float turn = 0; // degrees
    float wide = 1; // as much wider than high as this
    std::array<float, 3> tint = { 1, 1, 1 };
    bool middle = false; // its middle is at 0, not its lowest point
    // Of a gate only its frame, or one of its doors (the one on the left or on the right), which hangs at 0. The height
    // is that of the whole gate.
    enum Part { WHOLE, FRAME, DOOR_LEFT, DOOR_RIGHT } part = WHOLE;
    // Which of the model's nodes the doors are, if they are not to be found by where they hang, and how a shut one is
    // turned. These hang at 0 with their height, too.
    std::array<int, 2> doors = { -1, -1 };
    std::array<float, 2> shut = { 0, 0 };
};
bool prop_build(const Form &form, const PropLook &look, Bytes &out);

} // namespace partyboard::n64
