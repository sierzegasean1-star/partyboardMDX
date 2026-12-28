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
#define LEGACY_ETERNAL_STAR 7
#define LEGACY_HORROR_LAND 12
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

void partyboard_legacy_night(BOOL night); // Horror Land has a picture for the night

// ---- What happens on the boards, see src/REL/w30Dll/events.c
s32 partyboard_legacy_space(s32 original); // the space that has this number in the old game, 0: none
s32 partyboard_legacy_original(s32 space); // and the other way round, -1: none
void partyboard_legacy_place(s32 original, Vec *pos); // where the old game has this one, also if no player gets there

typedef enum { // things that stand on those boards, from the player's own ROM
    LEGACY_PROP_WHOMP,
    LEGACY_PROP_COIN_STONE,
    LEGACY_PROP_BOULDER,
    LEGACY_PROP_GOOMBA,
    LEGACY_PROP_FLOWER_BOWSER,
    LEGACY_PROP_FLOWER_TOAD,
    LEGACY_PROP_PIRANHA,
    LEGACY_PROP_THWOMP,
    LEGACY_PROP_BUBBA,
    LEGACY_PROP_CANNON,
    LEGACY_PROP_BOWSER_CANNON,
    LEGACY_PROP_BOBOMB_RED,
    LEGACY_PROP_BOBOMB_BLACK,
    LEGACY_PROP_FLY_GUY,
    LEGACY_PROP_DOOR_RED,
    LEGACY_PROP_DOOR_BLUE,
    LEGACY_PROP_BOWSER,
    LEGACY_PROP_BOWSER_SMALL,
    LEGACY_PROP_STAR,
    LEGACY_PROP_ROCK,
    LEGACY_PROP_DICE,
    // Mario Party 2
    LEGACY_PROP2_THWOMP,
    LEGACY_PROP2_SUSHI,
    LEGACY_PROP2_CANNONBALL,
    LEGACY_PROP2_STEAMER,
    LEGACY_PROP2_WAGON,
    LEGACY_PROP2_TOAD,
    LEGACY_PROP2_GOOMBA,
    LEGACY_PROP2_SPEEDER_THWOMP,
    LEGACY_PROP2_SPEEDER_WHOMP,
    LEGACY_PROP2_SNIFIT,
    LEGACY_PROP2_UFO,
    LEGACY_PROP2_SHY_GUY,
    LEGACY_PROP2_WHOMP,
    LEGACY_PROP2_EYE,
    LEGACY_PROP2_BOO,
    LEGACY_PROP2_SIGN,
    LEGACY_PROP2_FLOAT, // seven of them
    LEGACY_PROP2_FLOAT_LAST = LEGACY_PROP2_FLOAT + 6,
    // Mario Party 3
    LEGACY_PROP3_FACE_ASLEEP,
    LEGACY_PROP3_FACE_AWAKE,
    LEGACY_PROP3_SNOWBALL,
    LEGACY_PROP3_FISH_ARROW,
    LEGACY_PROP3_TENTACLE,
    LEGACY_PROP3_TORPEDO,
    LEGACY_PROP3_PIT_DAY,
    LEGACY_PROP3_PIT_NIGHT,
    LEGACY_PROP3_CACTUS,
    LEGACY_PROP3_CACTUS_FLOWERS,
    LEGACY_PROP3_MOLE,
    LEGACY_PROP3_SIGN,
    LEGACY_PROP3_FRUIT_COINS,
    LEGACY_PROP3_FRUIT_ROLL,
    LEGACY_PROP3_FRUIT_LOSS,
    LEGACY_PROP3_FRUIT_BACK,
    LEGACY_PROP3_KING,
    LEGACY_PROP3_THWOMP,
    LEGACY_PROP3_CART,
    LEGACY_PROP3_PIPE_RED,
    LEGACY_PROP3_PIPE_GREEN,
    LEGACY_PROP3_BRIDGE,
    LEGACY_PROP3_ARROW,
    LEGACY_PROP3_GATE, // frame, left and right door, for every one of the six boards
    LEGACY_PROP3_GATE_LAST = LEGACY_PROP3_GATE + 17,
    LEGACY_PROP2_GATE, // the same for the boards of Mario Party 2. A door that is alone is the left one.
    LEGACY_PROP2_GATE_LAST = LEGACY_PROP2_GATE + 17,
    LEGACY_PROP_NUM
} LegacyProp;
s32 partyboard_legacy_prop(LegacyProp prop); // for BoardModelCreate

// A text for a window, as the number of a message. Letters as they are, and: \n the next line, ~ the next page, | a
// choice, { and } around words in color, # (or #1, #2, ...) the names that are inserted. portrait: the lines leave room for one.
// The last few stay valid.
u32 partyboard_legacy_say(const char *text, BOOL portrait);

// ---- For the board select. The texts are numbers to add to the ones of any group of messages.
#define LEGACY_TEXT_NAME 0x200 // + the board
#define LEGACY_TEXT_LINE 0x220 // + the board
#define LEGACY_TEXT_MISSING 0x240 // + the game (1 to 3)
#define LEGACY_TEXT_HINT 0x244
#define LEGACY_TEXT_SAY 0x280 // see partyboard_legacy_say
#define LEGACY_TEXT_MINIGAME 0x400 // + the number of an old minigame: its name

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
