#include "game/board/tile.h"
#include "game/board/space.h"
#include "game/gamework_data.h"
#include "game/process.h"
#include "port/mods.h"

#include "port/legacy.h"

#include <stdlib.h>

static const u32 boardTileFlag[BOARD_TILE_NUM] = { 0x00080000, 0x00100000, 0x10000000, 0x08000000 };

static struct {
    s16 model; // plus 1, 0: none
    f32 scale;
    Vec pos; // open
    Vec path;
} tiles[BOARD_TILE_NUM];

static s32 TileFind(s16 model)
{
    s32 i;

    for (i = 0; i < BOARD_TILE_NUM; i++) {
        if (model != -1 && tiles[i].model == model + 1) {
            return i;
        }
    }
    return -1;
}

// It grows away from the path: its front stays where it is
static void TilePosGet(s32 tile, Vec *pos)
{
    *pos = tiles[tile].pos;
    pos->z += BOARD_TILE_HALF * (1.0f - tiles[tile].scale);
}

// A closed shop lies below its sign as a whole. Some paths are high above the ground of their board, where it could be seen
// from the front, so it is flat until it comes up. Boo's house and the lottery only appear when they open.
static f32 TileRiseGet(s32 tile)
{
    f32 t;

    if (tile != BOARD_TILE_SHOP_A && tile != BOARD_TILE_SHOP_B) {
        return 1.0f;
    }
    t = BoardModelMotionTimeGet(tiles[tile].model - 1) / 22.0f;
    return t <= 0 ? 0.2f : t >= 1.0f ? 1.0f : 0.2f + 0.8f * t;
}

static void TileScaleSet(s32 tile, f32 scale)
{
    const s16 model = tiles[tile].model - 1;
    Vec pos;

    tiles[tile].scale = scale;
    TilePosGet(tile, &pos);
    BoardModelPosSetV(model, &pos);
    BoardModelScaleSet(model, scale, scale * TileRiseGet(tile), scale);
}

void BoardTileAdd(BoardTile tile, s16 model)
{
    s32 space;

    if (GWLegacyGet() < 0 || model == -1) {
        return;
    }
    space = BoardSpaceFlagSearch(0, boardTileFlag[tile]);
    if (space <= 0) {
        return;
    }
    tiles[tile].model = model + 1;
    BoardModelPosGet(model, &tiles[tile].pos);
    BoardSpacePosGet(0, space, &tiles[tile].path);
    TileScaleSet(tile, BOARD_TILE_FOLDED);
}

void BoardTileRemove(s16 model)
{
    const s32 tile = TileFind(model);

    if (tile >= 0) {
        tiles[tile].model = 0;
    }
}

static void TileGrow(s16 model, f32 from, f32 to)
{
    const s32 tile = TileFind(model);
    const s32 time = partyboard_mod(MOD_FAST_BOARD) ? 8 : 16;
    s32 i;

    if (tile < 0) {
        return;
    }
    if (getenv("PARTYBOARD_DX_TEST")) {
        static const char *const name[BOARD_TILE_NUM] = { "shop A", "shop B", "lottery", "Boo" };

        OSReport("DX tile: turn %d player %d %s %s\n", GWSystem.turn, GWSystem.player_curr, name[tile], to > from ? "opens" : "closes");
    }
    for (i = 1; i <= time; i++) {
        const f32 t = (f32)i / time;

        TileScaleSet(tile, from + (to - from) * t * t * (3.0f - 2.0f * t));
        HuPrcVSleep();
    }
}

void BoardTileOpen(s16 model)
{
    TileGrow(model, BOARD_TILE_FOLDED, 1.0f);
}

void BoardTileClose(s16 model)
{
    TileGrow(model, 1.0f, BOARD_TILE_FOLDED);
}

BOOL BoardTileGet(BoardTile tile, BoardTileView *view)
{
    if (tiles[tile].model == 0) {
        return FALSE;
    }
    TileScaleSet(tile, tiles[tile].scale); // this is asked for in every picture
    TilePosGet(tile, &view->pos);
    view->path = tiles[tile].path;
    view->scale = tiles[tile].scale;
    return TRUE;
}
