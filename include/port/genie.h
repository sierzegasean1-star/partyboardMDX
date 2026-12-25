#ifndef PORT_GENIE_H
#define PORT_GENIE_H

#include "dolphin/gx/GXStruct.h"
#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

// The Lamp Genie as a playable character. The game knows eight characters, and hundreds of its tables have
// eight entries. Since at most four play, there is always one that nobody uses: the genie takes that one's
// place (its "slot"), and everything that is read from the disc for it is replaced with his.

#define GENIE_CHARNO 14 // on the character select screens, until everybody has chosen
#define GENIE_SLOT_NONE -1

s16 partyboard_genie_slot(void); // whose place he has, or GENIE_SLOT_NONE
void partyboard_genie_slot_set(s16 charNo);
BOOL partyboard_genie_is(s16 charNo);

// His name instead of a character's. mess is what the disc has for the message.
const char *partyboard_genie_message(u32 id, const void *mess);
#define GENIE_MESS_ABOUT 0x1B0080 // what the character select says about him

// The number of the genie's version of a file with a picture of a character (the first of the eight), whether he
// has somebody's place or not
#define GENIE_DATANUM(dataNum) ((dataNum) | 0x8000)

// Gives the genie a place that none of the four has (each GENIE_CHARNO or a character), and puts it into the array.
// Without a genie among them nobody's place is taken.
void partyboard_genie_place(s16 charNo[4]);

// A color that belongs to a character: for the genie his own, as bright as brightest
GXColor partyboard_genie_color(s16 charNo, GXColor color, u8 brightest);

// His voice is the one of the character whose place he has, only lower. 0 for everybody else.
s16 partyboard_genie_pitch(s32 seId);

// Another file instead of one from the disc. The data stays valid until the slot changes.
BOOL partyboard_genie_file(s32 dataNum, void **data, u32 *size);

#ifdef __cplusplus
}
#endif

#endif
