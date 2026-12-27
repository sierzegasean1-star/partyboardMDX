#ifndef PORT_N64_H
#define PORT_N64_H

// Things from the three Mario Party games for the Nintendo 64. They need the player's own ROM files of these games.

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL partyboard_n64_game(int game); // 1 to 3: whether its file is on this PC

// ---- Looks -----------------------------------------------------------------------------------------------------
// Every one of the eight characters, and every guest can look like in Mario Party 3, and the six characters of Mario Party 2
// can wear what they wore on its boards. Only what is drawn changes, so it doesn't matter to a game over the internet if
// somebody has no ROM file and sees the usual look.

#define N64_MESS_SELECT 0x1A0080 // the hint for the button on the character select screens

enum {
    N64_LOOK_USUAL,
    N64_LOOK_MP3,
    N64_LOOK_PIRATE, // from here on Mario Party 2, in the order of its boards. Bowser Land has none.
    N64_LOOK_WESTERN,
    N64_LOOK_SPACE,
    N64_LOOK_MYSTERY,
    N64_LOOK_HORROR,
    N64_LOOK_NUM // the players' saved data has room for eight
};
void partyboard_skins_clear(void); // everybody looks as usual
// A guest is GUEST_CHARNO here, or the character whose place he has.
u8 partyboard_skin_get(s16 charNo);
void partyboard_skin_set(s16 charNo, u8 look);
BOOL partyboard_skin_next(s16 charNo); // FALSE: there is no other one, a ROM file is missing
// Another file instead of one from the disc. The data stays valid until a look changes.
BOOL partyboard_skin_file(s32 dataNum, void **data, u32 *size);

#ifdef __cplusplus
}
#endif

#endif
