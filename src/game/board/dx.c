#include "game/board/dx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/audio.h"
#include "game/board/audio.h"
#include "game/board/ui.h"
#include "game/board/view.h"
#include "game/board/com.h"
#include "game/board/item.h"
#include "game/board/main.h"
#include "game/board/player.h"
#include "game/board/shop.h"
#include "game/board/space.h"
#include "game/board/window.h"
#include "game/data.h"
#include "game/flag.h"
#include "game/gamework.h"
#include "game/gamework_data.h"
#include "game/minigame_seq.h"
#include "game/objsub.h"
#include "game/process.h"
#include "game/wipe.h"
#include "port/dolassets.h"
#include "port/port_version.h"

#include "datadir_enum.h"

// Data tables inside DX's main.dol. Reading them from the disc keeps us in step with the user's DX version.
#define DX_ADDR_SPACE_ODDS 0x80071C42
#define DX_ADDR_SPACE_MULTI 0x80071C74
#define DX_ADDR_PRICE 0x80071F08
#define DX_ADDR_SHOP_ODDS 0x80071F30
#define DX_ADDR_SHOP_FIXED (DX_ADDR_SHOP_ODDS + 0x1C2)

#define DX_SHOP_ODDS_STRIDE 50
#define DX_SPACE_RARE_TURNS 0x2C // offset in the space odds table: rare items appear once fewer turns than this are left

#define DX_MESS(no) MAKE_MESSID(0x37, no)

DXStatus dxStatus[4];
s32 dxPortrait;
s8 dxRemoteEvent;

static s8 resumePlayer = -1;

// ---------------------------------------------------------------- test aids

// PARTYBOARD_DX_TEST="board,item,com" gives every player the item at the start of each turn.
void BoardDXTestTurnStart(s32 player)
{
    const char *env = getenv("PARTYBOARD_DX_TEST");
    s32 board, item;

    if (env && sscanf(env, "%d,%d", &board, &item) == 2 && item >= 0) {
        GWPlayer[player].items[0] = item;
        if (player == 0 && GWSystem.turn == 1) {
            // Spread the others out and hand them something worth taking.
            static const s8 items[4][3] = { { 0, 0, 0 }, { 0, 8, -1 }, { 15, -1, -1 }, { 16, 26, 27 } };
            s32 i, j;

            GWPlayer[0].items[1] = 5;
            for (i = 1; i < 4; i++) {
                s32 space = 5 + i * 7;
                Vec pos;

                OSReport("DX test: space %d type %d\n", space, BoardSpaceTypeGet(0, space));
                while (BoardSpaceTypeGet(0, space) != 1) {
                    space++; // blue spaces only, the others may be part of a board event
                }
                GWPlayer[i].space_curr = space;
                BoardSpacePosGet(0, space, &pos);
                BoardPlayerPosSetV(i, &pos);
                for (j = 0; j < 3; j++) {
                    GWPlayer[i].items[j] = items[i][j];
                }
            }
        }
        OSReport("DX test: turn %d player %d space %d coins %d\n", GWSystem.turn, player, GWPlayer[player].space_curr, BoardPlayerCoinsGet(player));
    }
    // PARTYBOARD_DX_TEST_SPACE=type|star|gate|door moves the first player to just before such a space on turn one,
    // PARTYBOARD_DX_TEST_ROLL=n fixes every die, PARTYBOARD_DX_TEST_PICK=n fixes what an Item Space gives,
    // PARTYBOARD_DX_TEST_SHOP=1 opens the shop there straight away.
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
    if ((env = getenv("PARTYBOARD_DX_TEST_SPACE")) && player == 0 && GWSystem.turn == 1) {
        // A number is a space type and "star" is the Star; the player starts one step before it.
        s32 want = atoi(env), goal, space = 0;
        s32 i;

        for (goal = 1; goal <= BoardSpaceCountGet(0) && !space; goal++) {
            BOOL match = BoardSpaceTypeGet(0, goal) == want;

            if (strcmp(env, "star") == 0) {
                match = goal == BoardSpaceStarGetCurr();
            }
            else if (strcmp(env, "door") == 0) {
                match = (BoardSpaceFlagGet(0, goal) & 0x600000) != 0;
            }
            else if (strcmp(env, "gate") == 0) {
                match = FALSE;
                for (i = 0; i < BoardSpaceGet(0, goal)->link_cnt; i++) {
                    match |= (BoardSpaceFlagGet(0, BoardSpaceGet(0, goal)->link[i]) & 0x20000000) != 0;
                }
            }
            if (!match) {
                continue;
            }
            for (i = 1; i <= BoardSpaceCountGet(0) && !space; i++) {
                if (BoardSpaceTypeGet(0, i) != 0 && BoardSpaceGet(0, i)->link_cnt == 1 && BoardSpaceGet(0, i)->link[0] == goal) {
                    space = i;
                }
            }
        }

        OSReport("DX test: space %d\n", space);
        if (space > 0) {
            Vec pos;

            GWPlayer[player].space_curr = space;
            BoardSpacePosGet(0, space, &pos);
            BoardPlayerPosSetV(player, &pos);
        }
    }
}

// ---------------------------------------------------------------- basics

BOOL BoardDXCheck(void)
{
    return partyboard_version_is_dx();
}

BOOL BoardDXItemCheck(s32 item)
{
    return item >= DX_ITEM_FIRST && item < DX_ITEM_END;
}

// Test mode only: binds A, B, X, Z and the arrow keys to the first controller port.
static void TestKeysInit(void)
{
#ifdef TARGET_PC
    static BOOL done;
    PADKeyButtonBinding buttons[4] = { { 4, PAD_BUTTON_A }, { 5, PAD_BUTTON_B }, { 27, PAD_BUTTON_X }, { 29, PAD_TRIGGER_Z } };
    PADKeyAxisBinding axes[4]
        = { { 79, PAD_AXIS_LEFT_X_POS, 100 }, { 80, PAD_AXIS_LEFT_X_NEG, 100 }, { 82, PAD_AXIS_LEFT_Y_POS, 100 }, { 81, PAD_AXIS_LEFT_Y_NEG, 100 } };
    s32 i;

    if (done || !getenv("PARTYBOARD_DX_TEST_KEYS")) {
        return;
    }
    done = TRUE;
    PADSetKeyboardActive(0, TRUE);
    for (i = 0; i < 4; i++) {
        PADSetKeyButtonBinding(0, buttons[i]);
        PADSetKeyAxisBinding(0, axes[i]);
    }
#endif
}

void BoardDXStatusClear(s32 player)
{
    TestKeysInit();
    memset(&dxStatus[player], 0, sizeof(dxStatus[player]));
}

// Dice-boosting items shake off whatever opponents did to the player, but not effects the player chose.
void BoardDXStatusCancelBad(s32 player)
{
    DXStatus *status = &dxStatus[player];

    status->minus = 0;
    status->poison = 0;
    if (status->reverse != DX_EFFECT_BY_SELF) {
        status->reverse = DX_EFFECT_OFF;
    }
    if (status->speed != DX_EFFECT_BY_SELF) {
        status->speed = DX_EFFECT_OFF;
    }
}

// ---------------------------------------------------------------- item data

// board.bin holds a sprite/model pair per DX item from 0xA3. The 2.x items come after 16 effect models.
static s32 ItemFileGet(s32 item)
{
    s32 file = 0xA3 + (item - DX_ITEM_FIRST) * 2;

    if (item >= DX_ITEM_MYSTERY_SPHERE) {
        file += 16;
    }
    return file;
}

s32 BoardDXItemPickModelGet(s32 item)
{
    return DATA_MAKE_NUM(DATADIR_BOARD, ItemFileGet(item));
}

s32 BoardDXItemModelGet(s32 item)
{
    return DATA_MAKE_NUM(DATADIR_BOARD, ItemFileGet(item) + 1);
}

// Four strings per item: name, quoted name, description, shop line. The 2.x items follow the duel text.
static s32 ItemMesBase(s32 item)
{
    if (item >= DX_ITEM_MYSTERY_SPHERE) {
        return 0x8C + (item - DX_ITEM_MYSTERY_SPHERE) * 4;
    }
    return 0x21 + (item - DX_ITEM_FIRST) * 4;
}

s32 BoardDXItemNameMesGet(s32 item)
{
    return DX_MESS(ItemMesBase(item));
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

// ---------------------------------------------------------------- shops, Item Spaces, bags

static s32 WeightedPick(const s32 *weight)
{
    s32 total = 0;
    s32 roll;
    s32 i;

    for (i = 0; i < DX_ITEM_END; i++) {
        total += weight[i];
    }
    if (total <= 0) {
        return DX_ITEM_MUSHROOM;
    }
    roll = BoardRandMod(total);
    for (i = 0; i < DX_ITEM_END; i++) {
        roll -= weight[i];
        if (roll < 0) {
            return i;
        }
    }
    return DX_ITEM_MUSHROOM;
}

// Table 0 is used for the first third of the game, 1-4 (by placement) for the second and 5-8 for the last.
static const u8 *ShopOddsGet(s32 player)
{
    const u8 *odds = GetDolTextData(DX_ADDR_SHOP_ODDS);
    s32 third = GWSystem.max_turn / 3;
    s32 table = 0;

    if (GWSystem.turn > third * 2) {
        table = 5 + GWPlayer[player].rank;
    }
    else if (GWSystem.turn > third) {
        table = 1 + GWPlayer[player].rank;
    }
    return &odds[table * DX_SHOP_ODDS_STRIDE];
}

void BoardDXShopItemsGet(s32 player, s32 *items)
{
    const u8 *odds = ShopOddsGet(player);
    const u8 *fixed = GetDolTextData(DX_ADDR_SHOP_FIXED);
    s32 weight[DX_ITEM_END];
    s32 count = 0;
    s32 i;

    for (i = 0; i < DX_ITEM_END; i++) {
        weight[i] = odds[i];
    }
    // The first two slots are fixed: one of two mushrooms, then a Skeleton Key.
    if (fixed[0] != 0xFF && fixed[1] != 0xFF) {
        items[count++] = fixed[BoardRandMod(2)];
    }
    if (fixed[2] != 0xFF) {
        items[count++] = fixed[2];
    }
    for (i = 0; i < count; i++) {
        weight[items[i]] = 0;
    }
    while (count < DX_SHOP_ITEMS) {
        items[count] = WeightedPick(weight);
        weight[items[count]] = 0;
        count++;
    }
}

s32 BoardDXShopPriceMinGet(void)
{
    s32 min = BoardDXItemPriceGet(0);
    s32 i;

    for (i = 1; i < DX_ITEM_END; i++) {
        if (BoardDXItemPriceGet(i) < min) {
            min = BoardDXItemPriceGet(i);
        }
    }
    return min;
}

BOOL BoardDXItemRareCheck(s32 item)
{
    switch (item) {
        case DX_ITEM_HIDDEN_BLOCK_CARD:
        case DX_ITEM_BARTER_BOX:
        case DX_ITEM_SUPER_WARP_PIPE:
        case DX_ITEM_CHANCE_CHARM:
        case DX_ITEM_WACKY_WATCH:
        case DX_ITEM_DOUBLE_STAR_CARD:
            return TRUE;
    }
    return FALSE;
}

s32 BoardDXSpaceItemPick(s32 player)
{
    if (getenv("PARTYBOARD_DX_TEST_PICK")) {
        return atoi(getenv("PARTYBOARD_DX_TEST_PICK"));
    }
    const u8 *odds = GetDolTextData(DX_ADDR_SPACE_ODDS);
    s32 turnsLeft = GWSystem.max_turn - GWSystem.turn;
    s32 weight[DX_ITEM_END];
    s32 i;

    for (i = 0; i < DX_ITEM_END; i++) {
        weight[i] = odds[i];
        if (BoardDXItemRareCheck(i) && turnsLeft >= odds[DX_SPACE_RARE_TURNS]) {
            weight[i] = 0;
        }
    }
    // Item 13 is "all the items you can carry", which needs room for more than one.
    if (BoardPlayerItemCount(player) > 1 || BoardPlayerItemFind(player, BOARD_ITEM_ITEM_BAG) != -1) {
        weight[BOARD_ITEM_ITEM_BAG] = 0;
    }
    return WeightedPick(weight);
}

s32 BoardDXSpaceMultiItemPick(void)
{
    const u8 *allowed = GetDolTextData(DX_ADDR_SPACE_MULTI);
    s32 weight[DX_ITEM_END];
    s32 i;

    for (i = 0; i < DX_ITEM_END; i++) {
        weight[i] = allowed[i] != 0;
    }
    return WeightedPick(weight);
}

s32 BoardDXBagItemPick(BOOL fromShop)
{
    s32 item;

    while (1) {
        item = BoardRandMod(DX_ITEM_END);
        if (item == BOARD_ITEM_MINI_MUSHROOM || item == BOARD_ITEM_ITEM_BAG || item == DX_ITEM_WACKY_WATCH) {
            continue;
        }
        if (fromShop
            && (item == DX_ITEM_GADDBRUSH || item == DX_ITEM_FLY_GUY || item == DX_ITEM_POISON_SHROOM_BUNCH || item == DX_ITEM_DOUBLE_DIP)) {
            continue;
        }
        break;
    }
    // Bags bought at a shop double the odds of the best items.
    if (fromShop) {
        switch (item) {
            case BOARD_ITEM_SPARKY_STICKER:
                return DX_ITEM_HIDDEN_BLOCK_CARD;
            case BOARD_ITEM_MEGA_MUSHROOM:
                return DX_ITEM_BARTER_BOX;
            case DX_ITEM_SLOW_BLOCK:
                return DX_ITEM_SUPER_WARP_PIPE;
            case BOARD_ITEM_MINI_MEGA_HAMMER:
                return BOARD_ITEM_MAGIC_LAMP;
        }
    }
    return item;
}

s32 BoardDXSphereItemPick(void)
{
    const u8 *odds = GetDolTextData(DX_ADDR_SPACE_ODDS);
    s32 turnsLeft = GWSystem.max_turn - GWSystem.turn;
    s32 item;

    while (1) {
        item = BoardRandMod(DX_ITEM_END);
        switch (item) {
            case DX_ITEM_SKELETON_KEY:
            case BOARD_ITEM_GADDLIGHT:
            case DX_ITEM_MYSTERY_SPHERE:
            case DX_ITEM_DOUBLE_DIP:
            case BOARD_ITEM_ITEM_BAG:
            case DX_ITEM_WACKY_WATCH:
            case DX_ITEM_DOUBLE_STAR_CARD:
                continue;
            case DX_ITEM_BARTER_BOX:
            case DX_ITEM_SUPER_WARP_PIPE:
            case DX_ITEM_CHANCE_CHARM:
                if (odds[DX_SPACE_RARE_TURNS] < turnsLeft) {
                    continue;
                }
        }
        return item;
    }
}

// ---------------------------------------------------------------- CPU players
// A simplified stand-in for DX's per-character tables and target scoring.

static s32 PlayerScore(s32 player)
{
    return GWStarsGet(player) * 1000 + BoardPlayerCoinsGet(player);
}

static BOOL IsOpponent(s32 player, s32 other)
{
    if (player == other) {
        return FALSE;
    }
    return !(GWTeamGet() && BoardPlayerSameTeamFind(player) == other);
}

static s32 BestOpponentGet(s32 player, BOOL needItems)
{
    s32 best = -1;
    s32 i;

    for (i = 0; i < 4; i++) {
        if (!IsOpponent(player, i) || (needItems && BoardPlayerItemCount(i) == 0)) {
            continue;
        }
        if (best == -1 || PlayerScore(i) > PlayerScore(best)) {
            best = i;
        }
    }
    return best;
}

s32 BoardDXComTargetGet(s32 player, s32 item)
{
    s32 target;

    switch (item) {
        case DX_ITEM_SPEED_BLOCK:
            return player;
        case DX_ITEM_BARTER_BOX:
        case DX_ITEM_PLUNDER_CHEST:
            target = BestOpponentGet(player, TRUE);
            break;
        default:
            target = BestOpponentGet(player, FALSE);
            break;
    }
    if (target == -1) {
        target = (player + 1) % 4;
    }
    return target;
}

s32 BoardDXComItemWeightGet(s32 player, s32 item)
{
    static const s8 weight[DX_ITEM_END - DX_ITEM_FIRST] = {
        6, 5, 7, 9, 0, 8, 8, 6, 2, 7, 6, 0, 4, 5, 7, 5, 6, 3, 5, 7, 5, 4, 6, 6, 9,
    };
    return weight[item - DX_ITEM_FIRST];
}

static s32 ComUseWeightGet(s32 player, s32 item)
{
    s32 turnsLeft = GWSystem.max_turn - GWSystem.turn;
    s32 own = BoardPlayerItemCount(player);
    s32 i;

    switch (item) {
        case DX_ITEM_SKELETON_KEY:
        case DX_ITEM_DOUBLE_STAR_CARD:
            return 0;
        case DX_ITEM_CELLULAR_SHOPPER:
            return BoardPlayerCoinsGet(player) >= 15 && turnsLeft > 0 ? 4 : 0;
        case DX_ITEM_BARTER_BOX:
        case DX_ITEM_GADDBRUSH:
            for (i = 0; i < 4; i++) {
                if (IsOpponent(player, i) && BoardPlayerItemCount(i) >= own) {
                    return 8;
                }
            }
            return 0;
        case DX_ITEM_PLUNDER_CHEST:
            return BestOpponentGet(player, TRUE) != -1 ? 7 : 0;
        case DX_ITEM_WACKY_WATCH:
            return turnsLeft > 5 && GWPlayer[player].rank == 0 ? 5 : 0;
        case DX_ITEM_DOUBLE_DIP:
            return own >= 2 ? 10 : 0;
        case DX_ITEM_CHANCE_CHARM:
            return GWPlayer[player].rank != 0 ? 6 : 0;
        case DX_ITEM_DUELING_SWORDS:
            return BoardPlayerCoinsGet(player) >= 10 ? 5 : 0;
        case DX_ITEM_REVERSE_MUSHROOM:
        case DX_ITEM_SLOW_BLOCK:
            return 2;
    }
    return BoardDXComItemWeightGet(player, item);
}

s32 BoardDXComUseItemGet(s32 player)
{
    s32 testBoard, testItem;
    const char *env = getenv("PARTYBOARD_DX_TEST");
    s32 best = BOARD_ITEM_NONE;
    s32 bestWeight = 0;
    s32 i;

    if (env && sscanf(env, "%d,%d", &testBoard, &testItem) == 2 && BoardDXItemCheck(testItem) && testItem != DX_ITEM_DOUBLE_STAR_CARD && BoardPlayerItemFind(player, testItem) != -1) {
        return testItem; // test mode always tries the item out
    }
    for (i = 0; i < 3; i++) {
        s32 item = GWPlayer[player].items[i];
        s32 weight;

        if (!BoardDXItemCheck(item)) {
            continue;
        }
        weight = ComUseWeightGet(player, item);
        if (weight > bestWeight) {
            best = item;
            bestWeight = weight;
        }
    }
    return best;
}

// ---------------------------------------------------------------- turn flow

void BoardDXItemUseStart(s32 player, s32 item)
{
    DXStatus *status = &dxStatus[player];

    if (!BoardDXCheck()) {
        return;
    }
    OSReport("DX item %d used by player %d\n", item, player);
    if (status->doubleDip > 0) {
        status->doubleDip--;
    }
    switch (item) {
        case BOARD_ITEM_MEGA_MUSHROOM:
        case BOARD_ITEM_SUPER_MINI_MUSHROOM:
            status->extraDice += 1;
            BoardDXStatusCancelBad(player);
            break;
        case BOARD_ITEM_SUPER_MEGA_MUSHROOM:
            status->extraDice += 2;
            BoardDXStatusCancelBad(player);
            break;
    }
}

void BoardDXRollStart(s32 player)
{
    s32 prev = BoardItemPrevGet();

    if (!BoardDXCheck()) {
        return;
    }
    if (dxStatus[player].doubleDip > 0 || prev == BOARD_ITEM_ITEM_BAG || prev == DX_ITEM_GADDBRUSH) {
        BoardItemPrevSet(BOARD_ITEM_NONE);
    }
}

s32 BoardDXRollValueGet(s32 player, s32 value)
{
    if (getenv("PARTYBOARD_DX_TEST_ROLL")) {
        return atoi(getenv("PARTYBOARD_DX_TEST_ROLL"));
    }
    DXStatus *status = &dxStatus[player];

    if (!BoardDXCheck()) {
        return value;
    }
    if (status->speed) {
        return 9 + BoardRandMod(2);
    }
    if (status->slow) {
        return status->slow;
    }
    if (status->poison) {
        return 1 + BoardRandMod(3);
    }
    return value;
}

// Shows a message with whatever portrait is active and closes it on its own for CPU players.
void BoardDXWinExec(s32 mess, s32 player)
{
    BoardWinCreate(1, mess, 1);
    BoardWinPlayerSet(player);
    BoardWinKeyWait();
    if (GWPlayer[player].com) {
        HuPrcSleep(60);
    }
    else {
        BoardWinWait();
    }
    BoardWinKill();
}

void BoardDXResumeSet(s32 player)
{
    resumePlayer = player;
}

BOOL BoardDXResumeCheck(void)
{
    return resumePlayer != -1;
}

void BoardDXResumeClear(void)
{
    resumePlayer = -1;
}

// ---------------------------------------------------------------- Skeleton Key

static BOOL KeyPromptExec(s32 player, s32 messAsk, s32 messYes, s32 messNo)
{
    BOOL used = FALSE;
    s32 choice;

    dxPortrait = DX_PORTRAIT_KEY;
    BoardPlayerIdleSet(player);
    while (1) {
        BoardWinCreateChoice(1, DX_MESS(messAsk), 1, 0);
        BoardWinPlayerSet(player);
        BoardWinWait();
        choice = BoardWinChoiceGet();
        BoardWinKill();
        if (choice != 2) {
            break;
        }
        BoardViewMapExec(player);
    }
    if (choice == 0) {
        BoardDXWinExec(DX_MESS(messYes), player);
        BoardPlayerItemRemove(player, BoardPlayerItemFind(player, DX_ITEM_SKELETON_KEY));
        dxStatus[player].skeleton = 1;
        used = TRUE;
    }
    else {
        BoardDXWinExec(DX_MESS(messNo), player);
    }
    dxPortrait = DX_PORTRAIT_NONE;
    return used;
}

static BOOL KeyUsableCheck(s32 player)
{
    // CPU players never open gates yet.
    return BoardDXCheck() && !GWPlayer[player].com && !dxStatus[player].skeleton && !dxStatus[player].reverse && BoardPlayerSizeGet(player) == 0
        && !GWPlayer[player].bowser_suit && BoardPlayerItemFind(player, DX_ITEM_SKELETON_KEY) != -1;
}

void BoardDXGateKeyExec(s32 player)
{
    BoardSpace *space;
    s32 i;

    if (!KeyUsableCheck(player)) {
        return;
    }
    space = BoardSpaceGet(0, GWPlayer[player].space_curr);
    for (i = 0; i < space->link_cnt; i++) {
        if (BoardSpaceFlagGet(0, space->link[i]) & 0x20000000) {
            KeyPromptExec(player, 0x7C, 0x7D, 0x81);
            return;
        }
    }
}

// Only the item minigame on each board accepts a key, not the coin one.
BOOL BoardDXMinigameKeyExec(s32 player, s32 space)
{
    static const s16 itemGameSpace[6] = { 0x05, 0x71, 0x13, 0x63, 0x5E, 0x65 };
    s32 board = GWBoardGet();

    if (board < 0 || board >= 6 || itemGameSpace[board] != space || !KeyUsableCheck(player)) {
        return FALSE;
    }
    return KeyPromptExec(player, 0x7E, 0x7F, 0x81);
}

// ---------------------------------------------------------------- Reverse Mushroom

typedef struct {
    u8 board;
    u8 space;
    u8 mask; // board state bits, 0 = always applies
    u8 value;
    s16 link[2]; // 0, 0 = dead end, bounce back
} ReverseFix;

// Exceptions taken from DX 2.0.3's ReverseTracker. The first matching row wins. Board state bits are in PC bit order.
static const ReverseFix reverseFixTbl[] = {
    { 0, 0x22, 0, 0, { 0x7C } }, { 0, 0x2E, 0, 0, { 0x7B } }, { 0, 0x33, 0, 0, { 0x7B } }, { 0, 0x34, 0, 0, { 0x35 } },
    { 0, 0x52, 0, 0, { 0x69 } }, { 0, 0x69, 0, 0, { 0x68 } }, { 0, 0x6B, 0, 0, { 0x69 } }, { 0, 0x6C, 0, 0, { 0 } },
    { 0, 0x79, 0, 0, { 0x72 } }, { 0, 0x80, 0, 0, { 0 } },
    { 1, 0x09, 0, 0, { 0x5E } }, { 1, 0x19, 0, 0, { 0x1A } }, { 1, 0x4F, 0, 0, { 0x4E } }, { 1, 0x57, 0, 0, { 0x58 } },
    { 1, 0x6B, 0, 0, { 0 } }, { 1, 0x6F, 0, 0, { 0 } }, { 1, 0x78, 0, 0, { 0 } }, { 1, 0x7A, 0, 0, { 0 } },
    { 2, 0x21, 0, 0, { 0x22 } }, { 2, 0x3D, 0, 0, { 0x0C } }, { 2, 0x41, 0, 0, { 0x40 } }, { 2, 0x43, 0, 0, { 0 } },
    { 2, 0x4B, 0xFF, 0, { 0x4A, 0x09 } }, { 2, 0x4B, 0, 0, { 0x4A } }, { 2, 0x4E, 0, 0, { 0x4D, 0x4F } }, { 2, 0x54, 0, 0, { 0x2D } },
    { 2, 0x70, 0, 0, { 0 } }, { 2, 0x86, 0xFF, 0, { 0x0C } }, { 2, 0x86, 0, 0, { 0 } },
    { 3, 0x01, 0, 0, { 0x02 } }, { 3, 0x08, 0, 0, { 0x07 } }, { 3, 0x11, 0, 0, { 0x25 } }, { 3, 0x12, 0, 0, { 0 } },
    { 3, 0x13, 0, 0, { 0x64 } }, { 3, 0x14, 0, 0, { 0x13 } }, { 3, 0x1A, 0, 0, { 0x19 } }, { 3, 0x21, 0xFF, 1, { 0 } },
    { 3, 0x21, 0, 0, { 0x52 } }, { 3, 0x26, 0xFF, 1, { 0 } }, { 3, 0x26, 0, 0, { 0x58 } }, { 3, 0x46, 0xFF, 1, { 0 } },
    { 3, 0x46, 0, 0, { 0x19 } }, { 3, 0x4D, 0, 0, { 0x4C } }, { 3, 0x5C, 0, 0, { 0 } }, { 3, 0x64, 0, 0, { 0x12 } },
    { 4, 0x01, 0, 0, { 0x3C } }, { 4, 0x22, 0, 0, { 0 } }, { 4, 0x2D, 0, 0, { 0x50 } }, { 4, 0x2E, 0, 0, { 0 } },
    { 4, 0x34, 0, 0, { 0x50 } }, { 4, 0x45, 0, 0, { 0x44 } }, { 4, 0x4C, 0, 0, { 0x44 } }, { 4, 0x65, 0, 0, { 0x4A } },
    { 4, 0x66, 0, 0, { 0x4A } },
    { 5, 0x02, 0, 0, { 0 } }, { 5, 0x03, 0, 0, { 0x42 } }, { 5, 0x0C, 0, 0, { 0x64 } }, { 5, 0x14, 0x02, 0x02, { 0 } },
    { 5, 0x14, 0, 0, { 0x10 } }, { 5, 0x17, 0, 0, { 0x16 } }, { 5, 0x2D, 0, 0, { 0 } }, { 5, 0x41, 0x02, 0, { 0 } },
    { 5, 0x41, 0, 0, { 0x10 } }, { 5, 0x54, 0x01, 0x01, { 0 } }, { 5, 0x54, 0, 0, { 0x29 } }, { 5, 0x55, 0, 0, { 0 } },
    { 5, 0x64, 0, 0, { 0x0B } }, { 5, 0x7A, 0x01, 0, { 0 } }, { 5, 0x7A, 0, 0, { 0x29 } },
};

// While reversed, a player walks along a copy of the space whose links point back to where players come from.
BoardSpace *BoardDXJunctionSpaceGet(s32 player, BoardSpace *space)
{
    static BoardSpace reversed;
    s32 curr = GWPlayer[player].space_curr;
    s32 count = 0;
    s32 i;

    if (!dxStatus[player].reverse || space != BoardSpaceGet(0, curr)) {
        return space;
    }
    reversed = *space;
    for (i = 0; i < ARRAY_COUNT(reverseFixTbl); i++) {
        const ReverseFix *fix = &reverseFixTbl[i];

        if (fix->board != GWBoardGet() || fix->space != curr || (GWSystem.board_data[0] & fix->mask) != fix->value) {
            continue;
        }
        while (count < 2 && fix->link[count] != 0) {
            reversed.link[count] = fix->link[count];
            count++;
        }
        break;
    }
    if (i == ARRAY_COUNT(reverseFixTbl)) {
        for (i = 1; i <= BoardSpaceCountGet(0) && count < 3; i++) {
            BoardSpace *other = BoardSpaceGet(0, i);

            if (other->link_cnt > 0 && other->link[0] == curr) {
                reversed.link[count++] = i;
            }
        }
    }
    if (count == 0) {
        dxStatus[player].reverse = DX_EFFECT_OFF;
        return space;
    }
    reversed.link_cnt = count;
    return &reversed;
}

// ---------------------------------------------------------------- Dueling Swords

static struct {
    s8 active;
    s8 player;
    s8 rival;
    s16 coins[2];
    s8 stars[2];
    PlayerConfig config[4];
} duel;

static BOOL DuelStarCheck(s32 player, s32 rival)
{
    return GWStarsGet(rival) > 0 && (GWStarsGet(player) > 0 || BoardPlayerCoinsGet(player) >= 50);
}

static BOOL DuelCoinCheck(s32 player, s32 rival)
{
    return BoardPlayerCoinsGet(player) > 0 && BoardPlayerCoinsGet(rival) > 0;
}

// Shows a menu. pick is the option CPU players take.
static s32 DuelChoiceExec(s32 player, s32 mess, const BOOL *enabled, s32 count, s32 pick, char (*insert)[4])
{
    s32 first = 0;
    s32 choice;
    s32 i;

    while (first < count - 1 && !enabled[first]) {
        first++;
    }
    if (GWPlayer[player].com) {
        HuPrcSleep(20);
        return enabled[pick] ? pick : first;
    }
    BoardWinCreateChoice(1, DX_MESS(mess), 1, first);
    for (i = 0; i < count; i++) {
        if (!enabled[i]) {
            BoardWinChoiceDisable(i);
        }
    }
    if (mess == 0x9A) {
        for (i = 0; i < 4; i++) {
            BoardWinInsertMesSet(BoardPlayerGetCharMess(i), i);
        }
    }
    if (insert) {
        BoardWinInsertMesSetPtr(MAKE_MESSID_PTR(insert[0]), 2);
        BoardWinInsertMesSetPtr(MAKE_MESSID_PTR(insert[1]), 3);
    }
    BoardWinPlayerSet(player);
    BoardWinWait();
    choice = BoardWinChoiceGet();
    BoardWinKill();
    return choice;
}

static void DuelPay(s32 player, s32 coins, s32 stars, s32 dir)
{
    s32 i;

    for (i = 0; i < coins; i++) {
        BoardPlayerCoinsAdd(player, dir);
        HuAudFXPlay(dir > 0 ? 7 : 14);
        HuPrcSleep(2);
    }
    if (stars) {
        BoardPlayerStarsAdd(player, stars * dir);
        HuAudFXPlay(8);
        HuPrcSleep(20);
    }
}

// Lets the player set up the duel. Returns FALSE if nobody can be challenged.
static BOOL DuelSetup(s32 player)
{
    static char betStr[2][4];
    BOOL enabled[4];
    BOOL any = FALSE;
    s32 step = 0;
    s32 rival = -1;
    s32 choice;
    s32 max;
    s32 i;

    memset(&duel, 0, sizeof(duel));
    for (i = 0; i < 4; i++) {
        enabled[i] = IsOpponent(player, i) && (DuelStarCheck(player, i) || DuelCoinCheck(player, i));
        any |= enabled[i];
    }
    dxPortrait = DX_PORTRAIT_DUEL;
    if (!any) {
        HuAudFXPlay(56);
        BoardDXWinExec(DX_MESS(0x9C), player);
        dxPortrait = DX_PORTRAIT_NONE;
        return FALSE;
    }
    BoardMusStart(0, 4, 127, 0);
    HuAudFXPlay(54);
    BoardDXWinExec(DX_MESS(0x84), player);
    while (step < 3) {
        BOOL option[4];

        if (step == 0) {
            rival = DuelChoiceExec(player, 0x9A, enabled, 4, BoardDXComTargetGet(player, DX_ITEM_DUELING_SWORDS), NULL);
            if (rival < 0) {
                continue;
            }
            step = 1;
        }
        else if (step == 1) { // the prize
            option[0] = DuelCoinCheck(player, rival);
            option[1] = DuelStarCheck(player, rival);
            choice = DuelChoiceExec(player, 0x86, option, 2, option[1] ? 1 : 0, NULL);
            step = choice < 0 ? 0 : choice == 0 ? 2 : 4;
        }
        else if (step == 2) { // coins against coins
            max = BoardPlayerCoinsGet(player);
            if (BoardPlayerCoinsGet(rival) < max) {
                max = BoardPlayerCoinsGet(rival);
            }
            snprintf(betStr[0], sizeof(betStr[0]), "%d", (int)(max / 2 > 0 ? max / 2 : 1));
            snprintf(betStr[1], sizeof(betStr[1]), "%d", (int)max);
            option[0] = max >= 10;
            option[1] = max >= 20;
            option[2] = option[3] = TRUE;
            choice = DuelChoiceExec(player, 0x9B, option, 4, 2, betStr);
            if (choice < 0) {
                step = 1;
                continue;
            }
            duel.coins[0] = duel.coins[1] = choice == 0 ? 10 : choice == 1 ? 20 : choice == 2 ? (max / 2 > 0 ? max / 2 : 1) : max;
            step = 3;
        }
        if (step == 4) { // a star or 50 coins against a star
            option[0] = GWStarsGet(player) > 0;
            option[1] = BoardPlayerCoinsGet(player) >= 50;
            choice = DuelChoiceExec(player, 0x87, option, 2, option[1] ? 1 : 0, NULL);
            if (choice < 0) {
                step = 1;
                continue;
            }
            duel.stars[1] = 1;
            if (choice == 0) {
                duel.stars[0] = 1;
            }
            else {
                duel.coins[0] = 50;
            }
        }
    }
    duel.player = player;
    duel.rival = rival;
    DuelPay(player, duel.coins[0], duel.stars[0], -1);
    DuelPay(rival, duel.coins[1], duel.stars[1], -1);
    HuAudFXPlay(55);
    BoardDXWinExec(DX_MESS(0x88), player);
    dxPortrait = DX_PORTRAIT_NONE;
    return TRUE;
}

void BoardDXDuelExec(s32 player)
{
    static s8 played[5]; // each duel minigame comes up once before any repeats
    s32 game;
    s32 i;

    if (!DuelSetup(player)) {
        return;
    }
    memcpy(duel.config, GWPlayerCfg, sizeof(duel.config));
    // The one-on-one minigames read the first two player slots.
    GWPlayerCfg[0] = duel.config[duel.player];
    GWPlayerCfg[1] = duel.config[duel.rival];
    GWPlayerCfg[0].group = 0;
    GWPlayerCfg[1].group = 1;
    for (i = 0; i < 5 && played[i]; i++) { }
    if (i == 5) {
        memset(played, 0, sizeof(played));
    }
    do {
        game = BoardRandMod(5);
    } while (played[game]);
    played[game] = 1;

    duel.active = 1;
    BoardDXResumeSet(player);
    BoardAudSeqFadeOut(0, 1000);
    _SetFlag(FLAG_ID_MAKE(1, 14));
    WipeColorSet(255, 255, 255);
    WipeCreate(WIPE_MODE_OUT, WIPE_TYPE_NORMAL, -1);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    HuAudFXAllStop();
    _SetFlag(FLAG_ID_MAKE(1, 28));
    GWMGAvailSet(445 + game);
    GWSystem.mg_next = 44 + game;
    _SetFlag(FLAG_ID_MAKE(1, 3));
    OSReport("DX duel: %d vs %d, minigame %d\n", duel.player, duel.rival, 445 + game);
    BoardNextOvlSet(DLL_instdll);
    HuPrcSleep(-1);
}

// Runs when the board reloads after the duel minigame. Returns FALSE if no duel was on.
BOOL BoardDXDuelReturnExec(void)
{
    s32 winner = -1;
    s32 player = duel.player;

    if (!duel.active) {
        return FALSE;
    }
    duel.active = 0;
    if (GWPlayerCoinWinGet(0) >= 10) {
        winner = duel.player;
    }
    else if (GWPlayerCoinWinGet(1) >= 10) {
        winner = duel.rival;
    }
    OSReport("DX duel result: %d %d, winner %d\n", GWPlayerCoinWinGet(0), GWPlayerCoinWinGet(1), winner);
    GWPlayerCoinWinSet(0, 0);
    GWPlayerCoinWinSet(1, 0);
    memcpy(GWPlayerCfg, duel.config, sizeof(duel.config));

    BoardCameraMoveSet(0);
    BoardCameraTargetPlayerSet(player);
    BoardCameraViewSet(2);
    BoardCameraMotionWait();
    BoardCameraMoveSet(1);
    WipeCreate(WIPE_MODE_IN, WIPE_TYPE_NORMAL, 21);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    _ClearFlag(FLAG_ID_MAKE(1, 28));
    BoardStatusShowSetAll(1);
    dxPortrait = DX_PORTRAIT_DUEL;
    if (winner == -1) {
        HuAudFXPlay(56);
        BoardDXWinExec(DX_MESS(0x8A), player);
        DuelPay(duel.player, duel.coins[0], duel.stars[0], 1);
        DuelPay(duel.rival, duel.coins[1], duel.stars[1], 1);
    }
    else {
        HuAudFXPlay(54);
        BoardWinCreate(1, DX_MESS(0x89), 1);
        BoardWinInsertMesSet(BoardPlayerGetCharMess(winner), 0);
        BoardWinPlayerSet(player);
        BoardWinKeyWait();
        if (GWPlayer[player].com) {
            HuPrcSleep(60);
        }
        else {
            BoardWinWait();
        }
        BoardWinKill();
        DuelPay(winner, duel.coins[0] + duel.coins[1], duel.stars[0] + duel.stars[1], 1);
    }
    dxPortrait = DX_PORTRAIT_NONE;
    return TRUE;
}
