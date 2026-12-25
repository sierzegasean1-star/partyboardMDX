// Board side of the optional changes in include/port/mods.def.
#include "port/mods.h"
#include "game/board/dx.h"
#include "game/board/main.h"
#include "game/board/player.h"
#include "game/board/space.h"
#include "game/flag.h"
#include "game/gamework.h"
#include "game/gamework_data.h"

s32 BoardModsStarPriceGet(void)
{
    static const s8 price[] = { 20, 0, 40 };

    return price[partyboard_mod(MOD_STAR_PRICE)];
}

// Runs every time a board loads, before the last five turns event changes spaces.
void BoardModsSpacesInit(void)
{
    s32 i;

    if (_CheckFlag(FLAG_ID_MAKE(1, 11)) || GWBoardGet() > BOARD_ID_MAIN6) {
        return;
    }
    if (GWLegacyGet() < 0 && GWBoardGet() == BOARD_ID_MAIN1 && partyboard_mod(MOD_TOAD_CUPS)) { // the Happening Spaces that called the teacups
        BoardSpaceTypeSet(0, 53, 1);
        if (partyboard_mod(MOD_TOAD_CUPS) == 1) {
            BoardSpaceTypeSet(0, 119, 1);
        }
    }
    if (partyboard_mod(MOD_FORTUNE_SPACES)) {
        BoardSpaceTypeForce(7, 4);
    }
    if (partyboard_mod(MOD_ITEM_SPACES)) { // every seventh Blue Space
        s32 count = 0;

        for (i = 1; i <= BoardSpaceCountGet(0); i++) {
            if (BoardSpaceTypeGet(0, i) == 1 && ++count % 7 == 4) {
                BoardSpaceTypeSet(0, i, 4);
            }
        }
    }
}

static void PlacesSwap(void)
{
    s16 curr[4], prev[4];
    s32 order[4] = { 0, 1, 2, 3 };
    s32 i;

    do { // until nobody keeps their own place
        for (i = 3; i > 0; i--) {
            s32 other = BoardRandMod(i + 1);
            s32 temp = order[i];

            order[i] = order[other];
            order[other] = temp;
        }
    } while (order[0] == 0 || order[1] == 1 || order[2] == 2 || order[3] == 3);
    for (i = 0; i < 4; i++) {
        curr[i] = GWPlayer[i].space_curr;
        prev[i] = GWPlayer[i].space_prev;
    }
    for (i = 0; i < 4; i++) {
        GWPlayer[i].space_curr = curr[order[i]];
        GWPlayer[i].space_prev = prev[order[i]];
    }
    OSReport("Hot Potato: %d %d %d %d\n", order[0], order[1], order[2], order[3]);
}

// Runs after the last player's turn. Returns TRUE if the next turn follows without a minigame.
BOOL BoardModsTurnEndExec(void)
{
    s32 left = GWSystem.max_turn - GWSystem.turn;

    if (left > 0 && (partyboard_mod(MOD_HOT_POTATO) == 2 || (partyboard_mod(MOD_HOT_POTATO) == 1 && BoardRandMod(2)))) {
        PlacesSwap();
    }
    // The last five turns event and the end of the game both start from a minigame.
    return partyboard_mod(MOD_FEW_MINIGAMES) && left != 0 && left != 5;
}
