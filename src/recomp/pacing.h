// When the frontend draws next, and how long the game runs in between.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rh::recomp {

constexpr double TIMER_HZ = 60;          // drawing without a display to follow
constexpr double MAX_DISPLAY_HZ = 240;   // more drawing than this only costs the game time
// The game's time between two frontend calls, however long drawing takes:
constexpr double MIN_GAME_SECONDS = 1.0 / 240;
constexpr double GAME_SHARE = 0.75;  // but with a display never more than this part of a refresh

// The rate to pace by for a display that reports `reportedHz`; for a very fast
// one every 2nd, 3rd .. refresh, so that frames stay evenly spaced. 0 (use the
// timer) without one, or for nonsense: Windows says 1 for "default".
inline double displayPace(double reportedHz) {
    if (!(reportedHz >= 20 && reportedHz <= 1000)) return 0;
    return reportedHz / std::ceil(reportedHz / MAX_DISPLAY_HZ);
}

// When the next frontend call is due, on a clock of `freq` counts a second,
// after one that ran from `started` to `returned`. paceHz: from displayPace.
// With a display we go 1 Hz faster than that: systems report 59.94 Hz as 59, and
// with a period longer than the real one we'd fall behind and miss refreshes.
// Presenting waits for the display, so it still sets the rhythm.
inline uint64_t nextFrameDue(uint64_t started, uint64_t returned, uint64_t freq, double paceHz) {
    const double period = double(freq) / (paceHz > 0 ? paceHz + 1 : TIMER_HZ);
    const uint64_t due = std::max(started + uint64_t(period), returned + uint64_t(double(freq) * MIN_GAME_SECONDS));
    // About a quarter of the refresh is left for drawing and for the wait in
    // presenting, so the display sets the rhythm and not this clock.
    return paceHz > 0 ? std::min(due, returned + uint64_t(period * GAME_SHARE)) : due;
}

// How many frames take at least as long as `frames` at 60 a second.
inline int framesLasting(int frames, double paceHz) {
    return paceHz > 0 ? int(std::ceil(frames * paceHz / TIMER_HZ)) : frames;
}

}  // namespace rh::recomp
