#include "calendar.h"

#include <algorithm>

namespace rh {

namespace {
// Ticks per season (rules 189-192 set these when a season starts); a new
// game's first Spring starts at 135.
constexpr int kLength[4] = {95, 70, 95, 60};
constexpr int FIRST_SPRING = 135;
}  // namespace

GameDate gameDate(int year, int seasonByte, int countByte) {
    GameDate d;
    d.year = std::max(1, year);
    if (seasonByte < 0 || seasonByte > 3) return d;
    d.season = seasonByte;
    const int length = (seasonByte == 0 && d.year == 1) ? FIRST_SPRING : kLength[seasonByte];
    d.day = std::clamp(length - countByte + 1, 1, length);
    return d;
}

const char* seasonName(int season) {
    static const char* n[4] = {"Spring", "Summer", "Autumn", "Winter"};
    return season >= 0 && season < 4 ? n[season] : "";
}

std::string formatDate(const GameDate& d, int gap) {
    const std::string space(size_t(std::max(1, gap)), ' ');
    return "Year " + std::to_string(d.year) + space + seasonName(d.season) + space + "Day " + std::to_string(d.day);
}

}  // namespace rh
