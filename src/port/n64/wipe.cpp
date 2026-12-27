// Paints things out of a picture: what is left is filled with the ground around it, piece by piece, from the side
// where most is known and where edges (of a path, say) run into the hole.
#include "wipe.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace partyboard::n64 {
namespace {

constexpr int kHalf = 4; // pieces of 9 by 9 pixels
constexpr int kReach = 72; // how far away they may come from

bool on_sign(const Sign &s, float x, float y)
{
    const float u = (x - (s.x0 + s.x1) * 0.5f) / ((s.x1 - s.x0) * 0.5f), v = (y - (s.y0 + s.y1) * 0.5f) / ((s.y1 - s.y0) * 0.5f);
    if (std::fabs(u) > 1 || std::fabs(v) > 1) {
        return false;
    }
    switch (s.kind) {
        case SIGN_ROUND:
            return u * u + v * v <= 1.04f;
        case SIGN_HEXAGON:
            return std::fabs(u) + std::fabs(v) * 0.42f <= 1.04f;
        default: { // a board with letters above a round face
            const float a = u / 0.93f, b = (v - 0.12f) / 0.89f;
            return v <= -0.08f || a * a + b * b <= 1;
        }
    }
}

} // namespace

void wipe(Picture &picture, const Sign *signs, int count)
{
    const int w = picture.width, h = picture.height;
    std::vector<uint8_t> hole((size_t)w * h, 0);
    for (int i = 0; i < count; i++) {
        for (int y = std::max<int>(signs[i].y0, 0); y <= std::min<int>(signs[i].y1, h - 1); y++) {
            for (int x = std::max<int>(signs[i].x0, 0); x <= std::min<int>(signs[i].x1, w - 1); x++) {
                hole[(size_t)y * w + x] |= on_sign(signs[i], (float)x, (float)y);
            }
        }
    }
    const std::vector<uint8_t> never = hole; // nothing is ever taken from there
    std::vector<float> sure((size_t)w * h, 1.0f);
    for (size_t i = 0; i < hole.size(); i++) {
        if (hole[i]) {
            sure[i] = 0;
        }
    }
    uint8_t *rgba = picture.rgba.data();
    const auto light = [&](int x, int y) {
        const uint8_t *p = rgba + 4 * ((size_t)y * w + x);
        return 0.3f * p[0] + 0.59f * p[1] + 0.11f * p[2];
    };
    const auto open = [&](int x, int y) { return x < 1 || y < 1 || x >= w - 1 || y >= h - 1 || hole[(size_t)y * w + x] != 0; };
    // the places of a source, nearest first
    std::vector<std::pair<int, int>> around;
    for (int y = -kReach; y <= kReach; y++) {
        for (int x = -kReach; x <= kReach; x++) {
            if (x * x + y * y > kHalf * kHalf && x * x + y * y <= kReach * kReach) {
                around.emplace_back(x, y);
            }
        }
    }
    std::stable_sort(around.begin(), around.end(), [](const auto &a, const auto &b) { return a.first * a.first + a.second * a.second < b.first * b.first + b.second * b.second; });
    // how deep in a hole a pixel is, up to 9
    std::vector<uint8_t> deep = never;
    for (int k = 1; k < 9; k++) {
        const std::vector<uint8_t> last = deep;
        for (int y = 1; y < h - 1; y++) {
            for (int x = 1; x < w - 1; x++) {
                const size_t at = (size_t)y * w + x;
                if (last[at] == k && last[at - 1] >= k && last[at + 1] >= k && last[at - w] >= k && last[at + w] >= k) {
                    deep[at] = (uint8_t)(k + 1);
                }
            }
        }
    }
    for (int i = 0; i < count; i++) {
        const uint8_t *ground = signs[i].ground;
        const int x0 = std::max<int>(signs[i].x0, kHalf + 1), x1 = std::min<int>(signs[i].x1, w - kHalf - 2);
        const int y0 = std::max<int>(signs[i].y0, kHalf + 1), y1 = std::min<int>(signs[i].y1, h - kHalf - 2);
        while (true) {
            float most = -1;
            int bx = 0, by = 0;
            for (int y = y0; y <= y1; y++) {
                for (int x = x0; x <= x1; x++) {
                    if (!hole[(size_t)y * w + x] || (open(x - 1, y) && open(x + 1, y) && open(x, y - 1) && open(x, y + 1))) {
                        continue;
                    }
                    float known = 0, gx = 0, gy = 0, strongest = 0;
                    for (int b = -kHalf; b <= kHalf; b++) {
                        for (int a = -kHalf; a <= kHalf; a++) {
                            known += sure[(size_t)(y + b) * w + x + a];
                            if (open(x + a, y + b) || open(x + a - 1, y + b) || open(x + a + 1, y + b) || open(x + a, y + b - 1) || open(x + a, y + b + 1)) {
                                continue;
                            }
                            const float dx = light(x + a + 1, y + b) - light(x + a - 1, y + b), dy = light(x + a, y + b + 1) - light(x + a, y + b - 1);
                            if (dx * dx + dy * dy > strongest) {
                                strongest = dx * dx + dy * dy, gx = dx, gy = dy;
                            }
                        }
                    }
                    float nx = (float)(open(x + 1, y) - open(x - 1, y)), ny = (float)(open(x, y + 1) - open(x, y - 1));
                    const float n = std::sqrt(nx * nx + ny * ny);
                    const float edge = n > 0 ? std::fabs(-gy * nx + gx * ny) / (n * 255) : 0; // an edge that goes on into the hole
                    const float value = known / ((2 * kHalf + 1) * (2 * kHalf + 1)) * (edge + 0.02f);
                    if (value > most) {
                        most = value, bx = x, by = y;
                    }
                }
            }
            if (most < 0) {
                break;
            }
            float known = 0;
            struct Known {
                int8_t x, y;
                int16_t r, g, b;
            } list[(2 * kHalf + 1) * (2 * kHalf + 1)];
            int number = 0;
            for (int b = -kHalf; b <= kHalf; b++) {
                for (int a = -kHalf; a <= kHalf; a++) {
                    known += sure[(size_t)(by + b) * w + bx + a];
                    if (!hole[(size_t)(by + b) * w + bx + a]) {
                        const uint8_t *p = rgba + 4 * ((size_t)(by + b) * w + bx + a);
                        list[number++] = { (int8_t)a, (int8_t)b, p[0], p[1], p[2] };
                    }
                }
            }
            float least = 1e30f;
            int sx = 0, sy = 0;
            for (const auto &[ax, ay] : around) {
                const int cx = bx + ax, cy = by + ay;
                if (cx < kHalf || cy < kHalf || cx >= w - kHalf || cy >= h - kHalf) {
                    continue;
                }
                float sum = 0.12f * number * std::sqrt((float)(ax * ax + ay * ay)); // rather from near by
                for (int k = 0; k < number && sum < least; k++) {
                    const uint8_t *p = rgba + 4 * ((size_t)(cy + list[k].y) * w + cx + list[k].x);
                    const int dr = p[0] - list[k].r, dg = p[1] - list[k].g, db = p[2] - list[k].b;
                    sum += (float)(dr * dr + dg * dg + db * db);
                }
                if (sum >= least) {
                    continue;
                }
                bool whole = true;
                for (int b = -kHalf; b <= kHalf && whole; b++) {
                    for (int a = -kHalf; a <= kHalf && whole; a++) {
                        whole = !never[(size_t)(cy + b) * w + cx + a];
                    }
                }
                // it should bring no colors that aren't there yet, or half a tree would grow from the tip of a leaf
                for (int b = -kHalf; b <= kHalf && whole; b++) {
                    for (int a = -kHalf; a <= kHalf && sum < least; a++) {
                        if (!hole[(size_t)(by + b) * w + bx + a]) {
                            continue;
                        }
                        const uint8_t *p = rgba + 4 * ((size_t)(cy + b) * w + cx + a);
                        int next = 1 << 20;
                        for (int k = 0; k < number; k++) {
                            const int dr = p[0] - list[k].r, dg = p[1] - list[k].g, db = p[2] - list[k].b;
                            next = std::min(next, dr * dr + dg * dg + db * db);
                        }
                        sum += (float)next * 6;
                        const int dr = p[0] - ground[0], dg = p[1] - ground[1], db = p[2] - ground[2];
                        const float off = std::sqrt((float)(dr * dr + dg * dg + db * db)) - signs[i].about;
                        if (off > 0) { // in the middle it should be ground
                            sum += off * off * (float)std::max(deep[(size_t)(by + b) * w + bx + a] - 3, 0);
                        }
                    }
                }
                if (whole && sum < least) {
                    least = sum, sx = cx, sy = cy;
                }
            }
            known /= (2 * kHalf + 1) * (2 * kHalf + 1);
            for (int b = -kHalf; b <= kHalf; b++) {
                for (int a = -kHalf; a <= kHalf; a++) {
                    const size_t at = (size_t)(by + b) * w + bx + a;
                    if (hole[at]) {
                        if (sx != 0) {
                            std::copy_n(rgba + 4 * ((size_t)(sy + b) * w + sx + a), 4, rgba + 4 * at);
                        }
                        hole[at] = 0;
                        sure[at] = known;
                    }
                }
            }
        }
    }
}

} // namespace partyboard::n64
