// Saves asked for and not taken yet. The game's data is whole only at its main loop's
// safe point (Machine::setSafePoint), which it doesn't reach while it waits on the status
// screen, the map or a picture. This tells when the port must press a key to get it
// there, and how long quitting or loading waits for it. docs/CONTROLS.md, "Saving".
#pragma once
#include <vector>

namespace rh {

class PendingSaves {
public:
    static constexpr double PATIENCE = 2;  // seconds that quitting or loading waits, at most
    static constexpr int PRESS_EVERY = 30;  // frames of 1/60 s

    // leaveStatus: it was chosen on the status screen, which is left for it.
    void ask(int slot, bool leaveStatus = false);
    bool any() const { return !slots_.empty(); }
    // The status screen is being left: what is pressed there now is not for it.
    bool leaving() const { return leave_; }
    // At the safe point, or to give them up: the slots in the order asked for. None are left.
    std::vector<int> take();

    struct Step {
        bool press = false;  // Escape, down and up: it ends the game's wait
        bool end = false;    // quit or load now
    };
    // Once per frame. ending: the player quits, or loads or starts a game. inGame: there is
    // a safe point to come. now: seconds of any clock. pressEvery: PRESS_EVERY in frames.
    Step frame(bool ending, bool statusUp, bool inGame, double now, int pressEvery = PRESS_EVERY);

private:
    std::vector<int> slots_;
    bool leave_ = false;
    int frames_ = 0;         // since a key may be needed
    double endingSince_ = -1;
};

}  // namespace rh
