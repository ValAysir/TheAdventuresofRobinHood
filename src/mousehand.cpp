#include "mousehand.h"

#include <algorithm>
#include <cmath>

#include "scene.h"

namespace rh {

MouseSpot mouseSpot(const Widescreen::Layout& layout, double canvasX, double canvasY) {
    // 0080:3F39 keeps the hand's top left in 0..304 x 0..184.
    constexpr int LAST_X = 304, LAST_Y = 184;
    const int frameX = int(std::floor(canvasX / SX)), frameY = int(std::floor(canvasY / SY));
    MouseSpot s;
    s.gameX = std::clamp(layout.toOriginalX(frameX) - GamePointer::TIP_X, 0, LAST_X);
    s.gameY = std::clamp(frameY - GamePointer::TIP_Y, 0, LAST_Y);
    const int x = std::max(0, layout.fromOriginalX(s.gameX + GamePointer::TIP_X)) * SX;
    const int y = (s.gameY + GamePointer::TIP_Y) * SY;
    s.tipX = std::clamp(int(std::floor(canvasX)), x, x + SX - 1);
    s.tipY = std::clamp(int(std::floor(canvasY)), y, y + SY - 1);
    return s;
}

PointerChoice choosePointer(const PointerScene& s) {
    PointerChoice c;
    if (s.loading) {
        // Nothing but a word in the picture.
    } else if (s.ourWindow) {  // it lies over the game's hand
        if (s.padInUse) c.arrow = false;
        else if (s.handArt) c = {false, PointerChoice::Free};
    } else if (s.gameHand) {
        c.arrow = false;
        if (s.handArt) c.hand = s.padInUse || !s.gameFollows ? PointerChoice::AtGame : PointerChoice::AtMouse;
    } else {
        c.arrow = !s.padInUse;
    }
    if (!s.focused) c.arrow = true;  // the mouse is on its way elsewhere
    return c;
}

}  // namespace rh
