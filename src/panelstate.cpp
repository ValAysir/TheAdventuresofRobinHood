#include "panelstate.h"

#include <algorithm>
#include <cstdlib>

namespace rh {

namespace {
constexpr int ICON_COUNT = 0x2768, ICON_X = 0x276A, ICON_Y = 0x2792;
constexpr int ICON_STATE = 0x1AE9;    // the panel draws sprite 20 * state + icon
constexpr int ICON_TARGETED = 0x27BA, ARMED = 0x27CE;
constexpr int BAR_LEVEL = 0x57FA;     // as drawn, 0..25; a step per update towards what it measures
constexpr int BAR_MEASURES = 0x57F8;  // where that byte is, FFFF = nowhere yet
constexpr int COINS_X = 25, COINS_Y = 188;  // where action 82 writes them
constexpr int ROBIN_MONEY = 0x0FD1 + 32 * 3 + 13, MONEY_PER_COIN = 10;
constexpr int ROBIN_HEALTH = 0x0FD1 + 32 * 3 + 14;  // 0..255
// Below 50 the heart no longer makes him run. From full health two uses of it, 40 each, leave
// him healthy; a third soon after them, or some blows, don't.
constexpr int WEAK_BELOW = 50, HURT_BELOW = 150;
constexpr int CLEAR = 6;  // that far above a limit he is better; the game heals him by twos

PanelState::Health healthOf(int points) {
    return points < WEAK_BELOW ? PanelState::Weak : points < HURT_BELOW ? PanelState::Hurt : PanelState::Healthy;
}
}  // namespace

PanelState PanelWatch::read(const uint8_t* ds, const uint8_t* screen) {
    auto word = [&](int at) { return ds[at] | ds[at + 1] << 8; };
    PanelState s;
    const int n = std::min(word(ICON_COUNT), PanelState::ICONS);
    for (int i = 0; i < n; ++i) {
        s.icon[i] = std::min<uint8_t>(ds[ICON_STATE + i], PanelState::Pressed);
        s.x[i] = word(ICON_X + 2 * i);
        s.y[i] = word(ICON_Y + 2 * i);
        if (ds[ARMED] == 1 && s.icon[i] == PanelState::Pressed && ds[ICON_TARGETED + i] == 1) s.armed = i;
    }
    s.level = std::min<int>(ds[BAR_LEVEL], PanelState::LEVELS);
    if (s.level != level_) {
        // More than a step: it began again from nothing, or frames were left out while
        // loading. Then it moves the way it still has to go, if it has.
        const int measures = word(BAR_MEASURES);
        const int goal = measures == 0xFFFF ? s.level : ds[measures] * PanelState::LEVELS >> 8;
        const bool step = std::abs(s.level - level_) == 1;
        rising_ = step || goal == s.level ? s.level > level_ : goal > s.level;
        level_ = s.level;
    }
    s.rising = rising_;
    std::array<uint8_t, 3 * 4 * 8> written;
    for (int y = 0; y < 8; ++y) std::copy_n(screen + (COINS_Y + y) * 320 + COINS_X, 12, written.begin() + y * 12);
    if (coins_ < 0 || written != written_) {
        coins_ = ds[ROBIN_MONEY] / MONEY_PER_COIN;
        written_ = written;
    }
    s.coins = coins_;
    const int points = ds[ROBIN_HEALTH];
    // Worse at once; better once he is clear of the limit, or at once by a leap: a meal, or a save read.
    if (points_ < 0 || points - points_ > CLEAR) health_ = healthOf(points);
    else health_ = std::max(healthOf(points), std::min(health_, healthOf(std::max(0, points - CLEAR))));
    points_ = points;
    s.health = health_;
    return s;
}

}  // namespace rh
