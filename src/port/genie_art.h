#ifndef GENIE_ART_H
#define GENIE_ART_H

#include "genie_model.h"

#include <functional>

// Pictures of the genie in the place of a character's: drawn from his model, in the style of the originals.
enum GenieArt {
    GENIE_ART_CARD, // on blue with a white frame. A picture twice as wide as high has him glad on the right
    GENIE_ART_SQUARE, // on blue without a frame
    GENIE_ART_RESULT, // on dark blue
    GENIE_ART_RESULT_GLAD,
    GENIE_ART_RESULT_SAD,
    GENIE_ART_HEAD, // only his head
    GENIE_ART_HEAD_BIG, // with a white edge
    GENIE_ART_ROUND, // three of them on top of each other: normal, glad, sad
    GENIE_ART_OVAL, // on green in a golden oval
    GENIE_ART_SIGN, // "GENIE START!"
    GENIE_ART_HAND, // his hand, from another character's
    GENIE_ART_NAME, // his name in a column with all eight
    GENIE_ART_BUST, // on black, to the left
};

// Changes picture bmpNo (-1: every one) of an ANM file. others: files of the disc that the picture is made from. row: for GENIE_ART_NAME.
bool genie_art_apply(const GenieShape &shape, GenieArt art, int bmpNo, std::vector<uint8_t> &file,
    const std::vector<std::vector<uint8_t>> &others, int row = 0);
bool genie_art_decode(const std::vector<uint8_t> &file, int bmpNo, GeniePicture &out);

#endif
