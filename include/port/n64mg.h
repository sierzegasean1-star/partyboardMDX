#ifndef PORT_N64MG_H
#define PORT_N64MG_H

// The minigames of the three Mario Party games for the Nintendo 64. The old programs themselves play them, from the
// player's own ROM files (see src/port/n64/console), inside of one overlay of this game: n64mgDll.

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { N64MG_4P, N64MG_1VS3, N64MG_2VS2, N64MG_BATTLE, N64MG_SINGLE, N64MG_DUEL, N64MG_KINDS };

s32 partyboard_n64mg_num(void);
s32 partyboard_n64mg_game(s32 no); // 1 to 3
s32 partyboard_n64mg_kind(s32 no);
const char *partyboard_n64mg_name(s32 no);
u32 partyboard_n64mg_mess(s32 no); // the number of a message with its name
BOOL partyboard_n64mg_ready(s32 no); // whether the ROM of its game is there, for everyone who plays
// The later games brought some minigames of the earlier ones back, sometimes under another name. Only the most recent
// version is offered: this is whether no. is one of those, and the ROM of its game is there.
BOOL partyboard_n64mg_offered(s32 no);
BOOL partyboard_n64mg_newer(s32 no); // whether Mario Party 4 itself has a more recent version of it
s32 partyboard_n64mg_list(s32 at); // all that are offered, by their names. -1 after the last one
BOOL partyboard_n64mg_party(s32 no); // whether it came up on the boards of its game. The others were only in its menus

// The one that is played next, or -1. It goes into the game's table of minigames, at the place for its kind, which
// this returns.
s32 partyboard_n64mg_set(s32 no);
s32 partyboard_n64mg_get(void);
BOOL partyboard_n64mg_is(s32 mg); // whether this entry of the table is one of these places

// Playing it
typedef struct {
    s16 character; // of this game: 0 to 7
    s16 group;
    s16 pad; // of the four, or -1 for the computer
    s16 diff;
    s16 coins, stars;
} N64MgPlayer;
typedef struct {
    s16 coins[4]; // that they have got
    s16 place[4]; // 0 the first
    s16 winner; // of a duel, or -1
    s16 item; // that somebody has won alone, of this game, or -1
} N64MgResult;
BOOL partyboard_n64mg_open(const N64MgPlayer players[4], u32 seed, BOOL rules, s32 pot); // pot: the coins of a battle
s32 partyboard_n64mg_step(void); // a sixtieth of a second. 0 as long as it goes on, 1 when it is over, -1 if it broke
u64 partyboard_n64mg_state(void); // a number for everything in the old console's memory, 0 if there is none
BOOL partyboard_n64mg_started(void); // past the explanation
void partyboard_n64mg_draw(f32 bright);
void partyboard_n64mg_result(N64MgResult *result); // of the last one, also after it has been closed
void partyboard_n64mg_close(void);

// The book in the Mini-Game Mode
#define N64MG_PAGE_FILE 0xC000 // the number of a file in DATADIR_MGMODE: the page for the old games
#define N64MG_SIGN_FILE 0xC000 // + 1 to 3: a small sign with the game that a minigame comes from
BOOL partyboard_n64mg_file(s32 dataNum, void **data, u32 *size);
void partyboard_n64mg_prepare(void); // starts the old programs, while something else goes on
void partyboard_n64mg_shutdown(void);
// Computers play this one (-1: none) in a part of the screen, without sound. TRUE as soon as there is something to see.
// place: 0 or 1, for two of them at the same time
void partyboard_n64mg_show(s32 place, s32 no);
BOOL partyboard_n64mg_show_draw(s32 place, f32 x, f32 y, f32 width, f32 height);

// On the board (src/game/board/mg_setup.c): the number of an old minigame of this kind, or -1 if it is the turn of the
// game's own ones. Those come up as often as each of the other games whose ROM is there would. All old minigames of a kind
// are equally likely.
s32 BoardOldMinigamePick(s32 kind);
#define BOARD_OLD_MINIGAME 2000 // + its number, where the board has a number of a minigame

#ifdef __cplusplus
}
#endif

#endif
