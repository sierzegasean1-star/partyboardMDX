#pragma once

#include "rom.hpp"

namespace partyboard::n64 {

enum SignKind : uint8_t {
    SIGN_BOARD, // a board with letters above a round face
    SIGN_HEXAGON,
    SIGN_ROUND,
};
struct Sign {
    SignKind kind;
    int16_t x0, y0, x1, y1;
    uint8_t ground[3]; // the color of the ground under it
    uint8_t about; // and how far from it is still ground
};
void wipe(Picture &picture, const Sign *signs, int count);

} // namespace partyboard::n64
