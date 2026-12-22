// Unit tests for the controller HUD (src/hud.h).
#include <cstdio>
#include <vector>

#include "hud.h"

using namespace rh;

static int failures = 0;
#define CHECK(expr)                                                                       \
    do {                                                                                  \
        if (!(expr)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
            ++failures;                                                                   \
        }                                                                                 \
    } while (0)

namespace {
constexpr int W = 426, H = 200;
constexpr uint8_t BG = 200, SPRITE = 7;

Palette testPalette() {
    Palette p;
    for (int i = 0; i < 256; ++i) { p.rgb[i * 3] = uint8_t(i); p.rgb[i * 3 + 1] = uint8_t(i / 2); p.rgb[i * 3 + 2] = 0; }
    p.rgb[SPRITE * 3] = 10; p.rgb[SPRITE * 3 + 1] = 200; p.rgb[SPRITE * 3 + 2] = 200;  // cyan, unlike any glyph
    p.rgb[250 * 3] = 255; p.rgb[250 * 3 + 1] = 230; p.rgb[250 * 3 + 2] = 40;            // yellow
    p.rgb[251 * 3] = 40; p.rgb[251 * 3 + 1] = 200; p.rgb[251 * 3 + 2] = 60;             // green
    p.rgb[252 * 3] = 220; p.rgb[252 * 3 + 1] = 40; p.rgb[252 * 3 + 2] = 40;             // red
    p.rgb[253 * 3] = 40; p.rgb[253 * 3 + 1] = 90; p.rgb[253 * 3 + 2] = 230;             // blue
    return p;
}

int countIn(const std::vector<uint8_t>& f, int x0, int y0, int w, int h, uint8_t c) {
    int n = 0;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) n += f[size_t(y * W + x)] == c;
    return n;
}
}  // namespace

static void test_only_available_icons_are_drawn() {
    std::vector<uint8_t> sprite(256, SPRITE), frame(size_t(W) * H, BG);
    HudInput in;
    in.layer = BASE;
    for (int i = 0; i < 20; ++i) { in.iconState[i] = 0; in.iconSprite[i] = sprite.data(); }
    in.iconState[0] = 2;  // bow (Y)
    in.iconState[4] = 2;  // lips (A)
    drawHud(frame.data(), W, testPalette(), in);
    int x, y;
    hudIconPos(Face::Y, x, y);
    CHECK(countIn(frame, x, y, 16, 16, SPRITE) > 100);
    hudIconPos(Face::A, x, y);
    CHECK(countIn(frame, x, y, 16, 16, SPRITE) > 100);
    hudIconPos(Face::X, x, y);  // sword hidden: nothing drawn there, not even a backing
    CHECK(countIn(frame, x - 2, y - 2, 20, 20, BG) == 400);
    hudIconPos(Face::B, x, y);  // heart hidden
    CHECK(countIn(frame, x - 2, y - 2, 20, 20, BG) == 400);
}

static void test_glyphs_use_button_colours() {
    std::vector<uint8_t> sprite(256, SPRITE), frame(size_t(W) * H, BG);
    HudInput in;
    in.layer = BASE;
    for (int i = 0; i < 20; ++i) { in.iconState[i] = 2; in.iconSprite[i] = sprite.data(); }
    drawHud(frame.data(), W, testPalette(), in);
    int x, y;
    hudIconPos(Face::Y, x, y);
    CHECK(countIn(frame, x - 4, y - 4, 26, 26, 250) > 5);  // yellow disc by Y
    hudIconPos(Face::A, x, y);
    CHECK(countIn(frame, x - 4, y - 4, 26, 26, 251) > 5);  // green disc by A
}

static void test_energy_bar_fills_by_fraction() {
    std::vector<uint8_t> frame(size_t(W) * H, BG);
    HudInput in;
    in.layer = BASE;
    for (int i = 0; i < 20; ++i) in.iconState[i] = 0;
    in.energy = 0.5f;
    drawHud(frame.data(), W, testPalette(), in);
    int x, y, w, h;
    hudBarRect(W, x, y, w, h);
    CHECK(x > W / 2);  // the portrait, bar and money sit bottom right in widescreen
    CHECK(countIn(frame, x, y, w / 2, h, 252) == (w / 2) * h);          // left half red
    CHECK(countIn(frame, x + w / 2 + 1, y, w / 2 - 1, h, 252) == 0);   // right half empty
}

static void test_mushroom_layer_shows_only_a() {
    std::vector<uint8_t> sprite(256, SPRITE), frame(size_t(W) * H, BG);
    HudInput in;
    in.layer = BOTH;
    for (int i = 0; i < 20; ++i) { in.iconState[i] = 2; in.iconSprite[i] = sprite.data(); }
    drawHud(frame.data(), W, testPalette(), in);
    int x, y;
    hudIconPos(Face::A, x, y);
    CHECK(countIn(frame, x, y, 16, 16, SPRITE) > 100);
    hudIconPos(Face::Y, x, y);
    CHECK(countIn(frame, x - 2, y - 2, 20, 20, BG) == 400);
}

int main() {
    test_only_available_icons_are_drawn();
    test_glyphs_use_button_colours();
    test_energy_bar_fills_by_fraction();
    test_mushroom_layer_shows_only_a();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("hud: all tests passed");
    return 0;
}
