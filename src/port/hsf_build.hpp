#pragma once

// Model files (HSF) that are made in memory, in the format of the ones on the disc, so that the game loads and
// animates them like its own: a character's skeleton with other meshes on its bones.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace partyboard::hsf {

using Bytes = std::vector<uint8_t>;

// ---- Reading and writing (everything on the disc is big-endian) -------------------------------------------
inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
inline float rdf(const uint8_t *p) { uint32_t v = rd32(p); float f; memcpy(&f, &v, 4); return f; }
inline void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
inline void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
inline void wrf(uint8_t *p, float f) { uint32_t v; memcpy(&v, &f, 4); wr32(p, v); }
inline void put32(Bytes &b, uint32_t v) { size_t n = b.size(); b.resize(n + 4); wr32(&b[n], v); }
inline void put16(Bytes &b, uint32_t v) { size_t n = b.size(); b.resize(n + 2); wr16(&b[n], v); }
inline void putf(Bytes &b, float v) { size_t n = b.size(); b.resize(n + 4); wrf(&b[n], v); }
inline void put(Bytes &b, const Bytes &o) { b.insert(b.end(), o.begin(), o.end()); }

enum Section {
    SCENE, COLOR, MATERIAL, ATTRIBUTE, VERTEX, NORMAL, ST, FACE, OBJECT, BITMAP, PALETTE,
    MOTION, CENV, SKELETON, PART, CLUSTER, SHAPE, MAPATTR, MATRIX, SYMBOL, STRING, SECTIONS
};
inline constexpr uint32_t kEntry[SECTIONS] = { 16, 12, 60, 0x84, 12, 12, 12, 12, 0x144, 32, 16, 16, 36, 40, 12, 0, 12, 24, 12, 4, 1 };

// Offsets in an object
enum { O_NAME = 0, O_TYPE = 4, O_CONST = 8, O_FLAGS = 12, O_PARENT = 16, O_NCHILD = 20, O_CHILD = 24, O_BASE = 28,
    O_CURR = 64, O_MIN = 100, O_MAX = 112, O_FACE = 260, O_VERTEX = 264, O_NORMAL = 268, O_COLOR = 272, O_ST = 276,
    O_MATERIAL = 280, O_ATTRIBUTE = 284, O_WRITE = 288, O_SHAPENUM = 292, O_SHAPE = 296, O_CLUSTERNUM = 300,
    O_CLUSTER = 304, O_CENVNUM = 308, O_CENV = 312, O_VTXTOP = 316, O_NORMTOP = 320 };

struct Vec3 { double x = 0, y = 0, z = 0; };
struct Mat { double m[3][4]; };

inline Mat identity() { return { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } }; }
inline Mat mul(const Mat &a, const Mat &b)
{
    Mat r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + (j == 3 ? a.m[i][3] : 0);
        }
    }
    return r;
}
inline Vec3 apply(const Mat &a, const Vec3 &v, double w = 1)
{
    return { a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z + a.m[0][3] * w,
        a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z + a.m[1][3] * w,
        a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z + a.m[2][3] * w };
}
inline Mat inverse(const Mat &a)
{
    const auto &m = a.m;
    double c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1], c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2], c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    double d = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
    d = d ? 1 / d : 0;
    Mat r = {}; // the last column too: it is used below
    r.m[0][0] = c00 * d; r.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * d; r.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * d;
    r.m[1][0] = c01 * d; r.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * d; r.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * d;
    r.m[2][0] = c02 * d; r.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * d; r.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * d;
    Vec3 t = apply(r, { m[0][3], m[1][3], m[2][3] }, 0);
    r.m[0][3] = -t.x; r.m[1][3] = -t.y; r.m[2][3] = -t.z;
    return r;
}
// Position, rotation (z, y, x) and scale, in the game's order
inline Mat transform(const uint8_t *p)
{
    double v[9];
    for (int i = 0; i < 9; i++) v[i] = rdf(p + 4 * i);
    const double k = 3.14159265358979323846 / 180;
    double sx = std::sin(v[3] * k), cx = std::cos(v[3] * k), sy = std::sin(v[4] * k), cy = std::cos(v[4] * k), sz = std::sin(v[5] * k), cz = std::cos(v[5] * k);
    Mat r = { { { cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx, v[0] }, { sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx, v[1] }, { -sy, cy * sx, cy * cx, v[2] } } };
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) r.m[i][j] *= v[6 + j];
    }
    return r;
}

struct Model {
    const uint8_t *b = nullptr;
    size_t size = 0;
    uint32_t ofs[SECTIONS] = {}, num[SECTIONS] = {}, end[SECTIONS] = {};
    std::vector<Mat> world;

    const uint8_t *entry(int s, uint32_t i) const { return b + ofs[s] + kEntry[s] * i; }
    const uint8_t *data(int s) const { return b + ofs[s] + kEntry[s] * num[s]; }
    std::string text(uint32_t o) const
    {
        if (o == 0xffffffff || ofs[STRING] + (size_t)o >= size) return "";
        const char *p = (const char *)b + ofs[STRING] + o;
        return std::string(p, strnlen(p, size - ofs[STRING] - o));
    }
    std::string name(uint32_t i) const { return text(rd32(entry(OBJECT, i))); }
    uint32_t symbol(uint32_t i) const { return rd32(entry(SYMBOL, i)); }

    bool load(const uint8_t *p, size_t n)
    {
        if (n < 176 || memcmp(p, "HSFV", 4)) return false;
        b = p;
        size = n;
        for (int s = 0; s < SECTIONS; s++) {
            ofs[s] = rd32(p + 8 + 8 * s);
            num[s] = rd32(p + 12 + 8 * s);
            if (ofs[s] > n || num[s] > n || ofs[s] + (size_t)kEntry[s] * num[s] > n) return false;
        }
        for (int s = 0; s < SECTIONS; s++) {
            end[s] = (uint32_t)n;
            for (int t = 0; t < SECTIONS; t++) {
                if (num[t] && ofs[t] > ofs[s] && ofs[t] < end[s]) end[s] = ofs[t];
            }
        }
        std::map<std::string, const uint8_t *> pose;
        for (uint32_t i = 0; i < num[SKELETON]; i++) pose[text(rd32(entry(SKELETON, i)))] = entry(SKELETON, i) + 4;
        world.assign(num[OBJECT], identity());
        std::vector<bool> done(num[OBJECT]);
        for (uint32_t i = 0; i < num[OBJECT]; i++) {
            if (rd32(entry(OBJECT, i) + O_PARENT) == 0xffffffff) place(i, identity(), pose, done);
        }
        return true;
    }
    void place(uint32_t i, const Mat &up, const std::map<std::string, const uint8_t *> &pose, std::vector<bool> &done)
    {
        if (i >= num[OBJECT] || done[i]) return;
        done[i] = true;
        const uint8_t *o = entry(OBJECT, i);
        uint32_t type = rd32(o + O_TYPE);
        if (type == 7 || type == 8) return;
        auto it = pose.find(name(i));
        world[i] = mul(up, transform(it == pose.end() ? o + O_BASE : it->second));
        for (uint32_t c = 0, n = rd32(o + O_NCHILD); c < n && rd32(o + O_CHILD) + c < num[SYMBOL]; c++) {
            place(symbol(rd32(o + O_CHILD) + c), world[i], pose, done);
        }
    }
    int find(std::initializer_list<const char *> names) const
    {
        for (const char *want : names) {
            for (uint32_t i = 0; i < num[OBJECT]; i++) {
                std::string n = name(i);
                for (char &c : n) c = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
                if (n == want) return (int)i;
            }
        }
        return -1;
    }
    Vec3 at(int i) const { return { world[i].m[0][3], world[i].m[1][3], world[i].m[2][3] }; }
};

struct Tie { // a vertex follows one bone, or two
    int a, b;
    int w; // the part of a, in sixteenths
    bool operator<(const Tie &o) const { return a != o.a ? a < o.a : b != o.b ? b < o.b : w > o.w; }
};
inline Tie tie(int a, int b, double w)
{
    int q = (int)std::lround(w * 16);
    if (a == b || q >= 16) return { a, a, 16 };
    if (q <= 0) return { b, b, 16 };
    return a < b ? Tie { a, b, q } : Tie { b, a, 16 - q };
}

struct Corner { int point, st; };
struct Face { int mat, count; Corner c[4]; };
struct Point { Vec3 p, n; Tie t; };
struct Mesh {
    std::string name;
    uint8_t write = 0x30; // the kind of matrix that the game makes for it: 0x20 for surfaces that mirror their surroundings
    std::vector<Point> points;
    std::vector<Face> faces;
    std::vector<std::array<float, 2>> st;
};

// The character's file c with only its joints and item hooks left, the materials and pictures of g (which may be a file
// without anything else) and the meshes, whose faces count g's materials and whose points are where c's are at rest,
// seen from the joint root. size, if it isn't 0, hangs everything on one more joint that no animation knows.
bool assemble(const Model &c, const Model &g, int root, std::vector<Mesh> &meshes, float size, const std::string &name, Bytes &out);
// The joint everything else hangs on, or -1
int root_joint(const Model &c);

} // namespace partyboard::hsf
