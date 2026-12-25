// The ticket for Party Mode in the mode select: the paper is the game's own, read from the player's disc, and the
// picture on it is res/art/ticket-party.png.
#include "ticket.h"

#ifndef TICKET_ALONE // for trying it out without the game
#include "disc_file.h"
#include "genie_art.h"
#include "hsf_picture.h"

#include "port/art.h"

extern "C" {
#include "datadir_enum.h"
}
#endif

#include <algorithm>
#include <cmath>
#include <map>

namespace {

float clamp(float v, float lo = 0, float hi = 1) { return v < lo ? lo : v > hi ? hi : v; }
float smooth(float lo, float hi, float v) { v = clamp((v - lo) / (hi - lo)); return v * v * (3 - 2 * v); }

float hash(int x, int y, int seed)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)seed * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xffff) / 65535;
}
float noise(float x, float y, int seed) // smooth, 0 to 1
{
    const int i = (int)std::floor(x), j = (int)std::floor(y);
    const float u = smooth(0, 1, x - i), v = smooth(0, 1, y - j);
    const float a = hash(i, j, seed), b = hash(i + 1, j, seed), c = hash(i, j + 1, seed), d = hash(i + 1, j + 1, seed);
    return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v;
}
float clouds(float x, float y, int seed)
{
    return 0.5f * noise(x, y, seed) + 0.3f * noise(x * 2.1f, y * 2.1f, seed + 1) + 0.2f * noise(x * 4.3f, y * 4.3f, seed + 2);
}

struct Pixel { float c[3], a; }; // the color already times a
Pixel sample(const GeniePicture &p, float x, float y, float size) // the mean of a square around a place
{
    Pixel r = { { 0, 0, 0 }, 0 };
    const int x0 = (int)std::floor(x - size / 2), x1 = (int)std::ceil(x + size / 2), y0 = (int)std::floor(y - size / 2), y1 = (int)std::ceil(y + size / 2);
    float sum = 0;
    for (int j = y0; j < y1; j++) {
        for (int i = x0; i < x1; i++) {
            const float w = std::max(0.f, std::min(i + 1.f, x + size / 2) - std::max((float)i, x - size / 2)) * std::max(0.f, std::min(j + 1.f, y + size / 2) - std::max((float)j, y - size / 2));
            sum += w;
            if (i < 0 || j < 0 || i >= p.width || j >= p.height) continue;
            const uint8_t *q = &p.rgba[4 * ((size_t)j * p.width + i)];
            for (int k = 0; k < 3; k++) r.c[k] += w * q[k] * q[3] / 255;
            r.a += w * q[3] / 255;
        }
    }
    for (int k = 0; k < 3 && sum > 0; k++) r.c[k] /= sum;
    r.a = sum > 0 ? r.a / sum : 0;
    return r;
}

} // namespace

void ticket_print(GeniePicture &t, const GeniePicture &art, int scale)
{
    const int w = t.width, h = t.height;
    const float cx = 64, cy = 136.8f, rx = 57.6f, ry = 87;
    const float kPaper[3] = { 219, 191, 154 }; // inside the oval
    const float kSize = 95, kLeft = cx - kSize / 2 + 1, kTop = 91; // where the picture goes
    GeniePicture out;
    out.width = w * scale;
    out.height = h * scale;
    out.rgba.resize(4 * (size_t)out.width * out.height);
    const float step = art.width / kSize;
    for (int y = 0; y < out.height; y++) {
        for (int x = 0; x < out.width; x++) {
            const float px = (x + 0.5f) / scale, py = (y + 0.5f) / scale;
            // The ticket itself, larger
            const float fx = clamp(px - 0.5f, 0, w - 1.001f), fy = clamp(py - 0.5f, 0, h - 1.001f);
            const int ix = (int)fx, iy = (int)fy;
            float c[3];
            for (int k = 0; k < 3; k++) {
                auto at = [&](int i, int j) { return (float)t.rgba[4 * ((size_t)(iy + j) * w + ix + i) + k]; };
                const float u = fx - ix, v = fy - iy;
                c[k] = (at(0, 0) * (1 - u) + at(1, 0) * u) * (1 - v) + (at(0, 1) * (1 - u) + at(1, 1) * u) * v;
            }
            const float d = std::hypot((px - cx) / rx, (py - cy) / ry), inside = clamp((1 - d) * rx + 1.4f);
            if (inside > 0) {
                // Paper: clouds, fibers, and the fine lines that all tickets have here
                static const float kLine[5] = { 10, 1, -1, -4, -10 };
                const float row = std::fmod(py, 5.f), low = std::floor(row), part = smooth(0.25f, 0.75f, row - low);
                const float line = kLine[(int)low % 5] * (1 - part) + kLine[((int)low + 1) % 5] * part;
                const float cloud = clouds(px / 26, py / 20, 3) - 0.5f, grain = noise(px * 0.9f, py * 0.9f, 11) - 0.5f + 0.6f * (noise(px * 0.35f, py * 1.3f, 12) - 0.5f);
                float paper[3];
                for (int k = 0; k < 3; k++) paper[k] = kPaper[k] + cloud * (k == 0 ? 26 : k == 1 ? 44 : 62) + line + grain * 9 - 14 * smooth(0.93f, 1, d);
                // The picture: with a pale edge around it, the ink uneven and rubbed off here and there
                const float sx = (px - kLeft) * step, sy = (py - kTop) * step;
                const Pixel ink = sample(art, sx, sy, step / scale);
                float glow = 0;
                for (int i = 0; i < 12; i++) glow += sample(art, sx + std::cos(i * 0.5236f) * step * 2.6f, sy + std::sin(i * 0.5236f) * step * 2.6f, step * 2).a / 12;
                for (int k = 0; k < 3; k++) paper[k] += (246 - k * 9 - paper[k]) * 0.7f * clamp(glow * 1.7f);
                const float worn = clouds(px / 9 + 40, py / 9, 21);
                float cover = ink.a * (0.94f - 0.5f * smooth(0.52f, 0.80f, worn + 0.16f * grain));
                // Two old creases
                const float fold = std::min(std::fabs(px - 66 - 0.05f * (py - 130) - 2 * noise(py / 14, 1, 41)), std::fabs(py - 141 + 0.04f * (px - 64) - 2 * noise(px / 14, 1, 42)));
                const float crease = 1 - smooth(0.2f, 1.1f, fold);
                cover *= 1 - 0.38f * crease;
                for (int k = 0; k < 3; k++) {
                    float p = ink.a > 0 ? ink.c[k] / ink.a : 0;
                    // As ink on this paper: not quite black, warmer, and the lines show through
                    p = (k == 0 ? 40 : k == 1 ? 25 : 14) + p * (k == 0 ? 0.80f : k == 1 ? 0.76f : 0.64f);
                    p = p * (0.86f + 0.14f * paper[k] / kPaper[k]) + line * 0.75f + grain * 13 + cloud * 26;
                    const float printed = paper[k] * (1 - cover) + p * cover - 10 * crease * (px > 66 || py > 141 ? 1.f : -0.6f);
                    c[k] += (printed - c[k]) * inside;
                }
            }
            uint8_t *q = &out.rgba[4 * ((size_t)y * out.width + x)];
            for (int k = 0; k < 3; k++) q[k] = (uint8_t)clamp(c[k] + 0.5f, 0, 255);
            q[3] = 255;
        }
    }
    t = std::move(out);
}

#ifndef TICKET_ALONE
bool partyboard_art_rgba(const char *file, GeniePicture &out);

extern "C" BOOL partyboard_ticket_file(s32 dataNum, void **data, u32 *size)
{
    // Three models with the ticket, and the picture alone. The number: which of the model's pictures it is
    static const struct { s32 file; int picture; } kFiles[] = { { DATADIR_MODESEL | 39, 2 }, { DATADIR_MODESEL | 40, 0 }, { DATADIR_MODESEL | 46, 1 }, { DATADIR_MODESEL | 48, -1 } };
    static std::map<s32, std::vector<u8>> files;
    for (const auto &k : kFiles) {
        if (k.file != dataNum) continue;
        auto it = files.find(dataNum);
        if (it == files.end()) {
            it = files.emplace(dataNum, std::vector<u8>()).first;
            GeniePicture art, ticket;
            std::vector<u8> file = disc_file(dataNum);
            if (!file.empty() && partyboard_art_rgba("ticket-party.png", art)) {
                bool good;
                if (k.picture < 0) {
                    good = genie_art_decode(file, 0, ticket) && ticket.width == 128 && ticket.height == 256;
                    if (good) ticket_print(ticket, art, 1);
                    good = good && genie_art_encode(file, 0, ticket);
                }
                else {
                    good = hsf_picture_get(file, k.picture, ticket) && ticket.width == 128 && ticket.height == 256;
                    if (good) ticket_print(ticket, art, 2);
                    good = good && hsf_picture_set(file, k.picture, ticket);
                }
                if (good) it->second = std::move(file);
            }
        }
        if (it->second.empty()) return FALSE; // the original stays
        *data = it->second.data();
        *size = (u32)it->second.size();
        return TRUE;
    }
    return FALSE;
}
#endif
