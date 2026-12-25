#pragma once

#include "../genie_model.h" // GeniePicture
#include "rom.hpp"

namespace partyboard::n64 {

// A picture with n times as many dots in both directions, without steps at the edges
void legacy_enlarge(Picture &picture, int n);
void legacy_enlarge(int &width, int &height, std::vector<uint8_t> &rgba, int n);

// The small pictures of these games: one or more in a file. Empty if it isn't one.
std::vector<GeniePicture> small_pictures(const Bytes &file);
// The four pieces of a picture that belongs to a model, next to and below each other
GeniePicture model_picture(const Bytes &file);

// One on top of the other, at a place
void put(GeniePicture &onto, const GeniePicture &p, int x, int y);
// The whole picture, as large as it can be in a transparent one of this size
GeniePicture fit(const GeniePicture &p, int width, int height, int border = 0);

// A picture as a file for this game
std::vector<uint8_t> picture_file(const GeniePicture &p);

} // namespace partyboard::n64
