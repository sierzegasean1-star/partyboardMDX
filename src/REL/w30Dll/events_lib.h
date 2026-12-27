#ifndef W30_EVENTS_LIB_H
#define W30_EVENTS_LIB_H

// What the events of all old boards have in common: the ways between the spaces, things that stand around, talking,
// paying, and flying from space to space. It is in events.c.
#include "events.h"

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
#include "game/audio.h"
#include "game/flag.h"
#include "game/gamework_data.h"
#include "game/hu3d.h"
#include "game/objsub.h"
#include "game/process.h"
#include "port/mods.h"

#include "ext_math.h"

#define PORTRAIT_NONE -1
#define PORTRAIT_TOAD 0
#define PORTRAIT_GOOMBA 4
#define PORTRAIT_BOWSER 5
#define PORTRAIT_BABY 6

// ---- The ways. Spaces are given by their numbers in the old game, EvSpace makes the one of this game out of them.
s32 EvSpace(s32 original);
void EvPlaceGet(s32 original, Vec *pos); // also of the ones that are only places, without a space here
s32 EvWaysGet(s32 space, s16 *ways); // without the ones to shops and hosts
void EvLinksApplyAll(void);
void EvWayForce(s32 space, s32 to); // the player on this space goes there, until somebody steps on another space
s32 EvStarStepsGet(s32 from);
s32 EvFind(const u8 *list, s32 num, s32 size, s32 original);

// ---- Things on the board. They move to where they should be by themselves.
typedef struct {
    s16 mdl;
    Vec pos, to;
    f32 rot, rotTo;
    f32 scale, scaleTo;
    f32 bob; // how much it goes up and down
    BOOL shadow;
    f32 size;
} EvThing;
#define EV_THING_MAX 40
extern EvThing evThings[EV_THING_MAX];
extern s32 evThingNum;

s32 EvThingNew(s32 data, s32 *mot, f32 x, f32 y, f32 z, f32 rot, f32 size);
s32 EvPropNew(LegacyProp prop, const Vec *pos, f32 rot, f32 size);
void EvThingKill(s32 i);
void EvThingShow(s32 i, BOOL show);
void EvThingPut(s32 i, const Vec *pos, f32 rot); // at once
void EvBetween(s32 from, s32 to, f32 part, f32 side, Vec *pos); // side: to the right of the way
void EvBeside(s32 space, f32 x, f32 z, Vec *pos);
f32 EvDirection(const Vec *from, const Vec *to);

// ---- Talking and paying
void EvSayTo(s32 player, s32 portrait, const char *text, ...); // # is the name of player
#define EvSay(portrait, ...) EvSayTo(GWSystem.player_curr, portrait, __VA_ARGS__)
BOOL EvAsk(s32 portrait, BOOL com, const char *text, ...); // com: what a computer player says
// The number of the answer. The text ends with the lines of the answers, each one with a | in front. Computer players
// only answer.
s32 EvChoose(s32 portrait, s32 com, const char *text, ...);
s32 EvPlayerChoose(s32 portrait, s32 com, u8 players, const char *text); // one of these (a bit for each)
void EvCoinsChange(s32 player, s32 coins);
void EvLookFront(s32 player);
void EvTalkStart(s32 player);
void EvTalkEnd(s32 player);
void EvLookAt(s32 thing, s32 frames);
void EvLookAtSpace(s32 space, s32 frames);
void EvLookAtPlayer(s32 player);
s32 EvLeaderGet(s32 player); // of the others
BOOL EvRouletteSpin(s32 player, LegacyProp yes, LegacyProp no); // above the player, TRUE: it stops at yes
// A toll that is higher after everybody who paid it. TRUE: the way through gate is open.
BOOL EvTollMeet(s32 player, s32 thing, s32 at, s32 gate, s32 stay, u8 *toll, const char *what);

// ---- Players in the air
void EvPlayerShow(s32 player, BOOL show);
void EvPlaceOn(s32 player, s32 space);
void EvFlyTo(s32 player, s32 space, f32 height, s32 frames);

// ---- What drives and flies, see events_move.c
#define EV_WAY_MAX 64
extern Vec evWay[EV_WAY_MAX];
extern f32 evWayAt[EV_WAY_MAX]; // how far it is from the start
extern s32 evWayNum; // 0: a new one can begin
void EvWayAddPos(const Vec *pos);
void EvWayAdd(const u8 *list, s32 num); // places of the old game
f32 EvWayLength(void);
void EvWayPos(f32 at, Vec *pos); // straight on before the start and after the end
f32 EvWayTurn(f32 at); // where something that drives there looks
f32 EvWayNear(const Vec *pos); // the place on the way that is nearest
void EvThingDrive(s32 thing, f32 at);
u8 EvPlayersOn(const u8 *list, s32 num); // a bit for everybody who is on one of these spaces

// Players who are thrown off the board
void EvKnockClear(void);
void EvKnockStart(s32 player, f32 turn);
void EvKnockWait(s32 frames); // while they fly
void EvHomeDrop(u8 who, s32 start);
void EvHop(s32 player, const Vec *to, f32 height, s32 frames);
void EvHopAll(u8 who, s32 space, f32 height, s32 frames); // all of them at the same time

// ---- Drawing, for EventsDraw. alpha: 0 to 255
void EvColor(u8 r, u8 g, u8 b, f32 alpha);
void EvCorner(f32 x, f32 y, f32 z);
void EvFigureDraw(const Vec *at, s32 figure, GXColor on, GXColor off); // 0 to 5, 105 wide and 185 high, on the ground

// ---- The boards of Mario Party 2, see events2.c
void Events2Create(s32 legacy);
void Events2Destroy(void);
s32 Events2Walk(s32 player, s32 original, BOOL big);
BOOL Events2Land(s32 player, s32 original);
void Events2Update(void);
void Events2Draw(void);

// ---- The boards of Mario Party 3, see events3.c
void Events3Create(s32 legacy);
void Events3Destroy(void);
s32 Events3Walk(s32 player, s32 original, BOOL big);
BOOL Events3Land(s32 player, s32 original);
BOOL Events3WayOpen(s32 from, s32 to); // spaces of this game
void Events3Update(void);
void Events3Draw(void);

#endif
