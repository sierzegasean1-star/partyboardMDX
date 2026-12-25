#ifndef GENIE_PROPS_H
#define GENIE_PROPS_H

#include "genie_art.h"

// The things of the minigames that belong to a character: the genie gets his from the ones of a character of the disc.
enum GenieProp {
    GENIE_PROP_TINT, // Wario's in the genie's color
    GENIE_PROP_CHUTE, // only its own pictures, not the room around it
    GENIE_PROP_BALLOON, // his letter on it
    GENIE_PROP_CLIP, // Yoshi's egg, with his face instead
    GENIE_PROP_PICTURE, // the faint picture on the wall. others: those of all eight
    GENIE_PROP_FACES, // his three faces among all the others
    GENIE_PROP_CORK, // his head on a pinboard
    GENIE_PROP_DRAGSTER, // his name and letter
    GENIE_PROP_ICON, // of the slot machine
    GENIE_PROP_HAND, // from Donkey Kong's
    GENIE_PROP_BADGE, // a green face on a star
    GENIE_PROP_HEAD, // only his head, with a white edge
    GENIE_PROP_HEAD_SMALL,
    GENIE_PROP_HAND_MODEL, // his arm, from Donkey Kong's
    GENIE_PROP_HEAD_MODEL, // see genie_head_build
};
bool genie_prop_apply(const GenieShape &shape, GenieProp prop, std::vector<uint8_t> &file, const std::vector<std::vector<uint8_t>> &others);

#endif
