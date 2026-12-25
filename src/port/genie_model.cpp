// The Lamp Genie as a playable character: his model.
//
// The disc has the genie that comes out of the Magic Lamp as a finished 3D model, but with a skeleton of
// his own, and every animation of the game is made for the skeletons of the eight characters. This builds,
// in memory and from the player's own disc, a model file that has the skeleton (and the item hooks) of one
// of the eight and the genie's body: the genie's vertices are moved from his pose to the character's, limb by
// limb, and tied to the character's bones. The result has the format of the files on the disc, so the
// game loads and animates him like anybody else.
#include "genie_model.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>

namespace {

using Bytes = std::vector<uint8_t>;

// ---- Reading and writing (everything on the disc is big-endian) -------------------------------------------
uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
float rdf(const uint8_t *p) { uint32_t v = rd32(p); float f; memcpy(&f, &v, 4); return f; }
void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
void wrf(uint8_t *p, float f) { uint32_t v; memcpy(&v, &f, 4); wr32(p, v); }
void put32(Bytes &b, uint32_t v) { size_t n = b.size(); b.resize(n + 4); wr32(&b[n], v); }
void put16(Bytes &b, uint32_t v) { size_t n = b.size(); b.resize(n + 2); wr16(&b[n], v); }
void putf(Bytes &b, float v) { size_t n = b.size(); b.resize(n + 4); wrf(&b[n], v); }
void put(Bytes &b, const Bytes &o) { b.insert(b.end(), o.begin(), o.end()); }

enum Section {
    SCENE, COLOR, MATERIAL, ATTRIBUTE, VERTEX, NORMAL, ST, FACE, OBJECT, BITMAP, PALETTE,
    MOTION, CENV, SKELETON, PART, CLUSTER, SHAPE, MAPATTR, MATRIX, SYMBOL, STRING, SECTIONS
};
const uint32_t kEntry[SECTIONS] = { 16, 12, 60, 0x84, 12, 12, 12, 12, 0x144, 32, 16, 16, 36, 40, 12, 0, 12, 24, 12, 4, 1 };

// Offsets in an object
enum { O_NAME = 0, O_TYPE = 4, O_CONST = 8, O_FLAGS = 12, O_PARENT = 16, O_NCHILD = 20, O_CHILD = 24, O_BASE = 28,
    O_CURR = 64, O_MIN = 100, O_MAX = 112, O_FACE = 260, O_VERTEX = 264, O_NORMAL = 268, O_COLOR = 272, O_ST = 276,
    O_MATERIAL = 280, O_ATTRIBUTE = 284, O_WRITE = 288, O_SHAPENUM = 292, O_SHAPE = 296, O_CLUSTERNUM = 300,
    O_CLUSTER = 304, O_CENVNUM = 308, O_CENV = 312, O_VTXTOP = 316, O_NORMTOP = 320 };

struct Vec3 { double x = 0, y = 0, z = 0; };
struct Mat { double m[3][4]; };

Mat identity() { return { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } }; }
Mat mul(const Mat &a, const Mat &b)
{
    Mat r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + (j == 3 ? a.m[i][3] : 0);
        }
    }
    return r;
}
Vec3 apply(const Mat &a, const Vec3 &v, double w = 1)
{
    return { a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z + a.m[0][3] * w,
        a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z + a.m[1][3] * w,
        a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z + a.m[2][3] * w };
}
Mat inverse(const Mat &a)
{
    const auto &m = a.m;
    double c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1], c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2], c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    double d = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
    d = d ? 1 / d : 0;
    Mat r;
    r.m[0][0] = c00 * d; r.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * d; r.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * d;
    r.m[1][0] = c01 * d; r.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * d; r.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * d;
    r.m[2][0] = c02 * d; r.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * d; r.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * d;
    Vec3 t = apply(r, { m[0][3], m[1][3], m[2][3] }, 0);
    r.m[0][3] = -t.x; r.m[1][3] = -t.y; r.m[2][3] = -t.z;
    return r;
}
// Position, rotation (z, y, x) and scale, in the game's order
Mat transform(const uint8_t *p)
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

double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double smooth(double lo, double hi, double v) { v = clamp((v - lo) / (hi - lo), 0, 1); return v * v * (3 - 2 * v); }

struct Tie { // a vertex follows one bone, or two
    int a, b;
    int w; // the part of a, in sixteenths
    bool operator<(const Tie &o) const { return a != o.a ? a < o.a : b != o.b ? b < o.b : w > o.w; }
};
Tie tie(int a, int b, double w)
{
    int q = (int)std::lround(w * 16);
    if (a == b || q >= 16) return { a, a, 16 };
    if (q <= 0) return { b, b, 16 };
    return a < b ? Tie { a, b, q } : Tie { b, a, 16 - q };
}

// ---- From the genie's pose to the character's --------------------------------------------------------------
// The genie's own measures: shoulders 664 high and 123 wide, elbows at 278, wrists at 414, hips 231 high,
// ankles 75 high and 65 apart from the middle.
constexpr float kGenieSize = 1.2f; // next to the character whose skeleton he has

enum Part { SHOE, PANTS, BODY, SASH, ARMS, HEAD };

struct Fit {
    const Model &c;
    int hip, body, head, arm1[2], arm2[2], hand[2], leg1[2], leg2[2], shoe[2];
    double up, wide, zed, headZ, shoulder, spread, broad, big;
    bool ok = false;

    Fit(const Model &m, bool headOnly) : c(m)
    {
        if (headOnly) { // everything hangs on one joint, and he is as wide as Wario's head
            head = c.find({ "root_head" });
            wide = up = 0.25;
            big = 1;
            shoulder = -32 - (695 - 664) * wide;
            headZ = 6;
            ok = head >= 0;
            return;
        }
        hip = c.find({ "ske_hip", "root_hip", "ske_body" });
        body = c.find({ "ske_body", "ske_body2" });
        head = c.find({ "ske_head" });
        arm1[0] = c.find({ "ske_r_arm1" }); arm1[1] = c.find({ "ske_l_arm1" });
        arm2[0] = c.find({ "ske_r_arm2" }); arm2[1] = c.find({ "ske_l_arm2" });
        hand[0] = c.find({ "ske_r_hand" }); hand[1] = c.find({ "ske_l_hand" });
        leg1[0] = c.find({ "ske_r_leg1", "ske_r_foot1" }); leg1[1] = c.find({ "ske_l_leg1", "ske_l_foot1" });
        leg2[0] = c.find({ "ske_r_leg2", "ske_r_foot2" }); leg2[1] = c.find({ "ske_l_leg2", "ske_l_foot2" });
        shoe[0] = c.find({ "ske_r_shoe1" }); shoe[1] = c.find({ "ske_l_shoe1" });
        for (int i : { hip, body, head, arm1[0], arm1[1], arm2[0], arm2[1], hand[0], hand[1], leg1[0], leg1[1], leg2[0], leg2[1], shoe[0], shoe[1] }) {
            if (i < 0) return;
        }
        shoulder = (c.at(arm1[0]).y + c.at(arm1[1]).y) / 2;
        up = shoulder / 664;
        wide = std::min(up, 0.17);
        zed = c.at(body).z;
        headZ = c.at(head).z;
        spread = clamp(std::fabs(c.at(shoe[1]).x) - 75 * wide, 0, 60 * wide);
        broad = clamp(0.7 * std::fabs(c.at(arm1[1]).x) / (wide * 123), 0.95, 1.12);
        big = shoulder < 76 ? 1.28 : 1.08;
        ok = true;
    }

    Vec3 move(Part part, const Vec3 &p) const
    {
        double side = p.x < 0 ? -1 : 1, a = std::fabs(p.x);
        switch (part) {
            case SHOE:
                return { wide * p.x + side * spread, up * p.y, wide * p.z + c.at(shoe[p.x > 0]).z };
            case PANTS:
            case SASH: {
                double down = part == SASH ? 0 : 1 - smooth(75, 260, p.y);
                return { wide * p.x + spread * down * clamp(p.x / 60, -1, 1), up * p.y, wide * p.z + zed };
            }
            case BODY: {
                // His belly is so big that no hand would get past it: a little less of it
                return { wide * broad * p.x, up * p.y, wide * (p.z > 0 ? p.z / (1 + p.z / 1700) : p.z) + zed };
            }
            case ARMS: {
                if (a <= 100) return move(BODY, p);
                int s = p.x > 0;
                Vec3 j[4] = { { side * wide * broad * 100, shoulder, zed }, c.at(arm1[s]), c.at(arm2[s]), c.at(hand[s]) };
                const double at[4] = { 100, 135, 278, 414 };
                double k = wide * 1.12 * (1 + (big - 1) * 0.7);
                Vec3 q;
                if (a >= at[3]) {
                    q = j[3];
                    q.x += side * (a - at[3]) * k;
                }
                else {
                    int i = a < at[1] ? 0 : a < at[2] ? 1 : 2;
                    double t = (a - at[i]) / (at[i + 1] - at[i]);
                    q = { j[i].x + (j[i + 1].x - j[i].x) * t, j[i].y + (j[i + 1].y - j[i].y) * t, j[i].z + (j[i + 1].z - j[i].z) * t };
                }
                double bone = a < 278 ? 664 + (a - 123) * 0.074 : 675.7 + (a - 278) * 0.024;
                Vec3 arm = { q.x, q.y + (p.y - bone) * k, q.z + p.z * k };
                double t = smooth(100, 135, a);
                Vec3 in = move(BODY, p);
                return { in.x + (arm.x - in.x) * t, in.y + (arm.y - in.y) * t, in.z + (arm.z - in.z) * t };
            }
            default:
                return { wide * big * p.x, shoulder + (p.y - 664) * wide * big, wide * big * p.z + headZ };
        }
    }

    Tie ties(Part part, const Vec3 &p) const
    {
        int s = p.x > 0;
        double a = std::fabs(p.x);
        switch (part) {
            case SHOE:
                return tie(shoe[s], shoe[s], 1);
            case SASH:
                return tie(hip, hip, 1);
            case PANTS: {
                double high = std::max(smooth(190, 290, p.y), 1 - smooth(5, 55, a));
                if (high > 0) return tie(hip, leg1[s], high);
                if (p.y < 95) return tie(leg2[s], shoe[s], smooth(66, 95, p.y));
                return tie(leg1[s], leg2[s], smooth(125, 200, p.y));
            }
            case BODY:
                return tie(body, hip, smooth(235, 330, p.y));
            case ARMS:
                if (a < 180) return tie(arm1[s], body, smooth(75, 160, a));
                if (a < 340) return tie(arm2[s], arm1[s], smooth(235, 320, a));
                return tie(hand[s], arm2[s], smooth(385, 440, a));
            default:
                return tie(head, head, 1);
        }
    }

    // Normals: straight through the slope of the movement
    Vec3 turn(Part part, const Vec3 &p, const Vec3 &n) const
    {
        const double h = 0.5;
        Mat m = identity();
        for (int j = 0; j < 3; j++) {
            Vec3 u = p, v = p;
            (j == 0 ? u.x : j == 1 ? u.y : u.z) += h;
            (j == 0 ? v.x : j == 1 ? v.y : v.z) -= h;
            u = move(part, u);
            v = move(part, v);
            m.m[0][j] = u.x - v.x; m.m[1][j] = u.y - v.y; m.m[2][j] = u.z - v.z;
        }
        Mat i = inverse(m);
        Vec3 r = { i.m[0][0] * n.x + i.m[1][0] * n.y + i.m[2][0] * n.z, i.m[0][1] * n.x + i.m[1][1] * n.y + i.m[2][1] * n.z, i.m[0][2] * n.x + i.m[1][2] * n.y + i.m[2][2] * n.z };
        double l = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
        if (!(l > 1e-9) || l > 1e9) return n;
        return { r.x / l, r.y / l, r.z / l };
    }
};

struct Corner { int point, st; };
struct Face { int mat, count; Corner c[4]; };
struct Point { Vec3 p, n; Tie t; };
struct Mesh {
    std::string name;
    std::vector<Point> points;
    std::vector<Face> faces;
    std::vector<std::array<float, 2>> st;
};

Bytes cat(const Bytes &head, const Bytes &data) { Bytes r = head; put(r, data); return r; }

} // namespace

static bool build(const uint8_t *base, size_t baseSize, const uint8_t *genie, size_t genieSize, bool headOnly, std::vector<uint8_t> &out)
{
    Model c, g;
    if (!c.load(base, baseSize) || !g.load(genie, genieSize)) return false;
    Fit fit(c, headOnly);
    if (!fit.ok) return false;
    int root = -1;
    for (uint32_t i = 0; i < c.num[OBJECT]; i++) {
        if (rd32(c.entry(OBJECT, i) + O_PARENT) == 0xffffffff && rd32(c.entry(OBJECT, i) + O_TYPE) != 7 && rd32(c.entry(OBJECT, i) + O_TYPE) != 8) {
            root = (int)i;
            break;
        }
    }
    if (root < 0) return false;

    // The genie's meshes, moved. The lamp on his head is a mesh of its own, since it mirrors its surroundings.
    static const struct { const char *name; Part part; int mesh; } kParts[] = { { "hidariasi1", SHOE, 0 }, { "migiasi1", SHOE, 0 },
        { "karada1", PANTS, 0 }, { "kosinuno1", SASH, 0 }, { "karada2", BODY, 0 }, { "ude", ARMS, 0 }, { "kao", HEAD, 0 },
        { "hige", HEAD, 0 }, { "hidarime", HEAD, 0 }, { "migime", HEAD, 0 }, { "lam_a", HEAD, 1 } };
    Mesh mesh[2];
    mesh[0].name = "genie_body";
    mesh[1].name = "genie_lamp";
    Mat toLocal = inverse(c.world[root]);
    const uint8_t *strips = g.data(FACE) + rd32(g.entry(FACE, g.num[FACE] - 1) + 8) + 48 * (size_t)rd32(g.entry(FACE, g.num[FACE] - 1) + 4);
    for (const auto &k : kParts) {
        if (headOnly && k.part != HEAD) continue;
        int oi = -1;
        for (uint32_t i = 0; i < g.num[OBJECT]; i++) {
            if (g.name(i) == k.name && rd32(g.entry(OBJECT, i) + O_TYPE) == 2) oi = (int)i;
        }
        if (oi < 0) return false;
        const uint8_t *o = g.entry(OBJECT, (uint32_t)oi);
        Mesh &m = mesh[k.mesh];
        const uint8_t *vh = g.entry(VERTEX, rd32(o + O_VERTEX)), *nh = g.entry(NORMAL, rd32(o + O_NORMAL)), *fh = g.entry(FACE, rd32(o + O_FACE));
        const uint8_t *vd = g.data(VERTEX) + rd32(vh + 8), *nd = g.data(NORMAL) + rd32(nh + 8), *fd = g.data(FACE) + rd32(fh + 8);
        uint32_t vn = rd32(vh + 4), nn = rd32(nh + 4), stBase = (uint32_t)m.st.size(), stn = 0;
        if (vd + 12 * (size_t)vn > g.b + g.size || nd + 12 * (size_t)nn > g.b + g.size || fd + 48 * (size_t)rd32(fh + 4) > g.b + g.size) return false;
        if (rd32(o + O_ST) != 0xffffffff) {
            const uint8_t *sh = g.entry(ST, rd32(o + O_ST)), *sd = g.data(ST) + rd32(sh + 8);
            stn = rd32(sh + 4);
            if (sd + 8 * (size_t)stn > g.b + g.size) return false;
            for (uint32_t i = 0; i < stn; i++) m.st.push_back({ rdf(sd + 8 * i), rdf(sd + 8 * i + 4) });
        }
        const Mat &w = g.world[oi];
        Mat turnM = inverse(w);
        std::map<std::array<int, 3>, int> known;
        Part part = k.part;
        auto corner = [&](const uint8_t *p) -> Corner {
            int vi = rd16(p), ni = rd16(p + 2), si = (int16_t)rd16(p + 6);
            if (vi >= (int)vn || ni >= (int)nn) vi = ni = 0;
            auto it = known.find({ vi, ni, part });
            if (it == known.end()) {
                Vec3 v = apply(w, { rdf(vd + 12 * vi), rdf(vd + 12 * vi + 4), rdf(vd + 12 * vi + 8) });
                Vec3 n = { rdf(nd + 12 * ni), rdf(nd + 12 * ni + 4), rdf(nd + 12 * ni + 8) };
                n = { turnM.m[0][0] * n.x + turnM.m[1][0] * n.y + turnM.m[2][0] * n.z, turnM.m[0][1] * n.x + turnM.m[1][1] * n.y + turnM.m[2][1] * n.z,
                    turnM.m[0][2] * n.x + turnM.m[1][2] * n.y + turnM.m[2][2] * n.z };
                it = known.emplace(std::array<int, 3> { vi, ni, part }, (int)m.points.size()).first;
                m.points.push_back({ apply(toLocal, fit.move(part, v)), apply(toLocal, fit.turn(part, v, n), 0), fit.ties(part, v) });
            }
            return { it->second, si >= 0 && si < (int)stn ? si + (int)stBase : -1 };
        };
        for (uint32_t i = 0, n = rd32(fh + 4); i < n; i++) {
            const uint8_t *f = fd + 48 * i;
            int type = rd16(f) & 7, mat = rd16(f + 2);
            // The arms' mesh has his white waistcoat too, which belongs to the body
            const uint8_t *color = g.entry(MATERIAL, std::min<uint32_t>(mat & 0xfff, g.num[MATERIAL] - 1)) + 14;
            part = k.part == ARMS && color[0] + color[1] + color[2] == 765 ? BODY : k.part;
            if (type == 2 || type == 3) {
                Face r = { mat, type + 1, {} };
                for (int j = 0; j < r.count; j++) r.c[j] = corner(f + 4 + 8 * j);
                m.faces.push_back(r);
            }
            else if (type == 4) {
                uint32_t more = rd32(f + 28);
                const uint8_t *e = strips + 8 * (size_t)rd32(f + 32);
                if (e + 8 * (size_t)more > g.b + g.size) return false;
                std::vector<Corner> l = { corner(f + 4), corner(f + 20), corner(f + 12) };
                for (uint32_t j = 0; j < more; j++) l.push_back(corner(e + 8 * j));
                for (size_t j = 0; j + 2 < l.size(); j++) { // the game draws a triangle's corners as 0, 2, 1
                    Corner a = l[j + (j & 1)], b = l[j + 1 - (j & 1)], d = l[j + 2];
                    m.faces.push_back({ mat, 3, { a, d, b, {} } });
                }
            }
        }
    }
    for (Mesh &m : mesh) {
        if (m.points.empty() || m.points.size() > 32000 || m.st.size() > 32000) return false;
        // Vertices with the same ties next to each other, faces with the same material too
        std::vector<int> order(m.points.size()), place(m.points.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { 
            const Tie &x = m.points[a].t, &y = m.points[b].t;
            bool dx = x.a != x.b, dy = y.a != y.b;
            return dx != dy ? !dx : x < y;
        });
        std::vector<Point> points;
        for (size_t i = 0; i < order.size(); i++) {
            place[order[i]] = (int)i;
            points.push_back(m.points[order[i]]);
        }
        m.points.swap(points);
        for (Face &f : m.faces) {
            for (int j = 0; j < f.count; j++) f.c[j].point = place[f.c[j].point];
        }
        std::stable_sort(m.faces.begin(), m.faces.end(), [](const Face &a, const Face &b) { return a.mat != b.mat ? a.mat < b.mat : a.count < b.count; });
    }

    // ---- The new file: the character's, with the genie's things behind them --------------------------------
    Bytes head[SECTIONS], data[SECTIONS], strings, symbols;
    strings.assign(c.b + c.ofs[STRING], c.b + std::min<size_t>(c.size, c.end[STRING]));
    if (strings.empty() || strings.back()) strings.push_back(0);
    auto string = [&](const std::string &s) {
        uint32_t at = (uint32_t)strings.size();
        strings.insert(strings.end(), s.begin(), s.end());
        strings.push_back(0);
        return at;
    };
    symbols.assign(c.entry(SYMBOL, 0), c.entry(SYMBOL, c.num[SYMBOL]));
    const uint32_t symbolBase = c.num[SYMBOL];
    symbols.insert(symbols.end(), g.entry(SYMBOL, 0), g.entry(SYMBOL, g.num[SYMBOL]));
    for (int s : { SCENE, COLOR, MATERIAL, ATTRIBUTE, VERTEX, NORMAL, ST, FACE, OBJECT, BITMAP, PALETTE, MOTION, SKELETON, CENV }) {
        head[s].assign(c.entry(s, 0), c.entry(s, c.num[s]));
    }
    // Only the item hooks stay of the character's meshes; the others turn into plain joints without a shape.
    std::vector<uint32_t> hooks;
    for (uint32_t i = 0; i < c.num[OBJECT]; i++) {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * i];
        if (rd32(o + O_TYPE) != 2) continue;
        std::string n = c.name(i);
        for (char &ch : n) ch = (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
        if (n.compare(0, 8, "itemhook") == 0) hooks.push_back(i);
        else wr32(o + O_TYPE, 0);
    }
    for (int s : { COLOR, ST, BITMAP, PALETTE, MOTION }) {
        if (c.num[s]) data[s].assign(c.data(s), c.b + c.end[s]);
    }
    for (int s : { BITMAP, PALETTE }) while (data[s].size() % 32) data[s].push_back(0);
    while (data[ST].size() % 4) data[ST].push_back(0);

    // Materials, their textures and the pictures
    uint32_t matBase = c.num[MATERIAL], attrBase = c.num[ATTRIBUTE], bmpBase = c.num[BITMAP], palBase = c.num[PALETTE];
    for (uint32_t i = 0; i < g.num[MATERIAL]; i++) {
        size_t at = head[MATERIAL].size();
        head[MATERIAL].insert(head[MATERIAL].end(), g.entry(MATERIAL, i), g.entry(MATERIAL, i + 1));
        uint8_t *m = &head[MATERIAL][at];
        wr32(m, string("genie_mat"));
        uint32_t n = rd32(m + 52), a = rd32(m + 56);
        for (uint32_t j = 0; j < n && a + j < g.num[SYMBOL]; j++) wr32(&symbols[4 * (symbolBase + a + j)], g.symbol(a + j) + attrBase);
        wr32(m + 56, symbolBase + a);
    }
    for (uint32_t i = 0; i < g.num[ATTRIBUTE]; i++) {
        size_t at = head[ATTRIBUTE].size();
        head[ATTRIBUTE].insert(head[ATTRIBUTE].end(), g.entry(ATTRIBUTE, i), g.entry(ATTRIBUTE, i + 1));
        uint8_t *a = &head[ATTRIBUTE][at];
        wr32(a, 0xffffffff);
        if (rd32(a + 0x80) != 0xffffffff) wr32(a + 0x80, rd32(a + 0x80) + bmpBase);
    }
    for (int s : { BITMAP, PALETTE }) {
        uint32_t shift = (uint32_t)data[s].size();
        for (uint32_t i = 0; i < g.num[s]; i++) {
            size_t at = head[s].size();
            head[s].insert(head[s].end(), g.entry(s, i), g.entry(s, i + 1));
            uint8_t *e = &head[s][at];
            wr32(e, string("genie_" + g.text(rd32(e))));
            uint8_t *d = e + (s == BITMAP ? 28 : 12);
            wr32(d, rd32(d) + shift);
            if (s == BITMAP && rd32(e + 20) != 0xffffffff) wr32(e + 20, rd32(e + 20) + palBase);
        }
        if (g.num[s]) data[s].insert(data[s].end(), g.data(s), g.b + g.end[s]);
    }

    // Vertices and normals: the hooks' and the genie's. Every mesh has them twice: the pose, and what is drawn.
    Bytes pose;
    struct Top { size_t object; uint32_t v, n; };
    std::vector<Top> tops;
    Bytes strip, cenvArrays, cenvWeights;
    head[VERTEX].clear(); head[NORMAL].clear(); head[FACE].clear(); head[CENV].clear();
    uint32_t meshes = 0;
    struct CenvHead { uint32_t name, single, dual, multi, ns, nd, nm, count, copy; };
    std::vector<CenvHead> cenvs;
    auto buffer = [&](int s, uint32_t name, uint32_t count, const Bytes &d) {
        put32(head[s], name);
        put32(head[s], count);
        put32(head[s], (uint32_t)data[s].size());
        put(data[s], d);
        return (uint32_t)(head[s].size() / 12 - 1);
    };
    // Weights are counted from the end of all lists of ties, so those come first, and the weights are put behind.
    const uint8_t *cBase = c.data(CENV);
    size_t cWeights = 0;
    for (uint32_t i = 0; i < c.num[CENV]; i++) {
        const uint8_t *e = c.entry(CENV, i);
        cWeights += 12 * (size_t)rd32(e + 16) + 16 * (size_t)rd32(e + 20) + 16 * (size_t)rd32(e + 24);
    }
    for (uint32_t i : hooks) {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * i];
        const uint8_t *vh = c.entry(VERTEX, rd32(o + O_VERTEX)), *nh = c.entry(NORMAL, rd32(o + O_NORMAL)), *fh = c.entry(FACE, rd32(o + O_FACE));
        uint32_t vn = rd32(vh + 4), nn = rd32(nh + 4), fn = rd32(fh + 4);
        const uint8_t *fd = c.data(FACE) + rd32(fh + 8);
        Bytes v, n, f(fd, fd + 48 * (size_t)fn);
        for (uint32_t j = 0; j < fn; j++) {
            if ((rd16(&f[48 * j]) & 7) == 4) return false;
        }
        const uint8_t *vt = c.b + rd32(o + O_VTXTOP), *nt = c.b + rd32(o + O_NORMTOP);
        if (vt + 12 * (size_t)vn > c.b + c.size || nt + 12 * (size_t)nn > c.b + c.size) return false;
        v.assign(vt, vt + 12 * (size_t)vn);
        n.assign(nt, nt + 12 * (size_t)nn);
        tops.push_back({ i, (uint32_t)pose.size(), 0 });
        put(pose, v);
        tops.back().n = (uint32_t)pose.size();
        put(pose, n);
        wr32(o + O_VERTEX, buffer(VERTEX, rd32(vh), vn, v));
        wr32(o + O_NORMAL, buffer(NORMAL, rd32(nh), nn, n));
        wr32(o + O_FACE, buffer(FACE, rd32(fh), fn, f));
        meshes++;
        if (rd32(o + O_CENVNUM) != 1) return false;
        const uint8_t *e = c.entry(CENV, rd32(o + O_CENV));
        CenvHead h = { rd32(e), (uint32_t)cenvArrays.size(), 0, 0, rd32(e + 16), rd32(e + 20), rd32(e + 24), rd32(e + 28), rd32(e + 32) };
        cenvArrays.insert(cenvArrays.end(), cBase + rd32(e + 4), cBase + rd32(e + 4) + 12 * (size_t)h.ns);
        h.dual = (uint32_t)cenvArrays.size();
        for (uint32_t j = 0; j < h.nd; j++) {
            const uint8_t *d = cBase + rd32(e + 8) + 16 * j;
            put32(cenvArrays, rd32(d)); put32(cenvArrays, rd32(d + 4)); put32(cenvArrays, rd32(d + 8)); put32(cenvArrays, (uint32_t)cenvWeights.size());
            const uint8_t *w = cBase + cWeights + rd32(d + 12);
            cenvWeights.insert(cenvWeights.end(), w, w + 12 * (size_t)rd32(d + 8));
        }
        h.multi = (uint32_t)cenvArrays.size();
        for (uint32_t j = 0; j < h.nm; j++) {
            const uint8_t *d = cBase + rd32(e + 12) + 16 * j;
            cenvArrays.insert(cenvArrays.end(), d, d + 12);
            put32(cenvArrays, (uint32_t)cenvWeights.size());
            const uint8_t *w = cBase + cWeights + rd32(d + 12);
            cenvWeights.insert(cenvWeights.end(), w, w + 8 * (size_t)rd32(d));
        }
        wr32(o + O_CENV, (uint32_t)cenvs.size());
        cenvs.push_back(h);
    }

    uint32_t objects = c.num[OBJECT];
    for (Mesh &m : mesh) {
        uint32_t name = string(m.name);
        Bytes v, n, st, f;
        Vec3 lo = { 1e9, 1e9, 1e9 }, hi = { -1e9, -1e9, -1e9 };
        for (const Point &p : m.points) {
            putf(v, (float)p.p.x); putf(v, (float)p.p.y); putf(v, (float)p.p.z);
            putf(n, (float)p.n.x); putf(n, (float)p.n.y); putf(n, (float)p.n.z);
            lo = { std::min(lo.x, p.p.x), std::min(lo.y, p.p.y), std::min(lo.z, p.p.z) };
            hi = { std::max(hi.x, p.p.x), std::max(hi.y, p.p.y), std::max(hi.z, p.p.z) };
        }
        for (const auto &s : m.st) { putf(st, s[0]); putf(st, s[1]); }
        for (const Face &q : m.faces) {
            size_t at = f.size();
            f.resize(at + 48);
            wr16(&f[at], (uint32_t)q.count - 1);
            wr16(&f[at + 2], (uint32_t)(q.mat & 0xf000) | ((uint32_t)(q.mat & 0xfff) + matBase));
            for (int j = 0; j < q.count; j++) {
                uint8_t *p = &f[at + 4 + 8 * j];
                wr16(p, (uint32_t)q.c[j].point); wr16(p + 2, (uint32_t)q.c[j].point); wr16(p + 4, 0xffff); wr16(p + 6, (uint32_t)std::max(q.c[j].st, 0));
            }
        }
        size_t at = head[OBJECT].size();
        head[OBJECT].resize(at + kEntry[OBJECT]);
        uint8_t *o = &head[OBJECT][at];
        wr32(o + O_NAME, name);
        wr32(o + O_TYPE, 2);
        wr32(o + O_PARENT, (uint32_t)root);
        for (int t : { O_BASE, O_CURR }) {
            for (int j = 6; j < 9; j++) wrf(o + t + 4 * j, 1);
        }
        wrf(o + O_MIN, (float)lo.x); wrf(o + O_MIN + 4, (float)lo.y); wrf(o + O_MIN + 8, (float)lo.z);
        wrf(o + O_MAX, (float)hi.x); wrf(o + O_MAX + 4, (float)hi.y); wrf(o + O_MAX + 8, (float)hi.z);
        tops.push_back({ objects, (uint32_t)pose.size(), 0 });
        put(pose, v);
        tops.back().n = (uint32_t)pose.size();
        put(pose, n);
        uint32_t vi = buffer(VERTEX, name, (uint32_t)m.points.size(), v), ni = buffer(NORMAL, name, (uint32_t)m.points.size(), n);
        uint32_t fi = buffer(FACE, name, (uint32_t)m.faces.size(), f), si = 0xffffffff;
        if (!m.st.empty()) si = buffer(ST, name, (uint32_t)m.st.size(), st);
        wr32(o + O_FACE, fi); wr32(o + O_VERTEX, vi); wr32(o + O_NORMAL, ni); wr32(o + O_COLOR, 0xffffffff); wr32(o + O_ST, si);
        o[O_WRITE + 1] = 0x96;
        o[O_WRITE + 3] = &m == &mesh[1] ? 0x20 : 0x30;
        wr32(o + O_CENVNUM, 1);
        wr32(o + O_CENV, (uint32_t)cenvs.size());
        CenvHead h = { name, (uint32_t)cenvArrays.size(), 0, 0, 0, 0, 0, (uint32_t)m.points.size(), 0 };
        size_t i = 0, total = m.points.size();
        while (i < total && m.points[i].t.a == m.points[i].t.b) {
            size_t j = i;
            while (j < total && m.points[j].t.a == m.points[i].t.a && m.points[j].t.b == m.points[i].t.a) j++;
            put32(cenvArrays, (uint32_t)m.points[i].t.a);
            put16(cenvArrays, (uint32_t)i); put16(cenvArrays, (uint32_t)(j - i)); put16(cenvArrays, (uint32_t)i); put16(cenvArrays, (uint32_t)(j - i));
            h.ns++;
            i = j;
        }
        h.dual = (uint32_t)cenvArrays.size();
        while (i < total) {
            const Tie t = m.points[i].t;
            uint32_t first = (uint32_t)cenvWeights.size(), count = 0;
            while (i < total && m.points[i].t.a == t.a && m.points[i].t.b == t.b) {
                size_t j = i;
                while (j < total && m.points[j].t.a == t.a && m.points[j].t.b == t.b && m.points[j].t.w == m.points[i].t.w) j++;
                putf(cenvWeights, (float)m.points[i].t.w / 16);
                put16(cenvWeights, (uint32_t)i); put16(cenvWeights, (uint32_t)(j - i)); put16(cenvWeights, (uint32_t)i); put16(cenvWeights, (uint32_t)(j - i));
                count++;
                i = j;
            }
            put32(cenvArrays, (uint32_t)t.a); put32(cenvArrays, (uint32_t)t.b); put32(cenvArrays, count); put32(cenvArrays, first);
            h.nd++;
        }
        h.multi = (uint32_t)cenvArrays.size();
        cenvs.push_back(h);
        objects++;
        meshes++;
    }
    for (const CenvHead &h : cenvs) {
        for (uint32_t v : { h.name, h.single, h.dual, h.multi, h.ns, h.nd, h.nm, h.count, h.copy }) put32(head[CENV], v);
    }
    data[CENV] = cat(cenvArrays, cenvWeights);

    // The new meshes hang on the root
    {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * (size_t)root];
        uint32_t n = rd32(o + O_NCHILD), at = rd32(o + O_CHILD), first = (uint32_t)(symbols.size() / 4);
        for (uint32_t i = 0; i < n; i++) put32(symbols, rd32(&symbols[4 * (at + i)]));
        for (uint32_t i = c.num[OBJECT]; i < objects; i++) put32(symbols, i);
        wr32(o + O_NCHILD, n + objects - c.num[OBJECT]);
        wr32(o + O_CHILD, first);
        // And the root hangs on one more joint, which no animation knows. It makes him larger, with his feet still on the ground.
        wr32(o + O_PARENT, objects);
        const size_t top = head[OBJECT].size();
        head[OBJECT].resize(top + kEntry[OBJECT]);
        o = &head[OBJECT][top];
        wr32(o + O_NAME, string("genie_size"));
        wr32(o + O_PARENT, 0xffffffff);
        wr32(o + O_NCHILD, 1);
        wr32(o + O_CHILD, (uint32_t)(symbols.size() / 4));
        put32(symbols, (uint32_t)root);
        for (int t : { O_BASE, O_CURR }) {
            for (int j = 6; j < 9; j++) wrf(o + t + 4 * j, headOnly ? 1 : kGenieSize);
        }
        objects++;
    }
    for (int s : { MATRIX }) {
        put32(head[s], meshes);
        put32(head[s], objects);
        put32(head[s], 0);
        data[s].assign(48 * (size_t)(meshes + objects + meshes * objects), 0);
    }
    head[SYMBOL] = symbols;
    head[STRING] = strings;

    // Together. The poses are in front of the sections, since they are found by their place in the file.
    out.assign(176, 0);
    memcpy(out.data(), c.b, 8);
    for (const Top &t : tops) {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * t.object];
        wr32(o + O_VTXTOP, 176 + t.v);
        wr32(o + O_NORMTOP, 176 + t.n);
    }
    put(out, pose);
    for (int s = 0; s < SECTIONS; s++) {
        while (out.size() % 32) out.push_back(0);
        uint32_t count = kEntry[s] ? (uint32_t)(head[s].size() / kEntry[s]) : 0;
        wr32(&out[8 + 8 * s], (uint32_t)out.size());
        wr32(&out[12 + 8 * s], count);
        put(out, head[s]);
        put(out, data[s]);
    }
    return true;
}

bool genie_model_build(const uint8_t *base, size_t baseSize, const uint8_t *genie, size_t genieSize, std::vector<uint8_t> &out)
{
    return build(base, baseSize, genie, genieSize, false, out);
}

bool genie_head_build(const uint8_t *base, size_t baseSize, const uint8_t *genie, size_t genieSize, std::vector<uint8_t> &out)
{
    return build(base, baseSize, genie, genieSize, true, out);
}

namespace {

void rgb565(uint32_t v, uint8_t *o) { o[0] = (uint8_t)((v >> 11 & 31) * 255 / 31); o[1] = (uint8_t)((v >> 5 & 63) * 255 / 63); o[2] = (uint8_t)((v & 31) * 255 / 31); o[3] = 255; }
void rgb5a3(uint32_t v, uint8_t *o)
{
    if (v & 0x8000) {
        o[0] = (uint8_t)((v >> 10 & 31) * 255 / 31); o[1] = (uint8_t)((v >> 5 & 31) * 255 / 31); o[2] = (uint8_t)((v & 31) * 255 / 31); o[3] = 255;
    }
    else {
        o[0] = (uint8_t)((v >> 8 & 15) * 17); o[1] = (uint8_t)((v >> 4 & 15) * 17); o[2] = (uint8_t)((v & 15) * 17); o[3] = (uint8_t)((v >> 12 & 7) * 36);
    }
}

} // namespace

bool genie_texture_decode(int kind, int width, int height, const uint8_t *d, size_t size, const uint8_t *pal, size_t palNum, bool pal5a3, GeniePicture &out)
{
    out.width = width;
    out.height = height;
    out.rgba.assign((size_t)width * height * 4, 0);
    const uint8_t *end = d + size;
    auto set = [&](int x, int y, const uint8_t *c) {
        if (x < width && y < height) memcpy(&out.rgba[4 * ((size_t)y * width + x)], c, 4);
    };
    uint8_t c[4];
    if (kind == 4 || kind == 5) { // RGB565, RGB5A3
        for (int by = 0; by < height; by += 4) {
            for (int bx = 0; bx < width; bx += 4, d += 32) {
                if (d + 32 > end) return false;
                for (int i = 0; i < 16; i++) {
                    kind == 4 ? rgb565(rd16(d + 2 * i), c) : rgb5a3(rd16(d + 2 * i), c);
                    set(bx + i % 4, by + i / 4, c);
                }
            }
        }
        return true;
    }
    if (kind == 6) { // RGBA8
        for (int by = 0; by < height; by += 4) {
            for (int bx = 0; bx < width; bx += 4, d += 64) {
                if (d + 64 > end) return false;
                for (int i = 0; i < 16; i++) {
                    const uint8_t q[4] = { d[2 * i + 1], d[2 * i + 32], d[2 * i + 33], d[2 * i] };
                    set(bx + i % 4, by + i / 4, q);
                }
            }
        }
        return true;
    }
    if (kind == 7) { // CMPR
        for (int by = 0; by < height; by += 8) {
            for (int bx = 0; bx < width; bx += 8) {
                for (int s = 0; s < 4; s++, d += 8) {
                    if (d + 8 > end) return false;
                    uint8_t l[4][4];
                    uint32_t a = rd16(d), b = rd16(d + 2), bits = rd32(d + 4);
                    rgb565(a, l[0]);
                    rgb565(b, l[1]);
                    for (int k = 0; k < 4; k++) {
                        l[2][k] = (uint8_t)(a > b ? (2 * l[0][k] + l[1][k]) / 3 : (l[0][k] + l[1][k]) / 2);
                        l[3][k] = (uint8_t)(a > b ? (l[0][k] + 2 * l[1][k]) / 3 : 0);
                    }
                    for (int i = 0; i < 16; i++) set(bx + s % 2 * 4 + i % 4, by + s / 2 * 4 + i / 4, l[bits >> (30 - 2 * i) & 3]);
                }
            }
        }
        return true;
    }
    if (kind == 8 || kind == 9) { // with a palette: 4 bits, 8 bits
        for (int by = 0; by < height; by += kind == 8 ? 8 : 4) {
            for (int bx = 0; bx < width; bx += 8, d += 32) {
                if (d + 32 > end) return false;
                for (int i = 0; i < (kind == 8 ? 64 : 32); i++) {
                    size_t v = kind == 9 ? d[i] : i % 2 ? d[i / 2] & 15 : d[i / 2] >> 4;
                    if (v < palNum) pal5a3 ? rgb5a3(rd16(pal + 2 * v), c) : rgb565(rd16(pal + 2 * v), c);
                    else memset(c, 0, 4);
                    set(bx + i % 8, by + i / 8, c);
                }
            }
        }
        return true;
    }
    return false;
}

bool genie_shape_read(const uint8_t *genie, size_t genieSize, GenieShape &out)
{
    Model g;
    if (!g.load(genie, genieSize) || !g.num[FACE]) return false;
    for (uint32_t i = 0; i < g.num[BITMAP]; i++) {
        const uint8_t *b = g.entry(BITMAP, i);
        const uint8_t *d = g.data(BITMAP) + rd32(b + 28), *pal = nullptr;
        size_t palNum = 0;
        if (b[8] >= 9 && rd32(b + 20) < g.num[PALETTE]) {
            const uint8_t *p = g.entry(PALETTE, rd32(b + 20));
            pal = g.data(PALETTE) + rd32(p + 12);
            palNum = std::min<size_t>(rd32(p + 8), (size_t)rd16(b + 14));
            if (pal + 2 * palNum > g.b + g.size) return false;
        }
        GeniePicture picture;
        int kind = b[8] >= 9 ? (b[9] == 4 ? 8 : 9) : b[8];
        if (d > g.b + g.size || !genie_texture_decode(kind, rd16(b + 10), rd16(b + 12), d, (size_t)(g.b + g.size - d), pal, palNum, b[8] == 10, picture)) return false;
        out.pictures.push_back(std::move(picture));
    }
    const uint8_t *strips = g.data(FACE) + rd32(g.entry(FACE, g.num[FACE] - 1) + 8) + 48 * (size_t)rd32(g.entry(FACE, g.num[FACE] - 1) + 4);
    for (uint32_t oi = 0; oi < g.num[OBJECT]; oi++) {
        const uint8_t *o = g.entry(OBJECT, oi);
        if (rd32(o + O_TYPE) != 2) continue;
        const std::string name = g.name(oi);
        const int part = name == "ude" ? 1 : name == "lam_a" ? 3 : name == "kao" || name == "hige" || name == "hidarime" || name == "migime" ? 2 : 0;
        const uint8_t *vh = g.entry(VERTEX, rd32(o + O_VERTEX)), *nh = g.entry(NORMAL, rd32(o + O_NORMAL)), *fh = g.entry(FACE, rd32(o + O_FACE));
        const uint8_t *vd = g.data(VERTEX) + rd32(vh + 8), *nd = g.data(NORMAL) + rd32(nh + 8), *fd = g.data(FACE) + rd32(fh + 8), *sd = nullptr;
        int vn = (int)rd32(vh + 4), nn = (int)rd32(nh + 4), stn = 0;
        if (rd32(o + O_ST) != 0xffffffff) {
            sd = g.data(ST) + rd32(g.entry(ST, rd32(o + O_ST)) + 8);
            stn = (int)rd32(g.entry(ST, rd32(o + O_ST)) + 4);
        }
        if (vd + 12 * (size_t)vn > g.b + g.size || nd + 12 * (size_t)nn > g.b + g.size || fd + 48 * (size_t)rd32(fh + 4) > g.b + g.size || (sd && sd + 8 * (size_t)stn > g.b + g.size)) return false;
        const Mat &w = g.world[oi];
        const Mat t = inverse(w);
        auto corner = [&](const uint8_t *p) {
            int vi = rd16(p), ni = rd16(p + 2), si = (int16_t)rd16(p + 6);
            GenieCorner r = {};
            if (vi >= vn || ni >= nn) return r;
            Vec3 v = apply(w, { rdf(vd + 12 * vi), rdf(vd + 12 * vi + 4), rdf(vd + 12 * vi + 8) });
            Vec3 n = { rdf(nd + 12 * ni), rdf(nd + 12 * ni + 4), rdf(nd + 12 * ni + 8) };
            n = { t.m[0][0] * n.x + t.m[1][0] * n.y + t.m[2][0] * n.z, t.m[0][1] * n.x + t.m[1][1] * n.y + t.m[2][1] * n.z, t.m[0][2] * n.x + t.m[1][2] * n.y + t.m[2][2] * n.z };
            double l = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            l = l > 1e-9 ? 1 / l : 0;
            r = { { (float)v.x, (float)v.y, (float)v.z }, { (float)(n.x * l), (float)(n.y * l), (float)(n.z * l) }, { 0, 0 } };
            if (sd && si >= 0 && si < stn) {
                r.uv[0] = rdf(sd + 8 * si);
                r.uv[1] = rdf(sd + 8 * si + 4);
            }
            return r;
        };
        auto triangle = [&](int mat, const GenieCorner &a, const GenieCorner &b, const GenieCorner &c) {
            GenieTriangle r = { { a, b, c }, { 255, 255, 255 }, -1, part };
            mat &= 0xfff;
            if (mat < (int)g.num[MATERIAL]) {
                const uint8_t *m = g.entry(MATERIAL, (uint32_t)mat);
                memcpy(r.color, m + 14, 3);
                if (rd32(m + 52) && rd32(m + 56) < g.num[SYMBOL] && g.symbol(rd32(m + 56)) < g.num[ATTRIBUTE]) {
                    uint32_t bmp = rd32(g.entry(ATTRIBUTE, g.symbol(rd32(m + 56))) + 0x80);
                    if (bmp < g.num[BITMAP]) r.picture = (int)bmp;
                }
            }
            out.triangles.push_back(r);
        };
        for (uint32_t i = 0, n = rd32(fh + 4); i < n; i++) {
            const uint8_t *f = fd + 48 * i;
            int type = rd16(f) & 7, mat = rd16(f + 2);
            GenieCorner c[4];
            for (int j = 0; j < (type == 3 ? 4 : 3); j++) c[j] = corner(f + 4 + 8 * j);
            triangle(mat, c[0], c[1], c[2]);
            if (type == 3) triangle(mat, c[1], c[2], c[3]);
            if (type == 4) {
                const uint8_t *e = strips + 8 * (size_t)rd32(f + 32);
                uint32_t more = rd32(f + 28);
                if (e + 8 * (size_t)more > g.b + g.size) return false;
                GenieCorner x = c[2], y = c[1];
                for (uint32_t j = 0; j < more; j++) {
                    GenieCorner z = corner(e + 8 * j);
                    triangle(mat, x, y, z);
                    x = y;
                    y = z;
                }
            }
        }
    }
    return true;
}
