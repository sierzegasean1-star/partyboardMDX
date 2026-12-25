#ifndef _BOARD_WARP_H
#define _BOARD_WARP_H

#include "game/process.h"
#include "game/wipe.h"

void BoardWarpExec(s32 player, s32 space);
void BoardDXFlyGuyExec(s32 target);
void BoardLegacyCarryExec(s32 player, s32 space);

#endif