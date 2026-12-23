#include "gamepointer.h"

#include <algorithm>

namespace rh {

namespace {
// Data-segment addresses.
constexpr int DRAWN = 0x52C0, BUSY = 0x52C1;  // it is on the screen; it is being drawn or taken away
constexpr int SHAPE = 0x52C2;                 // 0 or 1: sprite 80 or 81
constexpr int BENEATH = 0x52C8;               // the 16x16 pixels under it
constexpr int AT_X = 0x53C8, AT_Y = 0x53CA;   // where it was last drawn
constexpr int SPRITES = 80, SIZE = 16, W = 320, H = 200;
}  // namespace

void PointerLifter::reset() {
    lifted_.clear();
    stains_.clear();
    std::fill(stain_.begin(), stain_.end(), uint8_t(0));
}

GamePointer PointerLifter::lift(const uint8_t* ds, const uint8_t* icons, uint8_t* screen) {
    lifted_.clear();
    GamePointer p;
    auto word = [&](int at) { return ds[at] | ds[at + 1] << 8; };
    p.x = word(AT_X);
    p.y = word(AT_Y);
    if (icons && (ds[DRAWN] || ds[BUSY]) && p.x <= W - SIZE && p.y <= H - SIZE) {
        // The shape changes just before the pointer is drawn anew: go by what is there.
        auto seen = [&](int shape) {
            const uint8_t* const sprite = icons + (SPRITES + shape) * SIZE * SIZE;
            int n = 0;
            for (int k = 0; k < SIZE * SIZE; ++k)
                n += sprite[k] && screen[(p.y + k / SIZE) * W + p.x + k % SIZE] == sprite[k];
            return n;
        };
        int shape = word(SHAPE) == 1 ? 1 : 0;
        const int asked = seen(shape), other = seen(1 - shape);
        if (other > asked) shape = 1 - shape;
        p.shown = std::max(asked, other) > 0;
        p.green = shape == 1;
        const uint8_t* const sprite = icons + (SPRITES + shape) * SIZE * SIZE;
        for (int k = 0; k < SIZE * SIZE; ++k) {
            const int at = (p.y + k / SIZE) * W + p.x + k % SIZE;
            if (!sprite[k] || screen[at] != sprite[k]) continue;  // half drawn, or something over it
            uint8_t beneath = ds[BENEATH + k];
            if (beneath == 0) {  // once it is gone, this pixel stays
                if (!stain_[size_t(at)]) stains_.push_back(at);
                stain_[size_t(at)] = sprite[k];
            } else if (beneath == stain_[size_t(at)]) {
                beneath = 0;
            }
            lifted_.push_back({at, sprite[k]});
            screen[at] = beneath;
        }
    }
    if (stains_.empty()) return p;
    const size_t under = lifted_.size();
    size_t gone = 0;
    for (const int at : stains_) {
        uint8_t& colour = stain_[size_t(at)];
        if (screen[at] == 0) continue;  // under the pointer now
        if (screen[at] == colour) {
            lifted_.push_back({at, colour});
            screen[at] = 0;
        } else {
            colour = 0;  // the game has drawn there since
            ++gone;
        }
    }
    if (gone * 2 > stains_.size()) {  // another picture: the few that match do so by chance
        while (lifted_.size() > under) {
            screen[lifted_.back().at] = lifted_.back().colour;
            lifted_.pop_back();
        }
        for (const int at : stains_) stain_[size_t(at)] = 0;
        stains_.clear();
        // Forget at once: what is under the pointer now is noted again by the next lift.
    } else if (gone) {
        stains_.erase(std::remove_if(stains_.begin(), stains_.end(), [&](int at) { return !stain_[size_t(at)]; }),
                      stains_.end());
    }
    return p;
}

}  // namespace rh
