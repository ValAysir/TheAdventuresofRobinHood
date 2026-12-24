#include "uilayer.h"

#include <algorithm>
#include <string>

#include "savemenu.h"
#include "scene.h"

namespace rh {

namespace {

constexpr int H = 200;
// Of the 8-bit boxes; the note is at the top without a calendar.
constexpr int BOX_H = 14, BOX_RIGHT = 6, CALENDAR_Y = 6, NOTE_Y = 24;

const char* noteWords(const UiState& state) { return state.saveFailed ? "Couldn't save" : "Saved"; }

int boxWidth(const std::string& text) { return textWidth(text.c_str()) + 12; }

// A short note in the top right corner, 8-bit. pointer, speech: the game's own go on top.
void drawBox(uint8_t* frame, int width, const Palette& pal, const OnTop& onTop, bool pointer,
             bool speech, const std::string& text, int y0) {
    const uint8_t bg = nearestColour(pal, 40, 26, 14), edge = nearestColour(pal, 210, 170, 70);
    const uint8_t ink = nearestColour(pal, 245, 230, 190);
    const int w = boxWidth(text), x0 = width - w - BOX_RIGHT;
    for (int y = y0; y < y0 + BOX_H; ++y)
        for (int x = x0; x < x0 + w; ++x)
            frame[y * width + x] = (y == y0 || y == y0 + BOX_H - 1 || x == x0 || x == x0 + w - 1) ? edge : bg;
    drawText(frame, width, x0 + 6, y0 + 3, text.c_str(), ink);
    const std::vector<int16_t>& overlays = onTop.over(!speech);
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
    const bool speech = !(without && without->on(UiGroup::Speech));
    if (state.date.valid() && !(without && without->on(UiGroup::Calendar)))
        drawBox(out, width, pal, onTop, pointer, speech, formatDate(state.date), CALENDAR_Y);
    if (state.saved && !(without && without->on(UiGroup::Base)))
        drawBox(out, width, pal, onTop, pointer, speech, noteWords(state), state.date.valid() ? NOTE_Y : CALENDAR_Y);
}

void UiLayer::prepare() {
    if (!on_) return;
    for (const UiGroup group :
         {UiGroup::Base, UiGroup::Calendar, UiGroup::Panel, UiGroup::Pad, UiGroup::Pointer, UiGroup::Speech,
          UiGroup::Windows, UiGroup::Status})
        draw_.ready(group);
}

bool UiLayer::shows(const UiState& state) {
    // A picture that has captions, also before and after them: it is scaled a little differently this way.
    if ((state.speech.shown || state.speech.traces || captionSpot(state.speech.picture)) && on(UiGroup::Speech))
        return true;
    UiState rest = state;
    rest.speech.shown = false;
    const Made made = make(rest, 0);
    return !made.list.empty() || !made.top.empty();
}

UiRect UiLayer::placeNotice(UiList& list, const std::string& words, int canvasW, const UiRect& calendar,
                            bool ownCalendar, const SpeechLook* speech) {
    const UiMeasure measure = [this](const std::string& words, int size) { return draw_.textWidth(words, size); };
    // Along the bottom of a picture, or to the left: not in its way.
    if (speech && (speech->sheet.y > H * SY / 2 || speech->whole().x + speech->whole().w <= canvasW / 2))
        speech = nullptr;
    constexpr int RIGHT = 30, AIR = 6;  // addNotice keeps it that far from canvasW
    // Below the calendar, if there is a high-resolution one or none; the 8-bit one ends lower.
    int top = calendar.w > 0 && !ownCalendar ? (CALENDAR_Y + BOX_H + 2) * SY : NOTICE_TOP;
    if (speech && speech->below) {  // the scroll is there: beside the calendar
        top = CALENDAR_TOP;
        canvasW = calendar.x - AIR - SLIP_MARGIN + RIGHT;
    } else if (speech && calendar.w == 0) {
        const UiRect scroll = speech->whole();
        top = std::max(top, scroll.y + scroll.h + AIR + SLIP_MARGIN);
        // The tail may come down there.
        if (const UiRect& tail = speech->tail; tail.h > 0) {
            UiList trial;
            const UiRect at = addNotice(trial, canvasW, top, words, -1, measure);
            if (tail.x + tail.w > at.x - SLIP_MARGIN) canvasW = tail.x - AIR - SLIP_MARGIN + RIGHT;
        }
    }
    return addNotice(list, canvasW, top, words, -1, measure);
}

PanelState::Health UiLayer::faceFor(PanelState::Health health) {
    for (const auto face : {PanelState::Weak, PanelState::Hurt})
        if (face <= health && draw_.hasPicture(portraitName(face, false)) && draw_.hasPicture(portraitName(face, true)))
            return face;
    return PanelState::Healthy;
}

// Not over the 8-bit windows: they take the keys, seen or not.
bool UiLayer::drawsStatus(const UiState& state) {
    return state.status.shown && on(UiGroup::Status) &&
           ((!state.saves.shown && !state.newGame.shown) || on(UiGroup::Windows));
}

UiLayer::Made UiLayer::make(const UiState& state, int width) {
    Made made;
    const UiMeasure measure = [this](const std::string& words, int size) { return draw_.textWidth(words, size); };
    const int canvasW = width * SX;
    if (drawsStatus(state)) addStatus(made.list, canvasW, state.status);
    const bool pad = state.view == UiState::View::Pad && on(UiGroup::Pad);
    const bool strip = state.view == UiState::View::Panel && on(UiGroup::Panel);
    PanelState panel = state.panel;
    if (pad || strip) panel.health = faceFor(panel.health);
    if (strip) {
        addPanel(made.list, panel, measure);  // left of anything in overlays()
    } else if (pad) {
        addPad(made.list, canvasW, panel, state.layer, measure);
        made.under.push_back(padLeft());
        made.under.push_back(padRight(canvasW));
    }
    if (state.bracket.shown && on(UiGroup::Pad))
        made.under.push_back(addBracket(made.list, state.bracket.x, state.bracket.y, state.bracket.armed));
    auto addSlip = [&](const UiRect& r) {  // with its shadow
        made.under.push_back({r.x - SLIP_MARGIN, r.y - SLIP_MARGIN, r.w + 2 * SLIP_MARGIN, r.h + 2 * SLIP_MARGIN});
    };
    UiRect calendar;  // with its shadow
    const bool ownCalendar = on(UiGroup::Calendar);
    if (state.date.valid() && ownCalendar) {
        addSlip(addCalendar(made.list, canvasW, state.date, measure));
        calendar = made.under.back();
    } else if (state.date.valid()) {
        const int w = boxWidth(formatDate(state.date));
        calendar = {(width - w - BOX_RIGHT) * SX, CALENDAR_Y * SY, w * SX, BOX_H * SY};
    }
    const SpeechLook* speech = nullptr;
    // One Italian message is empty at times: the game shows a bubble with nothing in it.
    if (state.speech.shown && !state.speech.covered && !state.speech.words.empty() && on(UiGroup::Speech)) {
        if (!state.speech.picture.empty()) {
            speech = &place_.caption(state.speech.words, state.speech.serial, state.speech.picture,
                                     state.speech.pictureX, measure);
        } else {
            SpeechRoom room;
            room.canvasW = canvasW;
            // The 8-bit panel is wider than the parchment.
            const bool panel = state.view == UiState::View::Panel;
            room.left = !panel ? SPEECH_LEFT_FREE : on(UiGroup::Panel) ? SPEECH_LEFT_PANEL : 64 * SX;
            room.calendar = calendar;
            speech = &place_.place(state.speech.words, state.speech.speaker, state.speech.serial, room,
                                   state.speech.tip, measure);
        }
    }
    if (state.saved && on(UiGroup::Base))
        addSlip(placeNotice(made.list, noteWords(state), canvasW, calendar, ownCalendar, speech));
    if (speech) {
        addSpeech(made.list, *speech);
        made.under.push_back(speech->whole());
        if (speech->tail.h > 0) made.under.push_back(speech->tail);
    }
    if (state.saves.shown && on(UiGroup::Windows)) addSaveWindow(made.top, canvasW, state.saves, measure);
    if (state.newGame.shown && on(UiGroup::Windows)) addQuestion(made.top, canvasW, state.newGame, measure);
    if (state.pointer.shown && on(UiGroup::Pointer))
        addPointer(made.top, state.pointer.x, state.pointer.y, state.pointer.green);
    return made;
}

bool UiLayer::showsAll(const UiState& state) {
    using View = UiState::View;
    return (state.view != View::Panel || on(UiGroup::Panel)) && (state.view != View::Pad || on(UiGroup::Pad)) &&
           (!state.bracket.shown || on(UiGroup::Pad)) && (!state.date.valid() || on(UiGroup::Calendar)) &&
           (!state.saved || on(UiGroup::Base)) &&
           ((!state.speech.shown && !state.speech.traces) || on(UiGroup::Speech)) &&
           (!state.status.shown || drawsStatus(state)) &&
           ((!state.saves.shown && !state.newGame.shown) || on(UiGroup::Windows)) &&
           (!state.pointer.shown || on(UiGroup::Pointer));
}

// False if it isn't all there.
bool UiLayer::paint(SceneDraw& stage, const Frame& frame, const Made& made, SDL_Texture* canvas) {
    if (!made.list.empty()) {
        if (!draw_.draw(made.list, canvas, frame.light)) return false;
        const bool ownSpeech = on(UiGroup::Speech);
        const OnTop::Box& box = frame.onTop.boxOf(ownSpeech);
        const SDL_Rect drawn{box.x, box.y, box.w, box.h};
        for (const UiRect& r : made.under) {
            // In whole original pixels.
            const int x0 = std::max(0, r.x) / SX, x1 = (r.x + r.w + SX - 1) / SX;
            const int y0 = std::max(0, r.y) / SY, y1 = (r.y + r.h + SY - 1) / SY;
            const SDL_Rect part{x0, y0, x1 - x0, y1 - y0};
            SDL_Rect both;
            if (SDL_IntersectRect(&part, &drawn, &both) &&
                !stage.drawOver(both, frame.onTop.over(ownSpeech), frame.pal))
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
