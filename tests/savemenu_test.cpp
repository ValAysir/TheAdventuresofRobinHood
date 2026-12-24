// Unit tests for the save window (src/savemenu.h).
#include <algorithm>
#include <cstdio>
#include <vector>

#include "savemenu.h"

using namespace rh;

static int failures = 0;
#define CHECK(expr)                                                                       \
    do {                                                                                  \
        if (!(expr)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
            ++failures;                                                                   \
        }                                                                                 \
    } while (0)

namespace {
SlotList slots() {
    SlotList s{};
    s[QUICK].used = true;
    s[QUICK].savedAt = 50;
    s[SLOT1 + 1].used = true;  // slot 2 used
    s[SLOT1 + 1].savedAt = 100;
    s[SLOT1 + 2].used = true;  // slot 3 damaged
    s[SLOT1 + 2].damaged = true;
    return s;
}
}  // namespace

static void test_save_tab_starts_on_slot1_and_skips_quick_and_auto() {
    SaveMenu m;
    m.open(true);
    CHECK(m.isOpen() && m.saveTab());
    CHECK(m.selected() == SLOT1);
    m.input(MenuInput::Up, slots());
    CHECK(m.selected() == SLOT1);
    m.input(MenuInput::Down, slots());
    CHECK(m.selected() == SLOT1 + 1);
}

static void test_saving_to_empty_slot_is_immediate() {
    SaveMenu m;
    m.open(true);
    const MenuResult r = m.input(MenuInput::Confirm, slots());
    CHECK(r.kind == MenuResult::Save && r.slot == SLOT1);
}

static void test_saving_over_used_slot_asks_first() {
    SaveMenu m;
    m.open(true);
    m.input(MenuInput::Down, slots());  // slot 2 (used)
    MenuResult r = m.input(MenuInput::Confirm, slots());
    CHECK(r.kind == MenuResult::None && m.confirming());
    r = m.input(MenuInput::Confirm, slots());
    CHECK(r.kind == MenuResult::Save && r.slot == SLOT1 + 1);
    CHECK(!m.confirming());
}

static void test_back_cancels_overwrite_prompt_without_saving() {
    SaveMenu m;
    m.open(true);
    m.input(MenuInput::Down, slots());
    m.input(MenuInput::Confirm, slots());
    MenuResult r = m.input(MenuInput::Back, slots());
    CHECK(r.kind == MenuResult::None && !m.confirming() && m.isOpen());
    r = m.input(MenuInput::Back, slots());
    CHECK(r.kind == MenuResult::Close && !m.isOpen());
}

static void test_load_tab_reaches_quicksave_and_loads_used_slots_only() {
    SaveMenu m;
    m.open(true);
    m.input(MenuInput::TabNext, slots());
    CHECK(!m.saveTab());
    for (int i = 0; i < 8; ++i) m.input(MenuInput::Up, slots());
    CHECK(m.selected() == QUICK);
    MenuResult r = m.input(MenuInput::Confirm, slots());
    CHECK(r.kind == MenuResult::Load && r.slot == QUICK);
    m.open(false);
    for (int i = 0; i < 8; ++i) m.input(MenuInput::Up, slots());
    m.input(MenuInput::Down, slots());  // autosave: empty
    r = m.input(MenuInput::Confirm, slots());
    CHECK(r.kind == MenuResult::None);
    m.input(MenuInput::Down, slots());
    m.input(MenuInput::Down, slots());
    m.input(MenuInput::Down, slots());  // slot 3: damaged
    CHECK(m.selected() == SLOT1 + 2);
    r = m.input(MenuInput::Confirm, slots());
    CHECK(r.kind == MenuResult::None);
}

static void test_draw_shows_thumbnail_of_used_slot() {
    SlotList s = slots();
    s[SLOT1 + 1].thumbW = 80;
    s[SLOT1 + 1].thumbH = 50;
    s[SLOT1 + 1].thumb.assign(80 * 50, 77);
    s[SLOT1 + 1].pal[77 * 3] = 1;  // a colour unlike the window's
    s[SLOT1 + 1].pal[77 * 3 + 1] = 222;
    s[SLOT1 + 1].pal[77 * 3 + 2] = 3;
    Palette pal;
    for (int i = 0; i < 256; ++i) pal.rgb[i * 3] = pal.rgb[i * 3 + 1] = pal.rgb[i * 3 + 2] = uint8_t(i);
    pal.rgb[90 * 3] = 1;
    pal.rgb[90 * 3 + 1] = 222;
    pal.rgb[90 * 3 + 2] = 3;
    const int W = 426;
    std::vector<uint8_t> frame(size_t(W) * 200, 0);
    SaveMenu m;
    m.open(true);
    m.draw(frame.data(), W, pal, s);
    int x, y, w, h;
    SaveMenu::rowRect(W, SLOT1 + 1, x, y, w, h);
    int n = 0;
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx) n += frame[size_t(yy * W + xx)] == 90;
    CHECK(n > 100);  // the thumbnail, mapped to the frame's palette
}

static void test_click_on_row_selects_and_confirms() {
    SaveMenu m;
    m.open(true);
    int x, y, w, h;
    SaveMenu::rowRect(426, SLOT1 + 3, x, y, w, h);
    const MenuResult r = m.click(x + 5, y + 5, 426, slots());
    CHECK(m.selected() == SLOT1 + 3);
    CHECK(r.kind == MenuResult::Save && r.slot == SLOT1 + 3);
}

// The 8-bit question's answers can be clicked: on the words, and nowhere else.
static void test_prompt_answers_are_where_they_are_drawn() {
    const char* const question = "Start a new game?";
    Palette pal;
    for (int i = 0; i < 256; ++i)
        pal.rgb[size_t(i * 3)] = pal.rgb[size_t(i * 3 + 1)] = pal.rgb[size_t(i * 3 + 2)] = uint8_t(i);
    for (const int W : {320, 384, 426, 640}) {
        std::vector<uint8_t> frame(size_t(W) * 200, 0);
        drawPrompt(frame.data(), W, pal, question);
        const uint8_t dim = nearestColour(pal, 130, 115, 90);
        int yes = 0, no = 0, missed = 0, left = W, right = 0;
        for (int y = 95; y < 117; ++y)  // the answers' line, without the question's and the edge
            for (int x = 0; x < W; ++x)
                if (frame[size_t(y * W + x)] == dim) {
                    const Answer a = promptAt(x, y, W, question);
                    yes += a == Answer::Yes, no += a == Answer::No, missed += a == Answer::None;
                    left = std::min(left, x), right = std::max(right, x);
                }
        CHECK(yes > 40 && no > 20 && missed == 0);
        int areaYes = 0, areaNo = 0;
        for (int y = -5; y < 205; ++y)
            for (int x = -5; x < W + 5; ++x) {
                const Answer a = promptAt(x, y, W, question);
                areaYes += a == Answer::Yes, areaNo += a == Answer::No;
                if (a == Answer::Yes) CHECK(x >= left - 8 && x < W / 2 && y > 94 && y < 118);
                if (a == Answer::No) CHECK(x <= right + 8 && x > W / 2 && y > 94 && y < 118);
            }
        CHECK(areaYes < 60 * 24 && areaNo < 60 * 24);
        CHECK(promptAt(W / 2, 90, W, question) == Answer::None);  // the question itself
    }
}

static void test_press_on_buttons_does_what_the_keys_do() {
    SaveMenu m;
    CHECK(m.press({MenuSpot::Confirm}, slots()).kind == MenuResult::None);  // closed
    m.open(true);
    CHECK(m.press({MenuSpot::Row, QUICK}, slots()).kind == MenuResult::None && m.selected() == SLOT1);
    m.press({MenuSpot::Row, SLOT1 + 1}, slots());
    CHECK(m.confirming() && m.question() == "Overwrite Slot 2?");
    m.press({MenuSpot::LoadTab}, slots());
    m.press({MenuSpot::Nothing}, slots());
    CHECK(m.confirming() && m.saveTab());
    for (const int slot : {int(SLOT1), SLOT1 + 1, SLOT1 + 2})  // an empty one, the same, another used one
        CHECK(m.press({MenuSpot::Row, slot}, slots()).kind == MenuResult::None && m.confirming());
    CHECK(m.press({MenuSpot::Outside}, slots()).kind == MenuResult::None && m.confirming() && m.isOpen());
    CHECK(m.question() == "Overwrite Slot 2?");
    m.press({MenuSpot::Back}, slots());
    m.press({MenuSpot::Row, SLOT1 + 1}, slots());
    m.press({MenuSpot::Back}, slots());
    CHECK(m.isOpen() && !m.confirming());
    m.press({MenuSpot::Confirm}, slots());
    const MenuResult r = m.press({MenuSpot::Confirm}, slots());
    CHECK(r.kind == MenuResult::Save && r.slot == SLOT1 + 1);
    m.press({MenuSpot::LoadTab}, slots());
    CHECK(!m.saveTab());
    m.press({MenuSpot::LoadTab}, slots());
    CHECK(!m.saveTab());
    CHECK(m.press({MenuSpot::Row, QUICK}, slots()).kind == MenuResult::Load);
    CHECK(m.press({MenuSpot::Outside}, slots()).kind == MenuResult::Close && !m.isOpen());
}

// While it asks, a click overwrites on the word Yes only and cancels on No only, wherever else it is.
static void test_only_yes_overwrites() {
    for (const int W : {320, 426, 640}) {
        int yes = 0, no = 0;
        for (int y = -4; y < 204; y += 2)
            for (int x = -4; x < W + 4; x += 3) {
                SaveMenu m;
                m.open(true);
                m.press({MenuSpot::Row, SLOT1 + 1}, slots());
                const Answer a = promptAt(x, y, W, "Overwrite Slot 2?");
                const MenuResult r = m.click(x, y, W, slots());
                CHECK((r.kind == MenuResult::Save) == (a == Answer::Yes) && (r.kind == MenuResult::Save ||
                                                                             r.kind == MenuResult::None));
                CHECK(m.isOpen() && m.selected() == SLOT1 + 1 && m.confirming() == (a == Answer::None));
                yes += a == Answer::Yes, no += a == Answer::No;
            }
        CHECK(yes > 100 && no > 80);
    }
}

// The answers lie over the rows: the second click of a double click must not be one, nor, after an
// answer, fall on the row beneath.
static void test_a_double_click_counts_once() {
    SaveMenu m;
    m.open(true);
    m.press({MenuSpot::Row, SLOT1 + 1}, slots());
    for (const int clicks : {2, 3})
        for (const auto kind : {MenuSpot::Confirm, MenuSpot::Back, MenuSpot::Row})
            CHECK(m.press({kind, SLOT1 + 1}, slots(), clicks, 100).kind == MenuResult::None && m.confirming());
    CHECK(m.press({MenuSpot::Back}, slots()).kind == MenuResult::None && !m.confirming());
    CHECK(m.press({MenuSpot::Row, SLOT1 + 3}, slots(), 2).kind == MenuResult::None);  // an empty one
    CHECK(m.press({MenuSpot::Row, SLOT1 + 1}, slots(), 2).kind == MenuResult::None && !m.confirming());
    CHECK(m.press({MenuSpot::Row, SLOT1 + 3}, slots()).kind == MenuResult::Save);
    // Clicks in quick succession that no question came between count as ever.
    m.press({MenuSpot::LoadTab}, slots());
    m.press({MenuSpot::SaveTab}, slots(), 2);
    CHECK(m.saveTab());
    m.press({MenuSpot::Row, SLOT1 + 1}, slots(), 3);
    CHECK(m.confirming() && m.press({MenuSpot::Confirm}, slots(), 4).kind == MenuResult::None);
    CHECK(m.press({MenuSpot::Confirm}, slots()).kind == MenuResult::Save);
    // Somebody who keeps clicking gets through half a second after the click that brought the question up.
    m.press({MenuSpot::Row, SLOT1 + 1}, slots(), 1, 1000);
    CHECK(m.confirming() && m.press({MenuSpot::Confirm}, slots(), 2, 1200).kind == MenuResult::None);
    CHECK(m.press({MenuSpot::Confirm}, slots(), 3, 1450).kind == MenuResult::None && m.confirming());
    CHECK(m.press({MenuSpot::Confirm}, slots(), 4, 1600).kind == MenuResult::Save);
    // An answer by key or pad, or a window opened anew, ends it at once.
    m.press({MenuSpot::Row, SLOT1 + 1}, slots(), 1, 2000);
    m.input(MenuInput::Back, slots());
    CHECK(!m.confirming() && m.press({MenuSpot::Row, SLOT1 + 1}, slots(), 2, 2200).kind == MenuResult::None);
    CHECK(m.confirming());
    m.open(true);
    m.press({MenuSpot::Row, SLOT1 + 1}, slots(), 3, 2300);
    CHECK(m.confirming());
    m.open(true);
    // Opened by the pad, answered by the mouse.
    m.input(MenuInput::Confirm, slots());
    CHECK(m.confirming() && m.press({MenuSpot::Confirm}, slots()).kind == MenuResult::Save);
}

int main() {
    test_only_yes_overwrites();
    test_a_double_click_counts_once();
    test_prompt_answers_are_where_they_are_drawn();
    test_press_on_buttons_does_what_the_keys_do();
    test_save_tab_starts_on_slot1_and_skips_quick_and_auto();
    test_saving_to_empty_slot_is_immediate();
    test_saving_over_used_slot_asks_first();
    test_back_cancels_overwrite_prompt_without_saving();
    test_load_tab_reaches_quicksave_and_loads_used_slots_only();
    test_draw_shows_thumbnail_of_used_slot();
    test_click_on_row_selects_and_confirms();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("savemenu: all tests passed");
    return 0;
}
