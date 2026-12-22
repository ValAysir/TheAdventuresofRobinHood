// Renders one character in each facing with and without sprite centring and
// prints where its feet land relative to its position (box centre = 7.5).
// Build: see tests/README or the command in docs/RECOMP.md.
#include <cstdio>
#include <vector>

#include "assets.h"
#include "widescreen.h"

using namespace rh;

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: sprite_centring_test DATA_DIR [base facingOffset]"); return 2; }
    DataDir dir(argv[1]);
    const int base = argc > 2 ? std::atoi(argv[2]) : 0, facing = argc > 3 ? std::atoi(argv[3]) : 40;
    std::vector<uint8_t> mem(0x40000, 0);
    const Bytes men = loadSheet(dir, "MEN.VGA", 0xF000), men2 = loadSheet(dir, "MEN2.VGA", 0xF000);
    std::copy(men.begin(), men.end(), mem.begin() + 0x10000);
    std::copy(men2.begin(), men2.end(), mem.begin() + 0x20000);
    recomp::ViewSnapshot s;
    std::fill(s.map.begin(), s.map.end(), 0xFF);  // empty map: only the sprite is drawn
    s.camX = s.camY = 10;
    s.men = 0x10000; s.men2 = 0x20000; s.cubes = 0x30000; s.ideo = 0x30000;
    s.chars.resize(1);
    int fails = 0;
    for (int centre = 0; centre < 2; ++centre) {
        std::printf("%s\n", centre ? "centred:" : "original:");
        for (int d = 0; d < 4; ++d) {
            auto& c = s.chars[0];
            c.wx = (s.camX + 3) * 8 + 4; c.wy = (s.camY + 3) * 8 + 4; c.height = 0;
            c.anchorFrame = base + ((d & 1) ? facing : 0);
            c.frame = c.anchorFrame;
            c.mirrored = (d & 2) != 0;
            const int W = 256, H = 176;
            std::vector<uint8_t> img(W * H, 0);
            renderWorld(img.data(), W, H, 0, 0, mem.data(), s, false, centre != 0);
            const int rx = c.wx - s.camX * 8, ry = c.wy - s.camY * 8;
            const int px = (60 + rx - ry) * 2, py = 20 + rx + ry;
            int bottom = -1, lo = 99, hi = -99;
            for (int y = py + 15; y >= py && bottom < 0; --y)
                for (int x = px - 8; x < px + 24; ++x) if (img[y * W + x]) { bottom = y; break; }
            for (int y = bottom - 2; y <= bottom; ++y)
                for (int x = px - 8; x < px + 24; ++x) if (img[y * W + x]) { lo = std::min(lo, x - px); hi = std::max(hi, x - px); }
            const double feet = (lo + hi) / 2.0;
            std::printf("  dir %d (%s): feet at %4.1f, %+.1f from his position\n", d, c.mirrored ? "mirrored" : "drawn   ",
                        feet, feet - 7.5);
            if (centre && (feet - 7.5 > 1.0 || feet - 7.5 < -1.0)) ++fails;
        }
    }
    std::printf(fails ? "FAIL: centred feet more than 1 px off\n" : "OK: centred feet within 1 px in every facing\n");
    return fails ? 1 : 0;
}
