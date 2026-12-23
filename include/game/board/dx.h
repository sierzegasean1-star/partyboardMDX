#ifndef _BOARD_DX_H
#define _BOARD_DX_H

// Mario Party 4 DX (by WolfGC64) features, reimplemented for the native port.
// Everything here is inert unless the loaded disc is a DX disc.

#include "dolphin/types.h"

enum {
    DX_ITEM_FIRST = 14,
    DX_ITEM_BOWSER_PHONE = DX_ITEM_FIRST,
    DX_ITEM_MUSHROOM,
    DX_ITEM_GOLDEN_MUSHROOM,
    DX_ITEM_HIDDEN_BLOCK_CARD,
    DX_ITEM_CELLULAR_SHOPPER,
    DX_ITEM_BARTER_BOX,
    DX_ITEM_SUPER_WARP_PIPE,
    DX_ITEM_CHANCE_CHARM,
    DX_ITEM_WACKY_WATCH,
    DX_ITEM_PLUNDER_CHEST,
    DX_ITEM_GADDBRUSH,
    DX_ITEM_SKELETON_KEY,
    DX_ITEM_WARP_BLOCK,
    DX_ITEM_FLY_GUY,
    DX_ITEM_PLUS_BLOCK,
    DX_ITEM_MINUS_BLOCK,
    DX_ITEM_SPEED_BLOCK,
    DX_ITEM_SLOW_BLOCK,
    DX_ITEM_POISON_MUSHROOM,
    DX_ITEM_POISON_SHROOM_BUNCH,
    DX_ITEM_DOUBLE_DIP,
    DX_ITEM_REVERSE_MUSHROOM,
    DX_ITEM_MYSTERY_SPHERE,
    DX_ITEM_DUELING_SWORDS,
    DX_ITEM_DOUBLE_STAR_CARD,
    DX_ITEM_END
};

// Per-player effects that last until the end of the player's turn.
typedef struct DXStatus {
    s8 extraDice;
} DXStatus;

extern DXStatus dxStatus[4];

BOOL BoardDXCheck(void);
BOOL BoardDXItemCheck(s32 item);            // item is a DX item (any)
BOOL BoardDXItemReadyCheck(s32 item);       // item has working code in the port
void BoardDXStatusClear(s32 player);
s32 BoardDXItemPickModelGet(s32 item);      // model used in the item menu / pickup animation
s32 BoardDXItemModelGet(s32 item);          // model used in the shop and description window
s32 BoardDXItemSelectMesGet(s32 item);
s32 BoardDXItemDescMesGet(s32 item);
s32 BoardDXItemShopMesGet(s32 item);
s32 BoardDXItemPriceGet(s32 item);
u8 *BoardDXPriceInsertGet(s32 code);         // text for a DX price placeholder, NULL if not one
s32 BoardDXShopItemPick(s32 rich, s32 group, s32 coins, s32 *taken, s32 numTaken);
s32 BoardDXComItemWeightGet(s32 item);
s32 BoardDXComUseItemGet(s32 player);
void BoardDXTestTurnStart(s32 player);
void BoardDXItemExec(s32 player, s32 item);

#endif
