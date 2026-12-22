// When the frontend draws next, and how long the game runs in between.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rh::recomp {

constexpr double TIMER_HZ = 60;          // drawing without a display to follow
constexpr double MAX_DISPLAY_HZ = 144;   // more drawing than this only costs the game time
constexpr double GAME_SHARE = 0.75;      // of a refresh period, between two frontend calls
constexpr double MIN_GAME_SECONDS = 1.0 / 240;  // the same with the timer, however slow drawing is

// The rate to pace by for a display that reports `reportedHz`. 0 (use the
// timer) without one, or for nonsense: Windows says 1 for "default".
inline double displayPace(double reportedHz) {
    return reportedHz >= 20 && reportedHz <= 1000 ? std::min(reportedHz, MAX_DISPLAY_HZ) : 0;
}

// When the next frontend call is due, on a clock of `freq` counts a second,
// after one that ran from `started` to `returned`. paceHz: from displayPace.
inline uint64_t nextFrameDue(uint64_t started, uint64_t returned, uint64_t freq, double paceHz) {
    // Presenting waited for the display; the next one will again.
    if (paceHz > 0) return returned + uint64_t(double(freq) * GAME_SHARE / paceHz);
    return std::max(started + uint64_t(double(freq) / TIMER_HZ), returned + uint64_t(double(freq) * MIN_GAME_SECONDS));
}

// How many frames take at least as long as `frames` at 60 a second.
inline int framesLasting(int frames, double paceHz) {
    return paceHz > 0 ? int(std::ceil(frames * paceHz / TIMER_HZ)) : frames;
}

}  // namespace rh::recomp
