#include "port/frame_rate.h"

#include "port/settings.h"

#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <aurora/aurora.h>
#include <cmath>
#include <cstdlib>

namespace partyboard::frame_rate {
namespace {

constexpr double kSteps = 60.0;

double g_target = kSteps;
int g_untilCheck;
bool g_recorded; // the last step hasn't been shown completely

double now()
{
    return static_cast<double>(SDL_GetTicksNS()) / 1e9;
}

void wait_until(double time)
{
    const double left = time - now();
    if (left > 0.0) {
        SDL_DelayPrecise(static_cast<Uint64>(left * 1e9));
    }
}

} // namespace

double monitor()
{
    SDL_Window *window = aurora_get_window();
    const SDL_DisplayMode *mode = window != nullptr ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : nullptr;
    if (mode == nullptr) {
        return 0.0;
    }
    if (mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0) {
        return static_cast<double>(mode->refresh_rate_numerator) / mode->refresh_rate_denominator;
    }
    return mode->refresh_rate;
}

double target()
{
    const int wanted = getSettings().video.refreshRate.getValue();
    if (wanted == kOriginal) {
        return kSteps;
    }
    const double screen = monitor();
    if (wanted == kMonitor) {
        return screen > 0.0 ? screen : kSteps;
    }
    // With VSync a picture waits for the screen, so more of them than it can show would slow the game down
    if (getSettings().video.enableVsync && screen > 0.0) {
        return std::min<double>(wanted, screen);
    }
    return wanted;
}

void apply()
{
    g_target = target();
    g_untilCheck = 60;
    aurora_set_frame_interpolation(active());
}

bool recorded()
{
    return g_recorded;
}

bool active()
{
    // A 59.94 or 60 Hz screen gets the steps as they are
    return g_target > kSteps + 1.0;
}

void show(double seconds)
{
    static double stepStart;
    static double stepSeconds;
    static double nextPicture;
    g_recorded = false;

    // This step belongs to the time after the one before. If that is long gone, for example after loading, start anew.
    double start = stepStart + stepSeconds;
    if (now() > start + seconds || start > now() + 2.0 * seconds) {
        start = now();
        nextPicture = start;
    }
    stepStart = start;
    stepSeconds = seconds;

    const double period = 1.0 / g_target;
    const double end = start + seconds;
    // PARTYBOARD_FRAME_RATE_TEST=n: n pictures per step, however long they take
    static const int test = std::getenv("PARTYBOARD_FRAME_RATE_TEST") != nullptr ? std::atoi(std::getenv("PARTYBOARD_FRAME_RATE_TEST")) : 0;
    if (test > 0) {
        for (int i = 1; i <= test; i++) {
            while (!aurora_present_frame(static_cast<float>(i) / test)) {
                SDL_Delay(1);
            }
        }
        return;
    }

    bool shown = false;
    nextPicture = std::max(nextPicture, start);
    while (nextPicture < end) {
        wait_until(nextPicture);
        const double late = now() - nextPicture;
        if (late > period) { // leave out what is over
            nextPicture += std::floor(late / period) * period;
            if (nextPicture >= end) {
                break;
            }
        }
        aurora_present_frame(static_cast<float>((nextPicture - start) / seconds));
        shown = true;
        nextPicture += period;
    }
    if (!shown) {
        aurora_present_frame(1.0f);
    }

    // The window can be moved to another screen
    if (--g_untilCheck <= 0) {
        apply();
    }
}

} // namespace partyboard::frame_rate

void partyboard_frame_end(void)
{
    partyboard::frame_rate::g_recorded = partyboard::frame_rate::active();
    if (partyboard::frame_rate::g_recorded) {
        aurora_end_frame_deferred();
    } else {
        aurora_end_frame();
        static int untilCheck;
        if (--untilCheck <= 0) {
            untilCheck = 60;
            partyboard::frame_rate::apply();
        }
    }
}
