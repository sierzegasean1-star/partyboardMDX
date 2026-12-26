// The events of the boards of Mario Party 2: pirates and Sushi, the Steamer, speeders and Bowser's beam, warps and a UFO,
// day and night, pipes and the parade. The places, prices and rules are those of the old game. What this game has in its
// own way (the bank, the shops, Boo's house) is not here.
#include "events_lib.h"

#include "game/wipe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BOARD_PIRATE = 8, BOARD_WESTERN, BOARD_SPACE, BOARD_MYSTERY, BOARD_HORROR, BOARD_BOWSER_LAND };

// Saved with the game
typedef struct {
    u8 ready;
    u8 turn; // the last one that has begun
    u8 toll[2]; // of the Thwomps
    u8 train; // the station where the Steamer is
    u8 count; // of Bowser's countdown
    u8 patrol[2]; // the Snifit waits at this lane
    u8 time; // 0 and 1: day, 2 and 3: night
    u8 whomp[3]; // which way each one guards
    u8 route[3]; // which way the parade takes at each office
} EventState;

static EventState *state;
static s32 board = -1;
static const u8 homeAt[] = { 114, 165, 132, 102, 141, 128 }; // where every board starts

#define PARADE_EVERY 5

// ---- A way along places of the old game, for everything that drives
#define WAY_MAX 64
static Vec way[WAY_MAX];
static f32 wayAt[WAY_MAX]; // how far it is from the start
static s32 wayNum;

static void WayAddPos(const Vec *pos)
{
    if (wayNum == WAY_MAX) {
        return;
    }
    way[wayNum] = *pos;
    wayAt[wayNum] = 0;
    if (wayNum > 0) {
        const f32 x = pos->x - way[wayNum - 1].x, z = pos->z - way[wayNum - 1].z;
        wayAt[wayNum] = wayAt[wayNum - 1] + sqrtf(x * x + z * z);
    }
    wayNum++;
}

static void WayAdd(const u8 *list, s32 num)
{
    s32 i;

    for (i = 0; i < num; i++) {
        Vec pos;
        EvPlaceGet(list[i], &pos);
        WayAddPos(&pos);
    }
}

static f32 WayLength(void)
{
    return wayAt[wayNum - 1];
}

static void WayPos(f32 at, Vec *pos) // straight on before the start and after the end
{
    f32 part;
    s32 i = 1;

    while (i < wayNum - 1 && at > wayAt[i]) {
        i++;
    }
    part = wayAt[i] - wayAt[i - 1];
    part = part < 1.0f ? 0 : (at - wayAt[i - 1]) / part;
    pos->x = way[i - 1].x + (way[i].x - way[i - 1].x) * part;
    pos->y = way[i - 1].y;
    pos->z = way[i - 1].z + (way[i].z - way[i - 1].z) * part;
}

static f32 WayTurn(f32 at) // where something that drives there looks
{
    Vec from, to;

    WayPos(at - 70.0f, &from);
    WayPos(at + 70.0f, &to);
    return EvDirection(&from, &to);
}

static f32 WayNear(const Vec *pos) // the place on the way that is nearest
{
    f32 best = 1e12f, at = 0, d;

    for (d = 0; d < WayLength(); d += 25.0f) {
        Vec p;
        f32 far2;
        WayPos(d, &p);
        far2 = (p.x - pos->x) * (p.x - pos->x) + (p.z - pos->z) * (p.z - pos->z);
        if (far2 < best) {
            best = far2;
            at = d;
        }
    }
    return at;
}

static void ThingDrive(s32 thing, f32 at)
{
    Vec pos;

    WayPos(at, &pos);
    EvThingPut(thing, &pos, WayTurn(at));
}

static u8 PlayersOn(const u8 *list, s32 num) // a bit for everybody who is on one of these spaces
{
    u8 who = 0;
    s32 i, p;

    for (p = 0; p < 4; p++) {
        for (i = 0; i < num; i++) {
            if (GWPlayer[p].space_curr == EvSpace(list[i])) {
                who |= 1 << p;
            }
        }
    }
    return who;
}

// ---- Players who are thrown off the board, and land at the start
static struct {
    BOOL hit;
    Vec at, speed;
} knock[4];

static void KnockClear(void)
{
    memset(knock, 0, sizeof(knock));
}

static void KnockStart(s32 player, f32 turn) // the way that he flies
{
    knock[player].hit = TRUE;
    BoardPlayerPosGet(player, &knock[player].at);
    knock[player].speed.x = 13.0f * sind(turn);
    knock[player].speed.y = 44.0f;
    knock[player].speed.z = 13.0f * cosd(turn);
    HuAudFXPlay(837);
    omVibrate(player, 12, 4, 2);
}

static void KnockStep(void)
{
    s32 i;

    for (i = 0; i < 4; i++) {
        Vec *at = &knock[i].at;
        if (!knock[i].hit) {
            continue;
        }
        VECAdd(at, &knock[i].speed, at);
        BoardPlayerPosSetV(i, at);
        BoardPlayerRotSet(i, 0, at->y, at->y * 0.5f);
        EvPlayerShow(i, at->y < 2100.0f);
    }
}

static void Wait(s32 frames) // while they fly
{
    while (frames-- > 0) {
        KnockStep();
        HuPrcVSleep();
    }
}

static void Hop(s32 player, const Vec *to, f32 height, s32 frames)
{
    Vec from, pos;
    s32 i;

    BoardPlayerPosGet(player, &from);
    BoardPlayerRotSet(player, 0, EvDirection(&from, to), 0);
    for (i = 1; i <= frames; i++) {
        const f32 t = (f32)i / frames;
        pos.x = from.x + (to->x - from.x) * t;
        pos.y = from.y + (to->y - from.y) * t + 4 * height * t * (1 - t);
        pos.z = from.z + (to->z - from.z) * t;
        BoardPlayerPosSetV(player, &pos);
        HuPrcVSleep();
    }
}

// All of them jump from where they are to this space at the same time
static void HopAll(u8 who, s32 space, f32 height, s32 frames)
{
    Vec from[4], to;
    s32 i, p;

    BoardSpacePosGet(0, space, &to);
    for (p = 0; p < 4; p++) {
        BoardPlayerPosGet(p, &from[p]);
    }
    HuAudFXPlay(842);
    for (i = 1; i <= frames; i++) {
        const f32 t = (f32)i / frames;
        for (p = 0; p < 4; p++) {
            Vec pos;
            if (!(who >> p & 1)) {
                continue;
            }
            pos.x = from[p].x + (to.x + (p & 1 ? 60.0f : -60.0f) - from[p].x) * t;
            pos.y = from[p].y + (to.y - from[p].y) * t + 4 * height * t * (1 - t);
            pos.z = from[p].z + (to.z + (p & 2 ? 45.0f : -45.0f) - from[p].z) * t;
            BoardPlayerPosSetV(p, &pos);
            BoardPlayerRotSet(p, 0, 720.0f * t, 0);
        }
        HuPrcVSleep();
    }
    HuAudFXPlay(829);
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            BoardPlayerRotSet(p, 0, 0, 0);
            EvPlaceOn(p, space);
            BoardPlayerIdleSet(p);
        }
    }
}

static void HomeDrop(u8 who) // from the sky to the start of the board
{
    const s32 start = EvSpace(homeAt[board - BOARD_PIRATE]);
    Vec pos;
    s32 p;

    if (who == 0) {
        return;
    }
    Wait(50);
    KnockClear();
    EvLookAtSpace(start, 0);
    BoardSpacePosGet(0, start, &pos);
    pos.y += 1500.0f;
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            BoardPlayerPosSetV(p, &pos);
            EvPlayerShow(p, TRUE);
        }
    }
    HopAll(who, start, 0, 45);
    BoardCameraQuakeSet(20, 20.0f);
    HuPrcSleep(40);
}

// ---- What is only light: a beam from above, the one of Bowser, and the figures of his countdown
static struct {
    f32 now, to; // how bright
    Vec at;
    f32 top, wide;
    GXColor color;
} light;
static f32 beam; // how wide

static void LightOn(const Vec *at, f32 top, f32 wide, u8 r, u8 g, u8 b)
{
    light.at = *at;
    light.top = top;
    light.wide = wide;
    light.color.r = r;
    light.color.g = g;
    light.color.b = b;
    light.to = 1;
}

// ---- Pirate Land
static const u8 bridges[2][14] = { { 8, 9, 10, 12, 13, 14, 15, 58, 59, 60, 61, 62, 63, 64 }, { 23, 24, 25, 26, 42, 43, 45, 46, 47, 48 } };
static const u8 bridgesNum[2] = { 14, 10 };
static const u8 shipAt[2] = { 104, 105 };
static const u8 dockAt[3] = { 3, 20, 29 }, pierAt[3] = { 118, 116, 117 }, waterAt[3] = { 98, 99, 100 };
static const u8 thwompAt[2][3] = { { 120, 111, 16 }, { 122, 112, 23 } }; // where, the way that it guards, the other one

static void ShipFire(s32 player, s32 ship)
{
    u8 hit = 0;
    s32 ball = -1;
    s32 i, k, p;
    Vec from;

    EvSay(PORTRAIT_NONE, "Ahoy! The {pirate ship} opens fire\non the bridges!");
    EvPlaceGet(shipAt[ship], &from);
    from.y += 200.0f;
    KnockClear();
    for (i = 0; i < bridgesNum[ship]; i++) {
        const u8 who = PlayersOn(&bridges[ship][i], 1);
        Vec to;
        if (who == 0) {
            continue;
        }
        BoardSpacePosGet(0, EvSpace(bridges[ship][i]), &to);
        if (ball < 0) { // the camera follows it
            ball = EvPropNew(LEGACY_PROP2_CANNONBALL, &from, 0, 50);
            EvLookAt(ball, 0);
        }
        EvThingPut(ball, &from, 0);
        HuAudFXPlay(829);
        BoardCameraQuakeSet(12, 16.0f);
        for (k = 1; k <= 55; k++) {
            const f32 t = k / 55.0f;
            Vec pos;
            pos.x = from.x + (to.x - from.x) * t;
            pos.y = from.y + (to.y + 60.0f - from.y) * t + 4 * 520.0f * t * (1 - t);
            pos.z = from.z + (to.z - from.z) * t;
            EvThingPut(ball, &pos, 0);
            Wait(1);
        }
        HuAudFXPlay(829);
        BoardCameraQuakeSet(24, 40.0f);
        for (p = 0; p < 4; p++) {
            if (who >> p & 1) {
                KnockStart(p, EvDirection(&from, &to));
            }
        }
        hit |= who;
        Wait(20);
    }
    if (ball >= 0) {
        EvThingShow(ball, FALSE);
    }
    HomeDrop(hit);
    if (ball >= 0) {
        EvThingKill(ball);
    }
}

static void SushiRide(s32 player, s32 i)
{
    const s32 next = (i + 1) % 3;
    const s32 price = BoardPlayerCoinsGet(player) < 5 ? BoardPlayerCoinsGet(player) : 5;
    Vec pier, water, goal, pos, land;
    s32 fish, k;

    BoardCameraViewSet(2);
    EvLookFront(player);
    BoardCameraMotionWait();
    EvPlaceGet(pierAt[i], &pier);
    EvPlaceGet(waterAt[i], &water);
    EvPlaceGet(waterAt[next], &goal);
    pos = water;
    pos.y -= 420.0f;
    water.y -= 70.0f;
    goal.y -= 70.0f;
    fish = EvPropNew(LEGACY_PROP2_SUSHI, &pos, EvDirection(&water, &pier), 0);
    evThings[fish].to = water;
    HuAudFXPlay(842);
    HuPrcSleep(30);
    if (price > 0) {
        EvSay(PORTRAIT_NONE, "It's {Sushi} the shark! He takes you to the\nnext dock, and {%d Coin%s} for it.", price, price == 1 ? "" : "s");
        EvCoinsChange(player, -price);
    }
    else {
        EvSay(PORTRAIT_NONE, "It's {Sushi} the shark! No Coins? He feels\nsorry for you, and takes you along.");
    }
    Hop(player, &pier, 60.0f, 24);
    pos = water;
    pos.y += 190.0f;
    HuAudFXPlay(842);
    Hop(player, &pos, 160.0f, 24);
    evThings[fish].rotTo = EvDirection(&water, &goal);
    HuPrcSleep(20);
    for (k = 1; k <= 110; k++) {
        const f32 t = k / 110.0f;
        pos.x = water.x + (goal.x - water.x) * t;
        pos.y = water.y + 45.0f * fabsf(sind(t * 720.0f));
        pos.z = water.z + (goal.z - water.z) * t;
        EvThingPut(fish, &pos, EvDirection(&water, &goal));
        pos.y += 190.0f;
        BoardPlayerPosSetV(player, &pos);
        BoardPlayerRotSet(player, 0, EvDirection(&water, &goal), 0);
        HuPrcVSleep();
    }
    EvPlaceGet(pierAt[next], &pier);
    BoardSpacePosGet(0, EvSpace(dockAt[next]), &land);
    HuAudFXPlay(842);
    Hop(player, &pier, 160.0f, 24);
    evThings[fish].to.y -= 450.0f;
    Hop(player, &land, 60.0f, 24);
    BoardPlayerRotSet(player, 0, 0, 0);
    EvPlaceOn(player, EvSpace(dockAt[next]));
    BoardPlayerIdleSet(player);
    HuPrcSleep(20);
    EvThingKill(fish);
}

static void BlueLand(s32 player, s32 space)
{
    const s32 i = EvFind(dockAt, 3, 1, partyboard_legacy_original(space));

    if (i >= 0) {
        SushiRide(player, i);
    }
}

// ---- Western Land
static const u8 rail[] = { 29, 30, 31, 32, 1, 2, 3, 25, 26, 61, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 0, 11, 22, 27, 28, 29 };
static const u8 railStop[3] = { 0, 10, 18 }; // where in there the stations are: below, on the left, above
static const u8 stationAt[3] = { 174, 176, 178 };
static const u8 trackAt[3][17] = { // the spaces that lie on the rails after every station
    { 45, 52, 53, 54, 55, 56, 57, 58, 59, 61, 62, 63, 64, 65 },
    { 68, 69, 70, 72, 73, 74, 75, 76, 77, 78, 79, 80, 82 },
    { 85, 86, 87, 88, 89, 90, 91, 93, 94, 95, 96, 97, 101, 92, 103, 114, 125 },
};
static const u8 trackNum[3] = { 14, 13, 17 };
static const f32 wagonAt[4] = { 0, 300.0f, 530.0f, 760.0f };
static s32 trainThing[4];

static void RailWay(void)
{
    s32 i;

    wayNum = 0;
    for (i = 0; i < ARRAY_COUNT(rail); i++) {
        Vec pos;
        partyboard_legacy_place(rail[i], &pos);
        WayAddPos(&pos);
    }
}

static void TrainPut(f32 at) // the engine; the way must be the one of the rails
{
    s32 i;

    for (i = 0; i < 4; i++) {
        f32 d = at - wagonAt[i];
        while (d < 0) {
            d += WayLength();
        }
        while (d >= WayLength()) {
            d -= WayLength();
        }
        ThingDrive(trainThing[i], d);
    }
}

static f32 TrainStop(s32 station)
{
    return wayAt[railStop[station]];
}

// To the next station, or back to the last one. rider: who is on it, or -1. Returns who was in the way.
static u8 TrainRun(BOOL back, s32 rider)
{
    const s32 from = state->train, to = (from + (back ? 2 : 1)) % 3, part = back ? to : from;
    f32 at, goal, meet[4], speed = 4.0f;
    u8 who, hit = 0;
    s32 p, time = 0;

    RailWay();
    at = TrainStop(from);
    goal = TrainStop(to);
    if (back && goal > at) {
        at += WayLength();
    }
    if (!back && goal < at) {
        goal += WayLength();
    }
    who = PlayersOn(trackAt[part], trackNum[part]);
    if (rider >= 0) {
        who &= ~(1 << rider);
    }
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            Vec pos;
            BoardPlayerPosGet(p, &pos);
            meet[p] = WayNear(&pos);
            if (meet[p] < TrainStop(part)) { // the last part goes on over the start
                meet[p] += WayLength();
            }
        }
    }
    KnockClear();
    EvLookAt(trainThing[0], 0);
    HuAudFXPlay(842);
    while (at != goal) {
        const f32 left = fabsf(goal - at);
        speed += speed < 38.0f ? 0.8f : 0;
        if (left < 900.0f) { // it brakes
            const f32 slow = 5.0f + left / 27.0f;
            speed = speed > slow ? slow : speed;
        }
        at += back ? -speed : speed;
        if (left <= speed) {
            at = goal;
        }
        TrainPut(at);
        if (rider >= 0) {
            Vec pos = evThings[trainThing[0]].pos;
            pos.y += 250.0f;
            BoardPlayerPosSetV(rider, &pos);
            BoardPlayerRotSet(rider, 0, evThings[trainThing[0]].rot, 0);
        }
        for (p = 0; p < 4; p++) {
            const f32 front = back ? at - wagonAt[3] - 100.0f : at + 150.0f;
            if ((who & ~hit) >> p & 1 && (back ? front <= meet[p] : front >= meet[p])) {
                hit |= 1 << p;
                HuAudFXPlay(829);
                BoardCameraQuakeSet(16, 26.0f);
                KnockStart(p, evThings[trainThing[0]].rot + (back ? 180.0f : 0) + (p & 1 ? 50.0f : -50.0f));
            }
        }
        if (time++ % 22 == 0) {
            HuAudFXPlay(829);
        }
        Wait(1);
    }
    state->train = to;
    HuPrcSleep(20);
    HomeDrop(hit);
    return hit;
}

static BOOL StationMeet(s32 player)
{
    const s32 here = EvStarStepsGet(GWPlayer[player].space_curr);
    const s32 next = EvStarStepsGet(EvSpace(stationAt[(state->train + 1) % 3])), last = EvStarStepsGet(EvSpace(stationAt[(state->train + 2) % 3]));
    Vec pos;
    BOOL back;

    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_NONE, "The {Steamer} is waiting here, but a ticket\ncosts {5 Coins}.");
        EvTalkEnd(player);
        return FALSE;
    }
    if (!EvAsk(PORTRAIT_NONE, (next + last) / 2 + 6 < here && BoardPlayerCoinsGet(player) >= 25, "The {Steamer} is waiting here! Take a ride\nto another station for {5 Coins}?")) {
        EvTalkEnd(player);
        return FALSE;
    }
    EvCoinsChange(player, -5);
    EvSay(PORTRAIT_NONE, "The block decides. {Toad} means forward,\nand the {Goomba} means backward.");
    back = !EvRouletteSpin(player, LEGACY_PROP2_TOAD, LEGACY_PROP2_GOOMBA);
    EvSay(PORTRAIT_NONE, back ? "Backward! The Steamer isn't good at that,\nso hold on tight!" : "Forward! Full steam ahead!");
    pos = evThings[trainThing[0]].pos;
    pos.y += 250.0f;
    HuAudFXPlay(842);
    Hop(player, &pos, 200.0f, 30);
    TrainRun(back, player);
    BoardCameraTargetPlayerSet(player);
    BoardSpacePosGet(0, EvSpace(stationAt[state->train]), &pos);
    HuAudFXPlay(842);
    Hop(player, &pos, 160.0f, 30);
    BoardPlayerRotSet(player, 0, 0, 0);
    EvPlaceOn(player, EvSpace(stationAt[state->train]));
    BoardPlayerIdleSet(player);
    EvTalkEnd(player);
    return TRUE;
}

static void PartyMeet(s32 player) // everybody has to come
{
    const s32 here = GWPlayer[player].space_curr;
    s32 far2 = 0, i;
    u8 others = 0;

    for (i = 0; i < 4; i++) {
        if (i != player && GWPlayer[i].space_curr != here) {
            others |= 1 << i;
            far2 += EvStarStepsGet(here) - EvStarStepsGet(GWPlayer[i].space_curr);
        }
    }
    if (others == 0) {
        return;
    }
    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 20) {
        EvSay(PORTRAIT_NONE, "This is the {milk bar}. For {20 Coins} there is\na party, and everybody has to come!");
    }
    else if (EvAsk(PORTRAIT_NONE, far2 >= 24 && BoardPlayerCoinsGet(player) >= 40, "This is the {milk bar}. Throw a party for\n{20 Coins}? Everybody has to come here!")) {
        EvCoinsChange(player, -20);
        EvSay(PORTRAIT_NONE, "Hey, everybody! The {party} is over here!");
        HopAll(others, here, 900.0f, 80);
        for (i = 0; i < 4; i++) {
            BoardPlayerMotionStart(i, 7, HU3D_MOTATTR_NONE);
        }
        BoardPlayerMotionEndWait(player);
        for (i = 0; i < 4; i++) {
            BoardPlayerIdleSet(i);
        }
    }
    EvTalkEnd(player);
}

// ---- Space Land
static const u8 laneAt[2][32] = { // the ones that speeders take, and the rest of the way with the patrol behind them
    { 113, 14, 13, 12, 11, 98, 87, 76, 65, 54, 43, 32, 21, 10, 114 },
    { 117, 41, 40, 39, 38, 37, 36, 35, 34, 33, 4, 31, 30, 29, 118 },
};
static const u8 laneNum[2] = { 15, 15 };
static const u8 chaseAt[2][32] = {
    { 113, 14, 13, 12, 11, 98, 87, 76, 65, 54, 43, 32, 21, 10, 7, 53, 6, 52, 51, 50, 49, 5, 48, 47, 46, 115 },
    { 117, 41, 40, 39, 38, 37, 36, 35, 34, 33, 4, 31, 30, 29, 3, 28, 27, 26, 2, 25, 24, 23, 22, 20, 19, 119 },
};
static const u8 chaseNum[2] = { 26, 26 };
static const u8 laneEnd[2][2] = { { 53, 61 }, { 28, 55 } }; // where they leave the players, without and with the patrol
static const u8 officeAt[2] = { 7, 3 };
static const u8 parkAt[2][2] = { { 114, 133 }, { 118, 136 } }; // the Snifit's car, without and with an order
static const u8 spokeAt[4] = { 69, 95, 74, 101 }; // the first spaces after the middle
static const u8 beamAt[] = { 44, 42, 8, 61, 62, 63, 64, 66, 67, 68, 141, 120, 143, 60, 59, 58, 57, 56, 55, 0, 16, 17 };
static s32 patrolThing[2];

static void PatrolPark(s32 lane)
{
    EvPlaceGet(parkAt[lane][state->patrol[lane]], &evThings[patrolThing[lane]].to);
    evThings[patrolThing[lane]].rotTo = lane == 0 ? -90.0f : 90.0f;
}

static void SpeederChase(s32 player, s32 lane)
{
    const BOOL patrol = state->patrol[lane];
    const u8 *list = patrol ? chaseAt[lane] : laneAt[lane];
    const s32 num = patrol ? chaseNum[lane] : laneNum[lane];
    const u8 who = PlayersOn(list, num);
    f32 meet[4], at;
    u8 run = 0;
    s32 car, p, time = 0;
    Vec pos;

    EvSay(PORTRAIT_NONE, "Watch out! A {speeder} is coming!");
    wayNum = 0;
    WayAdd(list, num);
    WayPos(-900.0f, &pos);
    car = EvPropNew(lane == 0 ? LEGACY_PROP2_SPEEDER_THWOMP : LEGACY_PROP2_SPEEDER_WHOMP, &pos, WayTurn(0), 110);
    for (p = 0; p < 4; p++) {
        BoardPlayerPosGet(p, &pos);
        meet[p] = WayNear(&pos);
    }
    HuAudFXPlay(841);
    BoardCameraMotionWait();
    BoardCameraTargetModelSet(evThings[car].mdl);
    for (at = -900.0f; at < WayLength(); at += 40.0f) {
        s32 place = 0;
        ThingDrive(car, at);
        if (patrol) {
            ThingDrive(patrolThing[lane], at - 620.0f);
        }
        for (p = 0; p < 4; p++) {
            if (!(who >> p & 1)) {
                continue;
            }
            if (!(run >> p & 1)) {
                if (at + 260.0f < meet[p]) {
                    continue;
                }
                run |= 1 << p;
                HuAudFXPlay(837);
                BoardPlayerMotionStart(p, 2, HU3D_MOTATTR_LOOP);
            }
            {
                const f32 d = at + 260.0f + 75.0f * place++;
                WayPos(d < WayLength() ? d : WayLength(), &pos);
                pos.y += 30.0f * fabsf(sind(time * 24.0f + p * 60.0f));
                BoardPlayerPosSetV(p, &pos);
                BoardPlayerRotSet(p, 0, WayTurn(at), 0);
            }
        }
        if (time++ % 30 == 0) {
            HuAudFXPlay(patrol ? 0x302 : 841);
        }
        HuPrcVSleep();
    }
    HopAll(run, EvSpace(laneEnd[lane][patrol]), 200.0f, 30);
    if (patrol) {
        state->patrol[lane] = FALSE;
        EvSay(PORTRAIT_NONE, "The {Snifit Patrol} caught the speeder!\nTheir work here is done.");
    }
    EvLookAtPlayer(player);
    EvThingKill(car);
    PatrolPark(lane);
}

static void PatrolMeet(s32 player, s32 lane)
{
    if (state->patrol[lane]) {
        return; // out on patrol
    }
    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_NONE, "This is the {Snifit Patrol}. They want {5 Coins}\nfor a speed trap.");
    }
    else if (EvAsk(PORTRAIT_NONE, BoardPlayerCoinsGet(player) >= 40 && BoardRandMod(4) == 0,
                 "This is the {Snifit Patrol}. For {5 Coins} they\nchase the next speeder. Set a trap?")) {
        EvCoinsChange(player, -5);
        state->patrol[lane] = TRUE;
        PatrolPark(lane);
        HuAudFXPlay(0x302);
        EvSay(PORTRAIT_NONE, "The trap is set. Whoever is in the way\nwill go for a much longer ride!");
    }
    EvTalkEnd(player);
}

static void BeamFire(s32 player)
{
    const u8 who = PlayersOn(beamAt, ARRAY_COUNT(beamAt));
    u8 hit = 0;
    s32 p, i, all = 0;

    for (p = 0; p < 4; p++) {
        if (who >> p & 1 && BoardPlayerCoinsGet(p) > 0) {
            hit |= 1 << p;
        }
    }
    if (hit == 0) {
        EvSay(PORTRAIT_BOWSER, "Bowser Coin Beam... Hold your fire! There is\nnobody with Coins down there. Count again!");
        return;
    }
    EvSay(PORTRAIT_BOWSER, "The countdown is over! Fire the\n{Bowser Coin Beam}!");
    HuAudFXPlay(841);
    BoardCameraQuakeSet(100, 40.0f);
    for (i = 0; i < 110; i++) {
        beam = i < 14 ? i / 14.0f : i > 90 ? (110 - i) / 20.0f : 1.0f + 0.14f * sind(i * 47.0f);
        if (i % 16 == 8) {
            HuAudFXPlay(829);
        }
        if (i == 14) {
            for (p = 0; p < 4; p++) {
                if (hit >> p & 1) {
                    BoardPlayerMotionStart(p, 6, HU3D_MOTATTR_NONE);
                    omVibrate(p, 12, 4, 2);
                }
            }
        }
        HuPrcVSleep();
    }
    beam = 0;
    BoardCameraQuakeReset();
    for (p = 0; p < 4; p++) {
        if (hit >> p & 1) {
            BoardPlayerIdleSet(p);
            EvLookAtPlayer(p);
            all += BoardPlayerCoinsGet(p);
            EvCoinsChange(p, -BoardPlayerCoinsGet(p));
        }
    }
    EvSay(PORTRAIT_BOWSER, "Direct hit! {%d Coins}, and all of them\nare mine! Gwah ha ha!", all);
}

static void CountDown(s32 player)
{
    BoardRollDispSet(0);
    BoardPlayerIdleSet(player);
    EvLookAtSpace(EvSpace(120), 0);
    state->count--;
    HuAudFXPlay(state->count ? 0 : 829);
    HuPrcSleep(25);
    if (state->count == 0) {
        BeamFire(player);
        state->count = 5;
    }
    EvTalkEnd(player);
}

// ---- Mystery Land
static const u8 warpAt[5][4] = { { 1, 6, 42, 64 }, { 22, 27, 29, 34 }, { 41, 47, 50, 55 }, { 63, 65, 71, 71 }, { 73, 76, 78, 78 } }; // Happening Spaces of the five places
static const u8 warpTo[4] = { 15, 39, 56, 0 };
static const u8 relicAt[2] = { 103, 109 };
static const u8 curseAt[2] = { 105, 111 };

static void Vanish(s32 player, BOOL in, const Vec *at) // up into the light, or down from it
{
    s32 i;

    for (i = 1; i <= 50; i++) {
        const f32 t = in ? i / 50.0f : 1 - i / 50.0f;
        Vec pos = *at;
        pos.y += 620.0f * t * t;
        BoardPlayerPosSetV(player, &pos);
        BoardPlayerRotSet(player, 0, 1080.0f * t, 0);
        HuPrcVSleep();
    }
    EvPlayerShow(player, !in);
}

static void WarpLand(s32 player, s32 from)
{
    const s32 goal = EvSpace(warpTo[from < 4 ? from : BoardRandMod(4)]);
    Vec pos;

    EvSay(PORTRAIT_NONE, "A strange light! It takes # away!");
    BoardPlayerPosGet(player, &pos);
    LightOn(&pos, 900.0f, 130.0f, 150, 120, 255);
    HuAudFXPlay(842);
    Vanish(player, TRUE, &pos);
    light.to = 0;
    HuPrcSleep(15);
    EvLookAtSpace(goal, 0);
    BoardSpacePosGet(0, goal, &pos);
    LightOn(&pos, 900.0f, 130.0f, 150, 120, 255);
    HuAudFXPlay(842);
    BoardPlayerPosSetV(player, &pos);
    EvPlayerShow(player, TRUE);
    Vanish(player, FALSE, &pos);
    light.to = 0;
    BoardPlayerRotSet(player, 0, 0, 0);
    EvPlaceOn(player, goal);
    BoardPlayerIdleSet(player);
}

static BOOL UfoMeet(s32 player, s32 i)
{
    const s32 here = EvStarStepsGet(GWPlayer[player].space_curr);
    s32 goal = EvSpace(relicAt[!i]);
    const BOOL lost = BoardRandMod(6) == 0;
    s32 ufo;
    Vec pos, high;

    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 10) {
        EvSay(PORTRAIT_NONE, "Throw {10 Coins} from this old stone, and\nsomething in the sky takes you away.");
        EvTalkEnd(player);
        return FALSE;
    }
    if (!EvAsk(PORTRAIT_NONE, EvStarStepsGet(goal) + 6 < here && BoardPlayerCoinsGet(player) >= 30,
            "Throw {10 Coins} from this old stone? Then\nsomething in the sky takes you far away.")) {
        EvTalkEnd(player);
        return FALSE;
    }
    EvCoinsChange(player, -10);
    BoardPlayerPosGet(player, &pos);
    high = pos;
    high.x -= 1600.0f;
    high.y += 1100.0f;
    ufo = EvPropNew(LEGACY_PROP2_UFO, &high, 0, 0);
    evThings[ufo].bob = 12;
    evThings[ufo].to.x = pos.x;
    evThings[ufo].to.y = pos.y + 640.0f;
    HuAudFXPlay(841);
    HuPrcSleep(45);
    EvSay(PORTRAIT_NONE, "It's a {UFO}! And it has seen the message.\nTime to go aboard, earthling!");
    LightOn(&pos, 680.0f, 150.0f, 120, 255, 160);
    HuAudFXPlay(842);
    Vanish(player, TRUE, &pos);
    light.to = 0;
    HuPrcSleep(20);
    if (lost) {
        goal = EvSpace(72);
    }
    EvLookAt(ufo, 0);
    BoardSpacePosGet(0, goal, &pos);
    evThings[ufo].to = pos;
    evThings[ufo].to.y += 640.0f;
    evThings[ufo].rotTo += 720.0f;
    HuAudFXPlay(841);
    HuPrcSleep(40);
    EvLookAtSpace(goal, 0);
    LightOn(&pos, 680.0f, 150.0f, 120, 255, 160);
    HuAudFXPlay(842);
    BoardPlayerPosSetV(player, &pos);
    EvPlayerShow(player, TRUE);
    Vanish(player, FALSE, &pos);
    light.to = 0;
    BoardPlayerRotSet(player, 0, 0, 0);
    EvPlaceOn(player, goal);
    BoardPlayerIdleSet(player);
    if (lost) {
        EvSay(PORTRAIT_NONE, "The {UFO} lost its way! This isn't where\nyou wanted to go. Goodbye, earthling!");
    }
    evThings[ufo].to.x += 2200.0f;
    evThings[ufo].to.y += 900.0f;
    HuPrcSleep(30);
    EvTalkEnd(player);
    EvThingKill(ufo);
    return TRUE;
}

static void CurseMeet(s32 player)
{
    u8 others = 0;
    s32 who = -1, p;

    for (p = 0; p < 4; p++) {
        if (!BoardDXCurseCheck(p)) {
            others |= 1 << p;
        }
    }
    EvTalkStart(player);
    if (others == 0) {
        EvSay(PORTRAIT_NONE, "Hmm! Everybody has a {Slow Curse} already.\nCome back another time.");
    }
    else if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_NONE, "Hmm! A {Slow Curse} costs {5 Coins}.\nCome back when you have them.");
    }
    else if (EvAsk(PORTRAIT_NONE, BoardPlayerCoinsGet(player) >= 25 && others >> EvLeaderGet(player) & 1 && BoardRandMod(2),
                 "Hmm! Shall we put a {Slow Curse} on somebody\nfor {5 Coins}?")) {
        who = EvPlayerChoose(PORTRAIT_NONE, EvLeaderGet(player), others, "Who shall get the curse?");
    }
    if (who >= 0) {
        EvCoinsChange(player, -5);
        EvLookAtPlayer(who);
        BoardDXCurseSet(who);
        HuAudFXPlay(829);
        BoardPlayerMotionStart(who, 6, HU3D_MOTATTR_NONE);
        HuPrcSleep(30);
        EvSayTo(who, PORTRAIT_NONE, "# is cursed! The next roll will only be\n{1, 2 or 3}.");
        BoardPlayerIdleSet(who);
    }
    EvTalkEnd(player);
}

// ---- Horror Land
static const u8 whompAt[3] = { 4, 16, 9 };
static const u8 whompWay[3][2] = { { 6, 5 }, { 18, 17 }, { 10, 12 } }; // where he can stand, the beginnings of both ways
static const u8 eyeAt[] = { 1, 32, 34, 35, 98, 100, 101, 102, 8, 103, 91, 9, 13 }; // from one end to the other
static s32 whompThing[3];

static BOOL NightGet(void)
{
    return state->time >= 2;
}

static void NightShow(void)
{
    const LegacyGround *ground = partyboard_legacy_ground();

    partyboard_legacy_night(NightGet());
    Hu3DBGColorSet(ground->edge.r, ground->edge.g, ground->edge.b);
}

static void TimeSet(BOOL night)
{
    s32 i;

    HuAudFXPlay(842);
    BoardStatusShowSetAll(0);
    WipeColorSet(0, 0, 0);
    WipeCreate(WIPE_MODE_OUT, WIPE_TYPE_NORMAL, 30);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    state->time = night ? 2 : 0;
    NightShow();
    for (i = 0; i < 10; i++) {
        HuPrcVSleep();
    }
    WipeCreate(WIPE_MODE_IN, WIPE_TYPE_NORMAL, 30);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    BoardStatusShowSetAll(1);
    HuAudFXPlay(night ? 829 : 8);
}

static void WhompStand(s32 i)
{
    EvPlaceGet(whompWay[i][state->whomp[i]], &evThings[whompThing[i]].to);
}

static void WhompMeet(s32 player, s32 i)
{
    const s32 guarded = EvSpace(whompWay[i][state->whomp[i]]), other = EvSpace(whompWay[i][!state->whomp[i]]);
    BOOL pay = FALSE;

    EvTalkStart(player);
    if (NightGet()) {
        EvSay(PORTRAIT_NONE, "At night, magic turns the {Whomp} to stone.\nHe can't move, so take the other way.");
    }
    else if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_NONE, "I'm a {Whomp}, and I guard this way.\nNot even 5 Coins? Then take the other one!");
    }
    else {
        pay = EvAsk(PORTRAIT_NONE, EvStarStepsGet(guarded) + 4 < EvStarStepsGet(other) && BoardPlayerCoinsGet(player) >= 25,
            "I'm a {Whomp}, and I guard this way.\nPay me {5 Coins} to let you pass?");
    }
    if (pay) {
        EvCoinsChange(player, -5);
        HuAudFXPlay(829);
        EvPlaceGet(whompWay[i][!state->whomp[i]], &evThings[whompThing[i]].to);
        state->whomp[i] = !state->whomp[i];
        HuPrcSleep(30);
    }
    else if (!NightGet()) { // he goes where somebody has just been, as soon as nobody is there
        state->whomp[i] = !state->whomp[i];
    }
    EvWayForce(EvSpace(whompAt[i]), pay ? guarded : other);
    EvTalkEnd(player);
}

static BOOL EyeMeet(s32 player, BOOL back)
{
    const s32 num = ARRAY_COUNT(eyeAt), price = NightGet() ? 5 : 10;
    const s32 goal = EvSpace(back ? eyeAt[0] : eyeAt[num - 1]);
    const u8 who = PlayersOn(eyeAt, num) | 1 << player;
    f32 meet[4], at;
    u8 run = 0;
    s32 eye, i, p, time = 0;
    Vec pos;

    EvTalkStart(player);
    BoardPlayerPosGet(player, &pos);
    pos.x += 210.0f;
    pos.y += 170.0f;
    eye = EvPropNew(LEGACY_PROP2_EYE, &pos, 0, 60);
    evThings[eye].scale = 0.05f;
    evThings[eye].bob = 10;
    HuAudFXPlay(842);
    HuPrcSleep(25);
    if (BoardPlayerCoinsGet(player) < price) {
        EvSay(PORTRAIT_NONE, "I am {Mr. I}. My magic takes people far away,\nbut not without {%d Coins}.", price);
        i = FALSE;
    }
    else {
        i = EvAsk(PORTRAIT_NONE, EvStarStepsGet(goal) + 6 < EvStarStepsGet(GWPlayer[player].space_curr) && BoardPlayerCoinsGet(player) >= 25,
            "I am {Mr. I}. Shall my magic take you to the\nother end of the forest for {%d Coins}?", price);
    }
    if (!i) {
        evThings[eye].scaleTo = 0.02f;
        HuPrcSleep(20);
        EvThingKill(eye);
        EvTalkEnd(player);
        return FALSE;
    }
    EvCoinsChange(player, -price);
    wayNum = 0;
    for (i = 0; i < num; i++) {
        WayAdd(&eyeAt[back ? num - 1 - i : i], 1);
    }
    for (p = 0; p < 4; p++) {
        BoardPlayerPosGet(p, &pos);
        meet[p] = p == player ? 0 : WayNear(&pos);
    }
    HuAudFXPlay(841);
    BoardCameraTargetModelSet(evThings[eye].mdl);
    for (at = 0; at < WayLength(); at += 26.0f, time++) { // around him goes everybody who was in the way
        s32 place = 0;
        WayPos(at, &pos);
        pos.y += 230.0f;
        EvThingPut(eye, &pos, time * 14.0f);
        for (p = 0; p < 4; p++) {
            const f32 turn = time * 13.0f + 90.0f * place;
            if (!(who >> p & 1) || at < meet[p]) {
                continue;
            }
            if (!(run >> p & 1)) {
                run |= 1 << p;
                HuAudFXPlay(837);
            }
            place++;
            WayPos(at, &pos);
            pos.x += 170.0f * sind(turn);
            pos.y += 90.0f + 30.0f * sind(time * 9.0f + p * 90.0f);
            pos.z += 170.0f * cosd(turn);
            BoardPlayerPosSetV(p, &pos);
            BoardPlayerRotSet(p, 0, turn, 0);
        }
        HuPrcVSleep();
    }
    EvLookAtSpace(goal, 0);
    HopAll(run, goal, 120.0f, 24);
    evThings[eye].scaleTo = 0.02f;
    HuPrcSleep(25);
    EvThingKill(eye);
    EvTalkEnd(player);
    return TRUE;
}

static void MansionMeet(s32 player)
{
    if (NightGet()) {
        return; // there is a noise inside, but nobody opens
    }
    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 10) {
        EvSay(PORTRAIT_NONE, "Welcome to the {Mystery Mansion}. Our lamp of\ndarkness costs {10 Coins}. A pity!");
    }
    else if (EvAsk(PORTRAIT_NONE, BoardPlayerCoinsGet(player) >= 60 && BoardRandMod(3) == 0,
                 "Welcome to the {Mystery Mansion}. Light the\nlamp of darkness for {10 Coins}?")) {
        EvCoinsChange(player, -10);
        TimeSet(TRUE);
        EvSay(PORTRAIT_NONE, "The lamp has turned day into {night}!");
    }
    EvTalkEnd(player);
}

static void DanceMeet(s32 player)
{
    s32 ghost[6];
    s32 i, k;
    Vec at;

    if (!NightGet()) {
        return;
    }
    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 10) {
        EvSay(PORTRAIT_NONE, "Hee hee hee! The {ghosts} are dancing here,\nbut only with people who have 10 Coins!");
        EvTalkEnd(player);
        return;
    }
    if (EvAsk(PORTRAIT_NONE, BoardPlayerCoinsGet(player) >= 60 && BoardRandMod(3) == 0, "Hee hee hee! Will you dance with the {ghosts}\nall night long? It's {10 Coins}.")) {
        EvCoinsChange(player, -10);
        BoardPlayerPosGet(player, &at);
        for (i = 0; i < 6; i++) {
            ghost[i] = EvPropNew(i == 5 ? LEGACY_PROP2_EYE : LEGACY_PROP2_BOO, &at, 0, 0);
            evThings[ghost[i]].scale = 0.05f;
        }
        HuAudFXPlay(842);
        for (k = 0; k < 230; k++) {
            for (i = 0; i < 6; i++) {
                const f32 turn = k * 3.2f + i * 60.0f, wide = k < 30 ? k * 9.0f : k > 200 ? 270.0f + (k - 200) * 40.0f : 270.0f;
                Vec pos = at;
                pos.x += wide * sind(turn);
                pos.y += 60.0f + 45.0f * sind(k * 9.0f + i * 120.0f) + (i == 5 ? 80.0f : 0);
                pos.z += wide * cosd(turn);
                evThings[ghost[i]].pos = evThings[ghost[i]].to = pos;
                evThings[ghost[i]].rot = evThings[ghost[i]].rotTo = turn + 180.0f;
            }
            BoardPlayerRotSet(player, 0, k * 9.0f, 0);
            if (k % 40 == 0) {
                HuAudFXPlay(842);
            }
            HuPrcVSleep();
        }
        BoardPlayerRotSet(player, 0, 0, 0);
        for (i = 0; i < 6; i++) {
            EvThingKill(ghost[i]);
        }
        TimeSet(FALSE);
        EvSay(PORTRAIT_NONE, "# danced all night long, and now it's\n{morning}!");
    }
    EvTalkEnd(player);
}

static void BigBooMeet(s32 player)
{
    const s32 coins = BoardPlayerCoinsGet(player);
    s32 rich = 0, star = 0, what = 2, i, boo, all = 0;
    Vec pos;

    if (!NightGet()) {
        return; // only a statue
    }
    for (i = 0; i < 4; i++) {
        if (i != player) {
            rich += BoardPlayerCoinsGet(i) > 0;
            star += GWStarsGet(i) > 0;
        }
    }
    EvTalkStart(player);
    EvBeside(GWPlayer[player].space_curr, 270.0f, -60.0f, &pos);
    boo = EvPropNew(LEGACY_PROP2_BOO, &pos, 0, 150);
    evThings[boo].scale = 0.05f;
    evThings[boo].scaleTo = 2.4f;
    evThings[boo].bob = 14;
    HuAudFXPlay(842);
    HuPrcSleep(30);
    if (coins < 15 || rich + star == 0) {
        EvSay(PORTRAIT_NONE, "I'm {Big Boo}! I steal from everybody at once,\nfor {15 Coins}. But not for you!");
    }
    else if (coins >= 150 && star > 0) {
        what = EvChoose(PORTRAIT_NONE, 1, "I'm {Big Boo}! I steal from all of them at once!\n|Coins, for {15 Coins}\n|Stars, for {150 Coins}\n|No, thanks");
    }
    else if (rich > 0 && EvAsk(PORTRAIT_NONE, TRUE, "I'm {Big Boo}! Shall I steal {Coins} from all\nof them at once for {15 Coins}?")) {
        what = 0;
    }
    if (what < 2) {
        EvCoinsChange(player, what == 0 ? -15 : -150);
        evThings[boo].to.y += 1500.0f;
        HuPrcSleep(30);
        for (i = 0; i < 4; i++) {
            if (i == player || (what == 0 ? BoardPlayerCoinsGet(i) : GWStarsGet(i)) == 0) {
                continue;
            }
            EvLookAtPlayer(i);
            HuAudFXPlay(842);
            if (what == 0) {
                const s32 most = 5 + BoardRandMod(11), num = BoardPlayerCoinsGet(i) < most ? BoardPlayerCoinsGet(i) : most;
                EvCoinsChange(i, -num);
                all += num;
            }
            else {
                BoardPlayerStarsAdd(i, -1);
                HuPrcSleep(30);
                all++;
            }
        }
        EvLookAtPlayer(player);
        evThings[boo].to.y -= 1500.0f;
        HuPrcSleep(40);
        if (what == 0) {
            EvSay(PORTRAIT_NONE, "Heh heh heh! Here are {%d Coin%s} for you!", all, all == 1 ? "" : "s");
            EvCoinsChange(player, all);
        }
        else {
            BoardPlayerStarsAdd(player, all);
            HuAudFXPlay(8);
            EvSay(PORTRAIT_NONE, "Heh heh heh! Here %s for you!", all == 1 ? "is a {Star}" : all == 2 ? "are {2 Stars}" : "are {3 Stars}");
        }
    }
    evThings[boo].scaleTo = 0.02f;
    HuPrcSleep(25);
    EvThingKill(boo);
    EvTalkEnd(player);
}

// ---- Bowser Land
static const u8 pipeSpace[8] = { 0, 5, 65, 57, 46, 86, 84, 82 }; // nobody gets out at the last three
static const u8 pipeAt[8] = { 104, 105, 106, 107, 108, 112, 111, 110 };
static const u8 rideIn[3] = { 9, 10, 12 }, rideOut[5] = { 92, 93, 94, 95, 96 };
static const u8 planAt[3] = { 130, 150, 152 }; // the offices
static const u8 planWay[3][3] = { { 39, 60, 40 }, { 7, 8, 8 }, { 21, 20, 20 } }; // the ways that the parade can take there
static const u8 paradeIn[] = { 146, 130 }, paradeOut[] = { 137, 138, 139, 141, 142, 143 };
static const u8 paradeLeft[] = { 60, 61, 62, 63, 64, 65, 134, 67, 68, 69, 70, 71, 72, 73, 150 };
static const u8 paradeRight[] = { 40, 41, 42, 43, 131, 45, 135, 46, 47, 48, 49, 132, 50, 152 };
static const u8 paradeDown[] = { 39, 38, 37, 36, 35, 34, 151, 32, 31, 30, 29, 28, 27, 129, 66, 55, 44, 33, 22, 11, 0 };
static const u8 paradeWest[2][24] = { { 7, 6, 5, 149, 4, 148, 147, 3, 2, 140, 1, 88, 77, 129, 66, 55, 44, 33, 22, 11, 0 },
    { 8, 9, 10, 12, 13, 14, 151, 32, 31, 30, 29, 28, 27, 129, 66, 55, 44, 33, 22, 11, 0 } };
static const u8 paradeEast[2][24] = { { 21, 23, 24, 153, 25, 26, 0 }, { 20, 19, 18, 17, 16, 15, 151, 32, 31, 30, 29, 28, 27, 129, 66, 55, 44, 33, 22, 11, 0 } };
static const u8 paradeEastNum[2] = { 7, 21 };
static s32 signThing[3];

static void PipeRide(s32 player, s32 i)
{
    s32 to;
    Vec pipe, land;

    do {
        to = BoardRandMod(5);
    } while (to == i);
    EvSay(PORTRAIT_NONE, "Into the {pipe}! Where does it lead?");
    EvPlaceGet(pipeAt[i], &pipe);
    HuAudFXPlay(842);
    Hop(player, &pipe, 260.0f, 30);
    land = pipe;
    land.y -= 320.0f;
    HuAudFXPlay(829);
    Hop(player, &land, 0, 20);
    EvPlayerShow(player, FALSE);
    EvPlaceGet(pipeAt[to], &pipe);
    EvLookAtSpace(EvSpace(pipeSpace[to]), 0);
    land = pipe;
    land.y -= 320.0f;
    BoardPlayerPosSetV(player, &land);
    EvPlayerShow(player, TRUE);
    HuAudFXPlay(829);
    pipe.y += 60.0f;
    Hop(player, &pipe, 0, 16);
    BoardSpacePosGet(0, EvSpace(pipeSpace[to]), &land);
    HuAudFXPlay(842);
    Hop(player, &land, 220.0f, 28);
    BoardPlayerRotSet(player, 0, 0, 0);
    EvPlaceOn(player, EvSpace(pipeSpace[to]));
    BoardPlayerIdleSet(player);
}

static s32 ParadeWay(u8 *list) // its spaces, as the signs show it
{
    s32 num = 0;

    if (state->route[0] == 0) {
        memcpy(list, paradeDown, sizeof(paradeDown));
        num = sizeof(paradeDown);
    }
    else if (state->route[0] == 1) {
        memcpy(list, paradeLeft, sizeof(paradeLeft));
        num = sizeof(paradeLeft);
        memcpy(list + num, paradeWest[state->route[1]], 21);
        num += 21;
    }
    else {
        memcpy(list, paradeRight, sizeof(paradeRight));
        num = sizeof(paradeRight);
        memcpy(list + num, paradeEast[state->route[2]], paradeEastNum[state->route[2]]);
        num += paradeEastNum[state->route[2]];
    }
    return num;
}

static void SignsTurn(void)
{
    s32 i;

    for (i = 0; i < 3; i++) {
        Vec at, to;
        EvPlaceGet(planAt[i], &at);
        EvPlaceGet(planWay[i][state->route[i]], &to);
        evThings[signThing[i]].rotTo = EvDirection(&at, &to);
    }
}

static s32 ParadeTurns(void) // until the next one, 0: there is none
{
    const s32 left = PARADE_EVERY - (GWSystem.turn - 1) % PARADE_EVERY;

    return GWSystem.turn + left > GWSystem.max_turn ? 0 : left;
}

static s32 ParadeHits(s32 player, s32 office, s32 way) // how many others would be in it, less if this player is
{
    const u8 old = state->route[office];
    u8 list[WAY_MAX];
    u8 who;
    s32 num = 0, i;

    state->route[office] = way;
    who = PlayersOn(list, ParadeWay(list));
    state->route[office] = old;
    for (i = 0; i < 4; i++) {
        num += who >> i & 1 ? (i == player ? -2 : 1) : 0;
    }
    return num;
}

static void OfficeMeet(s32 player, s32 i)
{
    const s32 ways = i == 0 ? 3 : 2, turns = ParadeTurns();
    s32 best = state->route[i], k;

    if (turns == 0) {
        return; // closed
    }
    for (k = 0; k < ways; k++) {
        if (ParadeHits(player, i, k) > ParadeHits(player, i, best)) {
            best = k;
        }
    }
    EvTalkStart(player);
    if (BoardPlayerCoinsGet(player) < 5) {
        EvSay(PORTRAIT_BABY, "The {Bowser Parade} is in %d turn%s! We could take\nanother route, but not without {5 Coins}.", turns, turns == 1 ? "" : "s");
    }
    else if (EvAsk(PORTRAIT_BABY, best != state->route[i] && BoardPlayerCoinsGet(player) >= 25, "The {Bowser Parade} is in %d turn%s! Change its\nroute here for {5 Coins}?", turns, turns == 1 ? "" : "s")) {
        EvCoinsChange(player, -5);
        k = i == 0 ? EvChoose(PORTRAIT_BABY, best, "OK! Which way shall it take?\n|Straight down\n|To the left\n|To the right")
          : i == 1 ? EvChoose(PORTRAIT_BABY, best, "OK! Which way shall it take?\n|Down\n|To the right")
                   : EvChoose(PORTRAIT_BABY, best, "OK! Which way shall it take?\n|Down\n|To the left");
        state->route[i] = k;
        SignsTurn();
        HuAudFXPlay(829);
        HuPrcSleep(40);
    }
    EvTalkEnd(player);
}

static void Parade(void)
{
    static const f32 gap = 330.0f;
    u8 list[WAY_MAX];
    const s32 num = ParadeWay(list);
    const u8 who = PlayersOn(list, num);
    const s32 start = EvSpace(homeAt[BOARD_BOWSER_LAND - BOARD_PIRATE]);
    s32 lost[4] = { 0, 0, 0, 0 };
    s32 floats[7];
    f32 meet[4], at, end;
    u8 run = 0;
    s32 i, k, p, time = 0;
    Vec pos;

    WipeColorSet(0, 0, 0);
    if (who == 0) {
        BoardCameraViewSet(2);
        BoardCameraTargetSpaceSet(EvSpace(planAt[0]));
        WipeCreate(WIPE_MODE_IN, WIPE_TYPE_NORMAL, 21);
        EvSay(PORTRAIT_BABY, "Nobody is on the route, so there is no\n{Bowser Parade} today. Boo hoo!");
    }
    else {
        wayNum = 0;
        WayAdd(paradeIn, ARRAY_COUNT(paradeIn));
        WayAdd(list, num);
        end = WayLength();
        WayAdd(paradeOut, ARRAY_COUNT(paradeOut));
        for (i = 0; i < 7; i++) {
            WayPos(-i * gap, &pos);
            floats[i] = EvPropNew(LEGACY_PROP2_FLOAT + i, &pos, 0, 120);
        }
        for (p = 0; p < 4; p++) {
            BoardPlayerPosGet(p, &pos);
            meet[p] = WayNear(&pos);
        }
        BoardCameraViewSet(2);
        BoardCameraTargetModelSet(evThings[floats[0]].mdl);
        WipeCreate(WIPE_MODE_IN, WIPE_TYPE_NORMAL, 21);
        BoardMusStart(1, 6, 0x7F, 0);
        EvSay(PORTRAIT_BABY, "Thanks for waiting! And now, make way\nfor the {Bowser Parade}!");
        for (at = 0; at < WayLength() + 7 * gap; at += 30.0f, time++) {
            s32 place = 0;
            for (i = 0; i < 7; i++) {
                WayPos(at - i * gap, &pos);
                pos.y += 22.0f * fabsf(sind(time * 7.0f + i * 50.0f));
                EvThingPut(floats[i], &pos, WayTurn(at - i * gap));
            }
            for (p = 0; p < 4; p++) {
                if (!(who >> p & 1) || at > end) {
                    continue;
                }
                if (!(run >> p & 1)) {
                    if (at + 230.0f < meet[p]) {
                        continue;
                    }
                    run |= 1 << p;
                    HuAudFXPlay(837);
                    omVibrate(p, 12, 4, 2);
                    for (k = 0; k < num; k++) { // two Coins for every space from here on
                        lost[p] += GWPlayer[p].space_curr == EvSpace(list[k]) ? 1 : lost[p] > 0;
                    }
                }
                {
                    const f32 d = at + 230.0f + 75.0f * place++;
                    WayPos(d < end ? d : end, &pos);
                    pos.y += 40.0f * fabsf(sind(time * 20.0f + p * 60.0f));
                    BoardPlayerPosSetV(p, &pos);
                    BoardPlayerRotSet(p, 0, time * 20.0f, 0);
                }
            }
            if (at <= end && at + 30.0f > end) {
                HopAll(run, start, 200.0f, 24);
            }
            if (time % 24 == 0) {
                HuAudFXPlay(829);
            }
            HuPrcVSleep();
            if (at > end + 900.0f) {
                break;
            }
        }
        for (p = 0; p < 4; p++) {
            if (run >> p & 1 && BoardPlayerCoinsGet(p) > 0) {
                EvLookAtPlayer(p);
                EvCoinsChange(p, -2 * lost[p]);
            }
        }
        EvSay(PORTRAIT_BABY, ParadeTurns() ? "Thanks for being there! The next\n{Bowser Parade} is in 5 turns!" : "Thanks for being there! That was the\nlast {Bowser Parade} of the day!");
        for (i = 0; i < 7; i++) {
            EvThingKill(floats[i]);
        }
    }
    WipeCreate(WIPE_MODE_OUT, WIPE_TYPE_NORMAL, 21);
    BoardAudSeqFadeOut(1, 500);
    while (WipeStatGet()) {
        HuPrcVSleep();
    }
    BoardCameraTargetPlayerSet(0);
    BoardCameraViewSet(2);
    BoardCameraMotionWait();
}

// ---- All boards
static void TurnBegin(void) // before the first player's turn. The screen is still dark.
{
    if (state->turn == GWSystem.turn) {
        return;
    }
    state->turn = GWSystem.turn;
    if (GWSystem.turn < 2) {
        return;
    }
    GWSystem.player_curr = 0;
    if (board == BOARD_HORROR) {
        state->time = (state->time + 1) & 3;
        NightShow();
    }
    if (board == BOARD_BOWSER_LAND && (GWSystem.turn - 1) % PARADE_EVERY == 0) {
        Parade();
    }
}

s32 Events2Walk(s32 player, s32 original, BOOL big)
{
    s32 i;

    switch (board) {
        case BOARD_PIRATE:
            for (i = 0; i < 2; i++) {
                EvPlaceGet(thwompAt[i][1], &evThings[i].to);
            }
            if (!big && (i = EvFind(thwompAt[0], 2, 3, original)) >= 0) {
                EvTollMeet(player, i, EvSpace(thwompAt[i][0]), EvSpace(thwompAt[i][1]), EvSpace(thwompAt[i][2]), &state->toll[i], "shortcut");
            }
            break;
        case BOARD_WESTERN:
            if (!big && original == stationAt[state->train]) {
                return StationMeet(player);
            }
            if (!big && original == 171) {
                PartyMeet(player);
            }
            break;
        case BOARD_SPACE:
            if (EvFind(spokeAt, 4, 1, original) >= 0) {
                CountDown(player);
            }
            else if (!big && (i = EvFind(officeAt, 2, 1, original)) >= 0) {
                PatrolMeet(player, i);
            }
            break;
        case BOARD_MYSTERY:
            if (!big && (i = EvFind(relicAt, 2, 1, original)) >= 0) {
                return UfoMeet(player, i);
            }
            if (!big && EvFind(curseAt, 2, 1, original) >= 0) {
                CurseMeet(player);
            }
            break;
        case BOARD_HORROR:
            for (i = 0; i < 3; i++) {
                WhompStand(i);
            }
            if (big) {
                break;
            }
            if ((i = EvFind(whompAt, 3, 1, original)) >= 0) {
                WhompMeet(player, i);
            }
            else if (original == eyeAt[0] || original == eyeAt[ARRAY_COUNT(eyeAt) - 1]) {
                return EyeMeet(player, original != eyeAt[0]);
            }
            else if (original == 14) {
                MansionMeet(player);
            }
            else if (original == 19) {
                DanceMeet(player);
            }
            else if (original == 21) {
                BigBooMeet(player);
            }
            break;
        case BOARD_BOWSER_LAND:
            if (!big && (i = EvFind(planAt, 3, 1, original)) >= 0) {
                OfficeMeet(player, i);
            }
            break;
    }
    return 0;
}

BOOL Events2Land(s32 player, s32 original)
{
    s32 i, k;

    switch (board) {
        case BOARD_PIRATE:
            for (i = 0; i < 2; i++) {
                if (EvFind(bridges[i], bridgesNum[i], 1, original) >= 0) {
                    ShipFire(player, i);
                    return TRUE;
                }
            }
            break;
        case BOARD_WESTERN:
            EvSay(PORTRAIT_NONE, "All aboard! The {Steamer} leaves for the\nnext station. Get off the tracks!");
            if (TrainRun(FALSE, -1) == 0) {
                EvSay(PORTRAIT_NONE, "Nobody was in its way. Lucky!");
            }
            return TRUE;
        case BOARD_SPACE:
            for (i = 0; i < 2; i++) {
                if (EvFind(laneAt[i], laneNum[i], 1, original) >= 0) {
                    SpeederChase(player, i);
                    return TRUE;
                }
            }
            break;
        case BOARD_MYSTERY:
            for (i = 0; i < 5; i++) {
                for (k = 0; k < 4; k++) {
                    if (warpAt[i][k] == original) {
                        WarpLand(player, i);
                        return TRUE;
                    }
                }
            }
            break;
        case BOARD_HORROR: {
            const BOOL night = !NightGet();
            EvSay(PORTRAIT_NONE, night ? "The sun goes down in a moment..." : "The sun comes up in a moment...");
            TimeSet(night);
            EvSay(PORTRAIT_NONE, night ? "Day has turned to {night}!" : "Night has turned to {day}!");
            return TRUE;
        }
        case BOARD_BOWSER_LAND:
            if ((i = EvFind(pipeSpace, 8, 1, original)) >= 0) {
                PipeRide(player, i);
                return TRUE;
            }
            if (EvFind(rideIn, 3, 1, original) >= 0) {
                EvSay(PORTRAIT_NONE, "Step right up! The {Bloober} turns round and\nround, and a Happening Space is the way out!");
                HopAll(1 << player, EvSpace(89), 260.0f, 40);
                return TRUE;
            }
            if (EvFind(rideOut, 5, 1, original) >= 0) {
                EvSay(PORTRAIT_NONE, "Thank you for riding the {Bloober}!\nThe way out is over there.");
                HopAll(1 << player, EvSpace(63), 260.0f, 40);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

void Events2Create(s32 legacy)
{
    Vec pos;
    s32 i;

    board = legacy;
    state = (EventState *)GWSystem.board_data;
    memset(&light, 0, sizeof(light));
    beam = 0;
    KnockClear();
    if (!state->ready) {
        state->ready = TRUE;
        state->toll[0] = state->toll[1] = 1;
        state->train = 0;
        state->count = 5;
        for (i = 0; i < 3; i++) {
            state->whomp[i] = BoardRandMod(2);
        }
        if (getenv("PARTYBOARD_DX_TEST_EVENT")) { // which byte of the state, and what is in it
            s32 at = 0, value = 0;
            sscanf(getenv("PARTYBOARD_DX_TEST_EVENT"), "%d,%d", &at, &value);
            ((u8 *)state)[at & 15] = value;
        }
    }
    switch (board) {
        case BOARD_PIRATE:
            for (i = 0; i < 2; i++) { // the first two things
                EvPlaceGet(thwompAt[i][1], &pos);
                evThings[EvPropNew(LEGACY_PROP2_THWOMP, &pos, 0, 90)].bob = 14;
            }
            boardSpaceBlueHook = BlueLand;
            break;
        case BOARD_WESTERN:
            RailWay();
            pos = way[0];
            for (i = 0; i < 4; i++) {
                trainThing[i] = EvPropNew(i == 0 ? LEGACY_PROP2_STEAMER : LEGACY_PROP2_WAGON, &pos, 0, i == 0 ? 130 : 90);
            }
            TrainPut(TrainStop(state->train));
            break;
        case BOARD_SPACE:
            for (i = 0; i < 2; i++) {
                EvPlaceGet(parkAt[i][state->patrol[i]], &pos);
                patrolThing[i] = EvPropNew(LEGACY_PROP2_SNIFIT, &pos, i == 0 ? -90.0f : 90.0f, 80);
            }
            break;
        case BOARD_MYSTERY:
            for (i = 0; i < 2; i++) {
                EvBeside(EvSpace(curseAt[i]), i == 0 ? 130.0f : -120.0f, -170.0f, &pos);
                EvPropNew(LEGACY_PROP2_SHY_GUY, &pos, 0, 60);
            }
            break;
        case BOARD_HORROR:
            for (i = 0; i < 3; i++) {
                EvPlaceGet(whompWay[i][state->whomp[i]], &pos);
                whompThing[i] = EvPropNew(LEGACY_PROP2_WHOMP, &pos, 0, 90);
            }
            NightShow();
            boardTurnFunc = TurnBegin;
            break;
        case BOARD_BOWSER_LAND:
            for (i = 0; i < 3; i++) {
                EvPlaceGet(planAt[i], &pos);
                pos.y += 3.0f;
                signThing[i] = EvPropNew(LEGACY_PROP2_SIGN, &pos, 0, 0);
            }
            SignsTurn();
            for (i = 0; i < 3; i++) {
                evThings[signThing[i]].rot = evThings[signThing[i]].rotTo;
            }
            boardTurnFunc = TurnBegin;
            break;
    }
}

void Events2Destroy(void)
{
    boardSpaceBlueHook = NULL;
    if (board >= 0) {
        boardTurnFunc = NULL;
    }
    board = -1;
}

void Events2Update(void)
{
    light.now += (light.to - light.now) * 0.12f;
}

// ---- Drawing
static void Color(u8 r, u8 g, u8 b, f32 alpha)
{
    GXColor c;

    c.r = r;
    c.g = g;
    c.b = b;
    c.a = alpha < 0 ? 0 : alpha > 255.0f ? 255 : (u8)alpha;
    GXSetTevColor(GX_TEVREG0, c);
}

static void Corner(f32 x, f32 y, f32 z)
{
    GXPosition3f32(x, y, z);
    GXTexCoord2f32(0.5f, 0.5f);
}

static void DrawCount(void)
{
    // which of its seven parts every figure has: top, upper left, upper right, middle, lower left, lower right, bottom
    static const u8 parts[] = { 0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B };
    static const f32 place[7][4] = { { -42, -92, 42, -76 }, { -52, -82, -36, -6 }, { 36, -82, 52, -6 }, { -42, -8, 42, 8 }, { -52, 6, -36, 82 }, { 36, 6, 52, 82 },
        { -42, 76, 42, 92 } };
    Vec at;
    s32 i;

    EvPlaceGet(120, &at);
    Color(6, 14, 8, 235);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    Corner(at.x - 78.0f, at.y + 4.0f, at.z - 112.0f);
    Corner(at.x + 78.0f, at.y + 4.0f, at.z - 112.0f);
    Corner(at.x + 78.0f, at.y + 4.0f, at.z + 112.0f);
    Corner(at.x - 78.0f, at.y + 4.0f, at.z + 112.0f);
    GXEnd();
    for (i = 0; i < 7; i++) {
        const f32 *p = place[i];
        if (parts[state->count % 6] >> i & 1) {
            Color(70, 255, 60, 255);
        }
        else {
            Color(24, 70, 26, 255);
        }
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        Corner(at.x + p[0], at.y + 5.0f, at.z + p[1]);
        Corner(at.x + p[2], at.y + 5.0f, at.z + p[1]);
        Corner(at.x + p[2], at.y + 5.0f, at.z + p[3]);
        Corner(at.x + p[0], at.y + 5.0f, at.z + p[3]);
        GXEnd();
    }
}

static void DrawBeam(void) // three on top of each other, from the satellite across the board
{
    static const f32 wide[3] = { 330.0f, 210.0f, 90.0f };
    static const u8 color[3][3] = { { 255, 60, 20 }, { 255, 170, 40 }, { 255, 255, 230 } };
    Vec from, to;
    f32 x, z, len;
    s32 i;

    EvPlaceGet(112, &from);
    EvPlaceGet(17, &to);
    x = to.x - from.x;
    z = to.z - from.z;
    len = sqrtf(x * x + z * z);
    for (i = 0; i < 3; i++) {
        const f32 w = wide[i] * beam * 0.5f, sx = -z / len * w, sz = x / len * w, y = from.y + 40.0f + 12.0f * i;
        Color(color[i][0], color[i][1], color[i][2], 110.0f + 60.0f * i);
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        Corner(from.x + sx, y, from.z + sz);
        Corner(from.x - sx, y, from.z - sz);
        Corner(to.x - sx - x * -0.06f, y, to.z - sz - z * -0.06f);
        Corner(to.x + sx - x * -0.06f, y, to.z + sz - z * -0.06f);
        GXEnd();
    }
}

static void DrawLight(void) // a cone
{
    s32 i, k;

    for (k = 0; k < 2; k++) {
        const f32 wide = light.wide * (k == 0 ? 1.0f : 0.6f);
        Color(light.color.r, light.color.g, light.color.b, (k == 0 ? 70.0f : 90.0f) * light.now);
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 2 * 17);
        for (i = 0; i <= 16; i++) {
            const f32 x = sind(i * 22.5f), z = cosd(i * 22.5f);
            Corner(light.at.x + wide * x, light.at.y + 6.0f, light.at.z + wide * z);
            Corner(light.at.x + 0.35f * wide * x, light.at.y + light.top, light.at.z + 0.35f * wide * z);
        }
        GXEnd();
    }
}

void Events2Draw(void)
{
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    if (board == BOARD_SPACE) {
        DrawCount();
    }
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_NOOP);
    if (beam > 0) {
        DrawBeam();
    }
    if (light.now > 0.02f) {
        DrawLight();
    }
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
}
