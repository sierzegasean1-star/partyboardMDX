#pragma once

// What the console draws in one picture, as triangles. Nothing in here knows how they get onto the screen.
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace partyboard::n64 {

enum SceneWrap : uint8_t { WRAP_REPEAT, WRAP_MIRROR, WRAP_CLAMP };

struct SceneTexture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    SceneWrap s = WRAP_CLAMP, t = WRAP_CLAMP;
    uint64_t key = 0; // the same for the same picture
};

struct ScenePoint {
    float x, y, w; // on the screen from -1 to 1 (up is positive), before the division by w
};

// A corner of a triangle. Several of them can lie on the same point.
struct SceneVertex {
    uint32_t point;
    float z; // before the division by w too. 0 near, 1 far
    float u[2][2]; // in the two textures, from 0 to 1
    uint8_t color[4]; // of the light, or alpha for the fog
};

// Points that belong together, as a piece of a model has them. In the next picture the same piece has the same key, and
// its points come in the same order.
struct SceneRun {
    uint64_t key = 0; // where the program has it, or what it looks like
    uint64_t kind = 0; // what is the same even if the program puts it somewhere else for every picture
    uint32_t first = 0, count = 0;
    bool quad = false; // a flat picture: four points
};

using SceneColor = std::array<uint8_t, 4>;

struct SceneDraw {
    uint64_t combine = 0; // how the colors are mixed, as the old hardware is told
    uint32_t modeHigh = 0, modeLow = 0;
    SceneColor prim{}, env{}, fog{}, blend{}, fill{};
    uint8_t primLod = 0;
    int16_t k4 = 0, k5 = 0;
    std::shared_ptr<const SceneTexture> texture[2];
    bool zTest = false, zWrite = false, linear = false; // linear: textures are smoothed
    bool flat = false; // without perspective
    int8_t side = 0; // which side of its triangles can be seen: those that turn left (1), right (-1), or both (0)
    float za = 0, zb = 0; // z = za * w + zb, if not flat
    float scissor[4] = {}; // left, top, right, bottom in points of the old screen
    enum Kind : uint8_t { TRIANGLES, FILL, CLEAR_DEPTH } kind = TRIANGLES;
    uint32_t first = 0, count = 0;
};

struct Scene {
    int width = 320, height = 240;
    uint32_t image = 0; // where in its memory it would be
    uint64_t number = 0; // every one has another
    std::vector<ScenePoint> points;
    std::vector<SceneRun> runs; // all points, one after another
    std::vector<SceneVertex> vertices;
    std::vector<SceneDraw> draws;
};

} // namespace partyboard::n64
