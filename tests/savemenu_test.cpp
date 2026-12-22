// Unit tests for the save window (src/savemenu.h).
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

int main() {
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
