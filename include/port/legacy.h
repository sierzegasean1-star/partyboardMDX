#ifndef PORT_LEGACY_H
#define PORT_LEGACY_H

// The boards of the three Mario Party games for the Nintendo 64, played with the rules of this game. Their pictures and
// the places of their spaces are read from the player's own ROM files, see port/n64.h.

#include <dolphin/mtx.h>
#include <dolphin/types.h>

#include "game/board/space.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BOARD_ID_LEGACY 9 // the first one: GWSystem.board has them after the game's own boards
#define LEGACY_BOARD_NUM 20
// The game's own board (one of the first five) whose host, music and texts a board uses
s32 partyboard_legacy_theme(s32 board);
s32 partyboard_legacy_rom(s32 legacy); // the game that it is from: 1 to 3
const char *partyboard_legacy_name(s32 legacy);
BOOL partyboard_legacy_ready(s32 legacy); // whether the ROM of its game is there

// Everything below is about the board that is being played
BOOL partyboard_legacy_open(s32 legacy); // FALSE if it cannot be read
s32 partyboard_legacy_spaces(BoardSpace *spaces, s32 max, s16 star[8]); // returns how many
BOOL partyboard_legacy_jump(s32 from, s32 to); // whether players jump from one space to the other instead of walking
s32 partyboard_legacy_event(s32 space); // where a Happening Space takes a player, or 0

// The picture of the board, seen from one place far above it. The game's camera looks from there too, whatever it is
// told, so that everything on the board is in line with the picture.
typedef struct {
    const u8 *rgba;
    s32 width, height;
    s32 columns, rows; // of the picture's ground
    s32 side, over; // columns to the left and to the right of the picture, and rows above and below it
    // (columns + 2 * side + 1) * (rows + 2 * over + 1)
    const Vec *points;
    GXColor edge;
} LegacyGround;
const LegacyGround *partyboard_legacy_ground(void);

typedef struct {
    Vec pos, up, target, rot;
    f32 fov, nnear, ffar;
} LegacyView;
// zoom and fov are what the game's own camera would have
void partyboard_legacy_view(const Vec *target, f32 zoom, f32 fov, f32 aspect, f32 nnear, f32 ffar, LegacyView *view);
// How much farther away things that are placed in front of the camera have to be. 1 on the game's own boards.
f32 partyboard_legacy_depth(void);
void partyboard_legacy_depth_reset(void);

// ---- For the board select. The texts are numbers to add to the ones of any group of messages.
#define LEGACY_TEXT_NAME 0x200 // + the board
#define LEGACY_TEXT_LINE 0x220 // + the board
#define LEGACY_TEXT_MISSING 0x240 // + the game (1 to 3)
#define LEGACY_TEXT_HINT 0x244

typedef enum {
    LEGACY_PICTURE_BOARD, // all of it, 4:3
    LEGACY_PICTURE_SIGN, // its name as the old game shows it, 2:1
    LEGACY_PICTURE_LOGO, // for the way there
} LegacyPicture;
void partyboard_legacy_menu(BOOL open); // starts to get the pictures ready
const u8 *partyboard_legacy_picture(s32 legacy, LegacyPicture kind, s32 *width, s32 *height); // RGBA, or NULL if there is none (yet)

// ---- Other data instead of a file from the disc, and other texts
BOOL partyboard_legacy_file(s32 dataNum, void **data, u32 *size);
const void *partyboard_legacy_plate(s32 legacy, u32 *size);
const char *partyboard_legacy_message(u32 id);

#ifdef __cplusplus
}
#endif

#endif
