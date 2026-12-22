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

// Differing only in capital letters: possible on Linux, and the choice must not
// depend on the order the disk lists them in.
void clashes(const fs::path& dir) {
    for (int n = 0; n < 12; ++n) {
        const std::string name = (n < 10 ? "0" : "") + std::to_string(n);
        const fs::path first = dir / "tiles/spring" / (name + ".PNG"), second = dir / "tiles/spring" / (name + ".png");
        const png::Bytes a = solid(160, 192, {1, 0, 0, 255}), b = solid(160, 192, {2, 0, 0, 255});
        png::save(n % 2 ? first : second, n % 2 ? a : b);
        png::save(n % 2 ? second : first, n % 2 ? b : a);
    }
    png::save(dir / "characters/000.png", solid(80, 96, {2, 0, 0, 255}));
    png::save(dir / "Characters/000.png", solid(80, 96, {1, 0, 0, 255}));
    const auto entries = std::distance(fs::directory_iterator(dir / "tiles/spring"), fs::directory_iterator());
    if (entries != 24) return;  // a disk that ignores case: no clashes there
    ArtPack pack(dir.u8string());
    bool sorted = true;
    for (int n = 0; n < 12; ++n) sorted = tile(pack.cube(0, n), {1, 0, 0, 255}) && sorted;
    check(sorted, "of two files for one piece, the first by name");
    check(isSolid(pack.man(0), 80, 96, {1, 0, 0, 255}), "of two folders for one, the first by name");
}

void inBetweens(const fs::path& dir) {
    auto save = [&](const std::string& name, int n, int w = 80) {
        png::save(dir / "characters" / name, solid(w, 96, {uint8_t(n), 2, 3, 255}));
    };
    for (int n = 1; n <= 12; ++n) save("001-002/" + std::to_string(n) + ".png", n);
    save("001-002/13.png", 13);  // over the limit
    for (const char* name : {"001-002/0.png", "001-002/01.png", "001-002/x.png", "001-002/1.txt", "001-002/more/1.png"})
        save(name, 99);
    save("002-001/1.PNG", 21);
    save("479-000/1.png", 31);
    save("479-000/2.png", 32, 81);  // the wrong size: still counts, so the others keep their time
    save("479-000/3.png", 33);
    save("003-003/1.png", 41);  // for a step without a change of frame
    // Not changes of frame.
    for (const char* name : {"480-001", "480-480", "001-480", "1-2", "0001-002", "001_002", "001-002-003", "00a-001",
                             "walk", "001-", "001--02"})
        save(std::string(name) + "/1.png", 99);
    fs::create_directories(dir / "characters/005-006");  // empty

    size_t lines = logged.size();
    ArtPack pack(dir.u8string());
    check(logged.size() == lines && pack.problems() == 0, "odd names are passed over quietly");
    const auto& all = pack.changes();
    auto is = [&](size_t i, int from, int to, int count) {
        return i < all.size() && all[i].from == from && all[i].to == to && all[i].count == count;
    };
    check(all.size() == 4 && is(0, 1, 2, 12) && is(1, 2, 1, 1) && is(2, 3, 3, 1) && is(3, 479, 0, 3),
          "the changes, in order");
    bool right = true;
    for (int n = 1; n <= 12; ++n) right &= isSolid(pack.between(1, 2, n), 80, 96, {uint8_t(n), 2, 3, 255});
    check(right, "the pictures of a change by number");
    check(isSolid(pack.between(2, 1, 1), 80, 96, {21, 2, 3, 255}), "the way back has its own, capitals or not");
    check(isSolid(pack.between(3, 3, 1), 80, 96, {41, 2, 3, 255}), "a step's picture");
    check(!pack.between(1, 2, 0) && !pack.between(1, 2, 13) && !pack.between(2, 1, 2) && !pack.between(1, 3, 1) &&
              !pack.between(-1, 2, 1) && !pack.between(1, 480, 1),
          "no such picture");
    check(!pack.man(1) && !pack.man(2), "and none of them is a frame");
    rejected(pack, [&] { return pack.between(479, 0, 2); }, "an in-between of the wrong size");
    check(isSolid(pack.between(479, 0, 3), 80, 96, {33, 2, 3, 255}), "the one after it loads");

    // Gaps: what comes after isn't used, and the log says so once.
    const fs::path gaps = dir / "gaps";
    for (const char* name : {"001-002/1.png", "001-002/2.png", "001-002/4.png", "001-002/7.png", "002-001/2.png"})
        png::save(gaps / "characters" / name, solid(80, 96, {1, 2, 3, 255}));
    lines = logged.size();
    ArtPack holed(gaps.u8string());
    check(logged.size() == lines + 2, "one log line for each folder with a gap");
    check(holed.changes().size() == 1 && holed.changes()[0].count == 2, "the pictures before the gap are used");
    check(holed.between(1, 2, 2) && !holed.between(1, 2, 4) && !holed.between(2, 1, 2), "those after it aren't");
    check(logged.size() == lines + 2, "and it isn't logged again");
    check(!holed.empty(), "in-betweens alone make a pack");

    png::save(dir / "just/characters/001-002/2.png", solid(80, 96, {1, 2, 3, 255}));
    check(ArtPack((dir / "just").u8string()).empty(), "nothing before the gap: nothing usable");
}

void headings(const fs::path& dir) {
    auto save = [&](const std::string& name, int n, int w = 80) {
        png::save(dir / "characters" / name, solid(w, 96, {uint8_t(n), 2, 3, 255}));
    };
    save("001.png", 1);
    save("001-002/1.png", 2);
    save("Side/001.PNG", 11);
    save("side/001-002/1.png", 12);
    save("side/001-002/2.png", 13);
    save("side/001-002/4.png", 99);  // after a gap
    save("side/000-000/1.png", 14);
    save("up/001.png", 21);
    save("up/002.png", 22, 81);  // the wrong size
    save("down/001-000/1.png", 31);
    for (const char* name : {"left/001.png", "right/001.png", "side/480.png", "side/1.png", "side/up/001.png",
                             "side/001-002/up/1.png", "001-002/side/1.png", "side/walk/1.png"})
        save(name, 99);
    const size_t lines = logged.size();
    ArtPack pack(dir.u8string());
    check(logged.size() == lines + 1 && logged.back().find("side/001-002/") != std::string::npos,
          "headings: one line, for the gap");
    const auto& all = pack.changes();
    auto is = [&](size_t i, View view, int from, int to, int count) {
        return i < all.size() && all[i].view == view && all[i].from == from && all[i].to == to && all[i].count == count;
    };
    check(all.size() == 4 && is(0, View::Own, 1, 2, 1) && is(1, View::Side, 0, 0, 1) && is(2, View::Side, 1, 2, 2) &&
              is(3, View::Down, 1, 0, 1),
          "headings: the changes by view");
    auto shows = [](const Image* img, int n) { return isSolid(img, 80, 96, {uint8_t(n), 2, 3, 255}); };
    check(shows(pack.man(1), 1) && shows(pack.man(1, View::Side), 11) && shows(pack.man(1, View::Up), 21) &&
              !pack.man(1, View::Down),
          "headings: each folder has its own frames");
    check(pack.hasMan(1, View::Side) && !pack.hasMan(0, View::Side) && pack.hasMan(2, View::Up) &&
              !pack.hasMan(2) && !pack.hasMan(1, View::Down) && !pack.hasMan(480, View::Side),
          "headings: which there are");
    check(shows(pack.between(1, 2, 1), 2) && shows(pack.between(1, 2, 2, View::Side), 13) &&
              shows(pack.between(0, 0, 1, View::Side), 14) && !pack.between(1, 2, 1, View::Up) &&
              !pack.between(1, 2, 4, View::Side) && shows(pack.between(1, 0, 1, View::Down), 31),
          "headings: and its own in-betweens");
    rejected(pack, [&] { return pack.man(2, View::Up); }, "headings: the wrong size");
    check(logged.back().find("characters/up/002.png") != std::string::npos &&
              logged.back().find("ordinary frame") != std::string::npos,
          "headings: the log says what shows instead");
    png::save(dir / "only/characters/up/000.png", solid(80, 96, {1, 2, 3, 255}));
    check(!ArtPack((dir / "only").u8string()).empty(), "headings alone make a pack");
}

// A likely mistake, such as a pack one folder too deep: say so, once.
void nothingUsable(const fs::path& dir) {
    const png::Bytes man = solid(80, 96, {1, 2, 3, 255});
    for (const char* name : {"hd/characters/000.png", "preview.png", "tiles/07.png", "tiles/spring/7.png",
                             "tiles/spring/60.png", "characters/480.png", "characters/01.png", "icons/100.png",
                             "icons/a1.png"})
        png::save(dir / name, man);
    const size_t lines = logged.size();
    ArtPack pack(dir.u8string());
    check(pack.empty() && logged.size() == lines + 1, "a folder with no pieces in it: empty, and one log line");
}

void unlistable(const fs::path& dir) {
    png::save(dir / "one/characters/000.png", solid(80, 96, {1, 2, 3, 255}));
    png::save(dir / "one/icons/00.png", solid(80, 96, {1, 2, 3, 255}));
    png::save(dir / "all/icons/00.png", solid(80, 96, {1, 2, 3, 255}));
    for (const fs::path& shut : {dir / "one/characters", dir / "all"}) fs::permissions(shut, fs::perms::none);
    std::error_code listable;
    fs::directory_iterator(dir / "all", listable);
    if (listable) {  // not on Windows, nor for root
        size_t lines = logged.size();
        ArtPack one((dir / "one").u8string());
        check(!one.empty() && logged.size() == lines + 1, "a folder that can't be listed: one log line");
        check(one.icon(0) != nullptr, "and the rest of the pack is used");
        lines = logged.size();
        ArtPack all((dir / "all").u8string());
        check(all.empty() && logged.size() == lines + 1, "the pack's own folder can't be listed: one log line");
    }
    for (const fs::path& shut : {dir / "one/characters", dir / "all"}) fs::permissions(shut, fs::perms::owner_all);
}

void noFolder(const fs::path& dir) {
    const size_t lines = logged.size();
    ArtPack pack((dir / "nothing here").u8string());
    check(pack.empty() && logged.size() == lines + 1, "a missing folder is an empty pack and one log line");
    check(!pack.cube(0, 0) && !pack.man(0) && !pack.icon(0) && !pack.backdrop(), "an empty pack has nothing");
    check(pack.problems() == 0 && logged.size() == lines + 1, "and says no more about it");
    fs::create_directories(dir / "empty");
    check(ArtPack((dir / "empty").u8string()).empty() && logged.size() == lines + 2,
          "an empty folder is an empty pack and one log line");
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
    clashes(top / "clashes");
    inBetweens(top / "in-betweens");
    headings(top / "headings");
    nothingUsable(top / "too deep");
    unlistable(top / "shut");
    noFolder(top / "none");
    fs::remove_all(top);
    for (const std::string& line : logged) std::printf("log: %s\n", line.c_str());
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
