#ifndef PORT_N64_H
#define PORT_N64_H

// Things from the three Mario Party games for the Nintendo 64. They need the player's own ROM files of these games.

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL partyboard_n64_game(int game); // 1 to 3: whether its file is on this PC

// ---- Looks -----------------------------------------------------------------------------------------------------
// Every one of the eight characters, and every guest can look like in Mario Party 3. Only what is drawn changes, so it doesn't matter to
// a game over the internet if somebody has no ROM file and sees the usual look.

#define N64_MESS_SELECT 0x1A0080 // the hint for the button on the character select screens

#define N64_SKIN_GUEST(guest) (1 << (8 + (guest)))
u16 partyboard_skins(void); // one bit for every character
void partyboard_skins_set(u16 characters);
// A guest is GUEST_CHARNO here, or the character whose place he has.
void partyboard_skin_toggle(s16 charNo);
BOOL partyboard_skin_is(s16 charNo);
// Another file instead of one from the disc. The data stays valid until a look changes.
BOOL partyboard_skin_file(s32 dataNum, void **data, u32 *size);

#ifdef __cplusplus
}
#endif

#endif
