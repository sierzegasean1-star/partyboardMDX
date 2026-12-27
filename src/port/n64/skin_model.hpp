#pragma once

#include "../genie_model.h"
#include "rom.hpp"

namespace partyboard::n64 {

// look: N64_LOOK_MP3 with Mario Party 3's ROM, those after it with Mario Party 2's
int skin_game(int look);
bool skin_has(int charNo, int look);

// A character's look from the old games, as a model file for this game: the pieces of the old model on the bones of the
// new one, so that all animations of the game work. base: one of the character's files on the disc, unpacked.
bool skin_build(const Rom &rom, int charNo, int look, const uint8_t *base, size_t baseSize, Bytes &out);

// The same as triangles, as he stands there, for drawing pictures of him: with his head where the genie's is
bool skin_shape(const Rom &rom, int charNo, int look, GenieShape &out);

} // namespace partyboard::n64
