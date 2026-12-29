#include "port/legacy.h"
#include "port/mods.h"
#include "port/n64mg.h"
#include "game/board/dx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/audio.h"
#include "game/board/audio.h"
#include "game/board/ui.h"
#include "game/board/view.h"
#include "game/board/com.h"
#include "game/board/com_path.h"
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
#define DX_ADDR_COM_PREFER 0x80071AA0
#define DX_ADDR_BLOCK_ODDS 0x80072104
#define DX_ADDR_PRICE 0x80071F08
#define DX_ADDR_SHOP_ODDS 0x80071F30
#define DX_ADDR_SHOP_FIXED (DX_ADDR_SHOP_ODDS + 0x1C2)

#define DX_SHOP_ODDS_STRIDE 50
#define DX_COM_PREFER_STRIDE 50
#define DX_SPACE_RARE_TURNS 0x2C // offset in the space odds table: rare items appear once fewer turns than this are left

#define DX_MESS(no) MAKE_MESSID(0x37, no)

// Character numbers
enum { CHAR_LUIGI = 1, CHAR_WARIO = 4, CHAR_DK = 5, CHAR_WALUIGI = 7 };

DXStatus dxStatus[4];
s32 dxPortrait;
s8 dxRemoteEvent;

static s8 resumePlayer = -1;
static s16 blockSpace[3]; // coins, Star, item
static s16 blockSpaceLast;

static struct {
    s8 active;
    s8 turnEnd; // started by sharing a space, the turn is over afterwards
    s8 player;
    s8 rival;
    s16 coins[2];
    s8 stars[2];
    PlayerConfig config[4];
} duel;

// ---------------------------------------------------------------- test aids

static void TestComTable(void);
static void TestJunctionRules(void);
void BoardLast5Exec(void);

// PARTYBOARD_DX_TEST="board,item,com" gives every player the item at the start of each turn.
void BoardDXTestTurnStart(s32 player)
{
    if (getenv("PARTYBOARD_DX_TEST")) {
        OSReport("DX mem: turn %d player %d data %dK in %d blocks, system %dK, dvd %dK, on %d with %d stars and %d coins\n", GWSystem.turn, player,
            (int)(HuMemUsedMallocSizeGet(HEAP_DATA) / 1024), (int)HuMemUsedMallocBlockGet(HEAP_DATA), (int)(HuMemUsedMallocSizeGet(HEAP_SYSTEM) / 1024),
            (int)(HuMemUsedMallocSizeGet(HEAP_DVD) / 1024), GWPlayer[player].space_curr, GWPlayer[player].stars, GWPlayer[player].coins);
    }
    const char *env = getenv("PARTYBOARD_DX_TEST");
    s32 board, item;

    if (getenv("PARTYBOARD_DX_TEST_STICKER") && player == 0 && GWSystem.turn == 1) {
        GWPlayer[1].spark = 1;
        GWPlayer[1].space_shock = BoardSpaceGet(0, BoardSpaceGet(0, GWPlayer[0].space_curr)->link[0])->link[0];
    }
    if (getenv("PARTYBOARD_DX_TEST_FROM") && ((player == 0 && GWSystem.turn == 1) || getenv("PARTYBOARD_DX_TEST_FROM_ALL"))) {
        // start at this space, or list the junction rules with 0. On a legacy board also with the number from the old game: o81
        const char *from = getenv("PARTYBOARD_DX_TEST_FROM");
        s32 space = from[0] == 'o' ? partyboard_legacy_space(atoi(from + 1)) : atoi(from);
        Vec pos;

        if (space == 0) {
            s32 i;

            TestJunctionRules();
            for (i = 1; i <= BoardSpaceCountGet(0); i++) {
                BoardSpace *spaceP = BoardSpaceGet(0, i);
                s32 j;

                OSReport("SP %d: type %d flag %08x links %d: %d %d\n", i, spaceP->type, spaceP->flag, spaceP->link_cnt, spaceP->link[0], spaceP->link[1]);
                for (j = 0; j < spaceP->link_cnt; j++) {
                    if (BoardSpaceFlagGet(0, spaceP->link[j]) & 0x20000000) {
                        OSReport("DX gate: from %d to %d flags %08x\n", i, spaceP->link[j], BoardSpaceFlagGet(0, spaceP->link[j]));
                    }
                }
            }
        }
        else {
            GWPlayer[player].space_curr = space;
            BoardSpacePosGet(0, space, &pos);
            BoardPlayerPosSetV(player, &pos);
        }
    }
    if (getenv("PARTYBOARD_DX_TEST_TOUR") && atoi(getenv("PARTYBOARD_DX_TEST_TOUR")) == 3) { // stands in front of the gates, shut and open
        s32 i, j, num = 0;

        for (i = 1; player == 0 && i <= BoardSpaceCountGet(0); i++) {
            for (j = 0; j < BoardSpaceGet(0, i)->link_cnt; j++) {
                const s32 to = BoardSpaceGet(0, i)->link[j];
                Vec pos;

                if (!(BoardSpaceFlagGet(0, to) & 0x20000000)) {
                    continue;
                }
                num++;
                GWPlayer[player].space_curr = i;
                GWPlayer[player].space_next = -1;
                BoardSpacePosGet(0, i, &pos);
                BoardPlayerPosSetV(player, &pos);
                HuPrcSleep(50);
                OSReport("DX tour: gate%d_shut\n", num);
                HuPrcSleep(80);
                GWPlayer[player].space_next = to;
                HuPrcSleep(50);
                OSReport("DX tour: gate%d_open\n", num);
                HuPrcSleep(80);
            }
        }
        if (player == 0) {
            OSReport("DX tour: end\n");
        }
    }
    else if (getenv("PARTYBOARD_DX_TEST_TOUR") && player == 0) { // stands for a moment at every shop, lottery, Boo and star of the board, for pictures
        static const struct { u32 flag; const char *name; } places[] = { { 0x80000, "shop1" }, { 0x100000, "shop2" }, { 0x10000000, "lottery" }, { 0x08000000, "boo" } };
        s32 i;

        for (i = 0; i < 12; i++) {
            const s32 space = i < 4 ? BoardSpaceFlagSearch(0, places[i].flag) : BoardSpaceStarGet(i - 4);
            Vec pos;

            if (i >= 4) {
                BoardSpaceStarSetIndex(i - 4);
            }
            BoardSpacePosGet(0, space, &pos);
            BoardPlayerPosSetV(player, &pos);
            if (atoi(getenv("PARTYBOARD_DX_TEST_TOUR")) == 2) { // goes into all four
                if (i < 4) {
                    GWPlayer[player].space_curr = space;
                    BoardPlayerCoinsSet(player, 60);
                    while (BoardPlayerItemCount(player) > 0) {
                        BoardPlayerItemRemove(player, 0);
                    }
                    BoardSpaceWalkExec(player, space);
                    BoardPlayerPosGet(player, &pos);
                    OSReport("DX visit: %s, back on the path at %d %d of %d %d\n", places[i].name, (int)pos.x, (int)pos.z,
                        (int)BoardSpaceGet(0, space)->pos.x, (int)BoardSpaceGet(0, space)->pos.z);
                }
                continue;
            }
            HuPrcSleep(40);
            if (i < 4) {
                OSReport("DX tour: %s\n", places[i].name);
            }
            else {
                OSReport("DX tour: star%d\n", i - 3);
            }
            HuPrcSleep(80);
        }
        OSReport("DX tour: end\n");
    }
    if (getenv("PARTYBOARD_DX_TEST_TURN") && player == 0 && GWSystem.turn == 1) {
        GWSystem.turn = atoi(getenv("PARTYBOARD_DX_TEST_TURN"));
    }
    if (getenv("PARTYBOARD_DX_TEST_LAST5") && player == 0) {
        BoardLast5Exec();
    }
    if (getenv("PARTYBOARD_DX_TEST_POOL") && player == 0 && GWSystem.turn == 1) { // which old minigames come up, of so many choices
        s32 kind, i;

        for (kind = 0; kind < N64MG_KINDS; kind++) {
            for (i = atoi(getenv("PARTYBOARD_DX_TEST_POOL")); i > 0; i--) {
                s32 no = BoardOldMinigamePick(kind);

                OSReport("DX pool: %d %d %s\n", kind, no < 0 ? 0 : partyboard_n64mg_game(no), no < 0 ? "-" : partyboard_n64mg_name(no));
            }
        }
    }
    if (getenv("PARTYBOARD_DX_TEST_MG64") && player == 0 && GWSystem.turn <= 2) { // game,number: one of the old games' minigames
        static const s8 groups[N64MG_KINDS][4] = { { 0, 1, 2, 3 }, { 0, 1, 1, 1 }, { 0, 0, 1, 1 }, { 0, 1, 2, 3 }, { 0, 1, 1, 1 }, { 0, 1, 2, 2 } };
        s32 no = atoi(getenv("PARTYBOARD_DX_TEST_MG64"));
        s32 i;

        for (i = 0; i < 4; i++) {
            GWPlayerCfg[i].group = groups[partyboard_n64mg_kind(no)][i];
        }
        printf("DX test: old minigame %d: %s\n", no, partyboard_n64mg_name(no));
        GWSystem.mg_next = partyboard_n64mg_set(no);
        _SetFlag(FLAG_ID_MAKE(1, 2));
        if (!getenv("PARTYBOARD_DX_TEST_RULES")) {
            _ClearFlag(FLAG_ID_MAKE(0, 11));
        }
        BoardNextOvlSet(DLL_instdll);
        HuPrcSleep(-1);
    }
    if (getenv("PARTYBOARD_DX_TEST_MG") && player == 0 && GWSystem.turn <= 2) {
        s32 game = atoi(getenv("PARTYBOARD_DX_TEST_MG")) - 401;
        s32 type = mgInfoTbl[game].type;
        s32 solo = getenv("PARTYBOARD_DX_TEST_SOLO") ? atoi(getenv("PARTYBOARD_DX_TEST_SOLO")) : 0; // who is alone in 1 vs. 3
        s32 i;

        for (i = 0; i < 4; i++) {
            GWPlayerCfg[i].group = type == 0 ? i : type == 1 ? i != solo : i / 2;
            if (getenv("PARTYBOARD_DX_TEST_IDLE")) {
                GWPlayerCfg[i].iscom = FALSE; // nobody touches a pad
            }
        }
        OSReport("DX test: minigame %d type %d\n", game + 401, type);
        GWMGAvailSet(game + 401);
        GWSystem.mg_next = game;
        _SetFlag(FLAG_ID_MAKE(1, 2));
        _ClearFlag(FLAG_ID_MAKE(0, 11)); // no instructions
        BoardNextOvlSet(DLL_instdll);
        HuPrcSleep(-1);
    }
    if (getenv("PARTYBOARD_DX_TEST_COM") && BoardPlayerItemCount(player) < 3 && atoi(getenv("PARTYBOARD_DX_TEST_COM")) != 3) {
        BoardPlayerItemAdd(player, BoardRandMod(DX_ITEM_END)); // a random item every turn, for long CPU games
        OSReport("DX com: turn %d player %d char %d space %d coins %d stars %d items %d %d %d\n", GWSystem.turn, player, GWPlayer[player].character,
            GWPlayer[player].space_curr, BoardPlayerCoinsGet(player), GWStarsGet(player), GWPlayer[player].items[0], GWPlayer[player].items[1],
            GWPlayer[player].items[2]);
    }
    if (getenv("PARTYBOARD_DX_TEST_COM") && atoi(getenv("PARTYBOARD_DX_TEST_COM")) == 2 && player == 0) {
        TestComTable();
    }
    if (env && sscanf(env, "%d,%d", &board, &item) == 2 && item >= 0) {
        GWPlayer[player].items[0] = item;
        if (player == 0 && GWSystem.turn == 1) {
            // Spread the others out and hand them something worth taking.
            static const s8 items[4][3] = { { 0, 0, 0 }, { 0, 8, -1 }, { 15, -1, -1 }, { 16, 26, 27 } };
            s32 i, j;

            GWPlayer[0].items[1] = getenv("PARTYBOARD_DX_TEST_COM") ? BOARD_ITEM_NONE : 5;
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
    // PARTYBOARD_DX_TEST_SPACE=type|star|gate|door|lottery moves the first player to just before such a space on turn one,
    // PARTYBOARD_DX_TEST_ROLL=n fixes every die, PARTYBOARD_DX_TEST_PICK=n fixes what an Item Space gives,
    // PARTYBOARD_DX_TEST_BLOCK=1..3 puts a hidden block on every space, PARTYBOARD_DX_TEST_TURN=n starts at turn n,
    // PARTYBOARD_DX_TEST_DUEL=0..4 picks the duel minigame, PARTYBOARD_DX_TEST_MG=401.. goes straight to that minigame,
    // PARTYBOARD_DX_TEST_COM=1 hands out random items and leaves their use to the CPU rules, 2 also lists every decision,
    // PARTYBOARD_DX_TEST_SHOP=1 opens the shop there straight away.
    if (getenv("PARTYBOARD_DX_TEST_COINS")) { // everyone's coins, set every turn
        BoardPlayerCoinsSet(player, atoi(getenv("PARTYBOARD_DX_TEST_COINS")));
    }
    if (getenv("PARTYBOARD_DX_TEST_STARS")) { // the same with everyone's stars
        BoardPlayerStarsAdd(player, atoi(getenv("PARTYBOARD_DX_TEST_STARS")) - GWStarsGet(player));
    }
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
            else if (strcmp(env, "lottery") == 0) {
                match = (BoardSpaceFlagGet(0, goal) & 0x10000000) != 0;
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

// Test mode only: binds A, B, X, Y, Z, R, Return and the arrow keys to the first controller port.
void TestKeysInit(void)
{
#ifdef TARGET_PC
    static BOOL done;
    PADKeyButtonBinding buttons[7] = { { 4, PAD_BUTTON_A }, { 5, PAD_BUTTON_B }, { 27, PAD_BUTTON_X }, { 29, PAD_TRIGGER_Z }, { 40, PAD_BUTTON_START },
        { 28, PAD_BUTTON_Y }, { 21, PAD_TRIGGER_R } };
    PADKeyAxisBinding axes[4]
        = { { 79, PAD_AXIS_LEFT_X_POS, 100 }, { 80, PAD_AXIS_LEFT_X_NEG, 100 }, { 82, PAD_AXIS_LEFT_Y_POS, 100 }, { 81, PAD_AXIS_LEFT_Y_NEG, 100 } };
    s32 i;

    if (done || !getenv("PARTYBOARD_DX_TEST_KEYS")) {
        return;
    }
    done = TRUE;
    PADSetKeyboardActive(0, TRUE);
    for (i = 0; i < 7; i++) {
        if (!PADSetKeyButtonBinding(0, buttons[i])) {
            OSReport("DX test: no key for %x\n", buttons[i].padButton);
        }
    }
    for (i = 0; i < 4; i++) {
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
BOOL BoardDXLast5Check(void)
{
    return BoardDXCheck() && GWSystem.max_turn - GWSystem.turn < 5;
}

// Called for a new game only.
void BoardDXGameInit(void)
{
    s32 i;

    for (i = 0; i < 4; i++) {
        BoardDXStatusClear(i);
    }
    BoardDXResumeClear();
    memset(blockSpace, 0, sizeof(blockSpace));
    blockSpaceLast = 0;
    memset(&duel, 0, sizeof(duel));
    BoardDXSoloClear();
}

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

// "Anything" options: the same odds for every item.
static s32 AnyItemWeightGet(s32 item, BOOL noWatch)
{
    return !(noWatch && item == DX_ITEM_WACKY_WATCH);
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
    s32 reserved = partyboard_mod(MOD_SHOP_FIXED);
    s32 weight[DX_ITEM_END];
    s32 count = 0;
    s32 i;

    for (i = 0; i < DX_ITEM_END; i++) {
        weight[i] = odds[i];
        if (partyboard_mod(MOD_SHOP_ITEMS)) {
            weight[i] = AnyItemWeightGet(i, partyboard_mod(MOD_SHOP_ITEMS) == 2);
        }
    }
    // The first two slots are fixed: one of two mushrooms, then a Skeleton Key.
    if (fixed[0] != 0xFF && fixed[1] != 0xFF && reserved < 2) {
        items[count] = fixed[BoardRandMod(2)];
        if (reserved == 1 && items[count] == DX_ITEM_GOLDEN_MUSHROOM) {
            items[count] = DX_ITEM_WARP_BLOCK;
        }
        count++;
    }
    if (GWLegacyGet() >= 0 && BoardSpaceFlagSearch(0, 0x20000000) <= 0) {
        weight[DX_ITEM_SKELETON_KEY] = 0; // nothing there has a lock
    }
    else if (fixed[2] != 0xFF && reserved != 3) {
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
        if (BoardDXItemRareCheck(i) && turnsLeft >= odds[DX_SPACE_RARE_TURNS] && !partyboard_mod(MOD_RARE_ITEMS)) {
            weight[i] = 0;
        }
        switch (partyboard_mod(MOD_SPACE_ITEMS)) {
            case 1:
                if (i == BOARD_ITEM_ITEM_BAG) {
                    weight[i] = 0;
                }
                break;
            case 2:
            case 3:
                weight[i] = AnyItemWeightGet(i, partyboard_mod(MOD_SPACE_ITEMS) == 3);
                break;
            case 4:
                weight[i] = i == BOARD_ITEM_MINI_MUSHROOM || i == BOARD_ITEM_MEGA_MUSHROOM;
                break;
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
        if (partyboard_mod(MOD_BAG_ITEMS)) {
            weight[i] = i != BOARD_ITEM_ITEM_BAG && !BoardDXItemRareCheck(i);
        }
    }
    return WeightedPick(weight);
}

s32 BoardDXBagItemPick(BOOL fromShop)
{
    s32 item;

    if (partyboard_mod(MOD_BAG_ITEMS)) {
        do {
            item = BoardRandMod(DX_ITEM_END);
        } while (item == BOARD_ITEM_ITEM_BAG);
        return item;
    }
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
                if (odds[DX_SPACE_RARE_TURNS] < turnsLeft && !partyboard_mod(MOD_RARE_ITEMS)) {
                    continue;
                }
        }
        return item;
    }
}

// ---------------------------------------------------------------- CPU players
// The rules follow DX 2.0.3's CPU patches. Where DX compares space numbers to guess a distance, this walks the board instead.

#define COM_NEAR 10 // spaces that count as close

static BOOL IsOpponent(s32 player, s32 other)
{
    if (player == other) {
        return FALSE;
    }
    return !(GWTeamGet() && BoardPlayerSameTeamFind(player) == other);
}

static BOOL ItemInList(s32 item, const s8 *list)
{
    while (*list != BOARD_ITEM_NONE) {
        if (item == *list++) {
            return TRUE;
        }
    }
    return FALSE;
}

static s32 ItemListCount(s32 player, const s8 *list)
{
    s32 count = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (GWPlayer[player].items[i] != BOARD_ITEM_NONE && ItemInList(GWPlayer[player].items[i], list)) {
            count++;
        }
    }
    return count;
}

static s32 ItemCount(s32 player, s32 item)
{
    s8 list[2] = { item, BOARD_ITEM_NONE };

    return ItemListCount(player, list);
}

static BOOL OpponentHasAny(s32 player, const s8 *list)
{
    s32 i;

    for (i = 0; i < 4; i++) {
        if (IsOpponent(player, i) && ItemListCount(i, list)) {
            return TRUE;
        }
    }
    return FALSE;
}

// Someone could take the player's items.
static BOOL ThiefCheck(s32 player)
{
    static const s8 thief[] = { DX_ITEM_BARTER_BOX, DX_ITEM_PLUNDER_CHEST, BOARD_ITEM_NONE };

    return OpponentHasAny(player, thief);
}

static BOOL LastTurnCheck(void)
{
    return GWSystem.turn >= GWSystem.max_turn;
}

static s32 RandomOpponentGet(s32 player)
{
    s32 target;

    do {
        target = BoardRandMod(4);
    } while (!IsOpponent(player, target));
    return target;
}

// Position in the character's own item ranking from the disc, 0 is the favorite. -1 if the character has no opinion.
s32 BoardDXComPreferRankGet(s32 player, s32 item)
{
    const s8 *prefer = (const s8 *)GetDolTextData(DX_ADDR_COM_PREFER) + GWPlayer[player].character * DX_COM_PREFER_STRIDE;
    s32 i;

    for (i = 0; i < DX_COM_PREFER_STRIDE; i++) {
        if (prefer[i] == item) {
            return i;
        }
    }
    return -1;
}

static s32 ReverseLinksGet(s32 space, s16 *links);

// Looks for the Star (or Boo) within reach walking backwards.
static BOOL ReverseReachCheck(s32 player, BOOL boo)
{
    s16 frontier[2][32];
    u8 seen[256];
    s32 num = 1;
    s32 step, i, j;
    s32 star = BoardSpaceStarGetCurr();

    memset(seen, 0, sizeof(seen));
    frontier[0][0] = GWPlayer[player].space_curr;
    seen[GWPlayer[player].space_curr & 0xFF] = TRUE;
    for (step = 0; step < COM_NEAR && num > 0; step++) {
        s16 *from = frontier[step & 1];
        s16 *to = frontier[(step + 1) & 1];
        s32 next = 0;

        for (i = 0; i < num; i++) {
            s16 links[3];
            s32 count = ReverseLinksGet(from[i], links);

            for (j = 0; j < count; j++) {
                if (seen[links[j] & 0xFF] || next >= 32) {
                    continue;
                }
                seen[links[j] & 0xFF] = TRUE;
                if (boo ? (BoardSpaceFlagGet(0, links[j]) & 0x08000000) != 0 : links[j] == star) {
                    return TRUE;
                }
                to[next++] = links[j];
            }
        }
        num = next;
    }
    return FALSE;
}

static s32 StarDistGet(s32 player)
{
    return BoardComPathShortcutLenGet(GWPlayer[player].space_curr, 8, 0);
}

// An opponent close to the Star, worth trading places with. -1 if there is none.
static s32 StarNeighborGet(s32 player)
{
    s32 i;

    for (i = 0; i < 4; i++) {
        s32 dist = StarDistGet(i);

        if (IsOpponent(player, i) && GWPlayer[i].space_curr != GWPlayer[player].space_curr && dist > 0 && dist <= COM_NEAR) {
            return i;
        }
    }
    return -1;
}

static BOOL StealWorthCheck(s32 player)
{
    static const s8 valuable[] = { BOARD_ITEM_SUPER_MEGA_MUSHROOM, BOARD_ITEM_SWAP_CARD, BOARD_ITEM_GADDLIGHT, BOARD_ITEM_BOOS_CRYSTAL_BALL,
        BOARD_ITEM_MAGIC_LAMP, BOARD_ITEM_ITEM_BAG, DX_ITEM_GOLDEN_MUSHROOM, DX_ITEM_HIDDEN_BLOCK_CARD, DX_ITEM_BARTER_BOX,
        DX_ITEM_SUPER_WARP_PIPE, DX_ITEM_CHANCE_CHARM, DX_ITEM_WACKY_WATCH, DX_ITEM_PLUNDER_CHEST, DX_ITEM_REVERSE_MUSHROOM, BOARD_ITEM_NONE };

    return OpponentHasAny(player, valuable);
}

// Whether a CPU player wants to use an item right now.
static BOOL ComUseCheck(s32 player, s32 item)
{
    static const s8 keep[] = { BOARD_ITEM_ITEM_BAG, DX_ITEM_DOUBLE_STAR_CARD, BOARD_ITEM_MAGIC_LAMP, BOARD_ITEM_BOOS_CRYSTAL_BALL,
        DX_ITEM_GOLDEN_MUSHROOM, DX_ITEM_HIDDEN_BLOCK_CARD, DX_ITEM_SUPER_WARP_PIPE, BOARD_ITEM_NONE };
    static const s8 aboveGaddlight[] = { DX_ITEM_SKELETON_KEY, DX_ITEM_REVERSE_MUSHROOM, DX_ITEM_BARTER_BOX, BOARD_ITEM_SWAP_CARD, DX_ITEM_DOUBLE_DIP,
        DX_ITEM_WACKY_WATCH, DX_ITEM_CHANCE_CHARM, BOARD_ITEM_NONE };
    static const s8 defensive[] = { BOARD_ITEM_BOWSER_SUIT, BOARD_ITEM_GADDLIGHT, BOARD_ITEM_NONE };
    s32 coins = BoardPlayerCoinsGet(player);
    s32 character = GWPlayer[player].character;
    BOOL starFar = BoardComItemRuleCheck(player, item, BOARD_ITEM_MEGA_MUSHROOM);
    BOOL starAffordable = BoardComItemRuleCheck(player, item, BOARD_ITEM_MAGIC_LAMP);
    BOOL steal = BoardComItemRuleCheck(player, item, BOARD_ITEM_BOOS_CRYSTAL_BALL);
    s32 i;

    switch (item) {
        case BOARD_ITEM_MEGA_MUSHROOM:
        case BOARD_ITEM_SUPER_MEGA_MUSHROOM:
        case DX_ITEM_FLY_GUY:
        case DX_ITEM_SLOW_BLOCK:
            return starFar;
        case BOARD_ITEM_WARP_PIPE:
        case DX_ITEM_WARP_BLOCK:
            return coins >= BoardModsStarPriceGet() && starFar;
        case BOARD_ITEM_MINI_MEGA_HAMMER:
            return character == CHAR_WARIO || BoardComItemRuleCheck(player, item, item);
        case BOARD_ITEM_SWAP_CARD:
        case DX_ITEM_BARTER_BOX:
        case DX_ITEM_GADDBRUSH:
            return ItemListCount(player, keep) == 0 && StealWorthCheck(player);
        case DX_ITEM_PLUNDER_CHEST:
            return StealWorthCheck(player);
        case BOARD_ITEM_GADDLIGHT: // only ever thrown away to make room, Luigi keeps all of his
            i = ItemCount(player, item);
            return character != CHAR_LUIGI && (i == 3 || (i == 2 && ItemListCount(player, aboveGaddlight)));
        case BOARD_ITEM_BOWSER_SUIT:
            if (character != CHAR_WARIO && ItemListCount(player, defensive) == 3) {
                return starFar;
            }
            for (i = 0; i < 4; i++) {
                s32 dist = BoardComPathLenGet(GWPlayer[player].space_curr, GWPlayer[i].space_curr);

                if (IsOpponent(player, i) && dist > 0 && dist <= COM_NEAR) {
                    return starFar;
                }
            }
            return FALSE;
        case BOARD_ITEM_BOOS_CRYSTAL_BALL:
            if (BoardPlayerItemCount(player) == 1 && ThiefCheck(player)) {
                return TRUE; // better used than stolen
            }
            return (coins >= 50 || LastTurnCheck()) && steal;
        case BOARD_ITEM_MAGIC_LAMP:
        case DX_ITEM_MYSTERY_SPHERE:
            if (BoardPlayerItemCount(player) == 1 && ThiefCheck(player)) {
                return TRUE;
            }
            return coins >= BoardModsStarPriceGet() ? starFar : starAffordable;
        case DX_ITEM_BOWSER_PHONE: // with no coins to lose the CPU calls Bowser to itself
            return coins == 0 || (coins > 15 && steal);
        case DX_ITEM_MUSHROOM:
        case DX_ITEM_GOLDEN_MUSHROOM:
        case DX_ITEM_SPEED_BLOCK:
            return starAffordable;
        case DX_ITEM_CELLULAR_SHOPPER:
            return coins >= 30 && !LastTurnCheck() && starFar;
        case DX_ITEM_SUPER_WARP_PIPE:
            i = StarDistGet(player);
            return !(i > 0 && i <= COM_NEAR) && StarNeighborGet(player) != -1;
        case DX_ITEM_CHANCE_CHARM:
            return GWPlayer[player].rank != 0;
        case DX_ITEM_WACKY_WATCH: // the leader ends the game early, the others drag it out
            return GWPlayer[player].rank == 0 ? GWSystem.max_turn - GWSystem.turn >= 6 : LastTurnCheck();
        case DX_ITEM_SKELETON_KEY: // throws a spare away
            return ItemCount(player, item) >= 2;
        case DX_ITEM_DOUBLE_DIP:
            return BoardPlayerItemCount(player) == 3 && coins >= 30 && !LastTurnCheck() && starFar;
        case DX_ITEM_REVERSE_MUSHROOM:
            return (ReverseReachCheck(player, TRUE) && starFar) || (ReverseReachCheck(player, FALSE) && starAffordable);
        case DX_ITEM_DUELING_SWORDS:
            return (coins >= 50 || LastTurnCheck()) && steal;
        case DX_ITEM_DOUBLE_STAR_CARD:
            return FALSE;
        default:
            // Item Bag, Hidden Block Card, Plus and Minus Blocks, Poison Mushrooms
            return BoardDXItemCheck(item) || item == BOARD_ITEM_ITEM_BAG || BoardComItemRuleCheck(player, item, item);
    }
}

// Lists what a CPU player with only one item would do, for a few amounts of coins.
static void TestComTable(void)
{
    static const s16 coins[] = { 0, 10, 25, 60, 150 };
    PlayerState backup = GWPlayer[0];
    s32 i, j;

    for (i = 0; i < DX_ITEM_END; i++) {
        char use[ARRAY_COUNT(coins) + 1] = "";
        s32 weight[ARRAY_COUNT(coins)];

        for (j = 0; j < ARRAY_COUNT(coins); j++) {
            GWPlayer[0].coins = coins[j];
            GWPlayer[0].items[0] = BOARD_ITEM_NONE;
            weight[j] = BoardDXComItemWeightGet(0, i);
            GWPlayer[0].items[0] = i;
            GWPlayer[0].items[1] = GWPlayer[0].items[2] = BOARD_ITEM_NONE;
            use[j] = ComUseCheck(0, i) ? 'Y' : '-';
        }
        OSReport("DX table: item %2d use %s want %2d %2d %2d %2d %2d target %d\n", i, use, weight[0], weight[1], weight[2], weight[3], weight[4],
            BoardDXComTargetGet(0, i));
    }
    GWPlayer[0] = backup;
    OSReport("DX table: star dist %d, slow pick %d, reverse star %d boo %d\n", StarDistGet(0), BoardDXComSlowPick(0), ReverseReachCheck(0, FALSE),
        ReverseReachCheck(0, TRUE));
}

s32 BoardDXComUseItemGet(s32 player)
{
    static const s8 thiefOrder[] = { DX_ITEM_PLUNDER_CHEST, DX_ITEM_BARTER_BOX, DX_ITEM_GADDBRUSH, BOARD_ITEM_SWAP_CARD };
    s32 testBoard, testItem;
    const char *env = getenv("PARTYBOARD_DX_TEST");
    s32 best = BOARD_ITEM_NONE;
    s32 bestRank = 1000;
    BOOL steal = FALSE;
    s32 i;

    if (env && !getenv("PARTYBOARD_DX_TEST_COM") && sscanf(env, "%d,%d", &testBoard, &testItem) == 2 && BoardDXItemCheck(testItem)
        && testItem != DX_ITEM_DOUBLE_STAR_CARD && BoardPlayerItemFind(player, testItem) != -1) {
        return testItem; // test mode always tries the item out
    }
    for (i = 0; i < 3; i++) {
        s32 item = GWPlayer[player].items[i];
        s32 rank;

        if (item == BOARD_ITEM_NONE || !ComUseCheck(player, item)) {
            continue;
        }
        if (item == DX_ITEM_PLUNDER_CHEST || item == DX_ITEM_BARTER_BOX || item == DX_ITEM_GADDBRUSH || item == BOARD_ITEM_SWAP_CARD) {
            steal = TRUE;
        }
        rank = BoardDXComPreferRankGet(player, item);
        if (rank == -1) {
            rank = DX_COM_PREFER_STRIDE;
        }
        if (rank < bestRank) {
            best = item;
            bestRank = rank;
        }
    }
    if (best == BOARD_ITEM_NONE) {
        return best;
    }
    // Double Dip goes first when the bag is full, then anything that can take a valuable item.
    if (BoardPlayerItemCount(player) == 3 && BoardPlayerItemFind(player, DX_ITEM_DOUBLE_DIP) != -1) {
        return DX_ITEM_DOUBLE_DIP;
    }
    if (steal && BoardPlayerItemFind(player, BOARD_ITEM_MAGIC_LAMP) == -1) {
        for (i = 0; i < ARRAY_COUNT(thiefOrder); i++) {
            if (BoardPlayerItemFind(player, thiefOrder[i]) != -1) {
                return thiefOrder[i];
            }
        }
    }
    return best;
}

// Who to rob: the owner of the best thing around.
static s32 StealTargetGet(s32 player)
{
    static const s8 tier[][5] = {
        { BOARD_ITEM_MAGIC_LAMP, BOARD_ITEM_NONE },
        { BOARD_ITEM_GADDLIGHT, BOARD_ITEM_NONE }, // only from the leader
        { DX_ITEM_HIDDEN_BLOCK_CARD, DX_ITEM_BARTER_BOX, DX_ITEM_SUPER_WARP_PIPE, DX_ITEM_CHANCE_CHARM, BOARD_ITEM_NONE },
        { BOARD_ITEM_ITEM_BAG, BOARD_ITEM_NONE },
        { BOARD_ITEM_BOOS_CRYSTAL_BALL, BOARD_ITEM_NONE },
        { DX_ITEM_GOLDEN_MUSHROOM, BOARD_ITEM_GADDLIGHT, BOARD_ITEM_NONE },
        { BOARD_ITEM_SWAP_CARD, DX_ITEM_PLUNDER_CHEST, DX_ITEM_REVERSE_MUSHROOM, BOARD_ITEM_NONE },
        { DX_ITEM_WACKY_WATCH, BOARD_ITEM_SUPER_MEGA_MUSHROOM, BOARD_ITEM_NONE },
    };
    s32 best = -1;
    s32 i, j;

    for (i = 0; i < ARRAY_COUNT(tier); i++) {
        for (j = 0; j < 4; j++) {
            if (IsOpponent(player, j) && ItemListCount(j, tier[i]) && (i != 1 || GWPlayer[j].rank == 0)) {
                return j;
            }
        }
    }
    for (j = 0; j < 4; j++) {
        if (IsOpponent(player, j) && (best == -1 || BoardPlayerItemCount(j) > BoardPlayerItemCount(best))) {
            best = j;
        }
    }
    return best;
}

s32 BoardDXComTargetGet(s32 player, s32 item)
{
    s32 target;

    switch (item) {
        case DX_ITEM_SPEED_BLOCK:
        case DX_ITEM_REVERSE_MUSHROOM:
            return player;
        case DX_ITEM_BOWSER_PHONE:
            return BoardPlayerCoinsGet(player) == 0 ? player : RandomOpponentGet(player);
        case DX_ITEM_BARTER_BOX:
        case DX_ITEM_PLUNDER_CHEST:
            return StealTargetGet(player);
        case DX_ITEM_SUPER_WARP_PIPE:
            target = StarNeighborGet(player);
            return target != -1 ? target : RandomOpponentGet(player);
        default:
            return RandomOpponentGet(player);
    }
}

// Slow Block: the first worthwhile space ahead decides the roll.
s32 BoardDXComSlowPick(s32 player)
{
    s32 space = GWPlayer[player].space_curr;
    s32 roll = 1;
    s32 i;

    for (i = 0; i < 20 && roll < 5; i++) {
        BoardSpace *ptr = BoardSpaceGet(0, space);
        s32 type;

        if (ptr->link_cnt == 0) {
            break;
        }
        space = ptr->link[0];
        type = BoardSpaceTypeGet(0, space);
        if (type == 0) {
            continue; // not a space players can stop on
        }
        if ((type >= 4 && type <= 8) || space == BoardSpaceStarGetCurr()) {
            break;
        }
        roll++;
    }
    return roll;
}

// How much a CPU player wants an item in the shop. 0 or less means no.
s32 BoardDXComItemWeightGet(s32 player, s32 item)
{
    // Stars that are quickest to reach through a locked pipe.
    static const u8 gateStar[6][2] = { { 0x70 }, { 0 }, { 0x76, 0x46 }, { 0x13 }, { 0 }, { 0x60, 0x2F } };
    static const s8 swapKeep[] = { BOARD_ITEM_SWAP_CARD, BOARD_ITEM_GADDLIGHT, BOARD_ITEM_MAGIC_LAMP, BOARD_ITEM_NONE };
    static const s8 prey[] = { BOARD_ITEM_MAGIC_LAMP, BOARD_ITEM_BOOS_CRYSTAL_BALL, BOARD_ITEM_NONE };
    s32 coins = BoardPlayerCoinsGet(player);
    s32 character = GWPlayer[player].character;
    s32 board = GWBoardGet();
    s32 rank = BoardDXComPreferRankGet(player, item);
    s32 weight = rank == -1 ? 0 : DX_COM_PREFER_STRIDE - rank;
    s32 star;
    s32 i;

    switch (item) {
        case DX_ITEM_BARTER_BOX:
        case DX_ITEM_SUPER_WARP_PIPE:
        case DX_ITEM_CHANCE_CHARM:
        case DX_ITEM_DOUBLE_STAR_CARD:
            return coins < 50 ? 0 : weight;
        case DX_ITEM_WACKY_WATCH:
            return coins < 140 ? 0 : weight;
        case DX_ITEM_PLUNDER_CHEST:
            if (OpponentHasAny(player, prey)) {
                return 59;
            }
            for (i = 0; i < 4; i++) {
                if (IsOpponent(player, i) && GWPlayer[i].rank == 0 && ItemCount(i, BOARD_ITEM_GADDLIGHT)) {
                    return 59;
                }
            }
            return weight;
        case BOARD_ITEM_MAGIC_LAMP:
            return BoardPlayerItemCount(player) == 0 && ThiefCheck(player) ? 0 : 60;
        case BOARD_ITEM_GADDLIGHT:
            return character != CHAR_LUIGI && ItemCount(player, item) ? 0 : weight;
        case DX_ITEM_SKELETON_KEY:
            if (ItemCount(player, item)) {
                return 0;
            }
            star = BoardSpaceStarGetCurr();
            if (GWLegacyGet() >= 0) { // is the Star behind a gate, or much nearer through one?
                const s32 around = BoardComPathShortcutLenGet(GWPlayer[player].space_curr, 8, 0);
                const s32 through = BoardComPathShortcutLenGet(GWPlayer[player].space_curr, 8, 1);
                return BoardSpaceFlagSearch(0, 0x20000000) > 0 && through > 0 && (around == 0 || through + 5 < around) ? 53 : weight;
            }
            if (board >= 0 && board < 6 && star != 0 && (gateStar[board][0] == star || gateStar[board][1] == star)) {
                return 53;
            }
            return weight;
        case BOARD_ITEM_SWAP_CARD:
            return ItemListCount(player, swapKeep) ? 0 : weight;
        case BOARD_ITEM_ITEM_BAG:
            if (character == CHAR_WARIO) {
                return 0;
            }
            if (BoardPlayerItemCount(player) == 0 || (character == CHAR_DK && coins > 77 && BoardPlayerItemCount(player) == 1)) {
                return 48;
            }
            return weight;
        case DX_ITEM_CELLULAR_SHOPPER:
            return dxRemoteEvent ? 0 : weight; // already on the phone with one
        case BOARD_ITEM_BOOS_CRYSTAL_BALL:
            if (coins < 65) {
                return weight;
            }
            if (ThiefCheck(player)) {
                return 0;
            }
            return character == CHAR_WALUIGI ? 70 : 54;
        default:
            return weight;
    }
}

// Boo: whether a Star can be taken, or every owner is protected by a Gaddlight.
BOOL BoardDXComStarStealCheck(s32 player)
{
    s32 i;

    for (i = 0; i < 4; i++) {
        if (IsOpponent(player, i) && GWStarsGet(i) > 0 && !ItemCount(i, BOARD_ITEM_GADDLIGHT)) {
            return TRUE;
        }
    }
    return FALSE;
}

// Boo: when only after coins, CPU players go for the richest player even through a Gaddlight if that player leads.
BOOL BoardDXComGaddlightAvoidCheck(s32 player, BOOL star)
{
    s32 rich = -1;
    s32 i;

    if (star) {
        return TRUE;
    }
    for (i = 0; i < 4; i++) {
        if (IsOpponent(player, i) && (rich == -1 || BoardPlayerCoinsGet(i) > BoardPlayerCoinsGet(rich))) {
            rich = i;
        }
    }
    return GWPlayer[rich].rank != 0;
}

// ---------------------------------------------------------------- hidden blocks
// DX hides three blocks at a time: one with coins, one with a Star and one with an item.

static s32 BlockTypeGet(s32 no)
{
    s32 type = DX_BLOCK_COINS + no;

    switch (partyboard_mod(MOD_BLOCKS)) {
        case 1:
            return DX_BLOCK_COINS;
        case 2:
            return type == DX_BLOCK_COINS ? DX_BLOCK_NONE : type;
        case 3:
            return type == DX_BLOCK_STAR ? DX_BLOCK_NONE : type;
        case 4:
            return type == DX_BLOCK_ITEM ? DX_BLOCK_NONE : type;
        case 5:
            return DX_BLOCK_NONE;
    }
    return type;
}

static void BlockPosUpdate(void)
{
    s32 i, tries;

    for (i = 0; i < 3; i++) {
        if (BlockTypeGet(i) == DX_BLOCK_NONE) {
            blockSpace[i] = 0;
            continue;
        }
        if (blockSpace[i] != 0) {
            continue;
        }
        for (tries = 0; tries < 1000; tries++) {
            s32 space = BoardRandMod(BoardSpaceCountGet(0)) + 1;

            if (BoardSpaceTypeGet(0, space) == 1 && space != blockSpace[0] && space != blockSpace[1] && space != blockSpace[2]
                && space != blockSpaceLast) {
                blockSpace[i] = space;
                break;
            }
        }
    }
}

BOOL BoardDXCurseCheck(s32 player)
{
    return dxStatus[player].poison != 0;
}

void BoardDXCurseSet(s32 player)
{
    dxStatus[player].poison = 1;
}

BOOL BoardDXReverseCheck(s32 player)
{
    return dxStatus[player].reverse != 0;
}

// What the hidden block on a space holds. The block is used up by this.
s32 BoardDXBlockTake(s32 space)
{
    const char *env = getenv("PARTYBOARD_DX_TEST_BLOCK");
    s32 i;

    if (env) {
        return atoi(env);
    }
    for (i = 0; i < 3; i++) {
        if (blockSpace[i] == space) {
            blockSpace[i] = 0;
            blockSpaceLast = space;
            return BlockTypeGet(i);
        }
    }
    return DX_BLOCK_NONE;
}

s32 BoardDXBlockItemPick(void)
{
    const u8 *odds = GetDolTextData(DX_ADDR_BLOCK_ODDS);
    s32 weight[DX_ITEM_END];
    s32 i;

    for (i = 0; i < DX_ITEM_END; i++) {
        weight[i] = odds[i];
        if (partyboard_mod(MOD_SPACE_ITEMS) == 2 || partyboard_mod(MOD_SPACE_ITEMS) == 3) {
            weight[i] = AnyItemWeightGet(i, partyboard_mod(MOD_SPACE_ITEMS) == 3) && i != BOARD_ITEM_ITEM_BAG;
        }
    }
    i = WeightedPick(weight);
    return i < 0 ? DX_ITEM_SKELETON_KEY : i;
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
    BlockPosUpdate();
    if (dxStatus[player].doubleDip > 0 || partyboard_mod(MOD_MULTI_ITEMS) || prev == BOARD_ITEM_ITEM_BAG || prev == DX_ITEM_GADDBRUSH) {
        BoardItemPrevSet(BOARD_ITEM_NONE);
    }
}

s32 BoardDXRollValueGet(s32 player, s32 value)
{
    if (getenv("PARTYBOARD_DX_TEST_ROLL")) { // or one number for every player: 1,3,3,3
        const char *roll = getenv("PARTYBOARD_DX_TEST_ROLL");
        s32 i;

        for (i = 0; i < player && strchr(roll, ','); i++) {
            roll = strchr(roll, ',') + 1;
        }
        return atoi(roll);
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

static BOOL KeyPromptExec(s32 player, u32 messAsk, s32 messYes, s32 messNo)
{
    BOOL used = FALSE;
    s32 choice;

    dxPortrait = DX_PORTRAIT_KEY;
    BoardPlayerIdleSet(player);
    while (1) {
        BoardWinCreateChoice(1, messAsk, 1, 0);
        if (GWPlayer[player].com) {
            BoardComKeySetLeft();
        }
        else {
            BoardWinPlayerSet(player);
        }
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
        OSReport("DX key: used by player %d at space %d\n", player, GWPlayer[player].space_curr);
    }
    else {
        BoardDXWinExec(DX_MESS(messNo), player);
    }
    dxPortrait = DX_PORTRAIT_NONE;
    return used;
}

// On the boards of the old games: whether a computer player gets much nearer to the Star through the gate at this fork
static BOOL KeyWorthCheck(s32 player)
{
    BoardSpace *space = BoardSpaceGet(0, GWPlayer[player].space_curr);
    s32 through = 99, around = 99;
    s32 i;

    for (i = 0; i < space->link_cnt; i++) {
        const u32 flag = BoardSpaceFlagGet(0, space->link[i]);
        s32 steps = BoardComPathShortcutLenGet(space->link[i], 8, 0);

        if (flag & 0x06000000) {
            continue;
        }
        if (steps == 0 && BoardSpaceTypeGet(0, space->link[i]) != 8) {
            steps = 99;
        }
        if (flag & 0x20000000) {
            through = steps < through ? steps : through;
        }
        else {
            around = steps < around ? steps : around;
        }
    }
    return through + 4 < around;
}

static BOOL KeyUsableCheck(s32 player)
{
    if (GWPlayer[player].com && GWLegacyGet() >= 0 && BoardPlayerItemFind(player, DX_ITEM_SKELETON_KEY) != -1 && !KeyWorthCheck(player)) {
        return FALSE;
    }
    if (GWPlayer[player].com && GWLegacyGet() < 0 && GWBoardGet() == BOARD_ID_MAIN6 && GWPlayer[player].space_curr == 0x66 && BoardSpaceStarGetCurr() == 0x60) {
        return FALSE; // this pipe leads away from the Star
    }
    return BoardDXCheck() && !dxStatus[player].skeleton && !dxStatus[player].reverse && BoardPlayerSizeGet(player) == 0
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
            KeyPromptExec(player, GWLegacyGet() < 0 ? DX_MESS(0x7C) : partyboard_legacy_say("This gate seems to be locked.\nI could open it for you...\nWhat should I do?\n|Open it\n|Don't open it\n|View Map", TRUE), 0x7D, 0x81);
            return;
        }
    }
}

// Only the item minigame on each board accepts a key, not the coin one.
BOOL BoardDXMinigameKeyExec(s32 player, s32 space)
{
    static const s16 itemGameSpace[6] = { 0x05, 0x71, 0x13, 0x63, 0x5E, 0x65 };
    s32 board = GWBoardGet();

    if (GWLegacyGet() >= 0 || board < 0 || board >= 6 || itemGameSpace[board] != space || !KeyUsableCheck(player)) {
        return FALSE;
    }
    return KeyPromptExec(player, DX_MESS(0x7E), 0x7F, 0x81);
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

// Fills links with the spaces that lead to a space and returns their number.
static s32 ReverseLinksGet(s32 space, s16 *links)
{
    s32 count = 0;
    s32 i;

    for (i = 0; i < ARRAY_COUNT(reverseFixTbl) && GWLegacyGet() < 0; i++) {
        const ReverseFix *fix = &reverseFixTbl[i];

        if (fix->board != GWBoardGet() || fix->space != space || (GWSystem.board_data[0] & fix->mask) != fix->value) {
            continue;
        }
        while (count < 2 && fix->link[count] != 0) {
            links[count] = fix->link[count];
            count++;
        }
        return count;
    }
    for (i = 1; i <= BoardSpaceCountGet(0) && count < 3; i++) {
        BoardSpace *other = BoardSpaceGet(0, i);

        if (other->link_cnt > 0 && other->link[0] == space) {
            links[count++] = i;
        }
        else if (GWLegacyGet() >= 0) { // forks count there
            s32 j;

            for (j = 1; j < other->link_cnt; j++) {
                if (other->link[j] == space) {
                    links[count++] = i;
                    break;
                }
            }
        }
    }
    return count;
}

// While reversed, a player walks along a copy of the space whose links point back to where players come from.
BoardSpace *BoardDXJunctionSpaceGet(s32 player, BoardSpace *space)
{
    static BoardSpace reversed;
    s32 curr = GWPlayer[player].space_curr;
    s16 links[3];
    s32 count;
    s32 i;

    if (!dxStatus[player].reverse || space != BoardSpaceGet(0, curr)) {
        return space;
    }
    count = ReverseLinksGet(curr, links);
    if (count == 0) {
        dxStatus[player].reverse = DX_EFFECT_OFF;
        return space;
    }
    reversed = *space;
    for (i = 0; i < count; i++) {
        reversed.link[i] = links[i];
    }
    reversed.link_cnt = count;
    return &reversed;
}

// ---------------------------------------------------------------- Dueling Swords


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

// Lets the player set up the duel, against anyone or only those on the same space. Returns FALSE if nobody can be challenged.
static BOOL DuelSetup(s32 player, BOOL sameSpace)
{
    static char betStr[2][4];
    BOOL enabled[4];
    BOOL any = FALSE;
    BOOL single;
    s32 count = 0;
    s32 step = 0;
    s32 rival = -1;
    s32 choice;
    s32 max;
    s32 i;

    memset(&duel, 0, sizeof(duel));
    for (i = 0; i < 4; i++) {
        enabled[i] = IsOpponent(player, i) && (DuelStarCheck(player, i) || DuelCoinCheck(player, i));
        if (sameSpace && GWPlayer[i].space_curr != GWPlayer[player].space_curr) {
            enabled[i] = FALSE;
        }
        any |= enabled[i];
        count += enabled[i];
        if (enabled[i]) {
            rival = i;
        }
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
    single = sameSpace && count == 1; // no need to ask who
    while (step < 3) {
        BOOL option[4];

        if (step == 0 && single) {
            step = 1;
        }
        else if (step == 0) {
            s32 pick;

            do {
                pick = BoardRandMod(4);
            } while (!enabled[pick]);
            rival = DuelChoiceExec(player, 0x9A, enabled, 4, pick, NULL);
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
            if (step == 4 && !option[1]) {
                step = 1;
            }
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

static void DuelStart(s32 player, BOOL sameSpace)
{
    static s8 played[5]; // each duel minigame comes up once before any repeats
    static s16 lastOld = -1;
    s32 game;
    s32 old;
    s32 i;

    if (!DuelSetup(player, sameSpace)) {
        return;
    }
    memcpy(duel.config, GWPlayerCfg, sizeof(duel.config));
    // The one-on-one minigames read the first two player slots.
    GWPlayerCfg[0] = duel.config[duel.player];
    GWPlayerCfg[1] = duel.config[duel.rival];
    GWPlayerCfg[0].group = 0;
    GWPlayerCfg[1].group = 1;
    for (i = 0; i < 20; i++) {
        old = BoardOldMinigamePick(N64MG_DUEL);
        if (old < 0 || old != lastOld) {
            break;
        }
    }
    if (getenv("PARTYBOARD_DX_TEST_DUEL")) {
        old = -1;
    }
    if (old >= 0) {
        lastOld = old;
        GWPlayerCfg[2].group = GWPlayerCfg[3].group = 2;
    }
    for (i = 0; i < 5 && played[i]; i++) { }
    if (i == 5) {
        memset(played, 0, sizeof(played));
    }
    game = 0;
    if (old < 0) do {
        game = getenv("PARTYBOARD_DX_TEST_DUEL") ? atoi(getenv("PARTYBOARD_DX_TEST_DUEL")) : BoardRandMod(5);
    } while (played[game]);
    if (old < 0) {
        played[game] = 1;
    }

    duel.active = 1;
    duel.turnEnd = sameSpace;
    if (!sameSpace) {
        BoardDXResumeSet(player);
    }
    BoardAudSeqFadeOut(0, 1000);
    _SetFlag(FLAG_ID_MAKE(1, 14));
    WipeColorSet(255, 255, 255);
    WipeCreate(WIPE_MODE_OUT, WIPE_TYPE_NORMAL, -1);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    HuAudFXAllStop();
    _SetFlag(FLAG_ID_MAKE(1, 28));
    if (old >= 0) {
        GWSystem.mg_next = partyboard_n64mg_set(old);
        OSReport("DX duel: %d vs %d, old minigame %s\n", duel.player, duel.rival, partyboard_n64mg_name(old));
    }
    else {
        GWMGAvailSet(445 + game);
        GWSystem.mg_next = 44 + game;
        OSReport("DX duel: %d vs %d, minigame %d\n", duel.player, duel.rival, 445 + game);
    }
    _SetFlag(FLAG_ID_MAKE(1, 3));
    BoardNextOvlSet(DLL_instdll);
    HuPrcSleep(-1);
}

void BoardDXDuelExec(s32 player)
{
    DuelStart(player, FALSE);
}

// In the last five turns, ending a turn on somebody else's space starts a duel.
void BoardDXTurnEndDuelExec(s32 player)
{
    static const s8 skip[] = { DX_ITEM_CHANCE_CHARM, DX_ITEM_DUELING_SWORDS, BOARD_ITEM_NONE };
    s32 i;

    if (duel.turnEnd) { // just back from one
        duel.turnEnd = FALSE;
        return;
    }
    if (!BoardDXCheck() || GWBoardGet() > BOARD_ID_MAIN6 || !(BoardDXLast5Check() || partyboard_mod(MOD_SPACE_DUELS) == 1) || partyboard_mod(MOD_SPACE_DUELS) == 2 || ItemInList(BoardItemPrevGet(), skip)) {
        return;
    }
    for (i = 0; i < 4; i++) {
        if (IsOpponent(player, i) && GWPlayer[i].space_curr == GWPlayer[player].space_curr) {
            break;
        }
    }
    if (i == 4) {
        return;
    }
    OSReport("DX duel: player %d shares space %d\n", player, GWPlayer[player].space_curr);
    DuelStart(player, TRUE);
    BoardMusStartBoard(); // only gets here if the duel was not possible
}

// Puts the players back in their own slots. Has to run before the board is rebuilt.
void BoardDXDuelConfigRestore(void)
{
    if (duel.active) {
        memcpy(GWPlayerCfg, duel.config, sizeof(duel.config));
    }
}

// The minigames of the Nintendo 64 games that somebody plays alone, for an item or for coins. They come up on Item Spaces.
static struct {
    BOOL active;
    s32 player;
} solo;

void BoardDXSoloClear(void)
{
    memset(&solo, 0, sizeof(solo));
}

static void SoloSay(const char *text)
{
    BoardWinCreate(2, partyboard_legacy_say(text, TRUE), 1);
    BoardWinWait();
    BoardWinKill();
}

BOOL BoardDXSoloExec(s32 player)
{
    char text[96];
    s32 no = -1;
    s32 i;

    solo.active = FALSE;
    if (!BoardDXCheck() || _CheckFlag(FLAG_ID_MAKE(1, 11)) || BoardPlayerItemCount(player) >= 3) {
        return FALSE;
    }
    if (getenv("PARTYBOARD_DX_TEST_SOLO64")) {
        no = atoi(getenv("PARTYBOARD_DX_TEST_SOLO64"));
    }
    else if (partyboard_mod(MOD_OLD_MINIGAMES) == 2 || BoardRandMod(2) == 0) {
        no = BoardOldMinigamePick(N64MG_SINGLE);
    }
    if (no < 0) {
        return FALSE;
    }
    solo.active = TRUE;
    solo.player = player;
    sprintf(text, partyboard_n64mg_game(no) == 1 ? "Time for a 1-Player Mini-Game!\n%s" : "Time for an Item Mini-Game!\n%s", partyboard_n64mg_name(no));
    SoloSay(text);
    for (i = 0; i < 4; i++) {
        GWPlayerCfg[i].group = i != player;
    }
    BoardAudSeqFadeOut(0, 1000);
    _SetFlag(FLAG_ID_MAKE(1, 14));
    WipeColorSet(255, 255, 255);
    WipeCreate(WIPE_MODE_OUT, WIPE_TYPE_NORMAL, -1);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    HuAudFXAllStop();
    _SetFlag(FLAG_ID_MAKE(1, 28));
    GWSystem.mg_next = partyboard_n64mg_set(no);
    _SetFlag(FLAG_ID_MAKE(1, 3));
    OSReport("DX solo: player %d, %s\n", player, partyboard_n64mg_name(no));
    BoardNextOvlSet(DLL_instdll);
    HuPrcSleep(-1);
    return TRUE;
}

static void SoloReturnExec(void)
{
    static const struct {
        s8 item;
        const char *name;
    } names[] = { { DX_ITEM_MUSHROOM, "a Mushroom" }, { DX_ITEM_SKELETON_KEY, "a Skeleton Key" }, { DX_ITEM_PLUNDER_CHEST, "a Plunder Chest" },
        { DX_ITEM_BOWSER_PHONE, "a Bowser Phone" }, { DX_ITEM_DUELING_SWORDS, "the Dueling Swords" }, { DX_ITEM_WARP_BLOCK, "a Warp Block" },
        { DX_ITEM_GOLDEN_MUSHROOM, "a Golden Mushroom" }, { BOARD_ITEM_BOOS_CRYSTAL_BALL, "Boo's Crystal Ball" }, { BOARD_ITEM_BOWSER_SUIT, "a Bowser Suit" },
        { BOARD_ITEM_MAGIC_LAMP, "a Magic Lamp" }, { DX_ITEM_POISON_MUSHROOM, "a Poison Mushroom" }, { DX_ITEM_REVERSE_MUSHROOM, "a Reverse Mushroom" },
        { DX_ITEM_CELLULAR_SHOPPER, "a Cellular Shopper" }, { DX_ITEM_MYSTERY_SPHERE, "a Mystery Sphere" }, { BOARD_ITEM_GADDLIGHT, "a Gaddlight" },
        { DX_ITEM_FLY_GUY, "a Fly Guy" }, { DX_ITEM_BARTER_BOX, "a Barter Box" }, { DX_ITEM_CHANCE_CHARM, "a Chance Charm" }, { DX_ITEM_WACKY_WATCH, "a Wacky Watch" } };
    N64MgResult result;
    char text[96];
    s32 player = solo.player;
    s32 coins;
    s32 i;

    solo.active = FALSE;
    partyboard_n64mg_result(&result);
    coins = result.coins[player];
    OSReport("DX solo result: player %d, item %d, coins %d\n", player, result.item, coins);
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
    if (result.item >= 0) {
        const char *name = "an item";

        for (i = 0; i < ARRAY_COUNT(names); i++) {
            if (names[i].item == result.item) {
                name = names[i].name;
            }
        }
        HuAudFXPlay(54);
        BoardPlayerItemAdd(player, result.item);
        sprintf(text, "You've won %s!", name);
        SoloSay(text);
    }
    else if (coins > 0) {
        HuAudFXPlay(54);
        DuelPay(player, coins, 0, 1);
        sprintf(text, "You've won %d coins!", (int)coins);
        SoloSay(text);
    }
    else if (coins < 0) {
        HuAudFXPlay(56);
        DuelPay(player, -coins, 0, -1);
        sprintf(text, "Too bad! That costs you %d coins.", (int)-coins);
        SoloSay(text);
    }
    else {
        HuAudFXPlay(56);
        SoloSay("Too bad! Better luck next time.");
    }
    GWPlayer[player].color = 3;
}

// Runs when the board reloads after the duel minigame. Returns FALSE if no duel was on.
BOOL BoardDXDuelReturnExec(void)
{
    s32 winner = -1;
    s32 player = duel.player;

    if (solo.active) {
        SoloReturnExec();
        return TRUE;
    }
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

// ---------------------------------------------------------------- board item minigames

s32 BoardDXItemAnyNameMesGet(s32 item)
{
    return BoardDXItemCheck(item) ? BoardDXItemNameMesGet(item) : MAKE_MESSID(8, item);
}

// DX itself leaves the item minigames with the original items ("might be fixed on an update"), so this goes a step further:
// every prize but the first has an even chance to be a DX item. Rare ones stay out, like the Item Bag always did.
void BoardDXMGItemMix(s16 *items, s32 num)
{
    s32 i, j;

    if (!BoardDXCheck()) {
        return;
    }
    for (i = 1; i < num; i++) {
        s32 item;

        if (BoardRandMod(2) == 0 && !getenv("PARTYBOARD_DX_TEST_PRIZES")) {
            continue;
        }
        do {
            item = DX_ITEM_FIRST + BoardRandMod(DX_ITEM_END - DX_ITEM_FIRST);
            for (j = 0; j < num && items[j] != item; j++) { }
        } while (j < num || BoardDXItemRareCheck(item));
        items[i] = item;
    }
    if (getenv("PARTYBOARD_DX_TEST")) {
        OSReport("DX item minigame: %d %d %d %d\n", items[0], items[1], items[2], num > 3 ? items[3] : -1);
    }
}

s32 BoardDXMGItemWorthGet(s32 item)
{
    static const s8 worth[BOARD_ITEM_ITEM_BAG + 1] = { 1, 1, 3, 3, 2, 2, 2, 1, 2, 3, 0, 4, 5, 0 };

    if (!BoardDXItemCheck(item)) {
        return worth[item];
    }
    switch (item) {
        case DX_ITEM_GOLDEN_MUSHROOM:
        case DX_ITEM_PLUNDER_CHEST:
        case DX_ITEM_DUELING_SWORDS:
            return 4;
        case DX_ITEM_REVERSE_MUSHROOM:
        case DX_ITEM_SKELETON_KEY:
            return 2;
    }
    return 3;
}

static u32 Rgb5a3Get(const u8 *p)
{
    s32 v = (p[0] << 8) | p[1];

    if (v & 0x8000) {
        return ((v >> 10 & 31) * 255 / 31) << 24 | ((v >> 5 & 31) * 255 / 31) << 16 | ((v & 31) * 255 / 31) << 8 | 255;
    }
    return (u32)((v >> 8 & 15) * 17) << 24 | ((v >> 4 & 15) * 17) << 16 | ((v & 15) * 17) << 8 | ((v >> 12 & 7) * 255 / 7);
}

static u32 Be32(const u8 *p)
{
    return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

// Offset of a pixel in a texture made of 4x4 blocks of two bytes each.
static s32 TexelOfs(s32 x, s32 y, s32 width)
{
    return ((y / 4 * (width / 4) + x / 4) * 16 + (y & 3) * 4 + (x & 3)) * 2;
}

#define CARD_SIZE 64
#define CARD_NUM 14
#define CARD_ART 32

// Toad's carousel shows its prizes on 14 cards in one sheet (64x64 each, straight from the disc). An unused card gets the item's
// picture from the item menu on the orange that all cards have in common.
void BoardDXMGItemCardSet(void *sheet, s32 slot, s32 item)
{
    const s32 drawSize = 44;
    u8 *file = sheet;
    u8 *bmp = file + Be32(file + 16);
    u8 *tex = file + Be32(bmp + 16);
    u8 *card = tex + slot * CARD_SIZE * CARD_SIZE * 2;
    static u8 back[CARD_SIZE * CARD_SIZE * 2];
    static BOOL backDone;
    u8 *model = HuDataSelHeapReadNum(BoardDXItemPickModelGet(item), MEMORY_DEFAULT_NUM, HEAP_DATA);
    u8 *art = model + Be32(model + 80) + 32 * Be32(model + 84) + Be32(model + Be32(model + 80) + 28);
    s32 x, y, i;

    if (!backDone) {
        for (y = 0; y < CARD_SIZE; y++) {
            for (x = 0; x < CARD_SIZE; x++) {
                s32 ofs = TexelOfs(x, y, CARD_SIZE);
                s32 best = -10000;

                for (i = 0; i < CARD_NUM; i++) {
                    const u8 *p = tex + i * CARD_SIZE * CARD_SIZE * 2 + ofs;
                    u32 c = Rgb5a3Get(p);
                    s32 r = c >> 24, g = c >> 16 & 255, b = c >> 8 & 255;
                    s32 score = r - b - abs(g * 2 - r);

                    if (score > best) {
                        best = score;
                        back[ofs] = p[0];
                        back[ofs + 1] = p[1];
                    }
                }
            }
        }
        backDone = TRUE;
    }
    memcpy(card, back, sizeof(back));
    for (y = 0; y < drawSize; y++) {
        for (x = 0; x < drawSize; x++) {
            u8 *p = card + TexelOfs(x + 10, y + 11, CARD_SIZE);
            u32 dst = Rgb5a3Get(p);
            s32 fx = x * (CARD_ART - 1) * 16 / (drawSize - 1), fy = y * (CARD_ART - 1) * 16 / (drawSize - 1);
            s32 x0 = fx / 16, y0 = fy / 16;
            s32 sum[4] = { 0, 0, 0, 0 }; // colors weighted by alpha
            s32 out, k;

            for (i = 0; i < 4; i++) {
                s32 sx = x0 + (i & 1), sy = y0 + (i >> 1);
                s32 w = ((i & 1) ? fx % 16 : 16 - fx % 16) * ((i >> 1) ? fy % 16 : 16 - fy % 16);
                u32 c;

                if (w == 0) {
                    continue;
                }
                c = Rgb5a3Get(art + TexelOfs(sx, sy, CARD_ART));
                w *= c & 255;
                sum[3] += w;
                for (k = 0; k < 3; k++) {
                    sum[k] += w * (c >> (24 - 8 * k) & 255) / 256;
                }
            }
            sum[3] /= 256; // 0 to 255
            if (sum[3] == 0) {
                continue;
            }
            for (k = 0; k < 3; k++) {
                sum[k] = (sum[k] + (dst >> (24 - 8 * k) & 255) * (255 - sum[3])) / 255;
                if (sum[k] > 255) {
                    sum[k] = 255;
                }
            }
            out = 0x8000 | (sum[0] >> 3) << 10 | (sum[1] >> 3) << 5 | sum[2] >> 3;
            p[0] = out >> 8;
            p[1] = out;
        }
    }
    HuMemDirectFree(model);
}

// ---------------------------------------------------------------- CPU players at junctions

typedef struct {
    s8 board;
    u8 space; // the junction
    u8 usual; // where to go by default
    u8 star[2], toStar; // where to go instead while the star is on one of these spaces
} JunctionRule;

// DX's opinion on the junctions that the path finder gets wrong: straight to the star, else to the nearest thing worth having.
// About half of them are only forks for players who walk backwards. The result is a heading, not always the very next space.
static const JunctionRule junctionRules[] = {
    { 0, 10, 76, { 91 }, 121 }, { 0, 14, 119, { 81 }, 82 }, { 0, 16, 15, { 81 }, 105 }, { 0, 19, 52, { 62, 70 }, 56 },
    { 0, 39, 40, { 44 }, 43 }, { 0, 66, 122, { 62 }, 65 }, { 0, 79, 78, { 81 }, 80 }, { 0, 83, 79 }, { 0, 95, 94 },
    { 1, 14, 11, { 85 }, 13 }, { 1, 39, 61 }, { 1, 54, 53 }, { 1, 90, 91 }, { 1, 127, 79, { 91 }, 93 },
    { 2, 18, 17, { 95 }, 107 }, { 2, 43, 44, { 87 }, 85 }, { 2, 75, 9, { 70 }, 74 }, { 2, 78, 77, { 81 }, 79 },
    { 2, 122, 121, { 128 }, 127 },
    { 3, 12, 11 }, { 3, 21, 60, { 19 }, 20 }, { 3, 30, 72, { 32 }, 31 }, { 3, 64, 65 }, { 3, 85, 40, { 49 }, 51 }, { 3, 94, 95 },
    { 4, 9, 8, { 11 }, 10 }, { 4, 39, 38 }, { 4, 52, 80 }, { 4, 91, 0, { 41 }, 93 }, { 4, 100, 99, { 72 }, 85 },
    { 4, 103, 102, { 31 }, 101 }, { 4, 107, 77 },
    { 5, 8, 7 }, { 5, 30, 31 }, { 5, 58, 63 }, { 5, 73, 74, { 72 }, 77 }, { 5, 107, 106, { 39, 42 }, 37 },
};

s32 BoardDXComJunctionGet(s32 player, s32 next)
{
    s32 space = GWPlayer[player].space_curr;
    s32 star = BoardSpaceStarGetCurr();
    s32 board = GWBoardGet();
    s32 i;

    for (i = 0; i < ARRAY_COUNT(junctionRules) && GWLegacyGet() < 0; i++) {
        const JunctionRule *rule = &junctionRules[i];
        s32 way = rule->usual;

        if (rule->board != board || rule->space != space) {
            continue;
        }
        if (star == rule->star[0] || (rule->star[1] && star == rule->star[1])) {
            way = rule->toStar;
            if (board == 0 && space == 66 && GWPlayer[player].roll < 4) {
                way = rule->usual; // the star is out of reach this turn, Boo is not
            }
        }
        if (way == 0) {
            break;
        }
        if (getenv("PARTYBOARD_DX_TEST")) {
            OSReport("DX junction: player %d space %d, star %d, path finder %d, going %d\n", player, space, star, next, way);
        }
        return way;
    }
    return next;
}

// Every space with a rule has to be a fork in one direction or the other.
static void TestJunctionRules(void)
{
    s32 i, j, k;

    for (i = 0; i < ARRAY_COUNT(junctionRules); i++) {
        const JunctionRule *rule = &junctionRules[i];
        s32 back = 0;

        if (rule->board != GWBoardGet()) {
            continue;
        }
        for (j = 1; j <= BoardSpaceCountGet(0); j++) {
            for (k = 0; k < BoardSpaceGet(0, j)->link_cnt; k++) {
                back += BoardSpaceGet(0, j)->link[k] == rule->space;
            }
        }
        OSReport("DX junction: board %d space %d, %d ways on, %d ways back%s\n", rule->board, rule->space, BoardSpaceGet(0, rule->space)->link_cnt, back,
            BoardSpaceGet(0, rule->space)->link_cnt < 2 && back < 2 ? ", NOT A FORK" : "");
    }
}
