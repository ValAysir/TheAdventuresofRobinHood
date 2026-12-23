// The in-game date, read from the game's timekeeper (character #1: attribute
// 13 = season at DS:0FFE, attribute 14 = ticks left at DS:0FFF; see
// docs/CONTROLS.md, Calendar). The year is counted by the port.
#pragma once
#include <string>

namespace rh {

constexpr int SEASON_BYTE = 0x0FFE, COUNT_BYTE = 0x0FFF;

struct GameDate {
    int year = 1, season = -1, day = 0;  // season 0 Spring .. 3 Winter
    bool valid() const { return season >= 0 && season < 4 && day >= 1; }
};

GameDate gameDate(int year, int seasonByte, int countByte);
const char* seasonName(int season);
std::string formatDate(const GameDate& d, int gap = 2);  // spaces between its parts

}  // namespace rh
