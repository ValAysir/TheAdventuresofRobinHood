// How the high-resolution interface fits together with the 8-bit drawing
// (src/uilayer.h, as original.cpp uses it): what the 8-bit drawing leaves out,
// what goes back on top, and the way back when painting fails. Needs no game
// data, but a TrueType font (first argument, or RH_UI_FONT in the environment);
// without one those checks are skipped, and it says so.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <SDL.h>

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

png::Bytes solid(int w, int h) {
    png::Bytes px;
    for (int k = 0; k < w * h; ++k)
        for (int v : {250, 0, 250, 255}) px.push_back(uint8_t(v));  // a colour the palette lacks
    return png::encode(w, h, 8, 6, px);
}
constexpr uint32_t HD = 0xFFFA00FA;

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
    std::vector<int16_t> overlays = std::vector<int16_t>(size_t(W) * H, -1);
    Frame world = Frame(size_t(W) * H);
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
        drawNotes(f.data(), W, pal, overlays, state, without);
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
        SDL_Texture* const canvas = layer.show(stage, {W, pal, overlays, {255, 255, 255, 255}}, state, drawRest);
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
    for (const int y : {3, 8, 30}) g.overlays[size_t(y * W + W - 20)] = 77;
    f = g.classic(state, nullptr);
    check(f[size_t(8 * W + W - 20)] == 77 && f[size_t(30 * W + W - 20)] == 77 && !changed(W - 20, 3),
          "the game's own drawing goes back over the boxes, and only there");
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

    // Speech and pointer: over the slips, whole pixels, everywhere.
    const auto argb = argbColours(g.pal);
    for (int y = 0; y < 40; ++y) g.overlays[size_t(y * W + W - 30)] = g.overlays[size_t(y * W + W - 60)] = 9;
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
    std::fill(g.overlays.begin(), g.overlays.end(), int16_t(-1));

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
        }
        layered(dir);
        mixed(dir);
    }
    fs::remove_all(dir);
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
