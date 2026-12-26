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
    GENIE_ART_TINT, // the same picture in his color
    GENIE_ART_BELL, // his hand with a bell, from another character's
};

// Changes picture bmpNo (-1: every one) of an ANM file. others: files of the disc that the picture is made from. row: for GENIE_ART_NAME.
bool genie_art_apply(const GenieShape &shape, GenieArt art, int bmpNo, std::vector<uint8_t> &file,
    const std::vector<std::vector<uint8_t>> &others, int row = 0);
// The genie on nothing: his head, or down to his belly. mood: 0 normal, 1 glad, 2 sad. border: pixels around him in a color.
struct GenieFigure {
    int mood = 0;
    bool head = true;
    float size = 1;
    float border = 0;
    uint8_t color[3] = { 255, 255, 255 };
};
GeniePicture genie_figure(const GenieShape &shape, const GenieFigure &figure, int width, int height);
// The distance to a word in capital letters that is 26 high, with its middle at 0. The letters of the names are there.
float genie_text(const char *text, float x, float y);
float genie_text_width(const char *text);
void genie_hand(GeniePicture &picture, const GuestStyle &style, int fromY = 0); // turns Donkey Kong's into his
bool genie_tint(uint8_t *rgb, const GuestStyle &style); // turns Wario's purple into his color
bool genie_art_decode(const std::vector<uint8_t> &file, int bmpNo, GeniePicture &out);
bool genie_art_encode(std::vector<uint8_t> &file, int bmpNo, const GeniePicture &picture); // of the same size

#endif
