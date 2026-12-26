#include "genie_props.h"

#include "hsf_picture.h"

#include <algorithm>
#include <cmath>

namespace {

float clamp(float v, float lo = 0, float hi = 1) { return v < lo ? lo : v > hi ? hi : v; }
float smooth(float lo, float hi, float v) { v = clamp((v - lo) / (hi - lo)); return v * v * (3 - 2 * v); }

uint8_t *at(GeniePicture &p, int x, int y) { return &p.rgba[4 * ((size_t)y * p.width + x)]; }
const uint8_t *at(const GeniePicture &p, int x, int y) { return &p.rgba[4 * ((size_t)y * p.width + x)]; }
float light(const uint8_t *c) { return (0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]) / 255; }

void blend(uint8_t *to, const float *color, float a) // keeps how see-through the picture is, unless a covers it
{
    const float old = to[3] / 255.f, sum = a + old * (1 - a);
    for (int i = 0; i < 3 && sum > 0; i++) to[i] = (uint8_t)clamp((color[i] * a + to[i] * old * (1 - a)) / sum + 0.5f, 0, 255);
    to[3] = (uint8_t)clamp(sum * 255 + 0.5f, 0, 255);
}

void paste(GeniePicture &to, const GeniePicture &from, int x0, int y0)
{
    for (int y = std::max(0, -y0); y < from.height && y + y0 < to.height; y++) {
        for (int x = std::max(0, -x0); x < from.width && x + x0 < to.width; x++) {
            const uint8_t *q = at(from, x, y);
            const float c[3] = { (float)q[0], (float)q[1], (float)q[2] };
            blend(at(to, x + x0, y + y0), c, q[3] / 255.f);
        }
    }
}

// Letters with a middle, a width and a height. swap: x and y are exchanged in the picture, because the model mirrors it.
void letters(GeniePicture &p, const char *text, float cx, float cy, float w, float h, float thick, const float *color, bool swap = false)
{
    // w and h are those of one letter, which is all that is needed for a word of five or so; longer ones are narrower
    const float squeeze = std::min(1.f, 105 / genie_text_width(text));
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            float cover = 0;
            for (int j = 0; j < 16; j++) {
                float px = x + (j % 4 + 0.5f) / 4 - cx, py = y + (j / 4 + 0.5f) / 4 - cy;
                if (swap) std::swap(px, py);
                cover += genie_text(text, px / (w / 18) / squeeze, py / (h / 26)) < thick ? 1 / 16.f : 0;
            }
            if (cover > 0) blend(at(p, x, y), color, cover);
        }
    }
}

bool tint_picture(GeniePicture &p, const GuestStyle &style)
{
    bool changed = false;
    for (size_t i = 0; i < p.rgba.size(); i += 4) changed |= genie_tint(&p.rgba[i], style);
    return changed;
}

bool tint(std::vector<uint8_t> &f, const GuestStyle &style, const char *only = "")
{
    for (int i = 0; i < hsf_picture_count(f); i++) {
        GeniePicture p;
        if (hsf_picture_name(f, i).find(only) != std::string::npos && hsf_picture_get(f, i, p) && tint_picture(p, style) && !hsf_picture_set(f, i, p)) return false;
    }
    for (int i = 0; i < hsf_material_count(f); i++) {
        for (int k = 0; k < 3; k++) genie_tint(hsf_material_colors(f, i) + 3 * k, style);
    }
    return true;
}

int find(const std::vector<uint8_t> &f, const char *name)
{
    for (int i = 0; i < hsf_picture_count(f); i++) {
        if (hsf_picture_name(f, i).find(name) != std::string::npos) return i;
    }
    return -1;
}

std::string initial(const GuestStyle &style) { return std::string(style.name, 1); }

void balloon(GeniePicture &p, const GuestStyle &style)
{
    const float k = p.width / 128.f, white[3] = { 255, 255, 255 }, yellow[3] = { 255, 226, 40 }, brown[3] = { 176, 84, 0 };
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            const float d = std::hypot(x + 0.5f - p.width / 2.f, y + 0.5f - p.height / 2.f) / k;
            if (d < 36) blend(at(p, x, y), d < 27 ? white : yellow, clamp((36 - d) * k));
        }
    }
    letters(p, initial(style).c_str(), p.width / 2.f, p.height / 2.f, 27 * k, 33 * k, 4.2f, brown);
}

void clip(const GenieShape &shape, GeniePicture &p)
{
    GenieFigure f;
    f.size = 0.8f;
    f.border = p.width / 40.f;
    f.color[0] = 90; f.color[1] = 52; f.color[2] = 10;
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            uint8_t *q = at(p, x, y);
            const float d = std::hypot(x + 0.5f - p.width / 2.f, y + 0.5f - p.height / 2.f) / p.width;
            const float shade = 1.06f - 0.55f * smooth(0.25f, 0.55f, d) - 0.12f * (float)(x + y) / p.width;
            for (int i = 0; i < 3; i++) q[i] = (uint8_t)clamp((shape.style.color[i] * 0.94f + 36) * shade, 0, 255);
        }
    }
    paste(p, genie_figure(shape, f, p.width, p.height), 0, 0);
}

// What the eight pictures have in common is the paper: the brightest of them at every place, since each one has its ink elsewhere
bool wall_picture(const GenieShape &shape, const std::vector<std::vector<uint8_t>> &others, GeniePicture &p)
{
    const GeniePicture wario = p;
    for (const auto &o : others) {
        GeniePicture q;
        if (!hsf_picture_get(o, 0, q) || q.rgba.size() != p.rgba.size()) return false;
        for (size_t i = 0; i < p.rgba.size(); i += 4) {
            if (light(&q.rgba[i]) > light(&p.rgba[i])) std::copy_n(&q.rgba[i], 4, &p.rgba[i]);
        }
    }
    const float k = p.width / 128.f, cx = 63.5f * k, cy = 50 * k;
    GenieFigure f;
    f.head = false;
    f.size = 0.98f;
    const int w = (int)(80 * k), h = (int)(68 * k), x0 = (int)(cx - w / 2.f), y0 = (int)(14 * k);
    const GeniePicture him = genie_figure(shape, f, w, h);
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            uint8_t *q = at(p, x, y);
            const float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy) / k, l = light(q);
            // The ring and the ribbon are where Wario's picture has them
            float ink = d > 33 || y > 74 * k ? clamp((l - light(at(wario, x, y))) * 3.6f - 0.06f, 0, 0.75f) : 0;
            const float nearby = clamp((41 - d) / 2);
            if (x >= x0 && x < x0 + w && y >= y0 && y < y0 + h) {
                const uint8_t *g = at(him, x - x0, y - y0);
                const float a = g[3] / 255.f * clamp((78 * k - y) / 3 / k);
                ink = ink * (1 - a) + a * clamp(1.05f - 0.95f * light(g), 0.06f, 0.9f);
            }
            const float paper = std::max(nearby, clamp(ink * 5)); // without the color of the others' ink
            for (int i = 0; i < 3; i++) {
                const float c = q[i] + (l * 255 * (i == 0 ? 1.07f : i == 1 ? 0.99f : 0.86f) - q[i]) * paper;
                q[i] = (uint8_t)clamp(c * (1 - ink) + ink * (shape.style.color[i] * 0.42f + 34) * c / 190, 0, 255);
            }
        }
    }
    return true;
}

void faces(const GenieShape &shape, GeniePicture &p)
{
    const int size = p.width / 5;
    for (int i = 0; i < 3; i++) {
        const int cell = 12 + i;
        GenieFigure f;
        f.head = false;
        f.mood = i == 0 ? 0 : i == 1 ? 2 : 1;
        const GeniePicture him = genie_figure(shape, f, size, size);
        for (int y = 0; y < size; y++) {
            for (int x = 0; x < size; x++) {
                const float t = (float)(x + y) / size / 2, back[3] = { 52 - 26 * t, 74 - 38 * t, 98 - 44 * t };
                uint8_t *q = at(p, cell % 5 * size + x, cell / 5 * size + y);
                q[3] = 255;
                const float edge = clamp(std::min({ x, y, size - 1 - x, size - 1 - y }) / 3.f + 0.3f);
                for (int c = 0; c < 3; c++) q[c] = (uint8_t)(back[c] * edge);
            }
        }
        paste(p, him, cell % 5 * size, cell / 5 * size);
    }
}

void cork(const GenieShape &shape, GeniePicture &p)
{
    const float k = p.width / 128.f;
    const int x0 = (int)(70 * k), x1 = (int)(125 * k), y0 = (int)(5 * k), y1 = (int)(58 * k);
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) std::copy_n(at(p, x - (int)(62 * k), y), 4, at(p, x, y));
    }
    GenieFigure f;
    f.border = 3.2f * k;
    for (int i = 0; i < 3; i++) f.color[i] = (uint8_t)(shape.style.color[i] * 0.61f);
    paste(p, genie_figure(shape, f, x1 - x0, y1 - y0), x0, y0);
}

void car(GeniePicture &p, const GuestStyle &style)
{
    const float orange[3] = { 255, 150, 0 };
    const int kx = p.width / 128, ky = p.height / 64;
    for (int y = 2 * ky; y < 27 * ky; y++) {
        for (int x = 42 * kx; x < 60 * kx; x++) std::copy_n(at(p, 62 * kx, y), 4, at(p, x, y));
    }
    letters(p, initial(style).c_str(), 52.f * kx, 14.5f * ky, 9.f * ky, 12.f * kx, 3.6f, orange, true);
}

void plate(GeniePicture &p, const GuestStyle &style)
{
    const float white[3] = { 255, 255, 255 }, k = p.height / 32.f;
    for (int y = 0; y < p.height; y++) {
        for (int x = 1; x < p.width; x++) std::copy_n(at(p, 0, y), 4, at(p, x, y));
    }
    letters(p, style.name, 65 * k, 15.5f * k, 17.5f * k, 21 * k, 3.7f, white);
}

void icon(const GenieShape &shape, GeniePicture &p)
{
    const float k = p.width / 64.f;
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            const float dx = (x + 0.5f) / k - 32, dy = (y + 0.5f) / k - 31, d = std::hypot(dx, dy), a = std::atan2(dx, -dy) / 6.2831853f * 16;
            const float spike = 1 - 2 * std::fabs(a - std::round(a)), ring = 24.5f + 4.5f * std::pow(spike, 6.f);
            const float glow = smooth(16, 24, d) * (1 - smooth(ring - 1, ring + 1.2f, d));
            uint8_t *q = at(p, x, y);
            const float *own = shape.style.color, wash = 0.1f - 0.05f * dy / 32; // nearly white
            const float back[3] = { 255 + (own[0] - 255) * wash, 255 + (own[1] - 255) * wash, 255 + (own[2] - 255) * wash };
            for (int i = 0; i < 3; i++) {
                const float inside = d < 24 ? 255 : back[i];
                q[i] = (uint8_t)clamp(inside + (own[i] * 1.04f + 10 - inside) * glow, 0, 255);
            }
            q[3] = 255;
        }
    }
    GenieFigure f;
    f.head = false;
    f.size = 0.93f;
    f.border = 1.1f * k;
    f.color[0] = f.color[1] = f.color[2] = 10;
    paste(p, genie_figure(shape, f, p.width, p.height), 0, (int)(2 * k));
}

void badge(const GenieShape &shape, GeniePicture &p)
{
    const float k = p.width / 64.f, yellow[3] = { 238, 240, 12 };
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            const float dx = (x + 0.5f) / k - 32, dy = (y + 0.5f) / k - 32;
            if (std::hypot(dx, dy) > 21.5f) continue;
            float a = std::atan2(dx, -dy) / 6.2831853f * 5;
            a = std::fabs(a - std::round(a)) * 6.2831853f / 5; // from the nearest point of the star
            const float r = std::hypot(dx, dy), edge = r * (std::cos(a) + std::sin(a) * 2.6f) - 31; // straight sides
            uint8_t *q = at(p, x, y);
            q[0] = q[1] = q[2] = q[3] = 0;
            blend(q, yellow, clamp(0.5f - edge / 2.6f * k));
        }
    }
    GenieFigure f;
    f.size = 0.94f;
    f.border = 1.2f * k;
    f.color[0] = 6; f.color[1] = 40; f.color[2] = 20;
    const int size = (int)(44 * k);
    GeniePicture him = genie_figure(shape, f, size, size);
    for (size_t i = 0; i < him.rgba.size(); i += 4) {
        uint8_t *q = &him.rgba[i];
        const float l = clamp((light(q) - 0.1f) * 1.25f);
        for (int c = 0; c < 3; c++) {
            const float dark = c == 0 ? 6 : c == 1 ? 44 : 22, middle = c == 0 ? 74 : c == 1 ? 140 : 98;
            q[c] = (uint8_t)clamp(l < 0.6f ? dark + (middle - dark) * l / 0.6f : middle + (245 - middle) * (l - 0.6f) / 0.4f, 0, 255);
        }
    }
    paste(p, him, (int)(10 * k), (int)(9 * k));
}

} // namespace

bool genie_prop_apply(const GenieShape &shape, GenieProp prop, std::vector<uint8_t> &f, const std::vector<std::vector<uint8_t>> &others)
{
    int index = 0;
    switch (prop) {
        case GENIE_PROP_TINT: return tint(f, shape.style);
        case GENIE_PROP_HAND_MODEL:
            for (int i = 0; i < hsf_picture_count(f); i++) {
                GeniePicture p;
                if (hsf_picture_name(f, i).find("c005_hand") == std::string::npos) continue;
                if (!hsf_picture_get(f, i, p)) return false;
                for (size_t j = 0; j < p.rgba.size(); j += 4) {
                    uint8_t *q = &p.rgba[j];
                    const float l = light(q), shade = l < 0.45f ? 0.86f + 0.2f * l : clamp(l * 1.3f); // no fur
                    for (int c = 0; c < 3; c++) q[c] = (uint8_t)(shape.style.hand[c] * shade);
                }
                if (!hsf_picture_set(f, i, p)) return false;
            }
            return true;
        case GENIE_PROP_HEAD_MODEL: return false; // not only pictures
        case GENIE_PROP_CHUTE: return tint(f, shape.style, "_cw");
        case GENIE_PROP_DRAGSTER:
            if (!tint(f, shape.style, "dr02") || !tint(f, shape.style, "dr03")) return false;
            index = find(f, "dr02");
            break;
        case GENIE_PROP_BALLOON:
        case GENIE_PROP_CORK:
            if (!tint(f, shape.style)) return false;
            break;
        case GENIE_PROP_CLIP:
            for (int i = 0; i < hsf_picture_count(f); i++) {
                GeniePicture p;
                if (hsf_picture_name(f, i) != "clip_y" || !hsf_picture_get(f, i, p)) continue;
                const float most = std::max({ shape.style.color[0], shape.style.color[1], shape.style.color[2] });
                for (size_t j = 0; j < p.rgba.size(); j += 4) { // Yoshi's green
                    uint8_t *q = &p.rgba[j];
                    const float hi = q[1], lo = (q[0] + q[2]) / 2.f * 0.55f;
                    for (int c = 0; c < 3; c++) q[c] = (uint8_t)clamp(lo + (hi - lo) * shape.style.color[c] / most, 0, 255);
                }
                if (!hsf_picture_set(f, i, p)) return false;
            }
            index = find(f, "egg");
            break;
        default: break;
    }
    GeniePicture p;
    if (!hsf_picture_get(f, index, p)) return false;
    GenieFigure head;
    switch (prop) {
        case GENIE_PROP_BALLOON: balloon(p, shape.style); break;
        case GENIE_PROP_CLIP: clip(shape, p); break;
        case GENIE_PROP_PICTURE:
            if (!wall_picture(shape, others, p)) return false;
            break;
        case GENIE_PROP_FACES: faces(shape, p); break;
        case GENIE_PROP_CORK: cork(shape, p); break;
        case GENIE_PROP_DRAGSTER: {
            car(p, shape.style);
            GeniePicture name;
            const int at = find(f, "dr03");
            if (!hsf_picture_get(f, at, name)) return false;
            plate(name, shape.style);
            if (!hsf_picture_set(f, at, name)) return false;
            break;
        }
        case GENIE_PROP_ICON: icon(shape, p); break;
        case GENIE_PROP_HAND: genie_hand(p, shape.style); break;
        case GENIE_PROP_BADGE: badge(shape, p); break;
        case GENIE_PROP_HEAD:
            head.border = 3.2f;
            head.size = 0.97f;
            p = genie_figure(shape, head, p.width, p.height);
            break;
        case GENIE_PROP_HEAD_SMALL:
            head.size = 0.72f;
            p = genie_figure(shape, head, p.width, p.height);
            break;
        default: break;
    }
    return hsf_picture_set(f, index, p);
}
