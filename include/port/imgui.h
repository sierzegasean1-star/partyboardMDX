#ifndef PORT_IMGUI_H_
#define PORT_IMGUI_H_

#include <aurora/aurora.h>

#ifdef __cplusplus
extern "C"
{
#endif

void imgui_main(const AuroraInfo* info);
void frame_limiter();
void frame_limiter_paced(double pace); // 1 is the normal frame time, more is slower
const char* imgui_get_image_path_from_popup();

#ifdef __cplusplus
}
#endif

#endif
