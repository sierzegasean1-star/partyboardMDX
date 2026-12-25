#ifndef PORT_FRAME_RATE_H
#define PORT_FRAME_RATE_H

#ifdef __cplusplus
extern "C" {
#endif

// The game calculates 60 steps in a second, and everything in it counts on that. On a faster screen the port shows
// pictures between the last two steps, so the movements are smoother while the game stays as fast as it was.

// Instead of aurora_end_frame, for a frame of the game
void partyboard_frame_end(void);

#ifdef __cplusplus
}

namespace partyboard::frame_rate {

constexpr int kOriginal = 0;
constexpr int kMonitor = -1;

void apply(); // the refresh rate in the settings
bool active(); // whether there are pictures between the steps
bool recorded(); // whether the last step waits for show()
// Shows the last step until the next one is due. seconds: how long a step takes
void show(double seconds);

double monitor(); // the refresh rate of the screen the window is on, 0 if unknown
double target(); // the number of pictures per second that the settings and the screen allow

} // namespace partyboard::frame_rate
#endif

#endif
