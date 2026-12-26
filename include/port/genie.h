#ifndef PORT_GENIE_H
#define PORT_GENIE_H

#include "dolphin/gx/GXStruct.h"
#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

// The guests: the Lamp Genie, Toad, Boo and Koopa Kid as playable characters. The game knows eight characters, and
// hundreds of its tables have eight entries. Since at most four play, there are always enough that nobody uses: every
// guest takes the place of one of them (its "slot"), and everything that is read from the disc for it is replaced with
// his.

#define GUEST_NONE -1
#define GUEST_GENIE 0
#define GUEST_TOAD 1
#define GUEST_BOO 2
#define GUEST_KOOPA_KID 3
#define GUEST_NUM 4

#define GENIE_SLOT_NONE -1
// On the character select screens, until everybody has chosen, they have numbers of their own
#define GUEST_CHARNO(guest) (14 + (guest))
#define GUEST_CHARNO_CHECK(charNo) ((charNo) >= GUEST_CHARNO(0) && (charNo) < GUEST_CHARNO(GUEST_NUM))

s16 partyboard_guest_slot(s16 guest); // whose place he has, or GENIE_SLOT_NONE
void partyboard_guest_slot_set(s16 guest, s16 charNo);
void partyboard_guests_clear(void);
s16 partyboard_guest_at(s16 charNo); // who has the place of this character, or GUEST_NONE
#define partyboard_guest_is(charNo) (partyboard_guest_at(charNo) != GUEST_NONE)

// Names instead of the characters'. mess is what the disc has for the message.
const char *partyboard_guest_message(u32 id, const void *mess);
const char *partyboard_guest_name(s16 charNo); // in capital letters, of the guest in the place of charNo
#define GUEST_MESS_ABOUT(guest) (0x1B0080 + (guest)) // what the character select says about them

// The number of a guest's version of a file with a picture of a character (the first of the eight), whether he has
// somebody's place or not
#define GUEST_DATANUM(guest, dataNum) ((dataNum) | 0x8000 | (guest) << 12)
#define GUEST_DATANUM_FILE 0xFFF // the number of the file in it

// Gives the guests among the four (GUEST_CHARNO) places that none of the others has, and puts them into the array.
// Without a guest nobody's place is taken.
void partyboard_guests_place(s16 charNo[4]);

// A color that belongs to a character: for a guest his own, as bright as brightest
GXColor partyboard_guest_color(s16 charNo, GXColor color, u8 brightest);

// The sound to play instead of one of the character whose place a guest has: Toad, Boo and Koopa Kid use the voices they
// have as hosts, the genie has none and gets the character's, only lower. -1: no sound at all, Boo has no feet.
s32 partyboard_guest_voice(s32 seId, s16 *pitch);

// Another file instead of one from the disc. The data stays valid until a slot changes.
BOOL partyboard_guest_file(s32 dataNum, void **data, u32 *size);

// Joints of a guest's body aren't where the ones of the character are whose animations he uses (see src/port/puppet.hpp).
// These flags of an HSFOBJECT say what to do with the distances in the animations:
#define PUPPET_JOINT_STAY (1 << 28) // they don't count
#define PUPPET_JOINT_NEAR (1 << 29) // they are multiplied by
#define PUPPET_JOINT_FACTOR(flags) (((flags) >> 16 & 0xFFF) / 1024.0f)

// The character select screens: two rows of six, with the guests at the right end. A cell is a character's number, or
// GUEST_CHARNO.
#define SELECT_COLUMNS 6
s16 partyboard_select_column(s16 cell);
s16 partyboard_select_row(s16 cell);
s16 partyboard_select_next(s16 cell); // the next one of all twelve
// The cell where the cursor of player goes. cells: those of the four players; taken: bits of the players whose cells
// cannot be entered.
s16 partyboard_select_move(const s32 cells[4], s16 player, s16 dx, s16 dy, u8 taken);

#ifdef __cplusplus
}
#endif

#endif
