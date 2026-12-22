// When the next frame is due, for displays and for the timer.
#include <cmath>
#include <cstdio>
#include <limits>

#include "recomp/pacing.h"

using namespace rh::recomp;

namespace {

constexpr uint64_t FREQ = 1000000;  // a clock in microseconds
int fails = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++fails;
}

bool near(uint64_t a, uint64_t b) { return (a > b ? a - b : b - a) <= 1; }

// Frames in ten seconds when drawing takes `draw` us and presenting then waits
// for the display (`refresh` us, 0 = returns at once). share: the game's part.
int framesIn10s(double reportedHz, uint64_t draw, uint64_t refresh, double& share) {
    uint64_t t = 0, game = 0;
    int frames = 0;
    while (t < 10 * FREQ) {
        const uint64_t started = t;
        t += draw;
        if (refresh) t = (t / refresh + 1) * refresh;
        const uint64_t due = nextFrameDue(started, t, FREQ, displayPace(reportedHz));
        game += due - t;
        t = due;
        ++frames;
    }
    share = double(game) / double(t);
    return frames;
}

}  // namespace

int main() {
    check(displayPace(60) == 60 && displayPace(90) == 90 && displayPace(144) == 144, "usual displays");
    check(displayPace(24) == 24 && displayPace(40) == 40, "slow displays");
    check(displayPace(240) == 144, "capped at 144");
    check(displayPace(0) == 0 && displayPace(1) == 0 && displayPace(-60) == 0 && displayPace(100000) == 0 &&
              displayPace(std::numeric_limits<double>::quiet_NaN()) == 0, "nonsense means the timer");

    // The timer: 60 a second from start to start, as long as drawing is quick.
    check(near(nextFrameDue(1000, 1000, FREQ, 0), 1000 + 16666), "timer, instant drawing");
    check(near(nextFrameDue(1000, 1000 + 12000, FREQ, 0), 1000 + 16666), "timer, 12 ms drawing");
    check(near(nextFrameDue(1000, 1000 + 40000, FREQ, 0), 1000 + 40000 + 4166), "timer, 40 ms drawing");
    // The display: 75% of a refresh from when the call returned.
    check(near(nextFrameDue(1000, 9000, FREQ, 60), 9000 + 12500), "60 Hz");
    check(near(nextFrameDue(1000, 9000, FREQ, 90), 9000 + 8333), "90 Hz");
    check(near(nextFrameDue(1000, 90000, FREQ, 144), 90000 + 5208), "144 Hz, slow drawing");

    double share;
    for (const int hz : {60, 90, 144}) {
        const uint64_t refresh = FREQ / uint64_t(hz);
        check(std::abs(framesIn10s(hz, 1000, refresh, share) - hz * 10) <= 2, "a frame for every refresh");
        check(share > 0.74, "the game has 75% of the time");
        const int hot = framesIn10s(hz, 0, 0, share);
        check(std::abs(hot - hz * 10 * 4 / 3) <= 2, "presents that don't wait: 1.33 times the refresh rate");
    }

    check(framesLasting(4, 0) == 4 && framesLasting(4, 60) == 4, "4 frames at 60");
    check(framesLasting(4, 90) == 6 && framesLasting(4, 144) == 10 && framesLasting(4, 40) == 3, "4 frames elsewhere");

    std::printf(fails ? "%d failures\n" : "pacing: ok\n", fails);
    return fails ? 1 : 0;
}
