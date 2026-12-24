#include "uipanel.h"

#include <algorithm>
#include <string>

#include "padmap.h"
#include "scene.h"

namespace rh {

namespace {

constexpr int CANVAS_H = 200 * SY;
constexpr int ICON_W = 80, ICON_H = 96, PORTRAIT = 120, DISC = 116;

std::string iconName(int icon, const char* state = "") {
    return std::string("icon-") + char('0' + icon / 10) + char('0' + icon % 10) + state;
}

void addCentred(UiList& list, const std::string& words, int middle, int baseline, int size, const UiMeasure& measure) {
    list.push_back(uiText(words, middle - measure(words, size) / 2, baseline, size, UI_INK));
}

// The number in the box of coins, smaller if it is a long one.
void addCoins(UiList& list, int coins, int middle, int baseline, const UiMeasure& measure) {
    constexpr int SIZE = 46, ROOM = 66;
    const std::string words = std::to_string(coins);
    const int w = measure(words, SIZE);
    addCentred(list, words, middle, baseline, w > ROOM ? SIZE * ROOM / w : SIZE, measure);
}

void addPortrait(UiList& list, const PanelState& s, int x, int y) {
    const int look = s.icon[PanelState::PORTRAIT];
    if (look != PanelState::Hidden)
        list.push_back(uiPicture(portraitName(s.health, look == PanelState::Pressed), {x, y, PORTRAIT, PORTRAIT}));
}

}  // namespace

std::string portraitName(PanelState::Health health, bool pressed) {
    static const char* const faces[] = {"portrait", "portrait-hurt", "portrait-weak"};
    return std::string(faces[health]) + (pressed ? "-red" : "");
}

void addPanel(UiList& list, const PanelState& s, const UiMeasure& measure) {
    list.push_back(uiPicture("panel", {0, 0, 320, CANVAS_H}));
    static const char* const look[] = {"", "-grey", "", "-red"};
    for (int i = 0; i < PanelState::PORTRAIT; ++i) {
        if (s.icon[i] == PanelState::Hidden) continue;
        const UiRect at{s.x[i] * SX, s.y[i] * SY, ICON_W, ICON_H};
        list.push_back(uiPicture(iconName(i, look[s.icon[i]]), at));
    }
    if (s.armed >= 0)  // over its neighbours
        list.push_back(uiPicture("armed", {s.x[s.armed] * SX - 10, s.y[s.armed] * SY - 10, 100, 116}));

    constexpr int BAR_X = 138, BAR_W = 24, BAR_H = 600, BOTTOM = 765;
    if (const int f = s.level * BAR_H / PanelState::LEVELS; f > 0) {
        list.push_back(uiPart(s.rising ? "bar-blue" : "bar-red", {0, BAR_H - f, BAR_W, f},
                              {BAR_X, BOTTOM - f, BAR_W, f}));
        list.push_back(uiPicture(s.rising ? "tip-blue" : "tip-red", {136, BOTTOM - f - (s.rising ? 13 : 11), 28, 24}));
    }
    addPortrait(list, s, 90, 980);
    list.push_back(uiPicture("purse", {28, 1101, 70, 90}));
    addCoins(list, s.coins, 168, 1168, measure);
}

UiRect padLeft() { return {12, CANVAS_H - 370, 344, 366}; }
UiRect padRight(int canvasW) { return {canvasW - 240, CANVAS_H - 324, 160, 248}; }

void addPad(UiList& list, int canvasW, const PanelState& s, int layer, const UiMeasure& measure) {
    struct Place { Face face; int x, up; const char* button; };  // the disc's middle, up from the bottom
    static const Place places[] = {{Face::Y, 180, 312, "button-y"}, {Face::X, 70, 192, "button-x"},
                                   {Face::B, 290, 192, "button-b"}, {Face::A, 180, 72, "button-a"}};
    for (const Place& p : places) {
        const int icon = iconFor(layer, p.face);
        if (icon < 0 || s.icon[icon] == PanelState::Hidden) continue;
        const int cx = p.x, cy = CANVAS_H - p.up, state = s.icon[icon];
        list.push_back(uiPicture(state == PanelState::Pressed ? "disc-red" : "disc",
                                 {cx - DISC / 2, cy - DISC / 2, DISC, DISC}));
        list.push_back(uiPicture(iconName(icon, state == PanelState::Recovering ? "-grey" : ""),
                                 {cx - ICON_W / 2, cy - ICON_H / 2, ICON_W, ICON_H}));
        if (icon == s.armed) list.push_back(uiPicture("armed", {cx - 50, cy - 58, 100, 116}));
        list.push_back(uiPicture(p.button, {cx + 18, cy + 20, 48, 48}));
    }
    auto tab = [&](const char* words, bool held, int x, int middle) {
        list.push_back(uiPicture(held ? "tab-on" : "tab", {x, CANVAS_H - 328, 66, 48}));
        addCentred(list, words, middle, CANVAS_H - 292, 34, measure);
    };
    tab("L2", (layer & L2) != 0, 39, 72);
    tab("R2", (layer & R2) != 0, 255, 288);

    addPortrait(list, s, canvasW - 220, CANVAS_H - 324);
    list.push_back(uiPicture("bar-pad", {canvasW - 240, CANVAS_H - 198, 160, 28}));
    constexpr int BAR_W = 150, BAR_H = 18;
    if (const int f = s.level * BAR_W / PanelState::LEVELS; f > 0) {
        const int left = canvasW - 235;
        list.push_back(uiPart(s.rising ? "bar-blue" : "bar-red", {0, 300, 24, f}, {left, CANVAS_H - 193, f, BAR_H}));
        list.push_back(uiTurned(s.rising ? "tip-blue" : "tip-red",
                                {left + f - (s.rising ? 11 : 13), CANVAS_H - 198, 24, 28}));
    }
    list.push_back(uiPicture("coins", {canvasW - 168, CANVAS_H - 146, 76, 54}));
    addCoins(list, s.coins, canvasW - 128, CANVAS_H - 105, measure);
    list.push_back(uiPicture("purse", {canvasW - 226, CANVAS_H - 156, 58, 75}));
}

UiRect addBracket(UiList& list, int x, int y, bool armed) {
    const UiRect at{x + 8 * SX - 60, y + 8 * SY - 70, 120, 140};
    list.push_back(uiPicture(armed ? "bracket-armed" : "bracket", at));
    return at;
}

void addPointer(UiList& list, int x, int y, bool green) {
    list.push_back(uiPicture(green ? "pointer-green" : "pointer", {x - 24, y - 4, 80, 96}));
}

}  // namespace rh
