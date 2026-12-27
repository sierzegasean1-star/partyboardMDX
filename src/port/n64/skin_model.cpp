// A character's look from Mario Party 3, or his clothes from Mario Party 2, on this game's skeleton.
//
// The old models are made of stiff pieces that hang on each other: body, head, upper arms, forearms with fists,
// thighs, shins and shoes. All of them stand straight when nothing turns them, with their arms hanging down. The new
// skeletons stand the same way, but with their arms out to the sides. So every piece is put onto its bone, turned the
// way the bone points and stretched to its length.
#include "skin_model.hpp"

#include "../hsf_build.hpp"
#include "../puppet.hpp"
#include "prop.hpp"
#include "form.hpp"
#include "port/n64.h"

#include <algorithm>

namespace partyboard::n64 {

namespace {

using namespace partyboard::hsf;

enum Role { NONE, TORSO, HEAD, TAIL, SKIRT, TIE1, TIE2, ARM, FOREARM, THIGH, SHIN, FOOT };

struct Look {
    uint32_t directory, file;
    // the pieces' numbers in the old file, right side first
    int head, arm[2], forearm[2], thigh[2], shin[2], foot[2];
    int tail, skirt, tie[2];
    double fist; // how long forearm and fist are, next to the distance from the elbow to the wrist
    double wide; // how wide the body stays
};
constexpr Look kLooks[9] = {
    { 2, 160, 1, { 4, 5 }, { 10, 7 }, { 2, 3 }, { 20, 15 }, { 22, 17 }, -1, -1, { -1, -1 }, 2.75, 0.84 }, // Mario
    { 3, 160, 1, { 4, 5 }, { 10, 7 }, { 2, 3 }, { 20, 15 }, { 22, 17 }, -1, -1, { -1, -1 }, 2.5, 0.88 }, // Luigi
    { 7, 160, 1, { 2, 3 }, { 22, 19 }, { 4, 5 }, { 14, 9 }, { 16, 11 }, -1, 6, { -1, -1 }, 1.75, 1.0 }, // Peach
    { 4, 160, 2, { 3, 4 }, { 21, 18 }, { 5, 6 }, { 13, 8 }, { 15, 10 }, 1, -1, { -1, -1 }, 4.4, 1.0 }, // Yoshi
    { 5, 160, 1, { 5, 4 }, { 7, 12 }, { 3, 2 }, { 15, 20 }, { 17, 22 }, -1, -1, { -1, -1 }, 2.4, 0.9 }, // Wario
    { 6, 160, 1, { 3, 4 }, { 21, 18 }, { 5, 6 }, { 13, 8 }, { 15, 10 }, -1, -1, { 2, 26 }, 2.4, 0.95 }, // Donkey Kong
    { 9, 0, 1, { 2, 3 }, { 22, 19 }, { 4, 5 }, { 14, 9 }, { 16, 11 }, -1, 6, { -1, -1 }, 1.75, 1.0 }, // Daisy
    { 8, 160, 1, { 4, 5 }, { 10, 7 }, { 2, 3 }, { 20, 15 }, { 22, 17 }, -1, -1, { -1, -1 }, 2.2, 0.9 }, // Waluigi
    // The genie of the old Magic Lamp. He is one piece there: genie_form() gives his pieces these numbers. He has no legs.
    { 19, 500, 1, { 2, 3 }, { 4, 5 }, { -1, -1 }, { -1, -1 }, { -1, -1 }, -1, -1, { -1, -1 }, 2.3, 1.22 },
};
constexpr int kGenie = 8;
// Mario Party 2 has the same models in the same places, only with other clothes: hats are a part of the heads, and so on
constexpr uint32_t kClothes[N64_LOOK_NUM - N64_LOOK_PIRATE] = { 215, 213, 219, 221, 217 };
constexpr int kDressed = 6; // the first ones
constexpr double kGenieSize = 1.15; // next to the character whose skeleton he has
constexpr double kGenieHead = 1.2; // the skeletons have short necks, and a body as wide as his is lower
constexpr double kGenieHip = 18, kGenieTip = -195; // where his body becomes a tail, and where that ends

double length(const Vec3 &v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
Vec3 minus(const Vec3 &a, const Vec3 &b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
double smooth(double lo, double hi, double v)
{
    v = std::clamp((v - lo) / (hi - lo), 0.0, 1.0);
    return v * v * (3 - 2 * v);
}

// Turns a into b, both of length 1
Mat turn(const Vec3 &a, const Vec3 &b)
{
    const Vec3 v = { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    const double c = a.x * b.x + a.y * b.y + a.z * b.z, k = 1 / (1 + std::max(c, -0.999));
    return { { { v.x * v.x * k + c, v.x * v.y * k - v.z, v.x * v.z * k + v.y, 0 }, { v.y * v.x * k + v.z, v.y * v.y * k + c, v.y * v.z * k - v.x, 0 },
        { v.z * v.x * k - v.y, v.z * v.y * k + v.x, v.z * v.z * k + c, 0 } } };
}

// ---- The genie: his arms are crossed and belong to the same piece as everything else. For the pictures that is right.
// For a player they go, and he gets arms that can move, of as few faces as the others have.

struct GenieForm {
    const Form &from;
    Form &to;

    int vertex(const Vec3 &p, const Vec3 &n)
    {
        const double l = std::max(length(n), 1e-6);
        to.vertices.push_back({ { (float)p.x, (float)p.y, (float)p.z }, { (float)(n.x / l), (float)(n.y / l), (float)(n.z / l) } });
        return (int)to.vertices.size() - 1;
    }
    int color(const std::array<int, 3> &c)
    {
        to.colors.push_back({ (uint8_t)c[0], (uint8_t)c[1], (uint8_t)c[2] });
        return (int)to.colors.size() - 1;
    }
    void add(std::initializer_list<int> v, int material)
    {
        Form::Face f;
        for (int i : v) f.corner[f.count++] = { i, material, 0, 0 };
        f.material = material;
        to.faces.push_back(f);
    }
    // Rings around a line that goes down from at. With no radius at an end it is closed there.
    struct Ring { double down, radius; int material; }; // the color from here to the next one
    void tube(const Vec3 &at, const std::vector<Ring> &rings, int corners, double flat = 1)
    {
        std::vector<int> before;
        for (size_t r = 0; r < rings.size(); r++) {
            const Ring &a = rings[r > 0 ? r - 1 : r], &b = rings[r + 1 < rings.size() ? r + 1 : r];
            const double slope = (b.radius - a.radius) / std::max(b.down - a.down, 1.0);
            std::vector<int> ring;
            for (int i = 0; i < corners; i++) {
                const double w = 2 * 3.14159265 * (i + 0.5) / corners, x = std::cos(w), z = std::sin(w);
                ring.push_back(vertex({ at.x + rings[r].radius * x, at.y - rings[r].down, at.z + rings[r].radius * flat * z }, { x, slope, z / flat }));
            }
            for (int i = 0; i < corners && r > 0; i++) {
                const int j = (i + 1) % corners, m = rings[r - 1].material;
                if (rings[r - 1].radius < 0.5) add({ before[i], ring[j], ring[i] }, m);
                else if (rings[r].radius < 0.5) add({ before[i], before[j], ring[i] }, m);
                else add({ before[i], before[j], ring[j], ring[i] }, m);
            }
            before = ring;
        }
    }
    // The color in the middle of a face
    std::array<int, 3> sample(const Form::Face &f) const
    {
        if (f.picture < 0) {
            return f.material >= 0 ? std::array<int, 3> { from.colors[f.material][0], from.colors[f.material][1], from.colors[f.material][2] } : std::array<int, 3> {};
        }
        const Form::Image &im = from.images[f.picture];
        double u = 0, v = 0;
        for (int k = 0; k < f.count; k++) {
            u += f.corner[k].u / f.count;
            v += f.corner[k].v / f.count;
        }
        const int x = std::clamp((int)(u * im.width), 0, im.width - 1), y = std::clamp((int)(v * im.height), 0, im.height - 1);
        const uint8_t *q = &im.rgba[4 * ((size_t)y * im.width + x)];
        return { q[0], q[1], q[2] };
    }

    bool build(bool crossed)
    {
        to = {};
        to.vertices = from.vertices;
        to.colors = from.colors;
        to.images = from.images;
        std::vector<Form::Face> head, body, band;
        std::array<int, 3> skin = {}, yellow = {}, red = {};
        for (const Form::Node &n : from.nodes) {
            for (int f = 0; f < n.faces; f++) {
                const Form::Face &face = from.faces[n.firstFace + f];
                if (!face.count) continue;
                double low = 1e9, wide = 0, middle = 0, front = -1e9;
                for (int k = 0; k < face.count; k++) {
                    const float *p = from.vertices[face.corner[k].vertex].p;
                    low = std::min<double>(low, p[1]);
                    wide = std::max<double>(wide, std::fabs(p[0]));
                    middle += p[1] / face.count;
                    front = std::max<double>(front, p[2]);
                }
                const auto c = sample(face);
                const bool isSkin = c[0] > 180 && c[1] > 100 && c[1] < 190 && c[2] < 150;
                const bool isBand = n.faces < 100 && !n.group;
                if (isBand) {
                    if (c[1] > 150 && c[2] < 90) yellow = c;
                    if (c[1] < 100) red = c;
                }
                if (middle > 112 || low > 105) head.push_back(face);
                else if (isBand) band.push_back(face);
                else if (isSkin && !(wide < 62 && middle > 78 && front < 135)) {
                    if (middle < 60) skin = c;
                    if (crossed) body.push_back(face);
                }
                else body.push_back(face);
            }
        }
        if (head.size() < 40 || body.size() < 80 || band.empty()) return false;
        const auto group = [&](int id, std::vector<int> children, const Vec3 &at) {
            Form::Node n;
            n.id = id;
            n.group = true;
            n.children = std::move(children);
            n.place[0] = (float)at.x; n.place[1] = (float)at.y; n.place[2] = (float)at.z;
            n.place[6] = n.place[7] = n.place[8] = 1;
            to.nodes.push_back(n);
            return (int)to.nodes.size() - 1;
        };
        const auto piece = [&](size_t first) {
            Form::Node n;
            n.id = 100 + (int)to.nodes.size();
            n.firstFace = (int)first;
            n.faces = (int)(to.faces.size() - first);
            n.place[6] = n.place[7] = n.place[8] = 1;
            to.nodes.push_back(n);
            return (int)to.nodes.size() - 1;
        };
        const Vec3 neck = { 0, 116, 34 };
        group(0, {}, { 0, 0, 0 });
        size_t first = to.faces.size();
        for (auto f : body) {
            for (int k = 0; k < f.count && !crossed; k++) { // the front of his vest lay on his arms
                const Form::Vertex v = from.vertices[f.corner[k].vertex];
                if (v.p[1] > 60 && v.p[2] > 112) f.corner[k].vertex = vertex({ v.p[0], v.p[1], 112 }, { v.n[0], v.n[1], v.n[2] });
            }
            to.faces.push_back(f);
        }
        if (crossed) {
            for (const auto &f : band) to.faces.push_back(f);
        }
        const int tan = color(skin), gold = color(yellow), rim = color(red);
        if (!crossed) { // what was behind the arms
            tube({ 0, 108, 66 }, { { 0, 0, tan }, { 4, 56, tan }, { 34, 80, tan }, { 62, 86, tan }, { 92, 80, tan }, { 98, 0, tan } }, 10, 0.52);
        }
        std::vector<int> all { piece(first) };
        first = to.faces.size();
        for (auto f : head) { // where the joint is becomes the middle
            for (int k = 0; k < f.count; k++) {
                const Form::Vertex v = from.vertices[f.corner[k].vertex];
                f.corner[k].vertex = vertex({ v.p[0] - neck.x, v.p[1] - neck.y, v.p[2] - neck.z }, { v.n[0], v.n[1], v.n[2] });
            }
            to.faces.push_back(f);
        }
        const int face = piece(first);
        all.push_back(group(1, { face }, neck));
        for (int s = 0; s < 2 && !crossed; s++) {
            const double side = s ? 1 : -1;
            first = to.faces.size();
            tube({ 0, 0, 0 }, { { -78, 0, tan }, { -70, 24, tan }, { -14, 39, tan }, { 34, 40, tan }, { 78, 31, tan }, { 104, 28, tan }, { 112, 0, tan } }, 7);
            const int upper = piece(first);
            first = to.faces.size();
            if (s == 0) { // one of them with the band
                tube({ 0, 0, 0 }, { { -16, 0, tan }, { -10, 24, tan }, { 14, 32, tan }, { 58, 24, rim }, { 58, 29, rim }, { 63, 29, gold }, { 77, 28, rim }, { 82, 28, rim }, { 82, 20, tan },
                    { 86, 22, tan }, { 104, 30, tan }, { 124, 25, tan }, { 134, 0, tan } }, 7);
            }
            else {
                tube({ 0, 0, 0 }, { { -16, 0, tan }, { -10, 24, tan }, { 14, 32, tan }, { 58, 24, tan }, { 82, 20, tan }, { 104, 30, tan }, { 124, 25, tan }, { 134, 0, tan } }, 7);
            }
            const int lower = piece(first);
            const int elbow = group(4 + s, { lower }, { 0, -100, 0 });
            all.push_back(group(2 + s, { upper, elbow }, { side * 92, 78, 34 }));
        }
        to.nodes[0].children = all;
        return true;
    }
};

// A character's old model, in pieces
bool look_form(const Rom &rom, int charNo, int look, bool pose, Form &form)
{
    if (rom.game() != skin_game(look) || charNo < 0 || charNo > kGenie || !skin_has(charNo, look)) return false;
    if (!form.load(rom.file(kLooks[charNo].directory, look >= N64_LOOK_PIRATE ? kClothes[look - N64_LOOK_PIRATE] : kLooks[charNo].file))) return false;
    if (charNo == kGenie) {
        Form pieces;
        if (!GenieForm { form, pieces }.build(pose)) return false;
        form = std::move(pieces);
    }
    return true;
}

struct Bones {
    int hip, body, head, arm1[2], arm2[2], hand[2], leg1[2], leg2[2], shoe[2], tail, skirt[3], tie[2];
    bool ok = false;

    explicit Bones(const Model &c)
    {
        hip = c.find({ "ske_hip", "ske_body" });
        body = c.find({ "ske_body", "ske_body1" });
        head = c.find({ "ske_head" });
        arm1[0] = c.find({ "ske_r_arm1" }); arm1[1] = c.find({ "ske_l_arm1" });
        arm2[0] = c.find({ "ske_r_arm2" }); arm2[1] = c.find({ "ske_l_arm2" });
        hand[0] = c.find({ "ske_r_hand" }); hand[1] = c.find({ "ske_l_hand" });
        leg1[0] = c.find({ "ske_r_leg1", "ske_r_foot1" }); leg1[1] = c.find({ "ske_l_leg1", "ske_l_foot1" });
        leg2[0] = c.find({ "ske_r_leg2", "ske_r_foot2" }); leg2[1] = c.find({ "ske_l_leg2", "ske_l_foot2" });
        shoe[0] = c.find({ "ske_r_shoe1", "ske_r_reg1" }); shoe[1] = c.find({ "ske_l_shoe1", "ske_l_reg1" });
        ok = true;
        for (int i : { hip, body, head, arm1[0], arm1[1], arm2[0], arm2[1], hand[0], hand[1], leg1[0], leg1[1], leg2[0], leg2[1], shoe[0], shoe[1] }) {
            if (i < 0) ok = false;
        }
        const auto or_else = [](int i, int other) { return i >= 0 ? i : other; };
        tail = or_else(c.find({ "ske_tail1" }), hip);
        skirt[0] = or_else(c.find({ "skirt1" }), hip);
        skirt[1] = or_else(c.find({ "skirt2" }), skirt[0]);
        skirt[2] = or_else(c.find({ "skirt3" }), skirt[1]);
        tie[0] = or_else(c.find({ "ske_tie1" }), body);
        tie[1] = or_else(c.find({ "ske_tie2" }), tie[0]);
    }
};

// The pieces as they stand when nothing is turned
struct Piece {
    Role role = NONE;
    int side = 0;
    Vec3 at, scale;
    int up = -1; // the piece it hangs on
};
struct Pieces {
    const Form &form;
    std::vector<Piece> of; // for every node

    Pieces(const Form &f, const Look &look)
        : form(f)
        , of(f.nodes.size())
    {
        of[0].role = TORSO;
        walk(0, { 0, 0, 0 }, { 1, 1, 1 }, -1, TORSO, 0, look, 0);
    }
    void walk(int i, const Vec3 &at, const Vec3 &scale, int up, Role role, int side, const Look &look, int depth)
    {
        const Form::Node &n = form.nodes[i];
        const auto two = [&](const int (&id)[2], Role r) {
            for (int s = 0; s < 2; s++) {
                if (n.group && n.id == id[s]) {
                    role = r;
                    side = s;
                }
            }
        };
        two(look.arm, ARM);
        two(look.forearm, FOREARM);
        two(look.thigh, THIGH);
        two(look.shin, SHIN);
        two(look.foot, FOOT);
        if (n.group) {
            if (n.id == look.head) role = HEAD;
            if (n.id == look.tail) role = TAIL;
            if (n.id == look.skirt) role = SKIRT;
            if (n.id == look.tie[0]) role = TIE1;
            if (n.id == look.tie[1]) role = TIE2;
        }
        Piece &p = of[i];
        p.role = role;
        p.side = side;
        p.up = up;
        p.at = { at.x + scale.x * n.place[0], at.y + scale.y * n.place[1], at.z + scale.z * n.place[2] };
        p.scale = { scale.x * n.place[6], scale.y * n.place[7], scale.z * n.place[8] };
        if (depth > 16) return;
        for (int c : n.children) walk(c, p.at, p.scale, i, role, side, look, depth + 1);
    }
    // The joint that begins a role
    int joint(Role role, int side = 0) const
    {
        for (size_t i = 0; i < of.size(); i++) {
            if (of[i].role == role && of[i].side == side && form.nodes[i].group && (of[i].up < 0 || of[of[i].up].role != role || of[of[i].up].side != side)) return (int)i;
        }
        return -1;
    }
    // Where its vertices are, before anything is moved
    Vec3 place(int node, int vertex) const
    {
        const Piece &p = of[node];
        const float *v = form.vertices[vertex].p;
        return { p.at.x + p.scale.x * v[0], p.at.y + p.scale.y * v[1], p.at.z + p.scale.z * v[2] };
    }
};

struct Move { // a piece onto its bone
    Vec3 from, to;
    Mat m = identity();
    Vec3 apply(const Vec3 &p) const
    {
        const Vec3 q = hsf::apply(m, minus(p, from), 0);
        return { q.x + to.x, q.y + to.y, q.z + to.z };
    }
};

Vec3 normal(const Mat &m, const Vec3 &n)
{
    const Mat i = inverse(m);
    Vec3 r = { i.m[0][0] * n.x + i.m[1][0] * n.y + i.m[2][0] * n.z, i.m[0][1] * n.x + i.m[1][1] * n.y + i.m[2][1] * n.z,
        i.m[0][2] * n.x + i.m[1][2] * n.y + i.m[2][2] * n.z };
    const double l = length(r);
    return l > 1e-9 && l < 1e9 ? Vec3 { r.x / l, r.y / l, r.z / l } : Vec3 { 0, 1, 0 };
}

// ---- Toad, Boo and Koopa Kid: their pieces as they are, for a skeleton with their proportions (see ../puppet.hpp)

struct OldGuest {
    uint32_t directory, file;
    int head, arm[2], forearm[2], foot[2]; // right side first
    double hip, body; // heights: below the first one he follows his hips, above the second one his chest
};
constexpr OldGuest kOldGuests[3] = {
    { 10, 0, 1, { 5, 3 }, { -1, -1 }, { 4, 2 }, 14, 28 }, // Toad
    { 10, 196, -1, { -1, -1 }, { -1, -1 }, { -1, -1 }, -500, -400 }, // Boo
    { 10, 238, 3, { 5, 4 }, { 7, 10 }, { 2, 1 }, 25, 50 }, // Koopa Kid
};

bool old_puppet(const Rom &mp3, int guest, Puppet &out)
{
    const OldGuest &old = kOldGuests[guest];
    Form form;
    if (mp3.game() != 3 || !form.load(mp3.file(old.directory, old.file))) return false;
    const Look look = { old.directory, old.file, old.head, { old.arm[0], old.arm[1] }, { old.forearm[0], old.forearm[1] }, { -1, -1 }, { -1, -1 }, { old.foot[0], old.foot[1] }, -1, -1,
        { -1, -1 }, 1, 1 };
    const Pieces pieces(form, look);
    out = {};
    std::vector<std::array<int, 4>> materials;
    const auto joint = [&](Role r, int s) {
        const int j = pieces.joint(r, s);
        return j < 0 ? Vec3 {} : pieces.of[(size_t)j].at;
    };
    out.head = joint(HEAD, 0);
    double reach[2] = {}, start[2] = { 1e9, 1e9 }; // how long an arm is; with two pieces, where the second one is
    for (int s = 0; s < 2; s++) {
        const bool two = old.forearm[s] >= 0;
        const double side = s ? 1 : -1;
        out.arm[s] = joint(ARM, s);
        const Vec3 from = two ? joint(FOREARM, s) : out.arm[s];
        for (size_t i = 0; i < form.nodes.size(); i++) {
            const Form::Node &node = form.nodes[i];
            if (node.group || node.faces < 3 || pieces.of[i].role != (two ? FOREARM : ARM) || pieces.of[i].side != s) continue;
            for (int f = 0; f < node.faces; f++) {
                const Form::Face &face = form.faces[(size_t)node.firstFace + f];
                for (int k = 0; k < face.count; k++) {
                    const Vec3 p = pieces.place((int)i, face.corner[k].vertex);
                    reach[s] = std::max(reach[s], two ? std::fabs(p.x) : length(minus(p, from)));
                    start[s] = std::min(start[s], std::fabs(p.x));
                }
            }
        }
        if (two) { // to the side as well
            out.elbow[s] = { side * start[s], out.arm[s].y, out.arm[s].z };
            out.hand[s] = { side * (start[s] + (reach[s] - start[s]) * 0.6), out.arm[s].y, out.arm[s].z };
        }
        else if (old.arm[s] >= 0) { // to the side
            out.elbow[s] = { from.x + side * reach[s] * 0.42, from.y, from.z };
            out.hand[s] = { from.x + side * reach[s] * 0.72, from.y, from.z };
        }
        else { // Boo's are a part of him
            out.arm[s] = { side * 74, -30, -10 };
            out.elbow[s] = { side * 100, -42, -10 };
            out.hand[s] = { side * 120, -50, -10 };
        }
        const Vec3 foot = joint(FOOT, s);
        out.foot[s] = { foot.x, foot.y * 0.7, foot.z };
    }
    out.middle = pieces.of[0].at.z;
    for (size_t i = 0; i < form.nodes.size(); i++) {
        const Form::Node &node = form.nodes[i];
        if (node.group || node.faces < 3) continue;
        const Piece &piece = pieces.of[i];
        const int s = piece.side * PUPPET_ROLES;
        std::map<int, int> known;
        const auto point = [&](int vertex) {
            const auto it = known.find(vertex);
            if (it != known.end()) return it->second;
            PuppetPoint p;
            p.p = pieces.place((int)i, vertex);
            const float *n = form.vertices[(size_t)vertex].n;
            p.n = { n[0] / piece.scale.x, n[1] / piece.scale.y, n[2] / piece.scale.z };
            const double l = length(p.n);
            if (l > 1e-9) p.n = { p.n.x / l, p.n.y / l, p.n.z / l };
            const auto split = [&](int a, int b, double t) { // from a to b
                p.weight[a] += (float)(1 - t);
                p.weight[b] += (float)t;
            };
            const int side = piece.side;
            switch (piece.role) {
                case HEAD: p.weight[PUPPET_HEAD] = 1; break;
                case FOOT: p.weight[s + PUPPET_FOOT] = 1; break;
                case ARM:
                    if (old.forearm[side] >= 0) p.weight[s + PUPPET_ARM] = 1;
                    else {
                        const double t = std::fabs(p.p.x - out.arm[side].x) / reach[side];
                        if (t < 0.6) split(s + PUPPET_ARM, s + PUPPET_FOREARM, smooth(0.3, 0.55, t));
                        else split(s + PUPPET_FOREARM, s + PUPPET_HAND, smooth(0.65, 0.8, t));
                    }
                    break;
                case FOREARM: split(s + PUPPET_FOREARM, s + PUPPET_HAND, smooth(0.5, 0.7, (std::fabs(p.p.x) - start[side]) / (reach[side] - start[side]))); break;
                default:
                    if (guest == 1) {
                        const int half = p.p.x > 0 ? PUPPET_ROLES : 0;
                        split(PUPPET_BODY, half + PUPPET_ARM, p.p.y < 0 ? smooth(78, 112, std::fabs(p.p.x)) : 0);
                    }
                    else split(PUPPET_HIP, PUPPET_BODY, smooth(old.hip, old.body, p.p.y));
                    break;
            }
            out.points.push_back(p);
            const int at = (int)out.points.size() - 1;
            known.emplace(vertex, at);
            return at;
        };
        for (int f = 0; f < node.faces; f++) {
            const Form::Face &face = form.faces[(size_t)node.firstFace + f];
            if (!face.count) continue;
            std::array<int, 4> m = { 255, 255, 255, face.picture };
            if (face.picture < 0 && face.material >= 0) {
                for (int k = 0; k < 3; k++) m[(size_t)k] = form.colors[(size_t)face.material][(size_t)k];
            }
            auto it = std::find(materials.begin(), materials.end(), m);
            if (it == materials.end()) it = materials.insert(it, m);
            Face q = { (int)(it - materials.begin()), face.count, {} };
            for (int k = 0; k < face.count; k++) {
                Corner &to = q.c[face.count == 4 && k >= 2 ? 5 - k : k]; // here a square is a strip of two triangles
                to.point = point(face.corner[k].vertex);
                to.st = (int)out.st.size();
                out.st.push_back({ face.corner[k].u, face.corner[k].v });
            }
            out.faces.push_back(q);
        }
    }
    out.paint = form_paint(form, materials);
    return !out.faces.empty();
}

} // namespace

int skin_game(int look)
{
    return look == N64_LOOK_MP3 ? 3 : look > N64_LOOK_MP3 && look < N64_LOOK_NUM ? 2 : 0;
}

bool skin_has(int charNo, int look)
{
    return look <= N64_LOOK_MP3 || (look < N64_LOOK_NUM && charNo < kDressed);
}

bool skin_build(const Rom &rom, int charNo, int wanted, const uint8_t *base, size_t baseSize, n64::Bytes &out)
{
    if (charNo > kGenie && charNo <= kGenie + 3) {
        Puppet puppet;
        return wanted == N64_LOOK_MP3 && old_puppet(rom, charNo - kGenie - 1, puppet) && puppet_build(puppet, puppet_plan(charNo - kGenie, true), base, baseSize, out);
    }
    Form form;
    Model c;
    if (!look_form(rom, charNo, wanted, false, form) || !c.load(base, baseSize)) return false;
    const Look &look = kLooks[charNo];
    const bool genie = charNo == kGenie;
    const Bones bone(c);
    const int root = root_joint(c);
    if (!bone.ok || root < 0) return false;
    const Pieces old(form, look);
    const auto joint = [&](Role r, int s = 0) {
        const int j = old.joint(r, s);
        return j < 0 ? Vec3 {} : old.of[j].at;
    };
    for (Role r : { ARM, FOREARM, THIGH, SHIN, FOOT }) {
        if ((old.joint(r, 0) < 0 || old.joint(r, 1) < 0) && (r <= FOREARM || !genie)) return false;
    }
    if (old.joint(HEAD) < 0) return false;

    // How the old one stands: his soles, and how much smaller he is
    double sole = 1e9;
    for (size_t i = 0; i < old.of.size(); i++) {
        if (old.of[i].role != FOOT || form.nodes[i].group) continue;
        for (int f = 0; f < form.nodes[i].faces; f++) {
            const Form::Face &face = form.faces[form.nodes[i].firstFace + f];
            for (int k = 0; k < face.count; k++) sole = std::min(sole, old.place((int)i, face.corner[k].vertex).y);
        }
    }
    if (genie) sole = kGenieTip - 8; // he floats
    const Vec3 oldHead = joint(HEAD), newHead = c.at(bone.head);
    const double size = newHead.y / (oldHead.y - sole);

    Move move[2][12];
    double wrist[2]; // along the arm
    for (int s = 0; s < 2; s++) {
        const double side = s ? 1 : -1;
        const Vec3 down = { 0, -1, 0 };
        const auto limb = [&](Role r, const Vec3 &from, const Vec3 &oldEnd, const Vec3 &to, const Vec3 &newEnd, bool arm) {
            Move &m = move[s][r];
            m.from = from;
            m.to = to;
            Vec3 a = minus(oldEnd, from), b = minus(newEnd, to);
            const double la = std::max(length(a), 0.01), lb = std::max(length(b), 0.01), k = lb / (la * size);
            a = { a.x / la, a.y / la, a.z / la };
            b = { b.x / lb, b.y / lb, b.z / lb };
            Mat t = identity();
            if (arm) { // hanging down with the thumb in front -> to the side with the thumb in front
                t.m[0][0] = t.m[1][1] = t.m[0][1] = t.m[1][0] = 0;
                t.m[0][1] = -side;
                t.m[1][0] = side;
            }
            const Vec3 ta = hsf::apply(t, a, 0);
            t = mul(turn(ta, b), t);
            Mat stretch = identity();
            const double v[3] = { a.x, a.y, a.z };
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) stretch.m[i][j] = size * ((i == j) + (k - 1) * v[i] * v[j]);
            }
            m.m = mul(t, stretch);
        };
        const Vec3 arm1 = c.at(bone.arm1[s]), arm2 = c.at(bone.arm2[s]), hand = c.at(bone.hand[s]);
        limb(ARM, joint(ARM, s), joint(FOREARM, s), arm1, arm2, true);
        // forearm and fist in one piece
        double reach = 0;
        const int elbow = old.joint(FOREARM, s);
        for (size_t i = 0; i < old.of.size(); i++) {
            if (form.nodes[i].group || old.of[i].up != elbow) continue;
            for (int f = 0; f < form.nodes[i].faces; f++) {
                const Form::Face &face = form.faces[form.nodes[i].firstFace + f];
                for (int k = 0; k < face.count; k++) reach = std::max(reach, old.of[elbow].at.y - old.place((int)i, face.corner[k].vertex).y);
            }
        }
        const Vec3 along = minus(hand, arm2), from = old.of[elbow].at;
        limb(FOREARM, from, { from.x + down.x * reach, from.y + down.y * reach, from.z }, arm2,
            { arm2.x + along.x * look.fist, arm2.y + along.y * look.fist, arm2.z + along.z * look.fist }, true);
        wrist[s] = std::fabs(hand.x);

        const Vec3 foot = joint(FOOT, s), shoe = c.at(bone.shoe[s]);
        const Vec3 ankle = { shoe.x, (foot.y - sole) * size, shoe.z };
        limb(THIGH, joint(THIGH, s), joint(SHIN, s), c.at(bone.leg1[s]), c.at(bone.leg2[s]), false);
        limb(SHIN, joint(SHIN, s), foot, c.at(bone.leg2[s]), ankle, false);
        Mat even = identity();
        for (int i = 0; i < 3; i++) even.m[i][i] = size;
        move[s][FOOT] = { foot, ankle, even };
        move[s][HEAD] = { oldHead, newHead, even };
        for (int i = 0; i < 3 && genie; i++) move[s][HEAD].m.m[i][i] *= kGenieHead;
        move[s][TAIL] = { joint(TAIL), c.at(bone.tail), even };
        for (int k = 0; k < 2; k++) move[s][k ? TIE2 : TIE1] = { joint(k ? TIE2 : TIE1), c.at(bone.tie[k]), even };
    }

    // The body between the legs, the shoulders and the neck
    const Vec3 oldRoot = old.of[0].at, waist = c.at(bone.hip);
    const double oldY[3] = { genie ? kGenieHip : joint(THIGH).y, joint(ARM).y, oldHead.y }, hipY = c.at(bone.leg1[0]).y, shoulderY = c.at(bone.arm1[0]).y;
    const double newY[3] = { genie ? hipY + 0.28 * (shoulderY - hipY) : hipY, shoulderY, newHead.y };
    const auto trunk = [&](const Vec3 &p) -> Vec3 {
        double y;
        if (p.y < oldY[0]) y = newY[0] + (p.y - oldY[0]) * (genie ? (newY[0] - 8 * size) / (kGenieHip - kGenieTip) : size); // his tail ends above the floor
        else if (p.y < oldY[1]) y = newY[0] + (p.y - oldY[0]) * (newY[1] - newY[0]) / (oldY[1] - oldY[0]);
        else if (p.y < oldY[2]) y = newY[1] + (p.y - oldY[1]) * (newY[2] - newY[1]) / (oldY[2] - oldY[1]);
        else y = newY[2] + (p.y - oldY[2]) * size;
        return { p.x * size * look.wide, y, (p.z - oldRoot.z) * size + waist.z };
    };

    std::vector<Mesh> mesh(1);
    mesh[0].name = "n64_body";
    const Mat toRoot = inverse(c.world[root]);
    std::vector<std::array<int, 4>> materials;
    for (size_t i = 0; i < form.nodes.size(); i++) {
        const Form::Node &node = form.nodes[i];
        if (node.group || node.faces < 3) continue; // the two faces in his hand only say where things go
        const Piece &piece = old.of[i];
        const int s = piece.side;
        std::map<int, int> known;
        const auto point = [&](int vertex) {
            const auto it = known.find(vertex);
            if (it != known.end()) return it->second;
            const Vec3 p = old.place((int)i, vertex);
            const float *vn = form.vertices[vertex].n;
            const Vec3 n = { vn[0] / piece.scale.x, vn[1] / piece.scale.y, vn[2] / piece.scale.z };
            Vec3 q;
            Mat slope = identity();
            Tie t = tie(bone.body, bone.body, 1);
            switch (piece.role) {
                case TORSO:
                    q = trunk(p);
                    slope.m[0][0] = look.wide;
                    slope.m[1][1] = (newY[2] - newY[0]) / (oldY[2] - oldY[0]) / size;
                    t = tie(bone.body, bone.hip, smooth(newY[0] - 2 * size, newY[0] + 14 * size, q.y));
                    break;
                case SKIRT: {
                    q = { p.x * size, (p.y - sole) * size + 1, (p.z - oldRoot.z) * size + waist.z };
                    const double y1 = c.at(bone.skirt[0]).y, y2 = c.at(bone.skirt[1]).y, y3 = c.at(bone.skirt[2]).y;
                    t = q.y > (y1 + y2) / 2 ? tie(bone.skirt[0], bone.skirt[1], smooth(y2, y1, q.y)) : tie(bone.skirt[1], bone.skirt[2], smooth(y3, y2, q.y));
                    break;
                }
                default: {
                    const Move &m = move[s][piece.role];
                    q = m.apply(p);
                    slope = m.m;
                    switch (piece.role) {
                        case HEAD: t = tie(bone.head, bone.head, 1); break;
                        case TAIL: t = tie(bone.tail, bone.tail, 1); break;
                        case TIE1: t = tie(bone.tie[0], bone.tie[0], 1); break;
                        case TIE2: t = tie(bone.tie[1], bone.tie[1], 1); break;
                        case ARM: t = tie(bone.arm1[s], bone.arm1[s], 1); break;
                        case FOREARM: t = tie(bone.hand[s], bone.arm2[s], smooth(wrist[s] - 5 * size, wrist[s] + 2 * size, std::fabs(q.x))); break;
                        case THIGH: t = tie(bone.leg1[s], bone.leg1[s], 1); break;
                        case SHIN: t = tie(bone.leg2[s], bone.leg2[s], 1); break;
                        case FOOT: t = tie(bone.shoe[s], bone.shoe[s], 1); break;
                        default: break;
                    }
                }
            }
            const int at = (int)mesh[0].points.size();
            mesh[0].points.push_back({ hsf::apply(toRoot, q), hsf::apply(toRoot, normal(slope, n), 0), t });
            known.emplace(vertex, at);
            return at;
        };
        for (int f = 0; f < node.faces; f++) {
            const Form::Face &face = form.faces[node.firstFace + f];
            if (!face.count) continue;
            std::array<int, 4> m = { 255, 255, 255, face.picture };
            if (face.picture < 0 && face.material >= 0) {
                for (int k = 0; k < 3; k++) m[k] = form.colors[face.material][k];
            }
            auto it = std::find(materials.begin(), materials.end(), m);
            if (it == materials.end()) it = materials.insert(it, m);
            Face r = { (int)(it - materials.begin()), face.count, {} };
            for (int k = 0; k < face.count; k++) {
                Corner &to = r.c[face.count == 4 && k >= 2 ? 5 - k : k]; // here a square is a strip of two triangles
                to.point = point(face.corner[k].vertex);
                to.st = (int)mesh[0].st.size();
                mesh[0].st.push_back({ face.corner[k].u, face.corner[k].v });
            }
            mesh[0].faces.push_back(r);
        }
    }
    const n64::Bytes painted = form_paint(form, materials);
    Model g;
    return g.load(painted.data(), painted.size()) && assemble(c, g, root, mesh, genie ? kGenieSize : 0, "n64", out);
}

bool skin_shape(const Rom &rom, int charNo, int wanted, GenieShape &out)
{
    if (charNo > kGenie && charNo <= kGenie + 3) {
        Puppet puppet;
        if (wanted != N64_LOOK_MP3 || !old_puppet(rom, charNo - kGenie - 1, puppet)) return false;
        out = {};
        out.clamp = true;
        return puppet_shape(puppet, charNo == kGenie + 1 ? 40 : charNo == kGenie + 3 ? 58 : 0, out);
    }
    Form form;
    if (!look_form(rom, charNo, wanted, true, form)) return false;
    const Pieces pieces(form, kLooks[charNo]);
    std::vector<Mat> world(form.nodes.size(), identity());
    const auto place = [&](auto &&self, int i, const Mat &up, int depth) -> void {
        uint8_t raw[36];
        for (int k = 0; k < 9; k++) wrf(raw + 4 * k, form.nodes[i].place[k]);
        world[i] = mul(up, transform(raw));
        if (depth > 16) return;
        for (int c : form.nodes[i].children) self(self, c, world[i], depth + 1);
    };
    place(place, 0, identity(), 0);

    const int head = pieces.joint(HEAD);
    Vec3 lo = { 1e9, 1e9, 1e9 }, hi = { -1e9, -1e9, -1e9 };
    out = {};
    out.clamp = true;
    for (const Form::Image &im : form.images) {
        GeniePicture p;
        p.width = im.width;
        p.height = im.height;
        p.rgba = im.rgba;
        for (size_t i = 3; i < p.rgba.size(); i += 4) p.rgba[i] = 255;
        out.pictures.push_back(std::move(p));
    }
    for (size_t i = 0; i < form.nodes.size(); i++) {
        const Form::Node &node = form.nodes[i];
        if (node.group || node.faces < 3) continue;
        for (int f = 0; f < node.faces; f++) {
            const Form::Face &face = form.faces[node.firstFace + f];
            GenieCorner corner[4];
            for (int k = 0; k < face.count; k++) {
                const Form::Vertex &v = form.vertices[face.corner[k].vertex];
                const Vec3 p = hsf::apply(world[i], { v.p[0], v.p[1], v.p[2] }), n = normal(world[i], { v.n[0], v.n[1], v.n[2] });
                corner[k] = { { (float)p.x, (float)p.y, (float)p.z }, { (float)n.x, (float)n.y, (float)n.z }, { face.corner[k].u, face.corner[k].v } };
                if (pieces.of[i].up == head) {
                    lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) };
                    hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) };
                }
            }
            GenieTriangle t = {};
            t.picture = face.picture;
            t.part = pieces.of[i].role == HEAD ? 2 : 0;
            for (int k = 0; k < 3; k++) t.color[k] = face.picture < 0 && face.material >= 0 ? form.colors[face.material][k] : 255;
            for (int k = 2; k < face.count; k++) {
                t.corner[0] = corner[0];
                t.corner[1] = corner[k - 1];
                t.corner[2] = corner[k];
                out.triangles.push_back(t);
            }
        }
    }
    if (out.triangles.empty() || hi.y <= lo.y) return false;
    const float size = (float)(350 / std::max(hi.y - lo.y, (hi.x - lo.x) * 0.9));
    const float x = (float)(lo.x + hi.x) / 2, y = (float)(lo.y + hi.y) / 2, z = (float)(lo.z + hi.z) / 2;
    for (GenieTriangle &t : out.triangles) {
        for (GenieCorner &c : t.corner) {
            c.pos[0] = (c.pos[0] - x) * size;
            c.pos[1] = (c.pos[1] - y) * size + 930;
            c.pos[2] = (c.pos[2] - z) * size;
        }
    }
    return true;
}

} // namespace partyboard::n64
