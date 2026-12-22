// Displayed positions between game updates.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

#include "glide.h"

using namespace rh;
using recomp::ViewSnapshot;

namespace {

constexpr double DT = 1.0 / 60;
int fails = 0;

void check(bool ok, const char* test, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s: %s\n", test, what);
    ++fails;
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

ViewSnapshot::Ch man(int wx, int wy, int height = 0, int parent = -1) {
    ViewSnapshot::Ch c;
    c.wx = wx;
    c.wy = wy;
    c.height = height;
    c.frame = 0;
    c.parent = parent;
    return c;
}

ViewSnapshot snap(std::initializer_list<ViewSnapshot::Ch> chars) {
    ViewSnapshot s;
    s.serial = 1;
    s.chars = chars;
    return s;
}

bool same(const std::vector<CharPose>& a, const std::vector<CharPose>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].x != b[i].x || a[i].y != b[i].y || a[i].height != b[i].height || a[i].cellX != b[i].cellX ||
            a[i].cellY != b[i].cellY)
            return false;
    return true;
}

void steadyWalk() {
    Glide g;
    ViewSnapshot s = snap({man(0, 8)});
    g.update(s, DT);
    double last = 0;
    bool forward = true, small = true, behind = true;
    for (int f = 0;; ++f) {
        const int target = 1 + f * 5 / 66;  // +1 every 0.22 s = 13.2 frames
        if (target > 10) break;
        s.chars[0].wx = target;
        const double x = g.update(s, DT)[0].x;
        forward &= x > last;
        small &= x - last <= 0.1;
        behind &= x <= target + 1e-9;
        last = x;
    }
    check(forward, "steadyWalk", "a frame did not advance");
    check(small, "steadyWalk", "a frame advanced more than 0.1");
    check(behind, "steadyWalk", "ahead of the target");
    check(last > 9, "steadyWalk", "fell behind");
}

void startsAtOnce() {
    Glide g;
    g.update(snap({man(16, 16, 0)}), DT);
    const CharPose p = g.update(snap({man(20, 12, 8)}), DT)[0];
    const double t = DT / 0.22;
    check(near(p.x, 16 + 4 * t) && near(p.y, 16 - 4 * t) && near(p.height, 8 * t), "startsAtOnce",
          "not one frame along the line");
}

void repeatedSnapshot() {
    Glide g;
    ViewSnapshot s = snap({man(16, 16)});
    g.update(s, DT);
    s.chars[0].wx = 20;
    double x = 0;
    for (int f = 1; f <= 14; ++f) {
        ++s.serial;
        x = g.update(s, DT)[0].x;
        if (f == 7) check(near(x, 16 + 4 * 7 * DT / 0.22), "repeatedSnapshot", "glide restarted");
    }
    check(x == 20, "repeatedSnapshot", "did not arrive");
}

void retarget() {
    Glide g;
    g.update(snap({man(16, 16)}), DT);
    g.update(snap({man(24, 16)}), DT);
    const double half = g.update(snap({man(24, 16)}), 0.11 - DT)[0].x;
    check(near(half, 20), "retarget", "not half way");
    const CharPose p = g.update(snap({man(24, 24)}), DT)[0];
    const double t = DT / 0.22;
    check(near(p.x, 20 + 4 * t) && near(p.y, 16 + 8 * t), "retarget", "did not continue from where it was");
    const CharPose end = g.update(snap({man(24, 24)}), 0.22 - 2 * DT)[0];
    check(end.x < 24 && end.y < 24, "retarget", "the new glide was shorter than 0.22 s");
}

void teleport() {
    for (const bool onX : {true, false}) {
        for (const int sign : {1, -1}) {
            Glide g;
            g.update(snap({man(100, 100)}), DT);
            const ViewSnapshot far = snap({man(100 + (onX ? 9 * sign : 0), 100 + (onX ? 0 : 9 * sign))});
            check(same(g.update(far, DT), restPoses(far)), "teleport", "9 units did not snap");
            g.reset();
            g.update(snap({man(100, 100)}), DT);
            const ViewSnapshot next = snap({man(100 + (onX ? 8 * sign : 0), 100 + (onX ? 0 : 8 * sign))});
            check(!same(g.update(next, DT), restPoses(next)), "teleport", "8 units snapped");
        }
    }
}

void appears() {
    Glide g;
    ViewSnapshot gone = snap({man(16, 16)});
    gone.chars[0].frame = 0xFFFF;
    g.update(gone, DT);
    const ViewSnapshot seen = snap({man(20, 16)});
    check(same(g.update(seen, DT), restPoses(seen)), "appears", "appearing did not snap");
    gone.chars[0].wx = 24;
    check(same(g.update(gone, DT), restPoses(gone)), "appears", "disappearing did not snap");
}

void countChange() {
    Glide g;
    g.update(snap({man(16, 16)}), DT);
    const ViewSnapshot two = snap({man(20, 16), man(40, 40)});
    check(same(g.update(two, DT), restPoses(two)), "countChange", "more characters did not snap");
    const ViewSnapshot one = snap({man(24, 16)});
    check(same(g.update(one, DT), restPoses(one)), "countChange", "fewer characters did not snap");
}

void emptySnapshot() {
    Glide g;
    check(g.update(ViewSnapshot{}, DT).empty(), "emptySnapshot", "poses from nothing");
    check(g.update(ViewSnapshot{}, DT).empty(), "emptySnapshot", "poses from nothing, again");
    const ViewSnapshot s = snap({man(16, 16)});
    check(same(g.update(s, DT), restPoses(s)), "emptySnapshot", "first characters did not snap");
}

void stall() {
    Glide g;
    g.update(snap({man(16, 16)}), DT);
    g.update(snap({man(19, 13, 5)}), DT);
    const ViewSnapshot s = snap({man(19, 13, 5)});
    check(same(g.update(s, 5), restPoses(s)), "stall", "not exactly on the target");
}

void noTime() {
    Glide g;
    g.update(snap({man(16, 16)}), DT);
    check(g.update(snap({man(20, 16)}), 0)[0].x == 16, "noTime", "moved with dt 0");
    check(g.update(snap({man(20, 16)}), -1)[0].x == 16, "noTime", "moved with negative dt");
    check(g.update(snap({man(20, 16)}), std::nan(""))[0].x == 16, "noTime", "moved with dt NaN");
    check(near(g.update(snap({man(20, 16)}), DT)[0].x, 16 + 4 * DT / 0.22), "noTime", "glide disturbed");
}

// The mount is listed after its rider, and the rider's rider before both.
void rider() {
    Glide g;
    ViewSnapshot s = snap({man(33, 30, 20, 1), man(34, 31, 12, 2), man(32, 32)});
    check(same(g.update(s, DT), restPoses(s)), "rider", "not at rest to begin with");
    int wx = 32, wy = 32;
    bool together = true;
    for (int f = 0; f < 120; ++f) {
        if (f % 13 == 0) (f < 60 ? wx : wy) += 3;  // turns half way
        const bool turned = f >= 60;
        s.chars = {man(wx + (turned ? -1 : 1), wy - 2, 20, 1), man(wx + 2, wy + (turned ? 2 : -1), 12, 2),
                   man(wx, wy)};
        const auto& p = g.update(s, DT);
        for (int i = 0; i < 2; ++i) {
            const auto &r = s.chars[size_t(i)], &m = s.chars[size_t(r.parent)];
            const CharPose &pr = p[size_t(i)], &pm = p[size_t(r.parent)];
            together &= near(pr.x - pm.x, r.wx - m.wx) && near(pr.y - pm.y, r.wy - m.wy) &&
                        near(pr.height - pm.height, r.height - m.height);
        }
    }
    check(together, "rider", "rider drifted from its mount");
    check(same(g.update(s, 5), restPoses(s)), "rider", "not exactly at rest afterwards");
}

// A rider keeps the game's cell relation to its mount, even where its own position says otherwise.
void riderCell() {
    Glide g;
    g.update(snap({man(31, 31), man(31, 31, 12, 0), man(33, 31, 12, 0)}), DT);
    const ViewSnapshot s = snap({man(34, 34), man(34, 34, 12, 0), man(36, 34, 12, 0)});
    bool follows = true;
    for (int f = 0; f < 20; ++f) {
        const auto& p = g.update(s, DT);
        follows &= p[1].cellX == p[0].cellX && p[1].cellY == p[0].cellY;
        follows &= p[2].cellX == p[0].cellX && p[2].cellY == p[0].cellY;  // game: all in cell (4,4)
    }
    check(follows, "riderCell", "rider sorted apart from its mount");
}

// A rider the game has in another cell than its mount stays in the cells it leaves and enters.
void riderStraddle() {
    struct Case { const char* name; int fromX, fromY, toX, toY, offX, offY; };
    const Case cases[] = {
        {"behind on x", 36, 16, 40, 16, -1, 0},        // rider stays in cell 4
        {"map edge", 4, 16, 8, 16, -1, 0},             // rider stays in cell 0
        {"behind on y", 16, 36, 16, 40, 0, -1},        // rider stays in cell 4
        {"changes cell", 44, 16, 48, 16, -6, 0},       // rider goes from cell 4 to 5
    };
    for (const Case& k : cases) {
        for (const bool chain : {false, true}) {
            auto at = [&](int x, int y) {
                ViewSnapshot s = snap({man(x, y), man(x + k.offX, y + k.offY, 12, 0)});
                // A second rider on the first, a cell further back still.
                if (chain) s.chars.push_back(man(x + k.offX * 2, y + k.offY * 2, 24, 1));
                return s;
            };
            Glide g;
            const ViewSnapshot from = at(k.fromX, k.fromY), to = at(k.toX, k.toY);
            g.update(from, DT);
            const auto start = restPoses(from), end = restPoses(to);
            bool own = true, onMap = true, began = false, finished = false;
            for (int f = 0; f < 20; ++f) {
                const auto& p = g.update(to, DT);
                for (size_t i = 1; i < p.size(); ++i) {
                    const bool atStart = p[i].cellX == start[i].cellX && p[i].cellY == start[i].cellY;
                    const bool atEnd = p[i].cellX == end[i].cellX && p[i].cellY == end[i].cellY;
                    own &= atStart || atEnd;
                    onMap &= p[i].cellX >= 0 && p[i].cellY >= 0;
                    if (i == 1) began |= atStart, finished |= atEnd;
                }
            }
            check(own, "riderStraddle", k.name);
            check(onMap, "riderStraddle", "off the map");
            check(began && finished, "riderStraddle", "did not pass from its start cell to its end cell");
        }
    }
}

void riderLoop() {
    Glide g;
    ViewSnapshot s = snap({man(16, 16, 0, 0), man(24, 24, 0, 2), man(32, 32, 0, 1), man(40, 40, 0, 1),
                           man(48, 48, 0, 99), man(56, 56, 0, -7)});
    check(same(g.update(s, DT), restPoses(s)), "riderLoop", "bad parents not at rest");
    for (auto& c : s.chars) c.wx += 4;
    const auto& p = g.update(s, DT);
    bool glided = true;
    for (size_t i = 0; i < p.size(); ++i) glided &= near(p[i].x, s.chars[i].wx - 4 + 4 * DT / 0.22);
    check(glided, "riderLoop", "bad parents not treated as on foot");
}

// Getting on and off a walking mount: no frame moves further than walking does.
void mountDismount() {
    Glide g;
    ViewSnapshot s = snap({man(40, 40), man(40, 40)});
    g.update(s, DT);
    CharPose last = g.update(s, DT)[1];
    int wx = 40;
    bool smooth = true, seated = false, arrived = true;
    for (int f = 0; f < 90; ++f) {
        if (f % 14 == 0) wx += 4;
        s.chars[0].wx = wx;
        // Waits, gets on at frame 20, gets off at frame 62 where it was.
        if (f == 20) s.chars[1].parent = 0;
        if (f == 62) s.chars[1].parent = -1;
        if (s.chars[1].parent == 0) s.chars[1].wx = wx;
        const auto& p = g.update(s, DT);
        smooth &= std::hypot(p[1].x - last.x, p[1].y - last.y) < 1.0;
        if (f == 55) seated = near(p[1].x, p[0].x);
        last = p[1];
    }
    arrived = same(g.update(s, 5), restPoses(s));
    check(smooth, "mountDismount", "teleported");
    check(seated, "mountDismount", "never reached the seat");
    check(arrived, "mountDismount", "not exactly at rest afterwards");
}

void clippedCorner() {
    for (const int startY : {31, 25}) {  // near the corner, and off centre
        Glide g;
        g.update(snap({man(31, startY)}), DT);
        const ViewSnapshot s = snap({man(33, startY == 31 ? 33 : 32)});
        bool ok = true;
        for (int f = 0; f < 20; ++f) {
            const CharPose p = g.update(s, DT)[0];
            ok &= (p.cellX == 3 && p.cellY == 3) || (p.cellX == 4 && p.cellY == 4);
        }
        check(ok, "clippedCorner", "used a cell it neither left nor entered");
    }
    Glide g;
    g.update(snap({man(31, 31)}), DT);
    const CharPose p = g.update(snap({man(33, 33)}), DT)[0];
    check(p.cellX == 3 && p.cellY == 3, "clippedCorner", "left the start cell before the position did");
}

// Two walking in step whose places tie in depth: the game's draw list settles
// it, the same way on every frame.
void inStep() {
    const std::vector<uint8_t> mem(1);
    for (const bool apart : {false, true})  // on one spot, or side by side
        for (const int front : {0, 1}) {
            Glide g;
            int frames = 0, wrong = 0;
            for (int step = 0; step < 40; ++step) {
                const int at = 200 + 3 * step, down = 100 + 2 * step;
                ViewSnapshot s = snap({man(at, down), man(at, down)});
                std::fill(s.map.begin(), s.map.end(), 0xFF);
                if (apart) { ++s.chars[1].wx; --s.chars[1].wy; }
                s.camX = at / 8 - 4;
                s.camY = down / 8 - 4;
                for (int i = 0; i < 2; ++i) {
                    s.chars[size_t(i)].frame = i;
                    s.chars[size_t(i)].order = i == front;
                }
                for (int f = 0; f < 13; ++f) {
                    const auto& poses = g.update(s, DT);
                    if (poses[0].cellX != poses[1].cellX || poses[0].cellY != poses[1].cellY) continue;
                    const auto list = buildScene(s, poses, mem.data(), {384, 128 * SX, 16 * SY, false});
                    ++frames;
                    wrong += list.size() != 2 || list[1].index != front;
                }
            }
            check(frames > 200, "inStep", "enough frames in one cell");
            check(wrong == 0, "inStep", "someone changed places");
            if (wrong) std::printf("  %d of %d frames, apart %d, front %d\n", wrong, frames, apart, front);
        }
}

void loadMidGlide() {
    Glide g;
    g.update(snap({man(16, 16)}), DT);
    g.update(snap({man(20, 16)}), DT);
    g.reset();
    const ViewSnapshot s = snap({man(22, 18)});
    check(same(g.update(s, DT), restPoses(s)), "loadMidGlide", "slid after reset");
}

// A character showing `frame`, one unit further on x per step.
ViewSnapshot showing(int frame, int wx = 16, bool mirrored = false) {
    ViewSnapshot s = snap({man(wx, 16)});
    s.chars[0].frame = frame;
    s.chars[0].mirrored = mirrored;
    return s;
}

bool still(const CharPose& p) { return p.fromFrame < 0 && p.progress == 1; }

// Each of K pictures shows equally long, whether or not the character moves.
void evenSpacing() {
    for (const int count : {1, 5, 12})
        for (const int step : {0, 3}) {
            Glide g;
            g.update(showing(1), DT);
            std::vector<int> shown(size_t(count) + 2);
            bool from = true;
            const int frames = 10 * (count + 1);
            int last = 0;
            bool inOrder = true;
            for (int f = 1; f <= frames; ++f) {
                const CharPose p = g.update(showing(2, 16 + step), 0.22 / frames)[0];
                const int n = inBetween(p.progress, count);
                inOrder &= n == last || n == last + 1;
                last = n;
                ++shown[size_t(n)];
                from &= f == frames || p.fromFrame == 1;
            }
            check(inOrder && from, "evenSpacing", "pictures out of order, or not from the last frame");
            check(shown.front() == 9 && shown.back() == 1, "evenSpacing", "the game's frames at the ends");
            for (int n = 1; n <= count; ++n) check(shown[size_t(n)] == 10, "evenSpacing", "not evenly spread");
            // At 60 Hz every picture still gets its turn.
            g.update(showing(3), 0);
            for (int f = last = 0; f < 14; ++f) {
                const int n = inBetween(g.update(showing(3), DT)[0].progress, count);
                check(n <= last + 1, "evenSpacing", "skipped a picture at 60 Hz");
                last = n;
            }
            check(last == count + 1, "evenSpacing", "did not finish in one update");
        }
    check(inBetween(0, 5) == 0 && inBetween(1, 5) == 6 && inBetween(0.5, 0) == 0 && inBetween(1, 0) == 1,
          "evenSpacing", "the ends");
}

// A change that arrives early starts from the last game frame, and the count begins again.
void earlyChange() {
    Glide g;
    g.update(showing(1), DT);
    g.update(showing(2), 0.1);
    const CharPose p = g.update(showing(3), 0.022)[0];
    check(p.fromFrame == 2 && near(p.progress, 0.1), "earlyChange", "not from the last game frame");
    const CharPose same = g.update(showing(3, 17), 0.022)[0];
    check(same.fromFrame == 2 && near(same.progress, 0.2), "earlyChange", "a step disturbed the pictures");
}

void straightTo() {
    Glide g;
    auto start = [&] {
        g.reset();
        g.setEnabled(true);
        g.update(showing(1), DT);
        check(!still(g.update(showing(2), DT)[0]), "straightTo", "the change plays when nothing is in its way");
    };
    // Each arrives with a change of frame, and in the middle of one.
    for (const int frame : {2, 3}) {
        start();
        check(still(g.update(showing(frame, 25), DT)[0]), "straightTo", "teleport");
        start();
        check(still(g.update(showing(frame, 16, true), DT)[0]), "straightTo", "turned to a mirrored facing");
        check(still(g.update(showing(frame, 16, true), DT)[0]), "straightTo", "and took it up again");
        start();
        g.reset();  // the view returns, quick load
        check(still(g.update(showing(frame), DT)[0]), "straightTo", "reset");
        start();
        g.setEnabled(false);
        check(still(g.update(showing(frame), DT)[0]), "straightTo", "--no-smooth-motion");
        start();
        ViewSnapshot two = showing(frame);
        two.chars.push_back(man(40, 40));
        check(still(g.update(two, DT)[0]), "straightTo", "another number of characters");
    }
    start();
    check(still(g.update(showing(0xFFFF), DT)[0]), "straightTo", "disappears");
    check(still(g.update(showing(3), DT)[0]), "straightTo", "appears");
    start();
    check(still(g.update(showing(-0x52), DT)[0]), "straightTo", "smoke");
    check(still(g.update(showing(3), DT)[0]), "straightTo", "out of smoke");
}

bool noStep(const CharPose& p) { return p.step == 1; }

// A move without a change of frame counts from 0 to 1, once per move.
void steps() {
    for (const int count : {1, 5, 12}) {
        Glide g;
        g.update(showing(1), DT);
        const int frames = 10 * (count + 1);
        std::vector<int> shown(size_t(count) + 2);
        for (int f = 1; f <= frames; ++f) {
            const CharPose p = g.update(showing(1, 18), 0.22 / frames)[0];  // the same snapshot again and again
            ++shown[size_t(inBetween(p.step, count))];
            check(still(p), "steps", "a step is not a change of frame");
        }
        check(shown.front() == 9 && shown.back() == 1, "steps", "the game's frame at the ends");
        for (int n = 1; n <= count; ++n) check(shown[size_t(n)] == 10, "steps", "not evenly spread");
        bool again = false;
        for (int f = 0; f < 30; ++f) again |= !noStep(g.update(showing(1, 18), DT)[0]);
        check(!again, "steps", "started again without a move");
    }
    for (const bool onX : {true, false}) {
        Glide g;
        ViewSnapshot s = showing(1);
        g.update(s, DT);
        ++(onX ? s.chars[0].wx : s.chars[0].wy);
        check(near(g.update(s, 0.022)[0].step, 0.1), "steps", "a move on one axis");
    }
}

// Moving on every update, 13.2 pictures of a 60 Hz display each: the pictures go round in order, evenly.
void stepAfterStep() {
    Glide g;
    g.update(showing(1, 16), DT);
    constexpr int COUNT = 5;
    int last = 0, held = 0, longest = 0, rounds = 0;
    bool inOrder = true;
    for (int f = 0; f < 66 * 4; ++f) {  // 20 updates
        const int n = inBetween(g.update(showing(1, 17 + f * 5 / 66), DT)[0].step, COUNT) % (COUNT + 1);
        inOrder &= n == last || n == (last + 1) % (COUNT + 1);
        rounds += n == 0 && last != 0;
        held = n == last ? held + 1 : 1;
        longest = std::max(longest, held);
        last = n;
    }
    check(inOrder && rounds >= 19, "stepAfterStep", "a picture out of order or missing");
    check(longest <= 3, "stepAfterStep", "a picture held too long");
}

void stepAndChange() {
    Glide g;
    g.update(showing(1), DT);
    g.update(showing(1, 18), 0.11);
    CharPose p = g.update(showing(2, 18), 0.022)[0];
    check(noStep(p) && p.fromFrame == 1 && near(p.progress, 0.1), "stepAndChange", "the change takes over");
    p = g.update(showing(3, 20), 0.022)[0];
    check(noStep(p) && p.fromFrame == 2, "stepAndChange", "moving and changing at once is a change");
    // A step during a change: the change goes on, for packs without pictures for the step.
    p = g.update(showing(3, 22), 0.022)[0];
    check(near(p.step, 0.1) && p.fromFrame == 2 && near(p.progress, 0.2), "stepAndChange", "both are passed on");
}

void noSteps() {
    Glide g;
    auto start = [&] {
        g.reset();
        g.setEnabled(true);
        g.update(showing(1), DT);
        check(!noStep(g.update(showing(1, 18), DT)[0]), "noSteps", "a step plays when nothing is in its way");
    };
    for (const int to : {18, 19}) {  // in the middle of a step, and along with another
        start();
        check(noStep(g.update(showing(1, to, true), DT)[0]), "noSteps", "turned to a mirrored facing");
        check(noStep(g.update(showing(1, to, true), DT)[0]), "noSteps", "and took it up again");
        start();
        g.reset();
        check(noStep(g.update(showing(1, to), DT)[0]), "noSteps", "reset");
        start();
        g.setEnabled(false);
        check(noStep(g.update(showing(1, to), DT)[0]), "noSteps", "--no-smooth-motion");
        start();
        check(noStep(g.update(showing(0xFFFF, to), DT)[0]), "noSteps", "disappears");
        check(noStep(g.update(showing(1, to + 1), DT)[0]), "noSteps", "appears");
        start();
        g.update(showing(-0x52, to), DT);
        check(noStep(g.update(showing(-0x52, to + 1), DT)[0]) && g.changed().empty(), "noSteps", "smoke");
    }
    start();
    check(noStep(g.update(showing(1, 27), DT)[0]), "noSteps", "teleport");
    g.reset();
    ViewSnapshot s = showing(1);
    g.update(s, DT);
    s.chars[0].height = 5;
    check(noStep(g.update(s, DT)[0]) && g.changed().empty(), "noSteps", "height alone");
}

void riderSteps() {
    Glide g;
    ViewSnapshot s = snap({man(16, 16), man(16, 16, 12, 0)});
    auto move = [&](int by) {
        for (auto& c : s.chars) c.wx += by;
    };
    g.update(s, DT);
    move(2);
    auto p = g.update(s, DT);
    check(!noStep(p[0]) && noStep(p[1]) && g.changed().size() == 1, "riderSteps", "only the mount walks");
    s.chars[1].parent = -1;
    move(2);
    check(noStep(g.update(s, DT)[1]), "riderSteps", "getting off is no step");
    move(2);
    check(!noStep(g.update(s, DT)[1]), "riderSteps", "but the next one on foot is");
    s.chars[1].parent = 0;
    check(noStep(g.update(s, DT)[1]), "riderSteps", "getting on ends it");
}

// The frame before this one, however the change came about and however long ago.
void frameBefore() {
    for (const bool on : {true, false}) {
        Glide g;
        g.setEnabled(on);
        check(g.update(showing(1), DT)[0].before == -1, "frameBefore", "nothing before the first");
        check(g.update(showing(2), DT)[0].before == 1, "frameBefore", "during the change");
        for (int f = 0; f < 30; ++f) g.update(showing(2), DT);
        check(g.update(showing(2), DT)[0].before == 1, "frameBefore", "long after it");
        check(g.update(showing(3, 16, true), DT)[0].before == 2, "frameBefore", "turned to a mirrored facing");
        check(g.update(showing(4, 60, true), DT)[0].before == 3, "frameBefore", "teleport");
        g.update(showing(-0x52, 60, true), DT);
        check(g.update(showing(5, 60, true), DT)[0].before == 4, "frameBefore", "smoke in between");
        g.update(showing(0xFFFF, 60), DT);
        check(g.update(showing(6, 60), DT)[0].before == -1, "frameBefore", "appeared: maybe somebody else");
        g.update(showing(7, 60), DT);
        // Another sheet, so somebody else's looks: at once, and in the middle of smoke.
        ViewSnapshot other = showing(47, 60);
        other.chars[0].baseFrame = 40;
        check(g.update(other, DT)[0].before == -1, "frameBefore", "a new base frame");
        other.chars[0].frame = 48;
        check(g.update(other, DT)[0].before == 47, "frameBefore", "and on from there");
        other.chars[0].frame = -0x52;
        other.chars[0].baseFrame = 80;
        g.update(other, DT);
        other.chars[0].frame = 85;
        check(g.update(other, DT)[0].before == -1, "frameBefore", "a new base frame in smoke");
        other.chars[0].frame = 86;
        other.chars[0].baseFrame = 86;
        check(g.update(other, DT)[0].before == -1, "frameBefore", "again");
        other.chars[0].baseFrame = 80;
        check(g.update(other, DT)[0].before == -1, "frameBefore", "a new base frame, the same picture");
        g.reset();
        check(g.update(showing(8, 60), DT)[0].before == -1, "frameBefore", "reset");
    }
}

void riderFrames() {
    Glide g;
    ViewSnapshot s = snap({man(16, 16), man(16, 16, 12, 0)});
    g.update(s, DT);
    s.chars[0].frame = 5;
    g.update(s, 0.11);
    s.chars[1].frame = 7;
    const auto& p = g.update(s, 0.022);
    check(p[0].fromFrame == 0 && near(p[0].progress, 0.6), "riderFrames", "the mount's own change");
    check(p[1].fromFrame == 0 && near(p[1].progress, 0.1), "riderFrames", "the rider's own change");
}

// Each change is reported once, by the update it begins with, if it plays.
void reported() {
    Glide g;
    g.update(showing(1), DT);
    check(g.changed().empty(), "reported", "nothing changed yet");
    g.update(showing(2), 5);  // over at once, but it did happen
    const auto& now = g.changed();
    check(now.size() == 1 && now[0].who == 0 && now[0].from == 1 && now[0].to == 2, "reported", "a change");
    g.update(showing(2), DT);
    check(g.changed().empty(), "reported", "reported twice");
    g.update(showing(3, 16, true), DT);
    check(g.changed().empty(), "reported", "one that doesn't play");
    g.update(showing(3, 18, true), DT);
    check(g.changed().size() == 1 && g.changed()[0].from == 3 && g.changed()[0].to == 3, "reported", "a step");
    g.update(showing(3, 18, true), DT);
    check(g.changed().empty(), "reported", "a step reported twice");
    g.update(showing(4, 20, true), DT);
    check(g.changed().size() == 1 && g.changed()[0].from == 3 && g.changed()[0].to == 4, "reported",
          "a move with a change of frame: only the change");
}

// Robin on foot, his place and what the stick asks for changed step by step.
struct Walker {
    Glide g;
    ViewSnapshot s = snap({man(100, 100)});
    Walker() {
        s.chars[0].baseFrame = s.chars[0].anchorFrame = 0;
        s.chars[0].facingOffset = 40;
        g.update(s, DT);
    }
    ViewSnapshot::Ch& c() { return s.chars[0]; }
    // One game update, seen on 13 frames. The heading must be the same on all of them.
    Heading see() {
        ++s.serial;
        const Heading h = g.update(s, DT)[0].heading;
        for (int f = 0; f < 12; ++f) check(g.update(s, DT)[0].heading == h, "Walker", "changed between updates");
        return h;
    }
    Heading go(int dx, int dy) {
        c().wx += dx;
        c().wy += dy;
        c().frame = c().anchorFrame + (c().frame - c().anchorFrame == 1 ? 2 : 1);
        return see();
    }
    void ask(int x, int y) { c().askX = x; c().askY = y; want(x, y); }
    void want(int x, int y) { c().wantX = x; c().wantY = y; }
    void face(int dir) {  // as the game numbers them
        c().mirrored = (dir & 2) != 0;
        c().anchorFrame = dir & 1 ? 40 : 0;
        c().frame = c().anchorFrame;
    }
    Heading stand() {
        c().frame = c().anchorFrame;
        c().askX = c().askY = 0;  // as the machine does
        return see();
    }
};

const char* const HEAD = "headings";

void headings() {
    struct Way { int x, y; Heading h; };
    const Way ways[] = {{1, -1, Heading::Right}, {-1, 1, Heading::Left}, {1, 1, Heading::Down}, {-1, -1, Heading::Up}};
    for (const bool gliding : {true, false})
        for (const bool asked : {true, false})  // anybody can walk straight, asked by the stick or not
            for (const Way& way : ways) {
                Walker w;
                w.g.setEnabled(gliding);
                check(w.see() == Heading::None, HEAD, "none to begin with");
                if (asked) w.ask(way.x, way.y);
                for (const int n : {1, 1, 2, 1, 2, 3, 8})
                    check(w.go(way.x * n, way.y * n) == way.h, HEAD, "from the first step, whatever its size");
                check(w.go(0, 0) == way.h, HEAD, "an update without a move");
                check(w.go(way.x, way.y * 2) == way.h, HEAD, "a rounding difference");
                check(w.stand() == way.h && w.stand() == way.h, HEAD, "he stops facing the way he walked");
                w.c().frame = 13;  // the bow, facing the same way
                check(w.see() == way.h, HEAD, "an action keeps it");
                w.stand();
                for (const Way& next : ways) {  // turning shows at once
                    if (asked) w.ask(next.x, next.y);
                    check(w.go(next.x, next.y) == next.h, HEAD, "a turn");
                    if (asked) w.ask(way.x, way.y);
                    check(w.go(way.x, way.y) == way.h, HEAD, "and back");
                }
                for (const auto& [x, y] : {std::pair(way.x, 0), std::pair(0, way.y), std::pair(-way.x, 0)}) {
                    if (asked) w.ask(x, y);  // a turn to a diagonal, he may face that way already
                    check(w.go(x * 2, y * 2) == Heading::None, HEAD, "along one axis: none, at once");
                    if (asked) w.ask(way.x, way.y);
                    check(w.go(way.x, way.y) == way.h, HEAD, "straight again, at once");
                }
            }
    Walker w;
    check(w.go(1, 2) == Heading::None, HEAD, "two axes by different amounts isn't straight");
    w.go(1, 1);
    check(w.go(1, -2) == Heading::None, HEAD, "nor is it the way he went");
}

// Let go, the stick no longer splits his steps: one or two more come, on one axis.
void lettingGo() {
    for (const int last : {1, 2})
        for (const bool onX : {true, false}) {
            Walker w;
            w.ask(1, -1);
            w.go(1, -1);
            w.go(2, -2);
            w.ask(0, 0);
            for (int k = 0; k < last; ++k)
                check(w.go(onX ? 2 : 0, onX ? 0 : -2) == Heading::Right, HEAD, "the last steps after letting go");
            check(w.stand() == Heading::Right, HEAD, "and then he stands");
            check(w.go(onX ? 2 : 0, onX ? 0 : -2) == Heading::None, HEAD, "a walk of the game's own later");
        }
    Walker w;
    w.ask(1, -1);
    w.go(1, -1);
    w.ask(0, 0);
    w.go(2, 0);
    w.go(2, 0);
    check(w.go(2, 0) == Heading::None, HEAD, "a third step is a walk");
    w.ask(1, -1);
    w.go(1, -1);
    w.ask(0, 0);
    check(w.go(0, 2) == Heading::None, HEAD, "a step another way");
}

void alongWalls() {
    Walker w;
    w.ask(1, -1);
    check(w.go(1, -1) == Heading::Right, HEAD, "towards the wall");
    // The last unit before the wall: a step of 2 doesn't fit, the next of 1 does.
    check(w.go(2, 0) == Heading::None, HEAD, "sliding");
    check(w.go(1, -1) == Heading::None, HEAD, "one straight step in a slide doesn't flicker");
    check(w.go(1, 0) == Heading::None && w.go(2, 0) == Heading::None, HEAD, "sliding on");
    check(w.go(1, -1) == Heading::None && w.go(2, -2) == Heading::Right, HEAD, "past the wall");
    w.go(2, 0);
    w.ask(-1, -1);
    check(w.go(-1, -1) == Heading::Up, HEAD, "a turn out of a slide shows at once");
    check(w.go(0, 0) == Heading::Up && w.go(0, 0) == Heading::Up, HEAD, "against a wall that stops him");
    w.ask(1, -1);
    check(w.go(0, 0) == Heading::None, HEAD, "sent another way, and stopped there too");
    w.go(2, 0);
    w.stand();
    check(w.go(1, -1) == Heading::Right, HEAD, "a new walk after a slide");
    w.face(3);
    w.ask(-1, 1);
    check(w.go(-2, 0) == Heading::None && w.go(-1, 1) == Heading::None, HEAD, "a turn into a slide");

    w = Walker();
    w.ask(1, -1);
    w.c().wx += 2;  // the first step of a walk may show the standing frame
    check(w.see() == Heading::None && w.go(1, -1) == Heading::None && w.go(1, 0) == Heading::None, HEAD,
          "a slide from the first step on");

    // A last step of the old walk, facing the old way, after the stick asks for a new one.
    w = Walker();
    w.ask(1, 0);
    w.go(2, 0);
    w.ask(-1, 1);
    check(w.go(2, 0) == Heading::None, HEAD, "still the old walk");
    w.face(3);
    check(w.go(-1, 1) == Heading::Left, HEAD, "which is no slide: the turn shows at once");
}

// The game first turns him, one update without a move, then he walks.
void settingOff() {
    struct Way { int x, y; int facing; Heading h; };
    const Way ways[] = {{1, -1, 0, Heading::Right}, {1, -1, 1, Heading::Right}, {-1, 1, 3, Heading::Left},
                        {-1, 1, 2, Heading::Left},  {1, 1, 0, Heading::Down},   {1, 1, 2, Heading::Down},
                        {-1, -1, 3, Heading::Up},   {-1, -1, 1, Heading::Up}};
    for (const Way& from : ways)
        for (const Way& to : ways) {
            Walker w;
            w.face(from.facing);
            w.see();
            w.ask(from.x, from.y);
            w.go(from.x, from.y);
            w.want(0, 0);
            check(w.stand() == from.h, HEAD, "standing");
            w.want(to.x, to.y);
            w.face(to.facing);
            const Heading turned = w.see();
            check(turned == (from.facing == to.facing ? from.h : to.h), HEAD, "the turn shows the new way already");
            check(w.see() == turned, HEAD, "and goes on doing so");
            w.ask(to.x, to.y);
            check(w.go(to.x, to.y) == to.h, HEAD, "as does the walk");
        }
    auto turned = [](int x, int y, int facing, int frame) {
        Walker w;
        w.go(1, -1);
        w.stand();
        w.want(x, y);
        w.face(facing);
        w.c().frame += frame;
        return w.see();
    };
    check(turned(1, 1, 2, 0) == Heading::Down, HEAD, "a turn asked for");
    check(turned(0, 0, 2, 0) == Heading::None, HEAD, "one the stick didn't ask for");
    check(turned(0, 1, 2, 0) == Heading::None, HEAD, "to a diagonal");
    check(turned(1, 1, 3, 0) == Heading::None, HEAD, "to another way than it asks for");
    check(turned(1, 1, 2, 13) == Heading::None, HEAD, "along with an action");
    Walker w;
    w.want(1, 1);
    w.face(2);
    check(w.see() == Heading::Down, HEAD, "from no heading");
    w.want(0, 0);
    check(w.stand() == Heading::Down, HEAD, "let go before the first step");
    check(w.go(0, 2) == Heading::None, HEAD, "and then the game walks him");
}

void headingBefore() {
    Walker w;
    auto before = [&] { return w.g.update(w.s, DT)[0].headingBefore; };
    w.go(1, -1);
    check(before() == Heading::None, HEAD, "none before the first");
    w.go(1, 1);
    check(before() == Heading::Right, HEAD, "the one before");
    w.go(1, 1);
    check(before() == Heading::Right, HEAD, "still, while pictures may be loading");
    for (int k = 0; k < 5; ++k) w.go(1, 1);
    check(before() == Heading::None, HEAD, "but not for good");
    w.go(2, 0);
    check(before() == Heading::Down, HEAD, "also of none");
}

void headingEnds() {
    auto walked = [] {
        Walker w;
        w.go(1, 1);
        return w;
    };
    Walker w = walked();
    w.face(2);
    check(w.see() == Heading::None && w.see() == Heading::None, HEAD, "turned while standing, to the mirror image");
    w = walked();
    w.face(1);
    check(w.see() == Heading::None, HEAD, "turned while standing, away");
    w = walked();
    w.face(3);
    check(w.go(1, 1) == Heading::Down, HEAD, "but not by a turn while he walks straight");
    check(w.stand() == Heading::Down, HEAD, "nor afterwards");
    w = walked();
    check(w.go(9, 9) == Heading::None, HEAD, "a jump");
    w = walked();
    w.g.reset();
    check(w.see() == Heading::None, HEAD, "the view returns, quick load");
    w = walked();
    w.c().frame = 0xFFFF;
    check(w.see() == Heading::None, HEAD, "gone");
    w.c().frame = 0;
    ++w.c().wx, ++w.c().wy;
    check(w.see() == Heading::None, HEAD, "appearing");
    w = walked();
    w.c().baseFrame = 120;
    check(w.see() == Heading::None, HEAD, "somebody else's looks");
    w = walked();
    w.s.chars.push_back(man(40, 40));
    check(w.see() == Heading::None, HEAD, "another number of characters");

    w = Walker();
    w.s.chars.push_back(man(100, 100));
    w.see();
    w.go(1, 1);
    w.c().parent = 1;
    check(w.see() == Heading::None, HEAD, "getting on a mount");
    ++w.s.chars[1].wx, ++w.s.chars[1].wy;
    check(w.go(1, 1) == Heading::None, HEAD, "a rider doesn't walk");
    check(w.g.update(w.s, DT)[1].heading == Heading::Down, HEAD, "its mount does");
    w.c().parent = -1;
    check(w.go(1, 1) == Heading::None, HEAD, "getting off");
    check(w.go(1, 1) == Heading::Down, HEAD, "on foot again");
}

void headingReported() {
    Walker w;
    w.c().wx += 1, w.c().wy -= 1, w.c().frame = 1, ++w.s.serial;
    w.g.update(w.s, DT);
    check(w.g.changed().size() == 1 && w.g.changed()[0].heading == Heading::Right, HEAD, "reported with the change");
    w.c().wx -= 1, w.c().wy -= 1, ++w.s.serial;
    w.g.update(w.s, DT);
    check(w.g.changed().size() == 1 && w.g.changed()[0].heading == Heading::Up, HEAD, "and with a step");
    w.c().wx -= 2, ++w.s.serial;
    w.g.update(w.s, DT);
    check(w.g.changed().size() == 1 && w.g.changed()[0].heading == Heading::None, HEAD, "none");
}

// Robin as the machine moves him straight: whole units, the rest carried on.
struct Stepper {
    Glide even, plain;  // the second isn't told the rest
    ViewSnapshot s = snap({man(200, 200), man(200, 200, 12, 0)});
    double acc = 0;
    int x = 0, y = 0;  // the way he walks
    CharPose last{}, before{};
    double most = 0, fastest = 0;  // away from the plain glide; on either axis in a frame
    bool sameCells = true, together = true, apart = true;

    Stepper() {
        s.chars[0].baseFrame = s.chars[0].anchorFrame = 0;
        see();
    }
    ViewSnapshot::Ch& c() { return s.chars[0]; }
    void see(int frames = 13) {
        ++s.serial;
        s.chars[1].wx = c().wx;
        s.chars[1].wy = c().wy;
        before = last;
        for (int f = 0; f < frames; ++f) {
            ViewSnapshot without = s;
            without.chars[0].restX = without.chars[0].restY = 0;
            const auto& all = even.update(s, 0.22 / 13);
            CharPose p = all[0];
            const CharPose q = plain.update(without, 0.22 / 13)[0];
            together &= near(p.restX, all[1].restX) && near(p.restY, all[1].restY) && p.x == all[1].x && p.y == all[1].y;
            apart &= p.x == q.x && p.y == q.y && q.restX == 0 && q.restY == 0;
            p.x += p.restX, p.y += p.restY;  // where he is drawn
            most = std::max({most, std::fabs(p.x - q.x), std::fabs(p.y - q.y)});
            sameCells &= p.cellX == q.cellX && p.cellY == q.cellY;
            if (s.serial > 2) fastest = std::max({fastest, std::fabs(p.x - last.x), std::fabs(p.y - last.y)});
            last = p;
        }
    }
    void walk(int toX, int toY) {
        if (toX != x || toY != y) acc = 0;
        x = toX, y = toY;
    }
    // A step straight on, one the game may refuse on an axis.
    void step(double size, bool freeX = true, bool freeY = true) {
        acc += size;
        const int n = int(acc);
        acc -= n;
        c().askX = c().wantX = x, c().askY = c().wantY = y;
        c().restX = x * acc, c().restY = y * acc;
        if (freeX) c().wx += x * n;
        if (freeY) c().wy += y * n;
        c().frame = c().frame == 1 ? 2 : 1;
        see();
    }
    // Any other move, the stick let go.
    void move(int dx, int dy, int frame) {
        c().askX = c().askY = c().wantX = c().wantY = 0;
        c().restX = c().restY = 0;
        acc = 0;
        c().wx += dx, c().wy += dy;
        c().frame = frame;
        see();
    }
    double dx() const { return last.x - before.x; }
    double dy() const { return last.y - before.y; }
};

const char* const EVEN = "evenSteps";

void evenSteps() {
    const std::pair<int, int> ways[] = {{1, -1}, {-1, 1}, {1, 1}, {-1, -1}};
    for (const double size : {2 * 0.70710678, 2 * 0.55901699, 2 * 1.11803399})
        for (const auto& [x, y] : ways) {
            Stepper r;
            r.walk(x, y);
            bool even = true;
            for (int k = 0; k < 40; ++k) {
                r.step(size);
                even &= near(r.dx(), x * size) && near(r.dy(), y * size);
            }
            check(even, EVEN, "every step covers the same distance");
            check(r.fastest < size / 13 + 1e-6, EVEN, "at one speed");
            check(r.most > 0.5 && r.most < 1, EVEN, "less than a unit from the plain glide");
            check(r.sameCells, EVEN, "the cells are the plain glide's");
            check(r.apart, EVEN, "and so is the rest of the place, but for what he is owed");
            check(r.together, EVEN, "whoever he carries comes along");

            // Let go: one step on one axis, then he stands.
            r.move(2 * x, 0, 0);
            check(near(r.dx(), 2 * x) && near(r.dy(), 0), EVEN, "the last step");
            for (int k = 0; k < 4; ++k) {
                r.move(0, 0, 0);
                check(near(r.dx(), 0) && near(r.dy(), 0), EVEN, "standing still");
            }
            // Set off again every way, and turn while walking.
            for (const auto& [tx, ty] : ways) {
                r.walk(tx, ty);
                for (int k = 0; k < 7; ++k) r.step(size);
                check(near(r.dx(), tx * size) && near(r.dy(), ty * size), EVEN, "even again after a turn");
            }
            check(r.fastest < (size + 1) / 13 + 1e-6 && r.most < 1 && r.sameCells, EVEN, "no jump at a turn");
            r.move(0, 0, 0);
            r.move(0, 2, 1);
            check(near(r.last.x, r.c().wx) && near(r.last.y, r.c().wy), EVEN, "a walk of the game's: where it has him");
            check(r.fastest < 3.0 / 13 + 1e-6 || size > 2, EVEN, "eased there");
        }
}

void evenAtWalls() {
    const double size = 2 * 0.70710678;
    for (const bool onX : {true, false}) {
        Stepper r;
        r.walk(1, -1);
        for (int k = 0; k < 6; ++k) r.step(size);
        for (int k = 0; k < 20; ++k) {
            r.step(size, onX, !onX);
            check(near(onX ? r.dy() : r.dx(), 0), EVEN, "a blocked axis doesn't creep");
            check(near(onX ? r.dx() : r.dy(), onX ? size : -size), EVEN, "and the other is even");
        }
        Stepper letGo = r;
        letGo.move(onX ? 2 : 0, onX ? 0 : -2, 0);
        check(near(onX ? letGo.dy() : letGo.dx(), 0), EVEN, "nor when he stops sliding");
        letGo.move(0, 0, 0);
        check(near(letGo.dx(), 0) && near(letGo.dy(), 0), EVEN, "and stands");
        for (int k = 0; k < 10; ++k) {
            r.step(size, false, false);
            check(near(r.dx(), 0) && near(r.dy(), 0), EVEN, "stopped in a corner");
        }
        for (int k = 0; k < 3; ++k) r.step(size);
        check(near(r.dx(), size) && near(r.dy(), -size), EVEN, "past the wall");
        check(r.most < 1 && r.fastest < (size + 1) / 13 + 1e-6, EVEN, "no jump at a wall");
    }
}

void evenEnds() {
    auto exact = [](Stepper& r) { return r.last.x == r.c().wx && r.last.y == r.c().wy; };
    auto walked = [] {
        Stepper r;
        r.walk(1, 1);
        r.step(1.4);
        r.step(1.4);
        return r;
    };
    Stepper r = walked();
    check(!exact(r), EVEN, "a rest is shown");
    r.c().wx += 20;
    r.see(1);
    check(exact(r), EVEN, "a jump ends it");
    r = walked();
    r.even.reset();
    r.see(1);
    check(exact(r), EVEN, "the view returns, quick load");
    r = walked();
    r.even.setEnabled(false);
    r.see(1);
    check(exact(r), EVEN, "--no-smooth-motion");
    // Onto a mount and off again, without a jump.
    r = walked();
    r.s.chars[1].parent = -1;
    r.see();
    r.fastest = 0;
    r.c().parent = 1;
    r.see();
    check(near(r.last.x, r.c().wx) && r.fastest < 1.0 / 13 + 1e-6, EVEN, "eased onto a mount");
    r.c().parent = -1;
    r.see();
    check(near(r.last.x, r.c().wx) && near(r.last.y, r.c().wy) && r.fastest < 1.0 / 13 + 1e-6, EVEN, "and off it");
}

void disabled() {
    Glide g;
    g.update(snap({man(16, 16)}), DT);
    g.setEnabled(false);
    for (int wx = 20; wx <= 28; wx += 4) {
        const ViewSnapshot s = snap({man(wx, 16), man(wx + 1, 16, 12, 0)});
        check(same(g.update(s, DT), restPoses(s)), "disabled", "not restPoses");
    }
    g.setEnabled(true);
    const ViewSnapshot s = snap({man(30, 16), man(31, 16, 12, 0)});
    check(same(g.update(s, DT), restPoses(s)), "disabled", "slid from an old position when enabled again");
}

}  // namespace

int main() {
    steadyWalk();
    startsAtOnce();
    repeatedSnapshot();
    retarget();
    teleport();
    appears();
    countChange();
    emptySnapshot();
    stall();
    noTime();
    rider();
    riderCell();
    riderStraddle();
    riderLoop();
    mountDismount();
    clippedCorner();
    inStep();
    loadMidGlide();
    evenSpacing();
    earlyChange();
    straightTo();
    steps();
    stepAfterStep();
    stepAndChange();
    noSteps();
    riderSteps();
    riderFrames();
    frameBefore();
    reported();
    headings();
    lettingGo();
    alongWalls();
    settingOff();
    headingBefore();
    headingEnds();
    headingReported();
    evenSteps();
    evenAtWalls();
    evenEnds();
    disabled();
    if (fails) return 1;
    std::printf("glide: all passed\n");
    return 0;
}
