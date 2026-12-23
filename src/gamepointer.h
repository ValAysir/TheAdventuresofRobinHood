// The game's own mouse pointer, read from its memory and lifted off its screen.
// 0080:5410 puts it there, keeping the 16x16 pixels beneath, and 53CC takes it
// away, before and after everything else the game draws. So what is beneath
// it can be told exactly, whatever that is (docs/CONTROLS.md, "Pointer").
#pragma once
#include <cstdint>
#include <vector>

namespace rh {

struct GamePointer {
    // A click counts for the pixel this far from its top left corner (0080:3F8A).
    static constexpr int TIP_X = 5, TIP_Y = 1;
    bool shown = false;
    int x = 0, y = 0;    // the top left of its sprite, on the 320x200 screen
    bool green = false;  // the other of its two shapes: pick a target, or a place on the map
};

struct ScreenPixel { int at; uint8_t colour; };  // at: y * width + x

class PointerLifter {
public:
    // Take the pointer off a copy of the game's 320x200 screen. ds: the game's data
    // segment; icons: its IDEOGRAM sprites, nullptr before they are loaded. Once per
    // frame, with every frame in turn: the game leaves the pointer behind on pixels of
    // colour 0 (it can't draw them back), and those are cleared here too.
    GamePointer lift(const uint8_t* ds, const uint8_t* icons, uint8_t* screen);
    // What the last lift took off: drawn back, the screen is as it was.
    const std::vector<ScreenPixel>& lifted() const { return lifted_; }
    void reset();  // another machine

private:
    std::vector<ScreenPixel> lifted_;
    std::vector<int> stains_;  // where it was left behind, or will be once it moves on
    std::vector<uint8_t> stain_ = std::vector<uint8_t>(320 * 200);  // its colour there, 0 = none
};

}  // namespace rh
