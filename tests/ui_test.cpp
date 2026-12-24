// The high-resolution interface: which groups an art pack turns on, how text is
// measured and drawn, what UiDraw paints, and where the calendar goes. The
// checks of text need a TrueType font (first argument, or RH_UI_FONT in the
// environment); without one they are skipped, and it says so.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "artpack.h"
#include "png_writer.h"
#include "report.h"
#include "uiart.h"
#include "uidraw.h"
#include "uifont.h"
#include "uilist.h"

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

using Rgba = std::array<uint8_t, 4>;

png::Bytes solid(int w, int h, Rgba c) {
    png::Bytes px;
    for (int k = 0; k < w * h; ++k) px.insert(px.end(), c.begin(), c.end());
    return png::encode(w, h, 8, 6, px);
}

// The slip: red corners (each pixel its own), green edges, blue middle.
Rgba slipPixel(int x, int y) {
    const bool cx = x < 24 || x >= 240 - 24, cy = y < 24 || y >= 60 - 24;
    if (cx && cy) return {uint8_t(255 - x % 100), uint8_t(y), 0, 255};
    if (cx || cy) return {0, 200, 0, 255};
    return {0, 0, 200, 255};
}

png::Bytes slipPng() {
    png::Bytes px;
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 240; ++x)
            for (uint8_t v : slipPixel(x, y)) px.push_back(v);
    return png::encode(240, 60, 8, 6, px);
}

png::Bytes readAll(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// A pack with every piece of these groups, and the font if there is one.
void writePack(const fs::path& dir, const std::vector<UiGroup>& groups, const png::Bytes& font) {
    for (const UiPiece& p : uiPieces())
        for (const UiGroup g : groups)
            if (std::find(p.groups.begin(), p.groups.end(), g) != p.groups.end())
                png::save(dir / "ui" / (p.name + ".png"),
                          p.name == "slip" ? slipPng() : solid(p.w, p.h, {200, 100, 50, 255}));
    if (!font.empty()) png::save(dir / "ui" / "font.ttf", font);
}

// A canvas on SDL's software renderer.
struct Screen {
    static constexpr int W = 1600, H = 1200;
    std::unique_ptr<SDL_Surface, void (*)(SDL_Surface*)> surface{
        SDL_CreateRGBSurfaceWithFormat(0, 320, 200, 32, SDL_PIXELFORMAT_ARGB8888), SDL_FreeSurface};
    std::unique_ptr<SDL_Renderer, void (*)(SDL_Renderer*)> renderer{SDL_CreateSoftwareRenderer(surface.get()),
                                                                    SDL_DestroyRenderer};
    std::unique_ptr<SDL_Texture, void (*)(SDL_Texture*)> canvas{
        SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W, H),
        SDL_DestroyTexture};
    std::vector<uint32_t> px;

    void clear() {
        SDL_SetRenderTarget(renderer.get(), canvas.get());
        SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
        SDL_RenderClear(renderer.get());
        SDL_SetRenderTarget(renderer.get(), nullptr);
    }
    void read() {
        px.assign(size_t(W) * H, 0);
        SDL_SetRenderTarget(renderer.get(), canvas.get());
        SDL_RenderReadPixels(renderer.get(), nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), W * 4);
        SDL_SetRenderTarget(renderer.get(), nullptr);
    }
    uint32_t at(int x, int y) const { return px[size_t(y) * W + size_t(x)] & 0xFFFFFF; }
    // What isn't black: x0, y0, x1, y1 (outside); all 0 if nothing.
    std::array<int, 4> inked() const {
        std::array<int, 4> b{W, H, 0, 0};
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (at(x, y)) b = {std::min(b[0], x), std::min(b[1], y), std::max(b[2], x + 1), std::max(b[3], y + 1)};
        return b[2] ? b : std::array<int, 4>{};
    }
};

uint32_t rgb(const Rgba& c) { return uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2]; }

const std::vector<UiGroup> EVERY = {UiGroup::Base,    UiGroup::Calendar, UiGroup::Panel,   UiGroup::Pad,
                                    UiGroup::Pointer, UiGroup::Speech,   UiGroup::Windows, UiGroup::Status};

void pieces() {
    int icons = 0;
    for (const UiPiece& p : uiPieces()) {
        check(UiArt::piece(p.name) == &p, p.name + " is found by its name, and named once");
        check(p.borderX * 2 < p.w && p.borderY * 2 < p.h, p.name + ": the borders fit");
        icons += p.name.compare(0, 5, "icon-") == 0;
    }
    check(icons == 54 && UiArt::piece("icon-17-red") && !UiArt::piece("icon-18"), "18 icons in three states");
    check(!UiArt::piece("nothing"), "no such piece");
}

// Where the calendar goes needs no font: 20 pixels a letter.
void calendarPlace() {
    const UiMeasure measure = [](const std::string& words, int) { return int(words.size()) * 20; };
    for (const int width : {320, 384, 426, 640}) {
        const std::string at = " at " + std::to_string(width);
        const int canvasW = width * 5;
        GameDate date;
        date.year = 12;
        date.season = 2;
        date.day = 88;
        UiList list;
        const UiRect r = addCalendar(list, canvasW, date, measure);
        check(r.x + r.w == canvasW - 30 && r.y == 30 && r.h == 66, "the calendar is in the top right corner" + at);
        check(r.x >= 64 * 5, "the calendar is clear of the panel" + at);
        check(list.size() == 3 && list[0].kind == UiItem::Plate && list[0].name == "slip" &&
                  list[0].at.x == r.x - 10 && list[0].at.y == 20 &&
                  list[0].at.w == r.w + 20 && list[0].at.h == 86 &&
                  list[1].name == "season-2" && list[2].kind == UiItem::Text &&
                  list[2].name == "Year 12   Autumn   Day 88", "slip, emblem and words, in that order" + at);
        check(list[1].at.x == r.x + 13 && list[1].at.y == r.y + 11 &&
                  list[2].at.x == r.x + 68 && list[2].at.y == r.y + 46 &&
                   list[1].at.y + list[1].at.h <= r.y + r.h &&
                  list[1].at.x + list[1].at.w <= list[2].at.x, "the emblem is on the slip, before the words" + at);
        check(list[2].at.x + measure(list[2].name, list[2].size) <= r.x + r.w - 20, "the words end on the slip" + at);
        const UiRect saved = addNotice(list, canvasW, NOTICE_TOP, "Saved", -1, measure);
        check(saved.y - 10 >= r.y + r.h && saved.x + saved.w == r.x + r.w && list.size() == 5,
              "a notice goes below it, without an emblem" + at);
    }
}

void badFonts(const fs::path& dir, const png::Bytes& font) {
    auto turnedDown = [&](const char* name, const png::Bytes& file, const std::string& what) {
        writePack(dir / name, EVERY, file);
        logged.clear();
        ArtPack pack((dir / name).u8string());
        UiArt art(pack);
        for (int k = 0; k < 2; ++k)
            for (const UiGroup g : EVERY)
                check(art.has(g) == (g == UiGroup::Pointer), what + ": only the pointer does without");
        check(logged.size() == 1, what + ": one line in the log");
    };
    turnedDown("nofont", {}, "no font");
    png::save(dir / "emptyfont/ui/font.ttf", {});
    turnedDown("emptyfont", {}, "an empty font file");
    check(!logged.empty() && logged[0].find("font.ttf: ") != std::string::npos,
          "an empty font file: the line says why");
    turnedDown("textfont", {'h', 'e', 'l', 'l', 'o', ' ', 'w', 'o', 'r', 'l', 'd', '.', '.', '.'}, "text for a font");
    if (font.empty()) return;
    png::Bytes cut(font.begin(), font.begin() + std::ptrdiff_t(font.size() / 2));
    turnedDown("cutfont", cut, "half a font");
    // One wrong byte anywhere in it.
    std::string why;
    int accepted = 0;
    bool harmless = true;
    const size_t tables = size_t(font[4]) << 8 | font[5];
    for (size_t at = 0; at < font.size(); at += at < 12 + tables * 16 ? 1 : 97) {
        png::Bytes bad = font;
        bad[at] ^= 0x41;
        if (const auto f = UiFont::load(bad, why)) {
            f->draw("Year 12   Autumn   Day 88", 42);  // nor may it crash
            ++accepted;
            // In the header's search hints, the name of a table it can do without, or the whole file's sum.
            const bool name = at >= 12 && at < 12 + tables * 16 && (at - 12) % 16 < 4;
            harmless &= (at >= 6 && at < 12) || name || at >= 12 + tables * 16;
        }
    }
    check(harmless && accepted <= 6 + int(tables) * 4 + 4, "a damaged font is turned down");
}

void groups(const fs::path& dir, const png::Bytes& font) {
    writePack(dir / "all", EVERY, font);
    {
        logged.clear();
        ArtPack pack((dir / "all").u8string());
        UiArt art(pack);
        for (const UiGroup g : EVERY) check(art.has(g), "a whole pack: every group is on");
        check(logged.empty(), "a whole pack: nothing to log");
        check(art.font() != nullptr, "the font is there");
        const UiPiece& panel = *UiArt::piece("panel");
        check(art.image(panel) && art.image(panel)->w == 320, "a picture");
        art.release();
        check(art.image(panel) != nullptr, "a picture again after release()");
    }
    {   // capitals don't matter
        writePack(dir / "capitals", {UiGroup::Base}, font);
        png::save(dir / "capitals2/UI/Slip.PNG", slipPng());
        png::save(dir / "capitals2/UI/Font.TTF", font);
        ArtPack pack((dir / "capitals2").u8string());
        check(!pack.empty() && UiArt(pack).has(UiGroup::Base), "names in capitals; ui/ alone makes a pack");
    }
    {   // one missing, one bad: only their groups
        writePack(dir / "holes", EVERY, font);
        fs::remove(dir / "holes/ui/season-2.png");
        png::save(dir / "holes/ui/tail.png", solid(40, 199, {1, 2, 3, 255}));
        logged.clear();
        ArtPack pack((dir / "holes").u8string());
        UiArt art(pack);
        for (int k = 0; k < 3; ++k)
            for (const UiGroup g : EVERY)
                check(art.has(g) == (g != UiGroup::Calendar && g != UiGroup::Speech),
                      "a hole turns off its group only");
        check(logged.size() == 2 && logged[0].find("ui/season-2.png") != std::string::npos &&
                  logged[1].find("40x199 instead of 40x200") != std::string::npos, "one line for each");
    }
    {   // a picture of two groups
        writePack(dir / "shared", EVERY, font);
        png::save(dir / "shared/ui/icon-03-grey.png", {'n', 'o'});
        logged.clear();
        ArtPack pack((dir / "shared").u8string());
        UiArt art(pack);
        for (const UiGroup g : EVERY)
            check(art.has(g) == (g != UiGroup::Panel && g != UiGroup::Pad), "a bad icon turns off panel and pad view");
        check(logged.size() == 1, "and is logged once");
    }
    {   // the faces can be left out: nobody asks for them, nothing goes off
        const std::vector<std::string> faces = {"portrait-hurt", "portrait-hurt-red", "portrait-weak", "portrait-weak-red"};
        int optional = 0;
        for (const UiPiece& p : uiPieces()) optional += p.optional;
        check(optional == 4, "four pieces can be left out");
        for (const std::string& name : faces) {
            const UiPiece* const p = UiArt::piece(name);
            check(p && p->optional && p->w == 120 && p->h == 120, name + " can be left out");
            if (!p) return;
        }
        writePack(dir / "faceless", EVERY, font);
        for (const std::string& name : faces) fs::remove(dir / "faceless/ui" / (name + ".png"));
        for (const bool bad : {false, true}) {
            if (bad) png::save(dir / "faceless/ui/portrait-hurt.png", solid(120, 119, {1, 2, 3, 255}));
            logged.clear();
            ArtPack pack((dir / "faceless").u8string());
            UiArt art(pack);
            for (int k = 0; k < 3; ++k) {
                for (const UiGroup g : EVERY) check(art.has(g), "without the faces every group is on");
                for (const std::string& name : faces) check(!art.image(*UiArt::piece(name)), "no " + name);
            }
            check(logged.size() == size_t(bad), "faces: a line for the bad one, none for a missing one");
            check(!bad || logged[0].find("ui/portrait-hurt.png: ") != std::string::npos, "the line names it");
        }
    }
    {   // a pack from before
        png::save(dir / "old/icons/01.png", solid(80, 96, {1, 2, 3, 255}));
        logged.clear();
        ArtPack pack((dir / "old").u8string());
        UiArt art(pack);
        for (const UiGroup g : EVERY) check(!art.has(g), "a pack without ui/: nothing is on");
        check(logged.empty(), "a pack without ui/: nothing to log");
    }
}

void text(const png::Bytes& file, bool ours) {
    std::string why;
    const auto font = UiFont::load(file, why);
    check(font != nullptr, "the font loads: " + why);
    if (!font) return;
    for (const char* words : {"Year 12   Autumn   Day 88", "Saved", "fjord AVAWA Ty.", "Ça été", "1"})
        for (const int size : {20, 42, 50}) {
            const UiFont::Line line = font->draw(words, size);
            const int w = font->width(words, size), slack = size / 6 + 1;
            check(line.w > 0 && line.left >= -slack && line.left <= slack && line.left + line.w <= w + slack &&
                      line.left + line.w >= w - slack, std::string("as wide as measured: ") + words);
            // The words reach the picture's edges, but for a pixel too faint to count.
            int left = 0, right = 0, top = 0, bottom = 0;
            for (int y = 0; y < line.h; ++y)
                for (int x = 0; x < line.w; ++x) {
                    const int a = line.alpha[size_t(y * line.w + x)];
                    if (x < 2) left += a;
                    if (x >= line.w - 2) right += a;
                    if (y < 2) top += a;
                    if (y >= line.h - 2) bottom += a;
                }
            check(left && right && top && bottom, std::string("the picture fits: ") + words);
        }
    check(font->width("", 42) == 0 && font->draw("", 42).w == 0, "no words");
    check(font->width("   ", 42) > 0 && font->draw("   ", 42).w == 0, "spaces take room and show nothing");
    check(font->width("ab", 42) <= font->width("a", 42) + font->width("b", 42) + 2, "widths add up");
    // Letters with accents: a glyph of their own, taller than the bare one.
    const std::pair<const char*, const char*> accents[] = {{"\xC3\xA9", "e"}, {"\xC3\xA0", "a"}, {"\xC3\xBC", "u"},
                                                           {"\xC3\xB1", "n"}, {"\xC3\x89", "E"}, {"\xC3\x96", "O"}};
    const UiFont::Line none = font->draw("\xE2\xBF\xBF", 60);  // U+2FFF, which no font has
    for (const auto& [accented, bare] : accents) {
        const UiFont::Line a = font->draw(accented, 60), b = font->draw(bare, 60);
        check(a.top < b.top && a.alpha != none.alpha, std::string("an accent over ") + bare);
    }
    int missing = 0;
    for (int c = 0xA1; c <= 0xFF; ++c) {
        if (c == 0xAD) continue;  // the soft hyphen
        const char utf8[3] = {char(0xC0 | c >> 6), char(0x80 | (c & 0x3F)), 0};
        const UiFont::Line line = font->draw(utf8, 60);
        missing += line.w == 0 || line.alpha == none.alpha;
    }
    check(missing == 0, "every Latin-1 character is there");
    check(font->draw("\xFF", 60).alpha == font->draw("\xC3", 60).alpha, "bytes that aren't UTF-8 do no harm");
    if (!ours) return;
    // Lining figures: all as tall as each other, on the baseline, and about as tall as H.
    const UiFont::Line capital = font->draw("H", 100);
    for (char d = '0'; d <= '9'; ++d) {
        const UiFont::Line line = font->draw(std::string(1, d), 100);
        check(std::abs(line.top - capital.top) <= 5 && std::abs(line.top + line.h) <= 3,
              std::string("as tall as a capital, on the line: ") + d);
    }
}

void drawing(const fs::path& dir, const png::Bytes& font) {
    writePack(dir / "draw", EVERY, font);
    ArtPack pack((dir / "draw").u8string());
    UiArt art(pack);
    check(art.has(UiGroup::Base) && art.has(UiGroup::Calendar), "the pack to draw with");
    Screen screen;
    UiDraw ui(screen.renderer.get(), art);
    auto paint = [&](const UiList& list, SDL_Color light = {255, 255, 255, 255}) {
        screen.clear();
        const bool drawn = ui.draw(list, screen.canvas.get(), light);
        screen.read();
        return drawn;
    };

    // Plates: wider and taller than drawn, as drawn, and smaller than the corners.
    for (const UiRect at : {UiRect{100, 50, 700, 300}, UiRect{100, 50, 240, 60}, UiRect{7, 9, 300, 66}}) {
        check(paint({uiPlate("slip", at)}), "a plate is drawn");
        bool corners = true, edges = true, middle = true;
        for (int y = 0; y < at.h; ++y)
            for (int x = 0; x < at.w; ++x) {
                const bool left = x < 24, right = x >= at.w - 24, top = y < 24, bottom = y >= at.h - 24;
                const uint32_t got = screen.at(at.x + x, at.y + y);
                if ((left || right) && (top || bottom))
                    corners &= got == rgb(slipPixel(left ? x : x - at.w + 240, top ? y : y - at.h + 60));
                else if (left || right || top || bottom) edges &= got == rgb({0, 200, 0, 255});
                else middle &= got == rgb({0, 0, 200, 255});
            }
        check(corners, "a plate's corners are as drawn");
        check(edges && middle, "a plate's edges and middle are stretched");
        check(screen.inked() == std::array<int, 4>{at.x, at.y, at.x + at.w, at.y + at.h}, "a plate stays in its place");
    }
    check(paint({uiPlate("slip", {100, 50, 30, 20})}) &&
              screen.inked() == std::array<int, 4>{100, 50, 130, 70}, "a tiny plate still fits its place");

    // Pictures: opacity and the game's fading.
    UiItem emblem = uiPicture("season-1", {10, 20, 44, 44});
    check(paint({emblem}) && screen.at(30, 40) == rgb({200, 100, 50, 255}), "a picture");
    emblem.opacity = 0.5;
    check(paint({emblem}) && std::abs(int(screen.at(30, 40) >> 16) - 100) <= 2, "half see-through");
    emblem.opacity = 1;
    check(paint({emblem}, {128, 128, 128, 255}) && std::abs(int(screen.at(30, 40) >> 16) - 100) <= 2, "darkened");
    check(paint({emblem}) && screen.at(30, 40) == rgb({200, 100, 50, 255}), "and bright again");

    // A part of a picture, and one turned a quarter clockwise: in the slip every corner pixel is its own.
    check(paint({uiPart("slip", {2, 3, 20, 15}, {50, 60, 20, 15})}) &&
              screen.inked() == std::array<int, 4>{50, 60, 70, 75}, "a part goes where it is told");
    bool same = true;
    for (int y = 0; y < 15; ++y)
        for (int x = 0; x < 20; ++x) same &= screen.at(50 + x, 60 + y) == rgb(slipPixel(2 + x, 3 + y));
    check(same, "a part of a picture");
    for (const bool part : {false, true}) {
        const UiRect from = part ? UiRect{2, 3, 19, 14} : UiRect{0, 0, 240, 60};
        UiItem turned = uiTurned("slip", {70, 30, from.h, from.w});
        if (part) turned.from = from;
        check(paint({turned}) && screen.inked() == std::array<int, 4>{70, 30, 70 + from.h, 30 + from.w},
              "a turned picture is where it is told");
        same = true;
        for (int y = 0; y < from.h; ++y)
            for (int x = 0; x < from.w; ++x)
                same &= screen.at(70 + from.h - 1 - y, 30 + x) == rgb(slipPixel(from.x + x, from.y + y));
        check(same, "a quarter clockwise");
    }

    // A plain colour, solid and over what is there.
    check(paint({uiFill({5, 6, 30, 20}, {10, 200, 30}, 1)}) && screen.at(5, 6) == rgb({10, 200, 30, 255}) &&
              screen.inked() == std::array<int, 4>{5, 6, 35, 26}, "a plain colour");
    check(paint({emblem, uiFill({0, 0, Screen::W, Screen::H}, {0, 0, 0}, 0.45)}) &&
              std::abs(int(screen.at(30, 40) >> 16) - 110) <= 2, "dimming what is behind");

    // Text: where it was measured to be, in its colour.
    const std::string words = "Year 1   Spring   Day 20";
    check(paint({uiText(words, 300, 200, 42, {255, 0, 0})}), "text is drawn");
    const std::array<int, 4> ink = screen.inked();
    const int w = ui.textWidth(words, 42);
    check(w > 200 && std::abs(ink[0] - 300) <= 8 && std::abs(ink[2] - 300 - w) <= 8, "text is as wide as measured");
    check(ink[1] > 200 - 42 && ink[1] < 200 - 15 && ink[3] >= 200 && ink[3] < 200 + 20, "text is on its baseline");
    uint32_t others = 0, reddest = 0;
    for (const uint32_t c : screen.px) {
        others |= c & 0xFFFF;
        reddest = std::max(reddest, c >> 16 & 0xFF);
    }
    check(others == 0 && reddest == 255, "text is in its colour");

    // Everything is made once and kept, also over the end of render targets.
    const UiMeasure measure = [&](const std::string& t, int size) { return ui.textWidth(t, size); };
    UiList calendar;
    const UiRect slip = addCalendar(calendar, Screen::W, gameDate(1, 0, 100), measure);
    check(paint(calendar), "the calendar is drawn");
    check(screen.inked() == std::array<int, 4>{slip.x - 10, slip.y - 10, slip.x + slip.w + 10, slip.y + slip.h + 10},
          "all of it on its slip");
    const std::vector<uint32_t> first = screen.px;
    int made = ui.made();
    for (int k = 0; k < 5; ++k) check(paint(calendar) && screen.px == first, "drawn again it looks the same");
    ui.retry();
    paint(calendar);
    check(ui.made() == made, "nothing is made twice");
    ui.devicesReset();
    check(paint(calendar) && screen.px == first, "the same after the device was lost");
    check(ui.made() == made + int(calendar.size()), "then each is made once more");
    made = ui.made();
    paint(calendar);
    check(ui.made() == made, "and only once");

    // Lines of text no longer used are let go; one in use isn't.
    for (int k = 0; k < 1300; ++k)
        ui.draw({uiText("Saved", 10, 60, 42, UI_INK), uiText(k < 650 ? "a" : "b", 10, 90, 42, UI_INK)},
                screen.canvas.get());
    made = ui.made();
    ui.draw({uiText("Saved", 10, 60, 42, UI_INK)}, screen.canvas.get());
    check(ui.made() == made, "text in use is kept");
    ui.draw({uiText("c", 10, 90, 42, UI_INK)}, screen.canvas.get());
    made = ui.made();
    ui.draw({uiText("a", 10, 90, 42, UI_INK)}, screen.canvas.get());
    check(ui.made() == made + 1, "text not used for long is let go");

    // Made ahead: then drawing makes only the words. A group is read once for both.
    ui.devicesReset();
    made = ui.made();
    check(ui.ready(UiGroup::Calendar) && ui.made() == made + 5, "ready: the slip and four emblems are made");
    check(ui.ready(UiGroup::Calendar) && ui.made() == made + 5, "ready: only once");
    paint(calendar);
    check(ui.made() == made + 6, "ready: only the words are left to make");
    made = ui.made();
    check(ui.ready(UiGroup::Panel) && ui.ready(UiGroup::Pad) && ui.made() == made + 79, "shared pieces are made once");

    // Pixels from memory: made once, made anew for another picture, let go with it.
    auto photo = [](Rgba c) {
        Image img{32, 20, {}};
        for (int k = 0; k < 32 * 20; ++k) img.rgba.insert(img.rgba.end(), c.begin(), c.end());
        return std::make_shared<const Image>(std::move(img));
    };
    made = ui.made();
    std::shared_ptr<const Image> saved = photo({10, 20, 30, 255});
    const std::weak_ptr<const Image> watched = saved;
    for (int k = 0; k < 3; ++k) check(paint({uiPixels(saved, {40, 50, 64, 40})}), "pixels from memory");
    check(screen.at(40, 50) == rgb({10, 20, 30, 255}) && screen.inked() == std::array<int, 4>{40, 50, 104, 90} &&
              ui.made() == made + 1, "pixels: in their place, made once");
    saved = photo({90, 80, 70, 255});
    check(watched.expired() && paint({uiPixels(saved, {40, 50, 64, 40})}) &&
              screen.at(40, 50) == rgb({90, 80, 70, 255}) && ui.made() == made + 2,
          "pixels: another picture shows at once");
    check(ui.textures() > 0, "there are textures");
    const size_t held = ui.textures();
    saved.reset();
    paint({emblem});
    check(ui.textures() == held - 1, "pixels: their texture goes when nobody has them");
    saved = photo({90, 80, 70, 255});
    paint({uiPixels(saved, {40, 50, 64, 40})});
    ui.devicesReset();
    check(paint({uiPixels(saved, {40, 50, 64, 40})}) && screen.at(40, 50) == rgb({90, 80, 70, 255}),
          "pixels: back after the device was lost");
    logged.clear();
    const auto cut = std::make_shared<const Image>(Image{5, 5, {1}});
    const UiList broken = {uiPixels(nullptr, {0, 0, 9, 9}), uiPixels(cut, {0, 0, 9, 9})};
    paint(broken);
    check(paint(broken) && logged.size() == 1, "pixels that aren't whole are left out, with one line");

    // A file that goes bad after the check: that frame fails, then its group is off.
    ui.devicesReset();
    art.release();
    png::save(dir / "draw/ui/season-3.png", {'n', 'o'});
    logged.clear();
    check(!paint({uiPicture("season-3", {0, 0, 44, 44})}), "a file gone bad: the frame isn't whole");
    check(ui.ok() && !art.has(UiGroup::Calendar) && art.has(UiGroup::Base) && logged.size() == 1,
          "a file gone bad: its group is off, with one line");
    check(paint({uiPlate("slip", {0, 0, 240, 60})}), "the rest goes on");

    // A name that is no piece's, by mistake: said once, and not a reason to draw every frame twice.
    logged.clear();
    const UiList wrong = {uiPicture("slop", {0, 0, 44, 44}), uiPlate("slip", {300, 0, 240, 60})};
    paint(wrong);
    check(logged.size() == 1 && logged[0].find("slop") != std::string::npos,
          "an unknown piece: one line with its name");
    for (int k = 0; k < 3; ++k) check(paint(wrong), "an unknown piece: from then on it is left out");
    check(ui.ok() && logged.size() == 1 && screen.inked() == std::array<int, 4>{300, 0, 540, 60},
          "an unknown piece: the rest is drawn, and nothing more is logged");

    // The driver refuses: off until a reset.
    logged.clear();
    SDL_Texture* const noTarget =
        SDL_CreateTexture(screen.renderer.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 8, 8);
    check(!ui.draw({uiPlate("slip", {0, 0, 8, 8})}, noTarget) && !ui.ok() && logged.size() == 1, "the driver refuses");
    check(!paint({uiPlate("slip", {0, 0, 240, 60})}) && logged.size() == 1, "nothing more is tried");
    ui.retry();
    check(paint({uiPlate("slip", {0, 0, 240, 60})}), "until it gets another try");
    SDL_DestroyTexture(noTarget);
}

}  // namespace

int main(int argc, char** argv) {
    const char* const chosen = std::getenv("RH_UI_FONT");
    const std::string path = chosen ? chosen : argc > 1 ? argv[1] : "";
    const png::Bytes font = path.empty() ? png::Bytes() : readAll(path);
    const fs::path dir = "ui_test_packs";
    fs::remove_all(dir);
    pieces();
    calendarPlace();
    badFonts(dir, font);
    if (font.empty()) {
        std::printf("SKIPPED: text, groups and drawing need a font (%s)\n",
                    path.empty() ? "set RH_UI_FONT" : ("can't read " + path).c_str());
    } else {
        std::printf("font: %s\n", path.c_str());
        // Another font may have no lining figures.
        const std::string lining = "lnum";
        text(font, std::search(font.begin(), font.end(), lining.begin(), lining.end()) != font.end());
        groups(dir, font);
        drawing(dir, font);
    }
    fs::remove_all(dir);
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
