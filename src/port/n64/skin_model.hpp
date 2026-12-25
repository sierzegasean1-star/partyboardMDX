#pragma once

#include "../genie_model.h"
#include "rom.hpp"

namespace partyboard::n64 {

// A character's look from Mario Party 3, as a model file for this game: the pieces of the old model on the bones of the
// new one, so that all animations of the game work. base: one of the character's files on the disc, unpacked.
bool skin_build(const Rom &mp3, int charNo, const uint8_t *base, size_t baseSize, Bytes &out);

// The same as triangles, as he stands in Mario Party 3, for drawing pictures of him: with his head where the genie's is
bool skin_shape(const Rom &mp3, int charNo, GenieShape &out);

} // namespace partyboard::n64
