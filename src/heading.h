// Walking straight across, up or down the screen, which the game's four facings
// (all diagonal) have no picture for: art packs can.
#pragma once

namespace rh {

// Where a character walks, on screen.
enum class Heading { None, Right, Left, Up, Down };

// The pictures of a character: the game's own frames, or a pack's for a heading.
// Side faces right; left is its mirror image.
enum class View { Own, Side, Up, Down };
constexpr int VIEWS = 4;

constexpr View viewOf(Heading h) {
    return h == Heading::None ? View::Own : h == Heading::Up ? View::Up : h == Heading::Down ? View::Down : View::Side;
}

// Its folder in characters/, "" for the game's own frames.
constexpr const char* viewName(View v) {
    return v == View::Side ? "side" : v == View::Up ? "up" : v == View::Down ? "down" : "";
}

}  // namespace rh
