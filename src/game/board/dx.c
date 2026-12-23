#include "game/board/dx.h"
#include <stdio.h>
#include <stdlib.h>
#include "game/board/main.h"
#include "game/board/player.h"
#include "game/board/shop.h"
#include "game/board/space.h"
#include "game/gamework_data.h"
#include "port/dolassets.h"
#include "port/port_version.h"

#include "game/data.h"
#include "game/board/window.h"
#include "datadir_enum.h"

// Data tables inside DX's main.dol. Reading them from the disc keeps us in step with the user's DX version.
#define DX_ADDR_PRICE 0x80071F08
#define DX_ADDR_SHOP_ODDS 0x80071F30
#define DX_SHOP_ODDS_STRIDE 50
#define DX_SHOP_GROUPS 5

#define DX_MESS(no) MAKE_MESSID(0x37, no)

DXStatus dxStatus[4];

// Test aid: PARTYBOARD_DX_TEST="board,item,com" gives every player the item at the start of each turn.
void BoardDXTestTurnStart(s32 player)
{
    const char *env = getenv("PARTYBOARD_DX_TEST");
    s32 board, item;

    if (env && sscanf(env, "%d,%d", &board, &item) == 2 && item >= 0) {
        GWPlayer[player].items[0] = item;
    }
    // PARTYBOARD_DX_TEST_SHOP=1 sends the first player to a shop on turn one.
    if (getenv("PARTYBOARD_DX_TEST_SHOP") && player == 0 && GWSystem.turn == 1) {
        s32 space = BoardSpaceFlagSearch(0, 0x80000);
        Vec pos;

        GWPlayer[player].space_curr = space;
        BoardSpacePosGet(0, space, &pos);
        BoardPlayerPosSetV(player, &pos);
        BoardShopExec(player, space);
        OSReport("DX test: items after shop %d %d %d, coins %d\n", GWPlayer[player].items[0], GWPlayer[player].items[1], GWPlayer[player].items[2],
            BoardPlayerCoinsGet(player));
    }
}

BOOL BoardDXCheck(void)
{
    return partyboard_version_is_dx();
}

BOOL BoardDXItemCheck(s32 item)
{
    return item >= DX_ITEM_FIRST && item < DX_ITEM_END;
}

// Add items here as they are implemented; shops only stock items that pass this check.
BOOL BoardDXItemReadyCheck(s32 item)
{
    if (item >= 0 && item < DX_ITEM_FIRST) {
        return TRUE;
    }
    switch (item) {
        case DX_ITEM_MUSHROOM:
        case DX_ITEM_GOLDEN_MUSHROOM:
            return TRUE;
    }
    return FALSE;
}

void BoardDXStatusClear(s32 player)
{
    dxStatus[player].extraDice = 0;
}

// board.bin holds a sprite/model pair per DX item, starting at 0xA3.
s32 BoardDXItemPickModelGet(s32 item)
{
    return DATA_MAKE_NUM(DATADIR_BOARD, 0xA3 + (item - DX_ITEM_FIRST) * 2);
}

s32 BoardDXItemModelGet(s32 item)
{
    return DATA_MAKE_NUM(DATADIR_BOARD, 0xA4 + (item - DX_ITEM_FIRST) * 2);
}

// Four strings per item: name, quoted name, description, shop line. The 2.x items follow the duel text.
static s32 ItemMesBase(s32 item)
{
    if (item >= DX_ITEM_MYSTERY_SPHERE) {
        return 0x8C + (item - DX_ITEM_MYSTERY_SPHERE) * 4;
    }
    return 0x21 + (item - DX_ITEM_FIRST) * 4;
}

s32 BoardDXItemSelectMesGet(s32 item)
{
    return DX_MESS(ItemMesBase(item) + 1);
}

s32 BoardDXItemDescMesGet(s32 item)
{
    return DX_MESS(ItemMesBase(item) + 2);
}

s32 BoardDXItemShopMesGet(s32 item)
{
    return DX_MESS(ItemMesBase(item) + 3);
}

s32 BoardDXItemPriceGet(s32 item)
{
    const u8 *price = GetDolTextData(DX_ADDR_PRICE);
    return price[item];
}

// DX's shop lines hold a placeholder per item where the price goes. The numbering has gaps because
// the original text engine reserves some codes; this mirrors DX 2.x's DynamicPricesStringExtend patch.
static s32 PriceInsertItemGet(s32 code)
{
    switch (code) {
        case 0x4C:
            return BOARD_ITEM_MINI_MEGA_HAMMER;
        case 0x4D:
            return BOARD_ITEM_BOWSER_SUIT;
        case 0x35:
            return DX_ITEM_MYSTERY_SPHERE;
        case 0x40:
            return DX_ITEM_DUELING_SWORDS;
        case 0x41:
            return DX_ITEM_DOUBLE_STAR_CARD;
    }
    if (code < 0x0E) {
        return BOARD_ITEM_NONE;
    }
    if (code > 0x40 && code < 0x4C) {
        return code - 0x40;
    }
    code -= 0x0E;
    if (code >= 0x26 - 0x0E) {
        code -= 0x0C;
    }
    if (code >= 0x2B - 0x0E - 0x0C) {
        code -= 2;
    }
    return code;
}

u8 *BoardDXPriceInsertGet(s32 code)
{
    static char priceStr[DX_ITEM_END][4];
    s32 item;

    if (!BoardDXCheck()) {
        return NULL;
    }
    item = PriceInsertItemGet(code);
    if (item < 0 || item >= DX_ITEM_END) {
        return NULL;
    }
    snprintf(priceStr[item], sizeof(priceStr[item]), "%d", (int)BoardDXItemPriceGet(item));
    return (u8 *)priceStr[item];
}

// Weighted pick from DX's own shop table, skipping items already on the shelf.
// The first item must be affordable, as in the original shop.
s32 BoardDXShopItemPick(s32 rich, s32 group, s32 coins, s32 *taken, s32 numTaken)
{
    const u8 *odds = GetDolTextData(DX_ADDR_SHOP_ODDS);
    s32 weight[DX_ITEM_END];
    s32 total = 0;
    s32 roll;
    s32 i, j;

    odds += (rich * DX_SHOP_GROUPS + group) * DX_SHOP_ODDS_STRIDE;
    for (i = 0; i < DX_ITEM_END; i++) {
        weight[i] = BoardDXItemReadyCheck(i) ? odds[i] : 0;
        if (numTaken == 0 && BoardDXItemPriceGet(i) > coins) {
            weight[i] = 0;
        }
        for (j = 0; j < numTaken; j++) {
            if (taken[j] == i) {
                weight[i] = 0;
            }
        }
        total += weight[i];
    }
    if (total == 0) {
        return BOARD_ITEM_MINI_MUSHROOM;
    }
    roll = BoardRandMod(total);
    for (i = 0; i < DX_ITEM_END; i++) {
        roll -= weight[i];
        if (roll < 0) {
            OSReport("DX shop slot %d: item %d, %d coins\n", numTaken, i, BoardDXItemPriceGet(i));
            return i;
        }
    }
    return BOARD_ITEM_MINI_MUSHROOM;
}

// TODO: placeholder CPU behaviour. DX has per-character preference tables that still need porting.
s32 BoardDXComItemWeightGet(s32 item)
{
    switch (item) {
        case DX_ITEM_GOLDEN_MUSHROOM:
            return 7;
        case DX_ITEM_MUSHROOM:
            return 5;
    }
    return 0;
}

s32 BoardDXComUseItemGet(s32 player)
{
    if (BoardPlayerItemFind(player, DX_ITEM_GOLDEN_MUSHROOM) != -1) {
        return DX_ITEM_GOLDEN_MUSHROOM;
    }
    if (BoardPlayerItemFind(player, DX_ITEM_MUSHROOM) != -1) {
        return DX_ITEM_MUSHROOM;
    }
    return BOARD_ITEM_NONE;
}

void BoardDXItemExec(s32 player, s32 item)
{
    OSReport("DX item %d used by player %d\n", item, player);
    switch (item) {
        case DX_ITEM_MUSHROOM:
            dxStatus[player].extraDice += 1;
            break;
        case DX_ITEM_GOLDEN_MUSHROOM:
            dxStatus[player].extraDice += 2;
            break;
    }
}
