#include "hsf_picture.h"

#include <algorithm>
#include <cstring>

namespace {

uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

struct Section { uint32_t at, count; };
Section section(const std::vector<uint8_t> &f, int which, uint32_t size)
{
    if (f.size() < 176 || memcmp(f.data(), "HSFV", 4) != 0) return { 0, 0 };
    const Section s = { rd32(&f[8 + 8 * which]), rd32(&f[12 + 8 * which]) };
    return s.at > f.size() || s.count > (f.size() - s.at) / size ? Section { 0, 0 } : s;
}
Section bitmaps(const std::vector<uint8_t> &f) { return section(f, 9, 32); }
Section palettes(const std::vector<uint8_t> &f) { return section(f, 10, 16); }
Section materials(const std::vector<uint8_t> &f) { return section(f, 2, 60); }

} // namespace

int hsf_picture_count(const std::vector<uint8_t> &f) { return (int)bitmaps(f).count; }

std::string hsf_picture_name(const std::vector<uint8_t> &f, int index)
{
    const Section s = bitmaps(f), text = section(f, 20, 1);
    if (index < 0 || (uint32_t)index >= s.count) return "";
    const size_t at = (size_t)text.at + rd32(&f[s.at + 32 * (size_t)index]);
    return text.at == 0 || at >= f.size() ? "" : std::string((const char *)&f[at], strnlen((const char *)&f[at], f.size() - at));
}

bool hsf_picture_get(const std::vector<uint8_t> &f, int index, GeniePicture &out)
{
    const Section s = bitmaps(f), pals = palettes(f);
    if (index < 0 || (uint32_t)index >= s.count) return false;
    const uint8_t *b = &f[s.at + 32 * (size_t)index], *pal = nullptr;
    const size_t data = (size_t)s.at + 32 * (size_t)s.count + rd32(b + 28);
    size_t palNum = 0;
    if (b[8] >= 9) {
        if (rd32(b + 20) >= pals.count) return false;
        const uint8_t *p = &f[pals.at + 16 * (size_t)rd32(b + 20)];
        const size_t at = (size_t)pals.at + 16 * (size_t)pals.count + rd32(p + 12);
        palNum = std::min<size_t>(rd32(p + 8), 256);
        if (at + 2 * palNum > f.size()) return false;
        pal = &f[at];
    }
    const int kind = b[8] >= 9 ? (b[9] == 4 ? 8 : 9) : b[8];
    return data < f.size() && genie_texture_decode(kind, (int)rd16(b + 10), (int)rd16(b + 12), &f[data], f.size() - data, pal, palNum, b[8] == 10, out);
}

bool hsf_picture_set(std::vector<uint8_t> &f, int index, const GeniePicture &p)
{
    const Section s = bitmaps(f);
    if (index < 0 || (uint32_t)index >= s.count || p.rgba.size() != 4 * (size_t)p.width * p.height || p.width % 4 != 0 || p.height % 4 != 0) return false;
    while (f.size() % 32 != 0) f.push_back(0);
    const size_t data = f.size();
    f.resize(data + p.rgba.size());
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            const uint8_t *q = &p.rgba[4 * ((size_t)y * p.width + x)];
            uint8_t *o = &f[data + 64 * ((size_t)(y / 4) * (p.width / 4) + x / 4)];
            const int i = y % 4 * 4 + x % 4;
            o[2 * i] = q[3]; o[2 * i + 1] = q[0]; o[2 * i + 32] = q[1]; o[2 * i + 33] = q[2];
        }
    }
    uint8_t *b = &f[s.at + 32 * (size_t)index];
    b[8] = 6; // RGBA8, without a palette
    b[9] = 32;
    wr16(b + 10, (uint32_t)p.width);
    wr16(b + 12, (uint32_t)p.height);
    wr16(b + 14, 0);
    wr32(b + 20, 0xffffffff);
    wr32(b + 28, (uint32_t)(data - s.at - 32 * (size_t)s.count));
    return true;
}

int hsf_material_count(const std::vector<uint8_t> &f) { return (int)materials(f).count; }

uint8_t *hsf_material_colors(std::vector<uint8_t> &f, int index)
{
    const Section s = materials(f);
    return index < 0 || (uint32_t)index >= s.count ? nullptr : &f[s.at + 60 * (size_t)index + 11];
}
