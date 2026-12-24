// The save window: Save and Load tabs over the seven save rows (src/saves.h). Input
// arrives as abstract menu inputs (from pad, keyboard or mouse) and results come
// back as what to do. Drawn here in 8 bits; on parchment by uiwindows.h.
#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "assets.h"
#include "saves.h"

namespace rh {

using SlotList = std::array<SlotMeta, SLOT_COUNT>;

enum class MenuInput { Up, Down, Left, Right, Confirm, Back, TabPrev, TabNext };

struct MenuResult {
    enum Kind { None, Save, Load, Close } kind = None;
    int slot = -1;
};

// What of the window, however it is drawn, a click is on.
struct MenuSpot {
    enum Kind { Nothing, Outside, SaveTab, LoadTab, Row, Confirm, Back } kind = Nothing;
    int slot = -1;  // of a row
};

// The answers of a question, by mouse.
enum class Answer { None, Yes, No };

class SaveMenu {
public:
    void open(bool saveTab);
    void close() { open_ = confirm_ = false; }
    bool isOpen() const { return open_; }
    bool saveTab() const { return saveTab_; }
    int selected() const { return sel_; }
    bool confirming() const { return confirm_; }

    MenuResult input(MenuInput in, const SlotList& slots);
    // A click on it. While it asks to overwrite, only Confirm and Back count: the question's Yes and
    // No. clicks: 2 for the second of a double click and so on, now: in milliseconds. Once one of them has
    // brought up the question or answered it, the rest do nothing for half a second.
    MenuResult press(const MenuSpot& spot, const SlotList& slots, int clicks = 1, uint32_t now = 0);
    // Where a point of the 8-bit window is, on a frame `width` wide, or of its question.
    MenuSpot spotAt(int x, int y, int width) const;
    MenuResult click(int x, int y, int width, const SlotList& slots) { return press(spotAt(x, y, width), slots); }
    // The slot is for this tab: Quicksave and Autosave can't be saved to by hand.
    static bool selectable(bool saveTab, int slot) { return slot >= (saveTab ? SLOT1 : 0) && slot < SLOT_COUNT; }
    // What Confirm would do something with.
    static bool usable(bool saveTab, int slot, const SlotMeta& m) {
        return selectable(saveTab, slot) && (saveTab || (m.used && !m.damaged));
    }
    // while confirming
    std::string question() const { return std::string("Overwrite ") + SaveStore::label(sel_) + "?"; }
    void draw(uint8_t* frame, int width, const Palette& pal, const SlotList& slots) const;

    // Where a row is drawn, for mouse hits and tests.
    static void rowRect(int width, int slot, int& x, int& y, int& w, int& h);

private:
    MenuResult choose(const SlotList& slots);
    MenuResult pressed(const MenuSpot& spot, const SlotList& slots);
    bool open_ = false, saveTab_ = true, confirm_ = false;
    static constexpr uint32_t DOUBLE_CLICK = 500;
    bool answered_ = false;    // these clicks have already brought the question up, or answered it,
    uint32_t answeredAt_ = 0;  // then
    int sel_ = SLOT1;
};

// A small centred box with a question and its answer keys.
void drawPrompt(uint8_t* frame, int width, const Palette& pal, const char* question);
// Which of its two answers a point is on.
Answer promptAt(int x, int y, int width, const char* question);

// A row's second line: the date in the game with `gap` spaces between its parts, or
// Empty or Damaged; and when it was saved, if it can be told.
std::string slotDetail(const SlotMeta& m, int gap = 2);
std::string slotWhen(const SlotMeta& m);

// 8x8 text (public-domain font8x8) onto an 8-bit frame of `width` x 200.
void drawText(uint8_t* frame, int width, int x, int y, const char* s, uint8_t colour);
int textWidth(const char* s);
// The palette entry nearest an RGB colour.
uint8_t nearestColour(const Palette& pal, int r, int g, int b);

}  // namespace rh
