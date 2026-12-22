// The layered scene must show what the classic renderer shows: paint the list
// at 1:1 (one original pixel per 5x6 block) and compare it with renderWorld.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "assets.h"
#include "scene.h"
#include "widescreen.h"

using namespace rh;
using recomp::ViewSnapshot;

namespace {

constexpr uint32_t MEN = 0x10000, MEN2 = 0x20000, CUBES = 0x30000, IDEO = 0x40000;
constexpr int H = 200;
constexpr uint8_t FILL = 0xEE;
int fails = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++fails;
}

const uint8_t* pieceSource(const Piece& p, const uint8_t* mem) {
    if (p.art == Art::Cube) return mem + CUBES + p.index * 1024;
    if (p.art == Art::Icon) return mem + IDEO + p.index * 256;
    return p.index < 240 ? mem + MEN + p.index * 256 : mem + MEN2 + (p.index - 240) * 256;
}

// Paint at original resolution. False if a piece is off the original pixel grid or misshapen.
bool paint(std::vector<uint8_t>& dst, int width, const std::vector<Piece>& list, const uint8_t* mem) {
    for (const Piece& p : list) {
        const int size = p.art == Art::Cube ? 32 : 16;
        if (p.x % 5 || p.y % 6 || p.w % 5 || p.h % 6) return false;
        const int w = p.w / 5, h = p.h / 6;
        if (p.kind == Piece::Sprite && (w != size || h != size)) return false;
        if (p.kind == Piece::Beam && w != 1) return false;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const int dx = p.x / 5 + x, dy = p.y / 6 + y;
                if (dx < 0 || dx >= width || dy < 0 || dy >= H) continue;
                const uint8_t c = p.kind == Piece::Beam ? 0x11
                                                        : pieceSource(p, mem)[y * size + (p.mirrored ? size - 1 - x : x)];
                if (c) dst[size_t(dy * width + dx)] = c;
            }
    }
    return true;
}

bool onCanvas(const std::vector<Piece>& list, int width) {
    for (const Piece& p : list)
        if (p.x + p.w <= 0 || p.x >= width * 5 || p.y + p.h <= 0 || p.y >= H * 6) return false;
    return true;
}

// 39 characters in and around the 8x8 view of the camera, the same every run.
void placeChars(ViewSnapshot& s, unsigned seed) {
    std::mt19937 rng(seed);
    auto pick = [&](int n) { return int(rng() % unsigned(n)); };
    s.chars.assign(39, {});
    for (auto& c : s.chars) {
        c.wx = std::clamp((s.camX - 4 + pick(16)) * 8 + pick(8), 0, 511);
        c.wy = std::clamp((s.camY - 4 + pick(16)) * 8 + pick(8), 0, 511);
        c.height = pick(4) ? 0 : pick(40);
        c.frame = pick(480);
        c.anchorFrame = c.frame - c.frame % 4;
        c.mirrored = pick(2) != 0;
    }
    auto at = [&](int i, int cx, int cy, int ux, int uy) {
        s.chars[size_t(i)].wx = (s.camX + cx) * 8 + ux;
        s.chars[size_t(i)].wy = (s.camY + cy) * 8 + uy;
        s.chars[size_t(i)].height = 0;
    };
    // Two in one cell, overlapping: the nearer one is listed first, so only sorting gets it right.
    at(0, 4, 4, 5, 5);
    at(1, 4, 4, 3, 3);
    // A rider on a mirrored mount.
    at(2, 2, 5, 4, 4);
    at(3, 2, 5, 4, 4);
    s.chars[2].mirrored = true;
    s.chars[3].height = 9;
    s.chars[3].parent = 2;
    s.chars[3].mirrored = false;
    // A smoke icon.
    at(4, 5, 2, 4, 4);
    s.chars[4].frame = -(0x52 + pick(6));
    s.chars[4].anchorFrame = -1;
    // Nothing to draw: no graphics, and frames past the end of the sheets.
    s.chars[5].frame = 0xFFFF;
    s.chars[6].frame = 480;
    s.chars[7].frame = -100;
    // The marker, well inside the view (renderWorld's beam needs it below the view's top).
    at(8, 3, 3, 4, 4);
    s.marker = 8;
}

int compare(const std::vector<uint8_t>& want, const std::vector<uint8_t>& got, int width) {
    int diff = 0;
    for (size_t k = 0; k < want.size(); ++k) {
        if (want[k] == got[k]) continue;
        if (++diff <= 5)
            std::printf("  (%d,%d): renderWorld %02X, scene %02X\n", int(k) % width, int(k) / width, want[k], got[k]);
    }
    return diff;
}

void matchesClassic(ViewSnapshot& s, std::vector<uint8_t>& mem, const DataDir& dir) {
    const int cams[][2] = {{0, 0}, {15, 26}, {28, 40}, {56, 56}};
    const int widths[] = {384, 320, 480, 427};
    // The view origin as the widescreen view places it, and scrolled off it.
    const int origins[][2] = {{128, 16}, {-37, -23}, {93, 41}, {128, 16}};
    int cases = 0, bad = 0, beams = 0, icons = 0, men = 0;
    for (int season = 0; season < 4; ++season) {
        const CubeSet cubes = loadCubes(dir, season);
        std::copy(cubes.pixels.begin(), cubes.pixels.end(), mem.begin() + CUBES);
        for (int cam = 0; cam < 4; ++cam) {
            s.camX = cams[cam][0];
            s.camY = cams[cam][1];
            placeChars(s, unsigned(100 + cam));
            const int width = widths[cam], ox = origins[cam][0], oy = origins[cam][1];
            for (int centre = 0; centre < 2; ++centre)
                for (int phase = 0; phase < 2; ++phase, ++cases) {
                    s.phase = phase;
                    std::vector<uint8_t> want(size_t(width) * H, FILL), got = want;
                    renderWorld(want.data(), width, H, ox, oy, mem.data(), s, false, centre != 0);
                    const SceneView view{width, ox * 5, oy * 6, centre != 0};
                    const auto list = buildScene(s, restPoses(s), mem.data(), view);
                    for (const Piece& p : list) {
                        beams += p.kind == Piece::Beam;
                        icons += p.kind == Piece::Sprite && p.art == Art::Icon;
                        men += p.kind == Piece::Sprite && p.art == Art::Man;
                    }
                    const bool shaped = paint(got, width, list, mem.data());
                    const bool inside = onCanvas(list, width);
                    const int diff = compare(want, got, width);
                    if (diff || !shaped || !inside) {
                        ++bad;
                        std::printf("season %d camera (%d,%d) centre %d phase %d: %d pixels differ%s%s\n", season,
                                    s.camX, s.camY, centre, phase, diff, shaped ? "" : ", piece off the pixel grid",
                                    inside ? "" : ", piece wholly off the canvas");
                    }
                }
        }
    }
    std::printf("%d of %d scenes match renderWorld (%d characters, %d icons, %d beam columns)\n", cases - bad, cases,
                men, icons, beams);
    check(bad == 0, "scene differs from renderWorld");
    check(men > 0 && icons > 0 && beams > 0, "test scenes must hold characters, icons and a beam");
}

// The widescreen view shows rows above the view buffer's top, so the marker can
// be up there. It has no beam then, but is still drawn (and nothing hangs).
void markerAboveView(const std::vector<uint8_t>& mem) {
    ViewSnapshot s;
    std::fill(s.map.begin(), s.map.end(), 0xFF);
    s.camX = s.camY = 10;
    s.men = MEN; s.men2 = MEN2; s.cubes = CUBES; s.ideo = IDEO;
    s.chars.resize(1);
    s.chars[0].wx = s.chars[0].wy = 68;  // py = -4
    s.chars[0].frame = 1;
    s.marker = 0;
    const int width = 384, ox = 128, oy = 96;
    std::vector<uint8_t> want(size_t(width) * H, FILL), got = want;
    renderWorld(want.data(), width, H, ox, oy, mem.data(), s, false, false);
    const auto list = buildScene(s, restPoses(s), mem.data(), {width, ox * 5, oy * 6, false});
    check(paint(got, width, list, mem.data()) && compare(want, got, width) == 0,
          "marker above the view: scene matches renderWorld");
    check(list.size() == 1 && list[0].kind == Piece::Sprite, "marker above the view: the character and no beam");
    check(std::count(want.begin(), want.end(), FILL) < std::ptrdiff_t(want.size()),
          "marker above the view: the character is on screen");
}

// Two on exactly one spot: the game's draw list says who is in front, whatever
// their numbers. Out of its view nobody is listed, and the later number is.
void sameSpot(const std::vector<uint8_t>& mem) {
    ViewSnapshot s;
    std::fill(s.map.begin(), s.map.end(), 0xFF);
    s.camX = s.camY = 10;
    s.men = MEN; s.men2 = MEN2; s.cubes = CUBES; s.ideo = IDEO;
    s.chars.resize(2);
    for (int i = 0; i < 2; ++i) {
        s.chars[size_t(i)].wx = s.chars[size_t(i)].wy = 100;
        s.chars[size_t(i)].frame = 1 + i;
    }
    constexpr int NONE = ViewSnapshot::Ch::UNLISTED;
    const int width = 384, ox = 128, oy = 16;
    std::vector<uint8_t> pictures[2];
    for (const auto& c : {std::array<int, 3>{0, 1, 2}, {1, 0, 1}, {NONE, NONE, 2}, {3, NONE, 2}, {NONE, 3, 1}}) {
        s.chars[0].order = c[0];
        s.chars[1].order = c[1];
        const auto list = buildScene(s, restPoses(s), mem.data(), {width, ox * 5, oy * 6, false});
        check(list.size() == 2 && list[1].index == c[2], "one spot: the scene has the right one in front");
        for (const bool onlyView : {false, true}) {
            std::vector<uint8_t> want(size_t(width) * H, FILL), got = want;
            renderWorld(got.data(), width, H, ox, oy, mem.data(), s, onlyView, false);
            check(paint(want, width, list, mem.data()) && compare(want, got, width) == 0,
                  "one spot: renderWorld has the same one in front");
            pictures[c[2] - 1] = got;
        }
    }
    check(pictures[0] != pictures[1], "one spot: it can be seen who is in front");
}

// The original compares the byte it keeps a character's height on the screen in
// as a signed one: 128 and lower down go behind 127. Its own view must show
// that, or the difference passes for something extra it drew.
void nearTheBottom(const std::vector<uint8_t>& mem) {
    ViewSnapshot s;
    std::fill(s.map.begin(), s.map.end(), 0xFF);
    s.men = MEN; s.men2 = MEN2; s.cubes = CUBES; s.ideo = IDEO;
    s.chars.resize(2);
    for (int i = 0; i < 2; ++i) {
        s.chars[size_t(i)].wx = 56 + 1;
        s.chars[size_t(i)].wy = 48 + 2 + i;  // 127 and 128
        s.chars[size_t(i)].frame = 1 + i;
    }
    auto draw = [&](std::vector<int> who, bool onlyView) {
        ViewSnapshot one = s;
        for (int i = 0; i < 2; ++i)
            if (std::find(who.begin(), who.end(), i) == who.end()) one.chars[size_t(i)].frame = 0xFFFF;
        std::vector<uint8_t> px(256 * 176, FILL);
        renderWorld(px.data(), 256, 176, 0, 0, mem.data(), one, onlyView, false);
        return px;
    };
    auto over = [&](std::vector<uint8_t> below, const std::vector<uint8_t>& above) {
        for (size_t k = 0; k < above.size(); ++k)
            if (above[k] != FILL) below[k] = above[k];
        return below;
    };
    const auto a = draw({0}, true), b = draw({1}, true);
    check(over(a, b) != over(b, a), "near the bottom: it can be seen who is in front");
    check(draw({0, 1}, true) == over(b, a), "near the bottom: the original's own order in its view");
    check(draw({0, 1}, false) == over(a, b), "near the bottom: the nearer one in front in the wide view");
}

// Positions between two units land on whole canvas pixels, and depth order and
// hiding go by the pose's cell, not by where the character is drawn.
void betweenCells(const std::vector<uint8_t>& mem) {
    ViewSnapshot s;
    std::fill(s.map.begin(), s.map.end(), 0xFF);
    s.camX = s.camY = 10;
    s.men = MEN; s.men2 = MEN2; s.cubes = CUBES; s.ideo = IDEO;
    s.chars.resize(2);
    s.chars[0].frame = 1;
    s.chars[1].frame = 2;
    const SceneView view{384, 640, 96, false};

    std::vector<CharPose> poses = {{80 + 12.5, 80 + 20.0, 0, 11, 12}, {80 + 12.3, 80 + 20.0, 1.7, 11, 12}};
    auto list = buildScene(s, poses, mem.data(), view);
    check(list.size() == 2, "two characters on an empty map give two pieces");
    for (const Piece& p : list) {
        const CharPose& q = poses[p.index == 1 ? 0 : 1];
        const double rx = q.x - 80, ry = q.y - 80;
        const double px = (60 + rx - ry) * 2, py = 20 + rx + ry - q.height;
        check(p.x == 640 + int(std::lround(5 * px)), "x is round(5 * px) from the origin");
        check(p.y == 96 + int(std::lround(6 * py)), "y is round(6 * py) from the origin");
    }

    // A change of frame is passed on, and moves nothing.
    std::vector<CharPose> changing = poses;
    changing[0].fromFrame = 7;
    changing[0].progress = 0.25;
    changing[1].step = 0.75;
    changing[1].before = 9;
    const auto passed = buildScene(s, changing, mem.data(), view);
    check(passed.size() == 2, "two characters, one changing");
    for (size_t i = 0; i < passed.size() && i < list.size(); ++i) {
        const Piece &p = passed[i], &before = list[i];
        check(p.index == before.index && p.x == before.x && p.y == before.y, "a change of frame moves nothing");
        check(p.index == 1 ? p.from == 7 && p.progress == 0.25 && p.step == 1
                           : p.from == -1 && p.progress == 1 && p.step == 0.75 && p.before == 9,
              "each piece has its own character's change");
    }

    // Same spot, but the first belongs to a farther row: it is drawn first.
    poses = {{92, 100, 0, 11, 12}, {92, 100, 0, 11, 11}};
    list = buildScene(s, poses, mem.data(), view);
    check(list.size() == 2 && list[0].index == 2 && list[1].index == 1, "order goes by the pose's cell");

    // A solid layer-1 cube hides whoever's pose cell it is.
    s.map[(12 * 64 + 11) * 4 + 1] = 3;
    s.chars.resize(1);
    list = buildScene(s, {{92, 100, 0, 11, 12}}, mem.data(), view);
    check(list.size() == 1 && list[0].art == Art::Cube, "hidden in the pose's cell");
    list = buildScene(s, {{92, 100, 0, 11, 11}}, mem.data(), view);
    check(list.size() == 2, "not hidden when the pose's cell is another");
}

// What a straight walker is still owed moves his picture, never the order.
void restIgnored(const std::vector<uint8_t>& mem) {
    ViewSnapshot s;
    s.men = MEN;
    std::fill(s.map.begin(), s.map.end(), uint8_t(0xFF));
    s.camX = s.camY = 20;
    s.chars.assign(2, {});
    for (const bool sameSpot : {true, false})
        for (const int walker : {0, 1})
            for (const int front : {0, 1})
                for (const double rest : {0.9, -0.9}) {  // after walking down, or up
                    for (int i = 0; i < 2; ++i) {
                        auto& c = s.chars[size_t(i)];
                        c.wx = c.wy = 24 * 8 + 4;
                        c.frame = i;
                        c.order = i == front;
                    }
                    if (!sameSpot) ++s.chars[size_t(front)].wx;  // nearer to us
                    std::vector<CharPose> poses = restPoses(s);
                    const SceneView view{320, 320, 96, false};
                    const auto plain = buildScene(s, poses, mem.data(), view);
                    poses[size_t(walker)].restX = poses[size_t(walker)].restY = rest;
                    s.marker = walker;
                    const auto with = buildScene(s, poses, mem.data(), view);
                    s.marker = -1;
                    std::vector<Piece> men, beam;
                    for (const Piece& p : with) (p.kind == Piece::Sprite ? men : beam).push_back(p);
                    if (plain.size() != 2 || men.size() != 2 || beam.empty()) {
                        check(false, "both are there");
                        continue;
                    }
                    check(plain[1].index == front && men[1].index == front, "the rest doesn't change who is in front");
                    for (size_t k = 0; k < 2; ++k) {
                        const int by = men[k].index == walker ? int(std::lround(2 * rest * SY)) : 0;
                        check(men[k].x == plain[k].x && std::abs(men[k].y - plain[k].y - by) <= 1,
                              "it moves his picture, nobody else's");
                    }
                    const Piece& his = men[0].index == walker ? men[0] : men[1];
                    const auto base = [&] {  // the beam ends at his top, to a whole original pixel
                        int bottom = 0;
                        for (const Piece& b : beam) bottom = std::max(bottom, b.y + b.h);
                        return bottom;
                    }();
                    check(std::abs(base - SY - his.y) <= SY / 2 + 1, "and the marker's beam");
                }
}

// Walking straight: which picture to look for, and where it stands.
void headings(ViewSnapshot s, const std::vector<uint8_t>& mem) {
    std::fill(s.map.begin(), s.map.end(), uint8_t(0xFF));
    s.marker = -1;
    s.chars.assign(1, {});
    auto& c = s.chars[0];
    c.wx = (s.camX + 4) * 8;
    c.wy = (s.camY + 4) * 8;
    c.baseFrame = 0;
    c.facingOffset = 40;
    bool shifted = false;
    for (const bool centre : {false, true})
        for (const bool mirrored : {false, true})
            for (const bool away : {false, true}) {
                c.mirrored = mirrored;
                c.anchorFrame = away ? 40 : 0;
                c.frame = c.anchorFrame + 2;
                std::vector<CharPose> poses = restPoses(s);
                poses[0].fromFrame = c.anchorFrame + 1;
                poses[0].before = 41;
                poses[0].progress = 0.5;
                const SceneView view{320, 320, 96, centre};
                const Piece plain = buildScene(s, poses, mem.data(), view).at(0);
                check(plain.heading == Heading::None, "no heading: an ordinary piece");
                for (const Heading h : {Heading::Right, Heading::Left, Heading::Up, Heading::Down}) {
                    poses[0].heading = h;
                    const Piece p = buildScene(s, poses, mem.data(), view).at(0);
                    check(p.heading == h && p.front == 2 && p.frontFrom == 1 && p.frontBefore == 1,
                          "a heading's pictures have front numbers");
                    check(p.x == plain.x && p.index == plain.index && p.mirrored == mirrored && p.from == plain.from,
                          "the ordinary picture stays where it is");
                    // As the front standing frame, which is frame 0 unmirrored; mirrored for left.
                    ViewSnapshot front = s;
                    front.chars[0].anchorFrame = 0;
                    front.chars[0].mirrored = h == Heading::Left;
                    const Piece at = buildScene(front, restPoses(front), mem.data(), view).at(0);
                    check(p.headingX == at.x, "a heading's picture stands on his feet");
                    shifted |= p.headingX != plain.x;
                }
            }
    check(shifted, "which isn't always where the ordinary one is");

    // At the edges of the canvas: there if either of his pictures would be seen.
    int only = 0;
    for (const bool mirrored : {false, true})
        for (const int width : {320, 321, 322, 323, 324, 325, 326, 327, 328})
            for (const Heading h : {Heading::Right, Heading::Left}) {
                c.mirrored = mirrored;
                c.anchorFrame = 0;
                c.frame = 2;
                std::vector<CharPose> poses = restPoses(s);
                poses[0].heading = h;
                const Piece p = buildScene(s, poses, mem.data(), {1000, 320, 96, true}).at(0);
                for (int origin = 320 - p.x - 90; origin <= 320 - p.x - 70; ++origin) {  // past the left edge
                    const auto list = buildScene(s, poses, mem.data(), {width, origin, 96, true});
                    const int x = p.x - 320 + origin, headingX = p.headingX - 320 + origin;
                    const bool seen = x + 80 > 0 || headingX + 80 > 0;
                    check(list.size() == size_t(seen), "kept while a picture of his is in view");
                    only += seen && x + 80 <= 0;
                }
            }
    check(only > 0, "also when it is only the heading's");
    {
        std::vector<CharPose> poses = restPoses(s);
        poses[0].headingBefore = Heading::Left;
        const Piece p = buildScene(s, poses, mem.data(), {320, 320, 96, true}).at(0);
        poses[0].heading = Heading::Left;
        const Piece left = buildScene(s, poses, mem.data(), {320, 320, 96, true}).at(0);
        check(p.heading == Heading::None && p.headingBefore == Heading::Left && p.beforeX == left.headingX && p.front == 2,
              "where the heading before stood");
    }
    c.frame = 79;
    c.anchorFrame = 40;
    std::vector<CharPose> poses = restPoses(s);
    poses[0].heading = Heading::Up;
    check(buildScene(s, poses, mem.data(), {320, 320, 96, true}).at(0).front == 39, "the last pose from behind");
    c.facingOffset = 0;
    check(buildScene(s, poses, mem.data(), {320, 320, 96, true}).at(0).front == 79, "one facing: its own number");
    c.frame = -0x52;
    check(buildScene(s, poses, mem.data(), {320, 320, 96, true}).at(0).heading == Heading::None, "smoke has none");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: scene_test DATA_DIR"); return 2; }
    const DataDir dir(argv[1]);
    std::vector<uint8_t> mem(0x50000, 0);
    const Bytes men = loadSheet(dir, "MEN.VGA", 0xF000), men2 = loadSheet(dir, "MEN2.VGA", 0xF000);
    const Bytes ideo = loadSheet(dir, "IDEOGRAM.VGA", 100 * 256);
    std::copy(men.begin(), men.end(), mem.begin() + MEN);
    std::copy(men2.begin(), men2.end(), mem.begin() + MEN2);
    std::copy(ideo.begin(), ideo.end(), mem.begin() + IDEO);

    ViewSnapshot s;
    const IsoMap map = loadIsoMap(dir);
    std::copy(map.cells.begin(), map.cells.end(), s.map.begin());
    // The real attributes live in the program; a fixed mix covers animation (0x80) and see-through (0x10).
    std::mt19937 rng(1);
    for (auto& a : s.attrs) a = uint8_t(rng() & 0x90);
    s.men = MEN; s.men2 = MEN2; s.cubes = CUBES; s.ideo = IDEO;

    matchesClassic(s, mem, dir);
    betweenCells(mem);
    markerAboveView(mem);
    sameSpot(mem);
    nearTheBottom(mem);
    headings(s, mem);
    restIgnored(mem);
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
