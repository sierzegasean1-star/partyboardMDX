#include "port/widescreen.h"

#include "port/config.hpp"
#include "port/settings.h"

#include <cstring>

#undef GXSetProjection
extern "C" void GXSetProjection(const void *mtx, GXProjectionType type);

namespace {

float g_wide = 1.0f;
s32 g_rawCameras;
bool g_scissorNarrow;

// Everything that is divided by the depth, or the x axis and its offset: both come out narrower around the middle
void project(const void *mtx, GXProjectionType type, float narrow)
{
    float m[4][4];
    std::memcpy(m, mtx, sizeof(m));
    for (float &x : m[0]) {
        x /= narrow;
    }
    GXSetProjection(m, type);
}

} // namespace

namespace partyboard::widescreen {

void apply()
{
    const auto shape = static_cast<Shape>(getSettings().video.pictureShape.getValue());
    g_wide = shape == Shape::Wide ? 4.0f / 3.0f : 1.0f;
    AuroraSetFrameBufferAspect(shape == Shape::Wide ? 16.0f / 9.0f : 0.0f);
    // Next to the queue of songs the picture always has its own shape
    const bool stretch = shape == Shape::Stretch && !getSettings().audio.queueSidebar.getValue();
    AuroraSetViewportPolicy(stretch ? AURORA_VIEWPORT_STRETCH : AURORA_VIEWPORT_FIT);
}

void upgrade_settings()
{
    auto &video = getSettings().video;
    if (video.lockAspectRatio) {
        video.lockAspectRatio.setValue(false);
        video.pictureShape.setValue(static_cast<int>(Shape::Standard));
        config::Save();
    }
}

int window_width()
{
    return static_cast<Shape>(getSettings().video.pictureShape.getValue()) == Shape::Wide ? 1706 : 1280;
}

} // namespace partyboard::widescreen

extern "C" {

f32 partyboard_wide(void)
{
    return g_wide;
}

void partyboard_set_projection(const void *mtx, GXProjectionType type)
{
    project(mtx, type, type == GX_PERSPECTIVE ? g_wide : 1.0f);
}

void partyboard_set_projection_raw(const void *mtx, GXProjectionType type)
{
    GXSetProjection(mtx, type);
}

void partyboard_set_projection_2d(const void *mtx, BOOL full)
{
    g_scissorNarrow = !full && g_wide != 1.0f;
    project(mtx, GX_ORTHOGRAPHIC, full ? 1.0f : g_wide);
}

void partyboard_set_scissor_2d(s32 x, s32 y, s32 w, s32 h)
{
    if (g_scissorNarrow) {
        const float left = 320.0f + (x - 320) / g_wide;
        const float right = 320.0f + (x + w - 320) / g_wide;
        x = static_cast<s32>(left + 0.5f);
        w = static_cast<s32>(right + 0.5f) - x;
    }
    GXSetScissor(x, y, w, h);
}

void partyboard_camera_raw_set(s32 mask, BOOL raw)
{
    g_rawCameras = raw ? g_rawCameras | mask : g_rawCameras & ~mask;
}

BOOL partyboard_camera_raw(s32 camera)
{
    return (g_rawCameras >> camera & 1) != 0;
}

} // extern "C"
