#ifndef PORT_NETPLAY_H
#define PORT_NETPLAY_H

// Online play runs the same game on every PC and only sends controller input. For that to work, everything the game can
// see has to be the same everywhere. While a netplay session is active:
//  - controllers, the clock and random seeds come from the session
//  - sound is rendered by the main loop, one frame of sound for one frame of game
//  - disc reads finish before the game goes on
//  - memory the game allocates starts out as zero

#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <dolphin/pad.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL partyboard_net_active(void);
BOOL partyboard_net_game(int game);             // everyone has this Nintendo 64 game (1 to 3)
BOOL partyboard_net_game_any(int game);         // or at least one of the players
u32 partyboard_net_pad_read(PADStatus *status); // PADRead for the game
void partyboard_net_frame_end(void);            // after every pass of the main loop
OSTime partyboard_game_time(void);              // OSGetTime for the game
u32 partyboard_game_tick(void);                 // OSGetTick for the game
void partyboard_net_sound_wait(void);           // in loops that wait for sounds to end without giving up the frame
BOOL partyboard_dvd_read_async(DVDFileInfo *fileInfo, void *addr, s32 length, s32 offset, DVDCallback callback, s32 prio);
BOOL partyboard_net_frame_limiter(void);        // TRUE if the session takes care of the speed
BOOL partyboard_net_frame_ready(void);          // FALSE: another player is not that far yet, try again
BOOL partyboard_net_waiting(void);
void partyboard_net_motor(s32 chan, u32 command); // PADControlMotor for the game
void partyboard_net_card_setup(void);           // before CARDInit

// audio.cpp
void partyboard_audio_net_render(u32 frame);
void partyboard_audio_net_step(void);

#ifdef __cplusplus
}
#endif

#endif
