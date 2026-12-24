// How the high-resolution interface fits together with the 8-bit drawing
// (src/uilayer.h, as original.cpp uses it): what the 8-bit drawing leaves out,
// what goes back on top, and the way back when painting fails. Needs no game
// data, but a TrueType font (first argument, or RH_UI_FONT in the environment);
// without one those checks are skipped, and it says so.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "png_writer.h"
#include "report.h"
#include "uilayer.h"
#include "video.h"

using namespace rh;
namespace fs = std::filesystem;

// In place of report.cpp's, to count the lines.
static std::vector<std::string> logged;
void rh::logLine(const char* message) { logged.push_back(message); }

namespace {

int fails = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what.c_str());
    ++fails;
}

constexpr int W = 384, H = 200, CW = W * 5, CH = H * 6;
using Pixels = std::vector<uint32_t>;
using Frame = std::vector<uint8_t>;

// A colour the palette lacks; from column `clear` on nothing.
png::Bytes solid(int w, int h, uint8_t green = 0, int clear = 9999) {
    png::Bytes px;
    for (int k = 0; k < w * h; ++k)
        for (int v : {250, int(green), 250, k % w < clear ? 255 : 0}) px.push_back(uint8_t(v));
    return png::encode(w, h, 8, 6, px);
}
constexpr uint32_t HD = 0xFFFA00FA, HAND = 0xFFFA32FA, STRIP = 0xFFFA64FA;  // the pointer 50 green, panel.png 100
constexpr uint8_t SCROLL_GREEN = 150, TAIL_GREEN = 220;
constexpr uint8_t WINDOW_GREEN = 180, STATUS_GREEN = 30, BAR_GREEN = 60, MARK_GREEN = 80;
constexpr uint32_t WINDOW = 0xFFFAB4FA, STATUS = 0xFFFA1EFA, BAR = 0xFFFA3CFA, MARK = 0xFFFA50FA;
constexpr uint32_t SCROLL = 0xFFFA96FA, TAIL = 0xFFFADCFA;

// The game around it, as original.cpp has it for a frame without a scene.
struct Game {
    std::unique_ptr<SDL_Surface, void (*)(SDL_Surface*)> surface{
        SDL_CreateRGBSurfaceWithFormat(0, 320, 200, 32, SDL_PIXELFORMAT_ARGB8888), SDL_FreeSurface};
    std::unique_ptr<SDL_Renderer, void (*)(SDL_Renderer*)> renderer{SDL_CreateSoftwareRenderer(surface.get()),
                                                                    SDL_DestroyRenderer};
    ArtPack pack;
    SceneDraw stage{renderer.get()};
    UiLayer layer{renderer.get(), pack};
    Palette pal;
    OnTop onTop{std::vector<int16_t>(size_t(W) * H, -1), {0, 0, W, H}, {}};
    Frame world = Frame(size_t(W) * H);
    static constexpr uint8_t OLD_PANEL = 201, OLD_HAND = 202, OLD_WINDOW = 204, BUBBLE = 9;
    SDL_Color light{255, 255, 255, 255};
    std::vector<bool> drawnWithout;  // for each time the rest was drawn: some of it was left out

    explicit Game(const fs::path& dir) : pack(dir.u8string()) {
        for (size_t i = 0; i < 256; ++i) {
            pal.rgb[i * 3] = pal.rgb[i * 3 + 1] = uint8_t(i);
            pal.rgb[i * 3 + 2] = uint8_t(255 - i);
        }
        for (size_t k = 0; k < world.size(); ++k) world[k] = uint8_t(k * 5 + k / W);
    }

    Frame classic(const UiState& state, UiLayer* without) {
        Frame f = world;
        const auto on = [&](UiGroup group) { return without && without->on(group); };
        // In their old places, in colours of their own.
        if (state.view == UiState::View::Panel && !on(UiGroup::Panel))
            for (size_t k = 0; k < f.size(); ++k)
                if (k % W < 64) f[k] = OLD_PANEL;
        for (size_t k = 0; k < f.size(); ++k)
            if (const int16_t c = onTop.over(on(UiGroup::Speech))[k]; c >= 0) f[k] = uint8_t(c);
        if (state.speech.traces && !state.speech.picture.empty() && !on(UiGroup::Speech))
            for (int y = 0; y < 16; ++y) std::fill_n(f.begin() + y * W + 102, 244, BUBBLE);  // the caption
        if (!on(UiGroup::Pointer))
            for (const ScreenPixel& p : onTop.pointer) f[size_t(p.at)] = p.colour;
        if ((state.saves.shown || state.newGame.shown) && !on(UiGroup::Windows))
            for (int y = 2; y < 198; ++y) std::fill_n(f.begin() + y * W + 40, 304, OLD_WINDOW);
        drawNotes(f.data(), W, pal, onTop, state, without);
        return f;
    }
    // meanwhile: something that happens between drawing the rest and painting.
    Pixels show(const UiState& state, const std::function<void()>& meanwhile = {}) {
        drawnWithout.clear();
        auto drawRest = [&](UiLayer* without) {
            const Frame f = classic(state, without);
            drawnWithout.push_back(without != nullptr);
            SDL_Texture* const t = stage.drawFrame(f.data(), W, pal);
            if (meanwhile && without) meanwhile();
            return t;
        };
        SDL_Texture* const canvas = layer.show(stage, {W, pal, onTop, light}, state, drawRest);
        Pixels px;
        if (!canvas) return px;
        px.resize(size_t(CW) * CH);
        SDL_SetRenderTarget(renderer.get(), canvas);
        SDL_RenderReadPixels(renderer.get(), nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), CW * 4);
        SDL_SetRenderTarget(renderer.get(), nullptr);
        return px;
    }
    Pixels enlarged(const Frame& f) const {
        const auto argb = argbColours(pal);
        Pixels px(size_t(CW) * CH);
        for (int y = 0; y < CH; ++y)
            for (int x = 0; x < CW; ++x) px[size_t(y * CW + x)] = argb[f[size_t(y / 6 * W + x / 5)]];
        return px;
    }
};

UiState both() {
    UiState s;
    s.date.year = 1;
    s.date.season = 0;
    s.date.day = 7;
    s.saved = true;
    return s;
}

int count(const Pixels& px, uint32_t colour) {
    int n = 0;
    for (const uint32_t c : px) n += c == colour;
    return n;
}

// The 8-bit way, which every build without a pack has.
void classic(const fs::path& dir) {
    Game g(dir / "none");
    const UiState state = both();
    Frame f = g.classic(state, nullptr);
    auto changed = [&](int x, int y) { return f[size_t(y * W + x)] != g.world[size_t(y * W + x)]; };
    check(changed(W - 7, 6) && changed(W - 7, 19) && !changed(W - 7, 20) && !changed(W - 6, 10), "the calendar's box");
    check(changed(W - 7, 24) && changed(W - 7, 37), "the note below it");
    UiState note = state;
    note.date = GameDate();
    f = g.classic(note, nullptr);
    check(changed(W - 7, 6) && !changed(W - 7, 24), "without a calendar the note is at the top");
    check(g.classic(UiState(), nullptr) == g.world, "nothing to show, nothing drawn");
    note.saveFailed = true;  // more letters, so a wider box
    const int width = textWidth("Couldn't save") + 12;
    check(!changed(W - 6 - width, 10), "the note about a save");
    f = g.classic(note, nullptr);
    check(changed(W - 6 - width, 10) && !changed(W - 7 - width, 10), "and the one about a save that failed");
    for (const int y : {3, 8, 30}) g.onTop.overlays[size_t(y * W + W - 20)] = 77;
    f = g.world;
    drawNotes(f.data(), W, g.pal, g.onTop, state, nullptr);
    check(f[size_t(8 * W + W - 20)] == 77 && f[size_t(30 * W + W - 20)] == 77 && !changed(W - 20, 3),
          "the game's own drawing goes back over the boxes, and only there");
    f = g.classic(state, nullptr);
    check(!g.layer.shows(state) && g.show(state) == g.enlarged(f) && g.drawnWithout.size() == 1 && logged.empty(),
          "a pack without ui/: the old frame, drawn once");
}

void layered(const fs::path& dir) {
    Game g(dir / "all");
    const UiState state = both();
    const Pixels old = g.enlarged(g.classic(state, nullptr)), bare = g.enlarged(g.world);
    check(g.layer.shows(state) && !g.layer.shows(UiState()), "there is something to show");
    check(g.classic(state, &g.layer) == g.world, "the 8-bit drawing leaves both out");
    Pixels px = g.show(state);
    check(g.drawnWithout == std::vector<bool>{true}, "drawn once");
    check(count(px, HD) > 1000, "the slips are there");
    bool outside = true;  // the corner has all of it, and nothing of the old boxes
    for (int y = 0; y < CH; ++y)
        for (int x = 0; x < CW; ++x)
            if (x < CW - 800 || y >= 190) outside &= px[size_t(y * CW + x)] == bare[size_t(y * CW + x)];
    check(outside, "the rest is as it was");

    UiState failed = state;
    failed.saveFailed = true;
    check(count(g.show(failed), HD) > count(px, HD) + 1000 && g.classic(failed, &g.layer) == g.world,
          "a save that failed: a note with more words");

    // Speech and pointer: over the slips, whole pixels, everywhere.
    const auto argb = argbColours(g.pal);
    for (int y = 0; y < 40; ++y)
        g.onTop.overlays[size_t(y * W + W - 30)] = g.onTop.overlays[size_t(y * W + W - 60)] = 9;
    px = g.show(state);
    bool onTop = true;
    int slip = 0;
    for (int y = 4; y < 16; ++y)
        for (int yy = 0; yy < 6; ++yy)
            for (int xx = 0; xx < 5; ++xx) {
                onTop &= px[size_t((y * 6 + yy) * CW + (W - 30) * 5 + xx)] == argb[9];
                slip += px[size_t((y * 6 + yy) * CW + (W - 31) * 5 + xx)] == HD;
            }
    check(onTop && slip > 100, "the game's own drawing goes back over the slips");
    std::fill(g.onTop.overlays.begin(), g.onTop.overlays.end(), int16_t(-1));

    // F8.
    const Pixels hd = g.show(state);
    g.layer.switchOn(false);
    g.layer.prepare();  // as the F8 key does, both ways
    check(!g.layer.shows(state) && !g.layer.on(UiGroup::Base) && g.show(state) == old, "switched off: the old frame");
    g.layer.switchOn(true);
    const int made = g.layer.painter().made();
    check(g.show(state) == hd && g.layer.painter().made() == made, "switched on: as before, with nothing made again");
    g.layer.devicesReset();
    g.stage.devicesReset();
    g.layer.prepare();
    check(g.show(state) == hd, "the same after a reset");

    // The driver refuses in the middle: the whole frame the old way, then and until a reset.
    logged.clear();
    SDL_Texture* const noTarget =
        SDL_CreateTexture(g.renderer.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 8, 8);
    px = g.show(state, [&] { g.layer.painter().draw({}, noTarget); });
    check(px == old && g.drawnWithout == std::vector<bool>{true, false}, "painting fails: the old frame, drawn again");
    check(logged.size() == 1, "painting fails: one line in the log");
    check(g.show(state) == old && g.drawnWithout.size() == 1, "painting fails: from then on the old frame, drawn once");
    g.layer.retry();
    check(g.show(state) == hd, "and the new one after a reset");
    SDL_DestroyTexture(noTarget);
}

UiState play(UiState::View view) {
    UiState s = both();
    s.view = view;
    for (int i = 0; i < PanelState::ICONS; ++i) {
        s.panel.icon[i] = PanelState::Ready;
        s.panel.x[i] = i % 2 ? 36 : 8;
        s.panel.y[i] = 16 + i / 2 * 16;
    }
    s.panel.level = 9;
    return s;
}

// The old hand with its top left at (x, y) of the frame, and the new one's fingertip.
void hand(Game& g, UiState& s, int x, int y) {
    g.onTop.pointer.clear();
    for (int k = 0; k < 256; ++k)
        if ((k % 16 + k / 16) % 2) g.onTop.pointer.push_back({(y + k / 16) * W + x + k % 16, Game::OLD_HAND});
    s.pointer.shown = true;
    s.pointer.x = (x + 5) * 5;
    s.pointer.y = (y + 1) * 6;
}

// The panel, the pad's view and the pointer: in the canvas there is nothing of the
// old ones, what else the game drew is whole, and the hand is above everything.
void panelAndPointer(const fs::path& dir) {
    Game g(dir / "all");
    g.layer.prepare();
    const auto argb = argbColours(g.pal);
    const uint32_t oldPanel = argb[Game::OLD_PANEL], oldHand = argb[Game::OLD_HAND], bubble = argb[Game::BUBBLE];
    for (uint8_t& c : g.world) c = uint8_t(c % 200 == Game::BUBBLE ? 0 : c % 200);
    for (const auto view : {UiState::View::Panel, UiState::View::Pad}) {
        const std::string what = view == UiState::View::Pad ? "pad: " : "panel: ";
        UiState s = play(view);
        check(g.layer.showsAll(s) && g.layer.shows(s), what + "all of it in high resolution");
        // A bubble across the calendar, more in the pad's corner, and at the bracket.
        std::fill(g.onTop.overlays.begin(), g.onTop.overlays.end(), int16_t(-1));
        int drawn = 0;
        auto put = [&](int x0, int y0, int w, int h) {
            for (int y = y0; y < y0 + h; ++y)
                for (int x = x0; x < x0 + w; ++x) {
                    drawn += g.onTop.overlays[size_t(y * W + x)] < 0;
                    g.onTop.overlays[size_t(y * W + x)] = Game::BUBBLE;
                }
        };
        put(150, 0, 220, 16);
        put(200, 95, 4, 9);
        if (view == UiState::View::Pad) {
            put(30, 180, 9, 9);
            put(W - 30, 150, 9, 9);
            s.bracket.shown = true;
            s.bracket.x = 195 * 5;
            s.bracket.y = 90 * 6;
        }
        const Pixels noHand = g.show(s);
        check(count(noHand, bubble) == drawn * 30, what + "what the game drew is whole, above all of it");
        check(count(noHand, oldPanel) == 0, what + "nothing of the old panel");
        check(view == UiState::View::Pad ? count(noHand, STRIP) == 0 : count(noHand, STRIP) > 100000,
              what + "the strip");
        if (view == UiState::View::Panel) {  // clear of the strip the world shows
            const Pixels bare = g.enlarged(g.world);
            bool world = true;
            for (int y = 0; y < CH; ++y) world &= noHand[size_t(y * CW + 310)] == bare[size_t(y * CW + 310)];
            check(world, "panel: the world beside the strip");
        }
        // Over the bubble and the calendar, the strip or the corner, and the bracket.
        const int places[][2] = {{W - 80, 5}, {8, 100}, {W - 40, 160}, {190, 88}};
        for (const auto& at : places) {
            UiState with = s;
            hand(g, with, at[0], at[1]);
            const Pixels px = g.show(with);
            check(g.drawnWithout == std::vector<bool>{true} && count(px, oldHand) == 0,
                  what + "nothing of the old hand");
            bool same = true, whole = true;
            for (int y = 0; y < CH; ++y)
                for (int x = 0; x < CW; ++x) {
                    const bool in = x >= with.pointer.x - 24 && x < with.pointer.x + 56 && y >= with.pointer.y - 4 &&
                                    y < with.pointer.y + 92;
                    const uint32_t c = px[size_t(y * CW + x)];
                    if (in) whole &= c == HAND;
                    else same &= c == noHand[size_t(y * CW + x)];
                }
            check(whole, what + "the hand on top of everything");
            check(same, what + "and the rest as without it, the bubble too");
            // F8 and back.
            g.layer.switchOn(false);
            check(g.show(with) == g.enlarged(g.classic(with, nullptr)), what + "switched off: the old way");
            g.layer.switchOn(true);
            check(g.show(with) == px, what + "and on again");
            g.layer.devicesReset();
            g.stage.devicesReset();
            check(g.show(with) == px, what + "the same after a reset");
            g.stage.targetsReset();
            g.layer.retry();
            check(g.show(with) == px, what + "and when only the canvas was lost");
        }
        g.onTop.pointer.clear();
    }
    std::fill(g.onTop.overlays.begin(), g.onTop.overlays.end(), int16_t(-1));
    // A picture or the map: only the hand, green.
    UiState map;
    map.pointer.shown = map.pointer.green = true;
    map.pointer.x = 500;
    map.pointer.y = 300;
    check(g.layer.shows(map) && count(g.show(map), HAND) == 80 * 96, "a picture: the hand and nothing else");
    logged.clear();
}

// Each group off alone is drawn the old way as a whole, the hand still on top.
void oneOff(const fs::path& dir) {
    for (const char* const name : {"nopanel", "nopad", "nopointer"}) {
        Game g(dir / name);
        const std::string off = name;
        for (uint8_t& c : g.world) c = uint8_t(c % 200);
        const auto argb = argbColours(g.pal);
        logged.clear();
        UiState s = play(UiState::View::Panel);
        hand(g, s, 20, 100);
        Pixels px = g.show(s);
        const bool panel = off != "nopanel", pointer = off != "nopointer";
        check((count(px, STRIP) > 100000) == panel && (count(px, argb[Game::OLD_PANEL]) == 0) == panel,
              off + ": the panel");
        check((count(px, HAND) == 80 * 96) == pointer, off + ": the new hand");
        check(count(px, argb[Game::OLD_HAND]) == (pointer ? 0 : 128 * 30),
              off + ": the old hand, whole, over the strip");
        check(g.layer.showsAll(s) == (off == "nopad"), off + ": what is left for the 8-bit drawing");
        s.view = UiState::View::Pad;
        check(g.layer.showsAll(s) == (off == "nopanel"), off + ": the same with the pad");
        check(logged.size() == 1, off + ": one line in the log");
    }
}

// Which portrait is drawn for his health, by its colour: the healthy one 10 green, hurt 11, weak 12, and
// 20 more when pressed. Those left out or bad: the next better one, for both looks.
void faces(const fs::path& dir) {
    struct Case { const char* name; std::vector<const char*> missing, bad; int face[3]; size_t lines; };
    const std::vector<Case> cases = {
        {"all four", {}, {}, {0, 1, 2}, 0},
        {"none", {"hurt", "hurt-red", "weak", "weak-red"}, {}, {0, 0, 0}, 0},
        {"no weak", {"weak", "weak-red"}, {}, {0, 1, 1}, 0},
        {"no hurt", {"hurt", "hurt-red"}, {}, {0, 0, 2}, 0},
        {"no weak-red", {"weak-red"}, {}, {0, 1, 1}, 0},
        {"no hurt-red", {"hurt-red"}, {}, {0, 0, 2}, 0},
        {"bad weak", {}, {"weak"}, {0, 1, 1}, 1},
        {"bad hurt-red, no weak", {"weak", "weak-red"}, {"hurt-red"}, {0, 0, 0}, 1},
        {"two bad", {}, {"hurt", "weak-red"}, {0, 0, 0}, 2},
    };
    const fs::path ui = dir / "all/ui";
    static const char* const names[] = {"portrait", "portrait-hurt", "portrait-weak"};
    for (const Case& c : cases) {
        for (int h = 0; h < 3; ++h)
            for (const bool red : {false, true})
                png::save(ui / (std::string(names[h]) + (red ? "-red.png" : ".png")),
                          solid(120, 120, uint8_t(10 + h + 20 * red)));
        for (const char* name : c.missing) fs::remove(ui / ("portrait-" + std::string(name) + ".png"));
        for (const char* name : c.bad) png::save(ui / ("portrait-" + std::string(name) + ".png"), solid(96, 120));
        logged.clear();
        Game g(dir / "all");
        g.layer.prepare();
        for (const auto view : {UiState::View::Panel, UiState::View::Pad})
            for (int h = 0; h < 3; ++h)
                for (const bool pressed : {false, true}) {
                    const bool pad = view == UiState::View::Pad;
                    const std::string what = std::string(c.name) + (pad ? ", pad, " : ", panel, ") + names[h] +
                                             (pressed ? ", pressed" : "");
                    UiState s = play(view);
                    s.panel.icon[PanelState::PORTRAIT] = pressed ? PanelState::Pressed : PanelState::Ready;
                    s.panel.health = PanelState::Health(h);
                    check(g.layer.showsAll(s), what + ": its group is on");
                    const Pixels px = g.show(s);
                    const int x = pad ? CW - 160 : 150, y = pad ? CH - 264 : 1040;
                    const uint32_t want = 0xFFFA00FA | uint32_t(10 + c.face[h] + 20 * pressed) << 8;
                    check(px[size_t(y * CW + x)] == want, what);
                    if (std::string(c.name) != "all four") continue;
                    g.layer.devicesReset();
                    g.stage.devicesReset();
                    check(g.show(s) == px, what + ": the same after a reset");
                    g.layer.switchOn(false);
                    const Pixels off = g.show(s);
                    s.panel.health = PanelState::Healthy;
                    check(off == g.show(s) && off == g.enlarged(g.classic(s, nullptr)), what + ": F8 off, no difference");
                    g.layer.switchOn(true);
                }
        check(logged.size() == c.lines, std::string(c.name) + ": lines in the log: " + std::to_string(logged.size()));
    }
    for (int h = 0; h < 3; ++h)  // as the others have them
        for (const char* end : {".png", "-red.png"}) png::save(ui / (names[h] + std::string(end)), solid(120, 120));
    logged.clear();
}

struct Extent { int x0 = CW, y0 = CH, x1 = 0, y1 = 0, n = 0; };
Extent extent(const Pixels& px, uint32_t colour) {
    Extent e;
    for (int k = 0; k < CW * CH; ++k)
        if (px[size_t(k)] == colour) {
            e.x0 = std::min(e.x0, k % CW), e.x1 = std::max(e.x1, k % CW + 1);
            e.y0 = std::min(e.y0, k / CW), e.y1 = std::max(e.y1, k / CW + 1);
            ++e.n;
        }
    return e;
}

// The game's bubble on its screen, with something else of its own.
void bubble(Game& g) {
    std::fill(g.onTop.overlays.begin(), g.onTop.overlays.end(), int16_t(-1));
    g.onTop.rest = g.onTop.overlays;
    for (int y = 0; y < 16; ++y)
        for (int x = 80; x < 330; ++x) g.onTop.overlays[size_t(y * W + x)] = Game::BUBBLE;
    constexpr uint8_t OTHER = 203;
    for (const int at : {10 * W + 200, 150 * W + 60, 40 * W + 250})
        for (int k = 0; k < 4; ++k) g.onTop.rest[size_t(at + k)] = g.onTop.overlays[size_t(at + k)] = OTHER;
    g.onTop.restBox = g.onTop.box;
    g.onTop.speech = true;
}

// Speech on the scroll: nothing of the game's bubble, but all else it drew there.
void speech(const fs::path& dir) {
    Game g(dir / "all");
    const auto argb = argbColours(g.pal);
    const uint32_t old = argb[Game::BUBBLE], other = argb[203];
    for (uint8_t& c : g.world) c = uint8_t(c % 200 == Game::BUBBLE ? 0 : c % 200);
    UiState s = play(UiState::View::Panel);
    s.speech.shown = s.speech.traces = true;
    s.speech.words = "We are two dozen weary travellers, and we have lost our way in these dark woods!";
    s.speech.speaker = 9;
    s.speech.serial = 1;
    s.speech.tip = {true, 1000, 700};
    bubble(g);
    const Pixels px = g.show(s);
    const Extent scroll = extent(px, SCROLL), tail = extent(px, TAIL);
    check(g.layer.shows(s) && g.layer.showsAll(s) && g.drawnWithout == std::vector<bool>{true},
          "speech: all of it here");
    check(count(px, old) == 0, "speech: nothing of the game's bubble");
    check(count(px, other) == 12 * 30, "speech: what else the game drew is whole, over the scroll too");
    check(scroll.n > 50000 && scroll.y0 >= 0 && scroll.x0 >= 290, "speech: the scroll, clear of the panel");
    check(tail.x0 == 980 && tail.x1 == 1020 && tail.y0 >= scroll.y1 - 30 && tail.y1 == 700,
          "speech: the tail's tip at the speaker");
    check(count(px, HD) == count([&] { UiState quiet = s; quiet.speech.shown = false; return g.show(quiet); }(), HD),
          "speech: the calendar and the note are whole beside it");
    UiState moved = s;
    moved.speech.tip.x += 7;
    check(extent(g.show(moved), TAIL).x0 == 987, "speech: the tail goes with him");
    check(g.show(s) == px, "speech: and back");
    const int made = g.layer.painter().made();
    for (int k = 0; k < 5; ++k) g.show(s);
    check(g.layer.painter().made() == made, "speech: its lines are kept from frame to frame");

    // A shorter speech after it, with nothing in between: that and no more.
    UiState next = s;
    next.speech.words = "Turnip!";
    next.speech.speaker = 4;
    next.speech.serial = 2;
    next.speech.tip.x = 1300;
    const Pixels second = g.show(next);
    check(extent(second, SCROLL).n < scroll.n && extent(second, SCROLL).n > 5000 && extent(second, TAIL).x0 == 1280,
          "speech: the next one in its place");
    // Half drawn, or the line still in the view after the words went: gone too.
    UiState none = s;
    none.speech.shown = false;
    const Pixels traces = g.show(none);
    check(g.layer.shows(none) && g.layer.showsAll(none) && count(traces, old) == 0 && count(traces, SCROLL) == 0 &&
              count(traces, other) == 12 * 30, "speech: traces of the game's are left out, without a scroll");
    UiState bare;  // the same where nothing else of the interface shows
    bare.speech.traces = true;
    check(g.layer.shows(bare), "speech: traces alone are reason enough to draw the frame here");

    // From the mouse to the pad.
    UiState pad = s;
    pad.view = UiState::View::Pad;
    const Pixels onPad = g.show(pad);
    check(extent(onPad, SCROLL).n > 50000 && count(onPad, old) == 0 && extent(onPad, TAIL).x0 == 980,
          "speech: whole with the pad");
    // The hand goes over it.
    UiState with = s;
    hand(g, with, scroll.x0 / 5 + 20, 5);
    check(count(g.show(with), HAND) == 80 * 96, "speech: the hand on top");
    g.onTop.pointer.clear();
    // F8, resets, a driver that refuses.
    const Pixels classic = g.enlarged(g.classic(s, nullptr));
    check(count(classic, old) > 100000, "speech: the bubble of old");
    g.layer.switchOn(false);
    check(g.show(s) == classic, "speech: switched off, the old way");
    g.layer.switchOn(true);
    check(g.show(s) == px, "speech: and on again");
    g.layer.devicesReset();
    g.stage.devicesReset();
    check(g.show(s) == px, "speech: the same after a reset");
    g.stage.targetsReset();
    g.layer.retry();
    check(g.show(s) == px, "speech: and when only the canvas was lost");
    SDL_Texture* const noTarget = SDL_CreateTexture(g.renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                                                    SDL_TEXTUREACCESS_STATIC, 8, 8);
    check(g.show(s, [&] { g.layer.painter().draw({}, noTarget); }) == classic,
          "speech: painting fails, the old frame with its bubble");
    g.layer.retry();
    SDL_DestroyTexture(noTarget);

    // A long one that goes below the calendar: the note moves out of its way.
    UiState crowded = s;
    crowded.speech.tip = {true, CW - 100, 900};  // under the calendar
    check(extent(g.show(crowded), SCROLL).y0 < 20, "speech: it stays where it is while it shows");
    // The save window over it, or F8, and back: still where it was.
    UiState window = crowded;
    window.speech.covered = true;
    const Pixels hidden = g.show(window);
    check(count(hidden, SCROLL) == 0 && count(hidden, old) == 0, "speech: nothing of either under the save window");
    check(extent(g.show(crowded), SCROLL).y0 < 20, "speech: in its place when the save window closes");
    g.layer.switchOn(false);
    g.show(crowded);
    g.layer.switchOn(true);
    check(extent(g.show(crowded), SCROLL).y0 < 20, "speech: in its place after F8 twice");
    // The game shows nothing instead of one Italian text, but leaves its bubble.
    UiState empty = s;
    empty.speech.words.clear();
    empty.speech.serial = 3;
    const Pixels nothing = g.show(empty);
    check(count(nothing, SCROLL) == 0 && count(nothing, TAIL) == 0 && count(nothing, old) == 0,
          "speech: no words, no scroll");
    crowded.speech.serial = 4;
    const Pixels both = g.show(crowded);  // said anew
    check(extent(both, SCROLL).y0 >= 106 && count(both, HD) >= count(px, HD) && extent(both, TAIL).x0 > CW - 160,
          "speech: below the calendar, with the note beside that");
    // No calendar: the note goes below the scroll.
    crowded.date = GameDate();
    crowded.speech.tip = {true, 1000, 900};
    UiState quiet = crowded;
    quiet.speech.shown = false;
    check(count(g.show(crowded), HD) == count(g.show(quiet), HD), "speech: the note whole without a calendar");

    // The group off alone: the game's own bubble, wholly.
    Game without(dir / "nospeech");
    without.world = g.world;
    bubble(without);
    logged.clear();
    const Pixels its = without.show(s);
    check(count(its, SCROLL) == 0 && count(its, TAIL) == 0 && !without.layer.showsAll(s),
          "no scroll.png: nothing of the new speech");
    int whole = 0;
    for (const int16_t c : without.onTop.overlays) whole += c == Game::BUBBLE;
    check(count(its, old) == whole * 30, "no scroll.png: the game's bubble, whole and on top");
    check(logged.size() == 1, "no scroll.png: one line in the log");
    logged.clear();
}

// The caption of a picture: on the scroll, on that picture, and gone with it.
void captions(const fs::path& dir) {
    Game g(dir / "all");
    for (uint8_t& c : g.world) c = uint8_t(c % 200 == Game::BUBBLE ? 0 : c % 200);
    const uint32_t old = argbColours(g.pal)[Game::BUBBLE];
    const Pixels bare = g.enlarged(g.world);
    UiState s;
    s.speech.picture = "WIZARD.GFX";
    s.speech.pictureX = 32 * 5;
    check(g.layer.shows(s) && g.show(s) == bare, "caption: before it the picture, nothing else");
    s.speech.shown = s.speech.traces = true;
    s.speech.words = "Welcome Robyn. I, Aelfstan, priest of the Sacred grove, have a gift for thee...";
    s.speech.serial = 7;
    const Pixels px = g.show(s);
    const Extent scroll = extent(px, SCROLL), tail = extent(px, TAIL);
    check(scroll.n > 50000 && scroll.x0 >= 0 && scroll.x1 <= 160 + 148 * 5 && scroll.y1 < 320, "caption: the scroll");
    check(std::abs(tail.x1 - (160 + 146 * 5 + 30)) <= 1 && tail.y1 == 57 * 6,
          "caption: the tail's lower edge has its middle beside the druid's mouth");
    bool leans = true;  // evenly, a whole tail wide in every row
    int last = 0;
    for (int y = scroll.y1; y < tail.y1; ++y) {
        const auto row = px.begin() + y * CW;
        const int from = int(std::find(row, row + CW, TAIL) - row), n = int(std::count(row, row + CW, TAIL));
        leans &= n == 60 && from >= last && (last == 0 || from <= last + 3);
        last = from;
    }
    check(leans && last > tail.x0, "caption: the tail leans to the right");
    check(count(px, old) == 0 && g.drawnWithout == std::vector<bool>{true}, "caption: nothing of the game's own");
    bool same = true;
    for (int y = scroll.y1 + 30; y < CH; ++y)
        for (int x = 0; x < CW; ++x)
            if (x < tail.x0 || x >= tail.x1) same &= px[size_t(y * CW + x)] == bare[size_t(y * CW + x)];
    check(same, "caption: the picture as it was");
    // Half printed, nothing whole yet.
    UiState half = s;
    half.speech.shown = false;
    check(g.show(half) == bare, "caption: half of the game's shows nowhere");
    // It fades with the picture.
    g.light = {128, 128, 128, 255};
    const Pixels dim = g.show(s);
    g.light = {0, 0, 0, 255};
    const Pixels black = g.show(s);
    g.light = {255, 255, 255, 255};
    const size_t in = size_t((scroll.y0 + 30) * CW + scroll.x0 + 20), tip = size_t((tail.y1 - 1) * CW + tail.x1 - 20);
    for (const size_t at : {in, tip})
        check((dim[at] >> 16 & 255) >= 124 && (dim[at] >> 16 & 255) <= 127 && (black[at] & 0xFFFFFF) == 0,
              "caption: darker with the picture, and black");
    // One in the live view next, the same words even; and another picture's, at the bottom, with a note.
    UiState live = play(UiState::View::Panel);
    live.speech = s.speech;
    live.speech.picture.clear();
    live.speech.tip = {true, 1000, 700};
    check(extent(g.show(live), TAIL).x0 == 980 && extent(g.show(live), SCROLL).x0 >= 290, "caption: speech after it");
    check(g.show(s) == px, "caption: and back");
    UiState dying = s;
    dying.speech.picture = "DYING.GFX";
    dying.saved = true;
    const Pixels low = g.show(dying);
    check(extent(low, SCROLL).y0 > 900 && count(low, TAIL) == 0, "caption: along the bottom, without a tail");
    check(extent(low, HD).y1 < 250 && count(low, HD) > 1000, "caption: the note at the top as ever");
    UiState noted = s;
    noted.saved = true;
    const Pixels both = g.show(noted);
    check(count(both, HD) == count(low, HD) && extent(both, SCROLL).n == scroll.n, "caption: the note clear of it");
    UiState window = s;
    window.speech.covered = true;
    check(g.show(window) == bare, "caption: not under a window of ours");
    hand(g, s, 100, 5);
    check(count(g.show(s), HAND) == 80 * 96, "caption: the hand on top");
    g.onTop.pointer.clear();
    s.pointer.shown = false;
    // F8, resets, a driver that refuses.
    const Pixels classic = g.enlarged(g.classic(s, nullptr));
    check(count(classic, old) == 244 * 16 * 30, "caption: the old one");
    g.layer.switchOn(false);
    check(!g.layer.shows(s) && g.show(s) == classic, "caption: switched off, the old way");
    g.layer.switchOn(true);
    check(g.show(s) == px, "caption: and on again");
    g.layer.devicesReset();
    g.stage.devicesReset();
    check(g.show(s) == px, "caption: the same after a reset");
    g.stage.targetsReset();
    g.layer.retry();
    check(g.show(s) == px, "caption: and when only the canvas was lost");
    SDL_Texture* const noTarget = SDL_CreateTexture(g.renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                                                    SDL_TEXTUREACCESS_STATIC, 8, 8);
    check(g.show(s, [&] { g.layer.painter().draw({}, noTarget); }) == classic, "caption: painting fails, the old one");
    SDL_DestroyTexture(noTarget);
    // The group off alone.
    Game without(dir / "nospeech");
    without.world = g.world;
    check(!without.layer.shows(s) && without.show(s) == classic, "caption: no scroll.png, the old one");
    logged.clear();
}

std::shared_ptr<const Image> plain(uint8_t green) {
    Image img;
    img.w = 320;
    img.h = 200;
    for (int k = 0; k < 320 * 200; ++k)
        for (const int c : {250, int(green), 250, 255}) img.rgba.push_back(uint8_t(c));
    return std::make_shared<const Image>(std::move(img));
}

// The status screen: the game's, with nothing of it left, the windows over it, and the way back.
void statusScreen(const fs::path& dir) {
    Game g(dir / "all");
    for (uint8_t& c : g.world) c = uint8_t(c % 200);
    UiState s;
    s.status.shown = true;
    s.status.bars = {{{124, 70}, {124, 1}, {124, 14}, {159, 35}, {124, 35}, {0, 0}}};
    s.status.chosen = 1;
    check(g.layer.shows(s) && g.layer.showsAll(s), "status: shown here");
    const Pixels px = g.show(s);
    const int left = (CW - 1600) / 2;
    bool black = true;
    for (int y = 0; y < CH; ++y)
        for (int x = 0; x < CW; ++x)
            if (x < left || x >= left + 1600) black &= px[size_t(y * CW + x)] == 0xFF000000;
    check(black, "status: nothing beside it");
    check(count(px, BAR) == (350 + 5 + 70 + 175 + 175) * 36 && count(px, MARK) == 135 * 298 &&
              count(px, STATUS) + count(px, BAR) + count(px, MARK) == 1600 * 1200,
              "status: sheet, bars and mark, and nothing of the old one");
    hand(g, s, 150, 100);
    const Pixels with = g.show(s);
    check(count(with, HAND) == 80 * 96 && count(with, argbColours(g.pal)[Game::OLD_HAND]) == 0,
          "status: the hand on top");
    // A window over it.
    SlotList slots{};
    SaveMenu menu;
    menu.open(true);
    UiState covered = s;
    covered.status.chosen = -1;
    covered.saves = saveWindow(menu, slots, {});
    Pixels over = g.show(covered);
    check(count(over, WINDOW) > 20000 && count(over, STATUS) == 0 && count(over, HAND) == 80 * 96,
          "status: the save window over it, itself darker");
    covered.saves = SaveWindow();
    covered.newGame = {true, "Start a new game?", Answer::None};
    over = g.show(covered);
    check(count(over, WINDOW) > 20000 && count(over, STATUS) == 0, "status: and the question");
    check(g.show(s) == with, "status: closed again, as before");
    // F8, resets, a driver that refuses.
    const Pixels classic = g.enlarged(g.classic(s, nullptr));
    g.layer.switchOn(false);
    check(g.show(s) == classic, "status: switched off, the old way");
    g.layer.switchOn(true);
    check(g.show(s) == with, "status: and on again");
    g.layer.devicesReset();
    g.stage.devicesReset();
    check(g.show(s) == with, "status: the same after a reset");
    g.stage.targetsReset();
    g.layer.retry();
    check(g.show(s) == with, "status: and when only the canvas was lost");
    SDL_Texture* const noTarget = SDL_CreateTexture(g.renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                                                    SDL_TEXTUREACCESS_STATIC, 8, 8);
    check(g.show(s, [&] { g.layer.painter().draw({}, noTarget); }) == classic, "status: painting fails, the old one");
    SDL_DestroyTexture(noTarget);
    // The group off alone: the old one, with our window over it.
    Game without(dir / "nostatus");
    without.world = g.world;
    logged.clear();
    covered.newGame.shown = covered.pointer.shown = false;
    check(without.show(covered) == without.enlarged(g.world) && !without.layer.showsAll(covered) && logged.size() == 1,
          "no status-bar.png: the old one");
    covered.newGame.shown = true;
    check(count(without.show(covered), WINDOW) > 20000, "no status-bar.png: the question over it");
    // The windows group off alone: the old window and question take the keys, so they must be seen.
    Game old(dir / "nowindows");
    old.world = g.world;
    s.pointer.shown = false;
    check(count(old.show(s), STATUS) > 100000 && old.layer.showsAll(s),
          "no row-dim.png: the status screen is still ours");
    for (const bool question : {false, true}) {
        UiState asked = s;
        if (question) asked.newGame = {true, "Start a new game?", Answer::None};
        else asked.saves = saveWindow(menu, slots, {});
        const Pixels seen = old.show(asked);
        check(count(seen, argbColours(g.pal)[Game::OLD_WINDOW]) == 304 * 196 * 30 && count(seen, STATUS) == 0,
              std::string("no row-dim.png: the old ") + (question ? "question" : "window") +
              " isn't under the status screen");
        check(!old.layer.showsAll(asked), "no row-dim.png: and that is left for the 8-bit drawing");
    }
    logged.clear();
}

// A save's picture: part of the canvas made small, every pixel of it counted.
void shrunk(const fs::path& dir) {
    Game g(dir / "none");
    Frame f(size_t(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) f[size_t(y * W + x)] = uint8_t(y >= 100 ? (x + y) % 2 * 200 : x < 200 ? 40 : 90);
    SDL_Texture* const canvas = g.stage.drawFrame(f.data(), W, g.pal);
    Image img;
    const bool done = g.stage.shrunk({40 * 5, 0, 320 * 5, 200 * 6}, 320, 200, img);
    check(done && img.w == 320 && img.h == 200 && img.rgba.size() == 320 * 200 * 4, "a small picture of the canvas");
    if (!done) return;
    auto at = [&](int x, int y) { return img.rgba.data() + (y * 320 + x) * 4; };
    bool even = true;
    long sum = 0;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 320; ++x) {
            const uint8_t* const c = at(x, y);
            even &= c[3] == 255 && (y >= 98 || (x > 157 && x < 162) ||
                                    (c[0] == (x < 160 ? 40 : 90) && c[2] == 255 - c[0]));
            if (y >= 102) sum += c[0];
        }
    check(even, "its places and colours");
    check(sum / (320 * 98) >= 98 && sum / (320 * 98) <= 102, "a fine pattern comes out in between");
    // Smaller than the pattern: each pixel is a bit of both colours, not one of them.
    const bool tiny = g.stage.shrunk({0, 600, 384 * 5, 600}, 128, 20, img);
    bool mixed = tiny;
    for (size_t k = 0; tiny && k < img.rgba.size(); k += 4) mixed &= img.rgba[k] >= 60 && img.rgba[k] <= 140;
    check(mixed, "every pixel of it counts");
    // The canvas is what it was.
    Pixels px(size_t(CW) * CH);
    SDL_SetRenderTarget(g.renderer.get(), canvas);
    SDL_RenderReadPixels(g.renderer.get(), nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), CW * 4);
    SDL_SetRenderTarget(g.renderer.get(), nullptr);
    check(px == g.enlarged(f), "and the canvas stays");
    g.stage.targetsReset();
    g.stage.devicesReset();
    check(!g.stage.shrunk({0, 0, 1600, 1200}, 320, 200, img), "nothing drawn yet: none");
}

// The save window and the question: above everything but the hand, with nothing of the old ones.
void windows(const fs::path& dir) {
    Game g(dir / "all");
    const auto argb = argbColours(g.pal);
    const uint32_t old = argb[Game::OLD_WINDOW], bubbles = argb[Game::BUBBLE], small = 0xFFFA0BFA;
    for (uint8_t& c : g.world) c = uint8_t(c % 200 == Game::BUBBLE ? 0 : c % 200);
    SlotList slots{};
    slots[QUICK].used = slots[SLOT1 + 1].used = true;
    SlotPictures pictures;
    pictures[QUICK] = plain(11);
    SaveMenu menu;
    menu.open(true);
    menu.input(MenuInput::Down, slots);
    for (const auto view : {UiState::View::None, UiState::View::Panel, UiState::View::Pad})
        for (const int kind : {0, 1, 2}) {  // the window, its question, the other question
            const std::string what = "windows, view " + std::to_string(int(view)) + ", " + std::to_string(kind) + ": ";
            UiState s = view == UiState::View::None ? UiState() : play(view);
            bubble(g);
            if (menu.confirming()) menu.input(MenuInput::Back, slots);
            if (kind == 1) menu.input(MenuInput::Confirm, slots);
            if (kind < 2) s.saves = saveWindow(menu, slots, pictures);
            else s.newGame = {true, "Start a new game?", Answer::None};
            check(g.layer.shows(s) && (view != UiState::View::None || g.layer.showsAll(s)), what + "shown here");
            const Pixels noHand = g.show(s);
            check(g.drawnWithout == std::vector<bool>{true} && count(noHand, old) == 0,
                  what + "nothing of the old one");
            check(count(noHand, bubbles) == 0 && count(noHand, argb[203]) == 0 && count(noHand, HD) > 1000,
                  what + "above what the game drew, and that darker");
            check((count(noHand, WINDOW) > 20000) && (kind != 0 || count(noHand, small) > 150 * 95),
                  what + "sheet and picture");
            hand(g, s, 150, 100);
            const Pixels px = g.show(s);
            check(count(px, HAND) == 80 * 96 && count(px, argb[Game::OLD_HAND]) == 0, what + "the hand on top");
            const Pixels classic = g.enlarged(g.classic(s, nullptr));
            check(count(classic, old) > 100000, what + "the old one");
            const int made = g.layer.painter().made();
            for (int k = 0; k < 3; ++k) check(g.show(s) == px, what + "the same in the next frame");
            check(g.layer.painter().made() == made, what + "with nothing made again");
            g.layer.switchOn(false);
            check(g.show(s) == classic, what + "switched off: the old way");
            g.layer.switchOn(true);
            check(g.show(s) == px, what + "and on again");
            g.layer.devicesReset();
            g.stage.devicesReset();
            check(g.show(s) == px, what + "the same after a reset");
            g.stage.targetsReset();
            g.layer.retry();
            check(g.show(s) == px, what + "and when only the canvas was lost");
            SDL_Texture* const noTarget = SDL_CreateTexture(g.renderer.get(), SDL_PIXELFORMAT_ARGB8888,
                                                            SDL_TEXTUREACCESS_STATIC, 8, 8);
            check(g.show(s, [&] { g.layer.painter().draw({}, noTarget); }) == classic,
                  what + "painting fails: the old frame");
            g.layer.retry();
            SDL_DestroyTexture(noTarget);
            g.onTop.pointer.clear();
        }
    // Opened again and again, with the pictures read anew each time: the old ones' textures go.
    std::fill(g.onTop.overlays.begin(), g.onTop.overlays.end(), int16_t(-1));
    g.onTop.speech = false;
    if (menu.confirming()) menu.input(MenuInput::Back, slots);
    size_t most = 0, first = 0;
    for (int k = 0; k < 40; ++k) {
        for (auto& p : pictures) p = plain(uint8_t(k));
        UiState s;
        s.saves = saveWindow(menu, slots, pictures);
        g.show(s);
        if (k == 1) first = g.layer.painter().textures();
        most = std::max(most, g.layer.painter().textures());
        if (k % 2) {  // closed for a moment
            pictures = {};
            g.show(play(UiState::View::Panel));
        }
    }
    check(first > 0 && most <= first + 60, "windows: textures don't pile up");  // the panel's are among them
    const size_t withWindow = g.layer.painter().textures();
    pictures = {};
    g.show(play(UiState::View::Panel));
    check(g.layer.painter().textures() <= withWindow, "windows: closed, its pictures go");

    // The group off alone.
    Game without(dir / "nowindows");
    without.world = g.world;
    logged.clear();
    UiState s;
    for (auto& p : pictures) p = plain(11);
    s.saves = saveWindow(menu, slots, pictures);
    hand(without, s, 150, 100);
    const Pixels px = without.show(s);
    check(count(px, argb[Game::OLD_WINDOW]) == 304 * 196 * 30 - 80 * 96 && count(px, WINDOW) == 0 &&
          !without.layer.showsAll(s),
          "no row-dim.png: the old window, whole");
    check(count(px, HAND) == 80 * 96 && logged.size() == 1, "no row-dim.png: our hand over it, one line in the log");
    logged.clear();
}

// One group off: its part the old way, the note below the 8-bit calendar.
void mixed(const fs::path& dir) {
    Game g(dir / "noseason");
    logged.clear();
    UiState state = both();
    UiState calendar = state;
    calendar.saved = false;
    check(g.classic(state, &g.layer) == g.classic(calendar, nullptr), "no emblem: only the calendar is 8-bit");
    const Pixels px = g.show(state), old = g.enlarged(g.classic(calendar, nullptr));
    bool top = true;
    for (int y = 0; y < 20 * 6; ++y)
        for (int x = 0; x < CW; ++x) top &= px[size_t(y * CW + x)] == old[size_t(y * CW + x)];
    check(top && count(px, HD) > 1000, "no emblem: the note clear of the 8-bit calendar");
    check(logged.size() == 1, "no emblem: one line in the log");
}

}  // namespace

int main(int argc, char** argv) {
    const char* const chosen = std::getenv("RH_UI_FONT");
    const std::string path = chosen ? chosen : argc > 1 ? argv[1] : "";
    std::ifstream in(fs::u8path(path), std::ios::binary);
    const png::Bytes font{std::istreambuf_iterator<char>(in), {}};
    const fs::path dir = "uilayer_test_packs";
    fs::remove_all(dir);
    png::save(dir / "none/icons/00.png", solid(80, 96));
    classic(dir);
    shrunk(dir);
    if (font.empty()) {
        std::printf("SKIPPED: the high-resolution checks need a font (%s)\n",
                    path.empty() ? "set RH_UI_FONT" : ("can't read " + path).c_str());
    } else {
        for (const char* name : {"all", "noseason"}) {
            png::save(dir / name / "ui/font.ttf", font);
            png::save(dir / name / "ui/slip.png", solid(240, 60));
            for (int s = 0; s < 4; ++s)
                if (s != 2 || std::string(name) == "all")
                    png::save(dir / name / ("ui/season-" + std::to_string(s) + ".png"), solid(44, 44));
            for (const char* hand : {"ui/pointer.png", "ui/pointer-green.png"})
                png::save(dir / name / hand, solid(80, 96));
            png::save(dir / name / "ui/scroll.png", solid(400, 100, SCROLL_GREEN));
            png::save(dir / name / "ui/tail.png", solid(40, 200, TAIL_GREEN));
        }
        for (const char* name : {"all", "nopanel", "nopad", "nopointer", "nospeech", "nowindows", "nostatus"}) {
            png::save(dir / name / "ui/font.ttf", font);
            const std::string off = name;
            for (const UiPiece& p : uiPieces()) {
                const auto in = [&](UiGroup g) {
                    return std::find(p.groups.begin(), p.groups.end(), g) != p.groups.end();
                };
                if ((off == "nopanel" && p.name == "panel") || (off == "nopad" && p.name == "tab-on") ||
                    (off == "nopointer" && p.name == "pointer-green") || (off == "nospeech" && p.name == "scroll") ||
                    (off == "nowindows" && p.name == "row-dim") || (off == "nostatus" && p.name == "status-bar"))
                    continue;
                const uint8_t green = in(UiGroup::Pointer) ? 50 : p.name == "panel" ? 100
                                    : p.name == "scroll" ? SCROLL_GREEN
                                    : p.name == "tail" ? TAIL_GREEN : p.name == "window" ? WINDOW_GREEN
                                    : p.name == "status" ? STATUS_GREEN
                                    : p.name == "status-bar" ? BAR_GREEN : p.name == "status-on" ? MARK_GREEN : 0;
                png::save(dir / name / ("ui/" + p.name + ".png"),
                          solid(p.w, p.h, green, p.name == "panel" ? 285 : p.name == "frame" ? 0 : 9999));
            }
        }
        layered(dir);
        mixed(dir);
        panelAndPointer(dir);
        oneOff(dir);
        faces(dir);
        speech(dir);
        captions(dir);
        windows(dir);
        statusScreen(dir);
    }
    fs::remove_all(dir);
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
