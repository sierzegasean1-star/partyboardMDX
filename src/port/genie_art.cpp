#include "genie_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace {

uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

struct Color { float r, g, b, a; }; // r, g and b already times a
struct Canvas {
    int w, h;
    std::vector<Color> p;
    Canvas(int w_, int h_) : w(w_), h(h_), p((size_t)w_ * h_, Color { 0, 0, 0, 0 }) {}
    Color &at(int x, int y) { return p[(size_t)y * w + x]; }
    const Color &at(int x, int y) const { return p[(size_t)y * w + x]; }
};
Color rgb(float r, float g, float b, float a = 1) { return { r / 255 * a, g / 255 * a, b / 255 * a, a }; }
Color over(const Color &t, const Color &u) { float k = 1 - t.a; return { t.r + u.r * k, t.g + u.g * k, t.b + u.b * k, t.a + u.a * k }; }
Color fade(const Color &c, float k) { return { c.r * k, c.g * k, c.b * k, c.a * k }; }
Color mix(const Color &a, const Color &b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t }; }
float clamp(float v, float lo = 0, float hi = 1) { return v < lo ? lo : v > hi ? hi : v; }
float smooth(float lo, float hi, float v) { v = clamp((v - lo) / (hi - lo)); return v * v * (3 - 2 * v); }

enum Mood { NORMAL, GLAD, SAD };
struct View {
    Mood mood = NORMAL;
    bool headOnly = false;
    float x = 0, y = 0, size = 1; // the middle of the picture, and how much of him is as high as the picture
    float yaw = 0, pitch = 0, roll = 0;
    bool own = false; // made for this shape
};

struct V3 { float x, y, z; };
V3 turnZ(V3 v, float a) { float s = std::sin(a), c = std::cos(a); return { v.x * c - v.y * s, v.x * s + v.y * c, v.z }; }
V3 turnY(V3 v, float a) { float s = std::sin(a), c = std::cos(a); return { v.x * c + v.z * s, v.y, -v.x * s + v.z * c }; }
V3 turnX(V3 v, float a) { float s = std::sin(a), c = std::cos(a); return { v.x, v.y * c - v.z * s, v.y * s + v.z * c }; }

// The genie on nothing. The canvas has more pixels than the picture will have, which makes his edges smooth.
void draw(const GenieShape &shape, View view, Canvas &out)
{
    if (shape.style.round && !view.headOnly && !view.own) { // all of him is a head
        view.y = 930;
        view.size = 430 * std::max(1.f, (float)out.h / (float)out.w);
    }
    const float deg = 3.14159265f / 180, scale = (float)out.h / view.size;
    std::vector<float> depth(out.p.size(), -1e9f);
    auto pose = [&](const GenieTriangle &t, V3 v, bool direction) {
        if (t.part == 1) { // his arms are stretched out on the disc: let them hang, or clench his fists for joy
            float side = v.x < 0 ? -1.f : 1.f, shoulder = view.mood == GLAD ? -25.f : -72.f, elbow = view.mood == GLAD ? 128.f : 8.f;
            (void)direction;
            float a = std::fabs(v.x), k = smooth(278 - 40, 278 + 40, a), s = smooth(105, 165, a);
            V3 q = { v.x - side * 278, v.y - 676, v.z };
            q = turnZ(q, side * elbow * deg * k);
            v = { q.x + side * 278, q.y + 676, q.z };
            q = { v.x - side * 130, v.y - 664, v.z };
            q = turnZ(q, side * shoulder * deg * s);
            v = { q.x + side * 130, q.y + 664, q.z + (view.mood == GLAD ? 90 * k : 0) };
        }
        return v;
    };
    auto aim = [&](V3 v) {
        v = { v.x, v.y - 800, v.z };
        v = turnX(turnY(turnZ(v, view.roll * deg), view.yaw * deg), view.pitch * deg);
        v.y += 800;
        return v;
    };
    const V3 light = { -0.42f, 0.62f, 0.66f };
    for (const GenieTriangle &t : shape.triangles) {
        if (view.headOnly && t.part < 2) continue;
        V3 p[3], n[3];
        for (int i = 0; i < 3; i++) {
            const GenieCorner &c = t.corner[i];
            V3 v = { c.pos[0], c.pos[1], c.pos[2] }, m = { c.normal[0], c.normal[1], c.normal[2] };
            V3 a = aim(pose(t, v, false)), b = aim(pose(t, { v.x + m.x, v.y + m.y, v.z + m.z }, true));
            n[i] = { b.x - a.x, b.y - a.y, b.z - a.z };
            float away = 1 - (a.z - 100) / 5200; // a little perspective
            p[i] = { out.w * 0.5f + (a.x - view.x) * scale / away, out.h * 0.5f - (a.y - view.y) * scale / away, a.z };
        }
        float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
        if (std::fabs(area) < 1e-6f) continue;
        int x0 = std::max(0, (int)std::floor(std::min({ p[0].x, p[1].x, p[2].x }))), x1 = std::min(out.w - 1, (int)std::ceil(std::max({ p[0].x, p[1].x, p[2].x })));
        int y0 = std::max(0, (int)std::floor(std::min({ p[0].y, p[1].y, p[2].y }))), y1 = std::min(out.h - 1, (int)std::ceil(std::max({ p[0].y, p[1].y, p[2].y })));
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                float b = ((px - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (py - p[0].y)) / area;
                float c = ((p[1].x - p[0].x) * (py - p[0].y) - (px - p[0].x) * (p[1].y - p[0].y)) / area;
                float a = 1 - b - c;
                if (a < -1e-4f || b < -1e-4f || c < -1e-4f) continue;
                float z = a * p[0].z + b * p[1].z + c * p[2].z;
                float &best = depth[(size_t)y * out.w + x];
                if (z <= best) continue;
                float col[3] = { t.color[0] / 255.f, t.color[1] / 255.f, t.color[2] / 255.f };
                if (t.picture >= 0) {
                    const GeniePicture &g = shape.pictures[(size_t)t.picture];
                    float u = a * t.corner[0].uv[0] + b * t.corner[1].uv[0] + c * t.corner[2].uv[0], v = a * t.corner[0].uv[1] + b * t.corner[1].uv[1] + c * t.corner[2].uv[1];
                    if (shape.clamp) {
                        u = clamp(u, 0, 0.9999f);
                        v = clamp(v, 0, 0.9999f);
                    }
                    int tx = std::min(g.width - 1, (int)((u - std::floor(u)) * g.width)), ty = std::min(g.height - 1, (int)((v - std::floor(v)) * g.height));
                    const uint8_t *q = &g.rgba[4 * ((size_t)ty * g.width + tx)];
                    if (q[3] < 100) continue;
                    for (int i = 0; i < 3; i++) col[i] = q[i] / 255.f;
                }
                best = z;
                V3 m = { a * n[0].x + b * n[1].x + c * n[2].x, a * n[0].y + b * n[1].y + c * n[2].y, a * n[0].z + b * n[1].z + c * n[2].z };
                float l = std::sqrt(m.x * m.x + m.y * m.y + m.z * m.z);
                l = l > 1e-6f ? 1 / l : 0;
                m = { m.x * l, m.y * l, m.z * l };
                if (m.z < 0) m = { -m.x, -m.y, -m.z };
                float lit = 0.62f + 0.55f * std::max(0.f, m.x * light.x + m.y * light.y + m.z * light.z);
                float shine = t.part == 3 ? 0.55f * std::pow(std::max(0.f, 2 * m.z * (m.x * light.x + m.y * light.y + m.z * light.z) - light.z), 14.f) : 0;
                out.at(x, y) = { clamp(col[0] * lit + shine), clamp(col[1] * lit + shine), clamp(col[2] * lit + shine), 1 };
            }
        }
    }
}

constexpr int kFine = 4;

Canvas shrink(const Canvas &in)
{
    Canvas out(in.w / kFine, in.h / kFine);
    for (int y = 0; y < out.h; y++) {
        for (int x = 0; x < out.w; x++) {
            Color s = { 0, 0, 0, 0 };
            for (int j = 0; j < kFine * kFine; j++) {
                const Color &c = in.at(x * kFine + j % kFine, y * kFine + j / kFine);
                s = { s.r + c.r, s.g + c.g, s.b + c.b, s.a + c.a };
            }
            out.at(x, y) = fade(s, 1.f / (kFine * kFine));
        }
    }
    return out;
}

View bust(Mood mood)
{
    View v;
    v.mood = mood;
    v.y = 862;
    v.size = 490;
    v.pitch = -5;
    if (mood == GLAD) {
        v.yaw = 14;
        v.pitch = -6;
        v.roll = -7;
    }
    if (mood == SAD) {
        v.yaw = -28;
        v.pitch = 24;
        v.roll = 6;
        v.y = 838;
    }
    return v;
}

float box(float x, float y, float w, float h, float r) // how far outside a box with round corners
{
    float dx = std::fabs(x - w / 2) - (w / 2 - r), dy = std::fabs(y - h / 2) - (h / 2 - r);
    return std::hypot(std::max(dx, 0.f), std::max(dy, 0.f)) + std::min(std::max(dx, dy), 0.f) - r;
}

Color blue(float x, float y, bool dark)
{
    Color a = dark ? rgb(48, 74, 96) : rgb(104, 176, 182), b = dark ? rgb(20, 26, 52) : rgb(30, 46, 104);
    return mix(a, b, clamp((x + y) / 2));
}

Canvas card(const GenieShape &shape, int w, int h, Mood mood, bool frame, bool dark, bool black = false)
{
    Canvas fine(w * kFine, h * kFine);
    draw(shape, bust(mood), fine);
    const float edge = frame ? std::max(1.6f, w * 0.036f) : 0, r = frame ? w * 0.1f : 0;
    for (int y = 0; y < fine.h; y++) {
        for (int x = 0; x < fine.w; x++) {
            float px = (x + 0.5f) / kFine, py = (y + 0.5f) / kFine;
            Color c = over(fine.at(x, y), black ? rgb(0, 0, 0) : blue(px / w, py / h, dark));
            if (dark) {
                float d = std::min({ px, py, w - px, h - py }) / w;
                c = over(rgb(8, 10, 24, 0.75f * (1 - smooth(0, 0.09f, d))), c);
            }
            if (frame) {
                float d = box(px, py, (float)w, (float)h, r);
                c = d > 0 ? Color { 0, 0, 0, 0 } : d > -edge ? rgb(250, 250, 246) : c;
            }
            fine.at(x, y) = c;
        }
    }
    return shrink(fine);
}

Canvas outline(const Canvas &fine, float border, Color color)
{
    if (border > 0) {
        Canvas edge(fine.w, fine.h);
        const int r = (int)(border * kFine);
        for (int y = 0; y < fine.h; y++) {
            for (int x = 0; x < fine.w; x++) {
                bool nearby = false;
                for (int j = -r; j <= r && !nearby; j += 2) {
                    for (int i = -r; i <= r && !nearby; i += 2) {
                        int a = x + i, b = y + j;
                        nearby = i * i + j * j <= r * r && a >= 0 && b >= 0 && a < fine.w && b < fine.h && fine.at(a, b).a > 0;
                    }
                }
                edge.at(x, y) = over(fine.at(x, y), nearby ? color : Color { 0, 0, 0, 0 });
            }
        }
        return shrink(edge);
    }
    return shrink(fine);
}

View face(int w, int h, float border)
{
    View v;
    v.headOnly = true;
    v.y = 938;
    v.size = 455.f * h / (h - 2 * border) * (float)h / std::min(w, h);
    v.pitch = -4;
    return v;
}

Canvas head(const GenieShape &shape, int w, int h, float border)
{
    Canvas fine(w * kFine, h * kFine);
    draw(shape, face(w, h, border), fine);
    return outline(fine, border, rgb(255, 255, 255));
}

Canvas round(const GenieShape &shape, int size, Mood mood)
{
    Canvas fine(size * kFine, size * kFine);
    View v = bust(mood);
    v.size *= 1.12f;
    draw(shape, v, fine);
    const float k = size / 64.f;
    for (int y = 0; y < fine.h; y++) {
        for (int x = 0; x < fine.w; x++) {
            float px = (x + 0.5f) / kFine / k, py = (y + 0.5f) / kFine / k, d = std::hypot(px - 30.5f, py - 30.5f);
            Color c = over(fine.at(x, y), rgb(12, 12, 12));
            Color gold = mix(rgb(255, 238, 170), rgb(146, 100, 28), clamp((py + px - 14) / 44));
            c = d < 27 ? c : d < 29.4f ? gold : d < 30.2f ? rgb(40, 26, 8) : Color { 0, 0, 0, 0 };
            if (d >= 30.2f && std::hypot(px - 32.6f, py - 32.8f) < 30) c = rgb(0, 0, 0, 0.6f);
            fine.at(x, y) = c;
        }
    }
    return shrink(fine);
}

Canvas oval(const GenieShape &shape, int w, int h)
{
    Canvas fine(w * kFine, h * kFine);
    View v;
    v.y = 770;
    v.size = 840;
    draw(shape, v, fine);
    for (int y = 0; y < fine.h; y++) {
        for (int x = 0; x < fine.w; x++) {
            float px = (x + 0.5f) / kFine / w * 2 - 1, py = (y + 0.5f) / kFine / h * 2 - 1, d = std::hypot(px * 1.04f, py * 1.0f);
            Color c = over(fine.at(x, y), mix(rgb(130, 172, 120), rgb(96, 140, 100), clamp((py + 1) / 2)));
            Color gold = mix(rgb(236, 206, 96), rgb(150, 92, 24), clamp((py + 1) / 2 + 0.2f * px));
            fine.at(x, y) = d < 0.93f ? c : d < 1 ? gold : Color { 0, 0, 0, 0 };
        }
    }
    return shrink(fine);
}

// ---- "GENIE START!" -----------------------------------------------------------------------------------------
float line(float x, float y, float ax, float ay, float bx, float by)
{
    float dx = bx - ax, dy = by - ay, t = clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy));
    // Square ends and corners, like the letters around it
    float len = std::sqrt(dx * dx + dy * dy), u = std::fabs(((x - ax) * dx + (y - ay) * dy) / len - len / 2) - len / 2, v = std::fabs((x - ax) * dy - (y - ay) * dx) / len;
    (void)t;
    return u <= 0 ? v : std::max(v, u) + 0.35f * std::min(v, u);
}

float letter(char c, float x, float y) // in a box from -9 to 9 and -13 to 13
{
    auto path = [&](std::initializer_list<std::pair<float, float>> p) {
        float d = 1e9f;
        for (auto a = p.begin(), b = a + 1; b != p.end(); ++a, ++b) d = std::min(d, line(x, y, a->first, a->second, b->first, b->second));
        return d;
    };
    switch (c) {
        case 'G': return path({ { 8, -9 }, { -2, -11 }, { -8, -3 }, { -7, 7 }, { 0, 11 }, { 8, 9 }, { 8, 1 }, { 2, 1 } });
        case 'E': return std::min(path({ { 7, -11 }, { -6, -11 }, { -6, 11 }, { 8, 11 } }), path({ { -6, 0 }, { 5, 0 } }));
        case 'N': return path({ { -8, 11 }, { -7, -11 }, { 7, 11 }, { 8, -11 } });
        case 'T': return std::min(path({ { -8, -11 }, { 8, -11 } }), path({ { 0, -11 }, { 0, 11 } }));
        case 'O': return path({ { -3, -11 }, { 3, -11 }, { 8, -5 }, { 8, 5 }, { 3, 11 }, { -3, 11 }, { -8, 5 }, { -8, -5 }, { -3, -11 } });
        case 'A': return std::min(path({ { -8, 11 }, { -2, -11 }, { 2, -11 }, { 8, 11 } }), path({ { -5, 4 }, { 5, 4 } }));
        case 'D': return path({ { -7, -11 }, { 1, -11 }, { 8, -4 }, { 8, 4 }, { 1, 11 }, { -7, 11 }, { -7, -11 } });
        case 'B': return path({ { -7, 0 }, { 3, 0 }, { 7, -3 }, { 7, -8 }, { 3, -11 }, { -7, -11 }, { -7, 11 }, { 4, 11 }, { 8, 8 }, { 8, 3 }, { 4, 0 } });
        case 'K': return std::min({ path({ { -7, -11 }, { -7, 11 } }), path({ { 7, -11 }, { -6, 1 } }), path({ { -2, -3 }, { 8, 11 } }) });
        case 'P': return path({ { -7, 11 }, { -7, -11 }, { 3, -11 }, { 8, -7 }, { 8, -2 }, { 3, 2 }, { -7, 2 } });
        case 'M': return path({ { -8, 11 }, { -8, -11 }, { 0, 4 }, { 8, -11 }, { 8, 11 } });
        case '1': return path({ { -4, -7 }, { 1, -11 }, { 1, 11 } });
        case '2': return path({ { -7, -7 }, { -3, -11 }, { 4, -11 }, { 8, -7 }, { 7, -2 }, { -7, 11 }, { 8, 11 } });
        case '3': return std::min(path({ { -7, -11 }, { 4, -11 }, { 8, -7 }, { 7, -2 }, { 3, 0 }, { -2, 0 } }), path({ { 3, 0 }, { 8, 3 }, { 8, 7 }, { 4, 11 }, { -7, 11 } }));
        case '4': return path({ { 5, 11 }, { 5, -11 }, { -8, 5 }, { 9, 5 } });
        case '6': return path({ { 7, -8 }, { 3, -11 }, { -3, -11 }, { -7, -7 }, { -8, 3 }, { -7, 8 }, { -3, 11 }, { 3, 11 }, { 7, 8 }, { 8, 4 }, { 6, 0 }, { 2, -2 }, { -3, -2 }, { -8, 3 } });
        case ' ': return 1e9f;
        default: return path({ { 0, -11 }, { 0, 11 } }); // I
    }
}

float advance(char c) { return c == 'I' ? 15.f : c == ' ' ? 14.f : 23.f; }
float text_width(const char *t)
{
    float w = 0;
    for (; *t; t++) w += advance(*t);
    return w;
}
float text(const char *t, float x, float y)
{
    float d = 1e9f, at = -text_width(t) / 2;
    for (; *t; t++) {
        const float w = advance(*t);
        if (std::fabs(x - at - w / 2) < 30) d = std::min(d, letter(*t, x - at - w / 2, y));
        at += w;
    }
    return d;
}

bool sign(const GenieShape &shape, const std::vector<GeniePicture> &signs, Canvas &out)
{
    // "START!" and the stars are the same in all eight signs: whatever most of them agree on stays
    const int w = 200, h = 200;
    if (signs.size() < 5) return false;
    for (const GeniePicture &s : signs) {
        if (s.width != w || s.height != h) return false;
    }
    Canvas keep(w, h);
    for (int y = 70; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const size_t at = 4 * ((size_t)y * w + x);
            std::vector<int> v[4];
            for (const GeniePicture &s : signs) {
                for (int k = 0; k < 4; k++) v[k].push_back(s.rgba[at + k]);
            }
            int mid[4];
            for (int k = 0; k < 4; k++) {
                std::vector<int> o = v[k];
                std::nth_element(o.begin(), o.begin() + o.size() / 2, o.end());
                mid[k] = o[o.size() / 2];
            }
            int agree = 0;
            for (size_t i = 0; i < signs.size(); i++) {
                int d = 0;
                for (int k = 0; k < 4; k++) d = std::max(d, std::abs(v[k][i] - mid[k]));
                agree += d < 40;
            }
            const float dx = (x - 98.5f) / 71, dy = (y - 100.f) / 46;
            const bool black = mid[0] + mid[1] + mid[2] < 60 && dx * dx + dy * dy < 1; // the shadows overlap
            if (agree >= (int)signs.size() - 2 && !black) keep.at(x, y) = rgb((float)mid[0], (float)mid[1], (float)mid[2], mid[3] / 255.f);
        }
    }
    Canvas fine(w * kFine, h * kFine), shadow(w * kFine, h * kFine);
    View v;
    v.yaw = shape.style.shadow[0];
    v.x = shape.style.shadow[1];
    v.y = shape.style.shadow[2];
    v.size = shape.style.shadow[3];
    v.own = true;
    draw(shape, v, shadow);
    // The name on a bow over it
    const char *kName = shape.style.name;
    const int letters = (int)std::strlen(kName);
    std::vector<std::array<float, 3>> kPlace; // x, y, turned by
    const float all = text_width(kName), squeeze = std::min(1.f, 128 / all), half = std::max(1.f, (all - 23) / 2 * squeeze);
    for (float i = 0, at = 0; i < letters; i++) {
        const float w = advance(kName[(int)i]), x = (at + w / 2 - all / 2) * squeeze, t = x / 54;
        kPlace.push_back({ 95 + x, 27 + 20 * t * t, 30 * x / std::max(half, 54.f) });
        at += w;
    }
    const float *own = shape.style.color;
    for (int y = 0; y < fine.h; y++) {
        for (int x = 0; x < fine.w; x++) {
            const float px = (x + 0.5f) / kFine, py = (y + 0.5f) / kFine;
            const float dx = (px - 98.5f) / 74, dy = (py - 100) / 50, d = std::sqrt(dx * dx + dy * dy);
            Color c = { 0, 0, 0, 0 };
            if (d < 1) {
                c = d > 0.965f ? rgb(255, 236, 170) : mix(rgb(own[0] * 0.78f, own[1] * 0.78f, own[2] * 0.8f), rgb(250, 214, 92), clamp((py - 60) / 80 + (px - 98) / 400));
                if (d <= 0.965f && shadow.at(x, y).a > 0) c = rgb(0, 0, 0);
            }
            else if (d < 1.045f) c = mix(rgb(222, 164, 52), rgb(120, 40, 10), clamp((py - 60) / 80));
            c = over(keep.at(x / kFine, y / kFine), c);
            float nearby = 1e9f;
            for (int i = 0; i < letters; i++) {
                const float a = -kPlace[i][2] * 3.14159265f / 180, lx = px - kPlace[i][0], ly = py - kPlace[i][1];
                nearby = std::min(nearby, letter(kName[i], (lx * std::cos(a) - ly * std::sin(a)) / 0.97f / squeeze, (lx * std::sin(a) + ly * std::cos(a)) / 1.03f) * (0.5f + 0.5f * squeeze));
            }
            Color text = nearby < 3.3f ? rgb(255, 255, 255) : nearby < 4.5f ? rgb(92, 88, 84) : nearby < 7.6f ? mix(rgb(226, 150, 96), rgb(250, 226, 150), clamp((py - 12) / 46)) : nearby < 8.6f ? rgb(64, 48, 16) : Color { 0, 0, 0, 0 };
            fine.at(x, y) = over(text, c);
        }
    }
    out = shrink(fine);
    return true;
}

void hand(GeniePicture &p, const GuestStyle &style, int fromY = 0) // Donkey Kong's brown hand, in his color
{
    for (size_t i = 4 * (size_t)p.width * fromY; i < p.rgba.size(); i += 4) {
        uint8_t *q = &p.rgba[i];
        if (fromY > 0 && q[0] < q[2] + 40) continue; // the bell isn't brown
        const float l = clamp((0.3f * q[0] + 0.59f * q[1] + 0.11f * q[2]) / 150);
        q[0] = (uint8_t)(style.hand[0] * clamp(l * 1.25f));
        q[1] = (uint8_t)(style.hand[1] * clamp(l * 1.2f));
        q[2] = (uint8_t)(style.hand[2] * clamp(l * 1.1f));
    }
}

// One of eight rows of names in the results: yellow letters with a blue shine on black
void name(GeniePicture &p, const char *who, int row)
{
    const float wide = std::min(0.5f, (p.width - 6) / text_width(who));
    const int h = p.height / 8;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < p.width; x++) {
            Color sum = { 0, 0, 0, 0 };
            for (int j = 0; j < 16; j++) {
                const float px = x + (j % 4 + 0.5f) / 4 - p.width / 2.f, py = y + (j / 4 + 0.5f) / 4 - h / 2.f + 1;
                const float nearby = text(who, px / wide, py / 0.66f);
                const Color c = nearby < 2.9f ? rgb(255, 200, 12) : mix(rgb(52, 52, 150), rgb(0, 0, 0), smooth(3, 7, nearby));
                sum = { sum.r + c.r / 16, sum.g + c.g / 16, sum.b + c.b / 16, 1 };
            }
            uint8_t *q = &p.rgba[4 * ((size_t)(row * h + y) * p.width + x)];
            q[0] = (uint8_t)(sum.r * 255); q[1] = (uint8_t)(sum.g * 255); q[2] = (uint8_t)(sum.b * 255); q[3] = 255;
        }
    }
}

GeniePicture bytes(const Canvas &c)
{
    GeniePicture r;
    r.width = c.w;
    r.height = c.h;
    r.rgba.resize((size_t)c.w * c.h * 4);
    for (size_t i = 0; i < c.p.size(); i++) {
        const Color &p = c.p[i];
        const float k = p.a > 0 ? 255 / p.a : 0;
        r.rgba[4 * i] = (uint8_t)clamp(p.r * k + 0.5f, 0, 255);
        r.rgba[4 * i + 1] = (uint8_t)clamp(p.g * k + 0.5f, 0, 255);
        r.rgba[4 * i + 2] = (uint8_t)clamp(p.b * k + 0.5f, 0, 255);
        r.rgba[4 * i + 3] = (uint8_t)clamp(p.a * 255 + 0.5f, 0, 255);
    }
    return r;
}

void paste(Canvas &to, const Canvas &from, int x0, int y0)
{
    for (int y = 0; y < from.h && y + y0 < to.h; y++) {
        for (int x = 0; x < from.w && x + x0 < to.w; x++) to.at(x + x0, y + y0) = from.at(x, y);
    }
}

} // namespace

GeniePicture genie_figure(const GenieShape &shape, const GenieFigure &f, int width, int height)
{
    Canvas fine(width * kFine, height * kFine);
    View v = f.head ? face(width, height, f.border) : bust((Mood)f.mood);
    v.size /= f.size;
    draw(shape, v, fine);
    return bytes(outline(fine, f.border, rgb(f.color[0], f.color[1], f.color[2])));
}

float genie_text(const char *t, float x, float y) { return text(t, x, y); }
float genie_text_width(const char *t) { return text_width(t); }
void genie_hand(GeniePicture &p, const GuestStyle &style, int fromY) { hand(p, style, fromY); }

bool genie_tint(uint8_t *c, const GuestStyle &style)
{
    const int hi = std::max({ c[0], c[1], c[2] }), lo = std::min({ c[0], c[1], c[2] }), d = hi - lo;
    if (d * 12 < hi || d < 6 || c[1] != lo || c[0] < c[1] + d / 12 || c[2] < c[1] + d * 55 / 100) return false; // purple only
    const float most = std::max({ style.color[0], style.color[1], style.color[2] });
    for (int i = 0; i < 3; i++) c[i] = (uint8_t)(lo + d * style.color[i] / most);
    return true;
}

bool genie_art_decode(const std::vector<uint8_t> &f, int bmpNo, GeniePicture &out)
{
    if (f.size() < 20) return false;
    const int count = rd16(&f[4]) & 0x7fff;
    const size_t at = rd32(&f[16]) + 20 * (size_t)bmpNo;
    if (bmpNo >= count || at + 20 > f.size()) return false;
    const uint8_t *b = &f[at];
    const uint32_t pal = rd32(b + 12), data = rd32(b + 16), palNum = rd16(b + 2);
    static const int kKind[16] = { 6, 5, 5, 9, 8, -1, -1, -1, -1, -1, 7, -1, -1, -1, -1, -1 };
    const int kind = kKind[b[1] & 15];
    if (kind < 0 || data >= f.size() || ((kind == 8 || kind == 9) && pal + 2 * (size_t)palNum > f.size())) return false;
    return genie_texture_decode(kind, (int)rd16(b + 4), (int)rd16(b + 6), &f[data], f.size() - data, &f[std::min<size_t>(pal, f.size() - 1)], palNum, true, out);
}

bool genie_art_encode(std::vector<uint8_t> &f, int bmpNo, const GeniePicture &p)
{
    const size_t at = f.size() < 20 ? 0 : rd32(&f[16]) + 20 * (size_t)bmpNo;
    if (at == 0 || bmpNo >= (int)(rd16(&f[4]) & 0x7fff) || at + 20 > f.size() || (int)rd16(&f[at + 4]) != p.width || (int)rd16(&f[at + 6]) != p.height) return false;
    const int w = p.width, h = p.height;
    while (f.size() % 32) f.push_back(0);
    const size_t data = f.size();
    const int bw = (w + 3) / 4, bh = (h + 3) / 4;
    f.resize(data + 64 * (size_t)bw * bh);
    for (int y = 0; y < bh * 4; y++) {
        for (int x = 0; x < bw * 4; x++) {
            const uint8_t *q = &p.rgba[4 * ((size_t)std::min(y, h - 1) * w + std::min(x, w - 1))];
            uint8_t *o = &f[data + 64 * ((size_t)(y / 4) * bw + x / 4)];
            const int i = y % 4 * 4 + x % 4;
            o[2 * i] = q[3]; o[2 * i + 1] = q[0]; o[2 * i + 32] = q[1]; o[2 * i + 33] = q[2];
        }
    }
    uint8_t *b = &f[at];
    b[0] = 32;
    b[1] = (uint8_t)(b[1] & 0xf0); // RGBA8
    wr16(b + 2, 0);
    wr32(b + 8, (uint32_t)(f.size() - data));
    wr32(b + 16, (uint32_t)data);
    return true;
}

bool genie_art_apply(const GenieShape &shape, GenieArt art, int bmpNo, std::vector<uint8_t> &f, const std::vector<std::vector<uint8_t>> &others, int row)
{
    if (f.size() < 20) return false;
    const int count = rd16(&f[4]) & 0x7fff;
    for (int n = bmpNo < 0 ? 0 : bmpNo; n < (bmpNo < 0 ? count : bmpNo + 1); n++) {
        const size_t at = rd32(&f[16]) + 20 * (size_t)n;
        if (n >= count || at + 20 > f.size()) return false;
        const int w = (int)rd16(&f[at + 4]), h = (int)rd16(&f[at + 6]);
        GeniePicture p;
        Canvas c(w, h);
        switch (art) {
            case GENIE_ART_CARD:
                if (w == 2 * h) {
                    paste(c, card(shape, h, h, NORMAL, true, false), 0, 0);
                    paste(c, card(shape, h, h, GLAD, true, false), h, 0);
                }
                else c = card(shape, w, h, NORMAL, true, false);
                break;
            case GENIE_ART_SQUARE: c = card(shape, w, h, NORMAL, false, false); break;
            case GENIE_ART_RESULT: c = card(shape, w, h, NORMAL, false, true); break;
            case GENIE_ART_RESULT_GLAD: c = card(shape, w, h, GLAD, false, true); break;
            case GENIE_ART_RESULT_SAD: c = card(shape, w, h, SAD, false, true); break;
            case GENIE_ART_HEAD: c = head(shape, w, h, 0); break;
            case GENIE_ART_HEAD_BIG: c = head(shape, w, h, 3.2f); break;
            case GENIE_ART_ROUND:
                paste(c, round(shape, w, NORMAL), 0, 0);
                paste(c, round(shape, w, GLAD), 0, w);
                paste(c, round(shape, w, SAD), 0, 2 * w);
                break;
            case GENIE_ART_OVAL: c = oval(shape, w, h); break;
            case GENIE_ART_SIGN: {
                std::vector<GeniePicture> signs;
                for (const auto &o : others) {
                    GeniePicture s;
                    if (genie_art_decode(o, 0, s)) signs.push_back(std::move(s));
                }
                if (!sign(shape, signs, c)) return false;
                break;
            }
            case GENIE_ART_HAND:
                if (others.empty() || !genie_art_decode(others[0], 0, p) || p.width != w || p.height != h) return false;
                hand(p, shape.style);
                break;
            case GENIE_ART_NAME:
                if (!genie_art_decode(f, n, p)) return false;
                name(p, shape.style.name, row);
                break;
            case GENIE_ART_BUST: {
                Canvas him = card(shape, h, h, NORMAL, false, false, true);
                for (Color &q : c.p) q = rgb(0, 0, 0);
                paste(c, him, 3, 0);
                break;
            }
            case GENIE_ART_TINT:
                if (others.empty() || !genie_art_decode(others[0], n, p) || p.width != w || p.height != h) return false;
                for (size_t i = 0; i < p.rgba.size(); i += 4) genie_tint(&p.rgba[i], shape.style);
                break;
            case GENIE_ART_BELL:
                if (others.empty() || !genie_art_decode(others[0], n, p) || p.width != w || p.height != h) return false;
                hand(p, shape.style, h / 2);
                break;
        }
        if (p.rgba.empty()) p = bytes(c);
        genie_art_encode(f, n, p);
    }
    return true;
}
