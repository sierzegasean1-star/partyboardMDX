#include "display.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace partyboard::n64 {

namespace {
enum { GEO_ZBUFFER = 1, GEO_SHADE = 4, GEO_CULL_FRONT = 0x200, GEO_CULL_BACK = 0x400, GEO_FOG = 0x10000, GEO_LIGHTING = 0x20000, GEO_TEXGEN = 0x40000,
    GEO_TEXGEN_LINEAR = 0x80000, GEO_SMOOTH = 0x200000 };
enum { FORMAT_RGBA, FORMAT_YUV, FORMAT_CI, FORMAT_IA, FORMAT_I };

uint64_t mix(uint64_t h, uint64_t v)
{
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h ^= h >> 31;
    return h * 0xBF58476D1CE4E5B9ull;
}
uint8_t five(uint32_t v) { return (uint8_t)((v & 31) << 3 | (v & 31) >> 2); }
std::array<uint8_t, 4> rgba16(uint32_t v) { return { five(v >> 11), five(v >> 6), five(v >> 1), (uint8_t)(v & 1 ? 255 : 0) }; }
SceneColor color_of(uint32_t v) { return { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; }
} // namespace

Display::Display(Console &console)
    : c(console)
    , m_none(std::make_shared<Scene>())
{
    for (auto *m : { &m_projection, &m_modelview, &m_both }) {
        for (int i = 0; i < 4; i++) (*m)[(size_t)i][(size_t)i] = 1;
    }
}

std::shared_ptr<const Display::State> Display::save() const
{
    auto s = std::make_shared<State>();
    s->targets = m_targets;
    s->number = m_number;
    return s;
}

void Display::load(const State &s)
{
    m_targets = s.targets;
    for (auto &[at, t] : m_targets) t.shown = true;
}

Display::Target *Display::target(uint32_t origin, uint32_t width)
{
    // The television starts a line or so into the picture
    Target *best = nullptr;
    uint32_t least = 0x20000;
    for (auto &[at, t] : m_targets) {
        const uint32_t start = at & 0x7FFFFF, off = (origin & 0x7FFFFF) - start;
        if ((origin & 0x7FFFFF) >= start && off < least && off <= 4 * std::max(width, 320u) * 2) {
            least = off;
            best = &t;
        }
    }
    return best;
}

std::shared_ptr<const Scene> Display::picture(uint32_t origin, uint32_t width) const
{
    const Target *t = const_cast<Display *>(this)->target(origin, width);
    return t == nullptr ? nullptr : t->scene;
}

void Display::shown(uint32_t origin, uint32_t width)
{
    if (Target *t = target(origin, width)) t->shown = true;
}

Display::Matrix Display::read_matrix(uint32_t a) const
{
    Matrix m;
    for (uint32_t i = 0; i < 16; i++) {
        const uint32_t whole = c.read16(a + 2 * i), part = c.read16(a + 32 + 2 * i);
        m[i / 4][i % 4] = (float)(int32_t)(whole << 16 | part) / 65536.0f;
    }
    return m;
}

void Display::run(uint32_t list, uint32_t microcodeData, uint32_t)
{
    // Its settings begin anew with every list
    m_sprites = false;
    for (uint32_t i = 0; i < 0x400; i += 4) { // the name of the microcode for sprites
        const uint32_t w = c.read32(microcodeData + i);
        if (w == 0x53324445 /* S2DE */) m_sprites = true;
    }
    m_stack.clear();
    m_geometry = 0;
    m_textureOn = false;
    m_lightNum = 0;
    m_bothDone = m_lightsDone = false;
    m_changed = true;
    m_drawnTo = 0;
    m_loads.clear();
    for (Place &p : m_places) p = {};
    m_era++;
    std::memset(m_segment, 0, sizeof(m_segment));

    uint32_t back[18];
    int depth = 0;
    uint32_t at = list & 0x7FFFFF;
    for (int guard = 0; guard < 400000; guard++) {
        const uint32_t w0 = c.read32(at), w1 = c.read32(at + 4);
        at = (at + 8) & 0x7FFFFF;
        switch (w0 >> 24) {
            case 0xDE:
                if (!(w0 >> 16 & 0xFF) && depth < 18) back[depth++] = at;
                at = segmented(w1);
                break;
            case 0xDF:
                if (depth == 0) return;
                at = back[--depth];
                break;
            case 0x04: // on with another list if this is near
                if (!m_sprites) {
                    const Vertex &v = m_vertices[std::min<uint32_t>((w0 >> 1 & 0x7FF), 79)];
                    if (v.w > 0 && (v.z / v.w * m_viewScale[2] + m_viewMiddle[2]) * 32 * 65536 <= (float)(int32_t)w1) at = segmented(m_half[0]);
                }
                break;
            case 0xDD: { // another microcode
                const uint32_t data = m_half[0] & 0x7FFFFF;
                m_sprites = false;
                for (uint32_t i = 0; i < 0x400; i += 4) {
                    if (c.read32(data + i) == 0x53324445) m_sprites = true;
                }
                break;
            }
            default: command(w0, w1); break;
        }
    }
}

void Display::command(uint32_t w0, uint32_t w1)
{
    const uint32_t op = w0 >> 24;
    if (m_sprites && ((op >= 0x01 && op <= 0x0B) || op == 0xDC)) return sprites(w0, w1);
    switch (op) {
        case 0x00: case 0xE0: case 0xE6: case 0xE7: case 0xE8: case 0xE9: case 0x03: case 0x08: return;
        case 0x01: return vertices(w0, w1);
        case 0x02: {
            Vertex &v = m_vertices[std::min<uint32_t>(w0 >> 1 & 0x7FFF, 79)];
            switch (w0 >> 16 & 0xFF) {
                case 0x10:
                    for (int i = 0; i < 4; i++) v.color[i] = (uint8_t)(w1 >> (24 - 8 * i));
                    break;
                case 0x14:
                    v.s = (float)(int16_t)(w1 >> 16) / 32;
                    v.t = (float)(int16_t)w1 / 32;
                    break;
                default: unknown[w0 >> 16]++; break;
            }
            return;
        }
        case 0x05: return triangle((int)(w0 >> 17 & 0x7F), (int)(w0 >> 9 & 0x7F), (int)(w0 >> 1 & 0x7F));
        case 0x06:
        case 0x07:
            triangle((int)(w0 >> 17 & 0x7F), (int)(w0 >> 9 & 0x7F), (int)(w0 >> 1 & 0x7F));
            return triangle((int)(w1 >> 17 & 0x7F), (int)(w1 >> 9 & 0x7F), (int)(w1 >> 1 & 0x7F));
        case 0xD7:
            m_textureOn = (w0 & 0xFE) != 0;
            m_textureTile = (int)(w0 >> 8 & 7);
            m_textureScale[0] = (float)(w1 >> 16) / 65536;
            m_textureScale[1] = (float)(w1 & 0xFFFF) / 65536;
            m_changed = true;
            return;
        case 0xD8:
            for (uint32_t n = w1 / 64; n > 0 && !m_stack.empty(); n--) {
                m_modelview = m_stack.back();
                m_stack.pop_back();
            }
            m_bothDone = m_lightsDone = false;
            return;
        case 0xD9:
            m_geometry = (m_geometry & w0 & 0xFFFFFF) | w1;
            m_changed = true;
            return;
        case 0xDA: return matrix_load(w0, w1);
        case 0xDB: {
            const uint32_t offset = w0 & 0xFFFF;
            switch (w0 >> 16 & 0xFF) {
                case 0x02:
                    m_lightNum = (int)std::min<uint32_t>(w1 / 24, 8);
                    m_lightsDone = false;
                    return;
                case 0x06: m_segment[offset / 4 & 15] = w1 & 0x1FFFFFFF; return;
                case 0x08:
                    m_fogScale = (float)(int16_t)(w1 >> 16);
                    m_fogOffset = (float)(int16_t)w1;
                    return;
                case 0x0A:
                    if (offset % 24 == 0 && offset / 24 < 10) {
                        for (int i = 0; i < 3; i++) m_lights[offset / 24].color[i] = (float)(w1 >> (24 - 8 * i) & 0xFF);
                    }
                    return;
                case 0x04: case 0x0E: return;
                default: unknown[w0 >> 16]++; return;
            }
        }
        case 0xDC: {
            const uint32_t offset = (w0 >> 8 & 0xFF) * 8, from = segmented(w1);
            switch (w0 & 0xFF) {
                case 0x08:
                    for (uint32_t i = 0; i < 3; i++) {
                        m_viewScale[i] = (float)(int16_t)c.read16(from + 2 * i) / (i < 2 ? 4 : 1);
                        m_viewMiddle[i] = (float)(int16_t)c.read16(from + 8 + 2 * i) / (i < 2 ? 4 : 1);
                    }
                    m_changed = true;
                    m_era++; // the same vertex is somewhere else now
                    return;
                case 0x0A: {
                    float direction[3];
                    for (uint32_t i = 0; i < 3; i++) direction[i] = (float)(int8_t)c.read8(from + 8 + i) / 127;
                    if (offset < 48) std::memcpy(m_lookat[offset / 24], direction, sizeof(direction));
                    else if (offset / 24 - 2 < 10) {
                        Light &l = m_lights[offset / 24 - 2];
                        for (uint32_t i = 0; i < 3; i++) l.color[i] = c.read8(from + i);
                        std::memcpy(l.direction, direction, sizeof(direction));
                    }
                    m_lightsDone = false;
                    return;
                }
                case 0x0E:
                    m_both = read_matrix(from);
                    m_bothDone = true;
                    return;
                default: unknown[w0 >> 16 << 8 | (w0 & 0xFF)]++; return;
            }
        }
        case 0xE1:
            m_half[0] = w1;
            return;
        case 0xF1:
            m_half[1] = w1;
            if (m_rectHalf) {
                m_rectHalf = 0;
                rectangle(m_rect.x0, m_rect.y0, m_rect.x1, m_rect.y1, m_rect.tile, (float)(int16_t)(m_half[0] >> 16) / 32, (float)(int16_t)m_half[0] / 32,
                    (float)(int16_t)(w1 >> 16) / 1024, (float)(int16_t)w1 / 1024, m_rect.flip);
            }
            return;
        case 0xE2:
        case 0xE3: {
            const uint32_t length = (w0 & 0xFF) + 1, shift = 32 - length - (w0 >> 8 & 0xFF);
            const uint32_t mask = (length >= 32 ? 0xFFFFFFFF : (1u << length) - 1) << (shift & 31);
            uint32_t &m = op == 0xE2 ? m_low : m_high;
            m = (m & ~mask) | (w1 & mask);
            m_changed = true;
            return;
        }
        case 0xE4:
        case 0xE5: {
            // the rest of it is in the two next commands
            const float x1 = (float)(w0 >> 12 & 0xFFF) / 4, y1 = (float)(w0 & 0xFFF) / 4, x0 = (float)(w1 >> 12 & 0xFFF) / 4, y0 = (float)(w1 & 0xFFF) / 4;
            m_half[0] = m_half[1] = 0;
            m_rect = { x0, y0, x1, y1, (int)(w1 >> 24 & 7), op == 0xE5 };
            m_rectHalf = 1;
            return;
        }
        case 0xEA: case 0xEB: return;
        case 0xEC:
            m_k4 = (int16_t)(w1 >> 9 & 0x1FF);
            m_k5 = (int16_t)(w1 & 0x1FF);
            m_changed = true;
            return;
        case 0xED:
            m_scissor[0] = (float)(w0 >> 12 & 0xFFF) / 4;
            m_scissor[1] = (float)(w0 & 0xFFF) / 4;
            m_scissor[2] = (float)(w1 >> 12 & 0xFFF) / 4;
            m_scissor[3] = (float)(w1 & 0xFFF) / 4;
            m_changed = true;
            return;
        case 0xEE: m_primDepth = (float)(w1 >> 16 & 0x7FFF) / 32767; return;
        case 0xEF:
            m_high = w0 & 0xFFFFFF;
            m_low = w1;
            m_changed = true;
            return;
        case 0xF0: return load_palette(w0, w1);
        case 0xF2: {
            Tile &t = m_tiles[w1 >> 24 & 7];
            t.sl = w0 >> 12 & 0xFFF, t.tl = w0 & 0xFFF, t.sh = w1 >> 12 & 0xFFF, t.th = w1 & 0xFFF;
            m_changed = true;
            return;
        }
        case 0xF3: return load_block(w0, w1);
        case 0xF4: return load_tile(w0, w1);
        case 0xF5: {
            Tile &t = m_tiles[w1 >> 24 & 7];
            t.format = w0 >> 21 & 7, t.size = w0 >> 19 & 3, t.line = w0 >> 9 & 0x1FF, t.memory = w0 & 0x1FF;
            t.palette = w1 >> 20 & 15, t.cmt = w1 >> 18 & 3, t.maskT = w1 >> 14 & 15, t.shiftT = w1 >> 10 & 15;
            t.cms = w1 >> 8 & 3, t.maskS = w1 >> 4 & 15, t.shiftS = w1 & 15;
            m_changed = true;
            return;
        }
        case 0xF6: return fill(w0, w1);
        case 0xF7: m_fillColor = w1; return;
        case 0xF8: m_fog = color_of(w1); m_changed = true; return;
        case 0xF9: m_blend = color_of(w1); m_changed = true; return;
        case 0xFA:
            m_prim = color_of(w1);
            m_primLod = (uint8_t)w0;
            m_changed = true;
            return;
        case 0xFB: m_env = color_of(w1); m_changed = true; return;
        case 0xFC: m_combine = (uint64_t)(w0 & 0xFFFFFF) << 32 | w1; m_changed = true; return;
        case 0xFD:
            m_fromSize = w0 >> 19 & 3;
            m_fromWidth = (w0 & 0xFFF) + 1;
            m_from = segmented(w1);
            return;
        case 0xFE: m_depthImage = segmented(w1); return;
        case 0xFF:
            m_image = segmented(w1);
            m_imageWidth = (w0 & 0xFFF) + 1;
            m_imageSize = w0 >> 19 & 3;
            m_changed = true;
            return;
        default: unknown[w0 >> 24 << 16]++; return;
    }
}

// ---- What is where

void Display::matrix_load(uint32_t w0, uint32_t w1)
{
    const uint32_t how = (w0 & 0xFF) ^ 1; // 1: keep the one before, 2: instead of it, 4: projection
    const Matrix m = read_matrix(segmented(w1));
    Matrix &to = how & 4 ? m_projection : m_modelview;
    if (!(how & 4) && (how & 1) && m_stack.size() < 32) m_stack.push_back(m_modelview);
    if (how & 2) to = m;
    else {
        Matrix r{};
        for (size_t i = 0; i < 4; i++) {
            for (size_t j = 0; j < 4; j++) {
                for (size_t k = 0; k < 4; k++) r[i][j] += m[i][k] * to[k][j];
            }
        }
        to = r;
    }
    m_bothDone = false;
    m_changed = true;
    if (!(how & 4)) m_lightsDone = false;
}

void Display::combine_matrices()
{
    if (m_bothDone) return;
    m_bothDone = true;
    m_both = {};
    for (size_t i = 0; i < 4; i++) {
        for (size_t j = 0; j < 4; j++) {
            for (size_t k = 0; k < 4; k++) m_both[i][j] += m_modelview[i][k] * m_projection[k][j];
        }
    }
}

void Display::prepare_lights()
{
    if (m_lightsDone) return;
    m_lightsDone = true;
    const auto turn = [&](const float from[3], float to[3]) {
        float length = 0;
        for (size_t i = 0; i < 3; i++) {
            to[i] = m_modelview[i][0] * from[0] + m_modelview[i][1] * from[1] + m_modelview[i][2] * from[2];
            length += to[i] * to[i];
        }
        length = std::sqrt(length);
        for (int i = 0; i < 3 && length > 0; i++) to[i] /= length;
    };
    for (int l = 0; l < m_lightNum; l++) turn(m_lights[l].direction, m_direction[l]);
    turn(m_lookat[0], m_look[0]);
    turn(m_lookat[1], m_look[1]);
}

void Display::vertices(uint32_t w0, uint32_t w1)
{
    const int count = (int)(w0 >> 12 & 0xFF), first = (int)(w0 >> 1 & 0x7F) - count;
    uint32_t from = segmented(w1);
    combine_matrices();
    if (m_geometry & GEO_LIGHTING) prepare_lights();
    const Matrix &m = m_both;
    const int load = (int)m_loads.size();
    m_loads.push_back({ mix(mix(from, 1), (uint64_t)count), mix(2, (uint64_t)count), std::max(first, 0), std::min(first + count, 80) - std::max(first, 0) });
    for (int i = 0; i < count; i++, from += 16) {
        if (first + i < 0 || first + i >= 80) continue;
        Vertex &v = m_vertices[first + i];
        m_places[first + i] = { load, 0, 0 };
        const float x = (int16_t)c.read16(from), y = (int16_t)c.read16(from + 2), z = (int16_t)c.read16(from + 4);
        v.x = x * m[0][0] + y * m[1][0] + z * m[2][0] + m[3][0];
        v.y = x * m[0][1] + y * m[1][1] + z * m[2][1] + m[3][1];
        v.z = x * m[0][2] + y * m[1][2] + z * m[2][2] + m[3][2];
        v.w = x * m[0][3] + y * m[1][3] + z * m[2][3] + m[3][3];
        v.s = (float)(int16_t)c.read16(from + 8) / 32 * m_textureScale[0];
        v.t = (float)(int16_t)c.read16(from + 10) / 32 * m_textureScale[1];
        for (uint32_t k = 0; k < 4; k++) v.color[k] = c.read8(from + 12 + k);
        if (m_geometry & GEO_LIGHTING) {
            const float n[3] = { (float)(int8_t)v.color[0] / 127, (float)(int8_t)v.color[1] / 127, (float)(int8_t)v.color[2] / 127 };
            float sum[3];
            for (int k = 0; k < 3; k++) sum[k] = m_lights[m_lightNum].color[k];
            for (int l = 0; l < m_lightNum; l++) {
                const float d = n[0] * m_direction[l][0] + n[1] * m_direction[l][1] + n[2] * m_direction[l][2];
                for (int k = 0; k < 3 && d > 0; k++) sum[k] += d * m_lights[l].color[k];
            }
            for (int k = 0; k < 3; k++) v.color[k] = (uint8_t)std::min(sum[k], 255.0f);
            if (m_geometry & GEO_TEXGEN) {
                float d[2];
                for (int k = 0; k < 2; k++) d[k] = std::clamp(n[0] * m_look[k][0] + n[1] * m_look[k][1] + n[2] * m_look[k][2], -1.0f, 1.0f);
                if (m_geometry & GEO_TEXGEN_LINEAR) {
                    v.s = std::acos(-d[0]) / 3.14159265f * 1024 * m_textureScale[0];
                    v.t = std::acos(-d[1]) / 3.14159265f * 1024 * m_textureScale[1];
                }
                else {
                    v.s = (d[0] + 1) * 512 * m_textureScale[0];
                    v.t = (d[1] + 1) * 512 * m_textureScale[1];
                }
            }
        }
        if (m_geometry & GEO_FOG) {
            const float depth = v.w > 0 ? v.z / v.w : -1;
            v.color[3] = (uint8_t)std::clamp(depth * m_fogScale + m_fogOffset, 0.0f, 255.0f);
        }
    }
}

// ---- Drawing

void Display::clear_depth(Scene &s, float x0, float y0, float x1, float y1)
{
    SceneDraw d;
    d.kind = SceneDraw::CLEAR_DEPTH;
    d.flat = true;
    std::copy(m_scissor, m_scissor + 4, d.scissor);
    d.first = (uint32_t)s.vertices.size();
    const float hw = (float)s.width / 2, hh = (float)s.height / 2, x[4] = { x0 / hw - 1, x1 / hw - 1, x0 / hw - 1, x1 / hw - 1 };
    const float y[4] = { 1 - y0 / hh, 1 - y0 / hh, 1 - y1 / hh, 1 - y1 / hh };
    SceneVertex v[4] = {};
    for (SceneVertex &c0 : v) c0.z = 1;
    s.draws.push_back(d);
    add_quad(s, s.draws.back(), x, y, v, 3);
    m_changed = true;
}

Scene &Display::scene()
{
    if (m_imageSize != 2 && m_imageSize != 3) {
        m_era++;
        *m_none = {};
        m_changed = true;
        return *m_none;
    }
    auto it = m_targets.find(m_image);
    const bool begins = it == m_targets.end() || it->second.shown;
    if (begins) {
        if (m_targets.size() > 6) { // forgets the oldest one
            auto old = m_targets.begin();
            for (auto i = m_targets.begin(); i != m_targets.end(); ++i) {
                if (i->second.scene->number < old->second.scene->number) old = i;
            }
            m_targets.erase(old);
        }
        auto s = std::make_shared<Scene>();
        s->image = m_image;
        s->number = ++m_number;
        s->width = (int)m_imageWidth;
        s->height = m_imageWidth > 400 ? 480 : 240;
        it = m_targets.insert_or_assign(m_image, Target { std::move(s), false }).first;
        m_changed = true;
        m_era++;
    }
    Scene &s = *it->second.scene;
    if (m_drawnTo != m_image) m_era++; // the points are those of another one
    if (m_clearLater && !begins) clear_depth(s, 0, 0, (float)s.width, (float)s.height); // in a new one it is clear
    m_clearLater = false;
    m_drawnTo = m_image;
    return s;
}

bool Display::uses_texture(int which) const
{
    if ((m_high >> 20 & 3) >= 2) return which == 0 && (m_high >> 20 & 3) == 2;
    const uint32_t hi = (uint32_t)(m_combine >> 32), lo = (uint32_t)m_combine;
    const bool two = (m_high >> 20 & 3) == 1;
    // color a, b, c, d and alpha a, b, c, d of both steps
    const uint32_t ca[2] = { hi >> 20 & 15, hi >> 5 & 15 }, cb[2] = { lo >> 28 & 15, lo >> 24 & 15 }, cc[2] = { hi >> 15 & 31, hi & 31 }, cd[2] = { lo >> 15 & 7, lo >> 6 & 7 };
    const uint32_t aa[2] = { hi >> 12 & 7, lo >> 21 & 7 }, ab[2] = { lo >> 12 & 7, lo >> 3 & 7 }, ac[2] = { hi >> 9 & 7, lo >> 18 & 7 }, ad[2] = { lo >> 9 & 7, lo & 7 };
    for (int i = two ? 0 : 1; i < 2; i++) {
        for (uint32_t k = 1; k <= 2; k++) {
            const bool is = ca[i] == k || cb[i] == k || cc[i] == k || cc[i] == k + 7 || cd[i] == k || aa[i] == k || ab[i] == k || ac[i] == k || ad[i] == k;
            // in the second step the two change places
            if (is && (int)k - 1 == (i == 1 && two ? 1 - which : which)) return true;
        }
    }
    return false;
}

SceneDraw &Display::draw(SceneDraw::Kind kind)
{
    Scene &s = scene();
    if (!m_changed && !s.draws.empty() && s.draws.back().kind == kind && kind == SceneDraw::TRIANGLES) return s.draws.back();
    m_changed = false;
    SceneDraw d;
    d.kind = kind;
    d.combine = m_combine;
    d.modeHigh = m_high;
    d.modeLow = m_low;
    d.prim = m_prim, d.env = m_env, d.fog = m_fog, d.blend = m_blend;
    d.primLod = m_primLod;
    d.k4 = m_k4, d.k5 = m_k5;
    d.linear = (m_high >> 12 & 3) != 0;
    std::copy(m_scissor, m_scissor + 4, d.scissor);
    d.first = (uint32_t)s.vertices.size();
    s.draws.push_back(std::move(d));
    return s.draws.back();
}

void Display::tile_coordinates(int tile, const SceneTexture *picture, float s, float t, float out[2]) const
{
    if (picture == nullptr) {
        out[0] = out[1] = 0;
        return;
    }
    const Tile &k = m_tiles[tile];
    const auto shifted = [](float v, int shift) { return shift == 0 ? v : shift <= 10 ? v / (float)(1 << shift) : v * (float)(1 << (16 - shift)); };
    out[0] = (shifted(s, k.shiftS) - (float)k.sl / 4) / (float)picture->width;
    out[1] = (shifted(t, k.shiftT) - (float)k.tl / 4) / (float)picture->height;
}

void Display::triangle(int a, int b, int c0)
{
    if (a >= 80 || b >= 80 || c0 >= 80) return;
    const Vertex *v[3] = { &m_vertices[a], &m_vertices[b], &m_vertices[c0] };
    const uint32_t cull = m_geometry & (GEO_CULL_BACK | GEO_CULL_FRONT);
    if (cull == (GEO_CULL_BACK | GEO_CULL_FRONT)) return;
    Scene &s = scene();
    if (std::abs(m_viewScale[0]) * 2 < (float)s.width * 0.95f || std::abs(m_viewScale[1]) * 2 < (float)s.height * 0.95f) {
        // Only a part of the screen: all of it outside of that
        int out[4] = {};
        for (const Vertex *p : v) out[0] += p->x < -p->w, out[1] += p->x > p->w, out[2] += p->y < -p->w, out[3] += p->y > p->w;
        if (out[0] == 3 || out[1] == 3 || out[2] == 3 || out[3] == 3) return;
    }
    const bool begins = m_changed || s.draws.empty() || s.draws.back().kind != SceneDraw::TRIANGLES;
    SceneDraw &d = draw(SceneDraw::TRIANGLES);
    if (begins) {
        const bool two = (m_high >> 20 & 3) == 1;
        for (int i = 0; i < 2; i++) {
            if (m_textureOn && uses_texture(i)) d.texture[i] = texture((m_textureTile + (two || i == 0 ? i : 0)) & 7);
        }
        const bool z = (m_geometry & GEO_ZBUFFER) != 0;
        d.zTest = z && (m_low & 0x10);
        d.zWrite = z && (m_low & 0x20);
        // z is a straight line over w, for every point that this projection makes
        const Matrix &p = m_projection;
        const float length = p[0][3] * p[0][3] + p[1][3] * p[1][3] + p[2][3] * p[2][3];
        const float sz = m_viewScale[2] / 1023, tz = m_viewMiddle[2] / 1023;
        d.flat = length < 1e-12f;
        // Whoever draws it leaves out what can't be seen: that may be another one a moment later
        if (cull) d.side = cull == GEO_CULL_BACK ? 1 : -1;
        if (!d.flat) {
            const float k = (p[0][2] * p[0][3] + p[1][2] * p[1][3] + p[2][2] * p[2][3]) / length;
            d.za = k * sz + tz;
            d.zb = (p[3][2] - k * p[3][3]) * sz;
        }
    }
    const int which[3] = { a, b, c0 };
    for (int i = 0; i < 3; i++) {
        const Vertex *p = v[i];
        SceneVertex o;
        o.point = point_of(s, which[i]);
        o.z = m_low & 4 ? m_primDepth * p->w : (p->z * m_viewScale[2] + p->w * m_viewMiddle[2]) / 1023; // or the same depth for all of it
        const float whole = m_high & 0x80000 ? 1.0f : 0.5f; // without perspective they are twice as large
        tile_coordinates(m_textureTile, d.texture[0].get(), p->s * whole, p->t * whole, o.u[0]);
        tile_coordinates((m_textureTile + 1) & 7, d.texture[1].get(), p->s * whole, p->t * whole, o.u[1]);
        const Vertex &shade = m_geometry & GEO_SMOOTH ? *p : *v[0];
        std::copy(shade.color, shade.color + 4, o.color);
        if (m_geometry & GEO_FOG) o.color[3] = p->color[3];
        s.vertices.push_back(o);
    }
    d.count = (uint32_t)s.vertices.size() - d.first;
}

uint32_t Display::point_of(Scene &s, int vertex)
{
    Place &p = m_places[vertex];
    if (p.era == m_era) return p.point;
    const Load alone = { mix(4, (uint64_t)vertex), 4, vertex, 1 };
    const Load &load = p.load >= 0 ? m_loads[(size_t)p.load] : alone;
    const float hw = (float)s.width / 2, hh = (float)s.height / 2;
    s.runs.push_back({ load.key, load.kind, (uint32_t)s.points.size(), (uint32_t)load.count });
    const int32_t which = p.load;
    for (int i = load.first; i < load.first + load.count; i++) {
        ScenePoint o = {};
        if (m_places[i].load == which) {
            const Vertex &v = m_vertices[i];
            o.x = (v.x * m_viewScale[0] + v.w * m_viewMiddle[0]) / hw - v.w;
            o.y = v.w - (v.w * m_viewMiddle[1] - v.y * m_viewScale[1]) / hh;
            o.w = v.w;
            m_places[i].era = m_era;
            m_places[i].point = (uint32_t)s.points.size();
        }
        s.points.push_back(o);
    }
    return p.point;
}

// Two triangles. x and y: from the left to the right, then the same further down
void Display::add_quad(Scene &s, SceneDraw &d, const float x[4], const float y[4], const SceneVertex v[4], uint64_t key)
{
    const uint32_t first = (uint32_t)s.points.size();
    const uint64_t size = mix((uint64_t)std::lround(std::abs(x[3] - x[0]) * 2048), (uint64_t)std::lround(std::abs(y[3] - y[0]) * 2048));
    s.runs.push_back({ mix(key, 5), mix(size, 5), first, 4 });
    for (int i = 0; i < 4; i++) s.points.push_back({ x[i], y[i], 1 });
    for (const int i : { 0, 1, 2, 2, 1, 3 }) {
        s.vertices.push_back(v[i]);
        s.vertices.back().point = first + (uint32_t)i;
    }
    d.count = 6;
}

void Display::rectangle(float x0, float y0, float x1, float y1, int tile, float s, float t, float dsdx, float dtdy, bool flip)
{
    const int cycle = (int)(m_high >> 20 & 3);
    if (cycle >= 2) { // these include the last line and column
        x1 += 1, y1 += 1;
        if (cycle == 2) dsdx /= 4;
    }
    if (x1 <= x0 || y1 <= y0) return;
    m_changed = true;
    Scene &sc = scene();
    SceneDraw &d = draw(SceneDraw::TRIANGLES);
    for (int i = 0; i < 2; i++) {
        if (uses_texture(i)) d.texture[i] = texture((tile + i) & 7);
    }
    d.flat = true;
    d.zTest = cycle < 2 && (m_low & 0x10) != 0;
    d.zWrite = cycle < 2 && (m_low & 0x20) != 0;
    const float hw = (float)sc.width / 2, hh = (float)sc.height / 2;
    SceneVertex v[4] = {};
    float x[4], y[4];
    for (int i = 0; i < 4; i++) {
        const float dx = i & 1 ? x1 - x0 : 0, dy = i & 2 ? y1 - y0 : 0;
        const float u = s + (flip ? dy : dx) * dsdx, w = t + (flip ? dx : dy) * dtdy;
        x[i] = (x0 + dx) / hw - 1, y[i] = 1 - (y0 + dy) / hh;
        v[i].z = m_low & 4 ? m_primDepth : 0;
        tile_coordinates(tile, d.texture[0].get(), u, w, v[i].u[0]);
        tile_coordinates((tile + 1) & 7, d.texture[1].get(), u, w, v[i].u[1]);
    }
    add_quad(sc, d, x, y, v, d.texture[0] != nullptr ? d.texture[0]->key : 6);
    m_changed = true;
}

void Display::fill(uint32_t w0, uint32_t w1)
{
    float x1 = (float)(w0 >> 12 & 0xFFF) / 4, y1 = (float)(w0 & 0xFFF) / 4;
    const float x0 = (float)(w1 >> 12 & 0xFFF) / 4, y0 = (float)(w1 & 0xFFF) / 4;
    const int cycle = (int)(m_high >> 20 & 3);
    if (cycle < 2) return rectangle(x0, y0, x1, y1, 0, 0, 0, 0, 0, false);
    x1 += 1, y1 += 1;
    if (m_image == m_depthImage) {
        const auto it = m_targets.find(m_drawnTo);
        if (it == m_targets.end()) m_clearLater = true;
        else clear_depth(*it->second.scene, x0, y0, x1, y1);
        return;
    }
    Scene &sc = scene();
    if (x0 <= 0 && y0 <= 0 && x1 >= (float)sc.width && y1 >= (float)sc.height && m_scissor[0] <= 0 && m_scissor[1] <= 0 && m_scissor[2] >= (float)sc.width - 1
        && m_scissor[3] >= (float)sc.height - 1) {
        sc.vertices.clear(); // nothing that was there before is left
        sc.draws.clear();
        sc.points.clear();
        sc.runs.clear();
        m_era++;
    }
    m_changed = true;
    SceneDraw &d = draw(SceneDraw::FILL);
    d.flat = true;
    d.fill = m_imageSize == 3 ? color_of(m_fillColor) : rgba16(m_fillColor & 0xFFFF);
    const float hw = (float)sc.width / 2, hh = (float)sc.height / 2;
    const SceneVertex v[4] = {};
    float x[4], y[4];
    for (int i = 0; i < 4; i++) x[i] = (i & 1 ? x1 : x0) / hw - 1, y[i] = 1 - (i & 2 ? y1 : y0) / hh;
    add_quad(sc, d, x, y, v, 7);
    m_changed = true;
}

// ---- The memory for textures

void Display::load_block(uint32_t w0, uint32_t w1)
{
    Tile &t = m_tiles[w1 >> 24 & 7];
    const uint32_t sl = w0 >> 12 & 0xFFF, tl = w0 & 0xFFF, sh = w1 >> 12 & 0xFFF, dxt = w1 & 0xFFF;
    t.sl = (uint16_t)sl, t.tl = (uint16_t)tl, t.sh = (uint16_t)sh, t.th = (uint16_t)dxt;
    const uint32_t bytes = ((sh - sl + 1) << m_fromSize) >> 1;
    uint32_t from = m_from + ((sl + tl * m_fromWidth) << m_fromSize >> 1);
    uint32_t line = 0;
    if (t.size == 3) { // red and green are in one half, blue and alpha in the other
        for (uint32_t i = 0; i < bytes / 4 && i < 1024; i++) {
            const uint32_t v = c.read32(from + 4 * i), swap = line >> 11 & 1 ? 1 : 0;
            const uint32_t at = ((t.memory * 4u + i) ^ (swap << 1)) & 0x3FF;
            m_memory[at * 2] = (uint8_t)(v >> 24), m_memory[at * 2 + 1] = (uint8_t)(v >> 16);
            m_memory[0x800 + at * 2] = (uint8_t)(v >> 8), m_memory[0x801 + at * 2] = (uint8_t)v;
            if ((i & 1) == 1) line += dxt;
        }
    }
    else {
        for (uint32_t i = 0; i < (bytes + 7) / 8 && i < 512; i++, from += 8) {
            const uint32_t to = (t.memory + i) * 8 & 0xFFF, swap = line >> 11 & 1 ? 4 : 0;
            for (uint32_t k = 0; k < 8; k++) m_memory[to + (k ^ swap)] = c.read8(from + k);
            line += dxt;
        }
    }
    m_memoryNumber++;
    m_changed = true;
}

void Display::load_tile(uint32_t w0, uint32_t w1)
{
    Tile &t = m_tiles[w1 >> 24 & 7];
    t.sl = w0 >> 12 & 0xFFF, t.tl = w0 & 0xFFF, t.sh = w1 >> 12 & 0xFFF, t.th = w1 & 0xFFF;
    const uint32_t x0 = t.sl >> 2, y0 = t.tl >> 2, x1 = t.sh >> 2, y1 = t.th >> 2;
    for (uint32_t y = y0; y <= y1; y++) {
        uint32_t from = m_from + ((x0 + y * m_fromWidth) << m_fromSize >> 1);
        const uint32_t swap = (y - y0) & 1;
        if (t.size == 3) {
            for (uint32_t x = 0; x <= x1 - x0; x++, from += 4) {
                const uint32_t v = c.read32(from), at = ((t.memory * 4u + (y - y0) * t.line * 4 + x) ^ (swap << 1)) & 0x3FF;
                m_memory[at * 2] = (uint8_t)(v >> 24), m_memory[at * 2 + 1] = (uint8_t)(v >> 16);
                m_memory[0x800 + at * 2] = (uint8_t)(v >> 8), m_memory[0x801 + at * 2] = (uint8_t)v;
            }
            continue;
        }
        const uint32_t bytes = ((x1 - x0 + 1) << m_fromSize) >> 1, to = (t.memory + (y - y0) * t.line) * 8;
        for (uint32_t k = 0; k < ((bytes + 7) & ~7u); k++) m_memory[((to + k) & 0xFFF) ^ (swap << 2)] = c.read8(from + k);
    }
    m_memoryNumber++;
    m_changed = true;
}

void Display::load_palette(uint32_t w0, uint32_t w1)
{
    const Tile &t = m_tiles[w1 >> 24 & 7];
    const uint32_t first = w0 >> 14 & 0x3FF, last = w1 >> 14 & 0x3FF, row = w0 >> 2 & 0x3FF;
    uint32_t from = m_from + (first + row * m_fromWidth) * 2;
    for (uint32_t i = 0; i <= last - first && i < 256; i++, from += 2) {
        const uint32_t v = c.read16(from), to = (t.memory + i) * 8 & 0xFFF;
        for (uint32_t k = 0; k < 8; k += 2) m_memory[to + k] = (uint8_t)(v >> 8), m_memory[to + k + 1] = (uint8_t)v;
    }
    m_memoryNumber++;
    m_changed = true;
}

std::array<uint8_t, 4> Display::texel(const Tile &t, int x, int y) const
{
    const uint32_t base = t.memory * 8u + (uint32_t)y * t.line * 8u, swap = y & 1 ? 4 : 0;
    const auto byte = [&](uint32_t at) { return m_memory[(at & 0xFFF) ^ swap]; };
    const auto half = [&](uint32_t at) { return (uint32_t)byte(at) << 8 | byte(at + 1); };
    const auto gray = [](uint32_t v, uint32_t a) { return std::array<uint8_t, 4> { (uint8_t)v, (uint8_t)v, (uint8_t)v, (uint8_t)a }; };
    const uint32_t mode = m_high >> 14 & 3; // palettes: 2 colors, 3 gray with alpha
    const auto palette = [&](uint32_t i) {
        const uint32_t at = 0x800 + (i & 0xFF) * 8, v = (uint32_t)m_memory[at] << 8 | m_memory[at + 1];
        return mode == 3 ? gray(v >> 8, v & 0xFF) : rgba16(v);
    };
    switch (t.size) {
        case 0: {
            const uint32_t b = byte(base + (uint32_t)x / 2), v = x & 1 ? b & 15 : b >> 4;
            if (t.format == FORMAT_CI || (mode >= 2 && t.format == FORMAT_RGBA)) return palette(t.palette * 16u + v);
            if (t.format == FORMAT_IA) return gray((v >> 1) * 255 / 7, v & 1 ? 255 : 0);
            return gray(v * 17, v * 17);
        }
        case 1: {
            const uint32_t v = byte(base + (uint32_t)x);
            if (t.format == FORMAT_CI || (mode >= 2 && t.format == FORMAT_RGBA)) return palette(v);
            if (t.format == FORMAT_IA) return gray((v >> 4) * 17, (v & 15) * 17);
            return gray(v, v);
        }
        case 2: {
            const uint32_t v = half(base + (uint32_t)x * 2);
            if (t.format == FORMAT_IA) return gray(v >> 8, v & 0xFF);
            return rgba16(v);
        }
        default: {
            const uint32_t at = ((t.memory * 4u + (uint32_t)y * t.line * 4u + (uint32_t)x) ^ (y & 1 ? 2 : 0)) & 0x3FF;
            return { m_memory[at * 2], m_memory[at * 2 + 1], m_memory[0x800 + at * 2], m_memory[0x801 + at * 2] };
        }
    }
}

std::shared_ptr<const SceneTexture> Display::texture(int index)
{
    const Tile &t = m_tiles[index];
    const uint64_t tile = mix(mix(mix((uint64_t)t.format | t.size << 4 | t.palette << 8 | t.cms << 12 | t.cmt << 14 | (uint64_t)t.maskS << 16 | (uint64_t)t.maskT << 20
                                          | (uint64_t)t.line << 24 | (uint64_t)t.memory << 34 | (uint64_t)(m_high >> 14 & 3) << 44, t.sl & 3u),
                                  (uint64_t)(((t.sh >> 2) - (t.sl >> 2)) & 0x3FF) | (uint64_t)(((t.th >> 2) - (t.tl >> 2)) & 0x3FF) << 16), 7);
    Known &known = m_known[index];
    if (known.picture && known.memory == m_memoryNumber && known.tile == tile) return known.picture;

    SceneTexture p;
    const auto size = [](int from, int to, int mask, int how, SceneWrap &wrap) {
        const int whole = ((to >> 2) - (from >> 2)) + 1;
        if (mask == 0 || (how & 2)) {
            wrap = WRAP_CLAMP;
            return std::clamp(whole, 1, 1024);
        }
        wrap = how & 1 ? WRAP_MIRROR : WRAP_REPEAT;
        return 1 << std::min(mask, 10);
    };
    p.width = size(t.sl, t.sh, t.maskS, t.cms, p.s);
    p.height = size(t.tl, t.th, t.maskT, t.cmt, p.t);

    // What it is made of
    uint64_t key = tile;
    const uint32_t row = t.size == 3 ? t.line * 16u : t.line * 8u;
    const int rows = t.maskT ? std::min(p.height, 1 << t.maskT) : p.height;
    const uint32_t bytes = std::min<uint32_t>(std::max<uint32_t>(row * (uint32_t)rows, 8), 4096);
    for (uint32_t i = 0; i < bytes; i += 8) {
        uint64_t v;
        std::memcpy(&v, &m_memory[(t.memory * 8u + i) & 0xFF8], 8);
        key = mix(key, v);
    }
    if (t.size == 3) {
        for (uint32_t i = 0; i < 4096; i += 8) {
            uint64_t v;
            std::memcpy(&v, &m_memory[i], 8);
            key = mix(key, v);
        }
    }
    if (t.size < 2 && (t.format == FORMAT_CI || t.format == FORMAT_RGBA)) {
        const uint32_t from = t.size == 0 ? t.palette * 16u : 0, number = t.size == 0 ? 16 : 256;
        for (uint32_t i = 0; i < number; i++) key = mix(key, (uint64_t)m_memory[0x800 + (from + i) * 8] << 8 | m_memory[0x801 + (from + i) * 8]);
    }
    auto it = m_textures.find(key);
    if (it == m_textures.end()) {
        p.key = key;
        p.rgba.resize(4 * (size_t)p.width * (size_t)p.height);
        const auto wrap = [](int v, int mask, int how) {
            if (mask == 0) return v;
            const int n = 1 << mask;
            if ((how & 1) && (v & n)) v = ~v;
            return v & (n - 1);
        };
        for (int y = 0; y < p.height; y++) {
            for (int x = 0; x < p.width; x++) {
                const auto v = texel(t, wrap(x, t.maskS, p.s == WRAP_CLAMP ? t.cms : 0), wrap(y, t.maskT, p.t == WRAP_CLAMP ? t.cmt : 0));
                std::copy(v.begin(), v.end(), &p.rgba[4 * ((size_t)y * (size_t)p.width + (size_t)x)]);
            }
        }
        if (m_textures.size() > 4096) m_textures.clear();
        it = m_textures.emplace(key, std::make_shared<const SceneTexture>(std::move(p))).first;
    }
    known = { m_memoryNumber, tile, it->second };
    return it->second;
}

// ---- Sprites, with their own microcode

void Display::sprite_load(uint32_t a)
{
    const uint32_t type = c.read32(a), image = segmented(c.read32(a + 4)), at = c.read16(a + 8);
    const uint32_t number = c.read16(a + 10), line = c.read16(a + 12);
    m_from = image;
    if (type == 0x00000030) { // a palette
        for (uint32_t i = 0; i <= number; i++) {
            const uint32_t v = c.read16(image + 2 * i), to = (at + i) * 8 & 0xFFF;
            for (uint32_t k = 0; k < 8; k += 2) m_memory[to + k] = (uint8_t)(v >> 8), m_memory[to + k + 1] = (uint8_t)v;
        }
    }
    else if (type == 0x00001033) { // all at once
        uint32_t swap = 0;
        for (uint32_t i = 0; i <= number; i++) {
            for (uint32_t k = 0; k < 8; k++) m_memory[((at + i) * 8 & 0xFFF) + (k ^ (swap >> 11 & 1 ? 4 : 0))] = c.read8(image + 8 * i + k);
            swap += line;
        }
    }
    else { // line by line
        const uint32_t words = (number + 1) / 4, rows = (line + 1) / 4;
        for (uint32_t y = 0; y < rows; y++) {
            for (uint32_t k = 0; k < words * 8; k++) m_memory[(((at + y * words) * 8 + k) & 0xFFF) ^ (y & 1 ? 4 : 0)] = c.read8(image + (y * words * 8) + k);
        }
    }
    m_memoryNumber++;
    m_changed = true;
}

void Display::sprite(uint32_t a, int kind) // 0 a rectangle, 1 one that can be turned, 2 one that moves with the matrix
{
    const float ox = (float)(int16_t)c.read16(a) / 4, scaleW = (float)c.read16(a + 2) / 1024, iw = (float)c.read16(a + 4) / 32;
    const float oy = (float)(int16_t)c.read16(a + 8) / 4, scaleH = (float)c.read16(a + 10) / 1024, ih = (float)c.read16(a + 12) / 32;
    if (scaleW <= 0 || scaleH <= 0) return;
    Tile &t = m_tiles[0];
    t = {};
    t.line = c.read16(a + 16), t.memory = c.read16(a + 18);
    t.format = c.read8(a + 20), t.size = c.read8(a + 21), t.palette = c.read8(a + 22);
    const uint8_t flags = c.read8(a + 23);
    t.sh = (uint16_t)(((int)std::ceil(iw) - 1) * 4), t.th = (uint16_t)(((int)std::ceil(ih) - 1) * 4);
    t.cms = t.cmt = 2;
    m_changed = true;
    Scene &sc = scene();
    SceneDraw &d = draw(SceneDraw::TRIANGLES);
    d.texture[0] = texture(0);
    d.flat = true;
    const float hw = (float)sc.width / 2, hh = (float)sc.height / 2;
    SceneVertex v[4] = {};
    float cx[4], cy[4];
    for (int i = 0; i < 4; i++) {
        const float px = ox + (i & 1 ? iw / scaleW : 0), py = oy + (i & 2 ? ih / scaleH : 0);
        float x = px, y = py;
        if (kind == 1) x = m_sprite[0] * px + m_sprite[1] * py + m_sprite[4], y = m_sprite[2] * px + m_sprite[3] * py + m_sprite[5];
        if (kind == 2) x = px / m_sprite[6] + m_sprite[4], y = py / m_sprite[7] + m_sprite[5];
        cx[i] = x / hw - 1, cy[i] = 1 - y / hh;
        v[i].u[0][0] = ((i & 1) != 0) != ((flags & 1) != 0) ? iw / (float)d.texture[0]->width : 0;
        v[i].u[0][1] = ((i & 2) != 0) != ((flags & 16) != 0) ? ih / (float)d.texture[0]->height : 0;
    }
    add_quad(sc, d, cx, cy, v, d.texture[0]->key);
    m_changed = true;
}

void Display::background(uint32_t a, bool copy)
{
    const float ix = (float)c.read16(a) / 32, iw = (float)c.read16(a + 2) / 4, fx = (float)(int16_t)c.read16(a + 4) / 4, fw = (float)c.read16(a + 6) / 4;
    const float iy = (float)c.read16(a + 8) / 32, ih = (float)c.read16(a + 10) / 4, fy = (float)(int16_t)c.read16(a + 12) / 4, fh = (float)c.read16(a + 14) / 4;
    const uint32_t image = segmented(c.read32(a + 16));
    const int format = c.read8(a + 21), size = c.read8(a + 22 - 0);
    const uint32_t palette = c.read16(a + 24);
    const float scaleW = copy ? 1 : (float)c.read16(a + 28) / 1024, scaleH = copy ? 1 : (float)c.read16(a + 30) / 1024;
    // The whole picture at once, without going through the small memory
    SceneTexture p;
    p.width = std::clamp((int)iw, 1, 1024), p.height = std::clamp((int)ih, 1, 1024);
    p.s = p.t = WRAP_REPEAT;
    p.rgba.resize(4 * (size_t)p.width * (size_t)p.height);
    uint64_t key = mix(image, (uint64_t)p.width << 32 | (uint64_t)p.height << 8 | (uint64_t)size);
    const uint32_t stride = (((uint32_t)p.width << size >> 1) + 7) & ~7u;
    for (int y = 0; y < p.height; y++) {
        for (int x = 0; x < p.width; x++) {
            const uint32_t at = image + (uint32_t)y * stride + ((uint32_t)x << size >> 1);
            std::array<uint8_t, 4> v;
            const auto of_palette = [&](uint32_t i) {
                const uint32_t w = 0x800 + (i & 0xFF) * 8;
                return rgba16((uint32_t)m_memory[w] << 8 | m_memory[w + 1]);
            };
            switch (size) {
                case 0: {
                    const uint32_t b = c.read8(at), n = x & 1 ? b & 15 : b >> 4;
                    v = of_palette(palette * 16 + n);
                    break;
                }
                case 1: v = format == FORMAT_CI ? of_palette(c.read8(at)) : std::array<uint8_t, 4> { c.read8(at), c.read8(at), c.read8(at), c.read8(at) }; break;
                case 2: v = rgba16(c.read16(at)); break;
                default: v = color_of(c.read32(at)); break;
            }
            std::copy(v.begin(), v.end(), &p.rgba[4 * ((size_t)y * (size_t)p.width + (size_t)x)]);
            key = mix(key, (uint64_t)v[0] << 24 | (uint64_t)v[1] << 16 | (uint64_t)v[2] << 8 | v[3]);
        }
    }
    p.key = key;
    m_changed = true;
    Scene &sc = scene();
    SceneDraw &d = draw(SceneDraw::TRIANGLES);
    auto it = m_textures.find(key);
    if (it == m_textures.end()) it = m_textures.emplace(key, std::make_shared<const SceneTexture>(std::move(p))).first;
    d.texture[0] = it->second;
    d.flat = true;
    const float hw = (float)sc.width / 2, hh = (float)sc.height / 2;
    SceneVertex v[4] = {};
    float cx[4], cy[4];
    for (int i = 0; i < 4; i++) {
        const float x = i & 1 ? fw : 0, y = i & 2 ? fh : 0;
        cx[i] = (fx + x) / hw - 1, cy[i] = 1 - (fy + y) / hh;
        v[i].u[0][0] = (ix + x * scaleW) / (float)d.texture[0]->width;
        v[i].u[0][1] = (iy + y * scaleH) / (float)d.texture[0]->height;
    }
    add_quad(sc, d, cx, cy, v, d.texture[0]->key);
    m_changed = true;
}

void Display::sprites(uint32_t w0, uint32_t w1)
{
    const uint32_t a = segmented(w1);
    switch (w0 >> 24) {
        case 0x01: return sprite(a, 0);
        case 0x02: return sprite(a, 1);
        case 0x05: return sprite_load(a);
        case 0x06: sprite_load(a); return sprite(a + 24, 1);
        case 0x07: sprite_load(a); return sprite(a + 24, 0);
        case 0x08: sprite_load(a); return sprite(a + 24, 2);
        case 0x09: return background(a, false);
        case 0x0A: return background(a, true);
        case 0x0B: return;
        case 0xDC:
            if ((w0 & 0xFFFF) == 0) { // the whole matrix
                for (uint32_t i = 0; i < 4; i++) m_sprite[i] = (float)(int32_t)c.read32(a + 4 * i) / 65536;
                m_sprite[4] = (float)(int16_t)c.read16(a + 16) / 4, m_sprite[5] = (float)(int16_t)c.read16(a + 18) / 4;
                m_sprite[6] = (float)c.read16(a + 20) / 1024, m_sprite[7] = (float)c.read16(a + 22) / 1024;
            }
            else {
                m_sprite[4] = (float)(int16_t)c.read16(a) / 4, m_sprite[5] = (float)(int16_t)c.read16(a + 2) / 4;
                m_sprite[6] = (float)c.read16(a + 4) / 1024, m_sprite[7] = (float)c.read16(a + 6) / 1024;
            }
            return;
        default: unknown[w0 >> 24 << 16 | 1]++; return;
    }
}

} // namespace partyboard::n64
