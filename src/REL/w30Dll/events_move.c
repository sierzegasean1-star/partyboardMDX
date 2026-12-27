// What moves on the boards of Mario Party 2 and 3: things that drive along a way, and players who fly or jump.
#include "events_lib.h"

#include <string.h>

// ---- A way along places of the old game, for everything that drives
Vec evWay[EV_WAY_MAX];
f32 evWayAt[EV_WAY_MAX]; // how far it is from the start
s32 evWayNum;

void EvWayAddPos(const Vec *pos)
{
    if (evWayNum == EV_WAY_MAX) {
        return;
    }
    evWay[evWayNum] = *pos;
    evWayAt[evWayNum] = 0;
    if (evWayNum > 0) {
        const f32 x = pos->x - evWay[evWayNum - 1].x, z = pos->z - evWay[evWayNum - 1].z;
        evWayAt[evWayNum] = evWayAt[evWayNum - 1] + sqrtf(x * x + z * z);
    }
    evWayNum++;
}

void EvWayAdd(const u8 *list, s32 num)
{
    s32 i;

    for (i = 0; i < num; i++) {
        Vec pos;
        EvPlaceGet(list[i], &pos);
        EvWayAddPos(&pos);
    }
}

f32 EvWayLength(void)
{
    return evWayAt[evWayNum - 1];
}

void EvWayPos(f32 at, Vec *pos) // straight on before the start and after the end
{
    f32 part;
    s32 i = 1;

    while (i < evWayNum - 1 && at > evWayAt[i]) {
        i++;
    }
    part = evWayAt[i] - evWayAt[i - 1];
    part = part < 1.0f ? 0 : (at - evWayAt[i - 1]) / part;
    pos->x = evWay[i - 1].x + (evWay[i].x - evWay[i - 1].x) * part;
    pos->y = evWay[i - 1].y;
    pos->z = evWay[i - 1].z + (evWay[i].z - evWay[i - 1].z) * part;
}

f32 EvWayTurn(f32 at) // where something that drives there looks
{
    Vec from, to;

    EvWayPos(at - 70.0f, &from);
    EvWayPos(at + 70.0f, &to);
    return EvDirection(&from, &to);
}

f32 EvWayNear(const Vec *pos) // the place on the way that is nearest
{
    f32 best = 1e12f, at = 0, d;

    for (d = 0; d < EvWayLength(); d += 25.0f) {
        Vec p;
        f32 far2;
        EvWayPos(d, &p);
        far2 = (p.x - pos->x) * (p.x - pos->x) + (p.z - pos->z) * (p.z - pos->z);
        if (far2 < best) {
            best = far2;
            at = d;
        }
    }
    return at;
}

void EvThingDrive(s32 thing, f32 at)
{
    Vec pos;

    EvWayPos(at, &pos);
    EvThingPut(thing, &pos, EvWayTurn(at));
}

u8 EvPlayersOn(const u8 *list, s32 num) // a bit for everybody who is on one of these spaces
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

void EvKnockClear(void)
{
    memset(knock, 0, sizeof(knock));
}

void EvKnockStart(s32 player, f32 turn) // the way that he flies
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

void EvKnockWait(s32 frames) // while they fly
{
    while (frames-- > 0) {
        KnockStep();
        HuPrcVSleep();
    }
}

void EvHop(s32 player, const Vec *to, f32 height, s32 frames)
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
void EvHopAll(u8 who, s32 space, f32 height, s32 frames)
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

void EvHomeDrop(u8 who, s32 start) // from the sky to the start of the board
{
    Vec pos;
    s32 p;

    if (who == 0) {
        return;
    }
    EvKnockWait(50);
    EvKnockClear();
    EvLookAtSpace(start, 0);
    BoardSpacePosGet(0, start, &pos);
    pos.y += 1500.0f;
    for (p = 0; p < 4; p++) {
        if (who >> p & 1) {
            BoardPlayerPosSetV(p, &pos);
            EvPlayerShow(p, TRUE);
        }
    }
    EvHopAll(who, start, 0, 45);
    BoardCameraQuakeSet(20, 20.0f);
    HuPrcSleep(40);
}

// ---- Drawing, for EventsDraw
void EvColor(u8 r, u8 g, u8 b, f32 alpha)
{
    GXColor c;

    c.r = r;
    c.g = g;
    c.b = b;
    c.a = alpha < 0 ? 0 : alpha > 255.0f ? 255 : (u8)alpha;
    GXSetTevColor(GX_TEVREG0, c);
}

void EvCorner(f32 x, f32 y, f32 z)
{
    GXPosition3f32(x, y, z);
    GXTexCoord2f32(0.5f, 0.5f);
}

void EvFigureDraw(const Vec *at, s32 figure, GXColor on, GXColor off)
{
    // which of its seven parts every figure has: top, upper left, upper right, middle, lower left, lower right, bottom
    static const u8 parts[] = { 0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B };
    static const f32 place[7][4] = { { -42, -92, 42, -76 }, { -52, -82, -36, -6 }, { 36, -82, 52, -6 }, { -42, -8, 42, 8 }, { -52, 6, -36, 82 }, { 36, 6, 52, 82 },
        { -42, 76, 42, 92 } };
    s32 i;

    for (i = 0; i < 7; i++) {
        const f32 *p = place[i];
        const GXColor c = parts[figure % 6] >> i & 1 ? on : off;
        if (c.a == 0) {
            continue;
        }
        EvColor(c.r, c.g, c.b, c.a);
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        EvCorner(at->x + p[0], at->y, at->z + p[1]);
        EvCorner(at->x + p[2], at->y, at->z + p[1]);
        EvCorner(at->x + p[2], at->y, at->z + p[3]);
        EvCorner(at->x + p[0], at->y, at->z + p[3]);
        GXEnd();
    }
}
