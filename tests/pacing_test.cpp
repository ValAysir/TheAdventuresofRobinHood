// When the next frame is due, for displays and for the timer.
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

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

struct Shown {
    int missed = 0, gaps = 0, longest = 0;  // refreshes that had no new frame, and in how many runs
};

// 1200 refreshes of a `hz` display while we pace at `paceHz` and draw for `ms`,
// `hitchMs` more every 120th frame. Presenting waits for the refresh that shows
// the frame, or with `queued` > 0 only while that many frames wait to be shown.
Shown show(double hz, double paceHz, double ms, double hitchMs, int queued) {
    const double period = FREQ / hz;
    std::vector<int64_t> shownAt;  // the refresh each frame appears on
    uint64_t t = 100;
    while (shownAt.size() < 100 || shownAt.back() < 1300) {
        const uint64_t started = t;
        t += uint64_t((ms + (shownAt.size() % 120 == 119 ? hitchMs : 0)) * 1000);
        int64_t at = int64_t(double(t) / period) + 1;
        if (!shownAt.empty()) at = std::max(at, shownAt.back() + 1);
        shownAt.push_back(at);
        const size_t n = shownAt.size();
        const int64_t until = queued == 0 ? at : n > size_t(queued) ? shownAt[n - 1 - size_t(queued)] : 0;
        t = std::max(t, uint64_t(std::ceil(double(until) * period)));
        t = nextFrameDue(started, t, FREQ, paceHz);
    }
    Shown s;
    for (size_t k = 1; k < shownAt.size(); ++k) {
        if (shownAt[k] <= 100 || shownAt[k] > 1300) continue;  // the start may be uneven
        const int gap = int(shownAt[k] - shownAt[k - 1]) - 1;
        s.missed += gap;
        s.gaps += gap > 0;
        s.longest = std::max(s.longest, gap);
    }
    return s;
}

}  // namespace

int main() {
    check(displayPace(60) == 60 && displayPace(90) == 90 && displayPace(144) == 144, "usual displays");
    check(displayPace(24) == 24 && displayPace(40) == 40, "slow displays");
    check(displayPace(165) == 165 && displayPace(240) == 240, "fast displays at their own rate");
    check(displayPace(360) == 180 && displayPace(500) == 500.0 / 3, "faster ones by every 2nd or 3rd refresh");
    check(displayPace(0) == 0 && displayPace(1) == 0 && displayPace(-60) == 0 && displayPace(100000) == 0 &&
              displayPace(std::numeric_limits<double>::quiet_NaN()) == 0, "nonsense means the timer");

    // The timer: 60 a second from start to start, as long as drawing is quick.
    check(near(nextFrameDue(1000, 1000, FREQ, 0), 1000 + 16666), "timer, instant drawing");
    check(near(nextFrameDue(1000, 1000 + 12000, FREQ, 0), 1000 + 16666), "timer, 12 ms drawing");
    check(near(nextFrameDue(1000, 1000 + 40000, FREQ, 0), 1000 + 40000 + 4166), "timer, 40 ms drawing");
    // The display: a period, of 1 Hz more than reported, after the last start, but
    // 1/240 s to 75% of a period after the return.
    check(near(nextFrameDue(1000, 2000, FREQ, 60), 2000 + 12295), "60 Hz, quick drawing");
    check(near(nextFrameDue(1000, 9000, FREQ, 60), 1000 + 16393), "60 Hz, 8 ms from start to return");
    check(near(nextFrameDue(1000, 41000, FREQ, 60), 41000 + 4166), "60 Hz, slow drawing");
    check(near(nextFrameDue(1000, 41000, FREQ, 240), 41000 + 3112), "240 Hz, slow drawing");

    double share;
    for (const int hz : {60, 90, 144, 165, 240}) {
        const uint64_t refresh = FREQ / uint64_t(hz);
        check(std::abs(framesIn10s(hz, 500, refresh, share) - hz * 10) <= 2, "a frame for every refresh");
        // The start keeps its place in the refresh, so the game may get no more than its minimum.
        check(share > 0.99 * std::min(0.75, hz / 240.0), "the game has its minimum time");
        const int hot = framesIn10s(hz, 0, 0, share);
        check(std::abs(hot - (hz + 1) * 10 * 4 / 3) <= 2, "presents that don't wait: 1.33 times the refresh rate + 1");
    }

    // Steady drawing that fits in a refresh reaches every one, whether presenting
    // waits for the refresh or the driver queues two frames.
    // The system may report the rate rounded down.
    const struct { double hz, reported, ms; } steady[] = {
        {60, 60, 5}, {60, 60, 8}, {90, 90, 2}, {90, 90, 3}, {90, 90, 5}, {144, 144, 2}, {165, 165, 1},
        {59.94, 59, 4}, {59.94, 59, 5}, {119.88, 119, 4}, {143.86, 143, 2}};
    for (const auto& c : steady)
        for (const int queued : {0, 2}) {
            const Shown s = show(c.hz, displayPace(c.reported), c.ms, 0, queued);
            if (s.missed == 0) continue;
            std::printf("FAIL: %g Hz reported as %g, %g ms drawing, queue %d: %d of 1200 refreshes without a new frame\n",
                        c.hz, c.reported, c.ms, queued, s.missed);
            ++fails;
        }
    for (const double hz : {60.0, 90.0})
        for (const int queued : {0, 2}) {
            const Shown s = show(hz, hz, 1, 20, queued);
            // 20 ms late costs the refreshes it covers and at most one more, all in one gap.
            check(s.gaps <= 10 && s.longest <= int(20 * hz / 1000) + 1, "a hitch is over at once");
        }
    const Shown half = show(360, displayPace(360), 0.5, 0, 0);
    check(half.missed == 600 && half.longest == 1, "360 Hz: every second refresh");

    check(framesLasting(4, 0) == 4 && framesLasting(4, 60) == 4, "4 frames at 60");
    check(framesLasting(4, 90) == 6 && framesLasting(4, 144) == 10 && framesLasting(4, 40) == 3, "4 frames elsewhere");

    std::printf(fails ? "%d failures\n" : "pacing: ok\n", fails);
    return fails ? 1 : 0;
}
