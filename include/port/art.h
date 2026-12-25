#ifndef PORT_ART_H
#define PORT_ART_H

#include "game/animdata.h"

#ifdef __cplusplus
extern "C" {
#endif

// Shows a picture from res/art instead of one of the game's own. It may have more pixels than the original and still
// takes up the same space on the screen. Without the file the original stays.
void partyboard_art_replace(ANIMDATA *anim, s16 bmpNo, const char *file);

// The ticket for Party Mode with res/art/ticket-party.png on it, instead of the file from the disc
BOOL partyboard_ticket_file(s32 dataNum, void **data, u32 *size);

#ifdef __cplusplus
}
#endif

#endif
