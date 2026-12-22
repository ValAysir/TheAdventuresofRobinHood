// Runs the real game, unseen and as fast as it goes, to its live view and
// draws it there with SceneDraw: one pixel of every 5x6 block must be what the
// classic renderer paints for the same moment.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "assets.h"
#include "recomp/machine.h"
#include "scene.h"
#include "scenedraw.h"
#include "video.h"
#include "widescreen.h"

using namespace rh;
using recomp::Machine;

namespace {

constexpr int WIDTH = 426, H = 200;
constexpr int CANVAS_W = WIDTH * SX, CANVAS_H = H * SY;
int fails = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++fails;
}

struct DestroyRenderer { void operator()(SDL_Renderer* r) const { SDL_DestroyRenderer(r); } };
struct FreeSurface { void operator()(SDL_Surface* s) const { SDL_FreeSurface(s); } };

// The canvas as ARGB values; empty if there is none.
std::vector<uint32_t> readCanvas(SDL_Renderer* renderer, SDL_Texture* canvas) {
    std::vector<uint32_t> px;
    if (!canvas) return px;
    px.resize(size_t(CANVAS_W) * CANVAS_H);
    const bool ok = SDL_SetRenderTarget(renderer, canvas) == 0 &&
                    SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), CANVAS_W * 4) == 0;
    SDL_SetRenderTarget(renderer, nullptr);
    if (!ok) px.clear();
    return px;
}

class Test {
public:
    explicit Test(const DataDir& dir) : frame_(loadPicture(dir, "SCREEN.GFX")), wide_(frame_) {
        surface_.reset(SDL_CreateRGBSurfaceWithFormat(0, 320, 200, 32, SDL_PIXELFORMAT_ARGB8888));
        renderer_.reset(SDL_CreateSoftwareRenderer(surface_.get()));
        stage_ = std::make_unique<SceneDraw>(renderer_.get());
        wide_.setSmoothScroll(false);
    }

    // Called by the game 60 times a (virtual) second.
    void frontend(Machine& m) {
        if (++frames_ > 20000) {
            check(false, "the game reaches its live view");
            m.requestQuit();
            return;
        }
        std::copy_n(m.vram(), screen_.size(), screen_.begin());
        layout_ = wide_.prepare(m, screen_.data(), WIDTH, 1.0f / 60);
        // Clicks lead through the title and the opening pictures.
        const bool press = !layout_.world && frames_ % 30 == 10, release = m.mouse().left && frames_ % 30 == 14;
        if (press || release) {
            m.mouse().left = press;
            m.mouseChanged(true, press, release, false, false);
        }
        if (!layout_.world) return;
        if (++live_ % 30 == 0 && layout_.scrollFx == layout_.scrollX && layout_.scrollFy == layout_.scrollY)
            compareWithClassic(m);
        if (live_ == 450) wide_.setLook(1, -1);  // the rest of the pictures with the world shifted
        if (live_ == 900) m.requestQuit();
    }

    void finish() {
        std::printf("%d pictures compared, %d with the view shifted\n", compared_, shifted_);
        check(compared_ >= 20 && shifted_ >= 5, "enough pictures compared");
    }

private:
    void compareWithClassic(Machine& m) {
        std::vector<uint8_t> classic(size_t(WIDTH) * H);
        wide_.paint(m, screen_.data(), classic.data());
        const std::vector<uint32_t> got = draw(m, m.palette());
        ++compared_;
        shifted_ += layout_.scrollX != 0;
        check(!got.empty(), "the scene is drawn");
        if (got.empty()) return;
        const auto argb = argbColours(m.palette());
        int diff = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < WIDTH; ++x)
                diff += got[size_t(y * SY * CANVAS_W + x * SX)] != argb[classic[size_t(y * WIDTH + x)]];
        if (diff) std::printf("live frame %d: %d pixels differ\n", live_, diff);
        check(diff == 0, "the scene looks like the classic picture");
    }

    std::vector<uint32_t> draw(Machine& m, const Palette& pal) {
        const recomp::ViewSnapshot& s = m.viewSnapshot();
        const SDL_Point origin = SceneDraw::viewOrigin(layout_);
        return draw(m, pal, buildScene(s, restPoses(s), m.memory(), {WIDTH, origin.x, origin.y, true}));
    }

    std::vector<uint32_t> draw(Machine& m, const Palette& pal, const std::vector<Piece>& pieces) {
        // What the UI covers comes out the same on two different backgrounds.
        std::vector<uint8_t> ui(size_t(WIDTH) * H, 0), other(ui.size(), 255), mask(ui.size());
        wide_.paintOverlays(ui.data(), screen_.data());
        wide_.paintOverlays(other.data(), screen_.data());
        for (size_t k = 0; k < mask.size(); ++k) mask[k] = ui[k] == other[k];
        return readCanvas(renderer_.get(), stage_->draw(m, pieces, layout_, wide_.viewExtras(), frame_, pal,
                                                        ui.data(), mask.data()));
    }

    Picture frame_;
    Widescreen wide_;
    std::unique_ptr<SDL_Surface, FreeSurface> surface_;
    std::unique_ptr<SDL_Renderer, DestroyRenderer> renderer_;
    std::unique_ptr<SceneDraw> stage_;
    std::vector<uint8_t> screen_ = std::vector<uint8_t>(320 * H);
    Widescreen::Layout layout_;
    int frames_ = 0, live_ = 0, compared_ = 0, shifted_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: scenedraw_test DATA_DIR"); return 2; }
    const DataDir dir(argv[1]);
    Test test(dir);
    recomp::MachineOptions options;
    options.sound = false;
    Machine machine(dir, "scenedraw_test_saves", 'E', [&](Machine& m) { test.frontend(m); }, options);
    machine.setTurbo(true);
    machine.run();
    test.finish();
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
