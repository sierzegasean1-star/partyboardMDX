// The boards of the Nintendo 64 games, all of them: a picture as the ground, with this game's spaces and rules on it.
#include "game/audio.h"
#include "events.h"
#include "game/board/basic_space.h"
#include "game/board/boo_house.h"
#include "game/board/lottery.h"
#include "game/board/main.h"
#include "game/board/model.h"
#include "game/board/player.h"
#include "game/board/shop.h"
#include "game/board/space.h"
#include "game/board/star.h"
#include "game/board/tile.h"
#include "game/board/ui.h"
#include "game/board/warp.h"
#include "game/data.h"
#include "game/flag.h"
#include "game/gamework_data.h"
#include "game/hu3d.h"
#include "game/memory.h"
#include "game/objsub.h"
#include "game/process.h"
#include "port/legacy.h"

#include "ext_math.h"

#define SHADOW_SIZE 32

// The hosts of the first five boards: who gives the star, who runs the shops, and how they stand around
static s32 hostMotTbl[5][2] = {
    { DATA_MAKE_NUM(DATADIR_BGUEST, 1), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_BGUEST, 9), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_BGUEST, 14), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_BGUEST, 24), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_BGUEST, 29), DATA_NUM_LISTEND },
};
static s32 hostMdlTbl[5] = {
    DATA_MAKE_NUM(DATADIR_BGUEST, 0), DATA_MAKE_NUM(DATADIR_BGUEST, 5), DATA_MAKE_NUM(DATADIR_BGUEST, 13),
    DATA_MAKE_NUM(DATADIR_BGUEST, 18), DATA_MAKE_NUM(DATADIR_BGUEST, 28),
};

static s32 starHostMotTbl[5][2] = {
    { DATA_MAKE_NUM(DATADIR_W01, 30), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_W02, 4), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_W03, 28), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_W04, 8), DATA_NUM_LISTEND },
    { DATA_MAKE_NUM(DATADIR_W05, 6), DATA_NUM_LISTEND },
};
static s32 starHostMdlTbl[5] = {
    DATA_MAKE_NUM(DATADIR_W01, 29), DATA_MAKE_NUM(DATADIR_W02, 3), DATA_MAKE_NUM(DATADIR_W03, 27), DATA_MAKE_NUM(DATADIR_W04, 7),
    DATA_MAKE_NUM(DATADIR_W05, 5),
};

static s32 babyBowserMot[] = { DATA_MAKE_NUM(DATADIR_W06, 18), DATA_NUM_LISTEND };

static s16 starHostMdl = -1;
static s16 hostMdl = -1;
static s16 groundMdl = -1;
static s16 shadowMdl = -1;
static s16 lightId = -1;
static GXTexObj groundTex;
static const u8 *groundRgba; // what is in it
static GXTexObj shadowTex;
static u8 *shadowData;

static void DrawTiles(Mtx matrix);

static void DrawSetup(GXTexObj *tex, Mtx matrix)
{
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXInvalidateTexAll();
    GXLoadTexObj(tex, GX_TEXMAP0);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXSetNumChans(0);
    GXSetCullMode(GX_CULL_NONE);
    GXLoadPosMtxImm(matrix, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
}

static f32 BeyondGet(s32 i, s32 count, s32 more) // 0 in the picture, 1 where the ground ends
{
    return i < 0 ? (f32)-i / more : i > count ? (f32)(i - count) / more : 0;
}

static void GroundPoint(const LegacyGround *ground, s32 x, s32 y)
{
    const Vec *p = ground->points + (y + ground->over) * (ground->columns + 2 * ground->side + 1) + x + ground->side;
    const f32 h = BeyondGet(x, ground->columns, ground->side);
    const f32 v = BeyondGet(y, ground->rows, ground->over);
    const f32 beyond = h > v ? h : v;

    GXPosition3f32(p->x, p->y, p->z);
    GXColor4u8(255, 255, 255, (u8)(255 * (1.0f - (beyond > 0 ? powf(beyond, 0.6f) : 0))));
    GXTexCoord2f32((f32)x / ground->columns, (f32)y / ground->rows);
}

// The picture, and around it the picture again as in a mirror, which gets lost in the color of the background
static void DrawGround(HU3DMODEL *model, Mtx matrix)
{
    const LegacyGround *ground = partyboard_legacy_ground();
    s32 x, y;

    if (ground && ground->rgba != groundRgba) { // the first time, and when day turns to night
        if (groundRgba) {
            GXDestroyTexObj(&groundTex);
        }
        groundRgba = ground->rgba;
        GXInitTexObj(&groundTex, (void *)ground->rgba, ground->width, ground->height, GX_TF_RGBA8_PC, GX_MIRROR, GX_MIRROR, GX_FALSE);
        GXInitTexObjLOD(&groundTex, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    }
    if (!ground) {
        return;
    }
    DrawSetup(&groundTex, matrix);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    for (y = -ground->over; y < ground->rows + ground->over; y++) {
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 2 * (ground->columns + 2 * ground->side + 1));
        for (x = -ground->side; x <= ground->columns + ground->side; x++) {
            GroundPoint(ground, x, y);
            GroundPoint(ground, x, y + 1);
        }
        GXEnd();
    }
    DrawTiles(matrix);
}

// ---- What this game's boards have around the shops and so on: a platform with a frame, and an arrow on the path
#define TILE_FRAME 25.0f // how wide the frame is, on a folded tile

typedef struct Point {
    f32 x, z;
} Point;

static void SetupColors(Mtx matrix)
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
    GXSetCullMode(GX_CULL_NONE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXLoadPosMtxImm(matrix, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
}

static void ColorPoint(f32 x, f32 y, f32 z, GXColor c)
{
    GXPosition3f32(x, y, z);
    GXColor4u8(c.r, c.g, c.b, c.a);
}

// A strip of the frame between two squares around a point: round like a pipe by its colors
static void FrameStrip(const Vec *mid, f32 outer, f32 outerY, GXColor outerColor, f32 inner, f32 innerY, GXColor innerColor)
{
    static const s8 corner[5][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 }, { -1, -1 } };
    s32 i;

    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 10);
    for (i = 0; i < 5; i++) {
        ColorPoint(mid->x + corner[i][0] * outer, mid->y + outerY, mid->z + corner[i][1] * outer, outerColor);
        ColorPoint(mid->x + corner[i][0] * inner, mid->y + innerY, mid->z + corner[i][1] * inner, innerColor);
    }
    GXEnd();
}

static void Square(const Vec *mid, f32 half, f32 y, GXColor back, GXColor front)
{
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    ColorPoint(mid->x - half, mid->y + y, mid->z - half, back);
    ColorPoint(mid->x + half, mid->y + y, mid->z - half, back);
    ColorPoint(mid->x + half, mid->y + y, mid->z + half, front);
    ColorPoint(mid->x - half, mid->y + y, mid->z + half, front);
    GXEnd();
}

static void DrawPlatform(const BoardTileView *tile)
{
    static const GXColor light = { 196, 246, 206, 255 }, green = { 44, 168, 96, 255 }, dark = { 14, 92, 56, 255 }, deep = { 6, 48, 34, 255 },
                         inside = { 30, 38, 44, 255 }, joint = { 206, 206, 250, 255 }, jointDark = { 124, 124, 196, 255 }, none = { 0, 0, 0, 0 };
    const f32 in = BOARD_TILE_HALF * tile->scale, f = TILE_FRAME * tile->scale / BOARD_TILE_FOLDED;
    const f32 low = -BOARD_TILE_HEIGHT;
    const Vec *mid = &tile->pos;
    s32 i;

    // nothing of the shop that is still below the ground can be seen from the front
    GXSetColorUpdate(GX_FALSE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    ColorPoint(mid->x - in - f, mid->y + low, mid->z + in + f, none);
    ColorPoint(mid->x + in + f, mid->y + low, mid->z + in + f, none);
    ColorPoint(mid->x + in + f, mid->y - 700.0f, mid->z + in + f, none);
    ColorPoint(mid->x - in - f, mid->y - 700.0f, mid->z + in + f, none);
    GXEnd();
    GXSetColorUpdate(GX_TRUE);

    Square(mid, in, -20.0f, inside, inside);
    FrameStrip(mid, in + f, low, deep, in + f, -4.0f, dark); // the sides
    FrameStrip(mid, in + f, -4.0f, dark, in + f * 0.62f, 7.0f, green);
    FrameStrip(mid, in + f * 0.62f, 7.0f, green, in + f * 0.36f, 9.0f, light);
    FrameStrip(mid, in + f * 0.36f, 9.0f, light, in, 2.0f, green);
    for (i = 0; i < 4; i++) { // the joints in the corners
        Vec at = *mid;
        const f32 s = f * 0.85f;

        at.x += (i & 1 ? 1 : -1) * (in + f * 0.45f);
        at.z += (i & 2 ? 1 : -1) * (in + f * 0.45f);
        at.y += 12.0f;
        FrameStrip(&at, s, low - 12.0f, jointDark, s, 0, jointDark);
        Square(&at, s, 0, jointDark, joint);
    }
}

// From the path to the nearest side of the tile
static f32 ArrowAngleGet(const BoardTileView *tile)
{
    const f32 x = tile->pos.x - tile->path.x, z = tile->pos.z - tile->path.z;
    const f32 half = BOARD_TILE_HALF * BOARD_TILE_FOLDED;

    if (fabsf(x) <= half - 35.0f && z < 0) {
        return 0;
    }
    if (fabsf(z) <= half + 5.0f) {
        return x > 0 ? 90.0f : -90.0f;
    }
    return atan2d(x, -z);
}

static void DrawArrow(const BoardTileView *tile)
{
    // as large as a space and around the same middle, pointing away from the viewer
    static const Point shape[] = { { 0, -73 }, { 68, 5 }, { 30, 5 }, { 30, 75 }, { -30, 75 }, { -30, 5 }, { -68, 5 } };
    static const u8 parts[] = { 0, 1, 6, 5, 2, 3, 5, 3, 4 };
    static const f32 wide[3] = { 13.0f, 8.0f, 0 };
    static const GXColor tip[3] = { { 60, 10, 40, 120 }, { 255, 255, 255, 255 }, { 255, 92, 134, 255 } };
    static const GXColor end[3] = { { 60, 10, 40, 120 }, { 255, 255, 255, 255 }, { 255, 186, 204, 255 } };
    const f32 angle = ArrowAngleGet(tile), s = sind(angle), c = cosd(angle);
    s32 layer, i;

    for (layer = 0; layer < 3; layer++) {
        GXBegin(GX_TRIANGLES, GX_VTXFMT0, ARRAY_COUNT(parts));
        for (i = 0; i < ARRAY_COUNT(parts); i++) {
            const Point *p = &shape[parts[i]];
            const f32 w = wide[layer];
            // every corner a bit outward; the inner ones of the head only down
            const f32 ox = p->x == 0 ? 0 : fabsf(p->x) > 40 ? (p->x > 0 ? 2.2f : -2.2f) * w : p->x > 0 ? w : -w;
            const f32 oz = p->z < -40 ? -1.4f * w : w;
            const f32 x = p->x + ox, z = p->z + oz;
            const f32 t = (p->z + 73.0f) / 148.0f;
            GXColor color = tip[layer];

            color.r += (end[layer].r - tip[layer].r) * t;
            color.g += (end[layer].g - tip[layer].g) * t;
            color.b += (end[layer].b - tip[layer].b) * t;
            ColorPoint(tile->path.x + x * c - z * s, tile->path.y + 1.5f + layer * 0.5f, tile->path.z + x * s + z * c, color);
        }
        GXEnd();
    }
}

static void DrawTiles(Mtx matrix)
{
    BoardTileView tile;
    s32 i;

    SetupColors(matrix);
    for (i = 0; i < BOARD_TILE_NUM; i++) {
        if (BoardTileGet(i, &tile)) {
            GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
            DrawArrow(&tile);
            GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
            DrawPlatform(&tile);
        }
    }
}

static f32 GroundHeightGet(const Vec *pos) // of the nearest space
{
    f32 best = 1e12f;
    f32 height = 0;
    s32 i;

    for (i = 1; i <= BoardSpaceCountGet(0); i++) {
        BoardSpace *space = BoardSpaceGet(0, i);
        const f32 x = space->pos.x - pos->x;
        const f32 z = space->pos.z - pos->z;

        if (x * x + z * z < best) {
            best = x * x + z * z;
            height = space->pos.y;
        }
    }
    return height;
}

static void ShadowPut(const Vec *pos, f32 size)
{
    f32 y = GroundHeightGet(pos);

    if (pos->y > y) { // smaller the higher they are
        size *= 1.0f - 0.6f * (pos->y - y) / (pos->y - y + 500.0f);
    }
    y += 5.0f;
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(pos->x - size, y, pos->z - size);
    GXTexCoord2f32(0, 0);
    GXPosition3f32(pos->x + size, y, pos->z - size);
    GXTexCoord2f32(1, 0);
    GXPosition3f32(pos->x + size, y, pos->z + size);
    GXTexCoord2f32(1, 1);
    GXPosition3f32(pos->x - size, y, pos->z + size);
    GXTexCoord2f32(0, 1);
    GXEnd();
}

static void DrawShadows(HU3DMODEL *model, Mtx matrix)
{
    f32 size;
    Vec pos;
    s32 i;

    DrawSetup(&shadowTex, matrix);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    for (i = 0; i < 6; i++) {
        const s16 board = i < 4 ? BoardPlayerModelGet(i) : i == 4 ? starHostMdl : hostMdl;
        const s16 id = BoardModelIDGet(board);

        if (id < 0 || Hu3DData[id].hsf == NULL || (Hu3DData[id].attr & (HU3D_ATTR_DISPOFF | HU3D_ATTR_HOOK))) {
            continue;
        }
        BoardModelPosGet(board, &pos);
        ShadowPut(&pos, 62.0f * Hu3DData[id].scale.x);
    }
    for (i = 0; EventsShadowGet(i, &pos, &size); i++) {
        if (size > 0) {
            ShadowPut(&pos, size);
        }
    }
    EventsDraw();
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
}

static void TexturesInit(void)
{
    s32 x, y;

    groundRgba = NULL;
    shadowData = HuMemDirectMallocNum(HEAP_SYSTEM, SHADOW_SIZE * SHADOW_SIZE * 4, MEMORY_DEFAULT_NUM);
    for (y = 0; y < SHADOW_SIZE; y++) {
        for (x = 0; x < SHADOW_SIZE; x++) {
            const f32 u = (x + 0.5f) / (SHADOW_SIZE / 2) - 1;
            const f32 v = (y + 0.5f) / (SHADOW_SIZE / 2) - 1;
            const f32 r = u * u + v * v;
            u8 *p = shadowData + 4 * (y * SHADOW_SIZE + x);

            p[0] = p[1] = p[2] = 0;
            p[3] = r >= 1 ? 0 : 105 * (1 - r * r);
        }
    }
    GXInitTexObj(&shadowTex, shadowData, SHADOW_SIZE, SHADOW_SIZE, GX_TF_RGBA8_PC, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&shadowTex, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
}

void StarHostDataGet(s32 *data, s32 **mot)
{
    *data = starHostMdlTbl[GWBoardGet()];
    *mot = starHostMotTbl[GWBoardGet()];
}

static void LightSetHook(void)
{
    const LegacyGround *ground = partyboard_legacy_ground();

    if (ground) {
        Hu3DBGColorSet(ground->edge.r, ground->edge.g, ground->edge.b);
    }
    if (lightId == -1) { // the same as on the game's own boards, where it is part of the model
        lightId = Hu3DGLightCreate(-640.0f, 1086.0f, 1405.0f, 640.0f, -1086.0f, -1405.0f, 255, 255, 255);
        Hu3DGLightInfinitytSet(lightId);
        Hu3DGLightStaticSet(lightId, 1);
    }
}

static void LightResetHook(void) { }

static s32 WalkEvent(void)
{
    return EventsWalk();
}

static s32 WalkMiniEvent(void)
{
    return 0;
}

static void PlayerLookFront(s32 player)
{
    BoardCameraViewSet(2);
    BoardPlayerMotBlendSet(player, 0, 15);
    while (!BoardPlayerMotBlendCheck(player)) {
        HuPrcVSleep();
    }
    BoardCameraMotionWait();
}

static void CoinsFind(s32 player, s32 coins)
{
    Vec pos;
    s32 i;
    s8 sign;

    BoardPlayerPosGet(player, &pos);
    pos.y += 250.0f;
    sign = BoardCoinChgCreate(&pos, coins);
    HuAudFXPlay(839);
    BoardPlayerMotionShiftSet(player, 12, 0.0f, 4.0f, HU3D_MOTATTR_NONE);
    for (i = 0; i < coins; i++) {
        BoardPlayerCoinsAdd(player, 1);
        HuAudFXPlay(7);
        HuPrcSleep(6);
    }
    HuAudFXPlay(15);
    while (!BoardCoinChgKillCheck(sign)) {
        HuPrcVSleep();
    }
    BoardPlayerMotionEndWait(player);
    BoardPlayerIdleSet(player);
}

// Happening Spaces have an event of their board, see events.c. If one should have none, it leads to another place, or
// hides coins or a spring that throws the player onto another Happening Space.
static s32 LandEvent(void)
{
    const s32 player = GWSystem.player_curr;
    const s32 space = GWPlayer[player].space_curr;
    s32 target = partyboard_legacy_event(space);
    s32 others = 0;
    s32 i;

    if (EventsLand()) {
        return 0;
    }
    PlayerLookFront(player);
    if (target == 0 && BoardRandMod(100) < 45) {
        for (i = 1; i <= BoardSpaceCountGet(0); i++) {
            others += i != space && BoardSpaceTypeGet(0, i) == 6;
        }
        if (others > 0) {
            others = BoardRandMod(others);
            for (i = 1; i <= BoardSpaceCountGet(0); i++) {
                if (i != space && BoardSpaceTypeGet(0, i) == 6 && others-- == 0) {
                    target = i;
                    break;
                }
            }
        }
    }
    if (target != 0) {
        BoardLegacyCarryExec(player, target);
    }
    else {
        CoinsFind(player, 5 + BoardRandMod(4) * 5);
    }
    return 0;
}

void BoardCreate(void)
{
    const s32 theme = GWBoardGet();

    partyboard_legacy_open(GWLegacyGet());
    TexturesInit();
    groundMdl = Hu3DHookFuncCreate(DrawGround); // before the spaces, which are drawn on top
    BoardSpaceInit(0);
    EventsCreate();
    shadowMdl = Hu3DHookFuncCreate(DrawShadows);

    if (GWLegacyGet() == LEGACY_ETERNAL_STAR) { // Baby Bowser has it
        starHostMdl = BoardModelCreate(DATA_MAKE_NUM(DATADIR_W06, 17), babyBowserMot, 0);
    }
    else {
        starHostMdl = BoardModelCreate(starHostMdlTbl[theme], starHostMotTbl[theme], 0);
    }
    BoardModelMotionStart(starHostMdl, 1, HU3D_MOTATTR_LOOP);
    hostMdl = BoardModelCreate(hostMdlTbl[theme], hostMotTbl[theme], 0);
    BoardModelMotionStart(hostMdl, 1, HU3D_MOTATTR_LOOP);

    BoardLightHookSet(LightSetHook, LightResetHook);
    BoardSpaceWalkEventFuncSet(WalkEvent);
    BoardSpaceWalkMiniEventFuncSet(WalkMiniEvent);
    BoardSpaceLandEventFuncSet(LandEvent);
    BoardStarHostSet(starHostMdl);
    BoardBooHouseHostSet(hostMdl);
    BoardLotteryHostSet(hostMdl);
    BoardShopHostSet(hostMdl);
}

void BoardDestroy(void)
{
    EventsDestroy();
    if (hostMdl != -1) {
        BoardModelKill(hostMdl);
        hostMdl = -1;
    }
    if (starHostMdl != -1) {
        BoardModelKill(starHostMdl);
        starHostMdl = -1;
    }
    if (shadowMdl != -1) {
        Hu3DModelKill(shadowMdl);
        shadowMdl = -1;
    }
    if (groundMdl != -1) {
        Hu3DModelKill(groundMdl);
        groundMdl = -1;
    }
    if (lightId != -1) {
        Hu3DGLightKill(lightId);
        lightId = -1;
    }
    BoardSpaceDestroy();
    if (groundRgba) {
        GXDestroyTexObj(&groundTex);
        groundRgba = NULL;
    }
    GXDestroyTexObj(&shadowTex);
    if (shadowData) {
        HuMemDirectFree(shadowData);
        shadowData = NULL;
    }
    partyboard_legacy_depth_reset();
}
