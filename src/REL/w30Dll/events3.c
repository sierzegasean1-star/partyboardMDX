// The events of the boards of Mario Party 3: the snowman's snowball and the ice, the big fish and Sushi's torpedoes, sand
// pits and cacti and a Star that is only a mirage, talking trees and Monty Mole's signs, mine carts and the Whomp King,
// and everything that Waluigi has built. The places, prices and rules are those of the old game. What it calls Action
// Time is played with the A Button; computer players make it more or less often, as good as they are.
#include "events_lib.h"

#include "game/pad.h"
#include "game/wipe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BOARD_CHILLY = 14, BOARD_BLOOBER, BOARD_SPINY, BOARD_WOODY, BOARD_CAVERN, BOARD_WALUIGI };

// Saved with the game
typedef struct {
    u8 ready;
    u8 turn; // the last one that has begun
    u8 slip; // who slipped the last time (a bit for each player)
    u8 trap, safe; // Sushi's buttons: the one that fires, and the ones that somebody has tried
    u8 star, mirage; // where the Star was when the mirage came, and where that is, from 1 on; 0: there is none
    u8 signs; // a bit for each of Monty Mole's signs: it points to the right
    u8 king; // 0: he lies on the way on the right, 1: on the left
    u8 cart[2]; // 0: the Thwomp of this railway is on the right, 1: on the left
    u8 count; // of the dynamite
    u8 bridge; // 0: the one on the right is down, 1: the lower one
    u8 isle; // what kind of spaces are on the small island
} EventState;

static EventState *state;
static s32 board = -1;

// ---- Action Time
#define JUMP_TIME 40
#define JUMP_HEIGHT 400.0f

static BOOL ButtonGet(s32 player)
{
    return !GWPlayer[player].com && (HuPadBtnDown[GWPlayer[player].port] & PAD_BUTTON_A) != 0;
}

static BOOL SkillCheck(s32 player) // whether a computer player makes it
{
    static const u8 percent[4] = { 35, 50, 70, 85 };
    const char *test = getenv("PARTYBOARD_DX_TEST_SKILL");

    return BoardRandMod(100) < (test ? atoi(test) : percent[GWPlayer[player].diff & 3]);
}

static void ActionSay(u8 who, const char *text) // only for people
{
    s32 p;

    for (p = 0; p < 4; p++) {
        if (who >> p & 1 && !GWPlayer[p].com) {
            EvSay(PORTRAIT_NONE, "{Action Time!} %s", text);
            return;
        }
    }
}

static f32 JumpHeight(s32 time)
{
    const f32 t = (f32)time / JUMP_TIME;

    return 4 * JUMP_HEIGHT * t * (1 - t);
}

// Something large comes along the way (EvWay...). Whoever is there jumps over it, or runs away from it to a space.
enum { CHASE_WAIT, CHASE_JUMP, CHASE_RUN, CHASE_LEAVE, CHASE_DONE };
static struct {
    s32 mode, time;
    s32 goal; // a space
    BOOL tried; // a computer player only thinks about it once
    f32 meet, end; // where he stands, and where he gets off the way
    Vec from;
} chase[4];

static void ChaseAdd(s32 player, s32 goal) // the space in the old game
{
    Vec pos;

    memset(&chase[player], 0, sizeof(chase[player]));
    chase[player].goal = EvSpace(goal);
    BoardPlayerPosGet(player, &chase[player].from);
    chase[player].meet = EvWayNear(&chase[player].from);
    BoardSpacePosGet(0, chase[player].goal, &pos);
    chase[player].end = EvWayNear(&pos);
}

static BOOL ChaseStep(u8 who, f32 at, f32 speed, f32 front, BOOL jump) // FALSE when all of them are safe
{
    BOOL busy = FALSE;
    s32 place = 0;
    s32 p;

    for (p = 0; p < 4; p++) {
        const f32 meet = chase[p].meet;
        BOOL there;
        Vec pos;
        if (!(who >> p & 1) || chase[p].mode == CHASE_DONE) {
            continue;
        }
        busy = TRUE;
        there = at + front >= meet && at - front * 0.6f <= meet;
        switch (chase[p].mode) {
            case CHASE_WAIT:
                if (jump && at + 1000.0f > meet && at < meet) {
                    BOOL go = ButtonGet(p);
                    if (GWPlayer[p].com && !chase[p].tried && at + front + 8 * speed >= meet) {
                        chase[p].tried = TRUE;
                        go = SkillCheck(p);
                    }
                    if (go) {
                        chase[p].mode = CHASE_JUMP;
                        chase[p].time = 0;
                        HuAudFXPlay(842);
                        BoardPlayerMotionStart(p, 4, HU3D_MOTATTR_NONE);
                        break;
                    }
                }
                if (there) {
                    chase[p].mode = CHASE_RUN;
                    chase[p].time = 0;
                    HuAudFXPlay(837);
                    omVibrate(p, 12, 4, 2);
                    BoardPlayerMotionShiftSet(p, 3, 0, 4, HU3D_MOTATTR_LOOP);
                }
                else if (at - front > meet) {
                    chase[p].mode = CHASE_DONE;
                }
                break;
            case CHASE_JUMP:
                pos = chase[p].from;
                chase[p].time++;
                if (there && JumpHeight(chase[p].time) < 150.0f) {
                    chase[p].mode = CHASE_WAIT; // too early, or too late
                    jump = jump && chase[p].time >= JUMP_TIME;
                }
                else if (chase[p].time >= JUMP_TIME) {
                    chase[p].mode = CHASE_WAIT;
                    HuAudFXPlay(829);
                    BoardPlayerIdleSet(p);
                }
                else {
                    pos.y += JumpHeight(chase[p].time);
                }
                BoardPlayerPosSetV(p, &pos);
                break;
            case CHASE_RUN: {
                const f32 d = at + front + 55.0f * place++;
                if (d >= chase[p].end) {
                    chase[p].mode = CHASE_LEAVE;
                    chase[p].time = 0;
                    BoardPlayerPosGet(p, &chase[p].from);
                    BoardPlayerMotionStart(p, 4, HU3D_MOTATTR_NONE);
                    break;
                }
                EvWayPos(d, &pos);
                chase[p].time++;
                pos.y += 34.0f * fabsf(sind(chase[p].time * 22.0f + p * 60.0f));
                BoardPlayerPosSetV(p, &pos);
                BoardPlayerRotSet(p, 0, EvWayTurn(d), 0);
                break;
            }
            case CHASE_LEAVE: {
                const f32 t = ++chase[p].time / 22.0f;
                Vec to;
                BoardSpacePosGet(0, chase[p].goal, &to);
                pos.x = chase[p].from.x + (to.x - chase[p].from.x) * t;
                pos.y = chase[p].from.y + (to.y - chase[p].from.y) * t + 4 * 170.0f * t * (1 - t);
                pos.z = chase[p].from.z + (to.z - chase[p].from.z) * t;
                BoardPlayerPosSetV(p, &pos);
                if (chase[p].time >= 22) {
                    chase[p].mode = CHASE_DONE;
                    HuAudFXPlay(829);
                    BoardPlayerRotSet(p, 0, 0, 0);
                    EvPlaceOn(p, chase[p].goal);
                    BoardPlayerIdleSet(p);
                }
                break;
            }
        }
    }
    return busy;
}

// Nearer to the camera, but at the same place of the picture: for what stands on something that is only painted
static void PlaceRaised(s32 original, f32 lift, Vec *pos)
{
    EvPlaceGet(original, pos);
    pos->y += lift;
    pos->z += lift;
}

static s32 ComBest(s32 first, s32 second) // which of these spaces is nearer to the Star: 0 or 1
{
    return EvStarStepsGet(EvSpace(second)) < EvStarStepsGet(EvSpace(first));
}

// ---- Chilly Waters
static const u8 topAt[] = { 17, 18, 19, 141, 20, 21, 23, 24, 25, 143, 26, 27, 28, 29, 30, 144 };
static const u8 rightAt[] = { 31, 32, 34, 145, 35, 36, 37, 146, 38 }, leftAt[] = { 16, 15, 14, 13, 12, 10, 9, 8 };
static const u8 iceAt[] = { 90, 89, 87, 71, 70, 84, 85, 86, 62, 61, 58, 59, 60, 125 };
static const u8 edgeAt[] = { 90, 71, 62 }; // where the ice ends
static s32 faceThing[2];
static f32 crack; // how far the ice is broken

static void FaceSet(BOOL awake)
{
    EvThingShow(faceThing[0], !awake);
    EvThingShow(faceThing[1], awake);
}

static void SnowballRoll(void)
{
    // to the right and down, or to the left and down
    static const u8 way[2][3] = { { 126, 127, 38 }, { 127, 126, 8 } };
    static const u8 goal[2][2] = { { 31, 39 }, { 16, 45 } };
    const s32 left = BoardRandMod(2);
    const u8 top = EvPlayersOn(topAt, ARRAY_COUNT(topAt));
    const u8 who = top | (left ? EvPlayersOn(leftAt, ARRAY_COUNT(leftAt)) : EvPlayersOn(rightAt, ARRAY_COUNT(rightAt)));
    const f32 speed = 30.0f;
    Vec from, to, pos;
    f32 at;
    s32 ball, k, p, time = 0;

    EvLookAtSpace(EvSpace(143), 0);
    if (who == 0) {
        EvSay(PORTRAIT_NONE, "The {snowman} is fast asleep. He didn't\nnotice anything.");
        return;
    }
    FaceSet(TRUE);
    HuAudFXPlay(829);
    BoardCameraQuakeSet(30, 24.0f);
    HuPrcSleep(20);
    EvSay(PORTRAIT_NONE, "Zzz... Huh? Who woke me up?!\nThen here comes a {snowball}!");
    ActionSay(who, "Press {A} to jump\nover the snowball when it gets to you!");
    evWayNum = 0;
    EvWayAdd(way[left], 3);
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            ChaseAdd(p, goal[left][!(top >> p & 1)]);
        }
    }
    EvWayPos(-900.0f, &to);
    PlaceRaised(128, 300.0f, &from);
    ball = EvPropNew(LEGACY_PROP3_SNOWBALL, &from, 0, 170);
    HuAudFXPlay(842);
    for (k = 1; k <= 50; k++) { // he throws it to the edge of the board
        const f32 t = k / 50.0f;
        pos.x = from.x + (to.x - from.x) * t;
        pos.y = from.y + (to.y + 165.0f - from.y) * t + 4 * 700.0f * t * (1 - t);
        pos.z = from.z + (to.z - from.z) * t;
        EvThingPut(ball, &pos, 0);
        HuPrcVSleep();
    }
    HuAudFXPlay(829);
    EvLookAt(ball, 0);
    for (at = -900.0f; at < EvWayLength() + 1500.0f; at += speed, time++) {
        const BOOL side = at > evWayAt[1];
        const BOOL busy = ChaseStep(who, at, speed, 190.0f, TRUE);
        EvWayPos(at, &pos);
        pos.y += 165.0f;
        EvThingPut(ball, &pos, 0);
        BoardModelRotSet(evThings[ball].mdl, side ? at * 0.35f : 0, 0, side ? 0 : left ? at * 0.35f : at * -0.35f);
        if (time % 20 == 0) {
            BoardCameraQuakeSet(24, 20.0f);
            HuAudFXPlay(829);
        }
        HuPrcVSleep();
        if (!busy && at > 1200.0f) {
            break;
        }
    }
    EvThingKill(ball);
    BoardCameraQuakeReset();
    FaceSet(FALSE);
    HuPrcSleep(20);
}

static s32 SnowmanMeet(s32 player)
{
    const s32 here = GWPlayer[player].space_curr;
    const u8 others = (EvPlayersOn(topAt, ARRAY_COUNT(topAt)) | EvPlayersOn(leftAt, ARRAY_COUNT(leftAt)) | EvPlayersOn(rightAt, ARRAY_COUNT(rightAt))) & ~(1 << player);
    BOOL pay = FALSE;

    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_NONE, "Zzz... No Coins? Then let me sleep...\nZzz...");
    }
    else {
        pay = EvAsk(PORTRAIT_NONE, others && BoardPlayerCoinsGet(player) >= 20 && BoardRandMod(2), "Zzz... Hm? I'm sleeping! Or do you want me\nto roll a {snowball} for {5 Coins}?");
        if (!pay) {
            EvSay(PORTRAIT_NONE, "Good. I'm so tired... Zzz...");
        }
    }
    if (pay) {
        EvCoinsChange(player, -5);
        SnowballRoll();
    }
    EvTalkEnd(player);
    return GWPlayer[player].space_curr != here;
}

static void IceSlip(s32 player)
{
    Vec home, pos;
    s32 i;

    if (GWPlayer[player].roll < 2) {
        return;
    }
    if (BoardRandMod(100) >= (state->slip >> player & 1 ? 10 : 30)) {
        state->slip &= ~(1 << player);
        return;
    }
    state->slip |= 1 << player;
    BoardRollDispSet(0);
    BoardPlayerPosGet(player, &home);
    HuAudFXPlay(842);
    BoardPlayerMotionStart(player, 4, HU3D_MOTATTR_NONE);
    for (i = 1; i <= 40; i++) {
        const f32 t = i / 40.0f;
        pos = home;
        pos.y += 4 * 90.0f * t * (1 - t);
        BoardPlayerPosSetV(player, &pos);
        BoardPlayerRotSet(player, 0, 1080.0f * t, 0);
        HuPrcVSleep();
    }
    BoardPlayerRotSet(player, 0, 0, 0);
    HuAudFXPlay(829);
    omVibrate(player, 12, 4, 2);
    BoardPlayerMotionStart(player, 6, HU3D_MOTATTR_NONE);
    BoardPlayerMotionEndWait(player);
    BoardPlayerIdleSet(player);
    EvSay(PORTRAIT_NONE, "Bad luck! # slipped on the {ice}\nand can't go on.");
    GWPlayer[player].roll = 1;
    BoardRollDispSet(1);
}

static BOOL IceLand(s32 player, s32 space) // before what the space does
{
    const u8 who = EvPlayersOn(iceAt, ARRAY_COUNT(iceAt));
    s32 i;

    if (EvFind(iceAt, ARRAY_COUNT(iceAt), 1, partyboard_legacy_original(space)) < 0) {
        return FALSE;
    }
    BoardCameraViewSet(2);
    EvLookFront(player);
    BoardCameraMotionWait();
    if (who == 1 << player) {
        EvSay(PORTRAIT_NONE, "The {ice} creaks. It won't bear anybody else!");
        return FALSE;
    }
    HuAudFXPlay(829);
    BoardCameraQuakeSet(20, 14.0f);
    EvSay(PORTRAIT_NONE, "Crack! That's too many for the {ice}!");
    EvLookAtSpace(EvSpace(125), 0);
    for (i = 1; i <= 60; i++) {
        crack = i / 60.0f;
        if (i % 20 == 1) {
            HuAudFXPlay(829);
            BoardCameraQuakeSet(30, 14.0f + i);
        }
        HuPrcVSleep();
    }
    EvHopAll(who, EvSpace(120), 520.0f, 60);
    EvLookAtSpace(EvSpace(120), 0);
    crack = 0;
    BoardCameraQuakeReset();
    EvSay(PORTRAIT_NONE, "Phew! That was close. Everybody ran\nto the edge of the lake.");
    return TRUE;
}

// ---- Deep Bloober Sea
static const u8 babyAt[][2] = { { 15, 46 }, { 47, 16 }, { 17, 49 }, { 18, 50 }, { 51, 19 }, { 52, 20 }, { 25, 58 }, { 59, 26 }, { 27, 60 }, { 61, 28 } };
static const u8 fishAt[] = { 80, 81, 82, 83, 84, 85 };
static s32 arrowThing;
static f32 breath; // how strong the fish breathes in

static void BabyCall(s32 player, s32 to)
{
    Vec from, goal, pos;
    s32 arm, k;

    BoardPlayerPosGet(player, &from);
    BoardSpacePosGet(0, EvSpace(to), &goal);
    EvSay(PORTRAIT_NONE, "{Mommy! Mommy!} Look who is here!\nPlease take # to the other side!");
    pos = from;
    pos.y += 2400.0f;
    arm = EvPropNew(LEGACY_PROP3_TENTACLE, &pos, 0, 0);
    HuAudFXPlay(842);
    for (k = 1; k <= 45; k++) {
        pos.y = from.y + 60.0f + 2400.0f * (1 - sind(k * 2.0f));
        EvThingPut(arm, &pos, 10.0f * sind(k * 12.0f));
        HuPrcVSleep();
    }
    HuAudFXPlay(837);
    omVibrate(player, 12, 4, 2);
    BoardPlayerMotionStart(player, 4, HU3D_MOTATTR_NONE);
    BoardCameraTargetPlayerSet(player);
    for (k = 1; k <= 110; k++) {
        const f32 t = k / 110.0f, s = t * t * (3 - 2 * t);
        pos.x = from.x + (goal.x - from.x) * s;
        pos.y = from.y + (goal.y - from.y) * s + 420.0f * sind(180.0f * t);
        pos.z = from.z + (goal.z - from.z) * s;
        BoardPlayerPosSetV(player, &pos);
        BoardPlayerRotSet(player, 0, 0, 14.0f * sind(k * 14.0f));
        pos.y += 90.0f;
        EvThingPut(arm, &pos, 0);
        HuPrcVSleep();
    }
    BoardPlayerRotSet(player, 0, 0, 0);
    HuAudFXPlay(829);
    EvPlaceOn(player, EvSpace(to));
    BoardPlayerIdleSet(player);
    evThings[arm].to.y += 2600.0f;
    HuPrcSleep(30);
    EvThingKill(arm);
}

static void FishBreathe(s32 player)
{
    static const u8 goalAt[3] = { 4, 68, 103 };
    static const u8 chance[8] = { 0, 0, 1, 1, 1, 2, 2, 2 };
    const u8 who = EvPlayersOn(fishAt, ARRAY_COUNT(fishAt)) | 1 << player;
    const s32 to = EvSpace(goalAt[chance[BoardRandMod(8)]]);
    Vec home[4], mouth, goal;
    f32 left[4]; // 1: at home, 0: in the mouth
    s32 taps[4];
    u8 gone = 0;
    s32 i, p;

    EvPlaceGet(122, &mouth);
    BoardSpacePosGet(0, to, &goal);
    EvLookAtSpace(EvSpace(82), 0);
    EvSay(PORTRAIT_NONE, "Oh, pardon me, but I have to {breathe in}.\nAnd where shall I blow you after that?");
    EvLookAt(arrowThing, 0);
    HuAudFXPlay(842);
    evThings[arrowThing].rotTo = EvDirection(&evThings[arrowThing].pos, &goal) + 180.0f + 4 * 360.0f;
    HuPrcSleep(70);
    evThings[arrowThing].rot = evThings[arrowThing].rotTo = evThings[arrowThing].rotTo - 4 * 360.0f;
    HuAudFXPlay(829);
    HuPrcSleep(30);
    EvLookAtSpace(EvSpace(82), 0);
    ActionSay(who, "Tap {A} as fast as you can\nto swim away from the fish!");
    for (p = 0; p < 4; p++) {
        BoardPlayerPosGet(p, &home[p]);
        left[p] = 1;
        taps[p] = SkillCheck(p) ? 78 : 30 + BoardRandMod(20); // of a computer player, in ten seconds
        if (who >> p & 1) {
            BoardPlayerRotSet(p, 0, EvDirection(&mouth, &home[p]), 0);
            BoardPlayerMotionShiftSet(p, 3, 0, 4, HU3D_MOTATTR_LOOP);
        }
    }
    HuAudFXPlay(841);
    for (i = 0; i < 300; i++) {
        breath = i < 30 ? i / 30.0f : i > 280 ? (300 - i) / 20.0f : 1;
        if (i % 50 == 0) {
            HuAudFXPlay(842);
            BoardCameraQuakeSet(50, 10.0f);
        }
        for (p = 0; p < 4; p++) {
            Vec pos;
            if (!((who & ~gone) >> p & 1)) {
                continue;
            }
            left[p] -= 0.0085f * breath;
            if (GWPlayer[p].com ? BoardRandMod(600) < taps[p] : ButtonGet(p)) {
                left[p] += 0.06f;
            }
            left[p] = left[p] > 1 ? 1 : left[p];
            pos.x = mouth.x + (home[p].x - mouth.x) * left[p];
            pos.y = home[p].y + 150.0f * (1 - left[p]);
            pos.z = mouth.z + (home[p].z - mouth.z) * left[p];
            BoardPlayerPosSetV(p, &pos);
            if (left[p] <= 0.03f) {
                gone |= 1 << p;
                HuAudFXPlay(837);
                omVibrate(p, 12, 4, 2);
                EvPlayerShow(p, FALSE);
            }
        }
        HuPrcVSleep();
        if ((who & ~gone) == 0) {
            break;
        }
    }
    breath = 0;
    BoardCameraQuakeReset();
    for (p = 0; p < 4; p++) {
        if ((who & ~gone) >> p & 1) {
            EvHop(p, &home[p], 0, 16);
            BoardPlayerRotSet(p, 0, 0, 0);
            BoardPlayerIdleSet(p);
        }
    }
    if (gone == 0) {
        EvSay(PORTRAIT_NONE, "The fish is out of breath.\nIt didn't swallow anybody!");
        return;
    }
    HuPrcSleep(20);
    HuAudFXPlay(829);
    BoardCameraQuakeSet(30, 40.0f);
    mouth.y += 200.0f;
    for (p = 0; p < 4; p++) {
        if (gone >> p & 1) {
            BoardPlayerPosSetV(p, &mouth);
            EvPlayerShow(p, TRUE);
            BoardPlayerMotionStart(p, 4, HU3D_MOTATTR_NONE);
        }
    }
    BoardCameraMotionWait();
    BoardCameraTargetSpaceSet(to);
    EvHopAll(gone, to, 1100.0f, 75);
    BoardCameraQuakeSet(16, 20.0f);
    HuPrcSleep(30);
}

static s32 TorpedoMeet(s32 player, s32 original) // when somebody goes past Sushi, on one way or the other
{
    const s32 other = original == 12 ? 42 : 12;
    Vec from, to, pos;
    s32 pick = BoardRandMod(4), torpedo, k;

    EvTalkStart(player);
    if (state->safe && BoardRandMod(4)) { // a computer player remembers what has been tried
        while (!(state->safe >> pick & 1)) {
            pick = (pick + 1) & 3;
        }
    }
    EvSay(PORTRAIT_NONE, "Hey, hold it! I'm {Sushi}, and nobody gets\npast me without pressing a button!");
    pick = EvChoose(PORTRAIT_NONE, pick, "Only one of them fires a real {torpedo}.\nWhich button do you press?\n|Green |White |Red |Blue");
    HuAudFXPlay(2);
    HuPrcSleep(40);
    if (pick != state->trap) {
        state->safe |= 1 << pick;
        EvSay(PORTRAIT_NONE, "Click. Nothing happened. What a pity!\nOff you go.");
        EvTalkEnd(player);
        return 0;
    }
    state->trap = BoardRandMod(4);
    state->safe = 0;
    EvPlaceGet(123, &from);
    BoardPlayerPosGet(player, &to);
    from.y += 110.0f;
    to.y += 110.0f;
    from.z += 60.0f;
    torpedo = EvPropNew(LEGACY_PROP3_TORPEDO, &from, 0, 60);
    HuAudFXPlay(841);
    for (k = 1; k <= 45; k++) {
        const f32 t = k / 45.0f;
        pos.x = from.x + (to.x - from.x) * t * t;
        pos.y = from.y + 20.0f * sind(k * 20.0f);
        pos.z = from.z + (to.z - from.z) * t * t;
        EvThingPut(torpedo, &pos, 0);
        HuPrcVSleep();
    }
    EvThingKill(torpedo);
    HuAudFXPlay(829);
    BoardCameraQuakeSet(30, 50.0f);
    omVibrate(player, 12, 4, 2);
    EvFlyTo(player, EvSpace(other), 800.0f, 60);
    EvSay(PORTRAIT_NONE, "A direct hit! The {torpedo} has thrown\n# onto the other way.");
    EvTalkEnd(player);
    return 2;
}

// ---- Spiny Desert
static const u8 pitAt[2][13] = { { 78, 89, 1, 3, 4, 5, 6, 7, 8, 9, 10, 132 }, { 36, 37, 38, 39, 40, 41, 42, 43, 44, 46, 47, 48, 138 } }; // around it
static const u8 pitNum[2] = { 12, 13 };
static const u8 pitMiddle[2] = { 128, 127 }, pitGoal[2] = { 78, 36 };
static const u8 cactusAt[2] = { 133, 135 }, stungAt[2] = { 111, 25 };
static s32 pitThing[2];
static s32 mirageThing[2]; // the platform, and who stands there
static s32 mirageShown; // what of the state is on the board

static void PitSink(s32 pit)
{
    const u8 who = EvPlayersOn(pitAt[pit], pitNum[pit]);
    Vec middle, pos;
    f32 wide[4], turn[4];
    s32 i, p, half;

    EvThingShow(pitThing[pit], TRUE);
    EvLookAt(pitThing[pit], 0);
    HuAudFXPlay(841);
    EvSay(PORTRAIT_NONE, "The {sand} begins to move! It pulls\neverybody down who is near.");
    for (half = 0; half < 2; half++) {
        const s32 here = half ? !pit : pit;
        EvPlaceGet(pitMiddle[here], &middle);
        for (p = 0; p < 4; p++) {
            if (who >> p & 1 && !half) {
                BoardPlayerPosGet(p, &pos);
                wide[p] = sqrtf((pos.x - middle.x) * (pos.x - middle.x) + (pos.z - middle.z) * (pos.z - middle.z));
                turn[p] = atan2d(pos.x - middle.x, pos.z - middle.z);
                BoardPlayerMotionStart(p, 4, HU3D_MOTATTR_NONE);
            }
        }
        if (half) {
            HuPrcSleep(20);
            EvThingShow(pitThing[here], TRUE);
            EvLookAt(pitThing[here], 0);
        }
        for (i = 1; i <= 110; i++) {
            const f32 t = half ? 1 - i / 110.0f : i / 110.0f; // 1: down in the middle
            evThings[pitThing[here]].rot = evThings[pitThing[here]].rotTo = i * (half ? -7.0f : 7.0f);
            if (i % 28 == 0) {
                HuAudFXPlay(842);
                BoardCameraQuakeSet(28, 12.0f);
            }
            for (p = 0; p < 4; p++) {
                if (who >> p & 1) {
                    const f32 r = half ? 260.0f * (1 - t) : wide[p] * (1 - t), a = turn[p] + 900.0f * t;
                    pos.x = middle.x + r * sind(a);
                    pos.y = middle.y - 260.0f * (t > 0.75f ? (t - 0.75f) * 4 : 0);
                    pos.z = middle.z + r * cosd(a);
                    BoardPlayerPosSetV(p, &pos);
                    BoardPlayerRotSet(p, 0, a * 1.5f, 0);
                }
            }
            HuPrcVSleep();
        }
        EvThingShow(pitThing[here], FALSE);
    }
    EvHopAll(who, EvSpace(pitGoal[!pit]), 300.0f, 40);
    HuPrcSleep(20);
}

static s32 CactusRun(s32 player) // which of them got him, 2: none
{
    static const u8 runAt[] = { 114, 131, 133, 134, 135, 136, 115 };
    f32 there[2], at;
    BOOL tried = FALSE;
    s32 next = 0, jump = -1, i;
    Vec pos;

    evWayNum = 0;
    EvWayAdd(runAt, ARRAY_COUNT(runAt));
    for (i = 0; i < 2; i++) {
        EvPlaceGet(cactusAt[i], &pos);
        there[i] = EvWayNear(&pos);
    }
    BoardCameraViewSet(2);
    BoardCameraTargetPlayerSet(player);
    BoardPlayerMotionShiftSet(player, 3, 0, 4, HU3D_MOTATTR_LOOP);
    for (at = 0; at < EvWayLength(); at += 13.0f) {
        f32 high = 0;
        if (jump >= 0) {
            high = JumpHeight(jump);
            if (++jump > JUMP_TIME) {
                jump = -1;
                HuAudFXPlay(829);
                BoardPlayerMotionShiftSet(player, 3, 0, 4, HU3D_MOTATTR_LOOP);
            }
        }
        else {
            BOOL go = ButtonGet(player);
            if (GWPlayer[player].com && next < 2 && !tried && at + 190.0f >= there[next]) {
                tried = TRUE;
                go = SkillCheck(player);
            }
            if (go) {
                jump = 0;
                HuAudFXPlay(842);
                BoardPlayerMotionStart(player, 4, HU3D_MOTATTR_NONE);
            }
        }
        EvWayPos(at, &pos);
        pos.y += high;
        BoardPlayerPosSetV(player, &pos);
        BoardPlayerRotSet(player, 0, EvWayTurn(at), 0);
        if (next < 2) {
            if (high < 235.0f && fabsf(at - there[next]) < 65.0f) {
                return next;
            }
            if (at > there[next] + 65.0f) {
                next++;
                tried = FALSE;
            }
        }
        HuPrcVSleep();
    }
    return 2;
}

static s32 CactusMeet(s32 player)
{
    const s32 at = EvSpace(114);
    BOOL go;
    s32 stung;

    EvTalkStart(player);
    go = EvAsk(PORTRAIT_NONE, ComBest(75, 115) && (EvStarStepsGet(EvSpace(115)) + 8 < EvStarStepsGet(EvSpace(75)) || BoardRandMod(2)),
        "There is a way over the sand, but two\n{cacti} stand on it. Do you want to try it?");
    if (!go) {
        EvWayForce(at, EvSpace(75));
        EvTalkEnd(player);
        return 0;
    }
    ActionSay(1 << player, "Press {A} to jump\nover the cacti!");
    stung = CactusRun(player);
    BoardPlayerRotSet(player, 0, 0, 0);
    if (stung == 2) {
        EvPlaceOn(player, EvSpace(115));
        BoardPlayerIdleSet(player);
    }
    else {
        HuAudFXPlay(837);
        omVibrate(player, 12, 4, 2);
        EvSay(PORTRAIT_NONE, "Ouch! # jumped right into the {cactus}!");
        EvFlyTo(player, EvSpace(stungAt[stung]), 1000.0f, 80);
    }
    EvTalkEnd(player);
    return 1;
}

static s32 MirageSpace(void)
{
    return state->mirage ? BoardSpaceStarGet(state->mirage - 1) : 0;
}

static void MirageShow(void) // it looks like the place of the real Star
{
    s32 i;

    if (mirageShown == state->mirage) {
        return;
    }
    for (i = 0; i < 2; i++) {
        if (mirageThing[i] >= 0) {
            EvThingKill(mirageThing[i]);
            mirageThing[i] = -1;
        }
    }
    mirageShown = state->mirage;
    if (state->mirage) {
        const s32 place = BoardSpaceLinkFlagSearch(0, MirageSpace(), 0x04000000);
        s32 data, *mot;
        Vec pos, rot;
        BoardSpacePosGet(0, place, &pos);
        BoardSpaceRotGet(0, place, &rot);
        StarHostDataGet(&data, &mot);
        mirageThing[0] = EvThingNew(DATA_MAKE_NUM(DATADIR_BOARD, 6), NULL, pos.x, pos.y, pos.z, rot.y, 0);
        BoardModelMotionStart(evThings[mirageThing[0]].mdl, 0, HU3D_MOTATTR_LOOP);
        evThings[mirageThing[0]].scale = evThings[mirageThing[0]].scaleTo = 0.86f;
        mirageThing[1] = EvThingNew(data, mot, pos.x, pos.y, pos.z, 0, 62);
        BoardSpaceTypeSet(0, MirageSpace(), 8);
    }
}

// Every time that the Star is somewhere else, there is also a second one, and nobody knows which one is real.
static void MirageCheck(BOOL tell)
{
    s32 other;

    if (!_CheckFlag(FLAG_ID_MAKE(1, 1)) || state->star == GWSystem.star_pos + 1) {
        return;
    }
    if (state->mirage && state->mirage != GWSystem.star_pos + 1) { // the last one is still there
        BoardSpaceTypeSet(0, MirageSpace(), 1);
    }
    do {
        other = BoardRandMod(8);
    } while (other == GWSystem.star_pos);
    if (BoardRandMod(2)) { // then the one that everybody saw is not the real one
        const s32 seen = GWSystem.star_pos;
        BoardSpaceStarSetIndex(other);
        BoardSpaceTypeSet(0, BoardSpaceStarGet(seen), 1);
        state->mirage = seen + 1;
        state->star = other + 1;
        MirageShow();
        other = GWSystem.star_pos;
    }
    else {
        state->mirage = other + 1;
        state->star = GWSystem.star_pos + 1;
        MirageShow();
    }
    if (tell) {
        const s32 player = GWSystem.player_curr;
        BoardRollDispSet(0);
        BoardPlayerIdleSet(player);
        HuAudFXPlay(842);
        BoardCameraViewSet(2);
        EvLookAtSpace(BoardSpaceStarGet(other), 0);
        EvSay(PORTRAIT_NONE, "Look, here is a second {Star}! One of the two\nis only a {mirage}, but which one?");
        EvTalkEnd(player);
    }
}

static void MirageMeet(s32 player)
{
    const s32 space = MirageSpace();
    s32 i;

    BoardRollDispSet(0);
    BoardPlayerIdleSet(player);
    BoardCameraViewSet(3);
    HuPrcSleep(20);
    HuAudFXPlay(841);
    for (i = 0; i < 2; i++) {
        evThings[mirageThing[i]].scaleTo = 0.01f;
    }
    HuPrcSleep(40);
    BoardSpaceTypeSet(0, space, 1);
    state->mirage = 0;
    MirageShow();
    EvSay(PORTRAIT_NONE, "Oh no! This {Star} was only a {mirage}.\nIt vanished into thin air!");
    EvTalkEnd(player);
}

// ---- Woody Woods
static const u8 forkAt[3][3] = { { 139, 13, 11 }, { 116, 78, 80 }, { 143, 27, 26 } }; // where, and what is on the left and on the right
static const u8 signAt[3] = { 131, 129, 130 }, holeAt[3] = { 121, 122, 123 };
static const u8 giftAt[] = { 63, 73, 74 }, theftAt[] = { 31, 33, 34 };
static s32 signThing[3];

static void SignsTurn(s32 shown) // Monty Mole does it. shown: the sign that everybody looks at
{
    Vec pos;
    s32 mole, i;

    EvPlaceGet(holeAt[shown], &pos);
    pos.y -= 260.0f;
    mole = EvPropNew(LEGACY_PROP3_MOLE, &pos, 0, 0);
    evThings[mole].to.y += 270.0f;
    EvLookAt(mole, 0);
    HuAudFXPlay(842);
    state->signs ^= 7;
    for (i = 0; i < 3; i++) {
        evThings[signThing[i]].rotTo = state->signs >> i & 1 ? 180.0f : 0;
    }
    HuPrcSleep(30);
    HuAudFXPlay(829);
    HuPrcSleep(20);
    evThings[mole].to.y -= 270.0f;
    HuPrcSleep(25);
    EvThingKill(mole);
    EvLinksApplyAll();
}

static void MoleMeet(s32 player)
{
    BOOL pay = FALSE;

    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_NONE, "I'm {Monty Mole}. For {5 Coins} I could turn\nall my signs around, but you're broke!");
    }
    else {
        pay = EvAsk(PORTRAIT_NONE, BoardPlayerCoinsGet(player) >= 15 && BoardRandMod(4) == 0, "I'm {Monty Mole}, and all the signs are mine.\nShall I turn them around for {5 Coins}?");
        if (!pay) {
            EvSay(PORTRAIT_NONE, "No? Well, everything in its time.");
        }
    }
    if (pay) {
        EvCoinsChange(player, -5);
        SignsTurn(1);
        EvSay(PORTRAIT_NONE, "Done! All of the {signs} point the other way.");
    }
    EvTalkEnd(player);
}

static void FruitDrop(s32 player, BOOL evil)
{
    static const u8 leafAt[2][2] = { { 133, 132 }, { 134, 135 } }, underAt[2] = { 137, 138 };
    static const char *const text[2] = { "Oh, hello, #! I'm {Woody}, and here is\nsome fruit for you.",
        "Well, well, #. Did I ask you to come?\nThen I have some fruit for you. Heh heh!" };
    static const char *const ask[2] = { "Which one do you want to catch?\n|The one with 5 Coins\n|The one with another roll", "Which one do you want to catch?\n|The one that costs 5 Coins\n|The one with a roll backward" };
    const s32 coins = BoardPlayerCoinsGet(player), space = GWPlayer[player].space_curr;
    s32 fruit[2], middle, pick, i;
    Vec under, pos;

    EvPlaceGet(underAt[evil], &under);
    EvHop(player, &under, 60.0f, 30);
    BoardPlayerRotSet(player, 0, 180.0f, 0);
    EvSay(PORTRAIT_NONE, text[evil]);
    HuAudFXPlay(842);
    for (i = 0; i < 2; i++) {
        PlaceRaised(leafAt[evil][i], 100.0f, &pos);
        pos.x = under.x + (pos.x - under.x) * 0.62f; // where everybody can see it
        pos.z += 680.0f;
        fruit[i] = EvPropNew((evil ? LEGACY_PROP3_FRUIT_LOSS : LEGACY_PROP3_FRUIT_COINS) + i, &pos, 0, 0);
        evThings[fruit[i]].scale = 0.05f;
        evThings[fruit[i]].bob = 8;
    }
    pos = under; // so that they aren't behind the players' coins
    pos.y += 170.0f;
    middle = EvPropNew(LEGACY_PROP3_ARROW, &pos, 0, 0);
    EvThingShow(middle, FALSE);
    EvLookAt(middle, 20);
    HuPrcSleep(30);
    pick = EvChoose(PORTRAIT_NONE, evil ? coins < 5 || BoardRandMod(2) == 0 ? 0 : 1 : coins < 20 || BoardRandMod(2) == 0 ? 0 : 1, ask[evil]);
    BoardPlayerRotSet(player, 0, 0, 0);
    EvPlaceGet(leafAt[evil][pick], &pos);
    under.x = under.x * 0.4f + pos.x * 0.6f;
    EvHop(player, &under, 40.0f, 24);
    BoardPlayerRotSet(player, 0, 0, 0);
    evThings[fruit[pick]].to.x = under.x;
    evThings[fruit[pick]].to.y = under.y + 190.0f;
    evThings[fruit[pick]].to.z = under.z;
    evThings[fruit[!pick]].scaleTo = 0.01f;
    HuPrcSleep(28);
    HuAudFXPlay(829);
    EvThingKill(fruit[0]);
    EvThingKill(fruit[1]);
    EvLookAtPlayer(player);
    EvThingKill(middle);
    BoardPlayerMotionStart(player, evil ? 6 : 4, HU3D_MOTATTR_NONE);
    BoardPlayerMotionEndWait(player);
    BoardSpacePosGet(0, space, &pos);
    EvHop(player, &pos, 60.0f, 30);
    BoardPlayerRotSet(player, 0, 0, 0);
    EvPlaceOn(player, space);
    BoardPlayerIdleSet(player);
    if (pick == 0) {
        EvCoinsChange(player, evil ? -5 : 5);
    }
    else {
        EvSay(PORTRAIT_NONE, evil ? "This fruit makes # {roll again},\nbut only to walk {backward}!" : "This fruit lets # {roll again}!");
        boardRollAgain = evil ? 2 : 1;
    }
}

// ---- Creepy Cavern
static const u8 railAt[2][17] = { { 26, 149, 29, 150, 30, 31, 32, 77, 81, 87, 86, 85, 84, 126, 125, 53 }, { 16, 37, 111, 38, 112, 39, 40, 41, 5, 75, 96, 95, 94, 132, 130, 65, 64 } };
static const u8 railNum[2] = { 16, 17 };
static const u8 tunnelAt[2][2] = { { 146, 145 }, { 144, 143 } }; // on the right and on the left
static const u8 railGoal[2][2] = { { 54, 27 }, { 67, 17 } }; // where people end up when it comes from the right, from the left
static const u8 stationAt[2][2] = { { 150, 126 }, { 112, 132 } }, boardAt[2][2] = { { 151, 127 }, { 113, 133 } };
static s32 driverThing[2];
static s32 kingThing;

static void KingStand(void)
{
    EvPlaceGet(98, &evThings[kingThing].to);
    evThings[kingThing].to.x += state->king ? -440.0f : 440.0f;
    evThings[kingThing].to.y += 6.0f;
    evThings[kingThing].to.z += 300.0f;
}

static void KingTurn(void)
{
    state->king = !state->king;
    HuAudFXPlay(829);
    BoardCameraQuakeSet(40, 40.0f);
    KingStand();
    HuPrcSleep(45);
}

static void KingMeet(s32 player)
{
    static const s16 want[2][3] = { { BOARD_ITEM_MINI_MUSHROOM, BOARD_ITEM_MEGA_MUSHROOM, BOARD_ITEM_SPARKY_STICKER }, { DX_ITEM_SKELETON_KEY, DX_ITEM_MUSHROOM, DX_ITEM_POISON_MUSHROOM } };
    static const char *const name[2][3] = { { "Mini Mushroom", "Mega Mushroom", "Sparky Sticker" }, { "Skeleton Key", "Mushroom", "Poison Mushroom" } };
    const s32 at = EvSpace(state->king ? 124 : 142), other = EvSpace(state->king ? 89 : 34), guarded = EvSpace(state->king ? 138 : 141);
    const s32 dx = BoardDXCheck() ? 1 : 0;
    s32 kind = BoardRandMod(3), have, i;
    BOOL pay = FALSE;

    for (i = 0; i < 2 && BoardPlayerItemFind(player, want[dx][kind]) < 0; i++) { // rather one that he can get
        kind = (kind + 1) % 3;
    }
    if ((have = BoardPlayerItemFind(player, want[dx][kind])) < 0) {
        kind = BoardRandMod(3);
    }
    EvTalkStart(player);
    if (have < 0) {
        EvSay(PORTRAIT_NONE, "Excuse me if I don't get up. I'm the {Whomp King}.\nFor a {%s} I would make room.", name[dx][kind]);
    }
    else {
        pay = EvAsk(PORTRAIT_NONE, EvStarStepsGet(guarded) + 5 < EvStarStepsGet(other), "Excuse me if I don't get up. I'm the {Whomp King}.\nWill you give me a {%s} to make room?", name[dx][kind]);
    }
    if (pay) {
        BoardPlayerItemRemove(player, have);
        EvSay(PORTRAIT_NONE, "Thank you! I keep my word.\nAfter all, I'm a king.");
        KingTurn();
    }
    else {
        EvWayForce(at, other);
    }
    EvTalkEnd(player);
}

// The cart goes to the other end. rider: who wants to go along, or -1. TRUE if he did.
static BOOL CartRun(s32 rail, s32 rider)
{
    const s32 side = state->cart[rail];
    const u8 who = EvPlayersOn(railAt[rail], railNum[rail]) & ~(rider >= 0 ? 1 << rider : 0);
    const f32 speed = 36.0f;
    BOOL on = FALSE, tried = FALSE, away = FALSE;
    f32 at, meet = 0, end = 0;
    s32 cart, p, time = 0, jump = -1;
    Vec pos, wait, goal;

    evWayNum = 0;
    EvWayAdd(&tunnelAt[rail][side], 1);
    EvWayAdd(&tunnelAt[rail][!side], 1);
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            ChaseAdd(p, railGoal[rail][side]);
        }
    }
    EvWayPos(-300.0f, &pos);
    cart = EvPropNew(LEGACY_PROP3_CART, &pos, EvWayTurn(0), 120);
    if (rider >= 0) {
        BoardPlayerPosGet(rider, &wait);
        meet = EvWayNear(&wait);
        BoardSpacePosGet(0, EvSpace(railGoal[rail][side]), &goal);
        end = EvWayNear(&goal);
        wait.z -= 190.0f;
        EvHop(rider, &wait, 60.0f, 24);
        BoardPlayerRotSet(rider, 0, EvWayTurn(0) + 180.0f, 0);
    }
    EvLookAt(cart, 0);
    HuAudFXPlay(841);
    for (at = -300.0f; at < EvWayLength() + 500.0f; at += speed, time++) {
        EvThingDrive(cart, at);
        ChaseStep(who, at, speed, 330.0f, FALSE);
        pos = evThings[cart].pos;
        pos.y += 170.0f + 8.0f * fabsf(sind(time * 40.0f));
        EvWayPos(at + 120.0f, &evThings[driverThing[rail]].to);
        evThings[driverThing[rail]].to.y = pos.y - 40.0f;
        evThings[driverThing[rail]].pos = evThings[driverThing[rail]].to;
        evThings[driverThing[rail]].rot = evThings[driverThing[rail]].rotTo = EvWayTurn(at);
        if (rider >= 0 && !away) {
            if (on) {
                Vec seat;
                EvWayPos(at - 40.0f, &seat);
                seat.y += 110.0f;
                if (jump < 14) { // still in the air
                    const f32 t = ++jump / 14.0f;
                    seat.x = wait.x + (seat.x - wait.x) * t;
                    seat.y = wait.y + (seat.y - wait.y) * t + 4 * 150.0f * t * (1 - t);
                    seat.z = wait.z + (seat.z - wait.z) * t;
                }
                BoardPlayerPosSetV(rider, &seat);
                BoardPlayerRotSet(rider, 0, EvWayTurn(at), 0);
                if (at >= end) {
                    away = TRUE;
                    BoardCameraMotionWait();
                    BoardCameraTargetPlayerSet(rider);
                    EvThingKill(cart);
                    EvThingShow(driverThing[rail], FALSE);
                    EvHopAll(1 << rider, EvSpace(railGoal[rail][side]), 300.0f, 34);
                    break;
                }
            }
            else if (jump >= 0) { // it was the wrong moment
                const f32 t = ++jump / 24.0f;
                Vec up = wait;
                up.y += 4 * 200.0f * t * (1 - t);
                BoardPlayerPosSetV(rider, &up);
                if (jump >= 24) {
                    jump = -1;
                    BoardPlayerPosSetV(rider, &wait);
                }
            }
            else {
                BOOL go = ButtonGet(rider);
                if (GWPlayer[rider].com && !tried && at + 10 * speed >= meet) {
                    tried = TRUE;
                    go = SkillCheck(rider);
                }
                if (go) {
                    HuAudFXPlay(842);
                    BoardPlayerMotionStart(rider, 4, HU3D_MOTATTR_NONE);
                    jump = 0;
                    on = fabsf(at + 10 * speed - meet) < 230.0f;
                }
            }
        }
        if (time % 26 == 0) {
            HuAudFXPlay(829);
            BoardCameraQuakeSet(12, 12.0f);
        }
        HuPrcVSleep();
    }
    while (away && ChaseStep(who, at, speed, 330.0f, FALSE)) { // it has driven on
        at += speed;
        HuPrcVSleep();
    }
    if (!away) {
        EvThingKill(cart);
    }
    BoardCameraQuakeReset();
    state->cart[rail] = !side;
    EvPlaceGet(boardAt[rail][!side], &pos);
    EvThingPut(driverThing[rail], &pos, 0);
    EvThingShow(driverThing[rail], TRUE);
    HuPrcSleep(20);
    return on;
}

static s32 CartMeet(s32 player, s32 rail)
{
    const s32 here = GWPlayer[player].space_curr;
    const s32 goal = EvSpace(railGoal[rail][state->cart[rail]]);
    BOOL pay = FALSE;

    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_NONE, "A ride on my {mine cart} is {5 Coins}.\nToo bad that you don't have them!");
    }
    else {
        pay = EvAsk(PORTRAIT_NONE, EvStarStepsGet(goal) + 5 < EvStarStepsGet(here) && BoardPlayerCoinsGet(player) >= 10, "Do you want a ride on my {mine cart} to the\nother end for {5 Coins}?");
        if (!pay) {
            EvSay(PORTRAIT_NONE, "No? Well, then you have to walk.");
        }
    }
    if (pay) {
        EvCoinsChange(player, -5);
        EvSay(PORTRAIT_NONE, "Here it comes!");
        ActionSay(1 << player, "Press {A} to jump\nonto the cart when it goes by!");
        if (CartRun(rail, player)) {
            EvTalkEnd(player);
            return 1;
        }
        EvPlaceOn(player, here);
        BoardPlayerRotSet(player, 0, 0, 0);
        BoardPlayerIdleSet(player);
        EvLookAtPlayer(player);
        EvSay(PORTRAIT_NONE, "You missed the {mine cart}. Be a bit quicker\nnext time!");
    }
    EvTalkEnd(player);
    return 0;
}

// ---- Waluigi's Island
static const u8 fuseAt[] = { 1, 4, 6, 8, 55, 77 };
static const u8 blastAt[] = { 3, 4, 5, 6, 7, 8, 9, 10, 55, 66, 77, 88, 1, 119 };
static const u8 isleAt[] = { 32, 35, 36, 37, 38, 39, 40, 41, 42, 43, 45, 46, 47, 48, 49, 50, 51 };
static const u8 isleKind[] = { 1, 1, 2, 2, 4, 4, 3, 5, 7, 7 }; // Blue, Red, Mushroom, Bowser, Battle and Fortune Spaces
static const u8 bridgeWay[2][2] = { { 116, 117 }, { 151, 112 } }; // closed if the bridge is up
static const u8 hingeAt[2][2] = { { 117, 115 }, { 112, 113 } };
static const u8 pipeWay[3][2] = { { 118, 120 }, { 132, 133 }, { 134, 135 } }; // from where into which pipe
static const u8 gearAt[4] = { 110, 111, 152, 109 }; // up, right, down, left
static s32 bridgeThing[2];
static f32 bridgeTilt[2];
static s32 gearThing;
static s32 fuseThing; // nobody sees it: only for the camera
static f32 blast, hole; // how large they are
static Vec holePos;

static void PipeExit(s32 player) // out of the green one near the start
{
    Vec pos, up;
    s32 i;

    EvLookAtSpace(EvSpace(138), 0);
    EvPlaceGet(139, &pos);
    EvPlayerShow(player, TRUE);
    HuAudFXPlay(842);
    BoardPlayerMotionStart(player, 4, HU3D_MOTATTR_NONE);
    for (i = 1; i <= 24; i++) {
        up = pos;
        up.y += -120.0f + i * 14.0f;
        BoardPlayerPosSetV(player, &up);
        BoardPlayerRotSet(player, 0, i * 30.0f, 0);
        HuPrcVSleep();
    }
    EvHopAll(1 << player, EvSpace(138), 160.0f, 24);
}

static s32 PipeEnter(s32 player, s32 pipe)
{
    Vec pos, down;
    s32 i;

    BoardRollDispSet(0);
    EvPlaceGet(pipe, &pos);
    pos.y += 190.0f;
    HuAudFXPlay(842);
    BoardPlayerMotionStart(player, 4, HU3D_MOTATTR_NONE);
    EvHop(player, &pos, 260.0f, 32);
    for (i = 1; i <= 24; i++) {
        down = pos;
        down.y -= i * 13.0f;
        BoardPlayerPosSetV(player, &down);
        BoardPlayerRotSet(player, 0, i * 30.0f, 0);
        HuPrcVSleep();
    }
    EvPlayerShow(player, FALSE);
    PipeExit(player);
    EvTalkEnd(player);
    return 1;
}

static s32 TrapMeet(s32 player) // there is one on one of the two ways, never where somebody knows it
{
    Vec pos, down;
    s32 i;

    if (BoardRandMod(2)) {
        return 0;
    }
    EvTalkStart(player);
    BoardPlayerPosGet(player, &pos);
    holePos = pos;
    HuAudFXPlay(837);
    omVibrate(player, 12, 4, 2);
    BoardPlayerMotionStart(player, 4, HU3D_MOTATTR_NONE);
    for (i = 1; i <= 50; i++) {
        hole = i < 12 ? i / 12.0f : 1;
        down = pos;
        down.y -= i < 20 ? 0 : (i - 20) * (i - 20) * 0.6f;
        BoardPlayerPosSetV(player, &down);
        BoardPlayerRotSet(player, 0, i * 18.0f, 0);
        HuPrcVSleep();
    }
    EvPlayerShow(player, FALSE);
    EvSay(PORTRAIT_NONE, "It's a {trap}! Waluigi has dug a hole here,\nand a pipe leads out of it.");
    hole = 0;
    PipeExit(player);
    EvTalkEnd(player);
    return 1;
}

static s32 GearMeet(s32 player) // it shows four ways, one after the other
{
    static const f32 turn[4] = { 180.0f, 90.0f, 0, -90.0f };
    const s32 pace = 7 + BoardRandMod(9), limit = 200, start = BoardRandMod(4);
    s32 want = BoardRandMod(4), stop = -1, time, now = 0, i;
    Vec pos;

    EvTalkStart(player);
    BoardCameraViewSet(2);
    ActionSay(1 << player, "Press {A} to stop the arrow\non the way that you want to go!");
    if (GWPlayer[player].com && SkillCheck(player)) {
        want = 0;
        for (i = 1; i < 4; i++) {
            if (i != 2 && EvStarStepsGet(EvSpace(gearAt[i])) < EvStarStepsGet(EvSpace(gearAt[want]))) {
                want = i;
            }
        }
    }
    EvThingShow(gearThing, TRUE);
    for (time = 0; time < limit && stop < 0; time++) {
        const s32 at = (start + time / pace) & 3;
        if (at != now || time == 0) {
            HuAudFXPlay(0);
            now = at;
            EvPlaceGet(gearAt[now], &pos);
            pos.y += 8.0f;
            EvThingPut(gearThing, &pos, turn[now]);
        }
        if (ButtonGet(player) || (GWPlayer[player].com && time > 50 && now == want && time % pace == pace / 2)) {
            stop = now;
        }
        HuPrcVSleep();
    }
    HuAudFXPlay(829);
    HuPrcSleep(30);
    EvThingShow(gearThing, FALSE);
    if (stop < 0 || stop == 2) {
        EvSay(PORTRAIT_NONE, stop < 0 ? "Too slow! Then # has to stay\non the island with the {dynamite}." : "The wrong way! # has to stay\non the island with the {dynamite}.");
        EvHopAll(1 << player, EvSpace(119), 200.0f, 30);
        EvWayForce(EvSpace(119), EvSpace(3));
        EvTalkEnd(player);
        return 1;
    }
    EvWayForce(EvSpace(153), EvSpace(gearAt[stop]));
    EvTalkEnd(player);
    return 0;
}

static void FuseBurn(void)
{
    const u8 who = EvPlayersOn(blastAt, ARRAY_COUNT(blastAt));
    s32 i, p;

    EvLookAt(fuseThing, 0);
    state->count--;
    HuAudFXPlay(829);
    HuPrcSleep(30);
    if (state->count > 0) {
        EvSay(PORTRAIT_NONE, "The {countdown} is at {%d}! At 0 the dynamite\nblows up, so watch out on this island.", state->count);
        return;
    }
    EvSay(PORTRAIT_NONE, "The {countdown} is at {0}! Take cover!");
    for (i = 1; i <= 70; i++) {
        blast = i / 70.0f;
        if (i % 14 == 1) {
            HuAudFXPlay(829);
            BoardCameraQuakeSet(40, 70.0f);
        }
        for (p = 0; p < 4; p++) {
            if (who >> p & 1) { // everybody is thrown up a bit
                Vec pos;
                BoardSpacePosGet(0, GWPlayer[p].space_curr, &pos);
                pos.x += p & 1 ? 45.0f : -45.0f;
                pos.y += 500.0f * sind(i * 180.0f / 70.0f);
                BoardPlayerPosSetV(p, &pos);
                BoardPlayerRotSet(p, 0, i * 25.0f, 0);
            }
        }
        HuPrcVSleep();
    }
    blast = 0;
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            BoardPlayerRotSet(p, 0, 0, 0);
            EvPlaceOn(p, GWPlayer[p].space_curr);
            BoardPlayerMotionStart(p, 6, HU3D_MOTATTR_NONE);
            omVibrate(p, 12, 4, 2);
        }
    }
    HuPrcSleep(50);
    BoardCameraQuakeReset();
    EvSay(PORTRAIT_NONE, "Boom! Everybody on the island loses\n{all Coins}!");
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            EvLookAtPlayer(p);
            EvCoinsChange(p, -BoardPlayerCoinsGet(p));
            BoardPlayerIdleSet(p);
        }
    }
    state->count = 5;
}

static void BridgeTurn(void)
{
    const s32 up = !state->bridge ? 0 : 1; // the one that is down now

    EvLookAt(bridgeThing[!up], 0);
    HuAudFXPlay(841);
    state->bridge = !state->bridge;
    HuPrcSleep(50);
    HuAudFXPlay(829);
    BoardCameraQuakeSet(12, 16.0f);
    EvSay(PORTRAIT_NONE, "This {bridge} is down now, and the other one\nto the small island is up.");
    EvLinksApplyAll();
}

static void IsleShow(void)
{
    s32 i;

    for (i = 0; i < ARRAY_COUNT(isleAt); i++) {
        const s32 space = EvSpace(isleAt[i]);
        if (BoardSpaceTypeGet(0, space) != 8) { // the Star stays
            BoardSpaceTypeSet(0, space, isleKind[state->isle % ARRAY_COUNT(isleKind)]);
        }
    }
}

// ---- All boards
// ---- Skeleton Key gates, two on every board. Whether somebody may take the way is decided at the fork before it, like
// everywhere in this game (the space after the fork has the flag of a gate). Here they only open and close.
static const u8 gateAt[6][2][3] = { // the place before it, its own, and the one after it
    { { 123, 109, 76 }, { 121, 147, 63 } },
    { { 133, 106, 134 }, { 135, 107, 136 } },
    { { 116, 125, 117 }, { 140, 126, 141 } },
    { { 112, 111, 136 }, { 105, 106, 107 } },
    { { 115, 117, 116 }, { 135, 137, 136 } },
    { { 131, 136, 137 }, { 150, 141, 130 } },
};
#define GATE_HINGE (175.0f * 212.0f / 400.0f) // from its middle
static s32 gateDoor[2][2];
static f32 gateRot[2];
static BOOL gateOpen[2];

static void GatesCreate(void)
{
    s32 i, k;

    for (i = 0; i < 2; i++) {
        const u8 *at = gateAt[board - BOARD_CHILLY][i];
        const LegacyProp prop = LEGACY_PROP3_GATE + 3 * (board - BOARD_CHILLY);
        Vec pos, from, to;

        EvPlaceGet(at[0], &from);
        EvPlaceGet(at[1], &pos);
        EvPlaceGet(at[2], &to);
        gateRot[i] = EvDirection(&from, &to);
        gateOpen[i] = FALSE;
        EvPropNew(prop, &pos, gateRot[i], 0);
        for (k = 0; k < 2; k++) {
            const f32 side = k ? GATE_HINGE : -GATE_HINGE;
            Vec hinge = pos;
            hinge.x += side * cosd(gateRot[i]);
            hinge.z -= side * sind(gateRot[i]);
            gateDoor[i][k] = EvPropNew(prop + 1 + k, &hinge, gateRot[i], 0);
        }
    }
}

static void GatesWalk(s32 original) // somebody comes to one of its two sides
{
    s32 i;

    for (i = 0; i < 2; i++) {
        const u8 *at = gateAt[board - BOARD_CHILLY][i];
        const f32 side = original == at[0] ? 1 : original == at[2] ? -1 : 0;

        if (side == 0) {
            continue;
        }
        gateOpen[i] = !gateOpen[i];
        evThings[gateDoor[i][0]].rotTo = gateRot[i] - (gateOpen[i] ? 100.0f * side : 0);
        evThings[gateDoor[i][1]].rotTo = gateRot[i] + (gateOpen[i] ? 100.0f * side : 0);
        HuAudFXPlay(gateOpen[i] ? 842 : 829);
    }
}

static void TurnBegin(void) // before the first player's turn. The screen is still dark.
{
    if (state->turn == GWSystem.turn) {
        return;
    }
    state->turn = GWSystem.turn;
    if (board == BOARD_WALUIGI) {
        const s32 old = isleKind[state->isle % ARRAY_COUNT(isleKind)];
        do {
            state->isle = BoardRandMod(ARRAY_COUNT(isleKind));
        } while (isleKind[state->isle] == old);
        IsleShow();
    }
    if (board == BOARD_WOODY && GWSystem.turn >= 2) {
        WipeColorSet(0, 0, 0);
        GWSystem.player_curr = 0;
        BoardCameraViewSet(2);
        BoardCameraTargetSpaceSet(EvSpace(116));
        WipeCreate(WIPE_MODE_IN, WIPE_TYPE_NORMAL, 21);
        SignsTurn(1);
        WipeCreate(WIPE_MODE_OUT, WIPE_TYPE_NORMAL, 21);
        while (WipeStatGet()) {
            HuPrcVSleep();
        }
        BoardCameraTargetPlayerSet(0);
        BoardCameraMotionWait();
    }
}

BOOL Events3WayOpen(s32 from, s32 to)
{
    s32 i;

    if (board == BOARD_WOODY) {
        for (i = 0; i < 3; i++) {
            if (from == EvSpace(forkAt[i][0])) {
                return to == EvSpace(forkAt[i][1 + (state->signs >> i & 1)]);
            }
        }
    }
    if (board == BOARD_WALUIGI) {
        for (i = 0; i < 2; i++) {
            if (from == EvSpace(bridgeWay[i][0]) && to == EvSpace(bridgeWay[i][1])) {
                return state->bridge == i;
            }
        }
    }
    return TRUE;
}

s32 Events3Walk(s32 player, s32 original, BOOL big)
{
    s32 i, k;

    GatesWalk(original);
    switch (board) {
        case BOARD_CHILLY:
            if (!big && original == 143) {
                return SnowmanMeet(player);
            }
            if (EvFind(edgeAt, 3, 1, original) >= 0) {
                IceSlip(player);
            }
            break;
        case BOARD_BLOOBER:
            if (!big && (original == 12 || original == 42) && GWPlayer[player].space_prev == EvSpace(125)) {
                return TorpedoMeet(player, original);
            }
            break;
        case BOARD_SPINY:
            if (GWPlayer[player].space_curr == MirageSpace() && state->star == GWSystem.star_pos + 1) {
                MirageMeet(player);
                break;
            }
            MirageCheck(TRUE);
            if (original == 114) {
                if (big) {
                    EvWayForce(EvSpace(114), EvSpace(75));
                    break;
                }
                return CactusMeet(player);
            }
            break;
        case BOARD_WOODY:
            if (!big && (original == 104 || original == 115)) {
                MoleMeet(player);
            }
            break;
        case BOARD_CAVERN:
            if (!big && original == (state->king ? 124 : 142)) {
                KingMeet(player);
            }
            for (i = 0; i < 2; i++) {
                if (!big && original == stationAt[i][state->cart[i]]) {
                    return CartMeet(player, i);
                }
            }
            break;
        case BOARD_WALUIGI:
            if (original == 153) {
                return GearMeet(player);
            }
            if (original == 124 || original == 125) {
                return TrapMeet(player);
            }
            for (k = 0; k < 3; k++) {
                if (original == pipeWay[k][0]) {
                    return PipeEnter(player, pipeWay[k][1]);
                }
            }
            break;
    }
    return 0;
}

BOOL Events3Land(s32 player, s32 original)
{
    s32 i;

    switch (board) {
        case BOARD_CHILLY:
            SnowballRoll();
            return TRUE;
        case BOARD_BLOOBER:
            for (i = 0; i < ARRAY_COUNT(babyAt); i++) {
                if (babyAt[i][0] == original) {
                    BabyCall(player, babyAt[i][1]);
                    return TRUE;
                }
            }
            if (EvFind(fishAt, ARRAY_COUNT(fishAt), 1, original) >= 0) {
                FishBreathe(player);
                return TRUE;
            }
            break;
        case BOARD_SPINY:
            for (i = 0; i < 2; i++) {
                if (EvFind(pitAt[i], pitNum[i], 1, original) >= 0) {
                    PitSink(i);
                    return TRUE;
                }
            }
            break;
        case BOARD_WOODY:
            if (EvFind(giftAt, 3, 1, original) >= 0 || EvFind(theftAt, 3, 1, original) >= 0) {
                FruitDrop(player, original < 60);
                return TRUE;
            }
            EvSay(PORTRAIT_NONE, "Look out, {Monty Mole} is coming!");
            SignsTurn(original == 12 ? 0 : original == 59 ? 2 : 1);
            EvSay(PORTRAIT_NONE, "He has turned all of the {signs} around!");
            return TRUE;
        case BOARD_CAVERN:
            if (original == 2 || original == 76) {
                EvLookAt(kingThing, 0);
                KingTurn();
                EvSay(PORTRAIT_NONE, "The {Whomp King} has turned over in his sleep.\nNow he lies on the other way.");
                BoardCameraQuakeReset();
                return TRUE;
            }
            for (i = 0; i < 2; i++) {
                if (EvFind(railAt[i], railNum[i], 1, original) >= 0) {
                    EvSay(PORTRAIT_NONE, "The rails are shaking! Here comes\na {mine cart}!");
                    CartRun(i, -1);
                    return TRUE;
                }
            }
            break;
        case BOARD_WALUIGI:
            if (EvFind(fuseAt, ARRAY_COUNT(fuseAt), 1, original) >= 0) {
                FuseBurn();
                return TRUE;
            }
            BridgeTurn();
            return TRUE;
    }
    return FALSE;
}

void Events3Create(s32 legacy)
{
    Vec pos;
    s32 i;

    board = legacy;
    state = (EventState *)GWSystem.board_data;
    crack = breath = blast = hole = 0;
    if (!state->ready) {
        state->ready = TRUE;
        state->trap = BoardRandMod(4);
        state->signs = BoardRandMod(8);
        state->king = BoardRandMod(2);
        state->cart[0] = BoardRandMod(2);
        state->cart[1] = BoardRandMod(2);
        state->count = 5;
        state->bridge = BoardRandMod(2);
        if (getenv("PARTYBOARD_DX_TEST_EVENT")) { // which byte of the state, and what is in it
            s32 at = 0, value = 0;
            sscanf(getenv("PARTYBOARD_DX_TEST_EVENT"), "%d,%d", &at, &value);
            ((u8 *)state)[at & 15] = value;
        }
    }
    switch (board) {
        case BOARD_CHILLY:
            for (i = 0; i < 2; i++) {
                PlaceRaised(129, 190.0f, &pos);
                faceThing[i] = EvPropNew(LEGACY_PROP3_FACE_ASLEEP + i, &pos, 0, 0);
            }
            FaceSet(FALSE);
            boardLandHook = IceLand;
            break;
        case BOARD_BLOOBER:
            PlaceRaised(129, 260.0f, &pos);
            arrowThing = EvPropNew(LEGACY_PROP3_FISH_ARROW, &pos, 0, 0);
            break;
        case BOARD_SPINY:
            mirageThing[0] = mirageThing[1] = -1;
            mirageShown = 0;
            for (i = 0; i < 2; i++) {
                EvPlaceGet(pitMiddle[i], &pos);
                pos.y += 3.0f;
                pitThing[i] = EvPropNew(LEGACY_PROP3_PIT_DAY + i, &pos, 0, 0);
                EvThingShow(pitThing[i], FALSE);
                EvPlaceGet(cactusAt[i], &pos);
                EvPropNew(LEGACY_PROP3_CACTUS + i, &pos, 0, 70);
            }
            MirageShow();
            break;
        case BOARD_WOODY:
            for (i = 0; i < 3; i++) {
                EvPlaceGet(signAt[i], &pos);
                signThing[i] = EvPropNew(LEGACY_PROP3_SIGN, &pos, state->signs >> i & 1 ? 180.0f : 0, 50);
            }
            break;
        case BOARD_CAVERN:
            for (i = 0; i < 2; i++) {
                EvPlaceGet(boardAt[i][state->cart[i]], &pos);
                driverThing[i] = EvPropNew(LEGACY_PROP3_THWOMP, &pos, 0, 100);
            }
            EvPlaceGet(98, &pos);
            kingThing = EvPropNew(LEGACY_PROP3_KING, &pos, 0, 0);
            KingStand();
            evThings[kingThing].pos = evThings[kingThing].to;
            break;
        case BOARD_WALUIGI:
            for (i = 0; i < 3; i++) {
                EvPlaceGet(pipeWay[i][1], &pos);
                EvPropNew(LEGACY_PROP3_PIPE_RED, &pos, 0, 120);
            }
            EvPlaceGet(139, &pos);
            EvPropNew(LEGACY_PROP3_PIPE_GREEN, &pos, 0, 120);
            for (i = 0; i < 2; i++) {
                Vec to;
                EvPlaceGet(hingeAt[i][0], &pos);
                EvPlaceGet(hingeAt[i][1], &to);
                bridgeThing[i] = EvPropNew(LEGACY_PROP3_BRIDGE, &pos, EvDirection(&pos, &to), 0);
                bridgeTilt[i] = state->bridge == i ? 90.0f : 0;
            }
            EvPlaceGet(gearAt[0], &pos);
            gearThing = EvPropNew(LEGACY_PROP3_ARROW, &pos, 180.0f, 0);
            EvThingShow(gearThing, FALSE);
            EvPlaceGet(148, &pos);
            fuseThing = EvPropNew(LEGACY_PROP3_ARROW, &pos, 0, 0);
            EvThingShow(fuseThing, FALSE);
            IsleShow();
            break;
    }
    GatesCreate();
    EvLinksApplyAll();
    boardTurnFunc = TurnBegin;
}

void Events3Destroy(void)
{
    boardLandHook = NULL;
    if (board >= 0) {
        boardTurnFunc = NULL;
    }
    board = -1;
}

void Events3Update(void)
{
    s32 i;

    if (board == BOARD_CAVERN) { // on his back, with his feet to the front
        BoardModelRotSet(evThings[kingThing].mdl, -90.0f, 0, 0);
    }
    if (board == BOARD_WALUIGI) {
        for (i = 0; i < 2; i++) {
            bridgeTilt[i] += ((state->bridge == i ? 90.0f : 0) - bridgeTilt[i]) * 0.09f;
            BoardModelRotSet(evThings[bridgeThing[i]].mdl, bridgeTilt[i], evThings[bridgeThing[i]].rot, 0);
        }
    }
}

// ---- Drawing
static void Disc(const Vec *at, f32 y, f32 wide)
{
    s32 i;

    GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, 34);
    EvCorner(at->x, at->y + y, at->z);
    for (i = 0; i <= 32; i++) {
        EvCorner(at->x + wide * sind(i * 11.25f), at->y + y, at->z + wide * cosd(i * 11.25f));
    }
    GXEnd();
}

static void Line(f32 x0, f32 z0, f32 x1, f32 z1, f32 y, f32 wide)
{
    const f32 x = x1 - x0, z = z1 - z0, len = sqrtf(x * x + z * z) + 0.01f;
    const f32 sx = -z / len * wide * 0.5f, sz = x / len * wide * 0.5f;

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    EvCorner(x0 + sx, y, z0 + sz);
    EvCorner(x0 - sx, y, z0 - sz);
    EvCorner(x1 - sx, y, z1 - sz);
    EvCorner(x1 + sx, y, z1 + sz);
    GXEnd();
}

static void DrawCracks(void) // from the middle of the lake to its edge
{
    Vec at;
    s32 i, k, layer;

    EvPlaceGet(125, &at);
    for (layer = 0; layer < 2; layer++) {
        if (layer == 0) {
            EvColor(255, 255, 255, 220);
        }
        else {
            EvColor(24, 60, 110, 255);
        }
        for (i = 0; i < 9; i++) {
            const f32 parts = 5 * crack;
            f32 x = at.x, z = at.z;
            for (k = 0; k < 5 && k < parts; k++) {
                const f32 turn = i * 40.0f + 26.0f * sind(i * 97.0f + k * 131.0f), t = parts - k > 1 ? 1 : parts - k;
                const f32 x1 = x + 235.0f * t * sind(turn), z1 = z + 165.0f * t * cosd(turn);
                Line(x, z, x1, z1, at.y + 3.0f + layer, layer == 0 ? 26.0f - 3 * k : 13.0f - 2 * k);
                x = x1;
                z = z1;
            }
        }
    }
}

static void DrawBreath(void) // stripes of water that go into the mouth
{
    static s32 time;
    Vec first, last, mouth;
    s32 i;

    time++;
    EvPlaceGet(80, &first);
    EvPlaceGet(85, &last);
    EvPlaceGet(122, &mouth);
    for (i = 0; i < 26; i++) {
        const f32 side = (i * 0.381966f) - (s32)(i * 0.381966f), run = time * 0.02f + i * 0.137f;
        const f32 t = 1 - (run - (s32)run), b = t > 0.16f ? t - 0.16f : 0;
        const f32 x = first.x + (last.x - first.x) * side + 260.0f, z = first.z + (last.z - first.z) * side + 320.0f;
        EvColor(210, 240, 255, 150.0f * breath * (t < 0.2f ? t * 5 : t > 0.8f ? (1 - t) * 5 : 1));
        Line(mouth.x + (x - mouth.x) * t, mouth.z + (z - mouth.z) * t, mouth.x + (x - mouth.x) * b, mouth.z + (z - mouth.z) * b, mouth.y + 40.0f + 160.0f * (1 - t), 16.0f);
    }
}

static void DrawFuse(void) // how often it can still happen
{
    static const GXColor on = { 20, 8, 24, 255 }, off = { 0, 0, 0, 0 };
    static const f32 half[3] = { 158.0f, 146.0f, 116.0f };
    static const u8 color[3][3] = { { 40, 6, 18 }, { 124, 22, 46 }, { 196, 184, 250 } };
    Vec at;
    s32 i;

    EvPlaceGet(148, &at);
    for (i = 0; i < 3; i++) {
        const f32 h = half[i], y = at.y + 4.0f + i;
        EvColor(color[i][0], color[i][1], color[i][2], 255);
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        EvCorner(at.x - h, y, at.z - h);
        EvCorner(at.x + h, y, at.z - h);
        EvCorner(at.x + h, y, at.z + h);
        EvCorner(at.x - h, y, at.z + h);
        GXEnd();
    }
    at.y += 8.0f;
    EvFigureDraw(&at, state->count, on, off);
}

static void DrawBlast(void)
{
    static const u8 color[3][3] = { { 255, 70, 20 }, { 255, 170, 40 }, { 255, 255, 220 } };
    Vec at;
    s32 i;

    EvPlaceGet(148, &at);
    for (i = 0; i < 3; i++) {
        EvColor(color[i][0], color[i][1], color[i][2], 230.0f * (1 - blast));
        Disc(&at, 60.0f + 20.0f * i, (1500.0f - 420.0f * i) * sqrtf(blast));
    }
}

void Events3Draw(void)
{
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    if (board == BOARD_CHILLY && crack > 0) {
        DrawCracks();
    }
    if (board == BOARD_BLOOBER && breath > 0) {
        DrawBreath();
    }
    if (board == BOARD_WALUIGI) {
        DrawFuse();
        if (hole > 0) {
            EvColor(90, 60, 30, 255);
            Disc(&holePos, 5.0f, 150.0f * hole);
            EvColor(0, 0, 0, 255);
            Disc(&holePos, 6.0f, 130.0f * hole);
        }
        if (blast > 0) {
            GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_NOOP);
            DrawBlast();
            GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
        }
    }
}
