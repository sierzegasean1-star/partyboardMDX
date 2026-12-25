#ifndef PORT_WIDESCREEN_H
#define PORT_WIDESCREEN_H

#include "dolphin/gx.h"
#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

// The picture on a 16:9 screen. The game goes on believing that its picture is 640x480 and 4:3; the port shows
// that picture on a 16:9 area and narrows what is drawn into it by the same amount, so that the shapes stay right
// and there is more to see on the left and the right. Only the drawing knows about this, so everybody in an
// online game can have the shape he likes.

// How much wider the picture is than the original one: 1 or 4/3
f32 partyboard_wide(void);

// The CMake file renames GXSetProjection to this in the whole game: a perspective one shows more on both sides,
// an orthographic one is left as it is, since the game uses these to fill or copy the whole picture.
void partyboard_set_projection(const void *mtx, GXProjectionType type);
// For pictures that are drawn for a texture, and for things that have to cover the whole picture
void partyboard_set_projection_raw(const void *mtx, GXProjectionType type);
// For texts and sprites: keeps them in the 4:3 area in the middle. full: over the whole width
void partyboard_set_projection_2d(const void *mtx, BOOL full);
// An area of a 640x480 picture for texts and sprites, to be called after the projection
void partyboard_set_scissor_2d(s32 x, s32 y, s32 w, s32 h);

// These cameras (a mask) draw for a texture, not for the screen. Creating a camera clears it.
void partyboard_camera_raw_set(s32 mask, BOOL raw);
BOOL partyboard_camera_raw(s32 camera);

#ifdef __cplusplus
}

namespace partyboard::widescreen {
enum class Shape { Wide, Standard, Stretch, Count };
void apply(); // the shape in the settings, to the window
void upgrade_settings(); // from the versions that had "Lock 4:3 Aspect Ratio"
int window_width(); // the one that goes with a height of 960
} // namespace partyboard::widescreen
#endif

#endif
