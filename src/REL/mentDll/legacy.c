// The part of the board select left of the hosts: the boards of the Nintendo 64 games. Everything here is drawn by hand
// with a few flat faces; the pictures on the cards come from the player's own files of these games.
#include "REL/mentDll.h"
#include "ext_math.h"
#include "game/hu3d.h"
#include "port/legacy.h"

#define STAGE_X (-1200.0f)
#define CARD_WIDTH 352.0f
#define CARD_HEIGHT 264.0f
#define CARD_Y 228.0f
#define CARD_SHOW 3 // on either side

typedef struct {
    f32 m[3][3]; // turned and scaled
    Vec pos;
} Place;

typedef struct {
    GXTexObj tex;
    BOOL ready;
} Picture;

static s16 hookMdl = -1;
static s16 stageMdl = -1;
static s16 garlandMdl = -1;
static s32 chosen;
static f32 shown; // moves to the chosen one
static u32 timer;
static BOOL openF;
static Picture boardTex[LEGACY_BOARD_NUM];
static Picture signTex[LEGACY_BOARD_NUM];
static Picture logoTex;

static const GXColor kWood = { 118, 86, 200, 255 };
static const GXColor kWoodTip = { 250, 200, 40, 255 };
static const GXColor kArrow = { 44, 96, 232, 255 };
static const GXColor kArrowSide = { 200, 120, 20, 255 };
static const GXColor kArrowEdge = { 255, 206, 48, 255 };
static const GXColor kDisc = { 252, 252, 255, 255 };
static const GXColor kDiscEdge = { 214, 24, 32, 255 };
static const GXColor kBolt = { 250, 190, 20, 255 };
static const GXColor kGame[4] = { { 0, 0, 0, 255 }, { 40, 150, 40, 255 }, { 30, 60, 200, 255 }, { 214, 24, 32, 255 } };

static void PlaceSet(Place *p, f32 x, f32 y, f32 z, f32 rotX, f32 rotY, f32 rotZ, f32 scale)
{
    const f32 sx = sind(rotX), cx = cosd(rotX), sy = sind(rotY), cy = cosd(rotY), sz = sind(rotZ), cz = cosd(rotZ);
    s32 i, j;

    p->m[0][0] = cy * cz;
    p->m[0][1] = sx * sy * cz - cx * sz;
    p->m[0][2] = cx * sy * cz + sx * sz;
    p->m[1][0] = cy * sz;
    p->m[1][1] = sx * sy * sz + cx * cz;
    p->m[1][2] = cx * sy * sz - sx * cz;
    p->m[2][0] = -sy;
    p->m[2][1] = sx * cy;
    p->m[2][2] = cx * cy;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            p->m[i][j] *= scale;
        }
    }
    p->pos.x = x;
    p->pos.y = y;
    p->pos.z = z;
}

static Vec PlaceGet(const Place *p, f32 x, f32 y, f32 z)
{
    Vec v;

    v.x = p->pos.x + p->m[0][0] * x + p->m[0][1] * y + p->m[0][2] * z;
    v.y = p->pos.y + p->m[1][0] * x + p->m[1][1] * y + p->m[1][2] * z;
    v.z = p->pos.z + p->m[2][0] * x + p->m[2][1] * y + p->m[2][2] * z;
    return v;
}

// ---- flat faces, brighter the more they look to the light

static void DrawColorSetup(void)
{
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetCullMode(GX_CULL_NONE);
}

static void Face(const Vec *v, s32 count, GXColor color, f32 bright)
{
    Vec a, b, n;
    f32 light, size;
    s32 i;

    VECSubtract(&v[1], &v[0], &a);
    VECSubtract(&v[2], &v[0], &b);
    VECCrossProduct(&a, &b, &n);
    size = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
    light = size > 0 ? (n.x * -0.42f + n.y * 0.62f + n.z * 0.66f) / size : 0;
    light = bright * (0.58f + 0.46f * (light > 0 ? light : light * 0.35f));
    for (i = 0; i < 3; i++) {
        u8 *c = &color.r + i;
        const f32 value = *c * light;

        *c = value > 255 ? 255 : value;
    }
    GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, count);
    for (i = 0; i < count; i++) {
        GXPosition3f32(v[i].x, v[i].y, v[i].z);
        GXColor4u8(color.r, color.g, color.b, color.a);
    }
    GXEnd();
}

static void Quad(const Place *p, f32 x0, f32 y0, f32 z0, f32 x1, f32 y1, f32 z1, f32 x2, f32 y2, f32 z2, f32 x3, f32 y3, f32 z3, GXColor color, f32 bright)
{
    Vec v[4];

    v[0] = PlaceGet(p, x0, y0, z0);
    v[1] = PlaceGet(p, x1, y1, z1);
    v[2] = PlaceGet(p, x2, y2, z2);
    v[3] = PlaceGet(p, x3, y3, z3);
    Face(v, 4, color, bright);
}

// A flat shape with a thickness. All of it can be seen from the place at middle.
static void Plate(const Place *p, const f32 (*point)[2], s32 count, f32 middle, f32 back, f32 front, GXColor face, GXColor side, f32 bright)
{
    s32 i;

    for (i = 0; i < count; i++) {
        const f32 *a = point[i];
        const f32 *b = point[(i + 1) % count];

        Quad(p, a[0], a[1], front, a[0], a[1], back, b[0], b[1], back, b[0], b[1], front, side, bright);
    }
    for (i = 0; i < count; i++) {
        Vec v[3];

        v[0] = PlaceGet(p, middle, 0, front);
        v[1] = PlaceGet(p, point[i][0], point[i][1], front);
        v[2] = PlaceGet(p, point[(i + 1) % count][0], point[(i + 1) % count][1], front);
        Face(v, 3, face, bright);
    }
}

static void Bolt(const Place *p, f32 x, f32 y, f32 z, f32 size, GXColor color)
{
    s32 i;

    for (i = 0; i < 6; i++) {
        const f32 a = i * 60, b = a + 60;
        Vec v[3];

        Quad(p, x + size * cosd(a), y + size * sind(a), z, x + size * cosd(b), y + size * sind(b), z, x + 0.6f * size * cosd(b),
            y + 0.6f * size * sind(b), z + 0.55f * size, x + 0.6f * size * cosd(a), y + 0.6f * size * sind(a), z + 0.55f * size, color, 1);
        v[0] = PlaceGet(p, x, y, z + 0.8f * size);
        v[1] = PlaceGet(p, x + 0.6f * size * cosd(a), y + 0.6f * size * sind(a), z + 0.55f * size);
        v[2] = PlaceGet(p, x + 0.6f * size * cosd(b), y + 0.6f * size * sind(b), z + 0.55f * size);
        Face(v, 3, color, 1);
    }
}

static void Cube(const Place *p, f32 s, GXColor color, f32 bright)
{
    static const f32 square[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    f32 point[4][2];
    s32 i;

    for (i = 0; i < 4; i++) {
        point[i][0] = square[i][0] * s;
        point[i][1] = square[i][1] * s;
    }
    Plate(p, point, 4, 0, -s, s, color, color, bright);
}

// A post with an arrow on it, like the one that shows the way to Bowser. way: -1 to the left, 1 to the right
#define SIGN_X 352.0f // from the middle of the stage
#define SIGN_Z 628.0f
#define SIGN_Y 110.0f
#define SIGN_DISC 15.0f // the middle of the arrow's head

static void SignPlateGet(Place *p, f32 x, f32 way)
{
    PlaceSet(p, x, SIGN_Y, SIGN_Z + 14, 0, 0, way * -2.0f + sind(timer * 2.0f) * 1.2f, 1);
}

static void SignPost(f32 x, f32 way)
{
    // the front as if it pointed to the right, clockwise; the narrower one leaves the same edge all around
    static const f32 outer[7][2] = { { -76, 26 }, { 7, 29 }, { 5, 55 }, { 77, 1 }, { 7, -55 }, { 8, -29 }, { -74, -28 } };
    static const f32 inner[7][2] = { { -69, 19 }, { 14, 22 }, { 12, 41 }, { 66, 1 }, { 14, -41 }, { 15, -22 }, { -67, -21 } };
    const f32 z = SIGN_Z;
    Place post, plate;
    f32 in[7][2], out[7][2], disc[10][2], rim[10][2];
    s32 i;

    PlaceSet(&post, x - way * 6, 0, z, 0, 0, way * 3.5f, 1);
    for (i = 0; i < 8; i++) {
        const f32 a = i * 45 + 22.5f, b = a + 45;
        Vec v[3];

        Quad(&post, 13 * cosd(a), 0, 13 * sind(a), 15 * cosd(a), 170, 15 * sind(a), 15 * cosd(b), 170, 15 * sind(b), 13 * cosd(b), 0, 13 * sind(b), kWood, 1);
        Quad(&post, 15 * cosd(a), 170, 15 * sind(a), 19 * cosd(a), 170, 19 * sind(a), 19 * cosd(b), 170, 19 * sind(b), 15 * cosd(b), 170, 15 * sind(b), kWoodTip, 1);
        v[0] = PlaceGet(&post, 0, 200, 0);
        v[1] = PlaceGet(&post, 19 * cosd(b), 170, 19 * sind(b));
        v[2] = PlaceGet(&post, 19 * cosd(a), 170, 19 * sind(a));
        Face(v, 3, kWoodTip, 1);
    }
    for (i = 0; i < 7; i++) {
        // the other way: also the other way around, so that the front stays the front
        const s32 from = way < 0 ? i : 6 - i;

        out[i][0] = outer[from][0] * way;
        out[i][1] = outer[from][1];
        in[i][0] = inner[from][0] * way;
        in[i][1] = inner[from][1];
    }
    for (i = 0; i < 10; i++) {
        disc[i][0] = way * SIGN_DISC + 35 * cosd(i * 36 + 18);
        disc[i][1] = 35 * sind(i * 36 + 18);
        rim[i][0] = way * SIGN_DISC + 40 * cosd(i * 36 + 18);
        rim[i][1] = 40 * sind(i * 36 + 18);
    }
    SignPlateGet(&plate, x, way);
    Plate(&plate, out, 7, way * 28, 0, 22, kArrowEdge, kArrowSide, 1);
    Plate(&plate, in, 7, way * 28, 22, 25, kArrow, kArrow, 1);
    Bolt(&plate, -way * 54, 9, 25, 6, kBolt);
    Bolt(&plate, -way * 54, -10, 25, 6, kBolt);
    if (way < 0) { // the logo's picture comes on this
        Plate(&plate, rim, 10, way * SIGN_DISC, 25, 31, kDiscEdge, kDiscEdge, 1);
        Plate(&plate, disc, 10, way * SIGN_DISC, 31, 33, kDisc, kDisc, 1.1f);
    }
    else { // back to the hosts: a star
        f32 star[10][2];

        for (i = 0; i < 10; i++) {
            const f32 r = i % 2 == 0 ? 33 : 16;

            star[i][0] = SIGN_DISC + r * -sind(i * 36);
            star[i][1] = r * cosd(i * 36);
        }
        for (i = 0; i < 10; i++) {
            Vec v[3];

            v[0] = PlaceGet(&plate, SIGN_DISC, 0, 44);
            v[1] = PlaceGet(&plate, star[i][0], star[i][1], 28);
            v[2] = PlaceGet(&plate, star[(i + 1) % 10][0], star[(i + 1) % 10][1], 28);
            Face(v, 3, kWoodTip, 1.05f);
        }
    }
    { // on the floor
        const GXColor shadow = { 0, 0, 0, 96 };
        Vec v[8];

        for (i = 0; i < 8; i++) {
            v[i].x = x - way * 10 + 70 * cosd(i * -45);
            v[i].y = 2;
            v[i].z = z - 4 + 30 * sind(i * -45);
        }
        Face(v, 8, shadow, 1);
    }
}

// ---- pictures

static void DrawPictureSetup(void)
{
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXInvalidateTexAll();
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    GXSetAlphaCompare(GX_GEQUAL, 8, GX_AOP_AND, GX_GEQUAL, 8);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetCullMode(GX_CULL_NONE);
}

static BOOL PictureLoad(Picture *p, s32 legacy, LegacyPicture kind)
{
    if (!p->ready) {
        s32 width, height;
        const u8 *rgba = partyboard_legacy_picture(legacy, kind, &width, &height);

        if (rgba == NULL) {
            return FALSE;
        }
        GXInitTexObj(&p->tex, (void *)rgba, width, height, GX_TF_RGBA8_PC, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GXInitTexObjLOD(&p->tex, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
        p->ready = TRUE;
    }
    GXLoadTexObj(&p->tex, GX_TEXMAP0);
    return TRUE;
}

static void PictureDraw(const Place *p, f32 x, f32 y, f32 z, f32 width, f32 height, f32 bright, f32 alpha)
{
    static const s8 corner[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
    const u8 c = 255 * (bright > 1 ? 1 : bright);
    s32 i;

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (i = 0; i < 4; i++) {
        const Vec v = PlaceGet(p, x + corner[i][0] * width / 2, y + corner[i][1] * height / 2, z);

        GXPosition3f32(v.x, v.y, v.z);
        GXColor4u8(c, c, c, (u8)(255 * alpha));
        GXTexCoord2f32((corner[i][0] + 1) / 2, (1 - corner[i][1]) / 2);
    }
    GXEnd();
}

// ---- the cards

static f32 CardPlace(s32 legacy, Place *p) // returns how bright it is
{
    const f32 away = legacy - shown;
    const f32 side = away < 0 ? 1 : -1; // the next ones are farther left
    const f32 apart = away < 0 ? -away : away;
    const f32 close = apart < 1 ? apart : 1;
    const f32 more = apart < 1 ? 0 : apart - 1;

    PlaceSet(p, STAGE_X + side * (close * 338 + more * 212), CARD_Y - close * 22 - more * 8 + (1 - close) * 3 * sind(timer * 1.5f), 500 - close * 130 - more * 70, 0,
        -side * close * 38, 0, 1 - 0.32f * close - 0.10f * (more > 2 ? 2 : more));
    return 1 - 0.36f * close - 0.16f * more;
}

static void CardFrame(const Place *p, GXColor color, f32 bright, BOOL ready)
{
    const f32 w = CARD_WIDTH / 2, h = CARD_HEIGHT / 2;
    const f32 W = w + 17, H = h + 17;
    const GXColor back = { 34, 34, 52, 255 };

    // around it: outside, the front edge, and in toward the picture
    static const s8 corner[5][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 }, { -1, 1 } };
    s32 i;

    for (i = 0; i < 4; i++) {
        const f32 ax = corner[i][0], ay = corner[i][1], bx = corner[i + 1][0], by = corner[i + 1][1];

        Quad(p, ax * W, ay * H, -22, bx * W, by * H, -22, bx * W, by * H, 8, ax * W, ay * H, 8, color, bright);
        Quad(p, ax * W, ay * H, 8, bx * W, by * H, 8, bx * (w + 6), by * (h + 6), 14, ax * (w + 6), ay * (h + 6), 14, color, bright);
        Quad(p, ax * (w + 6), ay * (h + 6), 14, bx * (w + 6), by * (h + 6), 14, bx * w, by * h, 2, ax * w, ay * h, 2, color, bright);
        Bolt(p, ax * (w + 9), ay * (h + 9), 11, 6, kBolt);
    }
    if (!ready) {
        Quad(p, -w, h, 2, -w, -h, 2, w, -h, 2, w, h, 2, back, bright);
    }
}

static void DrawSection(void)
{
    const s32 center = shown + 0.5f;
    BOOL ready[2 * CARD_SHOW + 1];
    Place p;
    s32 i;

    DrawPictureSetup();
    for (i = center - CARD_SHOW; i <= center + CARD_SHOW; i++) {
        ready[i - center + CARD_SHOW] = FALSE;
        if (i >= 0 && i < LEGACY_BOARD_NUM && PictureLoad(&boardTex[i], i, LEGACY_PICTURE_BOARD)) {
            const f32 bright = CardPlace(i, &p);

            PictureDraw(&p, 0, 0, 2, CARD_WIDTH, CARD_HEIGHT, partyboard_legacy_ready(i) ? bright : bright * 0.3f, 1);
            ready[i - center + CARD_SHOW] = TRUE;
        }
    }
    DrawColorSetup();
    for (i = center - CARD_SHOW; i <= center + CARD_SHOW; i++) {
        if (i >= 0 && i < LEGACY_BOARD_NUM) {
            const f32 bright = CardPlace(i, &p);

            CardFrame(&p, kGame[partyboard_legacy_rom(i)], bright, ready[i - center + CARD_SHOW]);
        }
    }
    // where we are: a small cube for every board
    for (i = 0; i < LEGACY_BOARD_NUM; i++) {
        const s32 game = partyboard_legacy_rom(i);
        const f32 off = i - shown;
        const f32 close = off > -1 && off < 1 ? 1 - (off < 0 ? -off : off) : 0;

        PlaceSet(&p, STAGE_X + 226 - 21 * i - 18 * (game - 1), 66, 600, 0, close * timer * 3.0f, 0, 1 + 0.5f * close);
        Cube(&p, 6, kGame[game], 0.75f + 0.5f * close);
    }
    SignPost(STAGE_X + SIGN_X, 1);

    DrawPictureSetup();
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE); // over the garlands
    for (i = center - 1; i <= center + 1; i++) {
        const f32 off = i - shown;
        const f32 alpha = 1 - 2 * (off < 0 ? -off : off);

        if (i >= 0 && i < LEGACY_BOARD_NUM && alpha > 0 && PictureLoad(&signTex[i], i, LEGACY_PICTURE_SIGN)) {
            PlaceSet(&p, STAGE_X, CARD_Y + CARD_HEIGHT / 2 + 26, 560, -4, 0, sind(timer * 1.2f) * 0.8f, 0.8f + 0.2f * alpha);
            PictureDraw(&p, 0, 0, 0, 300, 150, 1, alpha);
        }
    }
}

static void DrawHook(HU3DMODEL *model, Mtx matrix)
{
    GXLoadPosMtxImm(matrix, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    DrawColorSetup();
    SignPost(-SIGN_X, -1);
    DrawPictureSetup();
    if (PictureLoad(&logoTex, 0, LEGACY_PICTURE_LOGO)) {
        Place p;

        SignPlateGet(&p, -SIGN_X, -1);
        PictureDraw(&p, -SIGN_DISC, 0, 35, 58, 58, 1, 1);
    }
    if (openF) {
        DrawSection();
    }
}

// ---- for the board select

void LegacyMenuInit(void)
{
    s32 i;

    for (i = 0; i < LEGACY_BOARD_NUM; i++) {
        boardTex[i].ready = signTex[i].ready = FALSE;
    }
    logoTex.ready = FALSE;
    openF = FALSE;
    chosen = 0;
    shown = 0;
    timer = 0;
    partyboard_legacy_menu(TRUE);
    stageMdl = Hu3DModelCreateFile(DATA_MAKE_NUM(DATADIR_MENT, 0x61));
    Hu3DModelPosSet(stageMdl, STAGE_X, 0, 0);
    Hu3DModelAttrSet(stageMdl, HU3D_MOTATTR_PAUSE); // the cloth at the back goes up otherwise
    garlandMdl = Hu3DModelCreateFile(DATA_MAKE_NUM(DATADIR_MENT, 0x63));
    Hu3DModelPosSet(garlandMdl, STAGE_X, 0, 0);
    Hu3DModelAttrSet(garlandMdl, HU3D_MOTATTR_LOOP);
    hookMdl = Hu3DHookFuncCreate(DrawHook);
}

void LegacyMenuKill(void)
{
    s32 i;

    if (hookMdl == -1) {
        return;
    }
    Hu3DModelKill(hookMdl);
    hookMdl = -1;
    for (i = 0; i < LEGACY_BOARD_NUM; i++) {
        if (boardTex[i].ready) {
            GXDestroyTexObj(&boardTex[i].tex);
        }
        if (signTex[i].ready) {
            GXDestroyTexObj(&signTex[i].tex);
        }
    }
    if (logoTex.ready) {
        GXDestroyTexObj(&logoTex.tex);
    }
    for (i = 0; i < LEGACY_BOARD_NUM; i++) {
        boardTex[i].ready = signTex[i].ready = FALSE;
    }
    logoTex.ready = FALSE;
    partyboard_legacy_menu(FALSE);
}

void LegacyMenuUpdate(void) // every frame
{
    const f32 off = chosen - shown;

    timer++;
    if (off > -0.01f && off < 0.01f) {
        shown = chosen;
    }
    else {
        shown += off * 0.22f;
    }
}

void LegacyMenuOpen(BOOL open)
{
    openF = open;
}

s32 LegacyMenuGet(void)
{
    return chosen;
}

void LegacyMenuSet(s32 legacy)
{
    chosen = legacy;
}

// Where the first board of the next game is, or of the one before
s32 LegacyMenuGameGet(s32 way)
{
    const s32 game = partyboard_legacy_rom(chosen) + way;
    s32 i;

    for (i = 0; i < LEGACY_BOARD_NUM; i++) {
        if (partyboard_legacy_rom(i) == game) {
            return i;
        }
    }
    return chosen;
}
