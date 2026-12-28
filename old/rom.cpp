#include "rom.hpp"

#include "mips.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace partyboard::n64 {

namespace {

constexpr size_t kRomSize = 0x2000000;

struct Game {
    char code[5]; // the first three letters are the same all over the world, the last one is the region
    uint32_t crc; // of the whole file
    uint32_t files, pictures; // where the file system and the pictures are
    // the functions that unpack a picture: once per game, once per picture and once per piece
    uint32_t init, header, piece;
};
constexpr Game kGames[3] = {
    { "CLBE", 0x4D60ABE5, 0x31C7E0, 0xFE2310, 0x8007FAC0, 0, 0x8007F54C },
    { "NMWE", 0xE58A1955, 0x41DD30, 0x1164160, 0x80096C10, 0x80096708, 0x80096188 },
    { "NMVE", 0xB7445DDC, 0x557E20, 0x128CC60, 0x8006A370, 0x80069E68, 0x800698E8 },
};

uint32_t crc32(const Bytes &data)
{
    static const auto table = [] {
        std::array<std::array<uint32_t, 256>, 8> t{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320 : c >> 1;
            t[0][i] = c;
        }
        for (int k = 1; k < 8; k++) {
            for (uint32_t i = 0; i < 256; i++) t[k][i] = t[k - 1][i] >> 8 ^ t[0][t[k - 1][i] & 255];
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFF;
    size_t i = 0;
    for (; i + 8 <= data.size(); i += 8) {
        const uint8_t *p = &data[i];
        c ^= (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        c = table[7][c & 255] ^ table[6][c >> 8 & 255] ^ table[5][c >> 16 & 255] ^ table[4][c >> 24] ^ table[3][p[4]] ^ table[2][p[5]]
            ^ table[1][p[6]] ^ table[0][p[7]];
    }
    for (; i < data.size(); i++) c = c >> 8 ^ table[0][(c ^ data[i]) & 255];
    return ~c;
}

// ROM files come with their bytes in one of three orders. Turns them into the console's.
bool straighten(Bytes &data)
{
    if (data.size() < 0x40) return false;
    switch (be32(data.data())) {
        case 0x80371240: return true;
        case 0x37804012:
            for (size_t i = 0; i + 1 < data.size(); i += 2) std::swap(data[i], data[i + 1]);
            return true;
        case 0x40123780:
            for (size_t i = 0; i + 3 < data.size(); i += 4) {
                std::swap(data[i], data[i + 3]);
                std::swap(data[i + 1], data[i + 2]);
            }
            return true;
    }
    return false;
}

int which(const Bytes &data, bool &otherRegion)
{
    otherRegion = false;
    for (int i = 0; i < 3; i++) {
        if (!memcmp(&data[0x3B], kGames[i].code, 3)) {
            otherRegion = data[0x3E] != (uint8_t)kGames[i].code[3];
            return i + 1;
        }
    }
    return 0;
}

// Directories: how many entries, then where each is, counted from the start of the directory
bool entry(const Bytes &d, uint32_t directory, uint32_t index, uint32_t &at)
{
    if (directory + 4 > d.size()) return false;
    const uint32_t count = be32(&d[directory]);
    if (index >= count || directory + 4 + 4 * (uint64_t)count > d.size()) return false;
    at = directory + be32(&d[directory + 4 + 4 * index]);
    return at < d.size();
}

} // namespace

float befloat(const uint8_t *p)
{
    const uint32_t v = be32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

int Rom::peek(const std::filesystem::path &path)
{
    std::error_code error;
    if (std::filesystem::file_size(path, error) != kRomSize || error) return 0;
    std::ifstream in(path, std::ios::binary);
    Bytes head(0x40);
    if (!in.read((char *)head.data(), (std::streamsize)head.size()) || !straighten(head)) return 0;
    bool otherRegion;
    return which(head, otherRegion);
}

Rom::Result Rom::open(const std::filesystem::path &path, std::shared_ptr<const Rom> &rom)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return Result::NoFile;
    auto r = std::make_shared<Rom>();
    r->m_data.resize(kRomSize);
    if (!in.read((char *)r->m_data.data(), kRomSize) || !straighten(r->m_data)) return Result::NotMarioParty;
    bool otherRegion;
    r->m_game = which(r->m_data, otherRegion);
    if (!r->m_game) return Result::NotMarioParty;
    if (otherRegion) return Result::OtherRegion;
    if (crc32(r->m_data) != kGames[r->m_game - 1].crc) return Result::Modified;
    rom = std::move(r);
    return Result::Ok;
}

uint32_t Rom::fileCount(uint32_t directory) const
{
    uint32_t at;
    return entry(m_data, kGames[m_game - 1].files, directory, at) ? be32(&m_data[at]) : 0;
}

Bytes Rom::file(uint32_t directory, uint32_t index) const
{
    uint32_t dir, at;
    if (!entry(m_data, kGames[m_game - 1].files, directory, dir) || !entry(m_data, dir, index, at) || at + 8 > m_data.size()) return {};
    const uint32_t size = be32(&m_data[at]), format = be32(&m_data[at + 4]);
    if (size > 0x1000000) return {};
    return unpack(format, &m_data[at + 8], m_data.size() - at - 8, size);
}

Bytes unpack(uint32_t format, const uint8_t *d, size_t available, size_t size)
{
    Bytes out;
    out.reserve(size);
    size_t p = 0;
    const auto next = [&]() -> uint32_t { return p < available ? d[p++] : 0; };
    switch (format) {
        case 0:
            size = std::min(size, available);
            out.assign(d, d + size);
            break;
        case 1: { // copies from the last 1024 bytes
            uint8_t window[1024] = {};
            uint32_t at = 958, flags = 0;
            while (out.size() < size && p < available) {
                flags >>= 1;
                if (!(flags & 0x100)) flags = next() | 0xFF00;
                if (flags & 1) {
                    out.push_back(window[at] = (uint8_t)next());
                    at = (at + 1) & 1023;
                }
                else {
                    uint32_t from = next();
                    const uint32_t b = next();
                    from |= (b & 0xC0) << 2;
                    for (uint32_t i = 0; i < (b & 0x3F) + 3 && out.size() < size; i++) {
                        out.push_back(window[at] = window[(from + i) & 1023]);
                        at = (at + 1) & 1023;
                    }
                }
            }
            break;
        }
        case 2: case 3: case 4: { // copies from the last 4096 bytes
            if (available >= 4 && be32(d) == size) p = 4;
            uint32_t bits = 0;
            int left = 0;
            while (out.size() < size && p < available) {
                if (!left) {
                    bits = next() << 24;
                    bits |= next() << 16;
                    bits |= next() << 8;
                    bits |= next();
                    left = 32;
                }
                if (bits & 0x80000000) {
                    out.push_back((uint8_t)next());
                }
                else {
                    uint32_t v = next() << 8;
                    v |= next();
                    const size_t distance = (v & 0xFFF) + 1;
                    const uint32_t length = v >> 12 ? (v >> 12) + 2 : next() + 18;
                    for (uint32_t i = 0; i < length && out.size() < size; i++) {
                        out.push_back(out.size() >= distance ? out[out.size() - distance] : 0);
                    }
                }
                bits <<= 1;
                left--;
            }
            break;
        }
        case 5: // runs
            while (out.size() < size && p < available) {
                uint32_t n = next();
                const bool copy = n & 0x80;
                n &= 0x7F;
                const uint8_t v = copy ? 0 : (uint8_t)next();
                for (uint32_t i = 0; i < n && out.size() < size; i++) out.push_back(copy ? (uint8_t)next() : v);
            }
            break;
        default: return {};
    }
    out.resize(size);
    return out;
}

Picture picture(const Rom &rom, uint32_t index)
{
    constexpr int kWidth = 64, kHeight = 48; // of a piece
    constexpr uint32_t kHeader = 0x80900000, kIn = 0x80A00000, kOut = 0x80B00000, kScratch = 0x80C00000;
    const Bytes &d = rom.data();
    const Game &game = kGames[rom.game() - 1];
    uint32_t dir, info;
    if (!entry(d, game.pictures, index, dir) || !entry(d, dir, 0, info) || info + 60 > d.size()) return {};
    const uint32_t nx = be32(&d[info + 8]), ny = be32(&d[info + 12]);
    if (be32(&d[info]) != kWidth || be32(&d[info + 4]) != kHeight || !nx || !ny || nx > 32 || ny > 32) return {};

    Mips cpu(&d[0x1000], 0x100000);
    if (!cpu.call(game.init)) return {};
    uint32_t first = 1, at;
    if (game.header) {
        if (!entry(d, dir, first++, at)) return {};
        cpu.write(kHeader, &d[at], std::min<size_t>(0x10000, d.size() - at));
        if (!cpu.call(game.header, kHeader)) return {};
    }

    Picture pic;
    pic.width = (int)nx * kWidth;
    pic.height = (int)ny * kHeight;
    pic.rgba.assign((size_t)pic.width * pic.height * 4, 255);
    for (uint32_t i = 0; i < nx * ny; i++) {
        Bytes piece;
        if (!entry(d, dir, first + i, at) || at + 8 > d.size()) return {};
        if (!memcmp(&d[at], "HVQ", 3)) {
            cpu.write(kIn, &d[at], std::min<size_t>(0x4000, d.size() - at));
            if (!cpu.call(game.piece, game.header ? kIn + 4 : kIn, kOut, kWidth, kScratch)) return {};
            piece.assign(cpu.memory(kOut), cpu.memory(kOut) + kWidth * kHeight * 2);
        }
        else if (be32(&d[at]) == 3) {
            piece = unpack(3, &d[at + 4], d.size() - at - 4, kWidth * kHeight * 2);
        }
        else {
            piece.assign(kWidth * kHeight * 2, 0);
        }
        const int x0 = (int)(i % nx) * kWidth, y0 = (int)(ny - 1 - i / nx) * kHeight; // from the bottom to the top
        for (int y = 0; y < kHeight; y++) {
            uint8_t *q = &pic.rgba[((size_t)(y0 + y) * pic.width + x0) * 4];
            for (int x = 0; x < kWidth; x++, q += 4) {
                const uint32_t v = be16(&piece[(y * kWidth + x) * 2]);
                for (int k = 0; k < 3; k++) q[k] = (uint8_t)((v >> (11 - 5 * k) & 31) * 255 / 31);
            }
        }
    }

    float v[11];
    for (int i = 0; i < 11; i++) v[i] = befloat(&d[info + 16 + 4 * i]);
    pic.fov = v[0];
    for (int i = 0; i < 3; i++) {
        pic.eye[i] = v[2 + i] / v[1]; // the games scale the world instead of the camera's place
        pic.target[i] = v[5 + i];
        pic.up[i] = v[8 + i];
    }
    return pic;
}

} // namespace partyboard::n64
