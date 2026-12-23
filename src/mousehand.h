// The mouse and the hand in the picture: which spot of the game's screen the mouse
// is at, where the hand is drawn for it, and when the system's arrow shows instead.
// No SDL here.
#pragma once
#include "widescreen.h"

namespace rh {

// The mouse at a point of the canvas (5 x 6 canvas pixels to one of the frame).
struct MouseSpot {
    int gameX, gameY;  // for the game: the top left of its hand, whose fingertip then is at the mouse
    bool reached;      // it is; if not, the game's is at the nearest pixel it can reach
    bool inPicture;    // the mouse is on the canvas, not beside it
};
// The game keeps its hand whole on the screen, and has nothing between the panel and
// its view or beyond that. A click there counts for the nearest place it has.
MouseSpot mouseSpot(const Widescreen::Layout& layout, double canvasX, double canvasY);

struct PointerScene {
    bool focused = true;      // our window has the keyboard
    bool loading = false;
    bool ourWindow = false;   // the save window or a question lies over the game's hand
    bool padInUse = false;    // it was used after the mouse
    bool gameHand = false;    // the game shows its pointer, and in a part of its screen that is seen
    bool handArt = false;     // we draw the hand ourselves
    bool gameFollows = true;  // the game's pointer goes where the mouse goes
    // Of the mouse, if it was used last (else true):
    bool inPicture = true;    // it is in our window and on the picture
    bool reached = true;      // the game's hand can be where it is
};
struct PointerChoice {
    bool arrow = true;  // the system's; then the game's hand is left out of its picture
    enum Hand {
        None,
        Game,     // the game's own, in its picture
        AtGame,   // ours, where the game has its own
        AtMouse,  // ours, at the mouse itself
    } hand = None;
};
// Always one of them, never two; none only while the pad is in use: then the mouse
// has only to move.
PointerChoice choosePointer(const PointerScene& s);

// The mouse on its way to the game, and the hand that shows for it, frame by frame.
// Each frame: send(), let the game go on, look at its screen, choose().
class MouseHand {
public:
    // The mouse was used last (true), or the pad or a test's script has the game's pointer.
    void setInUse(bool on) { inUse_ = on; }
    bool inUse() const { return inUse_; }
    void restarted() { *this = MouseHand(inUse_); }  // another machine; the mouse is where it was

    // Tell the game where the mouse is now, at a point of the canvas, also when only
    // the picture under it has changed. True if it has to be told: pass that on to
    // Machine::mouseChanged. Nothing while the mouse isn't in use.
    bool send(recomp::Machine& m, const Widescreen::Layout& layout, double canvasX, double canvasY);

    struct Frame {
        bool focused = true, ourWindow = false, padInUse = false, handArt = false;  // as in PointerScene
        bool padView = false;   // instead of the panel: the game's pointer is parked where that was
        bool inWindow = true;   // the mouse is
        double canvasX = 0, canvasY = 0;  // and there
    };
    PointerChoice choose(const recomp::Machine& m, const Widescreen::Layout& layout, const GamePointer& pointer,
                         const Frame& f);
    // Of the hand of ours that was chosen: its fingertip, canvas pixels, and its colour.
    int tipX() const { return tipX_; }
    int tipY() const { return tipY_; }
    bool green() const { return green_; }

private:
    // The game puts its pointer where the mouse is by the next frame. If it doesn't for a
    // fifth of a second, it is holding it, unless it hasn't asked for the mouse yet.
    static constexpr int PATIENCE = 12;
    // It takes its pointer away for a moment while it draws; that is no reason to change.
    static constexpr int BLINK = 3;
    explicit MouseHand(bool inUse) : inUse_(inUse) {}

    bool inUse_ = false;
    int beforeX_ = 160, beforeY_ = 100;           // where the game was told the mouse is, up to the last frame
    int behind_ = 0;                              // frames since the game went along
    int away_ = BLINK + 1;                        // frames without the game's pointer
    int tipX_ = 0, tipY_ = 0;
    bool green_ = false;

public:
    MouseHand() = default;
};

}  // namespace rh
