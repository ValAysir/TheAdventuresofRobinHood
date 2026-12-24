// What the original's panel shows, read from the game's memory: the icons, how
// much of a hero Robin is, his coins, and his health for his portrait. The addresses are those of 0080:2817
// (icons), 57FF (bar) and the rules' actions 82 and 89 (docs/CONTROLS.md, "Panel").
#pragma once
#include <array>
#include <cstdint>

namespace rh {

struct PanelState {
    static constexpr int ICONS = 19, PORTRAIT = 18;  // 0-13 actions and things, 14-17 the arrows
    static constexpr int LEVELS = 25;
    enum Icon : uint8_t { Hidden, Recovering, Ready, Pressed };
    uint8_t icon[ICONS] = {};
    int x[ICONS] = {}, y[ICONS] = {};  // of its 16x16 click area
    int armed = -1;      // the icon that waits for a target; it is Pressed too
    int level = 0;       // of the bar, 0..LEVELS
    bool rising = true;  // when it last moved
    int coins = 0;  // as the panel shows them
    enum Health : uint8_t { Healthy, Hurt, Weak };
    Health health = Healthy;  // the look of his portrait
};

class PanelWatch {
public:
    // Once per frame, whatever is shown: which way the bar last moved is only seen
    // while it moves (the game keeps that nowhere but in its colour on the screen).
    // screen: the game's 320x200, without its pointer. The game counts his coins anew
    // only now and then; when what it wrote there changes, so do ours.
    PanelState read(const uint8_t* ds, const uint8_t* screen);
    void reset() { *this = PanelWatch(); }  // another machine

private:
    int level_ = 0;
    bool rising_ = true;
    int coins_ = -1;
    std::array<uint8_t, 3 * 4 * 8> written_{};  // the number's three letters
    int points_ = -1;  // his health when last seen
    PanelState::Health health_ = PanelState::Healthy;
};

}  // namespace rh
