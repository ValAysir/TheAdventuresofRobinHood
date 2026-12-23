// Runs the real game, unseen and as fast as it goes, to its live view and
// draws it there with SceneDraw: one pixel of every 5x6 block must be what the
// classic renderer paints for the same moment, and that must show no difference
// from the game's own view, in a crowd standing on one spot too. Then flat ground, which must hide
// the backdrop completely, and a few pieces by hand, with art packs: what they
// replace, fades, seasons, resets and loading bit by bit.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "artpack.h"
#include "glide.h"
#include "assets.h"
#include "png_writer.h"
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

// While `refuse` is on, SDL gets no memory for anything as large as an HD piece.
bool refuse = false;
SDL_malloc_func sdlMalloc;
void* SDLCALL testMalloc(size_t size) { return refuse && size >= 80 * 96 * 4 ? nullptr : sdlMalloc(size); }

void hookMalloc() {
    SDL_calloc_func calloc;
    SDL_realloc_func realloc;
    SDL_free_func free;
    SDL_GetMemoryFunctions(&sdlMalloc, &calloc, &realloc, &free);
    SDL_SetMemoryFunctions(testMalloc, calloc, realloc, free);
}

// The canvas as ARGB values; empty if there is none.
std::vector<uint32_t> readCanvas(SDL_Renderer* renderer, SDL_Texture* canvas, int canvasW = CANVAS_W) {
    std::vector<uint32_t> px;
    if (!canvas) return px;
    px.resize(size_t(canvasW) * CANVAS_H);
    const bool ok = SDL_SetRenderTarget(renderer, canvas) == 0 &&
                    SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), canvasW * 4) == 0;
    SDL_SetRenderTarget(renderer, nullptr);
    if (!ok) px.clear();
    return px;
}

// An HD piece's pixel at x, y: every one different, some see-through.
std::array<uint8_t, 4> hdPixel(int x, int y, int seed) {
    return {uint8_t(x), uint8_t(y), uint8_t(seed + x / 256 + y / 256 * 8), uint8_t((x / 8 + y / 8) % 4 ? 255 : 0)};
}

png::Bytes hdPng(int w, int h, int seed) {
    png::Bytes px;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (uint8_t v : hdPixel(x, y, seed)) px.push_back(v);
    return png::encode(w, h, 8, 6, px);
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
        const uint32_t icons = uint32_t(m.ds16(0x2174)) * 16 + m.ds16(0x2172);
        lifter_.lift(m.memory() + Machine::CODE_SEG * 16, icons ? m.memory() + icons : nullptr, screen_.data());
        layout_ = wide_.prepare(m, screen_.data(), WIDTH, 1.0f / 60, lifter_.lifted());
        // Clicks lead through the title and the opening pictures.
        const bool press = !layout_.world && frames_ % 30 == 10, release = m.mouse().left && frames_ % 30 == 14;
        if (press || release) {
            m.mouse().left = press;
            m.mouseChanged(true, press, release, false, false);
        }
        if (!layout_.world) return;
        if (++live_ > 900) return;  // done: the game is about to stop
        checkView(m);
        if (live_ % 150 == 0 && live_ < 900) joinCrowd(m);
        if (live_ % 30 == 0 && layout_.scrollFx == layout_.scrollX && layout_.scrollFy == layout_.scrollY)
            compareWithClassic(m);
        if (live_ == 450) wide_.setLook(1, -1);  // the rest of the pictures with the world shifted
        if (live_ == 900) {
            seams(m);
            artPacks(m);
            inBetweens(m);
            headings(m);
            asking(m);
            flatFrames(m);
            m.requestQuit();
        }
    }

    void finish() {
        std::printf("%d pictures compared, %d with the view shifted\n", compared_, shifted_);
        check(compared_ >= 20 && shifted_ >= 5, "enough pictures compared");
        check(columns_ > compared_ * 64 * H / 2, "the world where the panel was");
        check(withPointer_ >= 5 && bare_ >= 5, "some with the game's pointer, some with nothing 8-bit over the world");
        std::printf("%d views compared with the game's own, %d with two on one spot, %d of them not by number\n", views_,
                    sameSpot_, notByNumber_);
        check(views_ >= 50 && sameSpot_ >= 20 && notByNumber_ >= 5, "enough views, with two on one spot");
    }

private:
    // Our drawing of the game's 8x8 view is what the game drew. (Anything else
    // would count as extras, painted where the game has people, not we.)
    void checkView(const Machine& m) {
        const recomp::ViewSnapshot& s = m.viewSnapshot();
        if (s.serial == seen_ || s.serial < settled_) return;
        seen_ = s.serial;
        ++views_;
        if (wide_.lastMismatch()) std::printf("view %u: %d pixels differ\n", s.serial, wide_.lastMismatch());
        check(wide_.lastMismatch() == 0, "our drawing of the view is the game's");
        bool tied = false, notByNumber = false;
        for (size_t i = 0; i < s.chars.size(); ++i)
            for (size_t j = 0; j < i; ++j) {
                const auto &a = s.chars[j], &b = s.chars[i];
                if (!a.inView || !b.inView || a.frame == 0xFFFF || b.frame == 0xFFFF || a.wx != b.wx || a.wy != b.wy ||
                    a.height != b.height)
                    continue;
                tied = true;
                notByNumber |= a.order > b.order;
            }
        sameSpot_ += tied;
        notByNumber_ += notByNumber;
    }

    // Take Robin, and so the camera, to villagers who start in pairs on one spot;
    // to others each time, as the order in a pair depends on who else is in view.
    void joinCrowd(Machine& m) {
        const auto& chars = m.viewSnapshot().chars;
        std::vector<size_t> doubles;
        for (size_t i = 0; i < chars.size(); ++i)
            if (chars[i].wx < 512 && chars[i].frame != 0xFFFF &&  // some wait off the map
                std::any_of(chars.begin(), chars.begin() + std::ptrdiff_t(i), [&](const auto& c) {
                    return c.frame != 0xFFFF && c.wx == chars[i].wx && c.wy == chars[i].wy;
                }))
                doubles.push_back(i);
        check(!doubles.empty(), "there are villagers on one spot");
        if (doubles.empty()) return;
        const auto& to = chars[doubles[size_t(visits_++) % doubles.size()]];
        const int robin = m.ds16(0x0004), x = to.wx - 16, y = to.wy;
        m.setByte(uint16_t(0x0009 + 2 * robin), uint8_t(x));
        m.setByte(uint16_t(0x000A + 2 * robin), uint8_t(x >> 8));
        m.setByte(uint16_t(0x0059 + 2 * robin), uint8_t(y));
        m.setByte(uint16_t(0x005A + 2 * robin), uint8_t(y >> 8));
        settled_ = m.viewSnapshot().serial + 2;  // the game may be half way through a view
    }

    void compareWithClassic(Machine& m) {
        ++compared_;
        shifted_ += layout_.scrollX != 0;
        compareWithClassic(m, {false, false});
        compareWithClassic(m, {true, true});  // as when both are drawn in high resolution
        // Where the panel was the world shows: not a pixel of the panel is left.
        std::vector<uint8_t> with(size_t(WIDTH) * H), without(with.size());
        wide_.paint(m, screen_.data(), with.data());
        wide_.paint(m, screen_.data(), without.data(), {true, true});
        int column = 0, pointer = 0;
        for (size_t k = 0; k < with.size(); ++k) (k % WIDTH < 64 ? column : pointer) += with[k] != without[k];
        columns_ += column;
        const auto& all = wide_.onTop().pointer;
        check(pointer <= int(all.size()), "without the pointer only its own pixels change");
        withPointer_ += pointer > 50;
        bare_ += wide_.onTop().box.w == 0;
    }

    void compareWithClassic(Machine& m, Widescreen::Without without) {
        std::vector<uint8_t> classic(size_t(WIDTH) * H);
        wide_.paint(m, screen_.data(), classic.data(), without);
        without_ = without;
        const std::vector<uint32_t> got = draw(m, m.palette());
        without_ = {};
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

    using Pixels = std::vector<uint32_t>;

    // A finished 8-bit frame on the canvas, and the game's own overlays once more over a part of it.
    void flatFrames(Machine& m) {
        const Palette pal = m.palette();
        const auto argb = argbColours(pal);
        for (const int w : {320, 640, WIDTH}) {
            std::vector<uint8_t> frame(size_t(w) * H);
            for (size_t k = 0; k < frame.size(); ++k) frame[k] = uint8_t(k * 7 + k / size_t(w));
            std::vector<int16_t> overlays(frame.size(), -1);
            for (size_t k = 0; k < frame.size(); k += 3) overlays[k] = int16_t(255 - k % 256);
            auto differ = [&](const Pixels& got, const SDL_Rect& part) {
                int diff = got.empty();
                for (int y = 0; y < CANVAS_H && !got.empty(); ++y)
                    for (int x = 0; x < w * SX; ++x) {
                        const SDL_Point p{x / SX, y / SY};
                        const size_t k = size_t(p.y * w + p.x);
                        const bool over = SDL_PointInRect(&p, &part) && overlays[k] >= 0;
                        diff += got[size_t(y * w * SX + x)] != argb[over ? size_t(overlays[k]) : frame[k]];
                    }
                return diff;
            };
            auto flat = [&] { return stage_->drawFrame(frame.data(), w, pal); };
            check(differ(readCanvas(renderer_.get(), flat(), w * SX), {}) == 0, "a finished frame on the canvas");
            for (const SDL_Rect part : {SDL_Rect{w - 100, 3, 95, 15}, SDL_Rect{w - 20, -5, 50, 30}}) {
                SDL_Texture* const canvas = flat();
                check(stage_->drawOver(part, overlays, pal), "the overlays are drawn");
                check(differ(readCanvas(renderer_.get(), canvas, w * SX), part) == 0, "overlays in their part only");
            }
            stage_->devicesReset();
        }
        check(!stage_->drawOver({0, 0, 9, 9}, {}, pal), "no canvas, nothing to draw over");
        check(!draw(m, pal).empty(), "and the scene again after it");
    }

    // The pieces alone on the backdrop: no UI, nothing the game drew itself.
    Pixels drawBare(Machine& m, const Palette& pal, const std::vector<Piece>& pieces) {
        const std::vector<uint8_t> none(size_t(WIDTH) * H, 0);
        const std::vector<int16_t> noExtras(wide_.viewExtras().size(), -1);
        return readCanvas(renderer_.get(), stage_->draw(m, pieces, layout_, noExtras, frame_, pal, none.data(),
                                                        none.data()));
    }

    Pixels drawOriginal(Machine& m, const Palette& pal, const std::vector<Piece>& pieces, ArtPack* thenBack) {
        stage_->setArtPack(nullptr);
        const Pixels got = drawBare(m, pal, pieces);
        stage_->setArtPack(thenBack);
        return got;
    }

    // The game opens another season's cubes, as it does before loading them.
    static void openCubes(Machine& m, int n) {
        const std::string name = "CUBES" + std::to_string(n) + ".GFX";
        const recomp::Cpu before = m.cpu();
        std::copy_n(name.c_str(), name.size() + 1, m.memory() + 0xF0000);  // unused BIOS space
        m.cpu().ds = 0xF000;
        m.cpu().dx = 0;
        m.cpu().ax = 0x3D00;
        m.interrupt(m.cpu(), 0x21);
        m.cpu() = before;
    }
    static void newView(Machine& m) { m.hook(m.cpu(), 0x4CC5); }

    // Flat ground in the middle of the map, over a magenta backdrop: none of it
    // may show between the tiles. With the game's art and with HD tiles made as
    // rhassets.py hd-template makes them.
    void seams(Machine& m) {
        newView(m);
        recomp::ViewSnapshot flat = m.viewSnapshot();
        std::array<int, 256> used{};
        for (size_t cell = 0; cell < 64 * 64; ++cell) ++used[flat.map[cell * 4]];
        used[0xFF] = 0;
        const int ground = int(std::max_element(used.begin(), used.end()) - used.begin()), tile = ground % 60;
        for (size_t cell = 0; cell < 64 * 64; ++cell) {
            flat.map[cell * 4] = uint8_t(ground);
            flat.map[cell * 4 + 1] = flat.map[cell * 4 + 2] = 0xFF;
        }
        flat.chars.clear();
        flat.camX = flat.camY = 28;  // far from the edges of the map

        constexpr uint32_t MAGENTA = 0xFFFF00FFu;
        Picture art = frame_;
        std::fill(art.pixels.begin(), art.pixels.end(), uint8_t(255));
        art.palette.rgb[255 * 3] = art.palette.rgb[255 * 3 + 2] = 255;
        art.palette.rgb[255 * 3 + 1] = 0;
        const uint8_t* cube = m.memory() + flat.cubes + tile * 1024;
        check(std::find(cube, cube + 1024, 255) == cube + 1024, "the ground tile doesn't use the test colour");

        const std::filesystem::path top = std::filesystem::temp_directory_path() / "rh scenedraw seam";
        std::filesystem::remove_all(top);
        png::Bytes px;
        for (int y = 0; y < 192; ++y)
            for (int x = 0; x < 160; ++x) {
                const uint8_t c = cube[y / 6 * 32 + x / 5];
                const uint8_t* rgb = &art.palette.rgb[c * 3];
                // A shade off, to tell it from the original.
                for (const int v : {int(rgb[0]), rgb[1] ^ 1, int(rgb[2]), c ? 255 : 0}) px.push_back(uint8_t(v));
            }
        const std::string name = (tile < 10 ? "0" : "") + std::to_string(tile) + ".png";
        png::save(top / "tiles/spring" / name, png::encode(160, 192, 8, 6, px));
        ArtPack pack(top.u8string());
        stage_->setArtBudget(1e9);

        for (const int width : {426, 640}) {
            const Widescreen::Layout real = wide_.prepare(m, screen_.data(), width, 0, lifter_.lifted());
            const std::vector<uint8_t> none(size_t(width) * H, 0);
            const std::vector<int16_t> noExtras(wide_.viewExtras().size(), -1);
            for (const float half : {0.0f, 1.0f, -1.0f}) {  // still, and half a cell step either way
                Widescreen::Layout layout = real;
                layout.scrollFx = half * 8.5f;
                layout.scrollFy = half * 4.5f;
                const SDL_Point origin = SceneDraw::viewOrigin(layout);
                std::vector<Piece> pieces = buildScene(flat, {}, m.memory(), {width, origin.x, origin.y, true});
                auto shot = [&](ArtPack* hd) {
                    stage_->setArtPack(hd);
                    return readCanvas(renderer_.get(),
                                      stage_->draw(m, pieces, layout, noExtras, art, art.palette, none.data(),
                                                   none.data()),
                                      width * SX);
                };
                auto magenta = [&](const Pixels& got) { return std::count(got.begin(), got.end(), MAGENTA); };
                const Pixels original = shot(nullptr), hd = shot(&pack);
                check(!original.empty() && !magenta(original), "no backdrop between the game's ground tiles");
                check(!hd.empty() && !magenta(hd), "no backdrop between HD ground tiles");
                check(hd != original, "the HD tile is the one drawn");
                // And it would be seen: without the tiles around the middle, the
                // backdrop shows. (Tiles overlap, so one alone leaves no hole.)
                pieces.erase(std::remove_if(pieces.begin(), pieces.end(),
                                            [&](const Piece& p) {
                                                return std::abs(p.x + p.w / 2 - width * SX / 2) < 2 * p.w &&
                                                       std::abs(p.y + p.h / 2 - CANVAS_H / 2) < 2 * p.h;
                                            }),
                             pieces.end());
                check(magenta(shot(nullptr)) > 0 && magenta(shot(&pack)) > 0, "a hole in the ground shows");
            }
        }
        check(pack.problems() == 0, "the seam test's tile loads");
        stage_->setArtPack(nullptr);
        wide_.prepare(m, screen_.data(), WIDTH, 0, lifter_.lifted());
        std::filesystem::remove_all(top);
    }

    void artPacks(Machine& m) {
        const std::filesystem::path top = std::filesystem::temp_directory_path() / "rh scenedraw test";
        std::filesystem::remove_all(top);
        png::save(top / "a/tiles/spring/05.png", hdPng(160, 192, 1));
        png::save(top / "a/tiles/summer/05.png", hdPng(160, 192, 2));
        png::save(top / "a/characters/010.png", hdPng(80, 96, 3));
        png::save(top / "a/icons/82.png", hdPng(80, 96, 4));
        png::save(top / "a/characters/012.png", png::encode(80, 96, 8, 6, png::Bytes(80 * 96 * 4, 0)));
        png::save(top / "b/backdrop.png", hdPng(1280, 1200, 5));

        const Palette pal = frame_.palette;
        const std::vector<Piece> pieces = {
            {Piece::Sprite, Art::Cube, 5, 803, 481, 160, 192, false},
            {Piece::Sprite, Art::Man, 10, 300, 300, 80, 96, false},
            {Piece::Sprite, Art::Man, 10, 400, 301, 80, 96, true},
            {Piece::Sprite, Art::Icon, 82, 500, 300, 80, 96, false},
            {Piece::Sprite, Art::Man, 11, 600, 300, 80, 96, false},  // the pack has none
            {Piece::Sprite, Art::Man, 12, 700, 300, 80, 96, false},  // invisible in the pack
        };
        check(m.season() == 0, "a new game starts with the spring tiles");
        newView(m);
        const Pixels bare = drawBare(m, pal, {}), original = drawBare(m, pal, pieces);
        const Pixels one = drawBare(m, pal, {pieces[4]}), invisible = drawBare(m, pal, {pieces[5]});
        if (bare.empty() || original.empty() || one.empty() || invisible.empty()) {
            check(false, "pieces drawn by hand");
            return;
        }
        check(invisible != bare, "the original of the invisible piece can be seen");
        // The same with the HD art in place, tiles with this seed.
        auto withHd = [&](int tileSeed, std::function<uint32_t(uint32_t)> change = {}) {
            Pixels want = one;
            for (size_t i = 0; i < 4; ++i) {
                const Piece& p = pieces[i];
                for (int y = 0; y < p.h; ++y)
                    for (int x = 0; x < p.w; ++x) {
                        const auto c = hdPixel(p.mirrored ? p.w - 1 - x : x, y, i == 0 ? tileSeed : i == 3 ? 4 : 3);
                        const uint32_t v = 0xFF000000u | uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
                        if (c[3]) want[size_t((p.y + y) * CANVAS_W + p.x + x)] = change ? change(v) : v;
                    }
            }
            return want;
        };
        const Pixels spring = withHd(1), summer = withHd(2);

        ArtPack pack((top / "a").u8string());
        stage_->setArtBudget(1e9);
        stage_->setArtPack(&pack);
        check(drawBare(m, pal, pieces) == spring, "HD pieces in their places, the original where there's none");
        check(drawBare(m, pal, pieces) == spring, "and again");
        stage_->setArtPack(nullptr);
        check(drawBare(m, pal, pieces) == original, "switched off: the original picture");
        stage_->setArtPack(&pack);
        check(drawBare(m, pal, pieces) == spring, "switched on again");
        // Everything is read again after a device reset, which a changed file
        // shows, but nothing when only the canvas is lost.
        png::save(top / "a/tiles/spring/05.png", hdPng(160, 192, 2));
        stage_->setArtBudget(0);
        stage_->targetsReset();
        check(drawBare(m, pal, pieces) == spring, "HD pieces stay when only the canvas is lost");
        stage_->setArtBudget(1e9);
        stage_->devicesReset();
        check(drawBare(m, pal, pieces) == summer, "after a device reset");
        png::save(top / "a/tiles/spring/05.png", hdPng(160, 192, 1));
        stage_->devicesReset();
        check(drawBare(m, pal, pieces) == spring, "after another");

        // A restart, after a quick load: the game's art comes from the new
        // machine's memory, but the pack's pieces are kept, so no originals
        // flash by. One file a frame shows what was kept.
        uint8_t* const frame11 = m.memory() + m.viewSnapshot().men + 11 * 256;  // pieces[4], the game's art
        const std::vector<uint8_t> was(frame11, frame11 + 256);
        std::fill_n(frame11, 256, uint8_t(0));
        check(drawBare(m, pal, pieces) == spring, "the game's art is only read along with a new view");
        stage_->setArtBudget(0);
        stage_->machineRestarted();
        const Pixels restarted = drawBare(m, pal, pieces);
        std::copy(was.begin(), was.end(), frame11);
        stage_->machineRestarted();
        check(restarted != spring, "after a restart the game's art is read again");
        check(drawBare(m, pal, pieces) == spring, "after a restart into the same season HD pieces show at once");
        // Into another season: its tiles, never the old ones.
        openCubes(m, 2);
        newView(m);
        stage_->machineRestarted();
        const Pixels other = drawBare(m, pal, pieces);
        check(other != spring, "after a restart into another season the old tiles are gone");
        stage_->devicesReset();
        std::vector<Piece> two = pieces;  // one more tile
        two.push_back(*std::find_if(pieces.begin(), pieces.end(), [](const Piece& p) { return p.art == Art::Cube; }));
        two.back().index = 6;
        drawBare(m, pal, two);
        check(!stage_->complete(), "it knows there are more to come");
        stage_->devicesReset();
        two.back().index = 5;  // whose file takes up the first frame
        const std::vector<Piece> icon = {two.back(), {Piece::Sprite, Art::Icon, 82, 300, 300, 80, 96, false}};
        drawBare(m, pal, icon);
        check(!stage_->complete(), "an icon too");
        drawBare(m, pal, icon);
        check(stage_->complete(), "one more file, and the icon is there");
        stage_->setArtBudget(1e9);
        check(drawBare(m, pal, pieces) == summer, "and the new season's come");
        check(stage_->complete(), "it knows that was all");
        openCubes(m, 0);
        newView(m);
        check(drawBare(m, pal, pieces) == spring, "spring once more");

        // The game's palette, faded and changed.
        const Pixels black = drawBare(m, Palette(), pieces);
        check(std::all_of(black.begin(), black.end(), [](uint32_t c) { return c == 0xFF000000u; }), "fade to black");
        Palette bright = pal, noRed = pal, half = pal;
        for (size_t i = 0; i < 256; ++i) {
            bright.rgb[i * 3] = 255;
            noRed.rgb[i * 3] = 0;
            for (size_t c = 0; c < 3; ++c) half.rgb[i * 3 + c] = uint8_t(pal.rgb[i * 3 + c] / 2);
        }
        auto hdOnly = [&](const Pixels& got, const Pixels& want, int slack) {
            int worst = 0;
            for (size_t k = 0; k < got.size(); ++k)
                if (spring[k] != one[k])  // the HD pieces' own pixels
                    for (int shift : {0, 8, 16})
                        worst = std::max(worst, std::abs(int(got[k] >> shift & 255) - int(want[k] >> shift & 255)));
            return !got.empty() && worst <= slack;
        };
        check(hdOnly(drawBare(m, bright, pieces), spring, 0), "a brighter palette leaves HD art alone");
        check(hdOnly(drawBare(m, noRed, pieces), withHd(1, [](uint32_t c) { return c & 0xFF00FFFFu; }), 0),
              "each channel fades by itself");
        check(hdOnly(drawBare(m, half, pieces), withHd(1, [](uint32_t c) { return c >> 1 & 0x7F7F7Fu; }), 2),
              "half way through a fade");
        check(drawBare(m, pal, pieces) == spring, "the usual palette again: the art's own colours");

        // Seasons: only along with the view they were loaded for.
        openCubes(m, 2);
        check(drawBare(m, pal, pieces) == spring, "still spring while summer loads");
        newView(m);
        check(drawBare(m, pal, pieces) == summer, "summer's tiles");
        stage_->setArtPack(nullptr);
        openCubes(m, 3);
        newView(m);
        check(drawBare(m, pal, pieces) == original, "the season changes while HD art is off");
        stage_->setArtPack(&pack);
        Pixels autumn = spring;  // no autumn tile in the pack: the original
        for (int y = 0; y < 192; ++y)
            for (int x = 0; x < 160; ++x) {
                const size_t k = size_t((481 + y) * CANVAS_W + 803 + x);
                autumn[k] = original[k];
            }
        check(drawBare(m, pal, pieces) == autumn, "an original tile where the season has none");
        openCubes(m, 0);
        newView(m);
        check(drawBare(m, pal, pieces) == spring, "spring again");
        check(pack.problems() == 0, "nothing wrong with the pack");

        // A character the driver refuses gets another try after a restart, a
        // season change in between or not.
        ArtPack again((top / "a").u8string()), andAgain((top / "a").u8string());
        for (const bool seasons : {false, true}) {
            ArtPack* const fresh = seasons ? &andAgain : &again;
            stage_->setArtPack(fresh);
            refuse = true;
            check(drawBare(m, pal, {pieces[1]}) == drawOriginal(m, pal, {pieces[1]}, fresh), "refused: the original");
            refuse = false;
            for (const int n : {2, 0}) {
                if (!seasons) break;
                openCubes(m, n);
                newView(m);
                drawBare(m, pal, {});
            }
            check(drawBare(m, pal, pieces) != spring, "a refused piece isn't tried on every frame");
            stage_->machineRestarted();
            check(drawBare(m, pal, pieces) == spring, "a refused piece is tried again after a restart");
            stage_->setArtPack(nullptr);
        }

        // One file a frame: four files, the invisible one last.
        ArtPack slow((top / "a").u8string());
        stage_->setArtBudget(0);
        stage_->setArtPack(&slow);
        const Pixels first = drawBare(m, pal, pieces);
        check(first != original && first != spring, "the first file after one frame");
        drawBare(m, pal, pieces);
        check(drawBare(m, pal, pieces) != spring, "not all after three");
        check(drawBare(m, pal, pieces) == spring, "all four after four");

        ArtPack leaves((top / "b").u8string());
        stage_->setArtPack(&leaves);
        Pixels want(bare.size());
        for (int y = 0; y < CANVAS_H; ++y)
            for (int x = 0; x < CANVAS_W; ++x) {
                const int at = x - layout_.viewX * SX + 2 * 1280, off = at % 1280;  // mirrored every other time
                const auto c = hdPixel(at / 1280 % 2 ? 1279 - off : off, y, 5);
                want[size_t(y * CANVAS_W + x)] =
                    c[3] ? 0xFF000000u | uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2] : 0xFF000000u;
            }
        check(drawBare(m, pal, {}) == want, "the HD backdrop, black where it's see-through");
        stage_->setArtPack(nullptr);
        std::filesystem::remove_all(top);
    }

    // One character changing from frame 20 to 21, its pictures told apart by colour.
    void inBetweens(Machine& m) {
        const std::filesystem::path top = std::filesystem::temp_directory_path() / "rh scenedraw between";
        std::filesystem::remove_all(top);
        // Left half in one colour, right half in another, to see mirroring.
        auto save = [&](const std::string& name, uint8_t c) {
            png::Bytes px;
            for (int k = 0; k < 80 * 96; ++k)
                for (const uint8_t v : {c, uint8_t(k % 80 < 40 ? 10 : 200), uint8_t(0), uint8_t(255)}) px.push_back(v);
            png::save(top / name, png::encode(80, 96, 8, 6, px));
        };
        constexpr int FROM = 100, TO = 200;  // red of the key frames; in-between n has n
        for (const char* pack : {"full", "keys", "from only", "to only", "none"}) {
            const std::string p = pack, chars = p + "/characters/";
            if (p != "to only" && p != "none") save(chars + "020.png", FROM);
            if (p != "from only" && p != "none") save(chars + "021.png", TO);
            for (int n = 1; n <= 5 && p != "keys"; ++n) save(chars + "020-021/" + std::to_string(n) + ".png", uint8_t(n));
        }
        save("full/characters/021-020/1.png", 50);
        save("full/tiles/spring/05.png", 1);  // the wrong size
        save("keys/tiles/spring/05.png", 1);
        save("old only/tiles/spring/05.png", 1);
        save("old only/characters/020.png", FROM);
        save("step/tiles/spring/05.png", 1);
        save("step/characters/020.png", FROM);
        save("step/characters/021.png", TO);
        save("step/characters/021-021/1.png", 61);
        for (int k = 20; k < 23; ++k) save("three/characters/0" + std::to_string(k) + ".png", uint8_t(k));
        for (const char* p : {"steps", "steps alone", "no steps"}) {
            const std::string chars = std::string(p) + "/characters/";
            if (std::string(p) != "steps alone") save(chars + "021.png", TO);
            save(chars + "020-021/1.png", 1);
            if (std::string(p) == "no steps") continue;
            save(chars + "021-021/1.png", 61);
            save(chars + "021-021/2.png", 62);
        }

        const Palette pal = frame_.palette;
        auto man = [](int index, bool mirrored, int from = -1, double progress = 1) {
            return Piece{Piece::Sprite, Art::Man, index, 300, 300, 80, 96, mirrored, from, progress};
        };
        // The red of the picture shown, if it is one whole picture the right way round; else -1.
        auto shown = [&](const Pixels& got, bool mirrored) {
            if (got.empty()) return -1;
            const uint32_t red = got[size_t(300 * CANVAS_W + 300)] >> 16 & 255;
            for (int y = 0; y < 96; ++y)
                for (int x = 0; x < 80; ++x) {
                    const uint32_t green = (x < 40) != mirrored ? 10 : 200;
                    if (got[size_t((300 + y) * CANVAS_W + 300 + x)] != (0xFF000000u | red << 16 | green << 8)) return -1;
                }
            return int(red);
        };
        auto show = [&](const Piece& p) { return shown(drawBare(m, pal, {p}), p.mirrored); };

        openCubes(m, 0);
        newView(m);
        ArtPack full((top / "full").u8string()), keys((top / "keys").u8string());
        stage_->setArtBudget(1e9);
        stage_->setArtPack(&full);
        for (const bool mirrored : {false, true}) {
            const std::pair<double, int> want[] = {{0, FROM}, {0.16, FROM}, {0.17, 1}, {0.34, 2},
                                                   {0.5, 3},  {0.67, 4},    {0.84, 5}, {0.999, 5}, {1, TO}};
            for (const auto& [progress, red] : want)
                check(show(man(21, mirrored, 20, progress)) == red, "the right picture for the progress");
            check(show(man(20, mirrored, 21, 0.49)) == TO && show(man(20, mirrored, 21, 0.51)) == 50,
                  "the way back has its own picture");
            check(show(man(21, mirrored)) == TO, "no change: the frame itself");
            check(show(man(21, mirrored, 19, 0.1)) == TO, "no folder for the change: straight to the new frame");
        }
        const Piece changing = man(21, false, 20, 0.5), icon{Piece::Sprite, Art::Icon, 21, 300, 300, 80, 96, false, 20, 0.5};
        check(drawBare(m, pal, {icon}) == drawOriginal(m, pal, {icon}, &full), "icons have none");
        check(drawOriginal(m, pal, {changing}, &full) == drawOriginal(m, pal, {man(21, false)}, &full),
              "switched off: straight to the original new frame");
        stage_->setArtBudget(0);
        check(show(changing) == 3, "switched on again: still there");
        stage_->targetsReset();
        stage_->machineRestarted();
        check(show(changing) == 3, "still there after a restart");
        openCubes(m, 2);
        newView(m);
        check(show(changing) == 3, "and in another season");
        openCubes(m, 0);
        newView(m);

        // One file a frame: what is in view, then the in-betweens in order.
        stage_->devicesReset();
        const Piece tile{Piece::Sprite, Art::Cube, 5, 900, 700, 160, 192, false};
        auto step = [&](double progress) {
            return shown(drawBare(m, pal, {tile, man(21, false, 20, progress)}), false);
        };
        check(step(0.17) == -1, "first the (bad) tile: nothing for the character yet");
        check(step(0.17) == TO, "the only one of the two key frames that is there");
        check(step(0.17) == FROM, "then the nearest one");
        check(step(0.17) == 1, "then the first in-between");
        check(step(0.34) == 2, "the second");
        check(step(0.84) == 5, "the fifth, as it is due");
        check(step(0) == FROM && step(0.67) == 4, "the third when none is due, the fourth");
        check(step(0.5) == 3, "the third was there");

        // For somebody near they load with nothing in view, and are kept: the files can go.
        ArtPack again((top / "full").u8string());
        stage_->setArtPack(&again);
        drawBare(m, pal, {});
        check(stage_->artBytes() == 0, "nobody about: nothing is loaded");
        for (int k = 1; k <= 8; ++k) {
            stage_->setCast({{20, 21}}, 0.02);
            drawBare(m, pal, {});
            check(stage_->artBytes() == size_t(k) * 80 * 96 * 4, "one picture a frame");
        }
        std::filesystem::remove_all(top / "full/characters/020-021");
        std::filesystem::remove_all(top / "full/characters/021-020");
        check(show(changing) == 3, "loaded with nothing in view");
        for (int k = 0; k < 6; ++k) drawBare(m, pal, {changing});
        check(again.problems() == 0, "and not read again");

        // Refused by the driver: the nearest frame, the rest of the pack goes on, and a restart tries again.
        ArtPack from((top / "from only").u8string()), to((top / "to only").u8string());
        stage_->setArtBudget(1e9);
        for (const bool haveFrom : {true, false}) {
            const int red = haveFrom ? FROM : TO;
            stage_->setArtPack(haveFrom ? &from : &to);
            stage_->setArtBudget(0);
            check(show(changing) == red, "one file: the key frame");
            refuse = true;
            check(show(man(21, false, 20, 0.3)) == red && show(man(21, false, 20, 0.7)) == red,
                  "never the original if one of the two frames has an HD picture");
            refuse = false;
            stage_->setArtBudget(1e9);
            check(show(changing) == red, "refused in-betweens aren't tried on every frame");
            stage_->machineRestarted();
            check(show(changing) == 3, "but again after a restart");
        }
        // Neither frame painted: the game's own at the ends.
        ArtPack none((top / "none").u8string());
        stage_->setArtPack(&none);
        const Pixels start = drawBare(m, pal, {man(21, false, 20, 0.1)}), middle = drawBare(m, pal, {changing});
        check(start == drawOriginal(m, pal, {man(20, false)}, &none) && shown(middle, false) == 3,
              "in-betweens of two frames with the original art");

        // A step without a change of frame.
        auto stepping = [&](double step, bool mirrored = false, int from = -1, double progress = 1) {
            Piece p = man(21, mirrored, from, progress);
            p.step = step;
            return p;
        };
        ArtPack steps((top / "steps").u8string()), alone((top / "steps alone").u8string());
        ArtPack without((top / "no steps").u8string());
        stage_->setArtPack(&steps);
        for (const bool mirrored : {false, true}) {
            const std::pair<double, int> want[] = {{0, TO},    {0.3, TO},  {0.34, 61}, {0.6, 61},
                                                   {0.67, 62}, {0.99, 62}, {1, TO}};
            for (const auto& [step, red] : want)
                check(show(stepping(step, mirrored)) == red, "the right picture for the step");
        }
        check(show(stepping(0.4, false, 20, 0.9)) == 61, "a step takes over from a change that is nearly done");
        check(show(stepping(1, false, 20, 0.6)) == 1, "a change without a step");
        stage_->setArtPack(&alone);
        const Pixels before = drawBare(m, pal, {stepping(0.1)}), during = drawBare(m, pal, {stepping(0.4)});
        check(before == drawOriginal(m, pal, {man(21, false)}, &alone) && shown(during, false) == 61,
              "a step's pictures without the frame's own");
        stage_->setArtPack(&without);
        for (const double step : {0.0, 0.4, 0.9})
            check(show(stepping(step)) == TO && show(stepping(step, false, 20, 0.5)) == 1,
                  "without a folder for the step all is as before");

        // The new frame isn't in yet, and there is no folder for the change: the old one stays, not the original.
        std::vector<std::unique_ptr<ArtPack>> opened;  // a pack must outlive the next one's start
        for (const char* name : {"keys", "old only"})
            for (const bool over : {false, true}) {
                opened.push_back(std::make_unique<ArtPack>((top / name).u8string()));
                ArtPack& pack = *opened.back();
                stage_->setArtBudget(0);
                stage_->setArtPack(&pack);
                check(show(man(20, false)) == FROM, "the old frame");
                Piece p = over ? man(21, true) : man(21, true, 20, 0.6);
                p.before = 20;
                const Pixels got = drawBare(m, pal, {tile, p});  // the bad tile takes this frame's time
                if (pack.hasMan(21)) {
                    check(shown(got, true) == FROM && stage_->waiting() == 0, "the old frame until the new one is in");
                    check(show(p) == TO, "then the new one");
                } else {
                    check(got == drawOriginal(m, pal, {tile, p}, &pack), "the pack has no new frame: the original");
                }
                stage_->setArtPack(nullptr);
            }

        // The same while a step plays that has pictures, none of them in yet.
        opened.push_back(std::make_unique<ArtPack>((top / "step").u8string()));
        stage_->setArtPack(opened.back().get());
        check(show(man(20, false)) == FROM, "the old frame, before a step");
        Piece stepped = man(21, false);
        stepped.step = 0.6;
        stepped.before = 20;
        check(shown(drawBare(m, pal, {tile, stepped}), false) == FROM, "it stays while the step's pictures load");
        check(show(stepped) == TO && show(stepped) == 61, "then the new frame, then the step's own");

        // After the driver refused one, the rest won't come: the original, not the old frame for good.
        opened.push_back(std::make_unique<ArtPack>((top / "three").u8string()));
        stage_->setArtPack(opened.back().get());
        check(show(man(20, false)) == 20, "one frame is in");
        refuse = true;
        drawBare(m, pal, {man(21, false)});
        refuse = false;
        Piece later = man(22, false);
        later.before = 20;
        check(drawBare(m, pal, {later}) == drawOriginal(m, pal, {later}, opened.back().get()) &&
                  stage_->waiting() == 0,
              "a frame that won't be loaded: the original");
        stage_->machineRestarted();
        check(show(later) == 22, "after a restart it is loaded");

        // Little memory: more characters than fit come and go.
        for (int k = 100; k < 120; ++k) save("many/characters/" + std::to_string(k) + ".png", uint8_t(k));
        for (int k = 1; k <= 5; ++k) save("many/characters/100-101/" + std::to_string(k) + ".png", uint8_t(k));
        ArtPack many((top / "many").u8string());
        constexpr size_t LIMIT = 6 * 80 * 96 * 4;
        stage_->setArtBudget(1e9);
        stage_->setArtLimit(LIMIT);
        stage_->setArtPack(&many);
        for (int round = 0; round < 3; ++round)
            for (int k = 100; k < 120; k += 2) {
                stage_->setCast({{k, k + 1}}, 3);
                check(show(man(k, false)) == k && show(man(k + 1, true)) == k + 1 && stage_->waiting() == 0,
                      "whoever is in view has a picture");
                check(stage_->artBytes() <= LIMIT, "never more than the limit");
            }
        check(stage_->artBytes() == LIMIT, "which is used");
        check(show(man(101, false, 100, 0.5)) == 3, "in-betweens of a change in view take the place of others");
        png::save(top / "many/characters/130.png", hdPng(81, 96, 1));
        ArtPack bad((top / "many").u8string());
        stage_->setArtPack(&bad);
        stage_->setCast({{100, 105}}, 0.1);
        drawBare(m, pal, {});
        stage_->setCast({}, 3);
        drawBare(m, pal, {man(130, false)});
        check(bad.problems() == 1 && stage_->artBytes() == LIMIT, "a bad file pushes nothing out");
        stage_->setArtPack(&many);

        // Nothing drawn just now goes, not even for a piece in view.
        stage_->setCast({}, 3);
        for (int k = 110; k < 116; ++k) show(man(k, false));
        stage_->setCast({{110, 117}}, 0.1);
        show(man(117, false));
        check(stage_->waiting() == 1 && show(man(110, false)) == 110, "no room: the game's art, for the moment");
        stage_->setCast({{110, 117}}, 2);
        check(show(man(117, false)) == 117 && stage_->waiting() == 0, "until something is two seconds old");
        stage_->setArtLimit(size_t(256) << 20);

        // A pack without any draws as if there were no such thing.
        stage_->setArtPack(&keys);
        for (const double progress : {0.0, 0.3, 0.9}) check(show(man(21, false, 20, progress)) == TO, "a pack without any");
        stage_->setArtPack(nullptr);
        std::filesystem::remove_all(top);
    }

    // One character walking straight: from which folder his picture comes, and where it stands.
    void headings(Machine& m) {
        const std::filesystem::path top = std::filesystem::temp_directory_path() / "rh scenedraw headings";
        std::filesystem::remove_all(top);
        // Red tells the picture; the left half is darker in green than the right.
        auto save = [&](const std::string& name, int red, int w = 80) {
            png::Bytes px;
            for (int k = 0; k < w * 96; ++k)
                for (const int v : {red, k % w < 40 ? 10 : 200, 0, 255}) px.push_back(uint8_t(v));
            png::save(top / name, png::encode(w, 96, 8, 6, px));
        };
        // Ordinary: 0-3 are 100-103, from behind (40 on) 140-143. Side 20-, up 30-, down 50-.
        auto ordinary = [&](const std::string& chars) {
            for (int k = 0; k < 4; ++k) {
                save(chars + "00" + std::to_string(k) + ".png", 100 + k);
                save(chars + "04" + std::to_string(k) + ".png", 140 + k);
            }
            for (const char* name : {"001-002", "041-042", "001-003", "003-001", "001-041", "001-001"})
                save(chars + name + "/1.png", 110 + name[2] - '0' + (name[1] - '0') * 10);
        };
        ordinary("full/characters/");
        save("full/tiles/spring/05.png", 1);  // the wrong size
        for (const auto& [folder, red] : {std::pair("side/", 20), std::pair("up/", 30), std::pair("down/", 50)}) {
            const std::string at = std::string("full/characters/") + folder;
            for (int k = 0; k < 3; ++k) save(at + "00" + std::to_string(k) + ".png", red + k);
            save(at + "001-002/1.png", red + 5);
            save(at + "001-002/2.png", red + 6);
            save(at + "000-000/1.png", red + 7);
            save(at + "001-003/1.png", red + 8);  // no 003: never used
        }
        ordinary("bad/characters/");
        save("bad/characters/side/001.png", 21, 81);
        save("bad/characters/side/002.png", 22);

        const Palette pal = frame_.palette;
        constexpr int X = 300, HEADING_X = 325;
        auto man = [&](Heading h, int index, int from = -1, double progress = 1, bool mirrored = false) {
            auto front = [](int f) { return f >= 40 ? f - 40 : f; };
            Piece p{Piece::Sprite, Art::Man, index, X, 300, 80, 96, mirrored, from, progress};
            p.heading = h;
            p.headingX = HEADING_X;
            p.front = front(index);
            p.frontFrom = front(from);
            return p;
        };
        struct Seen { int red, x; bool mirrored; };
        const Pixels bare = drawBare(m, pal, {});
        auto look = [&](const std::vector<Piece>& pieces) {
            const Pixels got = drawBare(m, pal, pieces);
            for (const int x : {X, HEADING_X}) {
                const uint32_t first = got.empty() ? 0 : got[size_t(300 * CANVAS_W + x)];
                const bool mirrored = (first >> 8 & 255) == 200;
                bool whole = !got.empty();
                for (int y = 0; y < 96; ++y)
                    for (int k = 0; k < 80; ++k) {
                        const uint32_t green = (k < 40) != mirrored ? 10 : 200;
                        whole &= got[size_t((300 + y) * CANVAS_W + x + k)] == (0xFF000000u | (first & 0xFF0000) | green << 8);
                    }
                // Nothing on either side of it.
                const size_t beside = size_t(300 * CANVAS_W + x);
                whole = whole && got[beside - 1] == bare[beside - 1] && got[beside + 80] == bare[beside + 80];
                if (whole) return Seen{int(first >> 16 & 255), x, mirrored};
            }
            return Seen{-1, 0, false};
        };
        auto is = [&](const Piece& p, int red, bool straight, const char* what) {
            const Seen got = look({p});
            const bool ok = got.red == red && got.x == (straight ? HEADING_X : X) &&
                            got.mirrored == (straight ? p.heading == Heading::Left : p.mirrored);
            if (!ok) std::printf("  picture %d at %d, mirrored %d, not %d\n", got.red, got.x, got.mirrored, red);
            check(ok, what);
        };

        openCubes(m, 0);
        newView(m);
        ArtPack full((top / "full").u8string()), bad((top / "bad").u8string());
        stage_->setArtBudget(1e9);
        stage_->setArtPack(&full);
        for (const bool mirrored : {false, true})
            for (const int facing : {0, 40}) {
                for (const auto& [h, red] : {std::pair(Heading::Right, 20), std::pair(Heading::Left, 20),
                                             std::pair(Heading::Up, 30), std::pair(Heading::Down, 50)}) {
                    is(man(h, facing + 1, -1, 1, mirrored), red + 1, true, "a heading's own frame, either facing");
                    is(man(h, facing + 2, facing + 1, 0.1, mirrored), red + 1, true, "a change begins with its old frame");
                    is(man(h, facing + 2, facing + 1, 0.4, mirrored), red + 5, true, "then its first picture");
                    is(man(h, facing + 2, facing + 1, 0.7, mirrored), red + 6, true, "and its second");
                    is(man(h, facing + 1, facing + 2, 0.1, mirrored), red + 1, true, "no folder: straight to the new frame");
                    Piece step = man(h, facing, facing + 1, 0.4, mirrored);
                    step.step = 0.6;
                    is(step, red + 7, true, "a step without a change");
                    is(man(h, 41 - facing, 1 + facing, 0.6, mirrored), red + 1, true, "a turn away changes nothing");
                    // Frame 3 isn't painted for headings.
                    is(man(h, facing + 3, -1, 1, mirrored), 103 + facing, false, "not painted: the ordinary frame");
                    is(man(h, 3, 1, 0.6, mirrored), 111, false, "a change to it is ordinary");
                    is(man(h, 1, 3, 0.6, mirrored), 113, false, "and the way back");
                    is(man(h, 1, 3, 1, mirrored), red + 1, true, "which ends on the heading's frame");
                }
                is(man(Heading::None, facing + 1, -1, 1, mirrored), 101 + facing, false, "no heading: ordinary");
            }
        const Piece walking = man(Heading::Right, 2, 1, 0.4), standing = man(Heading::Up, 41);
        check(drawBare(m, pal, {walking}) != drawOriginal(m, pal, {walking}, &full), "F8 switches it off");
        check(drawOriginal(m, pal, {walking}, &full) == drawOriginal(m, pal, {man(Heading::None, 2)}, &full),
              "to the game's own picture in its own place");
        stage_->setArtBudget(0);
        is(walking, 25, true, "and on again, still loaded");
        stage_->targetsReset();
        stage_->machineRestarted();
        openCubes(m, 2);
        newView(m);
        is(standing, 31, true, "after a quick load and in another season");
        openCubes(m, 0);
        newView(m);

        // One file a frame: what decides the view is what the pack has, not what is loaded.
        const Piece tile{Piece::Sprite, Art::Cube, 5, 900, 700, 160, 192, false};
        stage_->devicesReset();
        check(look({tile, walking}).red == -1, "first the (bad) tile: nothing for the character yet");
        check(look({tile, walking}).red == 22, "the heading's new frame");
        check(look({tile, walking}).red == 21, "the nearer, old one");
        check(look({tile, walking}).red == 25, "then the picture between them, all from the heading's folder");
        stage_->devicesReset();
        stage_->setArtBudget(1e9);
        is(man(Heading::Right, 1), 21, true, "a frame of side");
        stage_->setArtBudget(0);
        ArtPack slow((top / "full").u8string());
        stage_->setArtPack(&slow);
        is(man(Heading::Right, 1), 21, true, "one is in");
        Piece next = man(Heading::Right, 2);
        next.before = next.frontBefore = 1;
        drawBare(m, pal, {});
        const Seen kept = look({tile, next});  // the bad tile takes this frame's time
        check(kept.red == 21 && kept.x == HEADING_X && stage_->waiting() == 0, "the old frame until the new one is in");
        is(next, 22, true, "then the new one");
        ArtPack turned((top / "full").u8string());
        stage_->setArtPack(&turned);
        is(man(Heading::None, 1), 101, false, "the ordinary frame is in");
        Piece up = man(Heading::Up, 1);
        const Seen old = look({tile, up});
        check(old.red == 101 && old.x == X && stage_->waiting() == 0, "it stays until the heading's is in, not the original");
        is(up, 31, true, "which follows");

        // A file that can't be used: the ordinary frame, in its place.
        stage_->setArtBudget(1e9);
        stage_->setArtPack(&bad);
        is(man(Heading::Left, 1), 101, false, "a bad file: the ordinary frame");
        is(man(Heading::Left, 2), 22, true, "the next one is good");
        check(bad.problems() == 1, "tried once");

        // A turn between headings, the pack has no ordinary frames: what was shown stays, in its place.
        for (int k = 0; k < 3; ++k)
            for (const char* folder : {"side/", "up/"})
                save(std::string("straight/characters/") + folder + "00" + std::to_string(k) + ".png",
                     (*folder == 's' ? 20 : 30) + k);
        save("straight/tiles/spring/05.png", 1);
        ArtPack turn1((top / "straight").u8string()), turn2((top / "straight").u8string());
        for (const bool stands : {true, false}) {
            ArtPack& straight = stands ? turn1 : turn2;
            stage_->setArtBudget(0);
            stage_->setArtPack(&straight);
            is(man(Heading::Left, 1), 21, true, "a frame of side");
            Piece turn = stands ? man(Heading::Up, 1) : man(Heading::Up, 2, 1, 0.4);
            turn.headingBefore = Heading::Left;
            turn.beforeX = X;  // told apart from headingX
            const Seen got = look({tile, turn});
            check(got.red == 21 && got.x == X && got.mirrored && stage_->waiting() == 0,
                  "it stays until the new heading's is in");
            is(turn, stands ? 31 : 32, true, "then the new one");
            stage_->setArtPack(nullptr);
        }
        // A bad heading file, and the ordinary frame isn't in either: the ordinary one before.
        save("bad/tiles/spring/05.png", 1);
        ArtPack again((top / "bad").u8string());
        {
            stage_->setArtPack(&again);
            is(man(Heading::None, 0), 100, false, "an ordinary frame");
            Piece p = man(Heading::Left, 1);
            p.before = p.frontBefore = 0;
            check(look({tile, p}).red == 100, "it stays while the next is looked for");
            check(look({p}).red == 100 && again.problems() == 2 && stage_->waiting() == 0,
                  "also once the heading's is known to be bad");
            is(p, 101, false, "then the ordinary one");
            stage_->setArtPack(nullptr);
        }
        stage_->setArtBudget(1e9);

        // They count towards the limit like the others.
        constexpr size_t LIMIT = 4 * 80 * 96 * 4;
        stage_->setArtLimit(LIMIT);
        ArtPack little((top / "full").u8string());
        stage_->setArtPack(&little);
        for (int round = 0; round < 3; ++round)
            for (const auto& [h, red] : {std::pair(Heading::Right, 20), std::pair(Heading::Up, 30), std::pair(Heading::None, 100)}) {
                stage_->setCast({{0, 79, 39}}, 3);
                is(man(h, 1), red + 1, h != Heading::None, "with little memory whoever is in view has a picture");
                check(stage_->artBytes() <= LIMIT, "never more than the limit");
            }
        stage_->setArtLimit(size_t(256) << 20);
        stage_->setArtPack(nullptr);
        std::filesystem::remove_all(top);
    }

    // What the stick asks for, as the machine tells it and Glide takes it.
    void asking(Machine& m) {
        const int robin = m.ds16(0x0004);
        auto word = [&](int at, int v) {
            m.setByte(uint16_t(at), uint8_t(v));
            m.setByte(uint16_t(at + 1), uint8_t(v >> 8));
        };
        Glide g;
        int x = 200, y = 200, dir = 1;
        // As 0080:267B does at the start of each update, before it draws anything.
        auto nextUpdate = [&] { m.setByte(0x2204, m.ds8(0x2204) ^ 1); };
        auto update = [&](int dx, int dy, int pose) {
            if (dx || dy) {
                // Only told of the step, not moved by it: it isn't the way he faces.
                m.setByte(uint16_t(0x00D1 + robin), 0xFF);
                recomp::Cpu c = m.cpu();
                c.si = uint16_t(robin);
                m.hook(c, 0x6331);
            }
            word(0x0009 + 2 * robin, x += dx);
            word(0x0059 + 2 * robin, y += dy);
            m.setByte(uint16_t(0x00D1 + robin), uint8_t(dir));
            m.setByte(uint16_t(0x02B1 + robin), uint8_t(pose));
            nextUpdate();
            newView(m);
            return g.update(m.viewSnapshot(), 0.22)[size_t(robin)].heading;
        };
        auto now = [&]() -> const auto& { return m.viewSnapshot().chars[size_t(robin)]; };
        m.setByte(uint16_t(0x00F9 + robin), 0xFF);  // on foot
        const int state = 0x0FD1 + 32 * robin;      // what he's doing: 28 is walking by the arrows
        m.setByte(uint16_t(state), 28);
        // The camera follows him a cell at a time, with a view drawn for each: no update of his.
        const int camX = m.ds16(0x2200);
        m.setExtraStep(1, 0);
        update(1, -1, 0);
        for (int k = 1; k <= 3; ++k) {
            word(0x2200, camX + k);
            newView(m);
            check(now().askX == 1 && now().askY == -1, "a moving camera doesn't end the request");
        }
        newView(m);
        check(now().askX == 1, "nor does the update's own view after it");
        nextUpdate();
        newView(m);
        check(now().askX == 0, "an update standing does");
        word(0x2200, camX + 4);  // the only view of an update may be one of those
        update(1, -1, 0);
        check(now().askX == 1, "he stepped");
        nextUpdate();
        newView(m);
        check(now().askX == 0, "and in the next update he didn't");
        update(1, -1, 0);
        nextUpdate();
        word(0x2200, camX + 5);
        newView(m);
        check(now().askX == 0, "nor in one seen only as the camera moves");
        word(0x2200, camX);
        newView(m);

        // The rest of a split step, by the way he goes.
        auto near = [](double a, double b) { return a > b - 1e-6 && a < b + 1e-6; };
        for (const auto& [primary, extra, sx, sy] : {std::array{1, 0, 1, -1}, std::array{3, 2, -1, 1},
                                                     std::array{0, 2, 1, 1}, std::array{3, 1, -1, -1}}) {
            m.setExtraStep(-1, -1);
            m.setExtraStep(primary, extra);
            auto step = [&, facing = primary](bool his) {
                m.setByte(uint16_t(0x00D1 + robin), uint8_t(his ? facing : 0xFF));
                recomp::Cpu c = m.cpu();
                c.si = uint16_t(robin);
                c.set_axl(2);
                m.hook(c, 0x6331);
                m.setExtraStep(-1, -1);  // let go before the view is drawn: the step was still split
                m.setByte(uint16_t(0x00D1 + robin), uint8_t(facing));
                newView(m);
            };
            step(true);
            check(near(now().restX, sx * 0.41421356) && near(now().restY, sy * 0.41421356), "the rest of a step");
            m.setExtraStep(primary, extra);
            step(false);
            check(now().restX == 0 && now().restY == 0, "a step that isn't split has none");
        }

        m.setExtraStep(-1, -1);
        update(0, 0, 0);
        update(0, 0, 0);
        check(now().askX == 0 && now().askY == 0 && now().wantX == 0 && now().wantY == 0, "nothing asked for");
        m.setExtraStep(1, 0);
        update(0, 0, 0);
        check(now().askX == 0 && now().wantX == 1 && now().wantY == -1, "asked for, but no step yet");
        check(update(1, -1, 1) == Heading::Right && now().askX == 1 && now().askY == -1, "a step that way");
        m.setExtraStep(-1, -1);
        update(0, 0, 2);
        check(now().askX == 1 && now().wantX == 0 && now().wantY == 0, "let go in the middle of the walk");
        for (int k = 0; k < 3; ++k) check(update(0, 0, 0) == Heading::Right, "standing after it");
        check(now().askX == 0 && now().askY == 0, "the request is over when he stands");
        for (int k = 0; k < 3; ++k) check(update(2, 0, 1 + k % 2) == Heading::None, "a walk of the game's own");
        m.setExtraStep(3, 1);
        dir = 3;
        check(update(0, 0, 0) == Heading::Up && now().wantX == -1 && now().wantY == -1, "turned to set off up");

        // Held while the opening scene walks him, it asks for nothing and splits no step.
        m.setByte(uint16_t(state), 1);
        update(-1, -1, 1);
        check(now().askX == 0 && now().askY == 0 && now().wantX == 0 && now().wantY == 0, "a scene walks him");
        recomp::Cpu c = m.cpu();
        c.si = uint16_t(robin);
        c.set_axl(2);
        m.hook(c, 0x6331);
        check(c.axl() == 2, "with whole steps");
    }

    std::vector<uint32_t> draw(Machine& m, const Palette& pal, const std::vector<Piece>& pieces) {
        if (without_.panel && without_.pointer && wide_.onTop().box.w == 0)  // there is no 8-bit UI
            return readCanvas(renderer_.get(), stage_->draw(m, pieces, layout_, wide_.viewExtras(), frame_, pal,
                                                            nullptr, nullptr));
        // What the UI covers comes out the same on two different backgrounds.
        std::vector<uint8_t> ui(size_t(WIDTH) * H, 0), other(ui.size(), 255), mask(ui.size());
        wide_.paintOverlays(ui.data(), screen_.data(), without_);
        wide_.paintOverlays(other.data(), screen_.data(), without_);
        for (size_t k = 0; k < mask.size(); ++k) mask[k] = ui[k] == other[k];
        return readCanvas(renderer_.get(), stage_->draw(m, pieces, layout_, wide_.viewExtras(), frame_, pal,
                                                        ui.data(), mask.data()));
    }

    Picture frame_;
    Widescreen wide_;
    Widescreen::Without without_;
    PointerLifter lifter_;
    std::unique_ptr<SDL_Surface, FreeSurface> surface_;
    std::unique_ptr<SDL_Renderer, DestroyRenderer> renderer_;
    std::unique_ptr<SceneDraw> stage_;
    std::vector<uint8_t> screen_ = std::vector<uint8_t>(320 * H);
    Widescreen::Layout layout_;
    int frames_ = 0, live_ = 0, compared_ = 0, shifted_ = 0, withPointer_ = 0, bare_ = 0, columns_ = 0;
    uint32_t seen_ = 0, settled_ = 0;  // snapshots, for checkView
    int visits_ = 0, views_ = 0, sameSpot_ = 0, notByNumber_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: scenedraw_test DATA_DIR"); return 2; }
    hookMalloc();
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
