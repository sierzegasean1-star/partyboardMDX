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

#define DX_SHOP_ITEMS 7

#define DX_PORTRAIT_NONE 0
#define DX_PORTRAIT_KEY 0x21
#define DX_PORTRAIT_DUEL 0x22

// Per-player effects that last until the end of the player's turn.
enum { DX_EFFECT_OFF = 0, DX_EFFECT_BY_OTHER = 1, DX_EFFECT_BY_SELF = 2 };

typedef struct DXStatus {
    s8 extraDice;
    s8 skeleton; // Skeleton Key was used on a gate, cleared after one space
    s8 plus;
    s8 minus;
    s8 speed; // DX_EFFECT_*
    s8 slow; // chosen roll, 0 = off
    s8 poison;
    s8 reverse; // DX_EFFECT_*
    s8 doubleDip; // extra items that can still be used this turn
} DXStatus;

extern DXStatus dxStatus[4];
extern s32 dxPortrait; // replaces the Bob-omb portrait while set
extern s8 dxRemoteEvent; // an item started the current event away from its space

struct board_space;

BOOL BoardDXCheck(void);
BOOL BoardDXItemCheck(s32 item);
void BoardDXStatusClear(s32 player);
void BoardDXStatusCancelBad(s32 player);

// Item data
s32 BoardDXItemPickModelGet(s32 item); // sprite-like model used in the item menu and pickup animation
s32 BoardDXItemModelGet(s32 item); // model used in shops and windows
s32 BoardDXItemNameMesGet(s32 item);
s32 BoardDXItemSelectMesGet(s32 item);
s32 BoardDXItemDescMesGet(s32 item);
s32 BoardDXItemShopMesGet(s32 item);
s32 BoardDXItemPriceGet(s32 item);
u8 *BoardDXPriceInsertGet(s32 code); // text for a DX price placeholder, NULL if not one

// Shops, Item Spaces, bags
void BoardDXShopItemsGet(s32 player, s32 *items);
s32 BoardDXShopPriceMinGet(void);
s32 BoardDXSpaceItemPick(s32 player);
s32 BoardDXSpaceMultiItemPick(void);
BOOL BoardDXItemRareCheck(s32 item);
s32 BoardDXItemAnyNameMesGet(s32 item); // plain name of any item, old or new
void BoardDXMGItemMix(s16 *items, s32 num); // swaps some of a board item minigame's prizes for DX items
s32 BoardDXMGItemWorthGet(s32 item); // how much CPU players want a prize, 0 to 5
void BoardDXMGItemCardSet(void *sheet, s32 slot, s32 item); // draws a DX item on one of the carousel's cards
s32 BoardDXComJunctionGet(s32 player, s32 next); // the way a CPU player goes at a junction
s32 BoardDXBagItemPick(BOOL fromShop);
s32 BoardDXSphereItemPick(void);

// CPU players
s32 BoardDXComItemWeightGet(s32 player, s32 item);
s32 BoardDXComPreferRankGet(s32 player, s32 item);
s32 BoardDXComSlowPick(s32 player);
BOOL BoardDXComStarStealCheck(s32 player);
BOOL BoardDXComGaddlightAvoidCheck(s32 player, BOOL star);
s32 BoardDXComUseItemGet(s32 player);
s32 BoardDXComTargetGet(s32 player, s32 item);

// Hidden blocks
enum { DX_BLOCK_NONE, DX_BLOCK_COINS, DX_BLOCK_STAR, DX_BLOCK_ITEM };
s32 BoardDXBlockTake(s32 space);
BOOL BoardDXReverseCheck(s32 player); // walks backwards
BOOL BoardDXCurseCheck(s32 player); // only gets 1 to 3 on the next roll
void BoardDXCurseSet(s32 player);
s32 BoardDXBlockItemPick(void);
void BoardDXBlockTypeSet(s32 type); // contents of the next block to appear, in block.c

// Turn flow
BOOL BoardDXLast5Check(void);
void BoardDXGameInit(void);
void BoardDXItemUseStart(s32 player, s32 item); // effects shared by every item, called before the item runs
void BoardDXRollStart(s32 player); // re-enables the item button after Double Dip and friends
s32 BoardDXRollValueGet(s32 player, s32 value);
struct board_space *BoardDXJunctionSpaceGet(s32 player, struct board_space *space);
void BoardDXGateKeyExec(s32 player);
BOOL BoardDXGateOpenCheck(s32 player); // gates are open for this player right now
BOOL BoardDXKeyUsedCheck(s32 player);
BOOL BoardDXMinigameKeyExec(s32 player, s32 space);
void BoardDXWinExec(s32 mess, s32 player);
void BoardDXResumeSet(s32 player);
BOOL BoardDXResumeCheck(void);
void BoardDXResumeClear(void);

// Duels
void BoardDXDuelExec(s32 player);
void BoardDXDuelConfigRestore(void);
void BoardDXTurnEndDuelExec(s32 player);
BOOL BoardDXDuelReturnExec(void);
void BoardDXSoloClear(void);
BOOL BoardDXSoloExec(s32 player); // on an Item Space: FALSE if it is the turn of the boxes

// Options from the Mods tab, in mods.c
s32 BoardModsStarPriceGet(void);
void BoardModsSpacesInit(void);
BOOL BoardModsTurnEndExec(void);

void BoardDXTestTurnStart(s32 player);

#endif
