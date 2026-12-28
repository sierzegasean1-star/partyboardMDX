#include "screen.hpp"

#include "port/widescreen.h"
#include <dolphin/gx/GXAurora.h>
#include <dolphin/mtx.h>

#include <algorithm>
#include <cstring>
#include <unordered_map>

#undef GXSetProjection
extern "C" void GXSetProjection(const void *mtx, GXProjectionType type);

namespace partyboard::n64 {

namespace {
// ---- Textures

struct Loaded {
    std::shared_ptr<const SceneTexture> picture; // the drawing library reads it later
    GXTexObj object;
    uint32_t used;
    bool linear;
};
std::unordered_map<uint64_t, Loaded> g_textures;
uint32_t g_time;

GXTexObj *texture(const std::shared_ptr<const SceneTexture> &t, bool linear)
{
    const auto [it, isNew] = g_textures.try_emplace(t->key * 2 + (linear ? 1 : 0));
    Loaded &l = it->second;
    l.used = g_time;
    if (isNew) {
        l.picture = t;
        static constexpr GXTexWrapMode kWrap[] = { GX_REPEAT, GX_MIRROR, GX_CLAMP };
        GXInitTexObj(&l.object, const_cast<uint8_t *>(t->rgba.data()), (u16)t->width, (u16)t->height, (GXTexFmt)GX_TF_RGBA8_PC, kWrap[t->s], kWrap[t->t], GX_FALSE);
        const GXTexFilter filter = linear ? GX_LINEAR : GX_NEAR;
        GXInitTexObjLOD(&l.object, filter, filter, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    }
    return &l.object;
}

// ---- Colors: (a - b) * c + d, once or twice, becomes a few steps of the GameCube's color mixer

enum Source : uint8_t { ZERO, ONE, COMBINED, TEXTURE0, TEXTURE1, PRIMITIVE, SHADE, ENVIRONMENT, NOISE, LOD, K4, K5, // and the alpha of some of them as a color
    COMBINED_A, TEXTURE0_A, TEXTURE1_A, PRIMITIVE_A, SHADE_A, ENVIRONMENT_A };

struct Formula { Source a, b, c, d; };
struct Rule { Formula color, alpha; };

struct Step { // d + (1 - c) * a + c * b, or d - ...
    Source a = ZERO, b = ZERO, c = ZERO, d = ZERO;
    bool minus = false;
    bool last = false; // d is what the step before this has made, not the result of the first formula
};

int split(const Formula &f, Step out[2])
{
    if (f.c == ZERO || f.a == f.b) {
        out[0] = { ZERO, ZERO, ZERO, f.d };
        return 1;
    }
    if (f.b == ZERO) {
        out[0] = { ZERO, f.a, f.c, f.d };
        return 1;
    }
    if (f.b == f.d) {
        out[0] = { f.b, f.a, f.c, ZERO };
        return 1;
    }
    if (f.a == ZERO) {
        out[0] = { ZERO, f.b, f.c, f.d, true };
        return 1;
    }
    out[0] = { ZERO, f.a, f.c, f.d };
    out[1] = { ZERO, f.b, f.c, ZERO, true, true };
    return 2;
}

bool reads(const Step &s, std::initializer_list<Source> what)
{
    for (const Source w : what) {
        if (s.a == w || s.b == w || s.c == w || s.d == w) return true;
    }
    return false;
}

class Mixer {
public:
    explicit Mixer(const SceneDraw &d);
    void rule(const Rule &r);
    void fog(bool constant);
    void alpha_from(Source s);
    void finish() const;

private:
    void emit(const Step &color, const Step &alpha, bool toSpare, bool fromSpare, bool clamp);
    GXTevColorArg color(Source s, bool spare) const;
    GXTevAlphaArg alpha(Source s, bool spare) const;

    const SceneDraw &m_draw;
    int m_stage = 0;
    bool m_copied = false; // the second texture is in the spare register
};

Mixer::Mixer(const SceneDraw &d)
    : m_draw(d)
{
    GXSetTevColor(GX_TEVREG0, GXColor { d.prim[0], d.prim[1], d.prim[2], d.prim[3] });
    GXSetTevColor(GX_TEVREG1, GXColor { d.env[0], d.env[1], d.env[2], d.env[3] });
    GXSetTevKColor(GX_KCOLOR0, GXColor { d.primLod, d.primLod, d.primLod, d.primLod });
    const u8 k4 = (u8)std::clamp<int>(d.k4, 0, 255), k5 = (u8)std::clamp<int>(d.k5, 0, 255);
    GXSetTevKColor(GX_KCOLOR1, GXColor { k4, k4, k4, k5 });
    GXSetTevKColor(GX_KCOLOR2, GXColor { d.fog[0], d.fog[1], d.fog[2], d.fog[3] });
}

GXTevColorArg Mixer::color(Source s, bool spare) const
{
    switch (s) {
        case ONE: return GX_CC_ONE;
        case COMBINED: return GX_CC_CPREV;
        case TEXTURE0: return GX_CC_TEXC;
        case TEXTURE1: return m_copied ? GX_CC_C2 : GX_CC_TEXC;
        case PRIMITIVE: return GX_CC_C0;
        case SHADE: return GX_CC_RASC;
        case ENVIRONMENT: return GX_CC_C1;
        case NOISE: return GX_CC_HALF;
        case LOD:
        case K4:
        case K5: return GX_CC_KONST;
        case COMBINED_A: return GX_CC_APREV;
        case TEXTURE0_A: return GX_CC_TEXA;
        case TEXTURE1_A: return m_copied ? GX_CC_A2 : GX_CC_TEXA;
        case PRIMITIVE_A: return GX_CC_A0;
        case SHADE_A: return GX_CC_RASA;
        case ENVIRONMENT_A: return GX_CC_A1;
        default: return spare ? GX_CC_C2 : GX_CC_ZERO;
    }
}

GXTevAlphaArg Mixer::alpha(Source s, bool spare) const
{
    switch (s) {
        case ONE:
        case LOD: return GX_CA_KONST;
        case COMBINED: return GX_CA_APREV;
        case TEXTURE0: return GX_CA_TEXA;
        case TEXTURE1: return m_copied ? GX_CA_A2 : GX_CA_TEXA;
        case PRIMITIVE: return GX_CA_A0;
        case SHADE: return GX_CA_RASA;
        case ENVIRONMENT: return GX_CA_A1;
        default: return spare ? GX_CA_A2 : GX_CA_ZERO;
    }
}

void Mixer::emit(const Step &c, const Step &a, bool toSpare, bool fromSpare, bool clamp)
{
    const auto stage = (GXTevStageID)(GX_TEVSTAGE0 + m_stage++);
    const bool second = !m_copied && (reads(c, { TEXTURE1, TEXTURE1_A }) || reads(a, { TEXTURE1 }));
    const auto &t = m_draw.texture[second ? 1 : 0];
    const bool textured = t != nullptr;
    GXSetTevOrder(stage, textured ? second ? GX_TEXCOORD1 : GX_TEXCOORD0 : GX_TEXCOORD_NULL, textured ? second ? GX_TEXMAP1 : GX_TEXMAP0 : GX_TEXMAP_NULL, GX_COLOR0A0);
    const auto of_color = [&](Source s) {
        const GXTevColorArg v = color(s, false);
        return !textured && (v == GX_CC_TEXC || v == GX_CC_TEXA) ? GX_CC_ONE : v;
    };
    const auto of_alpha = [&](Source s) {
        const GXTevAlphaArg v = alpha(s, false);
        return !textured && v == GX_CA_TEXA ? GX_CA_KONST : v;
    };
    if (reads(c, { K4 })) GXSetTevKColorSel(stage, GX_TEV_KCSEL_K1);
    else if (reads(c, { K5 })) GXSetTevKColorSel(stage, GX_TEV_KCSEL_K1_A);
    else GXSetTevKColorSel(stage, GX_TEV_KCSEL_K0);
    GXSetTevKAlphaSel(stage, reads(a, { LOD }) ? GX_TEV_KASEL_K0_A : GX_TEV_KASEL_1);
    GXSetTevColorIn(stage, of_color(c.a), of_color(c.b), of_color(c.c), c.last ? fromSpare ? GX_CC_C2 : GX_CC_CPREV : of_color(c.d));
    GXSetTevAlphaIn(stage, of_alpha(a.a), of_alpha(a.b), of_alpha(a.c), a.last ? fromSpare ? GX_CA_A2 : GX_CA_APREV : of_alpha(a.d));
    const GXTevRegID to = toSpare ? GX_TEVREG2 : GX_TEVPREV;
    GXSetTevColorOp(stage, c.minus ? GX_TEV_SUB : GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, clamp ? GX_TRUE : GX_FALSE, to);
    GXSetTevAlphaOp(stage, a.minus ? GX_TEV_SUB : GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, clamp ? GX_TRUE : GX_FALSE, to);
    GXSetTevDirect(stage);
    GXSetTevSwapMode(stage, GX_TEV_SWAP0, GX_TEV_SWAP0);
}

void Mixer::rule(const Rule &r)
{
    Step c[2], a[2];
    const int nc = split(r.color, c), na = split(r.alpha, a), n = std::max(nc, na);
    if (nc < n) c[1] = { ZERO, ZERO, ZERO, ZERO, false, true };
    if (na < n) a[1] = { ZERO, ZERO, ZERO, ZERO, false, true };
    if (!m_copied && m_draw.texture[0] != nullptr && m_draw.texture[1] != nullptr) {
        bool both = false;
        for (int i = 0; i < n; i++) {
            both |= (reads(c[i], { TEXTURE0, TEXTURE0_A }) || reads(a[i], { TEXTURE0 })) && (reads(c[i], { TEXTURE1, TEXTURE1_A }) || reads(a[i], { TEXTURE1 }));
        }
        if (both && m_stage == 0) {
            // Only one texture for each step, so one of them goes first
            emit({ ZERO, ZERO, ZERO, TEXTURE1 }, { ZERO, ZERO, ZERO, TEXTURE1 }, true, false, true);
            m_copied = true;
        }
    }
    const bool later = n == 2 && (reads(c[1], { COMBINED, COMBINED_A }) || reads(a[1], { COMBINED }));
    const bool spare = later && !m_copied;
    for (int i = 0; i < n; i++) emit(c[i], a[i], spare && i == 0, spare && i == 1, i == n - 1);
}

void Mixer::fog(bool constant)
{
    const auto stage = (GXTevStageID)(GX_TEVSTAGE0 + m_stage++);
    GXSetTevOrder(stage, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevKColorSel(stage, GX_TEV_KCSEL_K2);
    if (constant) { // as much of it everywhere
        const float f = (float)m_draw.fog[3] / 255;
        GXSetTevKColor(GX_KCOLOR3, GXColor { m_draw.fog[3], m_draw.fog[3], m_draw.fog[3], 255 });
        GXSetTevColor(GX_TEVREG2, GXColor { (u8)((float)m_draw.fog[0] * f), (u8)((float)m_draw.fog[1] * f), (u8)((float)m_draw.fog[2] * f), 255 });
        GXSetTevKColorSel(stage, GX_TEV_KCSEL_K3);
        GXSetTevColorIn(stage, GX_CC_CPREV, GX_CC_ZERO, GX_CC_KONST, GX_CC_C2);
    }
    else GXSetTevColorIn(stage, GX_CC_CPREV, GX_CC_KONST, GX_CC_RASA, GX_CC_ZERO);
    GXSetTevAlphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
    GXSetTevColorOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevDirect(stage);
    GXSetTevSwapMode(stage, GX_TEV_SWAP0, GX_TEV_SWAP0);
}

void Mixer::alpha_from(Source s)
{
    emit({ ZERO, ZERO, ZERO, COMBINED }, { ZERO, ZERO, ZERO, s }, false, false, true);
}

void Mixer::finish() const
{
    GXSetNumTevStages((u8)m_stage);
    GXSetNumIndStages(0);
    GXSetNumChans(1);
    const bool one = m_draw.texture[0] != nullptr, two = m_draw.texture[1] != nullptr;
    GXSetNumTexGens(two ? 2 : one ? 1 : 0);
    if (one) GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    if (two) GXSetTexCoordGen2(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
}

Rule rule_of(uint64_t combine, int step)
{
    static constexpr Source A[16] = { COMBINED, TEXTURE0, TEXTURE1, PRIMITIVE, SHADE, ENVIRONMENT, ONE, NOISE };
    static constexpr Source B[16] = { COMBINED, TEXTURE0, TEXTURE1, PRIMITIVE, SHADE, ENVIRONMENT, ZERO, K4 };
    static constexpr Source C[32] = { COMBINED, TEXTURE0, TEXTURE1, PRIMITIVE, SHADE, ENVIRONMENT, ZERO, COMBINED_A, TEXTURE0_A, TEXTURE1_A, PRIMITIVE_A, SHADE_A,
        ENVIRONMENT_A, ZERO, LOD, K5 };
    static constexpr Source D[8] = { COMBINED, TEXTURE0, TEXTURE1, PRIMITIVE, SHADE, ENVIRONMENT, ONE, ZERO };
    static constexpr Source E[8] = { ZERO, TEXTURE0, TEXTURE1, PRIMITIVE, SHADE, ENVIRONMENT, LOD, ZERO };
    const uint32_t hi = (uint32_t)(combine >> 32), lo = (uint32_t)combine;
    if (step == 0) return { { A[hi >> 20 & 15], B[lo >> 28 & 15], C[hi >> 15 & 31], D[lo >> 15 & 7] }, { D[hi >> 12 & 7], D[lo >> 12 & 7], E[hi >> 9 & 7], D[lo >> 9 & 7] } };
    return { { A[hi >> 5 & 15], B[lo >> 24 & 15], C[hi & 31], D[lo >> 6 & 7] }, { D[lo >> 21 & 7], D[lo >> 3 & 7], E[lo >> 18 & 7], D[lo & 7] } };
}

void exchange(Formula &f) // the second step sees the two textures the other way round
{
    for (Source *s : { &f.a, &f.b, &f.c, &f.d }) {
        switch (*s) {
            case TEXTURE0: *s = TEXTURE1; break;
            case TEXTURE1: *s = TEXTURE0; break;
            case TEXTURE0_A: *s = TEXTURE1_A; break;
            case TEXTURE1_A: *s = TEXTURE0_A; break;
            default: break;
        }
    }
}

void only_first(Formula &f)
{
    for (Source *s : { &f.a, &f.b, &f.c, &f.d }) {
        if (*s == TEXTURE1) *s = TEXTURE0;
        if (*s == TEXTURE1_A) *s = TEXTURE0_A;
    }
}

void colors(const SceneDraw &d)
{
    Mixer m(d);
    const int cycle = (int)(d.modeHigh >> 20 & 3);
    const uint32_t low = d.modeLow;
    if (cycle == 2) { // a copy of the texture
        m.rule({ { ZERO, ZERO, ZERO, TEXTURE0 }, { ZERO, ZERO, ZERO, TEXTURE0 } });
        m.finish();
        GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
        GXSetAlphaCompare(GX_GEQUAL, low & 3 ? 128 : 1, GX_AOP_AND, GX_ALWAYS, 0);
        return;
    }
    const bool two = cycle == 1;
    for (int i = two ? 0 : 1; i < 2; i++) {
        Rule r = rule_of(d.combine, i);
        if (two && i == 1) {
            exchange(r.color);
            exchange(r.alpha);
        }
        if (d.texture[1] == nullptr) {
            only_first(r.color);
            only_first(r.alpha);
        }
        m.rule(r);
    }
    // How it goes together with what is there: p * a + m * b, where p and m are 0 this color, 1 the picture, 2 and 3 fixed ones
    struct Blend { uint32_t p, a, m, b; };
    const auto blend = [&](int i) { return Blend { low >> (30 - 2 * i) & 3, low >> (26 - 2 * i) & 3, low >> (22 - 2 * i) & 3, low >> (18 - 2 * i) & 3 }; };
    if (two) {
        const Blend f = blend(0);
        if (f.p == 3 && f.m == 0 && f.b == 0 && (f.a == 1 || f.a == 2)) m.fog(f.a == 1);
    }
    const Blend e = blend(two ? 1 : 0);
    const bool mixes = (low & 0x4000) != 0 && e.m == 1 && !((low & 0x3000) == 0x2000 && e.a == 0);
    GXBlendFactor from = GX_BL_ONE, to = GX_BL_ZERO;
    if (mixes) {
        if (e.a == 2) m.alpha_from(SHADE);
        if (e.a == 1) m.alpha_from(ONE);
        from = e.a == 3 ? GX_BL_ZERO : GX_BL_SRCALPHA;
        to = e.b == 0 ? GX_BL_INVSRCALPHA : e.b == 3 ? GX_BL_ZERO : GX_BL_ONE;
    }
    else if ((low & 0x4000) == 0 && two == false && e.p == 3) m.fog(true);
    m.finish();
    GXSetBlendMode(mixes ? GX_BM_BLEND : GX_BM_NONE, from, to, GX_LO_COPY);
    int least = 0;
    if ((low & 3) == 1 && (low & 0x3000) != 0x2000) least = d.blend[3]; // otherwise it goes by what part of a dot is covered
    if (low & 0x1000) least = std::max(least, mixes ? 8 : 100);
    GXSetAlphaCompare(least > 0 ? GX_GEQUAL : GX_ALWAYS, (u8)least, GX_AOP_AND, GX_ALWAYS, 0);
}

struct Corner { // as the drawing library gets them
    float x, y, z;
    uint8_t color[4];
    float u[4];
};
} // namespace

// Whether a triangle can be seen from the side that it shows, and any of it may be on the screen
static bool visible(const ScenePoint &a, const ScenePoint &b, const ScenePoint &c, int side)
{
    if (side != 0) { // also right with some of it behind the camera
        const float area = a.x * (b.y * c.w - c.y * b.w) - a.y * (b.x * c.w - c.x * b.w) + a.w * (b.x * c.y - c.x * b.y);
        if (side > 0 ? !(area > 0) : area > 0) return false;
    }
    return !((a.x < -a.w && b.x < -b.w && c.x < -c.w) || (a.x > a.w && b.x > b.w && c.x > c.w) || (a.y < -a.w && b.y < -b.w && c.y < -c.w)
        || (a.y > a.w && b.y > b.w && c.y > c.w) || (a.w <= 0.0001f && b.w <= 0.0001f && c.w <= 0.0001f));
}

void draw_scene(const SceneMotion &motion, float bright, const ScreenArea *area)
{
    static const Scene nothing;
    const Scene &scene = motion.scene() != nullptr ? *motion.scene() : nothing;
    g_time++;
    const float wide = partyboard_wide();
    // The outer border isn't meant to be seen: every television hides some of it
    const float crop = 8, w = (float)scene.width, h = (float)scene.height, bx = crop * w / 320, by = crop * 0.75f * h / 240;
    const ScreenArea place_ = area != nullptr ? *area : ScreenArea {};
    // Half of the whole old picture on the screen, and its middle
    const float half = std::max(place_.width / 2, place_.height / 2 * 4 / 3) * w / (w - 2 * bx), halfDown = half * 3 / 4;
    const float middle = place_.x + place_.width / 2, middleDown = place_.y + place_.height / 2;
    const auto to_x = [&](float x) { return 320 + (x - 320) / wide; }; // of the screen, which may be wider
    const float growX = half / 320 / wide, growY = halfDown / 240, moveX = (middle - 320) / 320 / wide, moveY = -(middleDown - 240) / 240;

    GXSetViewport(0, 0, 640, 480, 0, 1);
    GXSetCullMode(GX_CULL_NONE);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_FALSE);
    GXSetDither(GX_FALSE);
    GXSetFog(GX_FOG_NONE, 0, 0, 0, 0, GXColor {});
    GXSetZCompLoc(GX_FALSE);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_TEX_ST, GX_F32, 0);
    Mtx place;
    MTXIdentity(place);
    GXLoadPosMtxImm(place, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);

    const auto begin = [&](const SceneDraw &d, uint32_t count, const Corner *way) {
        Mtx44 p = {};
        p[0][0] = growX;
        p[1][1] = growY;
        p[0][d.flat ? 3 : 2] = d.flat ? moveX : -moveX;
        p[1][d.flat ? 3 : 2] = d.flat ? moveY : -moveY;
        if (d.flat) {
            p[2][2] = 1;
            p[2][3] = -1;
            p[3][3] = 1;
        }
        else {
            const bool near_ = (d.modeLow >> 10 & 3) == 3 && d.zTest; // lies on what is there already
            p[2][2] = 1 - d.za + (near_ ? 0.0004f : 0);
            p[2][3] = d.zb;
            p[3][2] = -1;
        }
        GXSetProjection(p, d.flat ? GX_ORTHOGRAPHIC : GX_PERSPECTIVE);
        AuroraSetDrawMovement(way, way != nullptr ? count : 0, sizeof(Corner) / 4, 1 << 3);
        GXBegin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
    };
    const ScenePoint *const from = motion.from().data(), *const to = motion.to().data();
    const auto corner = [](const SceneDraw &d, const SceneVertex &v, const ScenePoint &p, const SceneMotion::Look &l) {
        Corner c;
        if (d.flat) c.x = p.x / p.w, c.y = p.y / p.w, c.z = v.z / p.w;
        else c.x = p.x, c.y = p.y, c.z = -p.w;
        std::copy_n(l.color, 4, c.color);
        std::copy_n(&l.u[0][0], 4, c.u);
        return c;
    };
    const auto plain = [&](GXColor color) {
        GXSetNumTevStages(1);
        GXSetNumTexGens(0);
        GXSetNumIndStages(0);
        GXSetTevColor(GX_TEVREG0, color);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevDirect(GX_TEVSTAGE0);
        GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
        GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    };
    const float edges[4] = { area != nullptr ? to_x(place_.x) : 0, place_.y, area != nullptr ? to_x(place_.x + place_.width) : 640, place_.y + place_.height };
    const auto cover = [&](GXColor color, float z) { // all of the place, on the whole screen with its sides
        GXSetScissor((u32)edges[0], (u32)edges[1], (u32)(edges[2] - edges[0] + 0.5f), (u32)(edges[3] - edges[1] + 0.5f));
        plain(color);
        GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
        Mtx44 p = {};
        p[0][0] = p[1][1] = p[3][3] = p[2][2] = 1;
        p[2][3] = -1;
        GXSetProjection(p, GX_ORTHOGRAPHIC);
        AuroraSetDrawMovement(nullptr, 0, 0, 0);
        GXBegin(GX_TRIANGLES, GX_VTXFMT0, 6);
        for (const int i : { 0, 1, 2, 2, 1, 3 }) {
            GXPosition3f32(i & 1 ? 1.0f : -1.0f, i & 2 ? -1.0f : 1.0f, z);
            GXColor4u8(255, 255, 255, 255);
            GXTexCoord2f32(0, 0);
            GXTexCoord2f32(0, 0);
        }
        GXEnd();
    };
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
    cover({ 0, 0, 0, 255 }, 1);

    static std::vector<Corner> seen, before; // the corners of the triangles that can be seen, and how they were
    for (const SceneDraw &d : scene.draws) {
        seen.clear();
        before.clear();
        for (uint32_t i = d.first; i + 2 < d.first + d.count; i += 3) {
            const SceneVertex *v = &scene.vertices[i];
            if (!visible(to[v[0].point], to[v[1].point], to[v[2].point], d.side) && !visible(from[v[0].point], from[v[1].point], from[v[2].point], d.side)) continue;
            for (uint32_t k = 0; k < 3; k++) {
                seen.push_back(corner(d, v[k], to[v[k].point], motion.look_to(i + k)));
                before.push_back(corner(d, v[k], from[v[k].point], motion.look_from(i + k)));
            }
        }
        if (seen.empty()) continue;
        const bool moves = std::memcmp(seen.data(), before.data(), seen.size() * sizeof(Corner)) != 0;
        // From the points of the old picture to those of the screen
        const auto across = [&](float x) { return to_x(middle + (x / w * 2 - 1) * half); };
        const auto down = [&](float y) { return middleDown + (y / h * 2 - 1) * halfDown; };
        const float left = std::max({ across(d.scissor[0]), across(bx), edges[0] }), right = std::min({ across(d.scissor[2]), across(w - bx), edges[2] });
        const float top = std::max(down(d.scissor[1]), edges[1]), bottom = std::min(down(d.scissor[3]), edges[3]);
        const int x0 = (int)(left + 0.5f), x1 = (int)(right + 0.5f), y0 = (int)(top + 0.5f), y1 = (int)(bottom + 0.5f);
        if (x1 <= x0 || y1 <= y0) continue;
        GXSetScissor((u32)x0, (u32)y0, (u32)(x1 - x0), (u32)(y1 - y0));
        if (d.kind == SceneDraw::TRIANGLES) {
            colors(d);
            for (int i = 0; i < 2; i++) {
                if (d.texture[i] != nullptr) GXLoadTexObj(texture(d.texture[i], d.linear && (d.modeHigh >> 20 & 3) != 2), i == 0 ? GX_TEXMAP0 : GX_TEXMAP1);
            }
            GXSetZMode(d.zTest || d.zWrite ? GX_TRUE : GX_FALSE, d.zTest ? GX_LEQUAL : GX_ALWAYS, d.zWrite ? GX_TRUE : GX_FALSE);
        }
        else {
            const bool depth = d.kind == SceneDraw::CLEAR_DEPTH;
            plain({ d.fill[0], d.fill[1], d.fill[2], 255 });
            GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
            GXSetZMode(depth ? GX_TRUE : GX_FALSE, GX_ALWAYS, depth ? GX_TRUE : GX_FALSE);
            if (depth) GXSetColorUpdate(GX_FALSE);
        }
        for (size_t at = 0; at < seen.size();) {
            const uint32_t n = (uint32_t)std::min<size_t>(seen.size() - at, 60000);
            begin(d, n, moves ? &before[at] : nullptr);
            for (uint32_t i = 0; i < n; i++) {
                const Corner &c = seen[at + i];
                GXPosition3f32(c.x, c.y, c.z);
                GXColor4u8(c.color[0], c.color[1], c.color[2], c.color[3]);
                GXTexCoord2f32(c.u[0], c.u[1]);
                GXTexCoord2f32(c.u[2], c.u[3]);
            }
            GXEnd();
            at += n;
        }
        if (d.kind == SceneDraw::CLEAR_DEPTH) GXSetColorUpdate(GX_TRUE);
    }
    if (bright < 1) {
        const u8 a = (u8)(255 * (1 - std::max(bright, 0.0f)));
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
        cover({ 0, 0, 0, a }, 1);
    }
    GXSetScissor(0, 0, 640, 480);
    GXSetZCompLoc(GX_TRUE);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_BACK);

    for (auto it = g_textures.begin(); it != g_textures.end();) {
        if (g_time - it->second.used > 120) {
            GXDestroyTexObj(&it->second.object);
            it = g_textures.erase(it);
        }
        else ++it;
    }
}

void forget_scenes()
{
    for (auto &[key, t] : g_textures) t.used = g_time - 200; // the next picture lets them go
}

} // namespace partyboard::n64
