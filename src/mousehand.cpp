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

}  // namespace rh
