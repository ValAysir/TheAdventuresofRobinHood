// Where each character is drawn on every frame. The game moves them once per
// update (11 ticks of 50 Hz); in between, the displayed position travels there
// in a straight line, and a change of frame is counted from 0 to 1 for the
// in-between pictures. Only drawing uses these. No SDL here.
#pragma once
#include <vector>

#include "scene.h"

namespace rh {

class Glide {
public:
    void setEnabled(bool on) { enabled_ = on; }
    void reset() { states_.clear(); seen_.clear(); }  // next update snaps

    // Once per drawn frame, dt seconds after the last. One pose per character,
    // valid until the next call.
    const std::vector<CharPose>& update(const recomp::ViewSnapshot& s, double dt);

    // The changes of frame that began with the last update(), without those
    // that show the new frame at once, and the moves without one (from == to).
    struct Change { size_t who; int from, to; };
    const std::vector<Change>& changed() const { return changed_; }

private:
    struct Point { double x = 0, y = 0, height = 0; };
    struct State {
        CharPose shown{};                // at the last update
        int wx = 0, wy = 0, height = 0;  // the game's position at the last update
        bool visible = false;
        int mount = -1;                  // what it rode at the last update
        double elapsed = 0;              // of the glide, or of settling onto a mount
        Point from;                      // on foot: where the glide started
        int fromCellX = 0, fromCellY = 0;
        Point lag;                       // riding: distance from the seat when it got on
        int frame = 0xFFFF;              // the game's picture at the last update
        bool mirrored = false;
        int fromFrame = -1;              // the one it is changing from, -1: none
        double changeElapsed = 0;
        bool stepping = false;           // moving on foot without a change of frame
        double stepElapsed = 0;
    };
    void noteFrames(const recomp::ViewSnapshot& s);

    std::vector<State> states_;
    struct Seen { int frame = -1, before = -1, base = -1; };
    std::vector<Seen> seen_;  // the last two character frames of each, gliding or not
    std::vector<CharPose> poses_;
    std::vector<Change> changed_;
    bool enabled_ = true;
};

}  // namespace rh
