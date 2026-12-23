#include "uiwindows.h"

#include <utility>

#include "artpack.h"

namespace rh {

namespace {

constexpr int CANVAS_H = 1200, DESIGN_W = 1920;  // at other widths everything stays as far from the middle
constexpr UiColour DIM{112, 84, 58};
constexpr double BEHIND = 0.45;

constexpr UiRect SHEET{200, 16, 1520, 1168};
constexpr int TABS_BOTTOM = 136;
constexpr int ROW_X = 230, ROW_Y = 140, ROW_W = 1460, ROW_H = 130, ROW_PITCH = 134;
constexpr UiRect SAVE_HERE{744, 1096, 222, 64}, CLOSE{1004, 1096, 166, 64};  // the badge and its word

constexpr int ASK_W = 640, ASK_H = 250, ASK_Y = 475, KEY_W = 200, KEY_H = 76, KEY_Y = ASK_Y + 136;

bool inside(const UiRect& r, double x, double y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

// The part of a key's plate that is the button.
UiRect button(const UiRect& plate) { return {plate.x + 5, plate.y + 4, plate.w - 10, plate.h - 11}; }

UiRect answerKey(int canvasW, Answer answer) {
    return {canvasW / 2 + (answer == Answer::Yes ? -220 : 20), KEY_Y, KEY_W, KEY_H};
}

void addSheet(UiList& list, const UiRect& r) {
    list.push_back(uiPlate("window", {r.x - 16, r.y - 16, r.w + 32, r.h + 32}));
}

void addCentred(UiList& list, const std::string& words, int middle, int baseline, int size, UiColour ink,
                const UiMeasure& measure) {
    list.push_back(uiText(words, middle - measure(words, size) / 2, baseline, size, ink));
}

void addKey(UiList& list, const UiRect& r, const char* words, bool on, int size, UiColour ink,
            const UiMeasure& measure) {
    list.push_back(uiPlate(on ? "key-on" : "key", r));
    addCentred(list, words, r.x + r.w / 2, r.y + r.h / 2 + size * 29 / 100, size, ink, measure);
}

void addBehind(UiList& list, int canvasW) { list.push_back(uiFill({0, 0, canvasW, CANVAS_H}, {0, 0, 0}, BEHIND)); }

}  // namespace

std::shared_ptr<const Image> slotPicture(const SlotMeta& meta, std::shared_ptr<const Image> own) {
    if (own) return own;
    const size_t n = size_t(meta.thumbW) * size_t(meta.thumbH);
    if (!meta.used || meta.damaged || n == 0 || meta.thumb.size() != n) return nullptr;
    auto img = std::make_shared<Image>();
    img->w = meta.thumbW;
    img->h = meta.thumbH;
    img->rgba.reserve(n * 4);
    for (const uint8_t c : meta.thumb) {
        for (size_t k = 0; k < 3; ++k) img->rgba.push_back(meta.pal[size_t(c) * 3 + k]);
        img->rgba.push_back(255);
    }
    return img;
}

SaveWindow saveWindow(const SaveMenu& menu, const SlotList& slots, const SlotPictures& pictures) {
    SaveWindow w;
    w.shown = menu.isOpen();
    if (!w.shown) return w;
    w.saveTab = menu.saveTab();
    w.chosen = menu.selected();
    if (menu.confirming()) w.question = menu.question();
    for (int i = 0; i < SLOT_COUNT; ++i) {
        const SlotMeta& m = slots[size_t(i)];
        w.rows[size_t(i)] = {SaveStore::label(i), slotDetail(m, 3), slotWhen(m), SaveMenu::usable(w.saveTab, i, m),
                             pictures[size_t(i)]};
    }
    return w;
}

void addSaveWindow(UiList& list, int canvasW, const SaveWindow& window, const UiMeasure& measure) {
    const int dx = (canvasW - DESIGN_W) / 2;
    addBehind(list, canvasW);
    addSheet(list, {SHEET.x + dx, SHEET.y, SHEET.w, SHEET.h});
    addKey(list, {440 + dx, 40, 280, 84}, "Save", window.saveTab, 50, window.saveTab ? UI_INK : DIM, measure);
    addKey(list, {1200 + dx, 40, 280, 84}, "Load", !window.saveTab, 50, window.saveTab ? DIM : UI_INK, measure);
    const std::pair<const char*, int> badges[] = {{"LB", 280}, {"RB", 1640}};
    for (const auto& [words, middle] : badges) {
        list.push_back(uiPicture("tab", {middle - 33 + dx, 58, 66, 48}));
        addCentred(list, words, middle + dx, 94, 34, UI_INK, measure);
    }
    for (int i = 0; i < SLOT_COUNT; ++i) {
        const SaveWindow::Row& row = window.rows[size_t(i)];
        const UiRect at{ROW_X + dx, ROW_Y + ROW_PITCH * i, ROW_W, ROW_H};
        const UiColour ink = row.usable ? UI_INK : DIM;
        list.push_back(uiPlate(i == window.chosen ? "row-on" : row.usable ? "row" : "row-dim", at));
        if (i == window.pointed && i != window.chosen) {  // a hint of the same: the keys still act on the chosen one
            list.push_back(uiPlate("row-on", at));
            list.back().opacity = 0.35;
        }
        const UiRect picture{at.x + 18, at.y + 10, 168, 105};
        if (row.picture) list.push_back(uiPixels(row.picture, picture));
        else list.push_back(uiFill(picture, {0, 0, 0}, 0.14));
        list.push_back(uiPlate("frame", {picture.x - 7, picture.y - 7, picture.w + 14, picture.h + 14}));
        list.push_back(uiText(row.name, at.x + 216, at.y + 56, 46, ink));
        if (!row.detail.empty()) list.push_back(uiText(row.detail, at.x + 216, at.y + 100, 38, ink));
        if (!row.when.empty())
            list.push_back(uiText(row.when, at.x + ROW_W - 26 - measure(row.when, 38), at.y + 56, 38, ink));
    }
    list.push_back(uiPicture("button-a", {756 + dx, 1106, 48, 48}));
    list.push_back(uiText(window.saveTab ? "Save here" : "Load this", 814 + dx, 1143, 38, UI_INK));
    list.push_back(uiPicture("button-b", {1016 + dx, 1106, 48, 48}));
    list.push_back(uiText("Close", 1074 + dx, 1143, 38, UI_INK));
    if (!window.question.empty()) addQuestion(list, canvasW, {true, window.question, window.pointedAnswer}, measure);
}

void addQuestion(UiList& list, int canvasW, const Question& question, const UiMeasure& measure) {
    addBehind(list, canvasW);
    addSheet(list, {canvasW / 2 - ASK_W / 2, ASK_Y, ASK_W, ASK_H});
    addCentred(list, question.words, canvasW / 2, ASK_Y + 92, 54, UI_INK, measure);
    // Neither looks chosen by itself: Enter and A mean Yes, Escape and B mean No.
    for (const Answer answer : {Answer::Yes, Answer::No}) {
        const UiRect at = answerKey(canvasW, answer);
        const bool yes = answer == Answer::Yes;
        list.push_back(uiPlate(question.pointed == answer ? "key-on" : "key", at));
        list.push_back(uiPicture(yes ? "button-a" : "button-b", {at.x + 24, at.y + 13, 48, 48}));
        addCentred(list, yes ? "Yes" : "No", at.x + 122, at.y + at.h / 2 + 13, 46, UI_INK, measure);
    }
}

Answer questionAt(int canvasW, double x, double y) {
    for (const Answer answer : {Answer::Yes, Answer::No})
        if (inside(button(answerKey(canvasW, answer)), x, y)) return answer;
    return Answer::None;
}

MenuSpot saveWindowAt(int canvasW, double x, double y, bool asking) {
    if (asking) {
        const Answer answer = questionAt(canvasW, x, y);
        if (answer != Answer::None) return {answer == Answer::Yes ? MenuSpot::Confirm : MenuSpot::Back};
        if (inside({canvasW / 2 - ASK_W / 2, ASK_Y, ASK_W, ASK_H}, x, y)) return {};
    }
    x -= (canvasW - DESIGN_W) / 2;
    if (!inside(SHEET, x, y)) return {MenuSpot::Outside};
    if (y < TABS_BOTTOM) return {x < DESIGN_W / 2 ? MenuSpot::SaveTab : MenuSpot::LoadTab};
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (inside({ROW_X, ROW_Y + ROW_PITCH * i, ROW_W, ROW_H}, x, y)) return {MenuSpot::Row, i};
    if (asking) return {};
    if (inside(SAVE_HERE, x, y)) return {MenuSpot::Confirm};
    if (inside(CLOSE, x, y)) return {MenuSpot::Back};
    return {};
}

}  // namespace rh
