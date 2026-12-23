// The status screen (Robin's portrait: PAUSE.GFX with six bars on it), read off the
// game's screen, and on parchment as UI items. No SDL here.
#pragma once
#include <array>
#include <cstdint>

#include "assets.h"
#include "uilist.h"

namespace rh {

// Its buttons on the game's 320x200 screen: floppy, bin, ear. x1 and y1 are the first outside.
struct StatusButton { int x0, y0, x1, y1; };
constexpr StatusButton STATUS_BUTTONS[3] = {{118, 4, 146, 52}, {149, 4, 176, 52}, {180, 4, 202, 52}};

struct StatusScreen {
    // It is all there and nothing else is, but for the game's pointer.
    bool shown = false;
    // The fillings as the game drew them: first column on its screen, and how many; 0 = not yet.
    // Heart, strength and money from the left; cowardly or brave, pessimistic or optimistic,
    // villain or hero from the middle, one way or the other.
    static constexpr int BARS = 6, LEFT = 124, MIDDLE = 159;
    struct Bar { int from = 0, width = 0; };
    std::array<Bar, BARS> bars;
    int chosen = -1;  // the button the pad would use; -1: none marked
};

// ds: the game's data segment; screen: its screen without the pointer; pause: PAUSE.GFX.
StatusScreen readStatus(const uint8_t* ds, const uint8_t* screen, const Picture& pause);

// Needs UiGroup::Status. Covers the whole canvas.
void addStatus(UiList& list, int canvasW, const StatusScreen& status);

}  // namespace rh
