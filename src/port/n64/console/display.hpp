#pragma once

#include "console.hpp"
#include "scene.hpp"

#include <map>
#include <unordered_map>

namespace partyboard::n64 {

// Reads the lists of drawing commands of the three games. All of them use the same family of microcode (F3DEX 2).
class Display {
public:
    explicit Display(Console &console);

    void run(uint32_t list, uint32_t microcodeData, uint32_t microcode);
    // The picture that the television shows, from where the program has it in its memory
    std::shared_ptr<const Scene> picture(uint32_t origin, uint32_t width) const;
    void shown(uint32_t origin, uint32_t width); // that is on the television now

    struct Target {
        std::shared_ptr<Scene> scene;
        bool shown = false; // it has been on the television, so what is drawn there next is another picture
    };
    struct State {
        std::map<uint32_t, Target> targets;
        uint64_t number;
    };
    std::shared_ptr<const State> save() const;
    void load(const State &state);

    std::map<uint32_t, uint32_t> unknown; // commands that it left out, and how often

private:
    using Matrix = std::array<std::array<float, 4>, 4>;
    struct Vertex {
        float x, y, z, w; // after the projection
        float s, t;
        uint8_t color[4];
        uint8_t fog;
    };
    struct Tile {
        uint8_t format = 0, size = 0, palette = 0, cms = 0, cmt = 0, maskS = 0, maskT = 0, shiftS = 0, shiftT = 0;
        uint16_t line = 0, memory = 0;
        uint16_t sl = 0, tl = 0, sh = 0, th = 0;
    };
    struct Light { float color[3], direction[3]; };

    uint32_t segmented(uint32_t a) const { return (m_segment[a >> 24 & 15] + (a & 0xFFFFFF)) & 0x7FFFFF; }
    void command(uint32_t w0, uint32_t w1);
    void sprites(uint32_t w0, uint32_t w1); // S2DEX
    void background(uint32_t at, bool copy);
    void sprite_load(uint32_t at);
    void sprite(uint32_t at, int kind);
    void vertices(uint32_t w0, uint32_t w1);
    void triangle(int a, int b, int c);
    uint32_t point_of(Scene &s, int vertex);
    void add_quad(Scene &s, SceneDraw &d, const float x[4], const float y[4], const SceneVertex v[4], uint64_t key); // two rows
    void matrix_load(uint32_t w0, uint32_t w1);
    void combine_matrices();
    void prepare_lights();
    void rectangle(float x0, float y0, float x1, float y1, int tile, float s, float t, float dsdx, float dtdy, bool flip);
    void fill(uint32_t w0, uint32_t w1);
    void load_block(uint32_t w0, uint32_t w1);
    void load_tile(uint32_t w0, uint32_t w1);
    void load_palette(uint32_t w0, uint32_t w1);
    std::shared_ptr<const SceneTexture> texture(int tile);
    std::array<uint8_t, 4> texel(const Tile &t, int x, int y) const;
    bool uses_texture(int which) const;
    Target *target(uint32_t origin, uint32_t width);
    Scene &scene(); // the one to draw into
    void clear_depth(Scene &s, float x0, float y0, float x1, float y1);
    SceneDraw &draw(SceneDraw::Kind kind); // the last one, if nothing has changed since
    Matrix read_matrix(uint32_t a) const;
    void tile_coordinates(int tile, const SceneTexture *picture, float s, float t, float out[2]) const;

    Console &c;
    std::map<uint32_t, Target> m_targets; // by where they are. The games draw one picture with several lists
    std::shared_ptr<Scene> m_none; // for what isn't meant for the television
    uint64_t m_number = 0;

    // the program's settings, which last from one list to the next
    uint32_t m_segment[16] = {};
    Matrix m_projection{}, m_modelview{}, m_both{};
    std::vector<Matrix> m_stack;
    bool m_bothDone = false;
    float m_viewScale[3] = {}, m_viewMiddle[3] = {};
    Vertex m_vertices[80] = {};
    // They came from the memory together. All of them become points of a picture when the first one is used there.
    struct Load { uint64_t key, kind; int first, count; };
    std::vector<Load> m_loads;
    struct Place { int32_t load = -1; uint32_t era = 0, point = 0; } m_places[80];
    uint32_t m_era = 1; // another one for every picture, and when the old points are of no use any more
    Light m_lights[10] = {};
    float m_lookat[2][3] = {};
    float m_direction[10][3] = {}, m_look[2][3] = {}; // as seen from the model
    int m_lightNum = 0;
    bool m_lightsDone = false;
    uint32_t m_geometry = 0;
    float m_textureScale[2] = {};
    int m_textureTile = 0;
    bool m_textureOn = false;
    float m_fogScale = 0, m_fogOffset = 0;
    uint32_t m_half[2] = {};
    bool m_sprites = false; // the other microcode, for sprites, is there

    // the drawing hardware
    uint32_t m_high = 0, m_low = 0;
    uint64_t m_combine = 0;
    SceneColor m_prim{}, m_env{}, m_fog{}, m_blend{};
    uint8_t m_primLod = 0;
    int16_t m_k4 = 0, m_k5 = 0;
    uint32_t m_fillColor = 0;
    float m_primDepth = 0;
    float m_scissor[4] = { 0, 0, 320, 240 };
    uint32_t m_image = 0, m_imageWidth = 320, m_imageSize = 2, m_depthImage = 0;
    uint32_t m_from = 0, m_fromWidth = 1, m_fromSize = 0;
    Tile m_tiles[8];
    alignas(8) uint8_t m_memory[4096] = {};
    uint64_t m_memoryNumber = 1; // changes with what is in there
    struct Known { uint64_t memory = 0; uint64_t tile = 0; std::shared_ptr<const SceneTexture> picture; };
    Known m_known[8];
    std::unordered_map<uint64_t, std::shared_ptr<const SceneTexture>> m_textures;
    bool m_changed = true;
    uint32_t m_drawnTo = 0; // the picture that this list has drawn into
    bool m_clearLater = false; // the depth, before anything is drawn into the next one
    struct { float x0, y0, x1, y1; int tile; bool flip; } m_rect{};
    int m_rectHalf = 0;
    float m_sprite[8] = { 1, 0, 0, 1, 0, 0, 1, 1 };
};

} // namespace partyboard::n64
