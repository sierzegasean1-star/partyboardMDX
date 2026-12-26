#ifndef _BOARD_TILE_H
#define _BOARD_TILE_H

#include "game/board/model.h"

// The item shops, the lottery, Boo's house and the star's platform on the boards of the Nintendo 64 games. This game's boards
// have a raised frame for each of them, and an arrow on the path that shows where they are entered. The old boards have
// neither, and less room: there the tiles lie folded and a little smaller beside the path, on a platform that w30Dll draws,
// and only grow while somebody is in there. On this game's own boards all of this does nothing.

typedef enum BoardTile {
    BOARD_TILE_SHOP_A, // the same order as boardTileFlag
    BOARD_TILE_SHOP_B,
    BOARD_TILE_LOTTERY,
    BOARD_TILE_BOO,
    BOARD_TILE_NUM
} BoardTile;

#define BOARD_TILE_HEIGHT 40.0f // the platforms, above the ground
#define BOARD_TILE_FOLDED 0.75f // the size of a tile that nobody is in
#define BOARD_TILE_HALF 300.0f // half of its edge when it is open

typedef struct BoardTileView {
    Vec pos; // the middle of the platform's upper side
    Vec path; // where the players leave the path
    f32 scale;
} BoardTileView;

void BoardTileAdd(BoardTile tile, s16 model);
void BoardTileRemove(s16 model);
void BoardTileOpen(s16 model); // these two return when it is done
void BoardTileClose(s16 model);
BOOL BoardTileGet(BoardTile tile, BoardTileView *view); // FALSE: this board has none

#endif
