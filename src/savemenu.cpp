#include "savemenu.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "calendar.h"
#include "font8x8.h"

namespace rh {

namespace {
constexpr int H = 200;
constexpr int WIN_W = 304, WIN_H = 196, WIN_Y = 2;
constexpr int TAB_Y = 6, ROWS_Y = 24, ROW_H = 22, FOOT_Y = 182;
constexpr int THUMB_W = 32, THUMB_H = 20;

int winX(int width) { return (width - WIN_W) / 2; }

void fill(uint8_t* f, int width, int x, int y, int w, int h, uint8_t c) {
    for (int yy = std::max(0, y); yy < std::min(H, y + h); ++yy)
        for (int xx = std::max(0, x); xx < std::min(width, x + w); ++xx) f[yy * width + xx] = c;
}

void frameRect(uint8_t* f, int width, int x, int y, int w, int h, uint8_t c) {
    fill(f, width, x, y, w, 1, c);
    fill(f, width, x, y + h - 1, w, 1, c);
    fill(f, width, x, y, 1, h, c);
    fill(f, width, x + w - 1, y, 1, h, c);
}

// A question's box, and its answers' place in it.
constexpr const char* ANSWERS = "A Yes   B No";
constexpr int BOX_H = 36, ANSWERS_Y = 22;
int boxWidth(const char* question) { return std::max(200, textWidth(question) + 24); }

}  // namespace

uint8_t nearestColour(const Palette& p, int r, int g, int b) {
    int best = 0, bestD = 1 << 30;
    for (int i = 0; i < 256; ++i) {
        const int dr = p.rgb[i * 3] - r, dg = p.rgb[i * 3 + 1] - g, db = p.rgb[i * 3 + 2] - b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < bestD) { bestD = d; best = i; }
    }
    return uint8_t(best);
}

void drawText(uint8_t* frame, int width, int x, int y, const char* s, uint8_t colour) {
    for (; *s; ++s, x += 8) {
        const unsigned char ch = static_cast<unsigned char>(*s);
        if (ch >= 128) continue;
        for (int r = 0; r < 8; ++r)
            for (int b = 0; b < 8; ++b)
                if ((kFont8x8[ch][r] >> b) & 1) {
                    const int px = x + b, py = y + r;
                    if (px >= 0 && px < width && py >= 0 && py < H) frame[py * width + px] = colour;
                }
    }
}

int textWidth(const char* s) { return int(std::strlen(s)) * 8; }

void SaveMenu::open(bool saveTab) {
    open_ = true;
    saveTab_ = saveTab;
    confirm_ = answered_ = false;
    if (!selectable(saveTab_, sel_)) sel_ = SLOT1;
}

void SaveMenu::rowRect(int width, int slot, int& x, int& y, int& w, int& h) {
    x = winX(width) + 4;
    y = WIN_Y + ROWS_Y + slot * ROW_H;
    w = WIN_W - 8;
    h = ROW_H - 1;
}

MenuResult SaveMenu::choose(const SlotList& slots) {
    const SlotMeta& s = slots[size_t(sel_)];
    if (saveTab_) {
        if (!selectable(true, sel_)) return {};
        if (s.used && !confirm_) {  // ask before overwriting
            confirm_ = true;
            return {};
        }
        confirm_ = false;
        return {MenuResult::Save, sel_};
    }
    if (!s.used || s.damaged) return {};
    return {MenuResult::Load, sel_};
}

MenuResult SaveMenu::input(MenuInput in, const SlotList& slots) {
    answered_ = false;
    if (!open_) return {};
    if (confirm_) {
        if (in == MenuInput::Confirm) return choose(slots);
        if (in == MenuInput::Back) confirm_ = false;
        return {};
    }
    switch (in) {
        case MenuInput::Up:
            if (selectable(saveTab_, sel_ - 1)) --sel_;
            break;
        case MenuInput::Down:
            if (selectable(saveTab_, sel_ + 1)) ++sel_;
            break;
        case MenuInput::Left:
        case MenuInput::Right:
        case MenuInput::TabPrev:
        case MenuInput::TabNext:
            saveTab_ = !saveTab_;
            if (!selectable(saveTab_, sel_)) sel_ = SLOT1;
            break;
        case MenuInput::Confirm: return choose(slots);
        case MenuInput::Back:
            close();
            return {MenuResult::Close, -1};
    }
    return {};
}

MenuSpot SaveMenu::spotAt(int x, int y, int width) const {
    if (confirm_) {
        const Answer answer = promptAt(x, y, width, question().c_str());
        return {answer == Answer::Yes ? MenuSpot::Confirm : answer == Answer::No ? MenuSpot::Back : MenuSpot::Nothing};
    }
    const int wx = winX(width);
    if (x < wx || x >= wx + WIN_W || y < WIN_Y || y >= WIN_Y + WIN_H) return {MenuSpot::Outside};
    if (y < WIN_Y + ROWS_Y) return {x < wx + WIN_W / 2 ? MenuSpot::SaveTab : MenuSpot::LoadTab};
    for (int s = 0; s < SLOT_COUNT; ++s) {
        int rx, ry, rw, rh;
        rowRect(width, s, rx, ry, rw, rh);
        if (x >= rx && x < rx + rw && y >= ry && y < ry + rh) return {MenuSpot::Row, s};
    }
    return {};
}

MenuResult SaveMenu::press(const MenuSpot& spot, const SlotList& slots, int clicks, uint32_t now) {
    if (!open_) return {};
    if (clicks > 1 && answered_ && now - answeredAt_ < DOUBLE_CLICK) return {};
    const bool asked = confirm_;
    if (asked && spot.kind != MenuSpot::Confirm && spot.kind != MenuSpot::Back) return {};
    const MenuResult result = pressed(spot, slots);
    answered_ = confirm_ != asked;  // input() forgets it
    answeredAt_ = now;
    return result;
}

MenuResult SaveMenu::pressed(const MenuSpot& spot, const SlotList& slots) {
    switch (spot.kind) {
        case MenuSpot::Nothing: break;
        case MenuSpot::Outside:  // the same as Back
        case MenuSpot::Back: return input(MenuInput::Back, slots);
        case MenuSpot::Confirm: return input(MenuInput::Confirm, slots);
        case MenuSpot::SaveTab:
        case MenuSpot::LoadTab:
            return (spot.kind == MenuSpot::SaveTab) != saveTab_ ? input(MenuInput::TabNext, slots) : MenuResult{};
        case MenuSpot::Row:
            if (!selectable(saveTab_, spot.slot)) break;
            sel_ = spot.slot;
            return choose(slots);
    }
    return {};
}

std::string slotDetail(const SlotMeta& m, int gap) {
    if (m.damaged) return "Damaged";
    if (!m.used) return "Empty";
    if (m.season < 0) return "";
    GameDate d;
    d.year = m.year;
    d.season = m.season;
    d.day = m.day;
    return m.day > 0 ? formatDate(d, gap)
                     : "Year " + std::to_string(m.year) + std::string(size_t(gap), ' ') + seasonName(m.season);
}

std::string slotWhen(const SlotMeta& m) {
    char when[32] = "";
    const std::time_t t = std::time_t(m.savedAt);
    if (m.used && !m.damaged)
        if (const std::tm* lt = std::localtime(&t)) std::strftime(when, sizeof when, "%d %b %H:%M", lt);
    return when;
}

void SaveMenu::draw(uint8_t* f, int width, const Palette& pal, const SlotList& slots) const {
    if (!open_) return;
    const uint8_t bg = nearestColour(pal, 40, 26, 14), edge = nearestColour(pal, 210, 170, 70);
    const uint8_t text = nearestColour(pal, 245, 230, 190), dim = nearestColour(pal, 130, 115, 90);
    const uint8_t selBg = nearestColour(pal, 100, 66, 24), black = nearestColour(pal, 0, 0, 0);
    const int wx = winX(width);
    fill(f, width, wx, WIN_Y, WIN_W, WIN_H, bg);
    frameRect(f, width, wx, WIN_Y, WIN_W, WIN_H, edge);
    frameRect(f, width, wx + 2, WIN_Y + 2, WIN_W - 4, WIN_H - 4, black);

    // Tabs
    const char* tabs[2] = {"SAVE", "LOAD"};
    for (int t = 0; t < 2; ++t) {
        const bool on = (t == 0) == saveTab_;
        const int tx = wx + t * (WIN_W / 2) + (WIN_W / 2 - 64) / 2;
        if (on) fill(f, width, tx, WIN_Y + TAB_Y - 2, 64, 12, selBg);
        drawText(f, width, tx + (64 - textWidth(tabs[t])) / 2, WIN_Y + TAB_Y, tabs[t], on ? text : dim);
    }

    // Rows
    for (int s = 0; s < SLOT_COUNT; ++s) {
        int x, y, w, h;
        rowRect(width, s, x, y, w, h);
        const SlotMeta& m = slots[size_t(s)];
        const bool can = usable(saveTab_, s, m);
        if (s == sel_) {
            fill(f, width, x, y, w, h, selBg);
            frameRect(f, width, x, y, w, h, edge);
        }
        // Thumbnail (its own palette mapped to the frame's)
        frameRect(f, width, x + 2, y, THUMB_W + 2, THUMB_H + 2, black);
        if (m.thumbW > 0 && m.thumbH > 0 && m.thumb.size() == size_t(m.thumbW) * size_t(m.thumbH)) {
            uint8_t lut[256];
            for (int i = 0; i < 256; ++i) lut[i] = nearestColour(pal, m.pal[size_t(i * 3)], m.pal[size_t(i * 3 + 1)], m.pal[size_t(i * 3 + 2)]);
            for (int ty = 0; ty < THUMB_H; ++ty)
                for (int tx = 0; tx < THUMB_W; ++tx) {
                    const int sx = tx * m.thumbW / THUMB_W, sy = ty * m.thumbH / THUMB_H;
                    const int px = x + 3 + tx, py = y + 1 + ty;
                    if (px < width && py < H) f[py * width + px] = lut[m.thumb[size_t(sy * m.thumbW + sx)]];
                }
        }
        const uint8_t ink = can ? text : dim;
        // Line 1: the row's name, and when it was saved (right-aligned).
        drawText(f, width, x + THUMB_W + 10, y + 2, SaveStore::label(s), ink);
        const std::string when = slotWhen(m);
        drawText(f, width, x + w - 4 - textWidth(when.c_str()), y + 2, when.c_str(), dim);
        // Line 2: the in-game date (src/calendar.h), or Empty / Damaged.
        drawText(f, width, x + THUMB_W + 10, y + 12, slotDetail(m).c_str(), ink == text ? dim : ink);
    }

    // Footer / prompt
    const char* hint = saveTab_ ? "A Save   B Close   LB/RB Load" : "A Load   B Close   LB/RB Save";
    drawText(f, width, wx + (WIN_W - textWidth(hint)) / 2, WIN_Y + FOOT_Y, hint, dim);
    if (confirm_) drawPrompt(f, width, pal, question().c_str());
}

void drawPrompt(uint8_t* f, int width, const Palette& pal, const char* question) {
    const uint8_t bg = nearestColour(pal, 40, 26, 14), edge = nearestColour(pal, 210, 170, 70);
    const uint8_t text = nearestColour(pal, 245, 230, 190), dim = nearestColour(pal, 130, 115, 90);
    const int bw = boxWidth(question), bh = BOX_H, bx = (width - bw) / 2, by = (H - bh) / 2;
    fill(f, width, bx, by, bw, bh, bg);
    frameRect(f, width, bx, by, bw, bh, edge);
    drawText(f, width, bx + (bw - textWidth(question)) / 2, by + 8, question, text);
    drawText(f, width, bx + (bw - textWidth(ANSWERS)) / 2, by + ANSWERS_Y, ANSWERS, dim);
}

Answer promptAt(int x, int y, int width, const char* question) {
    const int bw = boxWidth(question), bx = (width - bw) / 2, by = (H - BOX_H) / 2;
    const int left = bx + (bw - textWidth(ANSWERS)) / 2;
    constexpr int ROOM = 6;  // round the words, for an easier hit
    if (y < by + ANSWERS_Y - ROOM || y >= by + ANSWERS_Y + 8 + ROOM) return Answer::None;
    const int yes = textWidth("A Yes"), no = textWidth("A Yes   ");
    if (x >= left - ROOM && x < left + yes + ROOM) return Answer::Yes;
    if (x >= left + no - ROOM && x < left + textWidth(ANSWERS) + ROOM) return Answer::No;
    return Answer::None;
}

}  // namespace rh
