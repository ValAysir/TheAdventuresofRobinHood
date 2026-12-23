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
void drawBox(uint8_t* frame, int width, const Palette& pal, const std::vector<int16_t>& overlays,
             const std::string& text, int y0) {
    const uint8_t bg = nearestColour(pal, 40, 26, 14), edge = nearestColour(pal, 210, 170, 70);
    const uint8_t ink = nearestColour(pal, 245, 230, 190);
    const int w = textWidth(text.c_str()) + 12, x0 = width - w - 6;
    for (int y = y0; y < y0 + BOX_H; ++y)
        for (int x = x0; x < x0 + w; ++x)
            frame[y * width + x] = (y == y0 || y == y0 + BOX_H - 1 || x == x0 || x == x0 + w - 1) ? edge : bg;
    drawText(frame, width, x0 + 6, y0 + 3, text.c_str(), ink);
    if (overlays.size() != size_t(width) * H) return;
    for (int y = y0; y < y0 + BOX_H; ++y)  // speech bubbles on top
        for (int x = x0; x < x0 + w; ++x)
            if (const int16_t c = overlays[size_t(y * width + x)]; c >= 0) frame[y * width + x] = uint8_t(c);
}

}  // namespace

void drawNotes(uint8_t* out, int width, const Palette& pal, const std::vector<int16_t>& overlays,
               const UiState& state, UiLayer* without) {
    if (state.date.valid() && !(without && without->on(UiGroup::Calendar)))
        drawBox(out, width, pal, overlays, formatDate(state.date), CALENDAR_Y);
    if (state.saved && !(without && without->on(UiGroup::Base)))
        drawBox(out, width, pal, overlays, "Saved", state.date.valid() ? NOTE_Y : CALENDAR_Y);
}

void UiLayer::prepare() {
    if (!on_) return;
    for (const UiGroup group : {UiGroup::Base, UiGroup::Calendar}) draw_.ready(group);
}

UiLayer::Made UiLayer::make(const UiState& state, int width) {
    Made made;
    const UiMeasure measure = [this](const std::string& words, int size) { return draw_.textWidth(words, size); };
    int top = NOTICE_TOP;
    if (state.date.valid() && on(UiGroup::Calendar)) {
        made.under.push_back(addCalendar(made.list, width * SX, state.date, measure));
    } else if (state.date.valid()) {
        top = (CALENDAR_Y + BOX_H + 2) * SY;  // below the 8-bit one
    }
    if (state.saved && on(UiGroup::Base))
        made.under.push_back(addNotice(made.list, width * SX, top, "Saved", -1, measure));
    return made;
}

// False if it isn't all there.
bool UiLayer::paint(SceneDraw& stage, const Frame& frame, const Made& made, SDL_Texture* canvas) {
    if (made.list.empty()) return true;
    if (!draw_.draw(made.list, canvas, frame.light)) return false;
    for (const UiRect& r : made.under) {
        // With its shadow, in whole original pixels.
        const int x0 = (r.x - SLIP_MARGIN) / SX, x1 = (r.x + r.w + SLIP_MARGIN + SX - 1) / SX;
        const int y0 = (r.y - SLIP_MARGIN) / SY, y1 = (r.y + r.h + SLIP_MARGIN + SY - 1) / SY;
        if (!stage.drawOver({x0, y0, x1 - x0, y1 - y0}, frame.overlays, frame.pal)) return false;
    }
    return true;
}

SDL_Texture* UiLayer::show(SceneDraw& stage, const Frame& frame, const UiState& state, const DrawRest& drawRest) {
    const Made made = make(state, frame.width);
    SDL_Texture* const canvas = drawRest(this);
    if (!canvas || paint(stage, frame, made, canvas)) return canvas;
    return drawRest(nullptr);
}

}  // namespace rh
