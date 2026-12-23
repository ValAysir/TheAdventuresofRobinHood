#include "uilayer.h"

#include <algorithm>
#include <string>

#include "savemenu.h"
#include "scene.h"

namespace rh {

namespace {

constexpr int H = 200;
constexpr int BOX_H = 14, CALENDAR_Y = 6, NOTE_Y = 24;  // of the 8-bit boxes; the note is at the top without a calendar

// A short note in the top right corner, 8-bit.
void drawBox(uint8_t* frame, int width, const Palette& pal, const OnTop& onTop, bool pointer,
             const std::string& text, int y0) {
    const uint8_t bg = nearestColour(pal, 40, 26, 14), edge = nearestColour(pal, 210, 170, 70);
    const uint8_t ink = nearestColour(pal, 245, 230, 190);
    const int w = textWidth(text.c_str()) + 12, x0 = width - w - 6;
    for (int y = y0; y < y0 + BOX_H; ++y)
        for (int x = x0; x < x0 + w; ++x)
            frame[y * width + x] = (y == y0 || y == y0 + BOX_H - 1 || x == x0 || x == x0 + w - 1) ? edge : bg;
    drawText(frame, width, x0 + 6, y0 + 3, text.c_str(), ink);
    const std::vector<int16_t>& overlays = onTop.overlays;
    if (overlays.size() != size_t(width) * H) return;
    for (int y = y0; y < y0 + BOX_H; ++y)  // speech bubbles on top
        for (int x = x0; x < x0 + w; ++x)
            if (const int16_t c = overlays[size_t(y * width + x)]; c >= 0) frame[y * width + x] = uint8_t(c);
    if (!pointer) return;
    for (const ScreenPixel& p : onTop.pointer)
        if (const int x = p.at % width, y = p.at / width; x >= x0 && x < x0 + w && y >= y0 && y < y0 + BOX_H)
            frame[p.at] = p.colour;
}

}  // namespace

void drawNotes(uint8_t* out, int width, const Palette& pal, const OnTop& onTop,
               const UiState& state, UiLayer* without) {
    const bool pointer = !(without && without->on(UiGroup::Pointer));
    if (state.date.valid() && !(without && without->on(UiGroup::Calendar)))
        drawBox(out, width, pal, onTop, pointer, formatDate(state.date), CALENDAR_Y);
    if (state.saved && !(without && without->on(UiGroup::Base)))
        drawBox(out, width, pal, onTop, pointer, "Saved", state.date.valid() ? NOTE_Y : CALENDAR_Y);
}

void UiLayer::prepare() {
    if (!on_) return;
    for (const UiGroup group : {UiGroup::Base, UiGroup::Calendar, UiGroup::Panel, UiGroup::Pad, UiGroup::Pointer})
        draw_.ready(group);
}

UiLayer::Made UiLayer::make(const UiState& state, int width) {
    Made made;
    const UiMeasure measure = [this](const std::string& words, int size) { return draw_.textWidth(words, size); };
    const int canvasW = width * SX;
    if (state.view == UiState::View::Panel && on(UiGroup::Panel)) {
        addPanel(made.list, state.panel, measure);  // left of anything in overlays()
    } else if (state.view == UiState::View::Pad && on(UiGroup::Pad)) {
        addPad(made.list, canvasW, state.panel, state.layer, measure);
        made.under.push_back(padLeft());
        made.under.push_back(padRight(canvasW));
    }
    if (state.bracket.shown && on(UiGroup::Pad))
        made.under.push_back(addBracket(made.list, state.bracket.x, state.bracket.y, state.bracket.armed));
    auto addSlip = [&](const UiRect& r) {  // with its shadow
        made.under.push_back({r.x - SLIP_MARGIN, r.y - SLIP_MARGIN, r.w + 2 * SLIP_MARGIN, r.h + 2 * SLIP_MARGIN});
    };
    int top = NOTICE_TOP;
    if (state.date.valid() && on(UiGroup::Calendar)) {
        addSlip(addCalendar(made.list, canvasW, state.date, measure));
    } else if (state.date.valid()) {
        top = (CALENDAR_Y + BOX_H + 2) * SY;  // below the 8-bit one
    }
    if (state.saved && on(UiGroup::Base))
        addSlip(addNotice(made.list, canvasW, top, "Saved", -1, measure));
    if (state.pointer.shown && on(UiGroup::Pointer))
        addPointer(made.top, state.pointer.x, state.pointer.y, state.pointer.green);
    return made;
}

bool UiLayer::showsAll(const UiState& state) {
    using View = UiState::View;
    return (state.view != View::Panel || on(UiGroup::Panel)) && (state.view != View::Pad || on(UiGroup::Pad)) &&
           (!state.bracket.shown || on(UiGroup::Pad)) && (!state.date.valid() || on(UiGroup::Calendar)) &&
           (!state.saved || on(UiGroup::Base)) && (!state.pointer.shown || on(UiGroup::Pointer));
}

// False if it isn't all there.
bool UiLayer::paint(SceneDraw& stage, const Frame& frame, const Made& made, SDL_Texture* canvas) {
    if (!made.list.empty()) {
        if (!draw_.draw(made.list, canvas, frame.light)) return false;
        const OnTop::Box& box = frame.onTop.box;
        const SDL_Rect drawn{box.x, box.y, box.w, box.h};
        for (const UiRect& r : made.under) {
            // In whole original pixels.
            const int x0 = std::max(0, r.x) / SX, x1 = (r.x + r.w + SX - 1) / SX;
            const int y0 = std::max(0, r.y) / SY, y1 = (r.y + r.h + SY - 1) / SY;
            const SDL_Rect part{x0, y0, x1 - x0, y1 - y0};
            SDL_Rect both;
            if (SDL_IntersectRect(&part, &drawn, &both) &&
                !stage.drawOver(both, frame.onTop.overlays, frame.pal))
                return false;
        }
        // Drawn with the rest already, but it goes above all of this.
        if (!on(UiGroup::Pointer) && !stage.drawPixels(frame.onTop.pointer, frame.pal)) return false;
    }
    return made.top.empty() || draw_.draw(made.top, canvas, frame.light);
}

SDL_Texture* UiLayer::show(SceneDraw& stage, const Frame& frame, const UiState& state, const DrawRest& drawRest) {
    const Made made = make(state, frame.width);
    SDL_Texture* const canvas = drawRest(this);
    if (!canvas || paint(stage, frame, made, canvas)) return canvas;
    return drawRest(nullptr);
}

}  // namespace rh
