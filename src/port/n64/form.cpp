#include "form.hpp"

#include <cstring>

namespace partyboard::n64 {

namespace {

struct Chunk { const uint8_t *data; size_t size; };

struct Reader {
    Chunk c;
    size_t at = 0;
    bool good = true;

    const uint8_t *take(size_t n)
    {
        static const uint8_t zero[64] = {};
        if (at + n > c.size) {
            good = false;
            return zero;
        }
        at += n;
        return c.data + at - n;
    }
    uint32_t u8() { return *take(1); }
    uint32_t u16() { return be16(take(2)); }
    int s16() { return (int16_t)be16(take(2)); }
    uint32_t u32() { return be32(take(4)); }
    float f32() { return befloat(take(4)); }
};

void color5551(uint32_t c, uint8_t *o)
{
    for (int k = 0; k < 3; k++) o[k] = (uint8_t)((c >> (11 - 5 * k) & 31) * 255 / 31);
    o[3] = c & 1 ? 255 : 0;
}

} // namespace

bool Form::load(const Bytes &b)
{
    std::map<std::string, std::vector<Chunk>> chunks;
    if (b.size() < 16 || memcmp(b.data(), "FORM", 4)) return false;
    for (size_t o = 8; o + 8 < b.size();) {
        std::string name((const char *)&b[o], 4);
        o += 4;
        if (name == "HBIN") o += 4; // "HBINMODE"
        if (o + 4 > b.size()) break;
        const size_t n = be32(&b[o]);
        o += 4;
        if (n > b.size() - o) break;
        chunks[name].push_back({ &b[o], n });
        o += n + (n & 1);
    }
    if (chunks["VTX1"].empty() || chunks["FAC1"].empty() || chunks["OBJ1"].empty()) return false;

    { // vertices
        Reader r { chunks["VTX1"][0] };
        const uint32_t n = r.u16();
        r.u16();
        const float scale = r.f32();
        for (uint32_t i = 0; i < n && r.good; i++) {
            Vertex v;
            for (float &f : v.p) f = (float)r.s16() * scale;
            for (float &f : v.n) f = (float)(int8_t)r.u8() / 127.f;
            vertices.push_back(v);
        }
    }
    std::vector<int> pictureOf; // for every texture
    {
        std::map<uint32_t, std::pair<int, std::vector<uint32_t>>> palettes;
        for (const Chunk &c : chunks["PAL1"]) {
            Reader r { c };
            const uint32_t id = r.u16(), n = r.u16();
            if (!n || c.size < 4) continue;
            const int bits = (int)((c.size - 4) / n * 8);
            auto &p = palettes[id];
            p.first = bits;
            for (uint32_t i = 0; i < n && r.good; i++) p.second.push_back(bits == 8 ? r.u8() : bits == 16 ? r.u16() : r.u32());
        }
        std::map<uint32_t, int> known;
        for (const Chunk &c : chunks["BMP1"]) {
            Reader r { c };
            const uint32_t id = r.u16(), format = r.u16(), depth = r.u8(), w = r.u16(), h = r.u16();
            if (!w || !h || w > 256 || h > 256) continue;
            Image im;
            im.width = (int)w;
            im.height = (int)h;
            im.rgba.assign((size_t)w * h * 4, 0);
            if (format == 0x128 || format == 0x228) {
                const auto &p = palettes[r.u16()];
                r.at = 15;
                const uint32_t n = r.u16();
                const bool packed = n * 8 / (w * h) <= 4;
                const uint8_t *d = r.take(n);
                if (!r.good) continue;
                for (size_t i = 0; i < (size_t)w * h; i++) {
                    const size_t at = packed ? i / 2 : i;
                    const uint32_t v = at >= n ? 0 : packed ? (i & 1 ? d[at] & 15 : d[at] >> 4) : d[at];
                    if (v >= p.second.size()) continue;
                    if (p.first == 16) color5551(p.second[v], &im.rgba[4 * i]);
                    else for (int k = 0; k < 4; k++) im.rgba[4 * i + k] = (uint8_t)(p.second[v] >> (24 - 8 * k));
                }
            }
            else if (format == 0x127) {
                r.at = 13;
                for (size_t i = 0; i < (size_t)w * h; i++) {
                    if (depth == 32) memcpy(&im.rgba[4 * i], r.take(4), 4);
                    else color5551(r.u16(), &im.rgba[4 * i]);
                }
                if (!r.good) continue;
            }
            else {
                continue;
            }
            known[id] = (int)images.size();
            images.push_back(std::move(im));
        }
        if (!chunks["ATR1"].empty()) {
            Reader r { chunks["ATR1"][0] };
            const uint32_t n = r.u16();
            for (uint32_t i = 0; i < n && r.good; i++) {
                const size_t start = r.at;
                const uint32_t size = r.u16();
                r.at = start + 10;
                const auto it = known.find(r.u16());
                pictureOf.push_back(it == known.end() ? -1 : it->second);
                r.at = start + size + 2;
            }
        }
    }
    { // materials
        std::vector<uint32_t> table;
        if (!chunks["COL1"].empty()) {
            Reader r { chunks["COL1"][0] };
            const uint32_t n = r.u16();
            for (uint32_t i = 0; i < n && r.good; i++) table.push_back(r.u32());
        }
        if (!chunks["MAT1"].empty()) {
            Reader r { chunks["MAT1"][0] };
            const uint32_t n = r.u16();
            for (uint32_t i = 0; i < n; i++) {
                r.at = 4 + 12 * (size_t)i;
                const uint32_t c = r.u16();
                if (!r.good) break;
                const uint32_t v = c < table.size() ? table[c] : 0xFFFFFFFF;
                colors.push_back({ (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v });
            }
        }
    }
    { // faces
        Reader r { chunks["FAC1"][0] };
        const uint32_t n = r.u16();
        r.at = 8;
        for (uint32_t i = 0; i < n && r.good; i++) {
            const uint32_t type = r.u8();
            Face f;
            if (type == 0x30) {
                r.take(11);
                faces.push_back(f);
                continue;
            }
            f.count = type == 0x35 ? 4 : 3;
            for (int k = 0; k < f.count; k++) {
                Corner &c = f.corner[k];
                c.vertex = (int)r.u16();
                c.material = r.s16();
                c.u = r.f32();
                c.v = r.f32();
                if (c.vertex >= (int)vertices.size()) c.vertex = 0;
            }
            f.material = r.s16();
            const int texture = r.s16();
            const uint32_t kind = r.u8();
            f.picture = texture >= 0 && texture < (int)pictureOf.size() ? pictureOf[texture] : -1;
            if (kind != 0x36) f.material = f.corner[0].material;
            if (f.material >= (int)colors.size()) f.material = -1;
            faces.push_back(f);
        }
        if (!r.good) return false;
    }
    { // how the pieces hang on each other
        std::map<int, std::vector<int>> byId;
        std::vector<std::pair<int, int>> skeletons; // nodes and the numbers of their joints
        std::vector<std::vector<uint32_t>> ids;
        for (const Chunk &c : chunks["OBJ1"]) {
            Reader r { c };
            const uint32_t n = r.u16();
            r.at = 4;
            for (uint32_t i = 0; i < n && r.good; i++) {
                const size_t start = r.at;
                const uint32_t size = r.u16(), type = r.u8();
                Node node;
                node.id = (int)r.u16();
                std::vector<uint32_t> children;
                bool placed = true;
                if (type == 0x3D) {
                    node.group = true;
                    const uint32_t k = r.u16();
                    for (uint32_t j = 0; j < k && r.good; j++) children.push_back(r.u16());
                }
                else if (type == 0x3A) {
                    r.u8();
                    node.firstFace = (int)r.u16();
                    node.faces = (int)r.u16();
                    if (node.firstFace + node.faces > (int)faces.size()) node.faces = 0;
                }
                else if (type == 0x10) { // a skeleton, see below
                    node.group = true;
                    node.id = -1;
                    skeletons.push_back({ (int)nodes.size(), (int)r.u16() });
                }
                else {
                    placed = false;
                }
                if (placed) {
                    for (float &f : node.place) f = r.f32();
                    byId[node.id].push_back((int)nodes.size());
                    nodes.push_back(node);
                    ids.push_back(children);
                }
                r.at = start + size + 2;
            }
        }
        for (size_t i = 0; i < nodes.size(); i++) {
            for (uint32_t c : ids[i]) {
                for (int k : byId[(int)c]) {
                    if (k != (int)i) nodes[i].children.push_back(k);
                }
            }
        }
        // Joints that place other nodes: every one knows how far away the next one of the same parent is, and whether the
        // following one is its first child
        for (const auto [root, number] : skeletons) {
            for (const Chunk &c : chunks["SKL1"]) {
                Reader r { c };
                if ((int)r.u16() != number) continue;
                const uint32_t count = r.u8();
                const int first = (int)nodes.size();
                std::vector<uint32_t> next, down;
                for (uint32_t i = 0; i < count && r.good; i++) {
                    r.at = 3 + 56 * i + 1;
                    Node joint;
                    joint.id = -1;
                    joint.group = true;
                    const int placed = (int)r.u16();
                    for (float &f : joint.place) f = r.f32();
                    r.at = 3 + 56 * i + 0x33;
                    next.push_back(r.u16());
                    down.push_back(r.u16());
                    if (byId.count(placed)) joint.children = byId[placed];
                    nodes.push_back(joint);
                }
                if (!r.good || next.empty()) break;
                nodes[(size_t)root].children.push_back(first);
                for (size_t i = 0; i < next.size(); i++) {
                    for (size_t k = i + 1; down[i] && k < next.size(); k += next[k]) {
                        nodes[(size_t)first + i].children.push_back(first + (int)k);
                        if (!next[k]) break;
                    }
                }
                break;
            }
        }
    }
    return !nodes.empty();
}

} // namespace partyboard::n64
