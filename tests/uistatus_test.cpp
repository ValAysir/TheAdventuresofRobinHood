// The status screen (src/uistatus.h): read off a made-up screen and placed on
// parchment, then in the real game against what its rules make the bars of.
// Usage: uistatus_test DATA_DIR
#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "assets.h"
#include "gamepointer.h"
#include "recomp/machine.h"
#include "uistatus.h"

using namespace rh;
using recomp::Machine;

namespace {

int fails = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what.c_str());
    ++fails;
}

constexpr int W = 320, H = 200, BARS = StatusScreen::BARS;
constexpr int TOPS[BARS] = {72, 95, 118, 141, 164, 187};
using Screen = std::vector<uint8_t>;

// As 0080:57A3 does it: n columns from the left, or n - 35 from the middle.
struct Bar { int from, width; };
Bar drawnBar(int i, int n) {
    if (i < 3) return {124, std::max(1, n)};
    return n >= 35 ? Bar{159, std::max(1, n - 35)} : Bar{159 - (35 - n), 35 - n};
}
void fill(Screen& s, int i, Bar b) {
    for (int y = TOPS[i]; y < TOPS[i] + 4; ++y) std::fill_n(s.begin() + y * W + b.from, b.width, uint8_t(2));
}

void madeUp() {
    Picture pause;
    pause.pixels.resize(W * H);
    for (int k = 0; k < W * H; ++k) pause.pixels[size_t(k)] = uint8_t(k % 7 == 0 ? 0 : 10 + k % 90);
    std::fill_n(pause.pixels.begin() + 118 * W + 240, 5, uint8_t(2));  // the picture may have that colour too
    std::vector<uint8_t> ds(0x10000);
    Screen screen(pause.pixels.begin(), pause.pixels.end());
    check(!readStatus(ds.data(), screen.data(), pause).shown, "no picture is up");
    ds[0x2209] = 1;
    StatusScreen s = readStatus(ds.data(), screen.data(), pause);
    check(s.shown && std::all_of(s.bars.begin(), s.bars.end(), [](const auto& b) { return b.width == 0; }),
          "up, without bars yet");
    check(!readStatus(ds.data(), screen.data(), Picture()).shown, "PAUSE.GFX is missing");
    for (const int n : {0, 1, 2, 34, 35, 36, 37, 69, 70}) {
        screen.assign(pause.pixels.begin(), pause.pixels.end());
        for (int i = 0; i < BARS; ++i) fill(screen, i, drawnBar(i, n));
        s = readStatus(ds.data(), screen.data(), pause);
        bool same = s.shown;
        for (int i = 0; i < BARS; ++i)
            same &= s.bars[size_t(i)].from == drawnBar(i, n).from && s.bars[size_t(i)].width == drawnBar(i, n).width;
        check(same, "bars of " + std::to_string(n));
    }
    for (const auto& [x, y] : {std::pair{0, 0}, {319, 199}, {130, 71}, {130, 76}, {123, 72}, {200, 100}}) {
        Screen other = screen;
        other[size_t(y * W + x)] = 2;
        check(!readStatus(ds.data(), other.data(), pause).shown,
              "something else is on it, at " + std::to_string(x) + ", " + std::to_string(y));
    }
    screen[size_t(TOPS[2] * W + 130)] = 3;
    check(!readStatus(ds.data(), screen.data(), pause).shown, "or in a bar");
}

void placed() {
    for (const int width : {320, 384, 426, 640}) {
        const std::string at = std::to_string(width) + ": ";
        const int canvasW = width * 5, left = (width - 320) / 2 * 5;
        for (const int n : {0, 1, 2, 34, 35, 36, 37, 69, 70, 89}) {
            StatusScreen s;
            s.shown = true;
            for (int i = 0; i < BARS; ++i) {
                const Bar b = drawnBar(i, i < 3 ? n : std::min(n, 70));
                s.bars[size_t(i)] = {b.from, b.width};
            }
            UiList list;
            addStatus(list, canvasW, s);
            check(list.size() == 2 + BARS && list[0].kind == UiItem::Fill && list[0].opacity == 1 &&
                  list[0].at.w == canvasW && list[0].at.h == 1200, at + "black behind it, everywhere");
            check(list[1].name == "status" && list[1].at.x == left && list[1].at.y == 0 && list[1].at.w == 1600 &&
                  list[1].at.h == 1200,
                  at + "the sheet where the game has its screen");
            for (int i = 0; i < BARS; ++i) {
                const UiItem& item = list[size_t(2 + i)];
                const std::string what = at + "bar " + std::to_string(i + 1) + " of " + std::to_string(n);
                const int x = item.at.x - left, end = x + item.at.w, top = 426 + 138 * i;
                check(item.name == "status-bar" && item.kind == UiItem::Plate && item.at.y == top && item.at.h == 36,
                      what + ": its row");
                check(x >= 620 && end <= 975, what + ": inside its frame");
                const Bar b = drawnBar(i, i < 3 ? n : std::min(n, 70));
                check(item.at.w == std::min(b.width * 5, 355), what + ": as long as the game's");
                if (i < 3) check(x == 620, what + ": from the left");
                else check(n >= 35 ? x == 797 : end == 797, what + ": from the middle, the right way");
                // No more than a pixel and a half of the game's away from it.
                if (n <= 70)
                    check(std::abs(x - b.from * 5) <= 7 && std::abs(end - (b.from + b.width) * 5) <= 7,
                          what + ": where the game has it");
            }
        }
        for (int k = 0; k < 3; ++k) {
            StatusScreen s;
            s.shown = true;
            s.chosen = k;
            UiList list;
            addStatus(list, canvasW, s);
            const UiRect mark = list.back().at;
            const StatusButton& b = STATUS_BUTTONS[k];
            check(list.size() == 3 && list.back().name == "status-on", at + "no bars yet, one button marked");
            check(std::abs(mark.x - left - b.x0 * 5) <= 10 && std::abs(mark.x + mark.w - left - b.x1 * 5) <= 10 &&
                      std::abs(mark.y - b.y0 * 6) <= 10 && std::abs(mark.y + mark.h - b.y1 * 6) <= 10,
                      at + "round what a click reaches");
        }
    }
    const int areas[3][4] = {{118, 4, 146, 52}, {149, 4, 176, 52}, {180, 4, 202, 52}};
    for (int k = 0; k < 3; ++k) {
        const StatusButton& b = STATUS_BUTTONS[k];
        check(b.x0 == areas[k][0] && b.y0 == areas[k][1] && b.x1 == areas[k][2] && b.y1 == areas[k][3],
              "the click areas are as ever");
    }
}

struct SimClock : recomp::Clock {
    uint64_t t = 1000000;
    uint64_t look = 5;  // what asking for the time takes
    uint64_t now() override { return t += look; }
    uint64_t frequency() override { return 1000000; }
    void sleep(uint32_t) override { t += 1060; }
};

// Robin's portrait over and over, with other values each time and the mouse everywhere.
void play(const char* data, unsigned seed, uint64_t look) {
    const DataDir dir(data);
    const Picture pause = loadPicture(dir, "PAUSE.GFX");
    SimClock clock;
    clock.look = look;
    recomp::MachineOptions options;
    options.sound = false;
    options.clock = &clock;
    PointerLifter lifter;
    std::mt19937 dice(seed);
    // Rule 17: the character and attribute of each bar, and what of it fills the 70 columns.
    struct Source { int who, attribute, whole; };
    static const Source sources[BARS] = {{3, 14, 255}, {3, 21, 40}, {3, 13, 200}, {3, 20, 255}, {3, 16, 255},
                                         {1, 20, 255}};
    static const int values[] = {0, 1, 3, 4, 126, 127, 128, 129, 131, 132, 200, 251, 254, 255};
    int frame = 0, freeAt = -1, screens = 0, seen = 0, wrong = 0, emptyNow = 0, emptyWorst = 0, late = 0, lateNow = 0,
        lateWorst = 0, false_ = 0, gaps = 0;
    // As it was before the screen, and as its bars appear: Robin's heart can change in between.
    int want[BARS] = {}, drawn[BARS] = {};
    bool known[BARS] = {};  // drawn is
    bool wasShown = false, openedUp = false;
    auto key = [](Machine& m, uint8_t code) { m.keyEvent(code, true); m.keyEvent(code, false); };
    auto address = [](const Source& s) { return uint16_t(0x0FD1 + 32 * s.who + s.attribute); };
    auto attribute = [&](const uint8_t* ds, const Source& s) { return ds[address(s)] * 70 / s.whole; };
    auto frontend = [&](Machine& m) {
        ++frame;
        const uint8_t* const ds = m.memory() + Machine::CODE_SEG * 16;
        const uint32_t icons = uint32_t(m.ds16(0x2174)) * 16 + m.ds16(0x2172);
        Screen screen(m.vram(), m.vram() + W * H);
        lifter.lift(ds, icons ? m.memory() + icons : nullptr, screen.data());
        const StatusScreen s = readStatus(ds, screen.data(), pause);
        // The buttons are there: how the port knows it for clicks and keys (original.cpp).
        int same = 0;
        const StatusButton& b = STATUS_BUTTONS[0];
        for (int y = b.y0; y < b.y1; ++y)
            for (int x = b.x0; x < b.x1; ++x) same += screen[size_t(y * W + x)] == pause.pixels[size_t(y * W + x)];
        const bool up = same * 10 >= (b.x1 - b.x0) * (b.y1 - b.y0) * 9;
        false_ += s.shown && !up;
        lateNow = up && !s.shown ? lateNow + 1 : 0;
        late += lateNow > 0;
        // Only until it is first shown, or in the dark.
        openedUp = up && (openedUp || s.shown);
        const Palette pal = m.palette();
        const bool dark = std::all_of(pal.rgb.begin(), pal.rgb.end(), [](uint8_t c) { return c == 0; });
        gaps += openedUp && !s.shown && !dark;
        lateWorst = std::max(lateWorst, lateNow);
        if (s.shown) {
            ++seen;
            bool good = true, empty = false;
            for (int i = 0; i < BARS; ++i) {
                const StatusScreen::Bar& bar = s.bars[size_t(i)];
                empty |= bar.width == 0;  // the game fades the screen in before it draws them
                if (bar.width == 0) continue;
                if (!known[i]) drawn[i] = attribute(ds, sources[i]);
                known[i] = true;
                const auto is = [&](Bar b2) { return bar.from == b2.from && bar.width == b2.width; };
                good &= is(drawnBar(i, want[i])) || is(drawnBar(i, drawn[i]));
            }
            emptyNow = empty ? emptyNow + 1 : 0;
            emptyWorst = std::max(emptyWorst, emptyNow);
            wrong += !good;
        }
        screens += s.shown && !wasShown;
        const bool opened = s.shown && !wasShown;
        wasShown = s.shown;
        static int shownFor = 0;
        shownFor = opened ? 0 : shownFor + 1;

        auto& mouse = m.mouse();
        if (freeAt < 0) {  // through the title and the opening scene
            const bool down = frame % 60 < 8;
            const bool pressed = down && !mouse.left, released = !down && mouse.left;
            mouse.x = 160, mouse.y = 100, mouse.left = down;
            m.mouseChanged(true, pressed, released, false, false);
            if (frame % 60 == 30 && m.viewSnapshot().serial > 0) key(m, 1);
            if (ds[0x1AE9 + 17] == 2 && frame > 600) freeAt = frame;
        } else {
            mouse.x = int(dice() % 320), mouse.y = int(dice() % 200);
            m.mouseChanged(true, false, false, false, false);
            if (s.shown && shownFor == 20) key(m, screens % 3 == 0 ? 0x3D : 1);  // the ear, or Escape
            if (!s.shown && !up && ds[0x2209] == 0 && frame % 40 == 0) {
                for (int i = 0; i < BARS; ++i) {
                    const int v = values[dice() % (sizeof values / sizeof *values)];
                    m.setByte(address(sources[i]), uint8_t(sources[i].whole < 100 ? v * sources[i].whole / 255 : v));
                }
                key(m, 0x19);  // P
            }
            if (!s.shown)  // the game reads them as it opens the screen
                for (int i = 0; i < BARS; ++i) want[i] = attribute(ds, sources[i]), known[i] = false;
        }
        if (screens >= 80 || (freeAt >= 0 ? frame > freeAt + 40000 : frame > 20000)) m.requestQuit();
    };
    Machine machine(dir, "uistatus_test_saves", 'E', frontend, options);
    machine.run();
    std::printf("%d screens in %d frames, %d of them with other bars than memory has; "
                "up but not whole for %d frames, %d at a stretch\n",
                screens, seen, wrong, late, lateWorst);
    check(screens >= 80 && seen > 1000, "the screen was opened often enough");
    check(emptyWorst <= 2, "and they are there at once");
    check(wrong == 0, "the bars are what the rules make of the attributes");
    check(false_ == 0, "never taken for up when it isn't");
    check(lateWorst <= 1, "there as soon as the buttons are, whatever the pointer does");
    check(gaps == 0, "and from then on until it is dark");
}

}  // namespace

int main(int argc, char** argv) {
    madeUp();
    placed();
    if (argc > 1) {
        play(argv[1], 5, 5);
        // The mouse is told of while a mirrored character is drawn, backwards: that once
        // turned the save of the pixels under the pointer round, over the pointer's shape.
        play(argv[1], 15, 11);
    }
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
