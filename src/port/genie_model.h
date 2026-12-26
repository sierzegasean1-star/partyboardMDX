#ifndef GENIE_MODEL_H
#define GENIE_MODEL_H

#include <cstddef>
#include <cstdint>
#include <vector>

// base: a character's model file, genie: the genie's (board.bin 124). Both as on the disc, decompressed.
bool genie_model_build(const uint8_t *base, size_t baseSize, const uint8_t *genie, size_t genieSize, std::vector<uint8_t> &out);
// The same for a model of only a character's head, like the ones that stick out of the snow
bool genie_head_build(const uint8_t *base, size_t baseSize, const uint8_t *genie, size_t genieSize, std::vector<uint8_t> &out);

// The genie as he comes on the disc, as triangles, for drawing pictures of him
struct GeniePicture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};
struct GenieCorner {
    float pos[3], normal[3], uv[2];
};
struct GenieTriangle {
    GenieCorner corner[3];
    uint8_t color[3];
    int picture; // -1: only the color
    int part; // 0 body, 1 arms, 2 face, 3 lamp
};
// What belongs to somebody besides his body
struct GuestStyle {
    const char *name = "GENIE"; // in capital letters
    float color[3] = { 0, 170, 160 }; // of his things
    float hand[3] = { 255, 225, 140 };
    float shadow[4] = { -62, -10, 800, 1210 }; // in his START sign: how far he is turned, and the middle and the height of the view
    bool round = false; // no body below his head
};
struct GenieShape {
    GuestStyle style;
    bool clamp = false; // outside of a picture its edge goes on, instead of the picture again
    std::vector<GeniePicture> pictures;
    std::vector<GenieTriangle> triangles;
};
// The guests' looks from Mario Party 3 (n64/skins.cpp). Without that game's file there are none.
const GenieShape *guest_old_shape(int guest);
bool guest_old_model(int guest, const std::vector<uint8_t> &base, std::vector<uint8_t> &out);
void guest_look_changed(); // their files have to be made again
const GuestStyle &guest_style(int guest);
// kind: how HSF files number their formats, 8 and 9 are pictures with a palette of 16 and 256 colors
bool genie_texture_decode(int kind, int width, int height, const uint8_t *data, size_t size, const uint8_t *pal, size_t palNum, bool pal5a3, GeniePicture &out);
bool genie_shape_read(const uint8_t *genie, size_t genieSize, GenieShape &out);
// Only the pictures, and one triangle for every material with its color and picture
bool genie_paint_read(const std::vector<uint8_t> &file, GenieShape &out);

#endif
