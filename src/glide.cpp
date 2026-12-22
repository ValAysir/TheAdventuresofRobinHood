#include "glide.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numeric>

namespace rh {

using recomp::ViewSnapshot;

namespace {
constexpr double GLIDE_TIME = 11.0 / 50;  // one game update
constexpr double HEADING_KEPT = 1;        // seconds the heading before is told, while pictures may load
constexpr int CELL = 8;                   // units; a longer move is a jump, not a step

bool isMan(int frame) { return frame >= 0 && frame < 480; }  // else smoke, or not shown

int cellOf(double v) { return int(std::floor(v / CELL)); }

// The cell of a position between two places, kept to the cell it left and the
// one it is going to (pose.cellX/Y on entry): a diagonal can clip a third one,
// maybe behind a wall.
void cellOnTheWay(CharPose& pose, int fromCellX, int fromCellY) {
    const int x = cellOf(pose.x), y = cellOf(pose.y);
    if (x != fromCellX || y != fromCellY) return;
    pose.cellX = x;
    pose.cellY = y;
}

// Of a move on both axes: on screen, +x is down and right, +y down and left.
Heading headingOf(int dx, int dy) {
    if (!dx || !dy) return Heading::None;
    return dx > 0 ? (dy > 0 ? Heading::Down : Heading::Right) : (dy > 0 ? Heading::Left : Heading::Up);
}

// Is the way he faces (as Walk::facing) one of the two asked for?
bool facesAsked(int facing, int x, int y) {
    return facing == 0 ? x > 0 : facing == 1 ? y < 0 : facing == 2 ? y > 0 : x < 0;
}

// How many mounts are under each character: 0 on foot. A chain that never ends
// (bad data) counts as on foot, so everyone can be placed after their mount.
std::vector<int> rideDepths(const ViewSnapshot& s) {
    const int n = int(s.chars.size());
    std::vector<int> depths(size_t(n), 0);
    for (int i = 0; i < n; ++i) {
        int depth = 0, at = i;
        while (depth < n) {
            const int under = s.chars[size_t(at)].parent;
            if (under < 0 || under >= n) break;
            at = under;
            ++depth;
        }
        depths[size_t(i)] = depth < n ? depth : 0;
    }
    return depths;
}
}  // namespace

void Glide::noteFrames(const ViewSnapshot& s) {
    if (seen_.size() != s.chars.size()) seen_.assign(s.chars.size(), Seen());
    for (size_t i = 0; i < seen_.size(); ++i) {
        const int frame = s.chars[i].frame;
        const int base = s.chars[i].baseFrame;
        Seen& seen = seen_[i];
        // Hidden, or on another sheet: somebody else's looks from here on.
        if (frame == 0xFFFF || base != seen.base) seen = {-1, -1, base};
        if (isMan(frame) && frame != seen.frame) seen = {frame, seen.frame, base};
        poses_[i].before = seen.before;
    }
}

// From the last update's place to this one's, on foot. The stick splits each of
// Robin's steps in two equal ones (Machine::extraStep), so walking straight he
// always moves by the same amount on both axes. What it asked for matters only
// where a move on one axis can mean several things, and before the first step.
void Glide::walkOn(Walk& w, const ViewSnapshot::Ch& c, int facing) {
    const int dx = c.wx - w.wx, dy = c.wy - w.wy;
    w.lastStep = false;
    const bool standing = c.frame == c.anchorFrame;
    if (c.askX != w.askX || c.askY != w.askY) {
        // Let go in the middle of a walk, he still takes a step or two, no longer split.
        w.lastSteps = w.askX && w.askY && !c.askX && !c.askY ? 2 : 0;
        w.alongWall = false;
    }
    if (dx && std::abs(dx) == std::abs(dy)) {
        // Within a unit of a wall a step of 2 is blocked but the next, of 1, is
        // not. One such step in a slide doesn't count.
        if (!w.alongWall) w.heading = headingOf(dx, dy);
        w.alongWall = false;
    } else if (dx || dy) {
        const bool oneAxis = !dx || !dy;
        const bool downX = w.heading == Heading::Right || w.heading == Heading::Down;  // which way on each axis
        const bool downY = w.heading == Heading::Left || w.heading == Heading::Down;
        const bool sameWay = (!dx || (dx > 0) == downX) && (!dy || (dy > 0) == downY);
        if (facing != w.facing || !sameWay || (oneAxis && w.lastSteps == 0)) w.heading = Heading::None;
        w.lastStep = oneAxis && w.lastSteps > 0;
        if (w.lastStep) --w.lastSteps;
        // Facing neither way asked for, it is a late step of the walk before a turn.
        w.alongWall = oneAxis && c.askX && c.askY && facesAsked(facing, c.askX, c.askY);
    } else if (standing && facing != w.facing && facesAsked(facing, c.wantX, c.wantY)) {
        // Setting off, the game turns him first and moves him an update later.
        w.heading = headingOf(c.wantX, c.wantY);
    } else if (facing != w.facing || ((c.askX || c.askY) && w.heading != headingOf(c.askX, c.askY))) {
        w.heading = Heading::None;  // turned, or sent another way and blocked there
    }
    if (standing) w.lastSteps = 0;  // the last one shows the standing frame
}

void Glide::noteHeadings(const ViewSnapshot& s, const std::vector<int>& depths, double dt) {
    const bool all = walks_.size() != s.chars.size();
    const bool sameUpdate = !all && s.serial == walksSerial_;  // drawn again
    walksSerial_ = s.serial;
    walks_.resize(s.chars.size());
    for (size_t i = 0; !sameUpdate && i < walks_.size(); ++i) {
        const ViewSnapshot::Ch& c = s.chars[i];
        Walk& w = walks_[i];
        const int facing = (c.mirrored ? 2 : 0) + (c.anchorFrame != c.baseFrame ? 1 : 0);
        const int mount = depths[i] ? c.parent : -1;
        const bool visible = c.frame != 0xFFFF;
        // A rider is carried, it doesn't walk.
        if (all || mount >= 0 || mount != w.mount || visible != w.visible || c.baseFrame != w.base ||
            std::abs(c.wx - w.wx) > CELL || std::abs(c.wy - w.wy) > CELL) {
            w = Walk();
        } else {
            const Heading was = w.heading;
            walkOn(w, c, facing);
            if (w.heading != was) {
                w.before = was;
                w.age = 0;
            }
        }
        w.wx = c.wx;
        w.wy = c.wy;
        w.facing = facing;
        w.base = c.baseFrame;
        w.mount = mount;
        w.visible = visible;
        w.askX = c.askX;
        w.askY = c.askY;
    }
    for (size_t i = 0; i < walks_.size(); ++i) {
        poses_[i].heading = walks_[i].heading;
        poses_[i].headingBefore = walks_[i].before;
        if (dt > 0) walks_[i].age += dt;
        if (walks_[i].age >= HEADING_KEPT) walks_[i].before = Heading::None;
    }
}

const std::vector<CharPose>& Glide::update(const ViewSnapshot& s, double dt) {
    poses_ = restPoses(s);
    noteFrames(s);
    const std::vector<int> depths = rideDepths(s);
    noteHeadings(s, depths, dt);
    changed_.clear();
    if (!enabled_) {
        states_.clear();
        return poses_;
    }
    if (!(dt > 0)) dt = 0;
    const bool snapAll = states_.size() != s.chars.size();
    states_.resize(s.chars.size());

    // Mounts before their riders.
    std::vector<size_t> order(s.chars.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return depths[a] < depths[b]; });

    for (const size_t i : order) {
        const ViewSnapshot::Ch& c = s.chars[i];
        State& st = states_[i];
        CharPose& pose = poses_[i];  // starts where the game has it
        const CharPose shown = st.shown;
        const int mount = depths[i] ? c.parent : -1;
        const bool visible = c.frame != 0xFFFF;
        const bool moved = c.wx != st.wx || c.wy != st.wy || c.height != st.height;
        const bool snap =
            snapAll || visible != st.visible || std::abs(c.wx - st.wx) > CELL || std::abs(c.wy - st.wy) > CELL;

        // A new glide, or getting on a mount, starts from what is on screen.
        const bool boarding = !snap && mount >= 0 && mount != st.mount;
        const bool setOff = !snap && mount < 0 && (moved || st.mount >= 0);
        if (boarding || setOff) st.elapsed = 0;
        if (setOff) st.from = {shown.x, shown.y, shown.height};
        if (setOff || boarding || (!snap && moved)) {
            st.fromCellX = shown.cellX;
            st.fromCellY = shown.cellY;
        }
        if (snap) {
            st.fromCellX = pose.cellX;
            st.fromCellY = pose.cellY;
            st.elapsed = GLIDE_TIME;  // nothing left to travel
            st.lag = {};
        }
        st.elapsed = std::min(st.elapsed + dt, GLIDE_TIME);
        const double left = 1 - st.elapsed / GLIDE_TIME;  // exactly 0 on arrival

        if (mount >= 0) {
            // The mount's displayed position plus the game's offset.
            const ViewSnapshot::Ch& m = s.chars[size_t(mount)];
            const CharPose& under = poses_[size_t(mount)];
            const bool sharesCell = cellOf(c.wx) == cellOf(m.wx) && cellOf(c.wy) == cellOf(m.wy);
            pose.x = under.x + (c.wx - m.wx);
            pose.y = under.y + (c.wy - m.wy);
            pose.height = under.height + (c.height - m.height);
            // Getting on: close the remaining distance instead of jumping it.
            if (boarding) st.lag = {shown.x - pose.x, shown.y - pose.y, shown.height - pose.height};
            pose.x += st.lag.x * left;
            pose.y += st.lag.y * left;
            pose.height += st.lag.height * left;
            // In one cell in the game, the two sort and hide together. Otherwise
            // the rider goes by where it is itself.
            if (sharesCell) {
                pose.cellX = under.cellX;
                pose.cellY = under.cellY;
            } else {
                cellOnTheWay(pose, st.fromCellX, st.fromCellY);
            }
        } else if (!snap && left > 0) {
            pose.x += (st.from.x - pose.x) * left;
            pose.y += (st.from.y - pose.y) * left;
            pose.height += (st.from.height - pose.height) * left;
            cellOnTheWay(pose, st.fromCellX, st.fromCellY);
        }

        // Straight steps come in whole units, by turns shorter and longer: with the
        // rest he is owed they are even. An axis that didn't move was refused and
        // keeps what it had, as he does after his walk, until he moves again.
        const bool movedX = c.wx != st.wx, movedY = c.wy != st.wy;
        if (snap || mount >= 0 || st.mount >= 0) {
            st.rest = {};
        } else if (c.askX && c.askY) {
            if (movedX) st.rest.x = c.restX;
            if (movedY) st.rest.y = c.restY;
        } else if ((movedX || movedY) && !walks_[i].lastStep) {
            st.rest = {};
        }
        const Point aim = mount >= 0 ? states_[size_t(mount)].restShown : st.rest;
        if (boarding || setOff) st.restFrom = {st.restShown.x - aim.x, st.restShown.y - aim.y};
        if (snap) st.restFrom = {};
        st.restShown = {aim.x + st.restFrom.x * left, aim.y + st.restFrom.y * left};

        // The change of picture: whatever snaps, or turns to its mirror image,
        // shows the new one at once.
        if (snap || c.mirrored != st.mirrored || !isMan(c.frame)) {
            st.fromFrame = -1;
        } else if (c.frame != st.frame) {
            st.fromFrame = isMan(st.frame) ? st.frame : -1;
            st.changeElapsed = 0;
            if (st.fromFrame >= 0) changed_.push_back({i, st.fromFrame, c.frame, pose.heading});
        }
        if (st.fromFrame >= 0) {
            st.changeElapsed = std::min(st.changeElapsed + dt, GLIDE_TIME);
            if (st.changeElapsed < GLIDE_TIME) {
                pose.fromFrame = st.fromFrame;
                pose.progress = st.changeElapsed / GLIDE_TIME;
            } else {
                st.fromFrame = -1;
            }
        }

        // A step on foot that keeps the picture. A change still running goes on
        // beside it, for art packs that have no pictures for the step.
        const bool walked = mount < 0 && st.mount < 0 && (c.wx != st.wx || c.wy != st.wy);
        if (snap || c.mirrored != st.mirrored || !isMan(c.frame) || c.frame != st.frame || mount >= 0) {
            st.stepping = false;
        } else if (walked) {
            st.stepping = true;
            st.stepElapsed = 0;
            changed_.push_back({i, c.frame, c.frame, pose.heading});
        }
        if (st.stepping) {
            st.stepElapsed = std::min(st.stepElapsed + dt, GLIDE_TIME);
            pose.step = st.stepElapsed / GLIDE_TIME;
            st.stepping = st.stepElapsed < GLIDE_TIME;
        }

        st.shown = pose;
        st.wx = c.wx;
        st.wy = c.wy;
        st.height = c.height;
        st.visible = visible;
        st.frame = c.frame;
        st.mirrored = c.mirrored;
        st.mount = mount;
    }
    // Last, so that depth order and hiding go by the game's units.
    for (size_t i = 0; i < poses_.size(); ++i) {
        poses_[i].x += states_[i].restShown.x;
        poses_[i].y += states_[i].restShown.y;
    }
    return poses_;
}

}  // namespace rh
