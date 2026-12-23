#include "uistatus.h"

#include <algorithm>

namespace rh {

namespace {

constexpr int W = 320, H = 200;
constexpr int PICTURE_UP = 0x2209;  // 1 while a picture takes the place of the view (0080:7CAA)
// 0080:7E4D works out each bar once, when the screen opens: an attribute as part of 70
// columns, at least one. 57A3 draws it, 4 rows of colour 2.
constexpr int TOPS[StatusScreen::BARS] = {72, 95, 118, 141, 164, 187};
constexpr int BAR_ROWS = 4, FILLING = 2;
constexpr int MOST = W - StatusScreen::LEFT;  // more money than the bar has room for goes on beyond its frame

bool ofBar(int x, int y) {
    if (x < StatusScreen::LEFT || x >= StatusScreen::LEFT + MOST) return false;
    return std::any_of(std::begin(TOPS), std::end(TOPS), [&](int top) { return y >= top && y < top + BAR_ROWS; });
}

}  // namespace

StatusScreen readStatus(const uint8_t* ds, const uint8_t* screen, const Picture& pause) {
    StatusScreen s;
    if (ds[PICTURE_UP] != 1 || pause.pixels.size() != size_t(W * H)) return s;
    for (int k = 0; k < W * H; ++k)
        if (screen[k] != pause.pixels[size_t(k)] && !(screen[k] == FILLING && ofBar(k % W, k / W))) return s;
    s.shown = true;
    for (int i = 0; i < StatusScreen::BARS; ++i) {
        StatusScreen::Bar& bar = s.bars[size_t(i)];
        for (int x = StatusScreen::LEFT; x < StatusScreen::LEFT + MOST; ++x) {
            const int at = TOPS[i] * W + x;
            if (screen[at] != FILLING || pause.pixels[size_t(at)] == FILLING) continue;
            if (bar.width == 0) bar.from = x;
            ++bar.width;
        }
    }
    return s;
}

void addStatus(UiList& list, int canvasW, const StatusScreen& status) {
    constexpr int CANVAS_H = 1200, SHEET_W = 1600, SX = 5, SY = 6;
    const int left = (canvasW - SHEET_W) / 2;
    list.push_back(uiFill({0, 0, canvasW, CANVAS_H}, {0, 0, 0}, 1));  // its edge is torn
    list.push_back(uiPicture("status", {left, 0, SHEET_W, CANVAS_H}));
    // Inside the frames, and the red line in the middle of the lower three.
    constexpr int FROM = 620, ROOM = 355, MIDDLE = 797, BAR_H = 36;
    for (int i = 0; i < StatusScreen::BARS; ++i) {
        const StatusScreen::Bar& bar = status.bars[size_t(i)];
        if (bar.width == 0) continue;
        const bool fromLeft = i < 3;
        const int w = std::min(bar.width * SX, fromLeft ? ROOM : FROM + ROOM - MIDDLE);
        const int x = fromLeft ? FROM : bar.from >= StatusScreen::MIDDLE ? MIDDLE : MIDDLE - w;
        list.push_back(uiPlate("status-bar", {left + x, TOPS[i] * SY - 6, w, BAR_H}));
    }
    if (status.chosen < 0) return;
    static const UiRect marks[] = {{590, 20, 140, 298}, {745, 20, 135, 298}, {893, 20, 125, 298}};
    UiRect mark = marks[status.chosen];
    mark.x += left;
    list.push_back(uiPlate("status-on", mark));
}

}  // namespace rh
