// The Lamp Genie as a playable character: his model.
//
// The disc has the genie that comes out of the Magic Lamp as a finished 3D model, but with a skeleton of
// his own, and every animation of the game is made for the skeletons of the eight characters. This builds,
// in memory and from the player's own disc, a model file that has the skeleton (and the item hooks) of one
// of the eight and the genie's body: the genie's vertices are moved from his pose to the character's, limb by
// limb, and tied to the character's bones. The result has the format of the files on the disc, so the
// game loads and animates him like anybody else.
#include "genie_model.h"

#include "hsf_build.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>

using namespace partyboard::hsf;

namespace {

double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double smooth(double lo, double hi, double v) { v = clamp((v - lo) / (hi - lo), 0, 1); return v * v * (3 - 2 * v); }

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

} // namespace

static bool build(const uint8_t *base, size_t baseSize, const uint8_t *genie, size_t genieSize, bool headOnly, std::vector<uint8_t> &out)
{
    Model c, g;
    if (!c.load(base, baseSize) || !g.load(genie, genieSize)) return false;
    Fit fit(c, headOnly);
    if (!fit.ok) return false;
    const int root = root_joint(c);
    if (root < 0) return false;

    // The genie's meshes, moved. The lamp on his head is a mesh of its own, since it mirrors its surroundings.
    static const struct { const char *name; Part part; int mesh; } kParts[] = { { "hidariasi1", SHOE, 0 }, { "migiasi1", SHOE, 0 },
        { "karada1", PANTS, 0 }, { "kosinuno1", SASH, 0 }, { "karada2", BODY, 0 }, { "ude", ARMS, 0 }, { "kao", HEAD, 0 },
        { "hige", HEAD, 0 }, { "hidarime", HEAD, 0 }, { "migime", HEAD, 0 }, { "lam_a", HEAD, 1 } };
    std::vector<Mesh> mesh(2);
    mesh[0].name = "genie_body";
    mesh[1].name = "genie_lamp";
    mesh[1].write = 0x20;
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
    return assemble(c, g, root, mesh, headOnly ? 1 : kGenieSize, "genie", out);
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

static bool pictures_read(const Model &g, GenieShape &out)
{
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
    return true;
}

static void look_read(const Model &g, int mat, GenieTriangle &r)
{
    mat &= 0xfff;
    if (mat >= (int)g.num[MATERIAL]) return;
    const uint8_t *m = g.entry(MATERIAL, (uint32_t)mat);
    memcpy(r.color, m + 14, 3);
    if (rd32(m + 52) && rd32(m + 56) < g.num[SYMBOL] && g.symbol(rd32(m + 56)) < g.num[ATTRIBUTE]) {
        uint32_t bmp = rd32(g.entry(ATTRIBUTE, g.symbol(rd32(m + 56))) + 0x80);
        if (bmp < g.num[BITMAP]) r.picture = (int)bmp;
    }
}

bool genie_paint_read(const std::vector<uint8_t> &file, GenieShape &out)
{
    Model g;
    if (!g.load(file.data(), file.size()) || !g.num[MATERIAL] || !pictures_read(g, out)) return false;
    for (uint32_t i = 0; i < g.num[MATERIAL]; i++) {
        GenieTriangle t = { {}, { 255, 255, 255 }, -1, 0 };
        look_read(g, (int)i, t);
        out.triangles.push_back(t);
    }
    return true;
}

bool genie_shape_read(const uint8_t *genie, size_t genieSize, GenieShape &out)
{
    Model g;
    if (!g.load(genie, genieSize) || !g.num[FACE] || !pictures_read(g, out)) return false;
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
            look_read(g, mat, r);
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
