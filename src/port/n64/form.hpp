#pragma once

#include "rom.hpp"

#include <map>

namespace partyboard::n64 {

// A model of the Nintendo 64 games ("FORM" files): stiff pieces that hang on each other
struct Form {
    struct Vertex { float p[3], n[3]; };
    struct Corner { int vertex, material; float u, v; };
    struct Face { int count = 0; Corner corner[4]; int material = -1, picture = -1; }; // -1: none
    struct Node {
        int id = 0;
        bool group = false; // a joint with children, otherwise a piece with faces
        std::vector<int> children; // indexes of nodes
        int firstFace = 0, faces = 0;
        float place[9] = {}; // position, rotation in degrees (z, y, x) and scale
    };
    struct Image { int width = 0, height = 0; std::vector<uint8_t> rgba; };

    std::vector<Vertex> vertices;
    std::vector<Face> faces;
    std::vector<Node> nodes; // the first one is the root
    std::vector<std::array<uint8_t, 3>> colors; // of the materials
    std::vector<Image> images;

    bool load(const Bytes &file);
};

} // namespace partyboard::n64
