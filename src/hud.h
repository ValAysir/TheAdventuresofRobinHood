// Controller HUD: replaces the original icon column while the pad is in use.
// A diamond of the current trigger layer's icons (Y top, X left, B right,
// A bottom), each labelled with its button, plus Robin's portrait with a
// horizontal energy bar under it and the money counter, bottom-left.
#pragma once
#include <cstdint>

#include "assets.h"
#include "padmap.h"

namespace rh {
namespace recomp { class Machine; }

struct HudInput {
    int layer = BASE;
    uint8_t iconState[20] = {};               // DS:1AE9: <2 hidden, 2 shown, 3 pressed
    const uint8_t* iconSprite[20] = {};       // 16x16, colour 0 transparent
    const uint8_t* portrait = nullptr;        // 16x16 or null
    float energy = -1;                        // 0..1, <0 = unknown (no bar)
    // The money bag and counter from the original panel (MONEY_W x MONEY_H,
    // colour 0 = transparent), when hasMoney.
    static constexpr int MONEY_X = 0, MONEY_Y = 184, MONEY_W = 44, MONEY_H = 16;
    bool hasMoney = false;
    uint8_t money[MONEY_W * MONEY_H] = {};
};

// Gather the HUD's inputs from the machine and the game's 320x200 screen;
// `art320` is the panel's background art (SCREEN.GFX), so whatever differs
// from it in the money corner is the bag and counter (src/hud_input.cpp).
HudInput hudInputFrom(const recomp::Machine& m, const uint8_t* screen320, const uint8_t* art320);
// Draw the HUD onto a frame of `width` x 200, bottom-left from x = ox.
// compact fits it in the original 64-pixel panel strip (4:3 mode).
void drawHud(uint8_t* frame, int width, const Palette& pal, const HudInput& in, int ox = 0, bool compact = false);

// Layout (wide, ox = 0), for callers and tests: top-left of a face button's
// icon, and the energy bar's interior.
void hudIconPos(Face f, int& x, int& y);
void hudBarRect(int width, int& x, int& y, int& w, int& h);

}  // namespace rh
