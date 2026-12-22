// Art packs: what loads, what is turned down (once, with one log line), and
// where each piece's file is looked for.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "artpack.h"
#include "png_writer.h"
#include "report.h"

using namespace rh;
namespace fs = std::filesystem;

// In place of report.cpp's, to count the lines.
static std::vector<std::string> logged;
void rh::logLine(const char* message) { logged.push_back(message); }

namespace {

int fails = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++fails;
}

using Rgba = std::array<uint8_t, 4>;

png::Bytes solid(int w, int h, Rgba c) {
    png::Bytes px;
    for (int k = 0; k < w * h; ++k) px.insert(px.end(), c.begin(), c.end());
    return png::encode(w, h, 8, 6, px);
}

bool isSolid(const Image* img, int w, int h, Rgba c) {
    if (!img || img->w != w || img->h != h || img->rgba.size() != size_t(w) * h * 4) return false;
    for (size_t k = 0; k < img->rgba.size(); ++k)
        if (img->rgba[k] != c[k % 4]) return false;
    return true;
}

bool tile(const Image* img, Rgba c) { return isSolid(img, 160, 192, c); }

// Asked three times, the file is turned down every time but logged and counted once.
template <typename Ask> void rejected(ArtPack& pack, Ask ask, const char* what) {
    const int problems = pack.problems();
    const size_t lines = logged.size();
    for (int k = 0; k < 3; ++k) check(ask() == nullptr, what);
    check(pack.problems() == problems + 1 && logged.size() == lines + 1, what);
}

void goodFiles(const fs::path& dir) {
    // Every pixel different from its neighbours, with alpha.
    png::Bytes px;
    for (int y = 0; y < 192; ++y)
        for (int x = 0; x < 160; ++x)
            for (int v : {x, y, x ^ y, x + y}) px.push_back(uint8_t(v));
    png::save(dir / "tiles/spring/00.png", png::encode(160, 192, 8, 6, px));
    png::save(dir / "characters/479.png", solid(80, 96, {1, 2, 3, 0}));
    png::save(dir / "icons/82.png", solid(80, 96, {4, 5, 6, 7}));
    png::save(dir / "Backdrop.PNG", solid(1280, 1200, {8, 9, 10, 255}));

    ArtPack pack(dir.u8string());
    check(!pack.empty(), "a pack with files isn't empty");
    const Image* img = pack.cube(0, 0);
    check(img && img->w == 160 && img->h == 192 && img->rgba == px, "a good tile loads as it was written");
    check(pack.cube(0, 0) == img, "it is decoded once");
    check(isSolid(pack.man(479), 80, 96, {1, 2, 3, 0}), "an invisible character is valid");
    check(isSolid(pack.icon(82), 80, 96, {4, 5, 6, 7}), "an icon loads");
    check(isSolid(pack.backdrop(), 1280, 1200, {8, 9, 10, 255}), "the backdrop loads");
    pack.freeImages();
    check(isSolid(pack.man(479), 80, 96, {1, 2, 3, 0}), "a picture let go is read again");

    check(!pack.cube(0, 1) && !pack.man(0) && !pack.icon(0), "a missing file means the original");
    for (int n : {-1, 60}) check(!pack.cube(0, n), "no such tile");
    for (int n : {-1, 480}) check(!pack.man(n), "no such character");
    for (int n : {-1, 100}) check(!pack.icon(n), "no such icon");
    for (int n : {-1, 4}) check(!pack.cube(n, 0), "no such season");
    check(pack.problems() == 0 && logged.empty(), "a partly filled pack is nothing to complain about");
}

void badFiles(const fs::path& dir) {
    const png::Bytes good = solid(160, 192, {1, 2, 3, 255});
    auto save = [&](const char* name, const png::Bytes& file) { png::save(dir / "tiles/spring" / name, file); };
    save("10.png", solid(192, 160, {1, 2, 3, 255}));
    save("11.png", {});
    save("12.png", png::Bytes(good.begin(), good.begin() + std::ptrdiff_t(good.size() / 2)));
    save("13.png", png::Bytes(5000, 0x5A));
    save("14.png", png::encode(60000, 60000, 8, 6, png::Bytes(60000)));  // a header asking for 14 GB
    save("15.png", png::Bytes(good.begin(), good.begin() + 20));  // cut off inside the header
    save("16.png", solid(160, 192, {1, 2, 3, 255}));
    fs::create_directories(dir / "tiles/spring/17.png");
    ArtPack pack(dir.u8string());
    rejected(pack, [&] { return pack.cube(0, 10); }, "wrong size");
    rejected(pack, [&] { return pack.cube(0, 11); }, "zero bytes");
    rejected(pack, [&] { return pack.cube(0, 12); }, "truncated");
    rejected(pack, [&] { return pack.cube(0, 13); }, "not a PNG");
    rejected(pack, [&] { return pack.cube(0, 14); }, "enormous");
    rejected(pack, [&] { return pack.cube(0, 15); }, "truncated header");
    check(tile(pack.cube(0, 16), {1, 2, 3, 255}), "the good file beside them loads");
    check(!pack.cube(0, 17), "a folder with a picture's name isn't one");
    const int problems = pack.problems();
    pack.cube(1, 10);
    check(!pack.cube(0, 10) && pack.problems() == problems, "a season later it is still known to be bad");
    // Gone since the pack was opened.
    save("18.png", good);
    ArtPack changed(dir.u8string());
    fs::remove(dir / "tiles/spring/18.png");
    rejected(changed, [&] { return changed.cube(0, 18); }, "deleted meanwhile");
}

void otherFormats(const fs::path& dir) {
    // Palette, 2 bits a pixel, with an alpha per colour: columns 0 1 2 3 0 1 2 3...
    const std::vector<Rgba> palette = {{10, 20, 30, 255}, {40, 50, 60, 0}, {70, 80, 90, 128}, {1, 2, 3, 255}};
    png::save(dir / "characters/001.png", png::encode(80, 96, 2, 3, png::Bytes(20 * 96, 0x1B), palette));
    png::Bytes deep;
    for (int k = 0; k < 80 * 96; ++k)
        for (int v : {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0}) deep.push_back(uint8_t(v));
    png::save(dir / "characters/002.png", png::encode(80, 96, 16, 6, deep));
    png::save(dir / "characters/003.png", png::encode(80, 96, 8, 0, png::Bytes(80 * 96, 77)));
    png::Bytes rgb;
    for (int k = 0; k < 80 * 96; ++k)
        for (int v : {9, 8, 7}) rgb.push_back(uint8_t(v));
    png::save(dir / "characters/004.png", png::encode(80, 96, 8, 2, rgb));

    ArtPack pack(dir.u8string());
    const Image* img = pack.man(1);
    bool same = img && img->rgba.size() == 80 * 96 * 4;
    for (size_t k = 0; same && k < img->rgba.size(); ++k) same = img->rgba[k] == palette[k / 4 % 4][k % 4];
    check(same, "a palette PNG loads as RGBA");
    check(isSolid(pack.man(2), 80, 96, {0x12, 0x56, 0x9A, 0xDE}), "a 16-bit PNG loads as 8-bit RGBA");
    check(isSolid(pack.man(3), 80, 96, {77, 77, 77, 255}), "a grey PNG loads as RGBA");
    check(isSolid(pack.man(4), 80, 96, {9, 8, 7, 255}), "a PNG without alpha is solid");
}

void names(const fs::path& dir) {
    png::save(dir / "Tiles/Spring/07.PNG", solid(160, 192, {0, 1, 1, 255}));
    png::save(dir / "Tiles/WINTER/07.png", solid(160, 192, {1, 1, 1, 255}));
    png::save(dir / "Tiles/summer/07.Png", solid(160, 192, {2, 1, 1, 255}));
    png::save(dir / "Tiles/Autumn/07.png", solid(160, 192, {3, 1, 1, 255}));
    png::save(dir / "Tiles/Autumn/notes.txt", {1, 2, 3});
    ArtPack pack(dir.u8string());
    for (int round = 0; round < 2; ++round)
        for (int file = 0; file < 4; ++file)
            check(tile(pack.cube(file, 7), {uint8_t(file), 1, 1, 255}), "CUBES0-3 are spring, winter, summer, autumn");
    check(pack.problems() == 0, "other files in the pack don't matter");
}

void noFolder(const fs::path& dir) {
    const size_t lines = logged.size();
    ArtPack pack((dir / "nothing here").u8string());
    check(pack.empty() && logged.size() == lines + 1, "a missing folder is an empty pack and one log line");
    check(!pack.cube(0, 0) && !pack.man(0) && !pack.icon(0) && !pack.backdrop(), "an empty pack has nothing");
    check(pack.problems() == 0 && logged.size() == lines + 1, "and says no more about it");
    fs::create_directories(dir / "empty");
    check(ArtPack((dir / "empty").u8string()).empty(), "an empty folder is an empty pack");
}

}  // namespace

int main() {
    // A space, and letters outside ASCII and outside Windows' usual code page.
    const fs::path top = fs::temp_directory_path() / fs::u8path(u8"rh artpack t\u00e9st \u5f13");
    fs::remove_all(top);
    goodFiles(top / "good pack");
    badFiles(top / "bad pack");
    otherFormats(top / "formats");
    names(top / "Names");
    noFolder(top / "none");
    fs::remove_all(top);
    for (const std::string& line : logged) std::printf("log: %s\n", line.c_str());
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
