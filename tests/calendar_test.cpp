// Unit tests for the in-game date (src/calendar.h).
#include <cstdio>
#include <string>

#include "calendar.h"

using namespace rh;

static int failures = 0;
#define CHECK(expr)                                                                       \
    do {                                                                                  \
        if (!(expr)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
            ++failures;                                                                   \
        }                                                                                 \
    } while (0)

static void test_first_spring_starts_at_135() {
    const GameDate d = gameDate(1, 0, 135);
    CHECK(d.valid() && d.season == 0 && d.day == 1);
    CHECK(gameDate(1, 0, 110).day == 26);
}

static void test_later_seasons_use_their_lengths() {
    CHECK(gameDate(2, 0, 95).day == 1);   // later springs are 95
    CHECK(gameDate(1, 1, 70).day == 1);   // summer 70
    CHECK(gameDate(1, 3, 1).day == 60);   // last day of winter
    CHECK(gameDate(1, 2, 66).day == 30);  // autumn 95
}

static void test_count_above_length_clamps_to_day_one() {
    CHECK(gameDate(1, 2, 200).day == 1);
    CHECK(gameDate(1, 1, 0).day >= 1);
}

static void test_unknown_season_is_invalid() {
    CHECK(!gameDate(1, 7, 5).valid());
    CHECK(!gameDate(1, -1, 5).valid());
}

static void test_format() {
    GameDate d;
    d.year = 2;
    d.season = 2;
    d.day = 30;
    CHECK(formatDate(d) == "Year 2  Autumn  Day 30");
    CHECK(std::string(seasonName(3)) == "Winter");
}

int main() {
    test_first_spring_starts_at_135();
    test_later_seasons_use_their_lengths();
    test_count_above_length_clamps_to_day_one();
    test_unknown_season_is_invalid();
    test_format();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("calendar: all tests passed");
    return 0;
}
