// The events of the boards of the first Mario Party: Whomps and Coin Stones, the Flower Lottery and the Piranha Plants,
// the Thwomps' tolls, cannons, doors, the tower with Toad or Bowser on it, the volcano, and the warps with Baby Bowser.
// They are written for this game's rules, with the prices and the places of the old ones. Spaces are given by their
// numbers in the old game.
#include "events.h"

#include "game/audio.h"
#include "game/board/audio.h"
#include "game/board/basic_space.h"
#include "game/board/com.h"
#include "game/board/dx.h"
#include "game/board/main.h"
#include "game/board/model.h"
#include "game/board/player.h"
#include "game/board/star.h"
#include "game/board/ui.h"
#include "game/board/window.h"
#include "game/flag.h"
#include "game/gamework_data.h"
#include "game/hu3d.h"
#include "game/objsub.h"
#include "game/process.h"
#include "port/mods.h"

#include "ext_math.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { BOARD_DK, BOARD_PEACH, BOARD_YOSHI, BOARD_WARIO, BOARD_LUIGI, BOARD_MARIO, BOARD_BOWSER, BOARD_ETERNAL };

#define PORTRAIT_NONE -1
#define PORTRAIT_TOAD 0
#define PORTRAIT_GOOMBA 4
#define PORTRAIT_BOWSER 5
#define PORTRAIT_BABY 6
#define LINK_PSEUDO 0x06000000 // links to a shop's or a host's place
#define PLANT_NUM 14

// Saved with the game
typedef struct {
    u8 ready;
    u8 whomp[3]; // which way each one guards
    u8 toll[2]; // of the Thwomps
    u8 back; // the cannons shoot the other way round
    u8 doors; // how often somebody has moved them
    u8 tower; // Bowser is on it
    u8 hot, hotPlayer; // the volcano: the turn and the player when it cools down
    u8 warp; // which way the warps lead
    u8 plant[PLANT_NUM]; // 0: none, or the player it belongs to, from 1 on
} EventState;

static EventState *state;
static s32 board = -1;

// ---- The ways between the spaces, which some events change
typedef struct {
    u16 link_cnt;
    u16 link[BOARD_SPACE_LINKMAX + 1];
} Links;
static Links base[BOARD_SPACE_MAX];
static s32 forced; // the space where a player has no choice

static s32 Space(s32 original)
{
    return partyboard_legacy_space(original);
}

static s32 WaysGet(s32 space, s16 *ways) // without the pseudo links
{
    const Links *l = &base[space - 1];
    s32 num = 0;
    s32 i;

    for (i = 0; i < l->link_cnt; i++) {
        if (!(BoardSpaceFlagGet(0, l->link[i]) & LINK_PSEUDO)) {
            ways[num++] = l->link[i];
        }
    }
    return num;
}

// Doors in Luigi's Engine Room: from, to, and which of the two kinds
typedef struct {
    u8 from, to, blue;
} Door;
static const Door doorTbl[] = {
    { 103, 9, 0 }, { 103, 15, 1 }, { 103, 49, 0 }, { 107, 99, 0 }, { 107, 19, 1 }, { 104, 30, 0 }, { 104, 108, 1 }, { 106, 45, 0 }, { 106, 44, 1 },
    { 111, 112, 0 }, { 111, 57, 1 },
};
#define DOOR_NUM ARRAY_COUNT(doorTbl)

static s32 DoorsGet(void) // which kind is closed: the red ones (0) or the blue ones (1)
{
    return (GWSystem.turn + state->doors) & 1;
}

static BOOL WayOpen(s32 from, s32 to)
{
    s32 i;

    if (board == BOARD_LUIGI) {
        for (i = 0; i < DOOR_NUM; i++) {
            if (Space(doorTbl[i].from) == from && Space(doorTbl[i].to) == to) {
                return doorTbl[i].blue != DoorsGet();
            }
        }
    }
    return TRUE;
}

// Where the warps of Eternal Star lead, in the three ways the old game has
static const u8 warpTbl[][4] = {
    { 68, 71, 67, 93 }, { 69, 93, 71, 72 }, { 73, 67, 97, 78 }, { 74, 76, 93, 67 }, { 98, 97, 76, 97 }, { 99, 78, 78, 76 }, { 94, 93, 72, 71 },
    { 95, 72, 93, 93 },
};

static void LinksApply(s32 space)
{
    BoardSpace *to = BoardSpaceGet(0, space);
    const Links *from = &base[space - 1];
    s32 i;

    to->link_cnt = 0;
    for (i = 0; i < from->link_cnt; i++) {
        if (WayOpen(space, from->link[i])) {
            to->link[to->link_cnt++] = from->link[i];
        }
    }
    if (board == BOARD_ETERNAL) {
        for (i = 0; i < ARRAY_COUNT(warpTbl); i++) {
            if (Space(warpTbl[i][0]) == space) {
                to->link[0] = Space(warpTbl[i][1 + state->warp]);
            }
        }
    }
}

static void LinksApplyAll(void)
{
    s32 i;

    for (i = 1; i <= BoardSpaceCountGet(0); i++) {
        LinksApply(i);
    }
}

// The player on this space goes there. Until somebody steps on another space.
static void WayForce(s32 space, s32 to)
{
    BoardSpace *s = BoardSpaceGet(0, space);
    s16 ways[4];
    s32 num = WaysGet(space, ways);
    s32 i;

    LinksApply(space);
    for (i = 0; i < num; i++) {
        s32 k, n;
        if (ways[i] == to) {
            continue;
        }
        for (k = n = 0; k < s->link_cnt; k++) {
            if (s->link[k] != ways[i]) {
                s->link[n++] = s->link[k];
            }
        }
        s->link_cnt = n;
    }
    forced = space;
}

static s32 StepsGet(s32 from, s32 to) // on the shortest way
{
    static u8 steps[BOARD_SPACE_MAX + 1];
    static u8 queue[BOARD_SPACE_MAX + 1];
    s32 head = 0, tail = 0;
    s32 i;

    memset(steps, 0xFF, sizeof(steps));
    steps[from] = 0;
    queue[tail++] = from;
    while (head < tail) {
        const s32 at = queue[head++];
        const BoardSpace *s = BoardSpaceGet(0, at);
        if (at == to) {
            return steps[at];
        }
        for (i = 0; i < s->link_cnt; i++) {
            const s32 next = s->link[i];
            if (steps[next] == 0xFF && !(BoardSpaceFlagGet(0, next) & LINK_PSEUDO)) {
                steps[next] = steps[at] + 1;
                queue[tail++] = next;
            }
        }
    }
    return 0xFF;
}

static s32 StarStepsGet(s32 from)
{
    return StepsGet(from, BoardSpaceStarGetCurr());
}

// ---- Things on the board. They move to where they should be by themselves.
typedef struct {
    s16 mdl;
    Vec pos, to;
    f32 rot, rotTo;
    f32 scale, scaleTo;
    f32 bob; // how much it goes up and down
    BOOL shadow;
    f32 size;
} Thing;
#define THING_MAX 40
static Thing things[THING_MAX];
static s32 thingNum;
static Process *process;
static s32 doorsNow;
static s32 doorThing[DOOR_NUM];
static s32 whompThing[3];
static s32 stoneThing[2];
static s32 plantThing[PLANT_NUM];
static s32 cannonThing[5];
static s32 towerThing[2];
static u8 wasBlue[BOARD_SPACE_MAX + 1];

static s32 ThingNew(s32 data, s32 *mot, f32 x, f32 y, f32 z, f32 rot, f32 size)
{
    Thing *t;
    s32 i;

    for (i = 0; i < thingNum; i++) {
        if (things[i].mdl == -1) {
            break;
        }
    }
    if (i == THING_MAX) {
        return THING_MAX - 1;
    }
    if (i == thingNum) {
        thingNum++;
    }
    t = &things[i];
    memset(t, 0, sizeof(*t));
    t->mdl = BoardModelCreate(data, mot, 0);
    t->pos.x = t->to.x = x;
    t->pos.y = t->to.y = y;
    t->pos.z = t->to.z = z;
    t->rot = t->rotTo = rot;
    t->scale = t->scaleTo = 1;
    t->size = size;
    t->shadow = size > 0;
    BoardModelPosSetV(t->mdl, &t->pos);
    BoardModelRotYSet(t->mdl, rot);
    if (mot) {
        BoardModelMotionStart(t->mdl, 1, HU3D_MOTATTR_LOOP);
    }
    return i;
}

static s32 PropNew(LegacyProp prop, const Vec *pos, f32 rot, f32 size)
{
    return ThingNew(partyboard_legacy_prop(prop), NULL, pos->x, pos->y, pos->z, rot, size);
}

static void ThingKill(s32 i)
{
    if (things[i].mdl != -1) {
        BoardModelKill(things[i].mdl);
        things[i].mdl = -1;
    }
}

static void ThingShow(s32 i, BOOL show)
{
    BoardModelVisibilitySet(things[i].mdl, show);
    things[i].shadow = show && things[i].size > 0;
}

static void ThingsMove(void)
{
    static s32 time;
    s32 i;

    time++;
    for (i = 0; i < thingNum; i++) {
        Thing *t = &things[i];
        Vec pos;
        if (t->mdl == -1) {
            continue;
        }
        t->pos.x += (t->to.x - t->pos.x) * 0.14f;
        t->pos.y += (t->to.y - t->pos.y) * 0.14f;
        t->pos.z += (t->to.z - t->pos.z) * 0.14f;
        t->rot += (t->rotTo - t->rot) * 0.12f;
        t->scale += (t->scaleTo - t->scale) * 0.16f;
        pos = t->pos;
        pos.y += t->bob * (1.0f + sind((f32)((time * 3 + i * 70) % 360)));
        BoardModelPosSetV(t->mdl, &pos);
        BoardModelRotYSet(t->mdl, t->rot);
        BoardModelScaleSet(t->mdl, t->scale, t->scale, t->scale);
    }
}

BOOL EventsShadowGet(s32 index, Vec *pos, f32 *size)
{
    if (index >= thingNum) {
        return FALSE;
    }
    *pos = things[index].pos;
    *size = things[index].mdl != -1 && things[index].shadow ? things[index].size * things[index].scale : 0;
    return TRUE;
}

static void Between(s32 from, s32 to, f32 part, f32 side, Vec *pos) // side: to the right of the way
{
    Vec a, b;
    f32 x, z, len;

    BoardSpacePosGet(0, from, &a);
    BoardSpacePosGet(0, to, &b);
    x = b.x - a.x;
    z = b.z - a.z;
    len = sqrtf(x * x + z * z);
    if (len < 1) {
        len = 1;
    }
    pos->x = a.x + x * part - z / len * side;
    pos->y = a.y + (b.y - a.y) * part;
    pos->z = a.z + z * part + x / len * side;
}

static void Beside(s32 space, f32 x, f32 z, Vec *pos)
{
    BoardSpacePosGet(0, space, pos);
    pos->x += x;
    pos->z += z;
}

static f32 Direction(const Vec *from, const Vec *to)
{
    return atan2d(to->x - from->x, to->z - from->z);
}

// ---- Talking and paying
static char line[512];

static u32 Text(s32 portrait, const char *text, va_list args)
{
    vsnprintf(line, sizeof(line), text, args);
    return partyboard_legacy_say(line, portrait != PORTRAIT_NONE);
}

static void SayTo(s32 player, s32 portrait, const char *text, ...) // # is the name of player
{
    va_list args;
    u32 mess;

    va_start(args, text);
    mess = Text(portrait, text, args);
    va_end(args);
    BoardWinCreate(2, mess, portrait);
    BoardWinInsertMesSet(BoardPlayerGetCharMess(player), 0);
    BoardWinWait();
    BoardWinKill();
}
#define Say(portrait, ...) SayTo(GWSystem.player_curr, portrait, __VA_ARGS__)

// The text ends with the line of the answers. com: what a computer player says.
static BOOL Ask(s32 portrait, BOOL com, const char *text, ...)
{
    va_list args;
    u32 mess;

    va_start(args, text);
    vsnprintf(line, sizeof(line), text, args);
    va_end(args);
    strncat(line, "\n   |Yes   |No", sizeof(line) - strlen(line) - 1);
    mess = partyboard_legacy_say(line, portrait != PORTRAIT_NONE);
    BoardWinCreateChoice(2, mess, portrait, 0);
    BoardWinInsertMesSet(BoardPlayerGetCharMess(GWSystem.player_curr), 0);
    if (GWPlayer[GWSystem.player_curr].com) {
        if (com) {
            BoardComKeySetLeft();
        }
        else {
            BoardComKeySetRight();
        }
    }
    BoardWinWait();
    BoardWinKill();
    return BoardWinChoiceGet() == 0;
}

static void CoinsChange(s32 player, s32 coins)
{
    Vec pos;
    s32 num = coins < 0 ? -coins : coins;
    s32 i;
    s8 sign;

    if (coins < 0 && num > BoardPlayerCoinsGet(player)) {
        num = BoardPlayerCoinsGet(player);
        coins = -num;
    }
    if (num == 0) {
        return;
    }
    BoardPlayerPosGet(player, &pos);
    pos.y += 250.0f;
    sign = BoardCoinChgCreate(&pos, coins);
    if (coins > 0) {
        HuAudFXPlay(839);
    }
    for (i = 0; i < num; i++) {
        BoardPlayerCoinsAdd(player, coins < 0 ? -1 : 1);
        HuAudFXPlay(coins < 0 ? 14 : 7);
        HuPrcSleep(num > 20 ? 2 : 4);
    }
    HuAudFXPlay(15);
    while (!BoardCoinChgKillCheck(sign)) {
        HuPrcVSleep();
    }
}

static void LookFront(s32 player)
{
    BoardPlayerMotBlendSet(player, 0, 15);
    while (!BoardPlayerMotBlendCheck(player)) {
        HuPrcVSleep();
    }
    BoardPlayerIdleSet(player);
}

static void TalkStart(s32 player)
{
    BoardRollDispSet(0);
    BoardPlayerIdleSet(player);
    BoardCameraViewSet(3);
    BoardCameraMotionWait();
    LookFront(player);
}

static void TalkEnd(s32 player)
{
    BoardCameraTargetPlayerSet(player);
    BoardCameraViewSet(1);
    BoardCameraMotionWait();
    BoardRollDispSet(1);
}

// The camera follows its target slowly. Setting the view always makes that the player whose turn it is.
static void LookAt(s32 thing, s32 frames)
{
    BoardCameraMotionWait();
    BoardCameraTargetModelSet(things[thing].mdl);
    HuPrcSleep(30 + frames);
}

static void LookAtSpace(s32 space, s32 frames)
{
    BoardCameraMotionWait();
    BoardCameraTargetSpaceSet(space);
    HuPrcSleep(30 + frames);
}

static void LookAtPlayer(s32 player)
{
    BoardCameraMotionWait();
    BoardCameraTargetPlayerSet(player);
    HuPrcSleep(30);
}

// ---- Flying from space to space
static void PlayerShow(s32 player, BOOL show)
{
    BoardModelVisibilitySet(BoardPlayerModelGet(player), show);
}

static void PlaceOn(s32 player, s32 space)
{
    Vec pos;
    s32 i;

    GWPlayer[player].space_curr = space;
    if (player == GWSystem.player_curr) { // in the middle, and the others around him
        BoardSpacePosGet(0, space, &pos);
        BoardPlayerPosSetV(player, &pos);
        for (i = 0; i < 4; i++) {
            if (i != player && GWPlayer[i].space_curr == space) {
                BoardPlayerCornerPosSet(i);
            }
        }
    }
    else {
        BoardPlayerCornerPosSet(player);
    }
}

static void FlyTo(s32 player, s32 space, f32 height, s32 frames)
{
    static const s32 voice[] = { 291, 355, 419, 483, 547, 611, 675, 739 };
    Vec from, to, pos;
    s32 i;

    BoardPlayerPosGet(player, &from);
    BoardSpacePosGet(0, space, &to);
    HuAudFXPlay(voice[GWPlayer[player].character]);
    BoardCameraTargetPlayerSet(player);
    omVibrate(player, 12, 4, 2);
    for (i = 1; i <= frames; i++) {
        const f32 t = (f32)i / frames;
        pos.x = from.x + (to.x - from.x) * t;
        pos.z = from.z + (to.z - from.z) * t;
        pos.y = from.y + (to.y - from.y) * t + 4 * height * t * (1 - t);
        BoardPlayerPosSetV(player, &pos);
        BoardPlayerRotSet(player, 0, 1080.0f * t, 0);
        HuPrcVSleep();
    }
    BoardPlayerRotSet(player, 0, 0, 0);
    HuAudFXPlay(829);
    PlaceOn(player, space);
    BoardPlayerMotionStart(player, 6, HU3D_MOTATTR_NONE);
    BoardPlayerMotionEndWait(player);
    BoardPlayerIdleSet(player);
    BoardCameraMotionWait();
}

// ---- DK's Jungle Adventure
static const u8 whompAt[3] = { 116, 126, 133 };
static const u8 stoneAt[2][2] = { { 122, 77 }, { 123, 42 } }; // where, and the way it blocks
static const u8 boulderWay[] = { 55, 54, 53, 51, 50, 127, 49, 48, 47, 42, 40, 130, 36, 35, 34, 33, 32, 131, 31, 29, 28, 73 };
static const u8 boulderHome[] = { 8, 19, 30, 120 }; // Blue Spaces near the start

static void WhompStand(s32 i, BOOL aside)
{
    const s32 at = Space(whompAt[i]);
    s16 ways[4];
    Vec here, next;
    f32 part;
    Thing *t = &things[whompThing[i]];

    WaysGet(at, ways);
    // near the middle of the way, but not on the space there
    BoardSpacePosGet(0, at, &here);
    BoardSpacePosGet(0, ways[state->whomp[i]], &next);
    part = 1.0f - 185.0f / sqrtf((next.x - here.x) * (next.x - here.x) + (next.z - here.z) * (next.z - here.z) + 1.0f);
    part = part > 0.55f ? 0.55f : part < 0.3f ? 0.3f : part;
    Between(at, ways[state->whomp[i]], part, aside ? 190.0f : 0, &t->to);
    t->rotTo = 0;
}

static void WhompMeet(s32 player, s32 i)
{
    const s32 at = Space(whompAt[i]);
    const s32 guarded = state->whomp[i];
    BOOL pay = FALSE;
    s16 ways[4];

    WaysGet(at, ways);
    TalkStart(player);
    if (BoardPlayerCoinsGet(player) >= 10) {
        const s32 here = StarStepsGet(ways[guarded]), there = StarStepsGet(ways[!guarded]);
        const BOOL com = here + 4 < there && BoardPlayerCoinsGet(player) >= 30;
        pay = Ask(PORTRAIT_NONE, com, "I'm a {Whomp}, and this is my way!\nPay me {10 Coins} to let you pass?");
    }
    else {
        Say(PORTRAIT_NONE, "I'm a {Whomp}, and this is my way!\nNot even 10 Coins? Then take the other one!");
    }
    if (pay) {
        CoinsChange(player, -10);
        HuAudFXPlay(829);
        WhompStand(i, TRUE);
        HuPrcSleep(30);
    }
    else { // he will stand in the way that is taken now, as soon as nobody is there
        state->whomp[i] = !guarded;
    }
    WayForce(at, ways[pay ? guarded : !guarded]);
    TalkEnd(player);
}

static void StoneMeet(s32 player, s32 i)
{
    const s32 at = Space(stoneAt[i][0]);
    const s32 blocked = Space(stoneAt[i][1]);
    s16 ways[4];

    WaysGet(at, ways);
    if (BoardPlayerCoinsGet(player) >= 20) {
        things[stoneThing[i]].to.y -= 260.0f;
        HuAudFXPlay(829);
        BoardCameraQuakeSet(30, 20.0f);
        HuPrcSleep(40);
        return;
    }
    TalkStart(player);
    Say(PORTRAIT_NONE, "It's a {Coin Stone}. It only moves for those\nwho have {20 Coins}.");
    WayForce(at, ways[ways[0] == blocked]);
    TalkEnd(player);
}

static void BoulderRoll(s32 player)
{
    Vec way[4], pos;
    Vec up[4];
    BOOL hit[4] = { FALSE, FALSE, FALSE, FALSE };
    s32 boulder;
    s32 i, k, num = 0;
    f32 turn = 0;

    Say(PORTRAIT_NONE, "What is that noise?!");
    BoardSpacePosGet(0, Space(55), &way[0]);
    BoardSpacePosGet(0, Space(42), &way[1]);
    BoardSpacePosGet(0, Space(73), &way[2]);
    way[0].x += 900.0f;
    way[1].z = way[0].z;
    way[2].z += 1100.0f;
    for (i = 0; i < 3; i++) {
        way[i].y += 165.0f;
    }
    boulder = PropNew(LEGACY_PROP_BOULDER, &way[0], 0, 150);
    HuAudFXPlay(841);
    LookAt(boulder, 0);
    for (i = 0; i < 2; i++) {
        const f32 x = way[i + 1].x - way[i].x, z = way[i + 1].z - way[i].z, len = sqrtf(x * x + z * z);
        const s32 frames = len / 34.0f;
        for (k = 0; k <= frames; k++) {
            const f32 t = (f32)k / frames;
            s32 p, s;
            pos.x = way[i].x + x * t;
            pos.y = way[i].y + (way[i + 1].y - way[i].y) * t;
            pos.z = way[i].z + z * t;
            things[boulder].pos = things[boulder].to = pos;
            turn += 12.0f;
            BoardModelRotSet(things[boulder].mdl, i == 0 ? 0 : turn, 0, i == 0 ? turn : 0);
            if (k % 20 == 0) {
                BoardCameraQuakeSet(24, 26.0f);
                HuAudFXPlay(829);
            }
            for (p = 0; p < 4; p++) {
                Vec at;
                if (hit[p]) { // up and away
                    up[p].y += 42.0f;
                    up[p].x += i == 0 ? -14.0f : 14.0f;
                    BoardPlayerPosSetV(p, &up[p]);
                    BoardPlayerRotSet(p, 0, up[p].y, up[p].y * 0.5f);
                    PlayerShow(p, up[p].y < 1900.0f);
                    continue;
                }
                BoardPlayerPosGet(p, &at);
                if (fabsf(at.x - pos.x) > 130.0f || fabsf(at.z - pos.z) > 130.0f) {
                    continue;
                }
                for (s = 0; s < ARRAY_COUNT(boulderWay); s++) {
                    if (GWPlayer[p].space_curr == Space(boulderWay[s])) {
                        hit[p] = TRUE;
                        up[p] = at;
                        HuAudFXPlay(837);
                        break;
                    }
                }
            }
            HuPrcVSleep();
        }
    }
    BoardCameraQuakeReset();
    ThingKill(boulder);
    for (i = 0; i < 4; i++) {
        const s32 p = (player + i) & 3;
        Vec from;
        if (!hit[p]) {
            continue;
        }
        BoardSpacePosGet(0, Space(boulderHome[num]), &from);
        from.x += 40.0f;
        from.y += 1400.0f;
        BoardPlayerPosSetV(p, &from);
        PlayerShow(p, TRUE);
        FlyTo(p, Space(boulderHome[num++]), 0, 40);
        CoinsChange(p, 3); // they are Blue Spaces
    }
    if (num == 0) {
        Say(PORTRAIT_NONE, "Phew! The boulder hit nobody.");
    }
}

// ---- Peach's Birthday Cake
static const u8 plantAt[PLANT_NUM] = { 22, 33, 55, 56, 2, 3, 6, 7, 12, 13, 14, 15, 18, 19 };

static void PlantShow(s32 i)
{
    Vec pos;

    if (state->plant[i] != 0 && plantThing[i] == -1) {
        Beside(Space(plantAt[i]), 0, -95.0f, &pos);
        plantThing[i] = PropNew(LEGACY_PROP_PIRANHA, &pos, 0, 45);
    }
    else if (state->plant[i] == 0 && plantThing[i] != -1) {
        ThingKill(plantThing[i]);
        plantThing[i] = -1;
    }
}

static void PlantLand(s32 player, s32 i)
{
    const s32 owner = state->plant[i] - 1;

    if (owner == player) {
        Say(PORTRAIT_NONE, "This is your own {Piranha Plant}.\nIt looks well!");
        return;
    }
    if (owner < 0) {
        const s32 coins = BoardPlayerCoinsGet(player);
        if (coins < 30) {
            Say(PORTRAIT_NONE, "A {Piranha Plant} would grow here, but its\nseed costs {30 Coins}.");
        }
        else if (Ask(PORTRAIT_NONE, coins >= 30 + BoardModsStarPriceGet() || (GWSystem.turn > GWSystem.max_turn / 2 && coins < 50 && BoardRandMod(2)),
                     "Plant a {Piranha Plant} for {30 Coins}? It\nsteals a Star from the next one who lands here!")) {
            CoinsChange(player, -30);
            state->plant[i] = player + 1;
            PlantShow(i);
            things[plantThing[i]].scale = 0.05f;
            HuAudFXPlay(842);
            HuPrcSleep(50);
        }
        return;
    }
    SayTo(owner, PORTRAIT_NONE, "Watch out! It's the {Piranha Plant}\nof #!");
    things[plantThing[i]].scaleTo = 1.7f;
    HuAudFXPlay(829);
    BoardPlayerMotionStart(player, 6, HU3D_MOTATTR_NONE);
    HuPrcSleep(50);
    if (GWStarsGet(player) > 0) {
        BoardPlayerStarsAdd(player, -1);
        BoardPlayerStarsAdd(owner, 1);
        HuAudFXPlay(8);
        SayTo(owner, PORTRAIT_NONE, "It ate a {Star}! #\ngets it.");
    }
    else {
        Say(PORTRAIT_NONE, "But there is no Star to steal. What luck!");
    }
    state->plant[i] = 0;
    things[plantThing[i]].scaleTo = 0.02f;
    HuPrcSleep(25);
    PlantShow(i);
    BoardPlayerIdleSet(player);
}

static void LotteryMeet(s32 player)
{
    const s32 at = Space(81);
    const s32 up = Space(86), pudding = Space(82);
    const s32 price = BoardPlayerCoinsGet(player) < 10 ? BoardPlayerCoinsGet(player) : 10;
    const s32 bad = BoardRandMod(4);
    s32 pick, flower;
    Vec pos;

    TalkStart(player);
    if (price > 0) {
        Say(PORTRAIT_GOOMBA, "Welcome to my {Flower Lottery}!\nA seed is {%d Coin%s}.", price, price == 1 ? "" : "s");
        CoinsChange(player, -price);
    }
    else {
        Say(PORTRAIT_GOOMBA, "Welcome to my {Flower Lottery}!\nNo Coins? This one is on me.");
    }
    if (GWPlayer[player].com) {
        pick = BoardRandMod(4);
        Say(PORTRAIT_GOOMBA, "Take one of the four seeds!");
    }
    else {
        const u32 mess = partyboard_legacy_say("Take one of the four seeds!\n |Red  |Blue  |Green  |White", TRUE);
        BoardWinCreateChoice(2, mess, PORTRAIT_GOOMBA, 0);
        BoardWinAttrSet(0x10); // no way around it
        BoardWinWait();
        BoardWinKill();
        pick = BoardWinChoiceGet();
        BoardRandMod(4); // as many numbers as for a computer player
    }
    Beside(at, 130.0f, 30.0f, &pos);
    flower = PropNew(pick == bad ? LEGACY_PROP_FLOWER_BOWSER : LEGACY_PROP_FLOWER_TOAD, &pos, 0, 40);
    things[flower].scale = 0.02f;
    things[flower].rot = 1080.0f;
    HuAudFXPlay(842);
    HuPrcSleep(70);
    if (pick == bad) {
        Say(PORTRAIT_GOOMBA, "{Bowser}! You win a trip to his pudding!");
    }
    else {
        Say(PORTRAIT_GOOMBA, "It's {Toad}. The way up is open.");
    }
    things[flower].scaleTo = 0.02f;
    HuPrcSleep(25);
    ThingKill(flower);
    WayForce(at, pick == bad ? pudding : up);
    TalkEnd(player);
}

// ---- Yoshi's Tropical Island
static const u8 thwompAt[2][3] = { { 72, 50, 53 }, { 77, 37, 43 } }; // where, over the bridge, along the island

static void ThwompMeet(s32 player, s32 i)
{
    const s32 at = Space(thwompAt[i][0]), bridge = Space(thwompAt[i][1]), stay = Space(thwompAt[i][2]);
    const s32 toll = state->toll[i], coins = BoardPlayerCoinsGet(player);
    s32 paid = 0;

    TalkStart(player);
    if (coins < toll) {
        Say(PORTRAIT_NONE, "I'm a {Thwomp}. The bridge costs {%d Coin%s},\nand you don't have that much.", toll, toll == 1 ? "" : "s");
    }
    else if (Ask(PORTRAIT_NONE, StarStepsGet(bridge) < StarStepsGet(stay) && coins - toll >= 20,
                 "I'm a {Thwomp}. The next one has to pay more!\nCross the bridge for {%d Coin%s}?", toll, toll == 1 ? "" : "s")) {
        paid = toll;
        if (coins >= toll + 5 && toll < 46
            && Ask(PORTRAIT_NONE, coins >= 60 && BoardRandMod(3) == 0, "Give {5 Coins} more, so that it gets\ndearer for the others?")) {
            paid += 5;
        }
        CoinsChange(player, -paid);
        state->toll[i] = paid + 1 > 50 ? 50 : paid + 1;
        things[i].to.y += 420.0f;
        HuAudFXPlay(829);
        HuPrcSleep(30);
    }
    WayForce(at, paid > 0 ? bridge : stay);
    TalkEnd(player);
}

static BOOL LeftIsland(s32 space)
{
    Vec pos, a, b;

    BoardSpacePosGet(0, space, &pos);
    BoardSpacePosGet(0, Space(27) ? Space(27) : Space(37), &a);
    BoardSpacePosGet(0, Space(77), &b);
    return pos.x < (a.x + b.x) / 2;
}

static void BubbaSwim(s32 player)
{
    const s32 now = GWSystem.star_pos;
    const s16 host = BoardStarHostMdlGet();
    s32 choice[8];
    s32 num = 0, fish, i, to;
    Vec from, goal, pos;

    for (i = 0; i < 8; i++) {
        if (LeftIsland(BoardSpaceStarGet(i)) != LeftIsland(BoardSpaceStarGet(now))) {
            choice[num++] = i;
        }
    }
    if (num == 0) {
        return;
    }
    to = choice[BoardRandMod(num)];
    Say(PORTRAIT_NONE, "Here comes {Bubba}, the hungry fish!");
    BoardModelPosGet(host, &from);
    BoardSpacePosGet(0, BoardSpaceLinkFlagSearch(0, BoardSpaceStarGet(to), 0x04000000), &goal);
    pos = from;
    pos.x += LeftIsland(BoardSpaceStarGet(now)) ? -260.0f : 260.0f;
    pos.y -= 300.0f;
    fish = PropNew(LEGACY_PROP_BUBBA, &pos, 0, 90);
    LookAt(fish, 0);
    HuAudFXPlay(842);
    things[fish].to = from;
    things[fish].to.y -= 60.0f;
    things[fish].rotTo = goal.x > from.x ? 90.0f : -90.0f;
    HuPrcSleep(45);
    for (i = 1; i <= 150; i++) { // with the host on his back
        const f32 t = i / 150.0f;
        pos.x = from.x + (goal.x - from.x) * t;
        pos.z = from.z + (goal.z - from.z) * t;
        pos.y = from.y + (goal.y - from.y) * t + 90.0f * fabsf(sind(t * 540.0f));
        things[fish].pos = things[fish].to = pos;
        things[fish].pos.y -= 60.0f;
        pos.y += 110.0f;
        BoardModelPosSetV(host, &pos);
        if (i % 50 == 1) {
            HuAudFXPlay(842);
        }
        HuPrcVSleep();
    }
    BoardModelPosSetV(host, &goal);
    BoardSpaceStarSetIndex(to);
    things[fish].to.y -= 500.0f;
    LookAtSpace(BoardSpaceStarGetCurr(), 0);
    ThingKill(fish);
    Say(PORTRAIT_NONE, "The {Star} is on the other island now.");
}

// ---- Wario's Battle Canyon
static const u8 cannonAt[4] = { 101, 90, 107, 103 }; // on the hills at the lower left, lower right, upper left and upper right
static const u8 hillAt[4] = { 56, 33, 26, 7 }; // where the way around each hill begins

static s32 CannonAim(s32 i)
{
    return (i + (state->back ? 3 : 1)) & 3;
}

static void CannonsTurn(void)
{
    s32 i;

    for (i = 0; i < 4; i++) {
        Vec at, to;
        BoardSpacePosGet(0, Space(cannonAt[i]), &at);
        BoardSpacePosGet(0, Space(hillAt[CannonAim(i)]), &to);
        things[cannonThing[i]].rotTo = Direction(&at, &to);
    }
}

static s32 HillSpaceGet(s32 hill) // one of the spaces there, any of them
{
    s32 at = Space(hillAt[hill]);
    const s32 end = Space(cannonAt[hill]);
    s32 choice[24];
    s32 num = 0, i;

    for (i = 0; i < 24 && at != end && at != 0; i++) {
        s16 ways[4];
        const s32 type = BoardSpaceTypeGet(0, at);
        if (type != 0 && type != 8) {
            choice[num++] = at;
        }
        if (WaysGet(at, ways) == 0) {
            break;
        }
        at = ways[0];
    }
    return num ? choice[BoardRandMod(num)] : Space(hillAt[hill]);
}

static void CannonFire(s32 player, s32 cannon, s32 hill)
{
    const s32 space = HillSpaceGet(hill);
    Thing *t = &things[cannon];
    Vec pos;
    s32 i;

    // where the shot goes is seen first
    BoardCameraViewSet(2);
    LookAtSpace(Space(hillAt[hill]), 0);
    for (i = 0; i < 3; i++) {
        HuAudFXPlay(0);
        HuPrcSleep(14);
    }
    LookAtSpace(space, 20);
    LookAtPlayer(player);
    BoardSpacePosGet(0, Space(hillAt[hill]), &pos);
    t->rotTo = Direction(&t->pos, &pos);
    pos = t->pos;
    BoardPlayerPosGet(player, &pos);
    for (i = 1; i <= 24; i++) { // into it
        const f32 k = i / 24.0f;
        Vec p;
        p.x = pos.x + (t->pos.x - pos.x) * k;
        p.z = pos.z + (t->pos.z - pos.z) * k;
        p.y = pos.y + 230.0f * k + 4 * 160.0f * k * (1 - k);
        BoardPlayerPosSetV(player, &p);
        HuPrcVSleep();
    }
    PlayerShow(player, FALSE);
    for (i = 0; i < 3; i++) {
        t->scaleTo = 0.86f;
        HuPrcSleep(12);
        t->scaleTo = 1.0f;
        HuPrcSleep(8);
    }
    t->scale = 1.35f;
    PlayerShow(player, TRUE);
    BoardCameraQuakeSet(20, 40.0f);
    HuAudFXPlay(829);
    HuAudFXPlay(837);
    FlyTo(player, space, 900.0f, 75);
    CannonsTurn();
}

static void BowserCannon(s32 player)
{
    TalkStart(player);
    Say(PORTRAIT_BOWSER, "Gwah ha ha! You get a ride in my\n{Ultra Bowser Cannon}! That's {20 Coins}!");
    CoinsChange(player, -20);
    CannonFire(player, cannonThing[4], BoardRandMod(4));
    TalkEnd(player);
}

static s32 LeaderGet(s32 player) // of the others
{
    s32 best = -1;
    s32 i;

    for (i = 0; i < 4; i++) {
        if (i != player && (best < 0 || BoardPlayerRankCalc(i) < BoardPlayerRankCalc(best))) {
            best = i;
        }
    }
    return best;
}

static s32 flyGuy; // the one who waits for people

static BOOL FlyGuyMeet(s32 player)
{
    const s32 goal = Space(48);
    const BOOL com = StarStepsGet(goal) < 12 && BoardPlayerCoinsGet(player) >= 30;
    s32 who = -1, fly, i;
    Vec pos;

    TalkStart(player);
    if (BoardPlayerCoinsGet(player) < 10) {
        Say(PORTRAIT_NONE, "The {Fly Guy} takes people to Bowser's hill,\nbut he wants {10 Coins} for it.");
        TalkEnd(player);
        return FALSE;
    }
    if (Ask(PORTRAIT_NONE, com, "The {Fly Guy} takes people to Bowser's hill.\nFly there for {10 Coins}?")) {
        who = player;
    }
    else if (Ask(PORTRAIT_NONE, BoardPlayerCoinsGet(player) >= 60 && BoardRandMod(3) == 0, "Pay {10 Coins} to have somebody else\ntaken there?")) {
        s32 other[3];
        s32 num = 0;
        for (i = 0; i < 4; i++) {
            if (i != player) {
                other[num++] = i;
            }
        }
        if (GWPlayer[player].com) {
            who = LeaderGet(player);
        }
        else {
            BoardWinCreateChoice(1, partyboard_legacy_say("Who shall fly to Bowser?\n|#1\n|#2\n|#3", FALSE), PORTRAIT_NONE, 0);
            for (i = 0; i < 3; i++) {
                BoardWinInsertMesSet(BoardPlayerGetCharMess(other[i]), i);
            }
            BoardWinAttrSet(0x10);
            BoardWinWait();
            BoardWinKill();
            who = other[BoardWinChoiceGet()];
        }
    }
    if (who == -1) {
        TalkEnd(player);
        return FALSE;
    }
    CoinsChange(player, -10);
    things[flyGuy].to.y += 1500.0f; // it is him who comes from above in a moment
    HuPrcSleep(30);
    BoardPlayerPosGet(who, &pos);
    LookAtPlayer(who);
    pos.y += 900.0f;
    fly = PropNew(LEGACY_PROP_FLY_GUY, &pos, 0, 0);
    things[fly].to.y -= 730.0f;
    HuAudFXPlay(842);
    HuPrcSleep(40);
    {
        Vec from, to, p;
        BoardPlayerPosGet(who, &from);
        BoardSpacePosGet(0, goal, &to);
        for (i = 1; i <= 110; i++) {
            const f32 t = i / 110.0f;
            p.x = from.x + (to.x - from.x) * t;
            p.z = from.z + (to.z - from.z) * t;
            p.y = from.y + (to.y - from.y) * t + 4 * 420.0f * t * (1 - t);
            BoardPlayerPosSetV(who, &p);
            p.y += 170.0f;
            things[fly].pos = things[fly].to = p;
            HuPrcVSleep();
        }
    }
    PlaceOn(who, goal);
    things[fly].to.y += 1500.0f;
    HuPrcSleep(30);
    ThingKill(fly);
    things[flyGuy].to.y -= 1500.0f;
    BoardPlayerIdleSet(who);
    TalkEnd(player);
    return who == player;
}

// ---- Luigi's Engine Room
static void DoorPlace(s32 i, Vec *pos)
{
    Between(Space(doorTbl[i].from), Space(doorTbl[i].to), 0.5f, 0, pos);
    if (doorTbl[i].blue != DoorsGet()) {
        pos->y -= 260.0f;
    }
}

static void DoorsUpdate(void) // they also change with every turn
{
    s32 i;

    if (doorsNow == DoorsGet()) {
        return;
    }
    if (doorsNow != -1) {
        HuAudFXPlay(829);
    }
    doorsNow = DoorsGet();
    LinksApplyAll();
    for (i = 0; i < DOOR_NUM; i++) {
        DoorPlace(i, &things[doorThing[i]].to);
    }
}

static void DoorsSwitch(s32 player)
{
    f32 best = 1e12f;
    s32 door = 0;
    Vec pos;
    s32 i;

    BoardPlayerPosGet(player, &pos);
    for (i = 0; i < DOOR_NUM; i++) { // one of the nearest is shown
        const Thing *t = &things[doorThing[i]];
        const f32 x = t->pos.x - pos.x, z = t->pos.z - pos.z;
        if (x * x + z * z < best) {
            best = x * x + z * z;
            door = i;
        }
    }
    LookAt(doorThing[door], 0);
    state->doors = !state->doors;
    DoorsUpdate();
    BoardCameraQuakeSet(30, 18.0f);
    HuPrcSleep(60);
    LookAtPlayer(player);
}

static void RobotMeet(s32 player)
{
    s32 way = StarStepsGet(GWPlayer[player].space_curr);
    s32 other;

    if (BoardPlayerCoinsGet(player) < 20) {
        return;
    }
    state->doors = !state->doors; // what if?
    LinksApplyAll();
    other = StarStepsGet(GWPlayer[player].space_curr);
    state->doors = !state->doors;
    LinksApplyAll();
    TalkStart(player);
    if (Ask(PORTRAIT_NONE, other + 6 < way && BoardPlayerCoinsGet(player) >= 40, "BEEP. I am {Pisudon}. I move all the doors.\nThat is {20 Coins}. Shall I?")) {
        CoinsChange(player, -20);
        DoorsSwitch(player);
    }
    TalkEnd(player);
}

// ---- Mario's Rainbow Castle
static void TowerShow(BOOL now)
{
    s32 i;

    for (i = 0; i < 2; i++) {
        Thing *t = &things[towerThing[i]];
        t->scaleTo = i == state->tower ? 1.0f : 0.01f;
        if (now) {
            t->scale = t->scaleTo;
        }
        else {
            t->rot = 720.0f;
        }
        t->rotTo = 0;
    }
}

static void TowerTurn(void)
{
    state->tower = !state->tower;
    TowerShow(FALSE);
    HuAudFXPlay(842);
    HuPrcSleep(50);
}

static void StarBuy(s32 player, s32 price, const Vec *from)
{
    Vec pos = *from;

    CoinsChange(player, -price);
    pos.y += 130.0f;
    BoardAudSeqFadeOut(0, 1000);
    BoardStarGive(player, &pos);
    BoardMusStartBoard();
    BoardPlayerIdleSet(player);
}

static void TowerMeet(s32 player)
{
    const s32 price = BoardModsStarPriceGet();

    TalkStart(player);
    if (state->tower) {
        Say(PORTRAIT_BOWSER, "Gwah ha ha! Toad isn't here. But you can have\nmy own Star. It costs {40 Coins}!");
        if (BoardPlayerCoinsGet(player) > 0) {
            CoinsChange(player, -40);
            Say(PORTRAIT_BOWSER, "It's a {fake}? So what? No refunds!");
        }
        else {
            Say(PORTRAIT_BOWSER, "No Coins at all? Get out of my sight!");
        }
    }
    else if (BoardPlayerCoinsGet(player) < price) {
        Say(PORTRAIT_TOAD, "You made it to the top! But a {Star} costs\n{%d Coins}. Please come back with them!", price);
    }
    else if (Ask(PORTRAIT_TOAD, TRUE, "You made it to the top! Would you like\nthis {Star} for {%d Coins}?", price)) {
        StarBuy(player, price, &things[towerThing[0]].pos);
    }
    TowerTurn();
    TalkEnd(player);
}

// ---- Bowser's Magma Mountain
static const u8 headAt[4][3] = { { 73, 7, 44 }, { 75, 20, 5 }, { 77, 35, 16 }, { 81, 28, 46 } }; // where, with a star, with Bowser

static BOOL RouletteSpin(s32 player) // TRUE: a star
{
    const BOOL lucky = BoardRandMod(2);
    s32 sign[2];
    Vec pos;
    s32 i, now = 0;

    BoardPlayerPosGet(player, &pos);
    pos.y += 260.0f;
    sign[0] = PropNew(LEGACY_PROP_STAR, &pos, 0, 0);
    sign[1] = PropNew(LEGACY_PROP_BOWSER_SMALL, &pos, 0, 0);
    for (i = 0; i < 22 + lucky; i++) {
        now = i & 1;
        BoardModelVisibilitySet(things[sign[now]].mdl, 1);
        BoardModelVisibilitySet(things[sign[!now]].mdl, 0);
        HuAudFXPlay(0);
        HuPrcSleep(3 + i / 2);
    }
    HuAudFXPlay(now == 0 ? 8 : 829);
    things[sign[now]].scaleTo = 1.6f;
    HuPrcSleep(45);
    ThingKill(sign[0]);
    ThingKill(sign[1]);
    return now == 0;
}

static void HeadMeet(s32 player, s32 i)
{
    const s32 at = Space(headAt[i][0]), star = Space(headAt[i][1]), bowser = Space(headAt[i][2]);
    BOOL lucky = FALSE;

    TalkStart(player);
    if (i == 3) {
        Say(PORTRAIT_NONE, "The {purple head} decides which way it is.\nIt doesn't ask, and it doesn't charge.");
        lucky = RouletteSpin(player);
    }
    else if (BoardPlayerCoinsGet(player) < 10) {
        Say(PORTRAIT_NONE, "Behind the {green head} is a shortcut.\nIt wants {10 Coins}. You don't have them.");
    }
    else if (Ask(PORTRAIT_NONE, StarStepsGet(star) + 5 < StarStepsGet(bowser) && BoardPlayerCoinsGet(player) >= 30,
                 "Try your luck for a shortcut? The {green head}\nwants {10 Coins}, whatever the outcome.")) {
        CoinsChange(player, -10);
        lucky = RouletteSpin(player);
    }
    WayForce(at, lucky ? star : bowser);
    TalkEnd(player);
}

static BOOL HotGet(void)
{
    return state->hot != 0 && (GWSystem.turn < state->hot || (GWSystem.turn == state->hot && GWSystem.player_curr < state->hotPlayer));
}

static void HotUpdate(void)
{
    const BOOL hot = HotGet();
    s32 i;

    if (!hot && state->hot == 0) {
        return;
    }
    for (i = 1; i <= BoardSpaceCountGet(0); i++) {
        if (wasBlue[i] && (BoardSpaceTypeGet(0, i) == 3 || BoardSpaceTypeGet(0, i) == 7)) {
            BoardSpaceTypeSet(0, i, 2); // the last five turns change Red Spaces, but this one only looks like one
        }
        if (hot && BoardSpaceTypeGet(0, i) == 1) {
            wasBlue[i] = TRUE;
            BoardSpaceTypeSet(0, i, 2);
        }
        else if (!hot && wasBlue[i]) {
            wasBlue[i] = FALSE;
            if (BoardSpaceTypeGet(0, i) == 2) {
                BoardSpaceTypeSet(0, i, 1);
            }
        }
    }
    if (!hot) {
        state->hot = 0;
        state->hotPlayer = 0;
    }
}

static void VolcanoErupt(s32 player)
{
    s32 rock[10];
    Vec top, pos;
    s32 i, k;

    Say(PORTRAIT_NONE, "The {volcano} is about to erupt!");
    LookAtSpace(Space(71), 10);
    BoardSpacePosGet(0, Space(71), &top);
    top.z -= 260.0f;
    for (i = 0; i < 10; i++) {
        rock[i] = PropNew(LEGACY_PROP_ROCK, &top, 0, 0);
        BoardModelVisibilitySet(things[rock[i]].mdl, 0);
    }
    for (k = 0; k < 170; k++) {
        if (k % 30 == 0) {
            BoardCameraQuakeSet(34, 34.0f);
            HuAudFXPlay(k % 60 ? 829 : 837);
        }
        for (i = 0; i < 10; i++) { // out of the volcano and down all over the board
            const f32 t = (k - i * 9) / 70.0f;
            if (t < 0 || t > 1) {
                BoardModelVisibilitySet(things[rock[i]].mdl, 0);
                continue;
            }
            BoardModelVisibilitySet(things[rock[i]].mdl, 1);
            pos.x = top.x + ((i * 7) % 10 - 4.5f) * 420.0f * t;
            pos.z = top.z + (300.0f + (i * 3) % 10 * 170.0f) * t;
            pos.y = top.y + 500.0f * (1 - t) + 4 * 900.0f * t * (1 - t);
            things[rock[i]].pos = things[rock[i]].to = pos;
            things[rock[i]].rot = things[rock[i]].rotTo = k * 9.0f;
        }
        if (k == 80) {
            state->hot = GWSystem.turn + 2;
            state->hotPlayer = player;
            HotUpdate();
        }
        HuPrcVSleep();
    }
    BoardCameraQuakeReset();
    for (i = 0; i < 10; i++) {
        ThingKill(rock[i]);
    }
    Say(PORTRAIT_NONE, "All {Blue Spaces} are {Red Spaces} now,\nfor two turns!");
}

// ---- Eternal Star
static void SendHome(void) // everybody
{
    const s32 start = Space(65);
    s32 i;

    Say(PORTRAIT_BOWSER, "Gwah ha ha! Back to the start, all of you!");
    for (i = 0; i < 4; i++) {
        const s32 p = (GWSystem.player_curr + i) & 3;
        if (GWPlayer[p].space_curr != start) {
            FlyTo(p, start, 1000.0f, 60);
        }
    }
}

static void BowserMeet(s32 player)
{
    TalkStart(player);
    if (GWStarsGet(player) > 0) {
        Say(PORTRAIT_BOWSER, "Gwah ha ha! You walked right into my arms!\nI'll take one of your {Stars}!");
        BoardPlayerStarsAdd(player, -1);
        HuAudFXPlay(829);
    }
    else if (BoardPlayerCoinsGet(player) > 0) {
        Say(PORTRAIT_BOWSER, "Gwah ha ha! What, no Stars?\nThen I'll take {20 Coins}!");
        CoinsChange(player, -20);
    }
    else {
        Say(PORTRAIT_BOWSER, "You have nothing at all? How boring!");
    }
    state->warp = (state->warp + 1 + BoardRandMod(2)) % 3;
    LinksApplyAll();
    Say(PORTRAIT_BOWSER, "Off you go! And now all my {warps} lead\nsomewhere else!");
    FlyTo(player, Space(65), 1200.0f, 80);
    TalkEnd(player);
}

// Baby Bowser has the Star here and plays dice for it, once it is paid. FALSE: he has won.
static BOOL StarDuel(s32 player)
{
    const s32 his = 1 + BoardRandMod(9), roll = 8 + BoardRandMod(3);
    s32 dice;
    Vec pos;

    if (GWSystem.last5_effect != 4) { // else it is free
        CoinsChange(player, -BoardModsStarPriceGet());
    }
    Say(PORTRAIT_BABY, "You only get my {Star} if you roll\nmore than I do!");
    BoardModelPosGet(BoardStarHostMdlGet(), &pos);
    pos.y += 260.0f;
    dice = PropNew(LEGACY_PROP_DICE, &pos, 0, 0);
    things[dice].rotTo = 1800.0f;
    HuPrcSleep(50);
    HuAudFXPlay(0x302);
    Say(PORTRAIT_BABY, "I roll... {%d}!", his);
    ThingKill(dice);
    BoardPlayerPosGet(player, &pos);
    pos.y += 260.0f;
    dice = PropNew(LEGACY_PROP_DICE, &pos, 0, 0);
    things[dice].rotTo = 1800.0f;
    HuPrcSleep(50);
    HuAudFXPlay(0x302);
    Say(PORTRAIT_NONE, "# rolls... {%d}!", roll);
    ThingKill(dice);
    if (roll > his) {
        Say(PORTRAIT_BABY, "Waaah! Take it, then!");
        return TRUE;
    }
    if (GWStarsGet(player) > 0) {
        BoardPlayerStarsAdd(player, -1);
        HuAudFXPlay(829);
        Say(PORTRAIT_BABY, "I win! I keep mine, and I'll take\none of your {Stars}!");
    }
    else {
        Say(PORTRAIT_BABY, "I win! I keep my {Star},\nand your Coins!");
    }
    return FALSE;
}

// ---- All boards
static s32 Find(const u8 *list, s32 num, s32 size, s32 original)
{
    s32 i;

    for (i = 0; i < num; i++) {
        if (list[i * size] == original) {
            return i;
        }
    }
    return -1;
}

s32 EventsWalk(void)
{
    const s32 player = GWSystem.player_curr;
    const s32 original = partyboard_legacy_original(GWPlayer[player].space_curr);
    const BOOL big = BoardPlayerSizeGet(player) == 2 || GWPlayer[player].bowser_suit;
    s32 i;

    if (board < 0) {
        return 0;
    }
    if (forced) {
        LinksApply(forced);
        forced = 0;
    }
    if (BoardDXReverseCheck(player)) {
        return 0;
    }
    switch (board) {
        case BOARD_DK:
            for (i = 0; i < 3; i++) {
                WhompStand(i, FALSE);
            }
            for (i = 0; i < 2; i++) {
                Between(Space(stoneAt[i][0]), Space(stoneAt[i][1]), 0.5f, 0, &things[stoneThing[i]].to);
            }
            if (!big && (i = Find(whompAt, 3, 1, original)) >= 0) {
                WhompMeet(player, i);
            }
            else if (!big && (i = Find(stoneAt[0], 2, 2, original)) >= 0) {
                StoneMeet(player, i);
            }
            break;
        case BOARD_PEACH:
            if (original == 81 && !big) {
                LotteryMeet(player);
            }
            break;
        case BOARD_YOSHI:
            for (i = 0; i < 2; i++) {
                Between(Space(thwompAt[i][0]), Space(thwompAt[i][1]), 0.3f, 0, &things[i].to);
            }
            if (!big && (i = Find(thwompAt[0], 2, 3, original)) >= 0) {
                ThwompMeet(player, i);
            }
            break;
        case BOARD_WARIO:
            if ((i = Find(cannonAt, 4, 1, original)) >= 0) {
                BoardRollDispSet(0);
                LookFront(player);
                CannonFire(player, cannonThing[i], CannonAim(i));
                TalkEnd(player);
                return 1;
            }
            if (original == 94) {
                BowserCannon(player);
                return 1;
            }
            if (original == 89) {
                if (big || !FlyGuyMeet(player)) {
                    WayForce(Space(89), Space(2));
                }
                else {
                    return 1;
                }
            }
            break;
        case BOARD_LUIGI:
            if (!big && (original == 113 || original == 109)) {
                RobotMeet(player);
            }
            break;
        case BOARD_MARIO:
            if (original == 60 && !big) {
                TowerMeet(player);
            }
            break;
        case BOARD_BOWSER:
            if (!big && (i = Find(headAt[0], 4, 3, original)) >= 0) {
                HeadMeet(player, i);
            }
            break;
        case BOARD_ETERNAL:
            if (original == 87 && !big) {
                BowserMeet(player);
                return 1;
            }
            break;
    }
    return 0;
}

BOOL EventsLand(void)
{
    static const u8 boulderAt[] = { 47, 51, 53, 34, 33, 89, 22, 13, 12 };
    static const u8 bubbaAt[] = { 0, 54, 17, 48, 26, 34, 41 };
    static const u8 doorsAt[] = { 16, 23, 56 };
    static const u8 towerAt[] = { 54, 24, 35, 43, 50 };
    static const u8 volcanoAt[] = { 1, 10, 21, 51, 39 };
    static const u8 homeAt[] = { 42, 52, 14, 26 };
    const s32 player = GWSystem.player_curr;
    const s32 original = partyboard_legacy_original(GWPlayer[player].space_curr);
    s32 i;

    if (board < 0) {
        return FALSE;
    }
    BoardCameraViewSet(2);
    LookFront(player);
    BoardCameraMotionWait();
    switch (board) {
        case BOARD_DK:
            if (Find(boulderAt, ARRAY_COUNT(boulderAt), 1, original) < 0) {
                return FALSE;
            }
            BoulderRoll(player);
            break;
        case BOARD_PEACH:
            i = Find(plantAt, PLANT_NUM, 1, original);
            if (i < 0) {
                return FALSE;
            }
            PlantLand(player, i);
            break;
        case BOARD_YOSHI:
            if (Find(bubbaAt, ARRAY_COUNT(bubbaAt), 1, original) < 0) {
                return FALSE;
            }
            BubbaSwim(player);
            break;
        case BOARD_WARIO:
            if (original != 38 && original != 10) {
                return FALSE;
            }
            Say(PORTRAIT_NONE, "New orders! All {cannons} turn around!");
            state->back = !state->back;
            LookAt(cannonThing[original == 38 ? 1 : 3], 0);
            CannonsTurn();
            HuAudFXPlay(829);
            HuPrcSleep(60);
            break;
        case BOARD_LUIGI:
            if (Find(doorsAt, ARRAY_COUNT(doorsAt), 1, original) >= 0) {
                Say(PORTRAIT_NONE, "There is a switch here!\nIt moves all the {doors}.");
                DoorsSwitch(player);
            }
            else if (partyboard_legacy_event(GWPlayer[player].space_curr)) {
                Say(PORTRAIT_NONE, "Hot {steam} comes out of the floor!");
                HuAudFXPlay(842);
                FlyTo(player, partyboard_legacy_event(GWPlayer[player].space_curr), 700.0f, 70);
            }
            else {
                return FALSE;
            }
            break;
        case BOARD_MARIO:
            if (Find(towerAt, ARRAY_COUNT(towerAt), 1, original) < 0) {
                return FALSE;
            }
            Say(PORTRAIT_NONE, "The {tower} is turning!");
            LookAt(towerThing[0], 0);
            TowerTurn();
            HuPrcSleep(20);
            Say(PORTRAIT_NONE, state->tower ? "Now {Bowser} is waiting there." : "Now {Toad} is waiting there with a Star.");
            break;
        case BOARD_BOWSER:
            if (Find(volcanoAt, ARRAY_COUNT(volcanoAt), 1, original) < 0) {
                return FALSE;
            }
            VolcanoErupt(player);
            break;
        case BOARD_ETERNAL:
            if (Find(homeAt, ARRAY_COUNT(homeAt), 1, original) < 0) {
                return FALSE;
            }
            SendHome();
            break;
    }
    LookAtPlayer(player);
    return TRUE;
}

static void EventsProcess(void)
{
    while (1) {
        if (board == BOARD_LUIGI) {
            DoorsUpdate();
        }
        if (board == BOARD_BOWSER) {
            HotUpdate();
        }
        ThingsMove();
        HuPrcVSleep();
    }
}

void EventsCreate(void)
{
    static s32 toadMot[] = { DATA_MAKE_NUM(DATADIR_BGUEST, 1), DATA_NUM_LISTEND };
    const s32 legacy = GWLegacyGet();
    s16 ways[4];
    Vec pos;
    s32 i;

    thingNum = 0;
    forced = 0;
    doorsNow = -1;
    memset(wasBlue, 0, sizeof(wasBlue));
    for (i = 0; i < PLANT_NUM; i++) {
        plantThing[i] = -1;
    }
    board = legacy >= 0 && partyboard_legacy_rom(legacy) == 1 ? legacy : -1;
    if (board < 0) {
        return;
    }
    state = (EventState *)GWSystem.board_data;
    if (!state->ready) {
        state->ready = TRUE;
        state->toll[0] = state->toll[1] = 1;
        for (i = 0; i < 3; i++) {
            state->whomp[i] = BoardRandMod(2);
        }
        state->warp = BoardRandMod(3);
    }
    if (board == BOARD_ETERNAL) { // no way back to the start there without an event
        static const u8 at[] = { 42, 52, 14, 26 };
        for (i = 0; i < ARRAY_COUNT(at); i++) {
            BoardSpace *s = BoardSpaceGet(0, Space(at[i]));
            s32 k, n;
            for (k = n = 0; k < s->link_cnt; k++) {
                if (s->link[k] != Space(10)) {
                    s->link[n++] = s->link[k];
                }
            }
            s->link_cnt = n;
        }
    }
    for (i = 0; i < BoardSpaceCountGet(0); i++) {
        const BoardSpace *s = BoardSpaceGet(0, i + 1);
        base[i].link_cnt = s->link_cnt;
        memcpy(base[i].link, s->link, sizeof(base[i].link));
    }
    LinksApplyAll();
    switch (board) {
        case BOARD_DK:
            for (i = 0; i < 3; i++) {
                BoardSpacePosGet(0, Space(whompAt[i]), &pos);
                whompThing[i] = PropNew(LEGACY_PROP_WHOMP, &pos, 0, 68);
                WhompStand(i, FALSE);
                things[whompThing[i]].pos = things[whompThing[i]].to;
            }
            for (i = 0; i < 2; i++) {
                Between(Space(stoneAt[i][0]), Space(stoneAt[i][1]), 0.5f, 0, &pos);
                stoneThing[i] = PropNew(LEGACY_PROP_COIN_STONE, &pos, 0, 100);
            }
            break;
        case BOARD_PEACH:
            Beside(Space(81), 10.0f, -170.0f, &pos);
            PropNew(LEGACY_PROP_GOOMBA, &pos, 0, 60);
            for (i = 0; i < PLANT_NUM; i++) {
                PlantShow(i);
            }
            break;
        case BOARD_YOSHI:
            for (i = 0; i < 2; i++) { // the first two things
                Between(Space(thwompAt[i][0]), Space(thwompAt[i][1]), 0.3f, 0, &pos);
                things[PropNew(LEGACY_PROP_THWOMP, &pos, 0, 90)].bob = 14;
            }
            break;
        case BOARD_WARIO:
            for (i = 0; i < 4; i++) {
                WaysGet(Space(cannonAt[i]), ways);
                Beside(Space(cannonAt[i]), 0, -30.0f, &pos);
                cannonThing[i] = PropNew(LEGACY_PROP_CANNON, &pos, 0, 90);
                Beside(Space(cannonAt[i]), 170.0f, 40.0f, &pos);
                PropNew(i & 1 ? LEGACY_PROP_BOBOMB_BLACK : LEGACY_PROP_BOBOMB_RED, &pos, 0, 50);
            }
            { // in the middle of his hill, where the picture has it
                static const u8 ring[] = { 43, 44, 45, 93, 46, 47, 48 };
                Vec sum = { 0, 0, 0 };
                for (i = 0; i < ARRAY_COUNT(ring); i++) {
                    BoardSpacePosGet(0, Space(ring[i]), &pos);
                    VECAdd(&sum, &pos, &sum);
                }
                VECScale(&sum, &pos, 1.0f / ARRAY_COUNT(ring));
                cannonThing[4] = PropNew(LEGACY_PROP_BOWSER_CANNON, &pos, 0, 110);
            }
            Beside(Space(89), 0, 150.0f, &pos); // a shop is on the other side of the path
            pos.y += 60.0f;
            flyGuy = PropNew(LEGACY_PROP_FLY_GUY, &pos, 0, 50);
            things[flyGuy].bob = 16;
            CannonsTurn();
            break;
        case BOARD_LUIGI:
            for (i = 0; i < DOOR_NUM; i++) {
                DoorPlace(i, &pos);
                doorThing[i] = PropNew(doorTbl[i].blue ? LEGACY_PROP_DOOR_BLUE : LEGACY_PROP_DOOR_RED, &pos, 0, 0);
            }
            doorsNow = DoorsGet();
            break;
        case BOARD_MARIO:
            Beside(Space(60), 0, -120.0f, &pos);
            towerThing[0] = ThingNew(DATA_MAKE_NUM(DATADIR_BGUEST, 0), toadMot, pos.x, pos.y, pos.z, 0, 50);
            towerThing[1] = PropNew(LEGACY_PROP_BOWSER, &pos, 0, 110);
            TowerShow(TRUE);
            break;
        case BOARD_BOWSER: // EventsProcess colors the spaces, after the mods have made theirs out of blue ones
            break;
        case BOARD_ETERNAL:
            Beside(Space(87), 0, -150.0f, &pos);
            PropNew(LEGACY_PROP_BOWSER, &pos, 0, 110);
            boardStarDuelHook = StarDuel;
            break;
    }
    process = HuPrcChildCreate(EventsProcess, 0x2004, 0x2000, 0, boardMainProc);
}

void EventsDestroy(void)
{
    s32 i;

    boardStarDuelHook = NULL;
    if (board < 0) {
        return;
    }
    if (process) {
        HuPrcKill(process);
        process = NULL;
    }
    for (i = 0; i < thingNum; i++) {
        ThingKill(i);
    }
    thingNum = 0;
    board = -1;
}

// ---- Whose plant it is
void EventsDraw(void)
{
    static const GXColor color[4] = { { 235, 60, 60, 255 }, { 70, 120, 255, 255 }, { 255, 215, 40, 255 }, { 60, 200, 80, 255 } };
    s32 i, k;

    if (board != BOARD_PEACH) {
        return;
    }
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    for (i = 0; i < PLANT_NUM; i++) {
        const Thing *t = plantThing[i] >= 0 ? &things[plantThing[i]] : NULL;
        GXColor c;
        if (t == NULL || state->plant[i] == 0) {
            continue;
        }
        c = color[GWPlayer[state->plant[i] - 1].port & 3];
        GXSetTevColor(GX_TEVREG0, c);
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 2 * 25);
        for (k = 0; k <= 24; k++) {
            const f32 x = sind(k * 15.0f), z = cosd(k * 15.0f);
            GXPosition3f32(t->pos.x + 46.0f * x, t->pos.y + 6.0f, t->pos.z + 46.0f * z);
            GXTexCoord2f32(0.5f, 0.5f);
            GXPosition3f32(t->pos.x + 64.0f * x, t->pos.y + 6.0f, t->pos.z + 64.0f * z);
            GXTexCoord2f32(0.5f, 0.5f);
        }
        GXEnd();
    }
}
