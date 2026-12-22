// The HUD's inputs, read from the running game (kept apart from hud.cpp so
// the drawing can be unit-tested without a machine).
#include "hud.h"
#include "recomp/machine.h"

namespace rh {

namespace {
constexpr uint16_t ICON_STATE = 0x1AE9;
constexpr uint16_t IDEO_PTR = 0x2172;  // far pointer to the IDEOGRAM sprites (icons are 40+i, pressed 60+i)
constexpr int ICON_PORTRAIT = 18;
// The original panel's energy bar (0080 panel art): interior x 29..31,
// rows 28..127, filled from the bottom; colour 23 is empty, 25 the frame.
constexpr int BAR_COL = 30, BAR_TOP = 28, BAR_ROWS = 100;
constexpr uint8_t BAR_EMPTY = 23, BAR_FRAME = 25;
}  // namespace

HudInput hudInputFrom(const recomp::Machine& m, const uint8_t* screen, const uint8_t* art) {
    HudInput in;
    auto& mm = const_cast<recomp::Machine&>(m);
    const uint8_t* mem = mm.memory();
    const uint32_t ideo = uint32_t(m.ds16(IDEO_PTR + 2)) * 16 + m.ds16(IDEO_PTR);
    for (int i = 0; i < 20; ++i) {
        in.iconState[i] = m.ds8(uint16_t(ICON_STATE + i));
        const int sprite = (in.iconState[i] == 3 ? 60 : 40) + i;
        in.iconSprite[i] = ideo ? mem + ideo + sprite * 256 : nullptr;
    }
    if (in.iconState[ICON_PORTRAIT] >= 2) in.portrait = in.iconSprite[ICON_PORTRAIT];

    if (screen[(BAR_TOP + 20) * 320 + BAR_COL - 2] == BAR_FRAME && screen[(BAR_TOP + 20) * 320 + BAR_COL + 2] == BAR_FRAME) {
        int filled = 0;
        for (int r = 0; r < BAR_ROWS; ++r) filled += screen[(BAR_TOP + r) * 320 + BAR_COL] != BAR_EMPTY;
        in.energy = float(filled) / BAR_ROWS;
    }

    if (art) {
        // The bag is part of the panel art and the counter is drawn over it:
        // keep the corner, minus the foliage behind (the colours of a plain
        // stretch of the panel art).
        bool foliage[256] = {};
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 64; ++x) foliage[art[y * 320 + x]] = true;
        int shown = 0;
        for (int y = 0; y < HudInput::MONEY_H; ++y)
            for (int x = 0; x < HudInput::MONEY_W; ++x) {
                const int k = (HudInput::MONEY_Y + y) * 320 + HudInput::MONEY_X + x;
                const uint8_t c = foliage[screen[k]] ? 0 : screen[k];
                in.money[y * HudInput::MONEY_W + x] = c;
                shown += c != 0;
            }
        in.hasMoney = shown > 0;
    }
    return in;
}

}  // namespace rh
