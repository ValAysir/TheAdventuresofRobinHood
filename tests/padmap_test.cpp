// Unit tests for the controller's pure mapping helpers (src/padmap.h).
#include <cstdio>
#include <vector>

#include "padmap.h"

using namespace rh;

static int failures = 0;
#define CHECK(expr)                                                              \
    do {                                                                         \
        if (!(expr)) {                                                           \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static void test_layers_map_buttons_to_icons() {
    CHECK(iconFor(BASE, Face::Y) == 0);   // bow
    CHECK(iconFor(BASE, Face::X) == 1);   // sword
    CHECK(iconFor(BASE, Face::B) == 3);   // run (heart)
    CHECK(iconFor(BASE, Face::A) == 4);   // talk (lips)
    CHECK(iconFor(L2, Face::Y) == 8);     // lightning
    CHECK(iconFor(L2, Face::X) == 6);     // take (fist)
    CHECK(iconFor(L2, Face::B) == 13);    // crystal ball
    CHECK(iconFor(L2, Face::A) == 5);     // give (open hand)
    CHECK(iconFor(R2, Face::Y) == 12);    // feather
    CHECK(iconFor(R2, Face::X) == 10);    // horn
    CHECK(iconFor(R2, Face::B) == 9);     // ring
    CHECK(iconFor(R2, Face::A) == 7);     // hood
    CHECK(iconFor(BOTH, Face::A) == 11);  // mushroom
    CHECK(iconFor(BOTH, Face::Y) == -1);
    CHECK(iconFor(BOTH, Face::X) == -1);
    CHECK(iconFor(BOTH, Face::B) == -1);
}

static void test_triggers_choose_layer() {
    CHECK(layerFor(false, false) == BASE);
    CHECK(layerFor(true, false) == L2);
    CHECK(layerFor(false, true) == R2);
    CHECK(layerFor(true, true) == BOTH);
}

static void test_dpad_picks_target_in_direction() {
    // Screen coordinates, y down. Origin is Robin.
    const std::vector<Cand> c = {{1, 10, 0}, {2, 30, 2}, {3, 0, -20}, {4, -15, 0}};
    CHECK(pickInDirection(0, 0, c, 1, 0, -1, false) == 1);  // nearest to the right
    CHECK(pickInDirection(0, 0, c, 1, 0, 1, true) == 2);    // again: next one that way
    CHECK(pickInDirection(0, 0, c, 1, 0, 2, true) == 1);    // wraps
    CHECK(pickInDirection(0, 0, c, 0, -1, -1, false) == 3); // up
    CHECK(pickInDirection(0, 0, c, 0, 1, 4, false) == 4);   // nothing below: keep current
    CHECK(pickInDirection(0, 0, c, -1, 0, 1, false) == 4);  // left
    CHECK(pickInDirection(0, 0, c, 1, 0, 3, true) == 1);    // current not in cone: nearest
}

static void test_same_direction_within_45_degrees() {
    CHECK(sameDirection(1, 0, 1, 0));
    CHECK(sameDirection(1, 0, 0.8f, -0.5f));   // about 32 degrees apart
    CHECK(!sameDirection(1, 0, 0.5f, -0.9f));  // about 61 degrees apart
    CHECK(!sameDirection(1, 0, -1, 0));
    CHECK(!sameDirection(0, 0, 1, 0));         // no previous direction
}

int main() {
    test_same_direction_within_45_degrees();
    test_dpad_picks_target_in_direction();
    test_layers_map_buttons_to_icons();
    test_triggers_choose_layer();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("padmap: all tests passed");
    return 0;
}
