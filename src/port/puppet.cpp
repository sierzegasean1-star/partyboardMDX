#include "puppet.hpp"

#include "port/genie.h"

#include <algorithm>
#include <functional>

namespace partyboard {

using namespace hsf;

namespace {

double length(const Vec3 &v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
Vec3 operator-(const Vec3 &a, const Vec3 &b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec3 operator+(const Vec3 &a, const Vec3 &b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec3 operator*(const Vec3 &a, double k) { return { a.x * k, a.y * k, a.z * k }; }
Vec3 other(const Vec3 &v, int side) { return side ? v : Vec3 { -v.x, v.y, v.z }; }

// Turns a into b, both of length 1
Mat turn(const Vec3 &a, const Vec3 &b)
{
    const Vec3 v = { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    const double c = a.x * b.x + a.y * b.y + a.z * b.z, k = 1 / (1 + std::max(c, -0.999));
    return { { { v.x * v.x * k + c, v.x * v.y * k - v.z, v.x * v.z * k + v.y, 0 }, { v.y * v.x * k + v.z, v.y * v.y * k + c, v.y * v.z * k - v.x, 0 },
        { v.z * v.x * k - v.y, v.z * v.y * k + v.x, v.z * v.z * k + c, 0 } } };
}

// ---- The joints that matter, on both sides. The others lie between them or behind them.
struct Bones {
    int hip, body, head, arm1[2], arm2[2], hand[2], leg1[2], leg2[2], shoe[2];
    bool ok = true;

    explicit Bones(const Model &c)
    {
        hip = c.find({ "ske_hip", "ske_body" });
        body = c.find({ "ske_body", "ske_body1", "ske_body2" });
        head = c.find({ "ske_head" });
        arm1[0] = c.find({ "ske_r_arm1" }); arm1[1] = c.find({ "ske_l_arm1" });
        arm2[0] = c.find({ "ske_r_arm2" }); arm2[1] = c.find({ "ske_l_arm2" });
        hand[0] = c.find({ "ske_r_hand" }); hand[1] = c.find({ "ske_l_hand" });
        leg1[0] = c.find({ "ske_r_leg1", "ske_r_foot1" }); leg1[1] = c.find({ "ske_l_leg1", "ske_l_foot1" });
        leg2[0] = c.find({ "ske_r_leg2", "ske_r_foot2" }); leg2[1] = c.find({ "ske_l_leg2", "ske_l_foot2" });
        shoe[0] = c.find({ "ske_r_shoe1", "ske_r_reg1" }); shoe[1] = c.find({ "ske_l_shoe1", "ske_l_reg1" });
        for (int i : { hip, body, head, arm1[0], arm1[1], arm2[0], arm2[1], hand[0], hand[1], leg1[0], leg1[1], leg2[0], leg2[1], shoe[0], shoe[1] }) ok &= i >= 0;
    }
};

void put_vec(uint8_t *p, const Vec3 &v)
{
    wrf(p, (float)v.x);
    wrf(p + 4, (float)v.y);
    wrf(p + 8, (float)v.z);
}

// The base with its joints where the plan has them. The animations also say where a joint is next to the one before it,
// which never changes but for the hips. PUPPET_JOINT_ tells them, see src/game/hsfmotion.c.
bool move_joints(const Model &c, const PuppetPlan &plan, Bytes &out)
{
    const Bones bone(c);
    if (!bone.ok) return false;
    std::map<int, std::pair<Vec3, double>> marks; // where they go, and how much farther away things behind them are
    const double arm = plan.size * plan.thick;
    marks[bone.hip] = { { 0, plan.hipY, plan.z }, plan.size };
    marks[bone.body] = { { 0, plan.bodyY, plan.z }, plan.size };
    marks[bone.head] = { plan.headAt, plan.size * plan.head };
    for (int s = 0; s < 2; s++) {
        marks[bone.arm1[s]] = { other(plan.armAt, s), arm };
        marks[bone.arm2[s]] = { other(plan.elbowAt, s), arm };
        marks[bone.hand[s]] = { other(plan.handAt, s), arm };
        marks[bone.leg1[s]] = { other(plan.legAt, s), plan.size };
        marks[bone.leg2[s]] = { other(plan.kneeAt, s), plan.size };
        marks[bone.shoe[s]] = { other(plan.footAt, s), plan.size };
    }
    out.assign(c.b, c.b + c.size);
    std::map<std::string, uint32_t> pose;
    for (uint32_t i = 0; i < c.num[SKELETON]; i++) pose[c.text(rd32(c.entry(SKELETON, i)))] = i;
    const auto isJoint = [&](int i) {
        const uint32_t type = rd32(c.entry(OBJECT, (uint32_t)i) + O_TYPE);
        return type <= 6 || type == 9;
    };
    const auto children = [&](int i) {
        std::vector<int> r;
        const uint8_t *o = c.entry(OBJECT, (uint32_t)i);
        for (uint32_t k = 0, n = rd32(o + O_NCHILD); k < n && rd32(o + O_CHILD) + k < c.num[SYMBOL]; k++) {
            const int j = (int)c.symbol(rd32(o + O_CHILD) + k);
            if (j < (int)c.num[OBJECT] && isJoint(j)) r.push_back(j);
        }
        return r;
    };
    std::function<int(int)> next = [&](int i) -> int { // the first mark from here on
        if (marks.count(i)) return i;
        for (int j : children(i)) {
            const int found = next(j);
            if (found >= 0) return found;
        }
        return -1;
    };
    std::vector<Vec3> now(c.num[OBJECT]);
    std::function<void(int, int, int, int)> place = [&](int i, int up, int mark, int depth) {
        const Vec3 old = c.at(i);
        const int to = next(i);
        Vec3 at = old;
        double beyond = 1;
        if (to == i) {
            at = marks[i].first;
        }
        else if (to >= 0) { // on the way from one mark to the next
            const Vec3 a = mark >= 0 ? c.at(mark) : Vec3 {}, a2 = mark >= 0 ? marks[mark].first : Vec3 {};
            const double all = length(c.at(to) - a), t = all > 0.01 ? std::clamp(length(old - a) / all, 0.0, 1.0) : 1;
            at = a2 + (marks[to].first - a2) * t;
        }
        else {
            int from = mark;
            const uint8_t *o = c.entry(OBJECT, (uint32_t)i);
            if (from < 0 && rd32(o + O_TYPE) == 2 && rd32(o + O_CENVNUM) == 1) { // an item hook only knows its hand by its ties
                const uint8_t *e = c.entry(CENV, rd32(o + O_CENV));
                if (rd32(e + 16) > 0) from = (int)rd32(c.data(CENV) + rd32(e + 4));
                while (from >= 0 && !marks.count(from)) from = (int)rd32(c.entry(OBJECT, (uint32_t)from) + O_PARENT);
            }
            if (from >= 0) {
                beyond = marks[from].second;
                at = marks[from].first + (old - c.at(from)) * beyond;
            }
        }
        now[i] = at;
        Vec3 local = at;
        if (up >= 0) {
            Mat w = c.world[up];
            w.m[0][3] = now[up].x; w.m[1][3] = now[up].y; w.m[2][3] = now[up].z;
            local = apply(inverse(w), at);
        }
        uint8_t *o = &out[c.ofs[OBJECT] + kEntry[OBJECT] * (size_t)i];
        const Vec3 before = { rdf(o + O_BASE), rdf(o + O_BASE + 4), rdf(o + O_BASE + 8) };
        put_vec(o + O_BASE, local);
        put_vec(o + O_CURR, local);
        const auto it = pose.find(c.name((uint32_t)i));
        if (it != pose.end()) put_vec(&out[c.ofs[SKELETON] + kEntry[SKELETON] * (size_t)it->second + 4], local);
        if (rd32(o + O_TYPE) != 2) {
            if (to == bone.hip || to == bone.body || (to >= 0 && mark < 0)) {
                if (length(before) > 20) { // the height of the hips
                    const uint32_t factor = (uint32_t)std::clamp(length(local) / length(before) * 1024, 0.0, 4095.0);
                    wr32(o + O_FLAGS, rd32(o + O_FLAGS) | PUPPET_JOINT_NEAR | factor << 16);
                }
            }
            else if (mark >= 0) wr32(o + O_FLAGS, rd32(o + O_FLAGS) | PUPPET_JOINT_STAY);
        }
        if (depth > 40) return;
        for (int j : children(i)) place(j, i, to == i ? i : mark, depth + 1);
    };
    for (uint32_t i = 0; i < c.num[OBJECT]; i++) {
        if (rd32(c.entry(OBJECT, i) + O_PARENT) == 0xffffffff && isJoint((int)i)) place((int)i, -1, -1, 0);
    }
    return true;
}

// ---- From the old body's joints to the new ones
struct Move {
    Vec3 from, to;
    Mat m = identity();
    Vec3 apply(const Vec3 &p) const { return hsf::apply(m, p - from, 0) + to; }
};

Mat even(double k)
{
    Mat m = identity();
    for (int i = 0; i < 3; i++) m.m[i][i] = k;
    return m;
}

Move limb(const Vec3 &from, const Vec3 &end, const Vec3 &to, const Vec3 &toEnd, double thick, int side)
{
    Vec3 a = end - from, b = toEnd - to;
    const double la = std::max(length(a), 0.01), lb = std::max(length(b), 0.01), k = lb / la / thick;
    a = a * (1 / la);
    b = b * (1 / lb);
    Mat first = identity();
    if (std::fabs(a.y) > std::fabs(a.x) && std::fabs(b.x) > std::fabs(b.y)) { // hanging with the thumb in front -> to the side, still in front
        const double way = side ? 1 : -1;
        first.m[0][0] = first.m[1][1] = 0;
        first.m[0][1] = -way;
        first.m[1][0] = way;
    }
    const Mat t = mul(turn(hsf::apply(first, a, 0), b), first);
    Mat stretch = identity();
    const double v[3] = { a.x, a.y, a.z };
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) stretch.m[i][j] = thick * ((i == j) + (k - 1) * v[i] * v[j]);
    }
    return { from, to, mul(t, stretch) };
}

Vec3 normal(const Mat &m, const Vec3 &n)
{
    const Mat i = inverse(m);
    const Vec3 r = { i.m[0][0] * n.x + i.m[1][0] * n.y + i.m[2][0] * n.z, i.m[0][1] * n.x + i.m[1][1] * n.y + i.m[2][1] * n.z,
        i.m[0][2] * n.x + i.m[1][2] * n.y + i.m[2][2] * n.z };
    const double l = length(r);
    return l > 1e-9 && l < 1e9 ? r * (1 / l) : Vec3 { 0, 1, 0 };
}

struct Moves {
    const Puppet &puppet;
    const PuppetPlan &plan;
    Move head, part[2][PUPPET_ROLES];

    Moves(const Puppet &p, const PuppetPlan &l) : puppet(p), plan(l)
    {
        head = { p.head, l.headAt, even(l.size * l.head) };
        const double thick = l.size * l.thick;
        for (int s = 0; s < 2; s++) {
            part[s][PUPPET_ARM] = limb(p.arm[s], p.elbow[s], other(l.armAt, s), other(l.elbowAt, s), thick, s);
            part[s][PUPPET_FOREARM] = limb(p.elbow[s], p.hand[s], other(l.elbowAt, s), other(l.handAt, s), thick, s);
            Move &hand = part[s][PUPPET_HAND]; // turned like the forearm, but not stretched
            const Vec3 a = p.hand[s] - p.elbow[s], b = other(l.handAt, s) - other(l.elbowAt, s);
            hand = limb(p.hand[s], p.hand[s] + a, other(l.handAt, s), other(l.handAt, s) + b * (length(a) * thick / std::max(length(b), 0.01)), thick, s);
            part[s][PUPPET_FOOT] = { p.foot[s], other(l.footAt, s), even(l.size) };
        }
    }
    Vec3 trunk(const Vec3 &p, Mat &slope) const
    {
        double y = 0, k = plan.size;
        const auto &t = plan.trunk;
        if (p.y <= t[0][0]) y = t[0][1] + (p.y - t[0][0]) * k;
        else if (p.y >= t[3][0]) y = t[3][1] + (p.y - t[3][0]) * k;
        else {
            for (int i = 0; i < 3; i++) {
                if (p.y < t[i][0] || p.y > t[i + 1][0]) continue;
                k = (t[i + 1][1] - t[i][1]) / (t[i + 1][0] - t[i][0]);
                y = t[i][1] + (p.y - t[i][0]) * k;
                break;
            }
        }
        const double w = plan.size * plan.wide;
        slope = identity();
        slope.m[0][0] = slope.m[2][2] = w;
        slope.m[1][1] = k;
        return { p.x * w, y, (p.z - puppet.middle) * w + plan.z };
    }
    void point(const PuppetPoint &in, Vec3 &p, Vec3 &n) const
    {
        p = {};
        Mat all = {};
        for (int r = 0; r < 2 * PUPPET_ROLES; r++) {
            const double w = in.weight[r];
            if (w <= 0) continue;
            const int role = r % PUPPET_ROLES;
            Mat slope;
            Vec3 q;
            if (role == PUPPET_HIP || role == PUPPET_BODY) q = trunk(in.p, slope);
            else {
                const Move &m = role == PUPPET_HEAD ? head : part[r / PUPPET_ROLES][role];
                q = m.apply(in.p);
                slope = m.m;
            }
            p = p + q * w;
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) all.m[i][j] += slope.m[i][j] * w;
            }
        }
        n = normal(all, in.n);
    }
};

Tie ties(const PuppetPoint &p, const std::array<int, 2 * PUPPET_ROLES> &bones)
{
    std::map<int, double> sum;
    for (int r = 0; r < 2 * PUPPET_ROLES; r++) {
        if (p.weight[r] > 0) sum[bones[r]] += p.weight[r];
    }
    std::pair<int, double> a { bones[PUPPET_BODY], 0 }, b { bones[PUPPET_BODY], 0 };
    for (const auto &[bone, w] : sum) {
        if (w > a.second) { b = a; a = { bone, w }; }
        else if (w > b.second) b = { bone, w };
    }
    return a.second + b.second > 0 ? tie(a.first, b.first, a.second / (a.second + b.second)) : tie(a.first, a.first, 1);
}

} // namespace

bool puppet_build(const Puppet &given, const PuppetPlan &plan, const uint8_t *base, size_t baseSize, Bytes &out)
{
    Puppet puppet = given;
    if (plan.tilt != 0) {
        const double c = std::cos(plan.tilt * 3.14159265 / 180), s = std::sin(plan.tilt * 3.14159265 / 180);
        const auto turn = [&](Vec3 &p, double middle) { p = { p.x, p.y * c + (p.z - middle) * s, (p.z - middle) * c - p.y * s + middle }; };
        for (PuppetPoint &p : puppet.points) {
            turn(p.p, puppet.middle);
            turn(p.n, 0);
        }
    }
    Model before, c, g;
    Bytes moved;
    if (!before.load(base, baseSize) || !move_joints(before, plan, moved) || !c.load(moved.data(), moved.size()) || !g.load(puppet.paint.data(), puppet.paint.size())) return false;
    const Bones bone(c);
    const int root = root_joint(c);
    if (!bone.ok || root < 0) return false;
    std::array<int, 2 * PUPPET_ROLES> bones;
    for (int s = 0; s < 2; s++) {
        const int of[PUPPET_ROLES] = { bone.hip, bone.body, bone.head, bone.arm1[s], bone.arm2[s], bone.hand[s], bone.shoe[s] };
        std::copy_n(of, (int)PUPPET_ROLES, &bones[(size_t)s * PUPPET_ROLES]);
    }
    if (plan.leg == 0) bones[PUPPET_BODY] = bones[PUPPET_ROLES + PUPPET_BODY] = bone.hip; // Boo doesn't lean
    const Moves moves(puppet, plan);
    const Mat toRoot = inverse(c.world[root]);
    std::vector<Mesh> mesh(1);
    Mesh &m = mesh[0];
    m.name = "guest_body";
    m.faces = puppet.faces;
    m.st = puppet.st;
    for (const PuppetPoint &p : puppet.points) {
        Vec3 q, n;
        moves.point(p, q, n);
        m.points.push_back({ hsf::apply(toRoot, q), hsf::apply(toRoot, n, 0), ties(p, bones) });
    }
    if (plan.leg > 0) { // tubes from the hips to the feet
        Corner like = { 0, -1 };
        int material = 0;
        double best = 1e18;
        for (const Face &f : puppet.faces) {
            for (int k = 0; k < f.count; k++) {
                const double d = length(puppet.points[(size_t)f.c[k].point].p - plan.legPaint);
                if (d < best) {
                    best = d;
                    like = f.c[k];
                    material = f.mat;
                }
            }
        }
        for (int s = 0; s < 2; s++) {
            const Vec3 at[4] = { other(plan.legAt, s) + Vec3 { 0, plan.leg * 0.4, 0 }, other(plan.legAt, s) * 0.4 + other(plan.kneeAt, s) * 0.6, other(plan.kneeAt, s),
                other(plan.footAt, s) };
            const Tie t[4] = { tie(bone.leg1[s], bone.hip, 0.6), tie(bone.leg1[s], bone.leg2[s], 0.8), tie(bone.leg1[s], bone.leg2[s], 0.4), tie(bone.leg2[s], bone.shoe[s], 0.5) };
            constexpr int kCorners = 7;
            const int first = (int)m.points.size();
            for (int r = 0; r < 4; r++) {
                for (int i = 0; i < kCorners; i++) {
                    const double w = 2 * 3.14159265 * i / kCorners, x = std::cos(w), z = std::sin(w), k = plan.leg * (r == 3 ? 0.9 : 1);
                    m.points.push_back({ hsf::apply(toRoot, at[r] + Vec3 { x * k, 0, z * k }), hsf::apply(toRoot, { x, 0, z }, 0), t[r] });
                }
            }
            for (int r = 0; r < 3; r++) {
                for (int i = 0; i < kCorners; i++) {
                    const int a = first + r * kCorners + i, b = first + r * kCorners + (i + 1) % kCorners;
                    // a square is a strip of two triangles here
                    m.faces.push_back({ material, 4, { { a, like.st }, { b, like.st }, { a + kCorners, like.st }, { b + kCorners, like.st } } });
                }
            }
        }
    }
    return assemble(c, g, root, mesh, 0, "guest", out);
}

bool puppet_head_build(const Puppet &puppet, const uint8_t *base, size_t baseSize, Bytes &out)
{
    Model c, g;
    if (!c.load(base, baseSize) || !g.load(puppet.paint.data(), puppet.paint.size())) return false;
    const int root = root_joint(c), joint = c.find({ "root_head" });
    if (root < 0 || joint < 0) return false;
    const auto grow = [](Vec3 &lo, Vec3 &hi, const Vec3 &p) {
        lo = { std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z) };
        hi = { std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z) };
    };
    Vec3 lo = { 1e9, 1e9, 1e9 }, hi = lo * -1, lo2 = lo, hi2 = hi;
    for (uint32_t i = 0; i < c.num[OBJECT]; i++) {
        const uint8_t *o = c.entry(OBJECT, i);
        if (rd32(o + O_TYPE) != 2) continue;
        const uint8_t *vh = c.entry(VERTEX, rd32(o + O_VERTEX)), *vd = c.data(VERTEX) + rd32(vh + 8);
        const uint32_t n = rd32(vh + 4);
        if (vd + 12 * (size_t)n > c.b + c.size) return false;
        for (uint32_t k = 0; k < n; k++) grow(lo, hi, apply(c.world[i], { rdf(vd + 12 * k), rdf(vd + 12 * k + 4), rdf(vd + 12 * k + 8) }));
    }
    std::vector<int> place(puppet.points.size(), -1);
    std::vector<Mesh> mesh(1);
    Mesh &m = mesh[0];
    m.name = "guest_head";
    m.st = puppet.st;
    const auto headed = [&](int i) {
        const float *w = puppet.points[(size_t)i].weight;
        return w[PUPPET_HEAD] + w[PUPPET_HEAD + PUPPET_ROLES] > 0.5f;
    };
    bool any = false;
    for (size_t i = 0; i < puppet.points.size(); i++) any |= headed((int)i);
    for (size_t i = 0; i < puppet.points.size(); i++) {
        if (headed((int)i) || !any) grow(lo2, hi2, puppet.points[i].p);
    }
    const double k = std::min((hi.x - lo.x) / (hi2.x - lo2.x), (hi.y - lo.y) / (hi2.y - lo2.y)) * 1.02;
    const Mat toRoot = inverse(c.world[root]);
    for (const Face &f : puppet.faces) {
        bool all = true;
        for (int j = 0; j < f.count; j++) all &= !any || headed(f.c[j].point);
        if (!all) continue;
        Face r = f;
        for (int j = 0; j < f.count; j++) {
            int &at = place[(size_t)f.c[j].point];
            if (at < 0) {
                const PuppetPoint &p = puppet.points[(size_t)f.c[j].point];
                const Vec3 q = { (p.p.x - (lo2.x + hi2.x) / 2) * k + (lo.x + hi.x) / 2, (p.p.y - lo2.y) * k + lo.y, (p.p.z - (lo2.z + hi2.z) / 2) * k + (lo.z + hi.z) / 2 };
                at = (int)m.points.size();
                m.points.push_back({ apply(toRoot, q), apply(toRoot, p.n, 0), tie(joint, joint, 1) });
            }
            r.c[j].point = at;
        }
        m.faces.push_back(r);
    }
    return assemble(c, g, root, mesh, 0, "guest", out);
}

bool puppet_shape(const Puppet &puppet, double arms, GenieShape &out)
{
    GenieShape paint;
    if (!genie_paint_read(puppet.paint, paint)) return false;
    out.pictures = std::move(paint.pictures);
    out.triangles.clear();
    // His arms hang: turned down around the shoulder
    std::vector<GenieCorner> corner;
    Vec3 lo = { 1e9, 1e9, 1e9 }, hi = lo * -1;
    std::vector<int> part;
    for (const PuppetPoint &p : puppet.points) {
        Vec3 q = p.p, n = p.n;
        for (int s = 0; s < 2; s++) {
            const float *w = p.weight + s * PUPPET_ROLES;
            const double a = std::clamp<double>(w[PUPPET_ARM] + w[PUPPET_FOREARM] + w[PUPPET_HAND], 0, 1) * arms * (s ? -1 : 1) * 3.14159265 / 180;
            if (a == 0) continue;
            const Vec3 r = q - puppet.arm[s];
            q = puppet.arm[s] + Vec3 { r.x * std::cos(a) - r.y * std::sin(a), r.x * std::sin(a) + r.y * std::cos(a), r.z };
            n = { n.x * std::cos(a) - n.y * std::sin(a), n.x * std::sin(a) + n.y * std::cos(a), n.z };
        }
        const bool head = p.weight[PUPPET_HEAD] + p.weight[PUPPET_HEAD + PUPPET_ROLES] > 0.5f;
        part.push_back(head);
        if (head) {
            lo = { std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z) };
            hi = { std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z) };
        }
        corner.push_back({ { (float)q.x, (float)q.y, (float)q.z }, { (float)n.x, (float)n.y, (float)n.z }, { 0, 0 } });
    }
    if (hi.y <= lo.y) { // a body without a head is one
        std::fill(part.begin(), part.end(), 1);
        for (const GenieCorner &c : corner) {
            lo = { std::min<double>(lo.x, c.pos[0]), std::min<double>(lo.y, c.pos[1]), std::min<double>(lo.z, c.pos[2]) };
            hi = { std::max<double>(hi.x, c.pos[0]), std::max<double>(hi.y, c.pos[1]), std::max<double>(hi.z, c.pos[2]) };
        }
    }
    const double size = 350 / std::max(hi.y - lo.y, (hi.x - lo.x) * 0.9);
    for (const Face &f : puppet.faces) {
        const GenieTriangle &look = paint.triangles[(size_t)std::min<int>(f.mat & 0xfff, (int)paint.triangles.size() - 1)];
        for (int k = 2; k < f.count; k++) {
            GenieTriangle t = look;
            const int at[3] = { k - 2, k - 1, k }; // a square is a strip
            bool head = true;
            for (int j = 0; j < 3; j++) {
                const Corner &c = f.c[at[j]];
                t.corner[j] = corner[(size_t)c.point];
                float *p = t.corner[j].pos;
                p[0] = (float)((p[0] - (lo.x + hi.x) / 2) * size);
                p[1] = (float)((p[1] - (lo.y + hi.y) / 2) * size + 930);
                p[2] = (float)((p[2] - (lo.z + hi.z) / 2) * size);
                if (c.st >= 0 && c.st < (int)puppet.st.size()) {
                    t.corner[j].uv[0] = puppet.st[(size_t)c.st][0];
                    t.corner[j].uv[1] = puppet.st[(size_t)c.st][1];
                }
                head &= part[(size_t)c.point] != 0;
            }
            t.part = head ? 2 : 0;
            out.triangles.push_back(t);
        }
    }
    return !out.triangles.empty();
}

// ---- The hosts' models. Their vertices are tied to joints of their own.

namespace {

struct Host {
    const char *joint;
    PuppetRole role;
    int side; // 0 right, 1 left
};
// Joints that aren't here belong to the one before them
const Host kToad[] = { { "jnt_mdo1", PUPPET_HIP, 0 }, { "jnt_mdo2", PUPPET_BODY, 0 }, { "jnt_mhed", PUPPET_HEAD, 0 }, { "jnt_marmr1", PUPPET_ARM, 0 }, { "jnt_marmr2", PUPPET_FOREARM, 0 },
    { "jnt_mhandr", PUPPET_HAND, 0 }, { "leg_r", PUPPET_FOOT, 0 }, { "jnt_marml1", PUPPET_ARM, 1 }, { "jnt_marml2", PUPPET_FOREARM, 1 }, { "jnt_mhandl", PUPPET_HAND, 1 },
    { "leg_l", PUPPET_FOOT, 1 } };
const Host kBoo[] = { { "skl_root", PUPPET_BODY, 0 }, { "arm_r1", PUPPET_ARM, 0 }, { "arm_r2", PUPPET_FOREARM, 0 }, { "arm_l1", PUPPET_ARM, 1 }, { "arm_l2", PUPPET_FOREARM, 1 } };
const Host kKoopaKid[] = { { "skl_do1", PUPPET_HIP, 0 }, { "skl_do2", PUPPET_BODY, 0 }, { "skl_at", PUPPET_HEAD, 0 }, { "skl_armr1", PUPPET_ARM, 0 }, { "skl_armr2", PUPPET_FOREARM, 0 },
    { "skl_handr", PUPPET_HAND, 0 }, { "skl_footr", PUPPET_FOOT, 0 }, { "skl_arml1", PUPPET_ARM, 1 }, { "skl_arml2", PUPPET_FOREARM, 1 }, { "skl_handl", PUPPET_HAND, 1 },
    { "skl_footl", PUPPET_FOOT, 1 } };

} // namespace

bool puppet_from_disc(int guest, const std::vector<uint8_t> &file, Puppet &out)
{
    const std::vector<Host> hosts = guest == GUEST_TOAD ? std::vector<Host>(std::begin(kToad), std::end(kToad))
        : guest == GUEST_BOO                            ? std::vector<Host>(std::begin(kBoo), std::end(kBoo))
                                                        : std::vector<Host>(std::begin(kKoopaKid), std::end(kKoopaKid));
    out = {};
    out.paint = file;
    Model g;
    if (!g.load(out.paint.data(), out.paint.size()) || !g.num[FACE]) return false;
    std::vector<int> role(g.num[OBJECT], -1);
    for (const Host &h : hosts) {
        const int i = g.find({ h.joint });
        if (i < 0) return false;
        role[(size_t)i] = h.role + h.side * PUPPET_ROLES;
        const Vec3 at = g.at(i);
        if (h.role == PUPPET_HEAD) out.head = at;
        if (h.role == PUPPET_ARM) out.arm[h.side] = at;
        if (h.role == PUPPET_FOREARM) out.elbow[h.side] = at;
        if (h.role == PUPPET_HAND) out.hand[h.side] = at;
        if (h.role == PUPPET_FOOT) out.foot[h.side] = { at.x, 10, at.z };
        if (h.role == PUPPET_BODY) out.middle = at.z;
    }
    if (guest == GUEST_BOO) {
        for (int s = 0; s < 2; s++) out.hand[s] = { out.elbow[s].x * 1.35, out.elbow[s].y, out.elbow[s].z };
    }
    std::function<int(int, int)> of = [&](int i, int depth) -> int {
        if (i < 0 || i >= (int)role.size() || depth > 40) return PUPPET_BODY;
        if (role[(size_t)i] < 0) role[(size_t)i] = of((int)rd32(g.entry(OBJECT, (uint32_t)i) + O_PARENT), depth + 1);
        return role[(size_t)i];
    };
    // The weights come behind all lists of ties
    const uint8_t *lists = g.data(CENV);
    size_t weights = 0;
    for (uint32_t i = 0; i < g.num[CENV]; i++) {
        const uint8_t *e = g.entry(CENV, i);
        weights += 12 * (size_t)rd32(e + 16) + 16 * (size_t)rd32(e + 20) + 16 * (size_t)rd32(e + 24);
    }
    const uint8_t *strips = g.data(FACE) + rd32(g.entry(FACE, g.num[FACE] - 1) + 8) + 48 * (size_t)rd32(g.entry(FACE, g.num[FACE] - 1) + 4);
    const uint8_t *stop = g.b + g.size;
    for (uint32_t oi = 0; oi < g.num[OBJECT]; oi++) {
        const uint8_t *o = g.entry(OBJECT, oi);
        std::string name = g.name(oi);
        if (rd32(o + O_TYPE) != 2 || name.compare(0, 8, "itemhook") == 0) continue;
        const uint8_t *vh = g.entry(VERTEX, rd32(o + O_VERTEX)), *nh = g.entry(NORMAL, rd32(o + O_NORMAL)), *fh = g.entry(FACE, rd32(o + O_FACE));
        const uint8_t *vd = g.data(VERTEX) + rd32(vh + 8), *nd = g.data(NORMAL) + rd32(nh + 8), *fd = g.data(FACE) + rd32(fh + 8), *sd = nullptr;
        const uint32_t vn = rd32(vh + 4), nn = rd32(nh + 4);
        uint32_t stn = 0;
        const int stBase = (int)out.st.size();
        if (vd + 12 * (size_t)vn > stop || nd + 12 * (size_t)nn > stop || fd + 48 * (size_t)rd32(fh + 4) > stop) return false;
        if (rd32(o + O_ST) != 0xffffffff) {
            sd = g.data(ST) + rd32(g.entry(ST, rd32(o + O_ST)) + 8);
            stn = rd32(g.entry(ST, rd32(o + O_ST)) + 4);
            if (sd + 8 * (size_t)stn > stop) return false;
            for (uint32_t i = 0; i < stn; i++) out.st.push_back({ rdf(sd + 8 * i), rdf(sd + 8 * i + 4) });
        }
        std::vector<std::array<float, 2 * PUPPET_ROLES>> ties(vn);
        for (auto &t : ties) t.fill(0);
        const auto add = [&](uint32_t pos, uint32_t num, uint32_t joint, float w) {
            for (uint32_t i = pos; i < pos + num && i < vn; i++) ties[i][(size_t)of((int)joint, 0)] += w;
        };
        for (uint32_t c = 0; c < rd32(o + O_CENVNUM); c++) {
            const uint8_t *e = g.entry(CENV, rd32(o + O_CENV) + c);
            for (uint32_t j = 0; j < rd32(e + 16); j++) {
                const uint8_t *s = lists + rd32(e + 4) + 12 * j;
                add(rd16(s + 4), rd16(s + 6), rd32(s), 1);
            }
            for (uint32_t j = 0; j < rd32(e + 20); j++) {
                const uint8_t *s = lists + rd32(e + 8) + 16 * j;
                for (uint32_t k = 0; k < rd32(s + 8); k++) {
                    const uint8_t *w = lists + weights + rd32(s + 12) + 12 * k;
                    if (w + 12 > stop) return false;
                    add(rd16(w + 4), rd16(w + 6), rd32(s), rdf(w));
                    add(rd16(w + 4), rd16(w + 6), rd32(s + 4), 1 - rdf(w));
                }
            }
            for (uint32_t j = 0; j < rd32(e + 24); j++) {
                const uint8_t *s = lists + rd32(e + 12) + 16 * j;
                for (uint32_t k = 0; k < rd32(s); k++) {
                    const uint8_t *w = lists + weights + rd32(s + 12) + 8 * k;
                    if (w + 8 > stop) return false;
                    add(rd16(s + 4), rd16(s + 6), rd32(w), rdf(w + 4));
                }
            }
        }
        const int own = of((int)oi, 0);
        const Mat &w = g.world[oi], t = inverse(w);
        std::map<std::pair<int, int>, int> known;
        const auto corner = [&](const uint8_t *p) -> Corner {
            int vi = rd16(p), ni = rd16(p + 2), si = (int16_t)rd16(p + 6);
            if (vi >= (int)vn || ni >= (int)nn) vi = ni = 0;
            auto it = known.find({ vi, ni });
            if (it == known.end()) {
                PuppetPoint q;
                q.p = apply(w, { rdf(vd + 12 * vi), rdf(vd + 12 * vi + 4), rdf(vd + 12 * vi + 8) });
                const Vec3 n = { rdf(nd + 12 * ni), rdf(nd + 12 * ni + 4), rdf(nd + 12 * ni + 8) };
                q.n = { t.m[0][0] * n.x + t.m[1][0] * n.y + t.m[2][0] * n.z, t.m[0][1] * n.x + t.m[1][1] * n.y + t.m[2][1] * n.z,
                    t.m[0][2] * n.x + t.m[1][2] * n.y + t.m[2][2] * n.z };
                q.n = q.n * (1 / std::max(length(q.n), 1e-9));
                float sum = 0;
                for (float f : ties[(size_t)vi]) sum += f;
                if (sum > 0.01f) {
                    for (int r = 0; r < 2 * PUPPET_ROLES; r++) q.weight[r] = ties[(size_t)vi][(size_t)r] / sum;
                }
                else q.weight[own] = 1;
                it = known.emplace(std::pair(vi, ni), (int)out.points.size()).first;
                out.points.push_back(q);
            }
            return { it->second, sd && si >= 0 && si < (int)stn ? si + stBase : -1 };
        };
        for (uint32_t i = 0, n = rd32(fh + 4); i < n; i++) {
            const uint8_t *f = fd + 48 * i;
            const int type = rd16(f) & 7, mat = rd16(f + 2);
            if (type == 2 || type == 3) {
                Face r = { mat, type + 1, {} };
                for (int j = 0; j < r.count; j++) r.c[j] = corner(f + 4 + 8 * j);
                out.faces.push_back(r);
            }
            else if (type == 4) {
                const uint32_t more = rd32(f + 28);
                const uint8_t *e = strips + 8 * (size_t)rd32(f + 32);
                if (e + 8 * (size_t)more > stop) return false;
                std::vector<Corner> l = { corner(f + 4), corner(f + 20), corner(f + 12) };
                for (uint32_t j = 0; j < more; j++) l.push_back(corner(e + 8 * j));
                for (size_t j = 0; j + 2 < l.size(); j++) { // the game draws a triangle's corners as 0, 2, 1
                    const Corner a = l[j + (j & 1)], b = l[j + 1 - (j & 1)], d = l[j + 2];
                    out.faces.push_back({ mat, 3, { a, d, b, {} } });
                }
            }
        }
    }
    return !out.faces.empty();
}

const PuppetPlan &puppet_plan(int guest, bool old)
{
    // size, head, thick, wide, heights of the body, hip, body, z, head, arm, elbow, hand, leg, knee, foot, legs, tilt
    static const PuppetPlan kPlans[2][3] = {
        {
            { 1.10, 1.0, 1.35, 1.0, { { { 14, 20 }, { 30, 39 }, { 43.5, 55 }, { 48, 60 } } }, 33, 34, 0, { 0, 60, 0 }, { 14, 55, -2 }, { 25, 55, -2 }, { 37, 55, -2 },
                { 9, 28, 0 }, { 9, 18, 0 }, { 9.3, 10, 0 }, 7.5, { 0, 18, 12 } },
            { 1.04, 1.0, 1.0, 1.0, { { { -45, 25 }, { -10, 61.5 }, { 10, 82.5 }, { 45, 119 } } }, 58, 64, 4, { 0, 84, 4 }, { 42, 72, 4 }, { 58, 72, 4 }, { 74, 72, 4 },
                { 9, 40, 0 }, { 9, 24, 0 }, { 9, 9, 0 }, 0, {}, 22 },
            { 1.08, 1.0, 1.0, 0.98, { { { 0, 2 }, { 23, 32 }, { 55, 63 }, { 58, 66 } } }, 34, 40, -8, { 0, 65, 7 }, { 26, 62, -4 }, { 46, 62, -2 }, { 66, 62, 0 },
                { 20, 28, -4 }, { 21, 18, -3 }, { 22, 9, -4 }, 9, { 23, 18, -10 } },
        },
        {
            { 1.02, 1.0, 1.25, 1.0, { { { 7, 15 }, { 20, 33 }, { 38, 52 }, { 43, 57 } } }, 33, 34, 0, { 0, 57, 1 }, { 15, 50, -1 }, { 27, 50, -1 }, { 38, 50, -1 },
                { 10, 28, 0 }, { 10, 18, 0 }, { 11, 11, 0 }, 7.5, { 0, 12, 8 } },
            { 0.50, 1.0, 1.0, 1.0, { { { -99, 26 }, { -20, 65.5 }, { 20, 85.5 }, { 98, 124.5 } } }, 58, 64, 4, { 0, 88, 4 }, { 36, 68, 4 }, { 48, 64, 4 }, { 60, 60, 4 },
                { 9, 40, 0 }, { 9, 24, 0 }, { 9, 9, 0 }, 0, {}, 10 },
            { 0.86, 1.0, 1.0, 1.0, { { { 0, 2 }, { 35, 34 }, { 74, 66 }, { 80, 71 } } }, 34, 40, -8, { 0, 55, 2 }, { 29, 62, -4 }, { 47, 62, -2 }, { 66, 62, 0 },
                { 20, 26, -5 }, { 21, 17, -4 }, { 22.5, 9, -5 }, 9, { 25, 14, -20 } },
        },
    };
    return kPlans[old][std::clamp(guest - GUEST_TOAD, 0, 2)];
}

} // namespace partyboard
