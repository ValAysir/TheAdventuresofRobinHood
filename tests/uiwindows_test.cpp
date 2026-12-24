// The save window and the questions on parchment (src/uiwindows.h): every state in
// its place at every width, and clicks land on what is drawn. With a TrueType font
// (first argument, or RH_UI_FONT in the environment) text is measured with it.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "artpack.h"
#include "uifont.h"
#include "uiwindows.h"

using namespace rh;

namespace {

int fails = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what.c_str());
    ++fails;
}

constexpr int CANVAS_H = 1200;
constexpr int WIDTHS[] = {320 * 5, 384 * 5, 426 * 5, 640 * 5};
std::unique_ptr<UiFont> font;

int measure(const std::string& words, int size) {
    return font ? font->width(words, size) : int(words.size()) * size * 2 / 5;
}

SlotList someSlots() {
    SlotList s{};
    for (const int i : {int(QUICK), int(AUTO), int(SLOT1), SLOT1 + 1, SLOT1 + 2}) {
        SlotMeta& m = s[size_t(i)];
        m.used = true;
        m.savedAt = 1798000000 + i * 86400;
        m.season = 1;  // the longest names and numbers
        m.year = 28;
        m.day = 128;
    }
    s[SLOT1 + 2].damaged = true;
    s[SLOT1 + 1].thumbW = 80;
    s[SLOT1 + 1].thumbH = 50;
    s[SLOT1 + 1].thumb.assign(80 * 50, 7);
    s[SLOT1 + 1].pal[21] = 200;
    s[SLOT1 + 1].pal[22] = 100;
    s[SLOT1 + 1].pal[23] = 50;
    return s;
}

std::vector<UiItem> named(const UiList& list, const std::string& name) {
    std::vector<UiItem> found;
    for (const UiItem& i : list)
        if (i.name == name) found.push_back(i);
    return found;
}

bool same(const MenuSpot& a, MenuSpot::Kind kind, int slot = -1) { return a.kind == kind && a.slot == slot; }

// The middle and just inside the four edges, `in` pixels from them.
template <class F> bool all(const UiRect& r, int in, F&& f) {
    return f(r.x + r.w / 2, r.y + r.h / 2) && f(r.x + in, r.y + r.h / 2) && f(r.x + r.w - 1 - in, r.y + r.h / 2) &&
           f(r.x + r.w / 2, r.y + in) && f(r.x + r.w / 2, r.y + r.h - 1 - in);
}

UiRect boxOf(const UiItem& i) {
    if (i.kind == UiItem::Text) return {i.at.x, i.at.y - i.size * 3 / 4, measure(i.name, i.size), i.size};
    return i.at;
}
bool within(const UiRect& a, const UiRect& b) {
    return a.x >= b.x && a.y >= b.y && a.x + a.w <= b.x + b.w && a.y + a.h <= b.y + b.h;
}
bool apart(const UiRect& a, const UiRect& b) {
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

void saves(int canvasW) {
    const std::string at = std::to_string(canvasW / 5) + ": ";
    const SlotList slots = someSlots();
    SlotPictures pictures;
    auto big = std::make_shared<Image>();
    pictures[SLOT1] = slotPicture(slots[SLOT1], big);
    pictures[SLOT1 + 1] = slotPicture(slots[SLOT1 + 1], nullptr);
    check(pictures[SLOT1] == big, at + "a save's own picture comes first");
    const auto& small = pictures[SLOT1 + 1];
    check(small && small->w == 80 && small->h == 50 && small->rgba.size() == 16000 && small->rgba[0] == 200 &&
              small->rgba[1] == 100 && small->rgba[2] == 50 && small->rgba[3] == 255,
          at + "without one, the small picture, in its own colours");
    check(!slotPicture(slots[SLOT1 + 2], nullptr) && !slotPicture(slots[SLOT1 + 3], nullptr), at + "or none");
    for (const bool saveTab : {true, false}) {
        SaveMenu menu;
        menu.open(saveTab);
        menu.input(MenuInput::Down, slots);  // slot 2
        for (const bool asking : {false, true}) {
            if (asking && !saveTab) continue;
            const std::string what = at + (saveTab ? "save" : "load") + (asking ? ", asking: " : ": ");
            if (asking) menu.input(MenuInput::Confirm, slots);
            const SaveWindow w = saveWindow(menu, slots, pictures);
            UiList list;
            addSaveWindow(list, canvasW, w, measure);
            check(list[0].kind == UiItem::Fill && list[0].at.w == canvasW && list[0].at.h == CANVAS_H,
                  what + "all behind it is darker");
            const auto sheets = named(list, "window");
            check(sheets.size() == (asking ? 2u : 1u), what + "the sheets");
            UiRect sheet = sheets[0].at;
            sheet = {sheet.x + 16, sheet.y + 16, sheet.w - 32, sheet.h - 32};
            check(sheet.x >= 0 && sheet.x + sheet.w <= canvasW && sheet.x + sheet.w / 2 == canvasW / 2 &&
                  sheet.y >= 0 && sheet.y + sheet.h <= CANVAS_H, what + "whole and in the middle");
            const UiRect room{sheet.x + 24, sheet.y + 24, sheet.w - 48, sheet.h - 48};
            bool whole = true;
            for (const UiItem& i : list)
                if (i.kind != UiItem::Fill && i.name != "window") whole &= within(boxOf(i), room);
            check(whole, what + "everything on the sheet, clear of its edge");

            // Rows.
            std::vector<UiItem> rows;
            for (const UiItem& i : list)
                if (i.name == "row" || i.name == "row-on" || i.name == "row-dim") rows.push_back(i);
            check(rows.size() == size_t(SLOT_COUNT), what + "seven rows");
            bool hit = true;
            for (int i = 0; i < SLOT_COUNT; ++i)
                hit &= all(rows[size_t(i)].at, 0, [&](int x, int y) {
                    const MenuSpot spot = saveWindowAt(canvasW, x, y, asking);
                    return asking ? spot.kind != MenuSpot::Row : same(spot, MenuSpot::Row, i);
                });
            check(hit, what + "a click on a row is on that row, if nothing is asked");
            const char* const looks[2][SLOT_COUNT] = {{"row", "row", "row", "row-on", "row-dim", "row-dim", "row-dim"},
                                                      {"row-dim", "row-dim", "row", "row-on", "row", "row", "row"}};
            bool look = true;
            for (int i = 0; i < SLOT_COUNT; ++i) look &= rows[size_t(i)].name == looks[saveTab][i];
            check(look, what + "chosen, usable and other rows");

            // Words: apart from each other and from the pictures.
            const auto frames = named(list, "frame");
            check(frames.size() == size_t(SLOT_COUNT), what + "seven frames");
            std::vector<UiRect> parts;
            for (const UiItem& f : frames) parts.push_back(f.at);
            for (const UiItem& i : list)
                if (i.kind == UiItem::Text && !(asking && (i.name == menu.question() || i.name == "Yes" ||
                                                           i.name == "No")))
                    parts.push_back(boxOf(i));
            bool clear = true;
            for (size_t a = 0; a < parts.size(); ++a)
                for (size_t b = 0; b < a; ++b) clear &= apart(parts[a], parts[b]);
            check(clear, what + "no words over others or a picture");
            check(named(list, "Empty").size() == 2 && named(list, "Damaged").size() == 1 &&
                      named(list, "Year 28   Summer   Day 128").size() == 4 && named(list, "Slot 5").size() == 1,
                  what + "what is in the rows");
            int shown = 0;
            for (const UiItem& i : list) shown += i.kind == UiItem::Pixels;
            check(shown == 2, what + "the pictures there are");

            // Tabs and buttons.
            const auto open = named(list, "key-on"), key = named(list, "key");
            check(open.size() == 1 && (open[0].at.x < canvasW / 2) == saveTab, what + "the open tab");
            check(all(open[0].at, 0, [&](int x, int y) {
                      return same(saveWindowAt(canvasW, x, y, asking), asking ? MenuSpot::Nothing : saveTab ? MenuSpot::SaveTab : MenuSpot::LoadTab);
                  }) && all(key[0].at, 0, [&](int x, int y) {
                      return same(saveWindowAt(canvasW, x, y, asking), asking ? MenuSpot::Nothing : saveTab ? MenuSpot::LoadTab : MenuSpot::SaveTab);
                  }), what + "a click on a tab");
            const auto a = named(list, "button-a"), b = named(list, "button-b");
            const auto words = named(list, saveTab ? "Save here" : "Load this"), close = named(list, "Close");
            auto on = [&](const UiRect& r, MenuSpot::Kind kind) {
                return all(r, 0, [&](int x, int y) { return same(saveWindowAt(canvasW, x, y, asking), kind); });
            };
            check(on(a[0].at, asking ? MenuSpot::Nothing : MenuSpot::Confirm) &&
                      on(boxOf(words[0]), asking ? MenuSpot::Nothing : MenuSpot::Confirm),
                      what + "Save here or Load this");
            check(on(b[0].at, asking ? MenuSpot::Nothing : MenuSpot::Back) &&
                      on(boxOf(close[0]), asking ? MenuSpot::Nothing : MenuSpot::Back), what + "Close");
            const MenuSpot::Kind beside = asking ? MenuSpot::Nothing : MenuSpot::Outside;
            check(same(saveWindowAt(canvasW, sheet.x - 1, 600, asking), beside) &&
                      same(saveWindowAt(canvasW, sheet.x + sheet.w, 600, asking), beside) &&
                      same(saveWindowAt(canvasW, canvasW / 2, sheet.y - 1, asking), beside) &&
                      same(saveWindowAt(canvasW, -50, -50, asking), beside), what + "beside the sheet");
            if (asking) {
                check(named(list, "Overwrite Slot 2?").size() == 1, what + "the question");
                bool only = true;  // everywhere: Yes and No are the buttons, and all the rest is nothing
                for (int y = -10; y < CANVAS_H + 10; y += 7)
                    for (int x = -10; x < canvasW + 10; x += 7) {
                        const Answer answer = questionAt(canvasW, x, y);
                        only &= same(saveWindowAt(canvasW, x, y, true), answer == Answer::Yes ? MenuSpot::Confirm
                                                                        : answer == Answer::No ? MenuSpot::Back
                                                                                               : MenuSpot::Nothing);
                    }
                check(only, what + "nothing else answers it");
                check(all(key[1].at, 8, [&](int x, int y) {
                          return same(saveWindowAt(canvasW, x, y, true), MenuSpot::Confirm); }) &&
                          all(key[2].at, 8, [&](int x, int y) {
                              return same(saveWindowAt(canvasW, x, y, true), MenuSpot::Back); }),
                      what + "Yes and No");
                check(same(saveWindowAt(canvasW, canvasW / 2, 540, true), MenuSpot::Nothing), what + "its words");
            }
        }
    }
    // The hand's hint is another row than the keys' choice, and doesn't replace it.
    SaveMenu menu;
    menu.open(true);
    SaveWindow w = saveWindow(menu, slots, pictures);
    w.pointed = SLOT1 + 3;
    UiList list;
    addSaveWindow(list, canvasW, w, measure);
    const auto on = named(list, "row-on");
    check(on.size() == 2 && on[0].opacity == 1 && on[1].opacity < 0.5, at + "the row under the hand");
    menu.close();
    check(!saveWindow(menu, slots, pictures).shown, at + "closed");
}

void question(int canvasW) {
    const std::string at = std::to_string(canvasW / 5) + ", question: ";
    for (const Answer pointed : {Answer::None, Answer::Yes, Answer::No}) {
        UiList list;
        addQuestion(list, canvasW, {true, "Start a new game?", pointed}, measure);
        UiRect sheet = named(list, "window")[0].at;
        sheet = {sheet.x + 16, sheet.y + 16, sheet.w - 32, sheet.h - 32};
        std::vector<UiItem> keys;
        for (const UiItem& i : list)
            if (i.name == "key" || i.name == "key-on") keys.push_back(i);
        check(keys.size() == 2 && (keys[0].name == "key-on") == (pointed == Answer::Yes) &&
                  (keys[1].name == "key-on") == (pointed == Answer::No),
                  at + "a button looks chosen under the hand only");
        for (size_t k = 0; k < 2; ++k) {
            const UiItem word = named(list, k ? "No" : "Yes")[0], badge = named(list, k ? "button-b" : "button-a")[0];
            const UiRect face{keys[k].at.x + 5, keys[k].at.y + 4, keys[k].at.w - 10, keys[k].at.h - 11};
            check(within(boxOf(word), face) && within(badge.at, face) && apart(boxOf(word), badge.at),
                  at + "its word and badge on it");
            bool exact = true;  // pixel by pixel
            for (int y = 0; y < CANVAS_H; ++y)
                for (int x = 0; x < canvasW; ++x)
                    exact &= (questionAt(canvasW, x, y) == (k ? Answer::No : Answer::Yes)) ==
                             !apart(face, {x, y, 1, 1});
            check(exact, at + "a click counts on the button and nowhere else");
        }
        check(within(boxOf(named(list, "Start a new game?")[0]),
                     {sheet.x + 26, sheet.y + 26, sheet.w - 52, sheet.h - 52}) &&
                  sheet.x + sheet.w / 2 == canvasW / 2 && sheet.y + sheet.h / 2 == CANVAS_H / 2, at + "in the middle");
    }
}

}  // namespace

int main(int argc, char** argv) {
    const char* const chosen = std::getenv("RH_UI_FONT");
    const std::string path = chosen ? chosen : argc > 1 ? argv[1] : "";
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    std::vector<uint8_t> file{std::istreambuf_iterator<char>(in), {}};
    std::string why;
    if (!file.empty()) font = UiFont::load(std::move(file), why);
    if (!font) std::printf("No font: text is measured roughly\n");
    for (const int w : WIDTHS) {
        saves(w);
        question(w);
    }
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
