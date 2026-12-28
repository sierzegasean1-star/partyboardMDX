#ifndef PORT_AUDIO_H_
#define PORT_AUDIO_H_

#include <dolphin/dvd.h>
#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

void partyboard_audio_lock(void);
void partyboard_audio_unlock(void);
void partyboard_audio_pre_init(void);
void partyboard_audio_start(void);
void partyboard_audio_volume_update(void); // applies the volume settings

// The game sets its volumes through these, 0-127, and the settings scale them.
enum { PARTYBOARD_VOLUME_MUSIC, PARTYBOARD_VOLUME_STREAM, PARTYBOARD_VOLUME_SE, PARTYBOARD_VOLUME_MAX };
void partyboard_msm_volume_set(s32 musicPercent, s32 sePercent);
void partyboard_msm_volume_ready(void); // the sound driver is running now
s32 partyboard_msm_volume_scale(s32 kind, s32 vol); // remembers the game's volume and returns the one to use
void partyboard_audio_shutdown(void);
// Sound of another program that runs inside of this one: left and right in turn. rate 0: it has ended
void partyboard_audio_guest(const s16 *samples, u32 frames, u32 rate);
// How loud its songs and its other sounds are to be, next to each other
void partyboard_audio_guest_volumes(f32 *songs, f32 *sounds);
BOOL partyboard_audio_read_async(DVDFileInfo *fileInfo, void *addr, s32 length, s32 offset, DVDCallback callback);

#ifdef __cplusplus
}
#endif

#endif
