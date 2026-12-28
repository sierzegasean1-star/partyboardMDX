#include "prop.hpp"

#include "../hsf_build.hpp"

#include <algorithm>
#include <functional>

namespace partyboard::n64 {
using namespace hsf;

Bytes form_paint(const Form &form, const std::vector<std::array<int, 4>> &materials, bool repeat)
{
    Bytes head[SECTIONS], data[SECTIONS];
    Bytes &strings = head[STRING];
    strings = { 'n', '6', '4', 0 };
    for (const Form::Image &im : form.images) {
        const int w = (im.width + 3) & ~3, h = (im.height + 3) & ~3;
        while (data[BITMAP].size() % 32) data[BITMAP].push_back(0);
        const size_t at = data[BITMAP].size(), e = head[BITMAP].size();
        data[BITMAP].resize(at + (size_t)w * h * 4);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const uint8_t *q = &im.rgba[4 * ((size_t)std::min(y, im.height - 1) * im.width + std::min(x, im.width - 1))];
                uint8_t *o = &data[BITMAP][at + 64 * ((size_t)(y / 4) * (w / 4) + x / 4)];
                const int i = y % 4 * 4 + x % 4;
                o[2 * i] = q[3]; o[2 * i + 1] = q[0]; o[2 * i + 32] = q[1]; o[2 * i + 33] = q[2];
            }
        }
        head[BITMAP].resize(e + 32);
        uint8_t *b = &head[BITMAP][e];
        b[8] = 6; // RGBA8
        b[9] = 32;
        wr16(b + 10, (uint32_t)w);
        wr16(b + 12, (uint32_t)h);
        wr32(b + 20, 0xFFFFFFFF);
        wr32(b + 28, (uint32_t)at);

        const size_t a = head[ATTRIBUTE].size();
        head[ATTRIBUTE].resize(a + kEntry[ATTRIBUTE]);
        uint8_t *t = &head[ATTRIBUTE][a];
        wr32(t, 0xFFFFFFFF);
        wr32(t + 8, 0x200);
        for (int k : { 3, 8, 9, 10, 11, 14, 15, 22, 23, 24 }) wrf(t + 4 * k, 1);
        wr32(t + 16, 1);
        wr32(t + 4 * 25, repeat);
        wr32(t + 4 * 26, repeat);
        wr32(t + 4 * 27, 1);
        wr32(t + 4 * 28, 0x4F);
        wr32(t + 4 * 30, 1);
        wr32(t + 4 * 32, (uint32_t)(e / 32));
    }
    for (const auto &m : materials) {
        const size_t e = head[MATERIAL].size();
        head[MATERIAL].resize(e + 60);
        uint8_t *q = &head[MATERIAL][e];
        q[10] = 1; // lit
        for (int k = 0; k < 3; k++) {
            q[11 + k] = (uint8_t)(m[k] / 2);
            q[14 + k] = q[17 + k] = (uint8_t)m[k];
        }
        wrf(q + 20, 50);
        if (m[3] < -1) wrf(q + 28, (float)(-1 - m[3]) / 255); // light
        wrf(q + 44, 1);
        wr32(q + 52, m[3] >= 0 ? 1 : 0);
        wr32(q + 56, (uint32_t)(head[SYMBOL].size() / 4));
        if (m[3] >= 0) put32(head[SYMBOL], (uint32_t)m[3]);
    }
    if (head[SYMBOL].empty()) put32(head[SYMBOL], 0);
    Bytes out(176);
    memcpy(out.data(), "HSFV037", 8);
    for (int s = 0; s < SECTIONS; s++) {
        while (out.size() % 32) out.push_back(0);
        wr32(&out[8 + 8 * s], (uint32_t)out.size());
        wr32(&out[12 + 8 * s], kEntry[s] ? (uint32_t)(head[s].size() / kEntry[s]) : 0);
        put(out, head[s]);
        put(out, data[s]);
    }
    return out;
}

namespace {
constexpr double kGateHeight = 400; // of all of them

// A model file with nothing but one joint
Bytes joint_file()
{
    Bytes out(176);
    memcpy(out.data(), "HSFV037", 8);
    for (int s = 0; s < SECTIONS; s++) {
        while (out.size() % 32) out.push_back(0);
        wr32(&out[8 + 8 * s], (uint32_t)out.size());
        if (s == OBJECT) {
            const size_t at = out.size();
            out.resize(at + kEntry[OBJECT]);
            uint8_t *o = &out[at];
            wr32(o + O_PARENT, 0xffffffff);
            for (int k = 0; k < 3; k++) {
                wrf(o + O_BASE + 24 + 4 * k, 1);
                wrf(o + O_CURR + 24 + 4 * k, 1);
            }
            wr32(&out[12 + 8 * s], 1);
        }
        if (s == SYMBOL) put32(out, 0);
        if (s == STRING) put(out, { 'p', 'r', 'o', 'p', 0 });
        if (s == SYMBOL) wr32(&out[12 + 8 * s], 1);
    }
    return out;
}
} // namespace

bool prop_build(const Form &form, const PropLook &look, Bytes &out)
{
    std::vector<Mesh> mesh(1);
    Mesh &m = mesh[0];
    m.name = "prop_body";
    std::vector<std::array<int, 4>> materials;
    bool inDoor = false;
    const bool named = look.doors[0] >= 0;
    // The door that begins with this node: 0, 1, or -1 for none. The joints of a skeleton have no numbers, only what hangs on them.
    const auto door_of = [&](const Form::Node &node) {
        if (look.part == PropLook::WHOLE || !node.group || inDoor) return -1;
        if (!named) return std::fabs(node.place[0]) <= 100 ? -1 : node.place[0] < 0 ? 0 : 1;
        for (int k = 0; k < 2; k++) {
            if (look.doors[(size_t)k] < 0) continue;
            if (node.id == look.doors[(size_t)k]) return k;
            for (int c : node.children) {
                const Form::Node &piece = form.nodes[(size_t)c];
                if (node.id < 0 && !piece.group && piece.id == look.doors[(size_t)k]) return k;
            }
        }
        return -1;
    };
    std::function<void(int, const Mat &, int)> walk = [&](int i, const Mat &up, int depth) {
        if (i < 0 || i >= (int)form.nodes.size() || depth > 16) return;
        const Form::Node &node = form.nodes[(size_t)i];
        const int which = door_of(node);
        const bool door = which >= 0;
        if (door && look.part != (which == 0 ? PropLook::DOOR_LEFT : PropLook::DOOR_RIGHT)) return;
        if (!door && !node.group && !inDoor && look.part > PropLook::FRAME) return;
        uint8_t place[36];
        for (int k = 0; k < 9; k++) wrf(place + 4 * k, door && k != 1 && k < 6 ? 0 : node.place[k]); // shut
        if (door && named) {
            for (int k = 3; k < 6; k++) wrf(place + 4 * k, k == 4 ? look.shut[(size_t)which] : 0);
        }
        Mat at = mul(up, transform(place));
        if (door && named) {
            for (int k = 0; k < 3; k++) at.m[k][3] = 0;
        }
        const Mat t = inverse(at);
        std::map<int, int> known;
        for (int f = 0; !node.group && f < node.faces; f++) {
            const Form::Face &face = form.faces[(size_t)node.firstFace + f];
            if (!face.count) continue;
            std::array<int, 4> color = { 255, 255, 255, face.picture };
            if (face.picture < 0 && face.material >= 0) {
                for (int k = 0; k < 3; k++) color[(size_t)k] = form.colors[(size_t)face.material][(size_t)k];
                const int alpha = form.colors[(size_t)face.material][3];
                color[3] = -1 - (255 - (alpha < 255 ? alpha * 6 / 10 : alpha)); // no picture, and how much shines through: more than on the small old screens
            }
            for (int k = 0; k < 3; k++) color[(size_t)k] = std::clamp((int)((float)color[(size_t)k] * look.tint[(size_t)k]), 0, 255);
            auto it = std::find(materials.begin(), materials.end(), color);
            if (it == materials.end()) it = materials.insert(it, color);
            Face q = { (int)(it - materials.begin()), face.count, {} };
            for (int k = 0; k < face.count; k++) {
                const Form::Corner &from = face.corner[k];
                auto [point, added] = known.emplace(from.vertex, (int)m.points.size());
                if (added) {
                    const Form::Vertex &v = form.vertices[(size_t)from.vertex];
                    const Vec3 n = { v.n[0], v.n[1], v.n[2] };
                    Vec3 turned = { t.m[0][0] * n.x + t.m[1][0] * n.y + t.m[2][0] * n.z, t.m[0][1] * n.x + t.m[1][1] * n.y + t.m[2][1] * n.z,
                        t.m[0][2] * n.x + t.m[1][2] * n.y + t.m[2][2] * n.z };
                    const double l = std::max(std::sqrt(turned.x * turned.x + turned.y * turned.y + turned.z * turned.z), 1e-9);
                    m.points.push_back({ hsf::apply(at, { v.p[0], v.p[1], v.p[2] }), { turned.x / l, turned.y / l, turned.z / l }, { 0, 0, 16 } });
                }
                Corner &to = q.c[face.count == 4 && k >= 2 ? 5 - k : k]; // here a square is a strip of two triangles
                to.point = point->second;
                to.st = (int)m.st.size();
                m.st.push_back({ from.u, from.v });
            }
            m.faces.push_back(q);
        }
        const bool before = inDoor;
        inDoor |= door;
        for (int c : node.children) walk(c, at, depth + 1);
        inDoor = before;
    };
    std::vector<bool> child(form.nodes.size());
    for (const Form::Node &n : form.nodes) {
        for (int c : n.children) child[(size_t)c] = true;
    }
    for (size_t i = 0; i < form.nodes.size(); i++) {
        if (!child[i]) walk((int)i, identity(), 0);
    }
    if (m.faces.empty()) return false;
    Vec3 lo = m.points[0].p, hi = lo;
    for (const Point &p : m.points) {
        lo = { std::min(lo.x, p.p.x), std::min(lo.y, p.p.y), std::min(lo.z, p.p.z) };
        hi = { std::max(hi.x, p.p.x), std::max(hi.y, p.p.y), std::max(hi.z, p.p.z) };
    }
    if (look.part != PropLook::WHOLE) {
        lo = { 0, 0, 0 };
        hi = { 0, kGateHeight, 0 };
    }
    const double k = look.height / (hi.y - lo.y > 0.5 ? hi.y - lo.y : std::max(hi.x - lo.x, 1e-6)), a = look.turn * 3.14159265358979 / 180, c = std::cos(a), s = std::sin(a);
    for (Point &p : m.points) {
        const double x = (p.p.x - (lo.x + hi.x) / 2) * k * look.wide, z = (p.p.z - (lo.z + hi.z) / 2) * k * look.wide;
        p.p = { x * c + z * s, (p.p.y - (look.middle ? (lo.y + hi.y) / 2 : lo.y)) * k, z * c - x * s };
        p.n = { p.n.x * c + p.n.z * s, p.n.y, p.n.z * c - p.n.x * s };
    }
    const Bytes base = joint_file(), painted = form_paint(form, materials, true);
    Model b, g;
    return b.load(base.data(), base.size()) && g.load(painted.data(), painted.size()) && assemble(b, g, 0, mesh, 0, "prop", out);
}

} // namespace partyboard::n64
