#include "legacy_art.hpp"

#include "../genie_art.h"
#include "form.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace partyboard::n64 {

namespace {

float lanczos(float x)
{
    x = std::fabs(x) * 3.14159265f;
    return x < 1e-4f ? 1.f : x >= 3 * 3.14159265f ? 0.f : 3 * std::sin(x) * std::sin(x / 3) / (x * x);
}

// One direction: every line gets n times as many dots
void stretch(const std::vector<float> &from, int length, int lines, std::vector<float> &to, int n)
{
    // turned at the same time, so that calling this twice does both directions
    to.resize((size_t)length * n * lines * 4);
    std::vector<std::array<float, 6>> weights(n);
    for (int k = 0; k < n; k++) {
        const float at = (k + 0.5f) / n - 0.5f;
        float sum = 0;
        for (int i = 0; i < 6; i++) sum += weights[k][i] = lanczos(at - (i - 2 - (at < 0)));
        for (float &w : weights[k]) w /= sum;
    }
    for (int x = 0; x < length * n; x++) {
        const float at = (x % n + 0.5f) / n - 0.5f;
        const int first = x / n - 2 - (at < 0);
        const auto &w = weights[x % n];
        size_t index[6];
        for (int i = 0; i < 6; i++) index[i] = 4 * (size_t)std::clamp(first + i, 0, length - 1);
        float *out = &to[(size_t)x * lines * 4];
        for (int y = 0; y < lines; y++, out += 4) {
            const float *line = &from[(size_t)y * length * 4];
            for (int c = 0; c < 4; c++) {
                float v = 0;
                for (int i = 0; i < 6; i++) v += w[i] * line[index[i] + c];
                out[c] = v;
            }
        }
    }
}

std::array<uint8_t, 4> color(uint16_t v)
{
    return { (uint8_t)((v >> 11) * 255 / 31), (uint8_t)((v >> 6 & 31) * 255 / 31), (uint8_t)((v >> 1 & 31) * 255 / 31), (uint8_t)(v & 1 ? 255 : 0) };
}

void wr(std::vector<uint8_t> &f, std::initializer_list<int> shorts)
{
    for (const int v : shorts) {
        f.push_back((uint8_t)(v >> 8));
        f.push_back((uint8_t)v);
    }
}

} // namespace

void legacy_enlarge(int &width, int &height, std::vector<uint8_t> &rgba, int n)
{
    std::vector<float> a(rgba.size()), b;
    for (size_t i = 0; i < rgba.size(); i += 4) { // colors times how solid they are, for clean edges
        const float s = rgba[i + 3] / 255.f;
        for (int c = 0; c < 3; c++) a[i + c] = rgba[i + c] * s;
        a[i + 3] = rgba[i + 3];
    }
    stretch(a, width, height, b, n);
    stretch(b, height, width * n, a, n);
    width *= n;
    height *= n;
    rgba.resize(4 * (size_t)width * height);
    for (size_t i = 0; i < rgba.size(); i += 4) {
        const float s = std::clamp(a[i + 3], 0.f, 255.f);
        for (int c = 0; c < 3; c++) rgba[i + c] = s <= 0 ? 0 : (uint8_t)std::clamp(a[i + c] * 255 / s + 0.5f, 0.f, 255.f);
        rgba[i + 3] = (uint8_t)(s + 0.5f);
    }
}

void legacy_enlarge(Picture &picture, int n)
{
    legacy_enlarge(picture.width, picture.height, picture.rgba, n);
}

std::vector<GeniePicture> small_pictures(const Bytes &d)
{
    std::vector<GeniePicture> out;
    if (d.size() < 44 || be32(&d[0]) != 0x20) {
        return out;
    }
    const size_t count = be16(&d[16]), palette = std::min<size_t>(be32(&d[12]), d.size()), bits = d[25];
    if (0x20 + 12 * count > d.size() || (bits != 4 && bits != 8 && bits != 16 && bits != 32)) {
        return out;
    }
    const size_t colors = (d.size() - palette) / 2;
    for (size_t n = 0; n < count; n++) {
        const uint8_t *e = &d[0x20 + 12 * n];
        const size_t at = be32(e), w = be16(e + 4), h = be16(e + 6);
        if (w == 0 || h == 0 || at + w * h * bits / 8 > d.size()) {
            return {};
        }
        GeniePicture p;
        p.width = (int)w;
        p.height = (int)h;
        p.rgba.resize(4 * w * h);
        for (size_t i = 0; i < w * h; i++) {
            uint8_t *q = &p.rgba[4 * i];
            if (bits == 32) {
                std::memcpy(q, &d[at + 4 * i], 4);
                continue;
            }
            std::array<uint8_t, 4> c;
            if (bits == 16) {
                c = color(be16(&d[at + 2 * i]));
            }
            else {
                const size_t v = bits == 8 ? d[at + i] : i % 2 == 0 ? d[at + i / 2] >> 4 : d[at + i / 2] & 15;
                if (colors == 0) {
                    const uint8_t grey = (uint8_t)(bits == 8 ? v : v * 17);
                    c = { grey, grey, grey, grey };
                }
                else {
                    c = v < colors ? color(be16(&d[palette + 2 * v])) : std::array<uint8_t, 4> {};
                }
            }
            std::memcpy(q, c.data(), 4);
        }
        out.push_back(std::move(p));
    }
    return out;
}

GeniePicture model_picture(const Bytes &file)
{
    GeniePicture out;
    Form form;
    if (!form.load(file) || form.images.size() < 4) {
        return out;
    }
    const int w = form.images[0].width, h = form.images[0].height;
    out.width = 2 * w;
    out.height = 2 * h;
    out.rgba.resize(4 * (size_t)out.width * out.height);
    for (int i = 0; i < 4; i++) {
        const Form::Image &m = form.images[i];
        if (m.width != w || m.height != h) {
            return {};
        }
        for (int y = 0; y < h; y++) {
            std::memcpy(&out.rgba[4 * ((size_t)(y + i / 2 * h) * out.width + i % 2 * w)], &m.rgba[4 * (size_t)y * w], 4 * (size_t)w);
        }
    }
    return out;
}

void put(GeniePicture &onto, const GeniePicture &p, int x, int y)
{
    for (int j = 0; j < p.height; j++) {
        for (int i = 0; i < p.width; i++) {
            if (x + i < 0 || y + j < 0 || x + i >= onto.width || y + j >= onto.height) {
                continue;
            }
            const uint8_t *q = &p.rgba[4 * ((size_t)j * p.width + i)];
            uint8_t *o = &onto.rgba[4 * ((size_t)(y + j) * onto.width + x + i)];
            const int a = q[3], under = o[3] * (255 - a) / 255, sum = a + under;
            if (sum == 0) {
                continue;
            }
            for (int c = 0; c < 3; c++) o[c] = (uint8_t)((q[c] * a + o[c] * under) / sum);
            o[3] = (uint8_t)sum;
        }
    }
}

GeniePicture fit(const GeniePicture &from, int width, int height, int border)
{
    GeniePicture out, big = from;
    out.width = width;
    out.height = height;
    out.rgba.resize(4 * (size_t)width * height);
    if (from.width == 0) {
        return out;
    }
    const float scale = std::min((float)(width - 2 * border) / from.width, (float)(height - 2 * border) / from.height);
    if (scale > 1) {
        legacy_enlarge(big.width, big.height, big.rgba, 4);
    }
    // the mean of what is under every dot
    const float step = (float)big.width / (from.width * scale), left = (width - from.width * scale) / 2, top = (height - from.height * scale) / 2;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const float x0 = (x - left) * step, y0 = (y - top) * step, x1 = x0 + step, y1 = y0 + step;
            float sum[4] = {}, all = 0;
            for (int j = (int)std::floor(y0); j < y1; j++) {
                for (int i = (int)std::floor(x0); i < x1; i++) {
                    const float w = (std::min(i + 1.f, x1) - std::max((float)i, x0)) * (std::min(j + 1.f, y1) - std::max((float)j, y0));
                    all += w;
                    if (i < 0 || j < 0 || i >= big.width || j >= big.height) {
                        continue;
                    }
                    const uint8_t *q = &big.rgba[4 * ((size_t)j * big.width + i)];
                    for (int c = 0; c < 3; c++) sum[c] += w * q[c] * q[3];
                    sum[3] += w * q[3];
                }
            }
            uint8_t *o = &out.rgba[4 * ((size_t)y * width + x)];
            for (int c = 0; c < 3 && sum[3] > 0; c++) o[c] = (uint8_t)std::min(255.f, sum[c] / sum[3] + 0.5f);
            o[3] = (uint8_t)std::min(255.f, sum[3] / all + 0.5f);
        }
    }
    return out;
}

std::vector<uint8_t> picture_file(const GeniePicture &p)
{
    std::vector<uint8_t> f;
    const int w = p.width, h = p.height;
    wr(f, { 1, 1, 1, 0x4100, 0, 68, 0, 20, 0, 88 }); // one step, one pattern, one picture, and where they are
    wr(f, { 1, w / 2, h / 2, w, h, 0, 0, 36 });
    wr(f, { 0xff00, 0, 0, 0, w, h, 0, 0, 0, 0, w, 0, w, h, 0, h }); // the pattern: all of the picture
    wr(f, { 1, 0, 0, 76, 0, 1, 0, 0, 0, 0 });
    wr(f, { 32 << 8, 0, w, h, 0, 0, 0, 0, 0, 0 });
    genie_art_encode(f, 0, p);
    return f;
}

} // namespace partyboard::n64
