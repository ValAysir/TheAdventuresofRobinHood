#include "mousehand.h"

#include <algorithm>
#include <cmath>

#include "scene.h"

namespace rh {

namespace {
constexpr int LAST_X = 304, LAST_Y = 184;  // 0080:3F39 keeps the hand's top left in 0..304 x 0..184
}

MouseSpot mouseSpot(const Widescreen::Layout& layout, double canvasX, double canvasY) {
    const int frameX = int(std::floor(canvasX / SX)), frameY = int(std::floor(canvasY / SY));
    MouseSpot s;
    s.gameX = std::clamp(layout.toOriginalX(frameX) - GamePointer::TIP_X, 0, LAST_X);
    s.gameY = std::clamp(frameY - GamePointer::TIP_Y, 0, LAST_Y);
    s.reached = frameX == layout.fromOriginalX(s.gameX + GamePointer::TIP_X) && frameY == s.gameY + GamePointer::TIP_Y;
    s.inPicture = canvasX >= 0 && canvasX < layout.width * SX && canvasY >= 0 && canvasY < 200 * SY;
    return s;
}

PointerChoice choosePointer(const PointerScene& s) {
    const PointerChoice arrow{true, PointerChoice::None}, none{false, PointerChoice::None};
    if (!s.focused || s.loading) return arrow;  // the mouse is on its way elsewhere; or there is but a word to see
    if (s.ourWindow || !s.gameHand) {
        if (s.padInUse) return none;
        return s.ourWindow && s.handArt && s.inPicture ? PointerChoice{false, PointerChoice::AtMouse} : arrow;
    }
    if (s.padInUse || !s.gameFollows) return {false, s.handArt ? PointerChoice::AtGame : PointerChoice::Game};
    if (s.handArt) return s.inPicture ? PointerChoice{false, PointerChoice::AtMouse} : arrow;
    return s.inPicture && s.reached ? PointerChoice{false, PointerChoice::Game} : arrow;
}

namespace {
constexpr uint16_t POINTER_X = 0x52C4, POINTER_Y = 0x52C6;  // where the game wants its pointer
}

bool MouseHand::send(recomp::Machine& m, const Widescreen::Layout& layout, double canvasX, double canvasY) {
    recomp::MouseState& mouse = m.mouse();
    // The game has had a frame for this one; what is sent now it can't have yet.
    beforeX_ = std::clamp(mouse.x, 0, LAST_X);
    beforeY_ = std::clamp(mouse.y, 0, LAST_Y);
    if (!inUse_) return false;
    const MouseSpot spot = mouseSpot(layout, canvasX, canvasY);
    const bool changed = spot.gameX != mouse.x || spot.gameY != mouse.y;
    mouse.x = spot.gameX;
    mouse.y = spot.gameY;
    // Again until it is there: before the game has asked for the mouse, it is told in vain.
    return changed || m.ds16(POINTER_X) != spot.gameX || m.ds16(POINTER_Y) != spot.gameY;
}

PointerChoice MouseHand::choose(const recomp::Machine& m, const Widescreen::Layout& layout, const GamePointer& pointer,
                                const Frame& f) {
    behind_ = m.ds16(POINTER_X) == beforeX_ && m.ds16(POINTER_Y) == beforeY_ ? 0 : behind_ + 1;
    away_ = pointer.shown ? 0 : std::min(away_ + 1, BLINK + 1);
    const int tipX = pointer.x + GamePointer::TIP_X, frameX = layout.fromOriginalX(tipX);
    PointerScene s;
    s.focused = f.focused;
    s.ourWindow = f.ourWindow;
    s.padInUse = f.padInUse;
    s.handArt = f.handArt;
    s.gameHand = away_ <= BLINK && frameX >= 0 && !(f.padView && tipX < 64);
    s.gameFollows = inUse_ && (behind_ <= PATIENCE || !m.takesMouse());
    if (inUse_) {
        const MouseSpot spot = mouseSpot(layout, f.canvasX, f.canvasY);
        s.inPicture = f.inWindow && spot.inPicture;
        s.reached = spot.reached && m.takesMouse();
    } else {
        s.inPicture = !f.ourWindow;  // nobody knows where it is
    }
    const PointerChoice c = choosePointer(s);
    if (pointer.shown) green_ = pointer.green;
    if (c.hand == PointerChoice::AtGame) {
        tipX_ = frameX * SX;
        tipY_ = (pointer.y + GamePointer::TIP_Y) * SY;
    } else if (c.hand == PointerChoice::AtMouse) {
        tipX_ = int(f.canvasX);
        tipY_ = int(f.canvasY);
    }
    return c;
}

}  // namespace rh
