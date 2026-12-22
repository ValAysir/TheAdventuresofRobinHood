// The save window: Save and Load tabs over the seven save rows (src/saves.h),
// drawn by the port onto the presented frame. Input arrives as abstract menu
// inputs (from pad, keyboard or mouse) and results come back as what to do.
#pragma once
#include <array>
#include <cstdint>

#include "assets.h"
#include "saves.h"

namespace rh {

using SlotList = std::array<SlotMeta, SLOT_COUNT>;

enum class MenuInput { Up, Down, Left, Right, Confirm, Back, TabPrev, TabNext };

struct MenuResult {
    enum Kind { None, Save, Load, Close } kind = None;
    int slot = -1;
};

class SaveMenu {
public:
    void open(bool saveTab);
    void close() { open_ = false; confirm_ = false; }
    bool isOpen() const { return open_; }
    bool saveTab() const { return saveTab_; }
    int selected() const { return sel_; }
    bool confirming() const { return confirm_; }

    MenuResult input(MenuInput in, const SlotList& slots);
    // A click in frame coordinates (frame `width` wide).
    MenuResult click(int x, int y, int width, const SlotList& slots);
    void draw(uint8_t* frame, int width, const Palette& pal, const SlotList& slots) const;

    // Where a row is drawn, for mouse hits and tests.
    static void rowRect(int width, int slot, int& x, int& y, int& w, int& h);

private:
    MenuResult choose(const SlotList& slots);
    bool open_ = false, saveTab_ = true, confirm_ = false;
    int sel_ = SLOT1;
};

// A small centred box with a question and its answer keys.
void drawPrompt(uint8_t* frame, int width, const Palette& pal, const char* question, const char* answers);

// 8x8 text (public-domain font8x8) onto an 8-bit frame of `width` x 200.
void drawText(uint8_t* frame, int width, int x, int y, const char* s, uint8_t colour);
int textWidth(const char* s);
// The palette entry nearest an RGB colour.
uint8_t nearestColour(const Palette& pal, int r, int g, int b);

}  // namespace rh
