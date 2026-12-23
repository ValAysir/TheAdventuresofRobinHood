// The game's pointer and panel, read from its memory, and where the parchment
// ones are drawn: first with made-up memory, then with the real game playing on a
// simulated clock, where all that is read is compared with the game's own screen.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "gamepointer.h"
#include "mousehand.h"
#include "padmap.h"
#include "panelstate.h"
#include "recomp/machine.h"
#include "scene.h"
#include "uipanel.h"
#include "widescreen.h"

using namespace rh;
using recomp::Machine;

namespace {

int fails = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    if (++fails <= 20) std::printf("FAIL: %s\n", what.c_str());
}

using Bytes8 = std::vector<uint8_t>;
constexpr int W = 320, H = 200;

// The game's own way with its pointer: 0080:5410 and 53CC, blits and all.
struct FakeGame {
    Bytes8 ds = Bytes8(0x10000), icons = Bytes8(100 * 256), screen = Bytes8(W * H);
    void word(int at, int v) { ds[size_t(at)] = uint8_t(v); ds[size_t(at + 1)] = uint8_t(v >> 8); }
    const uint8_t* sprite() const { return icons.data() + (80 + ds[0x52C2]) * 256; }
    void blit(const uint8_t* from, int x, int y, int rows = 16) {
        for (int k = 0; k < rows * 16; ++k)
            if (from[k]) screen[size_t((y + k / 16) * W + x + k % 16)] = from[k];
    }
    void show(int x, int y, int rows = 16) {
        word(0x53C8, x);
        word(0x53CA, y);
        for (int k = 0; k < 256; ++k) ds[size_t(0x52C8 + k)] = screen[size_t((y + k / 16) * W + x + k % 16)];
        blit(sprite(), x, y, rows);
        ds[0x52C0] = rows == 16;
        ds[0x52C1] = rows != 16;
    }
    void hide() {
        blit(ds.data() + 0x52C8, ds[0x53C8] | ds[0x53C9] << 8, ds[0x53CA]);
        ds[0x52C0] = ds[0x52C1] = 0;
    }
};

void pointer() {
    std::mt19937 dice(7);
    FakeGame g;
    for (int k = 80 * 256; k < 82 * 256; ++k) g.icons[size_t(k)] = dice() % 2 ? uint8_t(160 + dice() % 60) : uint8_t(0);
    // A picture with black in it, and colours of the pointer's own.
    for (uint8_t& c : g.screen) c = dice() % 4 ? uint8_t(1 + dice() % 255) : uint8_t(0);
    Bytes8 clean = g.screen;
    PointerLifter lifter;
    auto lift = [&](bool whole, const std::string& what) {
        Bytes8 seen = g.screen;
        const GamePointer p = lifter.lift(g.ds.data(), g.icons.data(), seen.data());
        check(!whole || seen == clean, what + ": nothing of it is left");
        for (const ScreenPixel& px : lifter.lifted()) seen[size_t(px.at)] = px.colour;
        check(seen == g.screen, what + ": put back, it is as it was");
        return p;
    };
    check(!lift(true, "no pointer").shown && lifter.lifted().empty(), "no pointer: none is seen");
    for (int k = 0; k < 400; ++k) {
        if (k % 7 == 3) g.word(0x52C2, int(dice() % 2));
        const int x = k < 4 ? (k % 2) * 304 : int(dice() % 305), y = k < 4 ? k / 2 * 184 : int(dice() % 185);
        g.show(k % 3 ? x : g.ds[0x53C8], k % 3 ? y : g.ds[0x53CA]);  // often in the same place
        const GamePointer p = lift(true, "move " + std::to_string(k));
        check(p.shown && p.x == (g.ds[0x53C8] | g.ds[0x53C9] << 8) && p.y == g.ds[0x53CA] &&
              p.green == (g.ds[0x52C2] == 1), "the pointer's place and shape");
        // Something under it, drawn as the game does it: away with the pointer first.
        g.hide();
        for (int n = 0; n < 5; ++n) {
            const size_t at = dice() % g.screen.size();
            if (clean[at] == 0) continue;
            g.screen[at] = clean[at] = uint8_t(1 + dice() % 255);
        }
        if (k % 5 == 0) check(!lift(true, "hidden").shown, "hidden: none is seen");
    }
    // The shape is changed a moment before it is drawn anew.
    g.word(0x52C2, 0);
    g.show(100, 100);
    g.word(0x52C2, 1);
    check(!lift(true, "shape to change").green, "the shape that is there, not the one to come");
    g.word(0x52C2, 0);
    g.hide();
    // Half way through drawing it.
    g.show(120, 60, 7);
    check(lift(true, "half drawn").shown, "half drawn: it is seen");
    g.show(120, 60);
    // Another picture in its place, loaded with the pointer away.
    g.hide();
    for (uint8_t& c : g.screen) c = uint8_t(1 + dice() % 255);
    clean = g.screen;
    lift(true, "another picture");
    // What the game drew over it stays.
    g.show(10, 10);
    int over = -1;
    for (int k = 0; k < 256 && over < 0; ++k)
        if (g.sprite()[k]) over = (10 + k / 16) * W + 10 + k % 16;
    g.screen[size_t(over)] = clean[size_t(over)] = 3;
    lift(true, "drawn over");
    lifter.reset();
    check(!lifter.lift(g.ds.data(), nullptr, g.screen.data()).shown, "before the sprites are loaded: none");
}

void panelState() {
    Bytes8 ds(0x10000), screen(W * H);
    auto word = [&](int at, int v) { ds[size_t(at)] = uint8_t(v); ds[size_t(at + 1)] = uint8_t(v >> 8); };
    word(0x2768, 19);
    word(0x57F8, 0xFFFF);
    PanelWatch watch;
    for (int i = 0; i < 19; ++i) {
        ds[size_t(0x1AE9 + i)] = uint8_t(i % 4);
        word(0x276A + 2 * i, i + 300);
        word(0x2792 + 2 * i, 10 * i);
    }
    ds[0x27BA + 3] = ds[0x27BA + 4] = 1;
    PanelState s = watch.read(ds.data(), screen.data());
    bool same = true;
    for (int i = 0; i < 19; ++i) same &= s.icon[i] == i % 4 && s.x[i] == i + 300 && s.y[i] == 10 * i;
    check(same && s.armed == -1, "icons as the game has them");
    ds[0x27CE] = 1;
    check(watch.read(ds.data(), screen.data()).armed == 3, "armed: the one that is pressed and wants a target");
    ds[0x1AE9 + 3] = 2;
    check(watch.read(ds.data(), screen.data()).armed == -1, "armed: 7 is pressed, but wants none");
    ds[0x0FD1 + 32 * 3 + 13] = 255;
    check(watch.read(ds.data(), screen.data()).coins == 0, "more money, but not counted yet");
    screen[190 * W + 30] = 61;
    check(watch.read(ds.data(), screen.data()).coins == 25, "ten to a coin");
    ds[0x1AE9] = 9;
    check(watch.read(ds.data(), screen.data()).icon[0] == PanelState::Pressed, "no state beyond the last");
    // The bar.
    auto bar = [&](int level) { ds[0x57FA] = uint8_t(level); return watch.read(ds.data(), screen.data()); };
    check(bar(0).level == 0 && bar(1).rising && bar(2).rising && bar(2).rising, "rising, and still");
    check(!bar(1).rising && !bar(1).rising && bar(2).rising, "falling, still, rising");
    word(0x57F8, 0x4000);
    ds[0x4000] = 128;  // level 12
    check(bar(9).rising && !bar(15).rising, "frames left out: the way it still goes");
    check(bar(12).rising == false && bar(25).level == 25 && bar(200).level == 25, "never beyond the top");
    bar(0);
    check(bar(3).rising, "begun again from nothing it rises, whatever it was before");
}

const UiItem* find(const UiList& list, const std::string& name) {
    for (const UiItem& i : list)
        if (i.name == name) return &i;
    return nullptr;
}
int count(const UiList& list, const std::string& begin) {
    return int(std::count_if(list.begin(), list.end(), [&](const UiItem& i) { return i.name.rfind(begin, 0) == 0; }));
}
bool isAt(const UiItem* i, int x, int y, int w, int h) {
    return i && i->at.x == x && i->at.y == y && i->at.w == w && i->at.h == h;
}
std::string icon(int i, const char* state = "") {
    return std::string("icon-") + char('0' + i / 10) + char('0' + i % 10) + state;
}

PanelState someState() {
    PanelState s;
    // As the rules file has them; the real ones are looked at below.
    static const int ys[] = {16, 32, 48, 64, 80, 96, 112, 16, 32, 48, 64, 80, 96, 112, 132, 132, 148, 148, 166};
    for (int i = 0; i < 19; ++i) {
        s.icon[i] = PanelState::Ready;
        s.x[i] = i == 18 ? 22 : i < 7 || i == 14 || i == 16 ? 8 : 36;
        s.y[i] = ys[i];
    }
    return s;
}

// Everything stays on a canvas so wide.
void inside(const UiList& list, int canvasW, const std::string& what, const UiMeasure& measure) {
    for (const UiItem& i : list) {
        const int w = i.kind == UiItem::Text ? measure(i.name, i.size) : i.at.w;
        check(i.at.x >= 0 && i.at.x + w <= canvasW && i.at.y >= 0 && i.at.y + i.at.h <= 1200, what + ": " + i.name);
    }
}

void lists() {
    const UiMeasure measure = [](const std::string& words, int size) { return int(words.size()) * size * 20 / 46; };
    PanelState s = someState();
    s.level = 10;
    s.coins = 4;
    UiList list;
    addPanel(list, s, measure);
    check(list.front().name == "panel" && isAt(&list.front(), 0, 0, 320, 1200), "the strip first");
    for (int i = 0; i < 18; ++i)
        check(isAt(find(list, icon(i)), s.x[i] * 5, s.y[i] * 6, 80, 96), "icon on its click area: " + icon(i));
    // The portrait is round and larger than its click area, but about its middle.
    check(isAt(find(list, "portrait"), 90, 980, 120, 120), "portrait");
    check(isAt(find(list, "bar-blue"), 138, 525, 24, 240) && find(list, "bar-blue")->from.y == 360 &&
          find(list, "bar-blue")->from.h == 240 && isAt(find(list, "tip-blue"), 136, 512, 28, 24), "bar at 10 of 25");
    check(isAt(find(list, "purse"), 28, 1101, 70, 90), "purse");
    check(find(list, "4") && find(list, "4")->at.x == 158 && find(list, "4")->at.y == 1168, "coins in their box");
    inside(list, 1600, "panel", measure);

    static const char* const look[] = {nullptr, "-grey", "", "-red"};
    for (int state = 0; state < 4; ++state)
        for (int i = 0; i < 19; ++i) {
            PanelState t = someState();
            t.icon[i] = uint8_t(state);
            list.clear();
            addPanel(list, t, measure);
            const std::string what = icon(i) + " in state " + std::to_string(state);
            if (i == 18) {
                check(count(list, "portrait") == (state > 0) && !find(list, "portrait-red") == (state != 3), what);
                continue;
            }
            check(count(list, icon(i)) == (state > 0) && (!look[state] || find(list, icon(i, look[state]))), what);
            check(count(list, "icon-") == 17 + (state > 0) && !find(list, "armed"), what + ": nothing else changes");
        }
    s.icon[4] = PanelState::Pressed;
    s.armed = 4;
    s.rising = false;
    s.level = 25;
    s.coins = 25500;
    list.clear();
    addPanel(list, s, measure);
    check(isAt(find(list, "armed"), 30, 470, 100, 116) && find(list, "icon-04-red"), "armed corners");
    check(isAt(find(list, "bar-red"), 138, 165, 24, 600) && isAt(find(list, "tip-red"), 136, 154, 28, 24), "full, red");
    const UiItem* const number = find(list, "25500");
    check(number && number->at.x >= 130 && number->at.x + measure("25500", number->size) <= 206, "a long number fits");
    s.level = 0;
    list.clear();
    addPanel(list, s, measure);
    check(!count(list, "bar-") && !count(list, "tip-"), "empty bar: nothing in it");

    for (const int width : {320, 384, 426, 640}) {
        const int cw = width * 5;
        const std::string wide = " at " + std::to_string(width);
        for (int layer = 0; layer < 4; ++layer)
            for (int state = 0; state < 4; ++state) {
                PanelState t = someState();
                for (uint8_t& c : t.icon) c = uint8_t(state);
                t.level = 5 * state;
                t.rising = state % 2;
                list.clear();
                addPad(list, cw, t, layer, measure);
                const std::string what = "pad layer " + std::to_string(layer) + " state " + std::to_string(state) + wide;
                inside(list, cw, what, measure);
                static const int mid[4][2] = {{180, 888}, {70, 1008}, {290, 1008}, {180, 1128}};  // Y X B A
                static const char* const button[] = {"button-y", "button-x", "button-b", "button-a"};
                int shown = 0;
                for (const Face f : {Face::Y, Face::X, Face::B, Face::A}) {
                    const int i = iconFor(layer, f), cx = mid[int(f)][0], cy = mid[int(f)][1];
                    const bool there = i >= 0 && state > 0;
                    shown += there;
                    check((find(list, button[int(f)]) != nullptr) == there, what + ": button");
                    if (!there) continue;
                    check(isAt(find(list, button[int(f)]), cx + 18, cy + 20, 48, 48) &&
                          isAt(find(list, icon(i, state == 1 ? "-grey" : "")), cx - 40, cy - 48, 80, 96), what + ": icon");
                }
                check(count(list, "disc") == shown && count(list, "disc-red") == (state == 3 ? shown : 0) &&
                      count(list, "icon-") == shown, what + ": discs");
                const int tabs = (layer & L2 ? 1 : 0) + (layer & R2 ? 1 : 0);
                check(count(list, "tab") == 2 && count(list, "tab-on") == tabs && find(list, "L2") && find(list, "R2"),
                      what + ": tabs");
                if (state)
                    check(isAt(find(list, t.rising ? "bar-blue" : "bar-red"), cw - 235, 1007, 30 * state, 18), what + ": bar");
                // Clear of each other, even at 4:3.
                check(padLeft().x + padLeft().w < padRight(cw).x, what + ": two groups");
                for (const UiItem& i : list) {
                    const UiRect l = padLeft(), r = padRight(cw);
                    auto in = [&](const UiRect& a) {
                        return i.at.x >= a.x && i.at.x + i.at.w <= a.x + a.w && i.at.y >= a.y && i.at.y + i.at.h <= a.y + a.h;
                    };
                    check(i.kind == UiItem::Text || in(l) || in(r), what + ": outside its group: " + i.name);
                }
            }
    }
    PanelState t = someState();
    t.icon[1] = PanelState::Pressed;
    t.armed = 1;
    list.clear();
    addPad(list, 1920, t, 0, measure);
    check(isAt(find(list, "armed"), 20, 950, 100, 116) && find(list, "disc-red") && find(list, "icon-01"), "pad: armed");

    list.clear();
    const UiRect round = addBracket(list, 1000, 600, false);
    addBracket(list, 1000, 600, true);
    check(isAt(find(list, "bracket"), 980, 578, 120, 140) && isAt(find(list, "bracket-armed"), 980, 578, 120, 140) &&
          round.x == 980 && round.h == 140, "bracket round a sprite");
    list.clear();
    addPointer(list, 300, 200, false);
    addPointer(list, 300, 200, true);
    check(isAt(find(list, "pointer"), 276, 196, 80, 96) && isAt(find(list, "pointer-green"), 276, 196, 80, 96),
          "the fingertip where it points");
}

// Where the mouse is for the game: a click counts for the pixel under it wherever
// the game has one, and for the nearest elsewhere.
void mouse() {
    for (int width = 320; width <= 640; width += 2)
        for (const bool world : {false, true}) {
            if (world && width == 320) continue;  // 4:3 has no world view of ours
            Widescreen::Layout l;
            l.world = world;
            l.width = width;
            l.viewX = 64 + (width - 320) / 2;
            l.pictureX = (width - 320) / 2;
            const std::string what = std::to_string(width) + (world ? " wide" : " wide, a picture");
            bool whole = true, under = true, reach = true, nearest = true, picture = true;
            for (int x = -40; x < width * 5 + 40; ++x) {
                const double y = x * 0.7;
                const MouseSpot s = mouseSpot(l, x + 0.4, y);
                const int gameX = s.gameX + 5, gameY = s.gameY + 1;  // 0080:3F8A
                whole &= s.gameX >= 0 && s.gameX <= 304 && s.gameY >= 0 && s.gameY <= 184;
                const int column = int(std::floor((x + 0.4) / 5)), row = int(std::floor(y / 6));
                const bool there = l.fromOriginalX(gameX) == column && gameY == row;
                under &= s.reached == there;
                const bool across = world ? (column >= 5 && column < 64) || (column >= l.viewX && column <= l.viewX + 245)
                                          : column >= l.pictureX + 5 && column <= l.pictureX + 309;
                reach &= s.reached == (across && row >= 1 && row <= 185);
                if (world && column >= 64 && column < l.viewX) nearest &= gameX == 64;
                if (column > (world ? l.viewX + 245 : l.pictureX + 309)) nearest &= gameX == 309;
                picture &= s.inPicture == (x >= 0 && x < width * 5 && y >= 0 && y < 1200);
            }
            check(whole, what + ": where the game can have its hand");
            check(under && reach, what + ": a click counts for the pixel under the mouse wherever it can");
            check(nearest, what + ": and for the nearest in the gap and the margin");
            check(picture, what + ": on the picture or beside it");
        }
    using C = PointerChoice;
    for (int k = 0; k < 512; ++k) {
        PointerScene s;
        s.focused = k & 1;
        s.loading = k & 2;
        s.ourWindow = k & 4;
        s.padInUse = k & 8;
        s.gameHand = k & 16;
        s.handArt = k & 32;
        s.gameFollows = k & 64;
        s.inPicture = k & 128;
        s.reached = k & 256;
        const C c = choosePointer(s);
        const std::string what = "pointer " + std::to_string(k);
        check(!(c.arrow && c.hand != C::None), what + ": never two");
        check(c.arrow || c.hand != C::None || s.padInUse, what + ": never none, but with the pad");
        check(s.handArt || (c.hand != C::AtGame && c.hand != C::AtMouse), what + ": a hand of ours only if we have one");
        check(c.hand != C::Game || (s.gameHand && !s.handArt && !s.ourWindow), what + ": the game's only if it is to be seen");
        if (!s.focused || s.loading) {
            check(c.arrow, what + ": no keyboard, or loading: the arrow");
            continue;
        }
        if (s.padInUse) {
            check(!c.arrow && c.hand != C::AtMouse, what + ": the pad: never at the mouse");
            continue;
        }
        const bool held = !s.ourWindow && s.gameHand && !s.gameFollows;
        if (held) check(c.hand == (s.handArt ? C::AtGame : C::Game), what + ": the game holds its pointer");
        else if (s.handArt && (s.ourWindow || s.gameHand))  // reached or not: the margins too
            check((c.hand == C::AtMouse) == s.inPicture, what + ": ours is at the mouse all over the picture");
        else if (s.ourWindow || !s.gameHand) check(c.arrow, what + ": nobody's hand to be seen");
        else check((c.hand == C::Game) == (s.inPicture && s.reached), what + ": the arrow where the game's can't go");
    }
    PointerFollower f;
    bool follows = f.see(1, 1, 1, 1);
    for (int k = 0; k < 12; ++k) follows &= f.see(1, 1, 2 + k, 1);  // it trails a little
    check(follows && !f.see(1, 1, 20, 1) && f.see(20, 1, 20, 1), "held by the game, and let go again");
}

// ---- the real game ----

struct SimClock : recomp::Clock {
    uint64_t t = 1000000;
    uint64_t now() override { return t += 5; }
    uint64_t frequency() override { return 1000000; }
    void sleep(uint32_t) override { t += 1060; }
};

// A frame of any shape, drawn from the game's screen with its pointer on it and from
// the one without it plus what was lifted off: the same, or F8 would show it.
struct BothWays {
    int width;
    bool hidden;  // the panel, for the pad's view
    Widescreen old, now;
    int compared = 0;
    BothWays(const Picture& art, int w, bool hide) : width(w), hidden(hide), old(art), now(art) {
        old.setHidePanel(hide);
        now.setHidePanel(hide);
    }
    void see(Machine& m, const Bytes8& clean, const std::vector<ScreenPixel>& lifted, bool look) {
        const Bytes8 whole(m.vram(), m.vram() + W * H);
        old.prepare(m, whole.data(), width, 1.0f / 60);
        now.prepare(m, clean.data(), width, 1.0f / 60, lifted);
        if (!look || old.liveView() != now.liveView()) return;
        ++compared;
        Bytes8 a(size_t(width * H)), b(a.size());
        old.paint(m, whole.data(), a.data());
        now.paint(m, clean.data(), b.data());
        // 4:3 with the pad: the strip is painted over in any case.
        if (hidden && width == W && now.liveView())
            for (int k = 0; k < W * H; ++k)
                if (k % W < 64) a[size_t(k)] = b[size_t(k)] = 0;
        check(a == b, "the classic picture is as it always was, " + std::to_string(width) + " wide");
    }
};

// How long something is wrong at a stretch: the game changes its memory a moment
// before its screen, but never more than that.
struct Lag {
    int now = 0, worst = 0, all = 0;
    void see(bool wrong) {
        now = wrong ? now + 1 : 0;
        worst = std::max(worst, now);
        all += wrong;
    }
};

void play(const char* data) {
    const DataDir dir(data);
    const Picture art = loadPicture(dir, "SCREEN.GFX");
    SimClock clock;
    recomp::MachineOptions options;
    options.sound = false;
    options.clock = &clock;
    PointerLifter lifter;
    PanelWatch watch;
    std::mt19937 dice(3);
    int frame = 0, live = 0, away = 0, awayRun = 0, awayWorst = 0, freeAt = -1, greens = 0, armeds = 0;
    int sentX = -1, sentY = -1, late = 0, sent = 0;  // how soon the game's pointer is where the mouse went
    int levels[26] = {}, states[19][4] = {};
    Lag icons, bar, colour, coins, view, foreign;
    std::vector<std::unique_ptr<BothWays>> shapes;
    for (const int width : {320, 384, 640})
        for (const bool hide : {false, true}) shapes.push_back(std::make_unique<BothWays>(art, width, hide));
    auto key = [](Machine& m, uint8_t code) { m.keyEvent(code, true); m.keyEvent(code, false); };
    auto frontend = [&](Machine& m) {
        ++frame;
        const uint8_t* const ds = m.memory() + Machine::CODE_SEG * 16;
        const uint32_t at = uint32_t(m.ds16(0x2174)) * 16 + m.ds16(0x2172);
        const uint8_t* const sprites = at ? m.memory() + at : nullptr;
        Bytes8 screen(m.vram(), m.vram() + W * H);
        const GamePointer p = lifter.lift(ds, sprites, screen.data());
        const PanelState s = watch.read(ds, screen.data());
        Bytes8 back = screen;
        for (const ScreenPixel& px : lifter.lifted()) back[size_t(px.at)] = px.colour;
        check(std::equal(back.begin(), back.end(), m.vram()), "the pointer put back: the game's screen");

        if (sentX >= 0) {
            ++sent;
            late += m.ds16(0x53C8) != std::min(sentX, 304) || m.ds16(0x53CA) != std::min(sentY, 184);
        }
        for (const auto& shape : shapes) shape->see(m, screen, lifter.lifted(), frame % 97 == 0);

        // The live view, as Widescreen tells it, near enough.
        const auto& snap = m.viewSnapshot();
        int same = 0;
        for (int y = 0; y < 176; y += 2)
            for (int x = 0; x < 256; x += 2) same += screen[size_t((y + 16) * W + x + 64)] == snap.buffer[size_t(y * 256 + x)];
        const bool isLive = snap.serial > 0 && same * 2 >= 88 * 128 && m.ds8(0x6708) == 0;
        auto& mouse = m.mouse();
        if (isLive) {
            ++live;
            if (freeAt < 0 && s.icon[17] == PanelState::Ready) freeAt = frame;
            ++levels[s.level];
            for (int i = 0; i < 19; ++i) ++states[i][s.icon[i]];
            greens += p.shown && p.green;
            armeds += s.armed >= 0;
            if (p.shown) awayRun = 0;
            else {
                ++away;
                awayWorst = std::max(awayWorst, ++awayRun);
            }
            check(!p.shown || (p.x == m.ds16(0x53C8) && p.y == m.ds16(0x53CA)), "the pointer where the game has it");
            // Nothing of the pointer in the view: it is the game's own buffer again. (Above it is speech.)
            bool clean = true;
            for (int y = 0; y < 176; ++y)
                clean &= std::equal(&snap.buffer[size_t(y * 256)], &snap.buffer[size_t(y * 256)] + 256,
                                    &screen[size_t((y + 16) * W + 64)]);
            view.see(!clean);
            // The panel, drawn anew from what was read.
            Bytes8 panel(64 * H);
            for (int y = 0; y < H; ++y) std::copy_n(&art.pixels[size_t(y * W)], 64, &panel[size_t(y * 64)]);
            auto differs = [&](int x0, int y0, int w, int h) {
                for (int y = y0; y < y0 + h; ++y)
                    if (!std::equal(&panel[size_t(y * 64 + x0)], &panel[size_t(y * 64 + x0)] + w, &screen[size_t(y * W + x0)]))
                        return true;
                return false;
            };
            bool iconsDiffer = false;
            for (int i = 0; i < 19; ++i) {
                const uint8_t* const sprite = sprites + (s.icon[i] * 20 + i) * 256;
                for (int y = 0; y < 16; ++y) std::copy_n(sprite + y * 16, 16, &panel[size_t((s.y[i] + y) * 64 + s.x[i])]);
                iconsDiffer |= differs(s.x[i], s.y[i], 16, 16);
            }
            icons.see(iconsDiffer);
            const int rows = s.level * 4;  // 0080:57FF: 4 rows a level, 3 columns, from row 127 up
            bool barDiffers = false;  // before the first update it is drawn a shade darker
            const uint8_t fill = screen[127 * W + 30];
            for (int r = 0; r < 100; ++r)
                for (int x = 29; x < 32; ++x) {
                    const uint8_t want = r < rows ? fill : uint8_t(23);
                    barDiffers |= screen[size_t((127 - r) * W + x)] != want;
                    panel[size_t((127 - r) * 64 + x)] = want;
                }
            bar.see(barDiffers && live > 60);
            colour.see(s.level > 0 && fill != (s.rising ? 150 : 40));
            // Three letters of 4 x 8 at (25, 188).
            const uint8_t* const font = m.memory() + uint32_t(m.ds16(0x2198)) * 16 + m.ds16(0x2196);
            char words[8];
            std::snprintf(words, sizeof words, "%-3d", s.coins);
            for (int k = 0; k < 3; ++k)
                for (int y = 0; y < 8; ++y)
                    std::copy_n(font + words[k] * 32 + y * 4, 4, &panel[size_t((188 + y) * 64 + 25 + 4 * k)]);
            coins.see(differs(25, 188, 12, 8));
            for (int y = 0; y < 8; ++y) std::copy_n(&screen[size_t((188 + y) * W + 25)], 12, &panel[size_t((188 + y) * 64 + 25)]);
            const bool strange = differs(0, 0, 64, H) && !iconsDiffer && !barDiffers;
            foreign.see(strange);
        }

        // Play: through the title, then everywhere with the mouse, clicking.
        bool click = false;
        if (snap.serial == 0 || !isLive) {
            click = frame % 60 == 0;
            mouse.x = 160;
            mouse.y = 100;
        } else {
            if (frame % 3 == 0) {
                if (dice() % 40 == 0) { mouse.x = int(dice() % 320); mouse.y = int(dice() % 200); }
                mouse.x = std::clamp(mouse.x + int(dice() % 9) - 4, 0, 319);
                mouse.y = std::clamp(mouse.y + int(dice() % 9) - 4, 0, 199);
            }
            if (freeAt >= 0 && frame == freeAt + 60) {  // the game's own code for every icon: Alt 4 7 2
                m.keyEvent(0x38, true);
            } else if (freeAt >= 0 && frame > freeAt + 60 && frame <= freeAt + 180 && (frame - freeAt) % 30 == 0) {
                const int step = (frame - freeAt) / 30 - 2;
                static const uint8_t digits[] = {0x05, 0x08, 0x03};
                if (step >= 1 && step <= 3) key(m, digits[step - 1]);
                else m.keyEvent(0x38, false);
            }
            if (freeAt >= 0 && frame > freeAt + 300 && frame % 90 == 0) {
                // An icon that wants a target, a character, a place in turn; never the portrait or the crystal ball.
                static const int wanted[] = {1, 4, 5, 6, 8, 9, 11, 14, 15, 16, 17, 0, 2};
                const int n = int(dice() % 26);
                if (n < 13) {
                    mouse.x = s.x[wanted[n]] + 3;
                    mouse.y = s.y[wanted[n]] + 7;
                }
                click = true;
            }
            if (freeAt >= 0 && (frame - freeAt) % 1500 == 0)  // the hero's measure goes up and down
                m.setByte(uint16_t(0x0FD1 + 32 + 20), uint8_t((frame - freeAt) / 1500 % 2 ? 250 : 20));
            if (freeAt >= 0 && (frame - freeAt) % 1400 == 700)
                m.setByte(uint16_t(0x0FD1 + 32 * 3 + 13), uint8_t(dice()));
        }
        const bool down = click || (mouse.left && frame % 90 < 12);
        const bool pressed = down && !mouse.left, released = !down && mouse.left;
        mouse.left = down;
        m.mouseChanged(true, pressed, released, false, false);
        sentX = isLive ? mouse.x : -1;
        sentY = mouse.y;
        if (freeAt >= 0 ? frame > freeAt + 9000 : frame > 20000) m.requestQuit();
    };
    Machine machine(dir, "panel_test_saves", 'E', frontend, options);
    machine.run();
    std::printf("%d live frames, icons work from %d; pointer away in %d, %d at a stretch; green in %d, armed in %d\n", live,
                freeAt, away, awayWorst, greens, armeds);
    std::printf("the game's pointer was drawn where the mouse was a frame ago in %d of %d frames\n", sent - late, sent);
    check(sent > 5000 && late * 100 < sent, "the game's pointer is a frame behind the mouse, not more");
    std::printf("behind the screen for (frames at a stretch, in all): icons %d %d, bar %d %d, its colour %d %d, coins %d %d, "
                "view %d %d, anything else %d %d\n", icons.worst, icons.all, bar.worst, bar.all, colour.worst, colour.all,
                coins.worst, coins.all, view.worst, view.all, foreign.worst, foreign.all);
    for (int s = 0; s < 4; ++s) {
        std::printf("state %d:", s);
        for (int i = 0; i < 19; ++i) std::printf(" %d", states[i][s]);
        std::printf("\n");
    }
    std::printf("levels:");
    for (const int n : levels) std::printf(" %d", n);
    std::printf("\n");
    check(freeAt > 0 && live > 5000, "the game was played");
    check(icons.worst <= 2, "every icon looks as its state says");
    check(bar.worst <= 2 && colour.worst <= 2, "the bar is as high as was read, and its colour the way it moved");
    check(coins.worst <= 2, "the coins are those on the panel");
    check(view.worst <= 2 && foreign.worst <= 2, "there is nothing else on the panel or in the view");
    check(awayWorst <= 2 && greens > 0 && greens == armeds, "a green hand while an icon waits for a target, and only then");
    for (int i = 0; i < 18; ++i)
        check(states[i][0] > 0 && states[i][2] > 0, "seen hidden and ready: " + icon(i));
    for (const auto& shape : shapes) check(shape->compared > 100, "the classic picture was compared");
    int reds = 0, greys = 0;
    for (const auto& of : states) {
        greys += of[1] > 0;
        reds += of[3] > 0;
    }
    check(reds >= 6 && greys >= 1 && levels[0] > 0 && levels[24] > 0, "pressed and recovering ones, and the bar at both ends");
}

}  // namespace

int main(int argc, char** argv) {
    pointer();
    panelState();
    lists();
    mouse();
    if (argc > 1) play(argv[1]);
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
