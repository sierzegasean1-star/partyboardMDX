#ifndef W30_EVENTS_H
#define W30_EVENTS_H

#include "game/board/space.h"
#include "port/legacy.h"

// What happens on the boards of the first two games: Mario Party in events.c, Mario Party 2 in events2.c
void EventsCreate(void); // after BoardSpaceInit
void EventsDestroy(void);
s32 EventsWalk(void); // BoardSpaceWalkEventFuncSet
BOOL EventsLand(void); // TRUE if there is one for this space
void EventsDraw(void); // rings around the plants in the colors of the players they belong to, and light
// The shadows of what stands around: where, how large; FALSE after the last one
BOOL EventsShadowGet(s32 index, Vec *pos, f32 *size);

#endif
