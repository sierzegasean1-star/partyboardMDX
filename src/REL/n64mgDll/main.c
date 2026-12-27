// A minigame of the Nintendo 64 games, played by the old program itself (see port/n64mg.h). This hands it the
// controllers, shows its picture, and brings back who has won what.
#include "REL/executor.h"

#include "game/audio.h"
#include "game/flag.h"
#include "game/disp.h"
#include "game/frand.h"
#include "game/gamework.h"
#include "game/gamework_data.h"
#include "game/hu3d.h"
#include "game/object.h"
#include "game/objsub.h"
#include "game/pad.h"
#include "game/process.h"
#include "game/window.h"
#include "game/wipe.h"
#include "port/legacy.h"
#include "port/n64mg.h"
#include "port/netplay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Process *objman;
static f32 bright;
static BOOL shown;

static void PictureDraw(HU3DMODEL *model, Mtx mtx)
{
    if (shown) {
        partyboard_n64mg_draw(bright);
    }
}

static void ResultSet(const s16 before[4])
{
    N64MgResult result;
    s32 kind = partyboard_n64mg_kind(partyboard_n64mg_get());
    s32 i;

    partyboard_n64mg_result(&result);
    for (i = 0; i < 4; i++) {
        s32 coins = result.coins[i];
        GWPlayerCoinWinSet(i, 0);
        GWPlayerCoinCollectSet(i, 0);
        if (kind == N64MG_SINGLE) {
            continue; // the board asks for it, see BoardDXSoloReturnExec
        }
        if (kind == N64MG_BATTLE) {
            GWPlayerCoinWinSet(i, result.place[i] < 0 ? 0 : result.place[i] > 3 ? 3 : result.place[i]);
        }
        else if (kind == N64MG_DUEL) {
            GWPlayerCoinWinSet(i, result.winner == i ? 10 : 0);
        }
        else if (coins == 10) {
            GWPlayerCoinWinSet(i, 10);
        }
        else if (coins > 0) {
            GWPlayerCoinCollectSet(i, coins);
        }
        else if (coins < 0 && _CheckFlag(FLAG_ID_MAKE(1, 0))) {
            GWCoinsAdd(i, coins); // the result screen only knows about coins that somebody gets
        }
    }
    if (getenv("PARTYBOARD_DX_TEST") || getenv("PARTYBOARD_DX_TEST_MG64")) {
        printf("DX minigame over: %s, coins %d %d %d %d places %d %d %d %d winner %d item %d\n", partyboard_n64mg_name(partyboard_n64mg_get()), result.coins[0],
            result.coins[1], result.coins[2], result.coins[3], result.place[0], result.place[1], result.place[2], result.place[3], result.winner, result.item);
    }
}

// In the Mini-Game Mode holding START leaves the minigame, as the pause of the old games doesn't offer that
#define LEAVE_TIME 100
#define LEAVE_SAY 25

static BOOL LeaveCheck(void)
{
    static s16 window;
    static s32 time;
    BOOL held = FALSE;
    s32 i;

    if (_CheckFlag(FLAG_ID_MAKE(1, 0))) {
        return FALSE;
    }
    for (i = 0; i < 4; i++) {
        if (!GWPlayerCfg[i].iscom && (HuPadBtn[GWPlayerCfg[i].pad_idx] & PAD_BUTTON_START)) {
            held = TRUE;
        }
    }
    if (!held) {
        if (time >= LEAVE_SAY) {
            HuWinKill(window);
        }
        time = 0;
        return FALSE;
    }
    if (++time == LEAVE_SAY) {
        window = HuWinCreate(-10000.0f, 400.0f, 340, 40, 0);
        HuWinMesSpeedSet(window, 0);
        HuWinAttrSet(window, 0x400); // no arrow at the end
        HuWinMesSet(window, partyboard_legacy_say("Keep holding START to leave.", FALSE));
    }
    if (time >= LEAVE_TIME) {
        time = 0;
        HuWinKill(window);
        return TRUE;
    }
    return FALSE;
}

static void GameMain(void)
{
    N64MgPlayer players[4];
    s16 before[4];
    BOOL rules = _CheckFlag(FLAG_ID_MAKE(0, 11)) != 0;
    s32 state = 0;
    s32 pot = 0;
    s32 i;

    for (i = 0; i < 4; i++) {
        players[i].character = GWPlayerCfg[i].character;
        players[i].group = GWPlayerCfg[i].group;
        players[i].pad = GWPlayerCfg[i].iscom ? -1 : GWPlayerCfg[i].pad_idx;
        players[i].diff = GWPlayerCfg[i].diff;
        players[i].coins = before[i] = GWCoinsGet(i);
        players[i].stars = GWStarsGet(i);
        pot += GWPlayerCoinBattleGet(i);
    }
    shown = FALSE;
    HuPrcVSleep();
    if (getenv("PARTYBOARD_DX_TEST_MG64_TOUR")) { // from,frames: a picture of every one of them
        s32 no = atoi(getenv("PARTYBOARD_DX_TEST_MG64_TOUR"));
        s32 frames = strchr(getenv("PARTYBOARD_DX_TEST_MG64_TOUR"), ',') ? atoi(strchr(getenv("PARTYBOARD_DX_TEST_MG64_TOUR"), ',') + 1) : 600;
        static const s8 groups[N64MG_KINDS][4] = { { 0, 1, 2, 3 }, { 0, 1, 1, 1 }, { 0, 0, 1, 1 }, { 0, 1, 2, 3 }, { 0, 1, 1, 1 }, { 0, 1, 2, 2 } };

        WipeCreate(WIPE_MODE_IN, WIPE_TYPE_NORMAL, 1);
        bright = 1.0f;
        for (; no < partyboard_n64mg_num(); no++) {
            for (i = 0; i < 4; i++) {
                players[i].group = groups[partyboard_n64mg_kind(no)][i];
                players[i].pad = -1;
            }
            partyboard_n64mg_set(no);
            shown = FALSE;
            HuPrcVSleep();
            if (partyboard_n64mg_open(players, 7919, FALSE, 20)) {
                for (i = 0; i < frames && partyboard_n64mg_step() == 0; i++) {
                    if (i % 8 == 0) {
                        HuPrcVSleep();
                    }
                }
                shown = TRUE;
                HuPrcSleep(4);
                printf("DX tour %d %s\n", no, partyboard_n64mg_name(no));
                fflush(stdout);
                HuPrcSleep(atoi(getenv("PARTYBOARD_DX_TEST_MG64_WAIT") ? getenv("PARTYBOARD_DX_TEST_MG64_WAIT") : "40"));
            }
        }
        printf("DX tour end\n");
        HuPrcSleep(-1);
    }
    if (!partyboard_n64mg_open(players, frand(), rules, pot)) {
        state = -1;
    }
    WipeColorSet(0, 0, 0);
    WipeCreate(WIPE_MODE_IN, WIPE_TYPE_NORMAL, 1);
    bright = 1.0f;
    while (state == 0) {
        state = partyboard_n64mg_step();
        shown = TRUE;
        if (omSysExitReq || LeaveCheck()) {
            break;
        }
        HuPrcVSleep();
    }
    if (state != 0) {
        ResultSet(before);
    }
    for (i = 10; i > 0; i--) { // it has made its own picture dark already
        bright = i / 10.0f;
        HuPrcVSleep();
    }
    WipeCreate(WIPE_MODE_OUT, WIPE_TYPE_NORMAL, 1);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    shown = FALSE;
    partyboard_n64mg_close();
    HuPrcVSleep();
    omOvlReturnEx(1, 1);
    HuPrcEnd();
    while (1) {
        HuPrcVSleep();
    }
}

void ObjectSetup(void)
{
    s16 picture;

    objman = omInitObjMan(50, 8192);
    omGameSysInit(objman);
    omSysPauseEnable(0); // the old program has its own pause
    HuWinInit(1);
    Hu3DCameraCreate(1);
    Hu3DCameraPerspectiveSet(1, 30.0f, 20.0f, 15000.0f, 1.2f);
    Hu3DCameraViewportSet(1, 0, 0, HU_FB_WIDTH, HU_FB_HEIGHT, 0, 1);
    Hu3DCameraPosSet(1, 0, 0, 100, 0, 1, 0, 0, 0, 0);
    Hu3DBGColorSet(0, 0, 0);
    picture = Hu3DHookFuncCreate(PictureDraw);
    Hu3DModelCameraSet(picture, 1);
    HuAudSeqAllFadeOut(100);
    HuPrcChildCreate(GameMain, 100, 0x8000, 0, objman);
}
