// The mouse and the hand in the picture: which spot of the game's screen the mouse
// is at, where the hand is drawn for it, and when the system's arrow shows instead.
// No SDL here.
#pragma once
#include "widescreen.h"

namespace rh {

// The mouse at a point of the canvas (5 x 6 canvas pixels to one of the frame).
struct MouseSpot {
    int gameX, gameY;  // for the game: the top left of its hand, whose fingertip then is at the mouse
    int tipX, tipY;    // the fingertip, canvas pixels: in the very pixel a click counts for
};
// The game keeps its hand whole on the screen, and there is nothing to click between
// the panel and the view: there the fingertip stops at the nearest pixel it can reach.
MouseSpot mouseSpot(const Widescreen::Layout& layout, double canvasX, double canvasY);

struct PointerScene {
    bool focused = true;      // our window has the keyboard
    bool loading = false;
    bool ourWindow = false;   // the save window or a question, which take clicks at the mouse itself
    bool padInUse = false;    // it was used after the mouse
    bool gameHand = false;    // the game shows its pointer, and in a part of its screen that is seen
    bool handArt = false;     // we draw the hand ourselves
    bool gameFollows = true;  // the game's pointer goes where the mouse goes
};
struct PointerChoice {
    bool arrow = true;  // the system's
    enum Hand {
        None,     // none of ours; the game's own may be in its picture
        AtGame,   // ours, where the game has its own
        AtMouse,  // ours, at mouseSpot
        Free,     // ours, at the mouse itself
    } hand = None;
};
// There is always one to be seen, but while the pad is in use: then the mouse has
// only to move.
PointerChoice choosePointer(const PointerScene& s);

// Whether the game's pointer goes where the mouse was sent. It normally does by the next
// frame; if it doesn't for a while, the game holds it.
class PointerFollower {
public:
    // Once per frame. At: where the game has its pointer; sent: where the mouse was sent
    // before this frame.
    bool see(int atX, int atY, int sentX, int sentY) {
        behind_ = atX == sentX && atY == sentY ? 0 : behind_ + 1;
        return behind_ <= PATIENCE;
    }

private:
    static constexpr int PATIENCE = 12;  // a fifth of a second
    int behind_ = 0;
};

}  // namespace rh
