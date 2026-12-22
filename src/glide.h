// Where each character is drawn on every frame. The game moves them once per
// update (11 ticks of 50 Hz); in between, the displayed position travels there
// in a straight line. Only drawing uses these. No SDL here.
#pragma once
#include <vector>

#include "scene.h"

namespace rh {

class Glide {
public:
    void setEnabled(bool on) { enabled_ = on; }
    void reset() { states_.clear(); }  // next update snaps

    // Once per drawn frame, dt seconds after the last. One pose per character,
    // valid until the next call.
    const std::vector<CharPose>& update(const recomp::ViewSnapshot& s, double dt);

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
    };
    std::vector<State> states_;
    std::vector<CharPose> poses_;
    bool enabled_ = true;
};

}  // namespace rh
