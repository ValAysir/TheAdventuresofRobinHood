// Which parts of the interface are drawn in high resolution now, and how that
// fits together with the 8-bit drawing: the frame is drawn without the parts
// that are on, those are painted over it, and what the game draws itself
// (speech, pointer) goes back on top. If the painting fails, the same frame is
// drawn again wholly the old way. The game's loop is in original.cpp.
#pragma once
#include <SDL.h>

#include <cstdint>
#include <functional>
#include <vector>

#include "assets.h"
#include "calendar.h"
#include "scenedraw.h"
#include "uiart.h"
#include "uidraw.h"
#include "uilist.h"

namespace rh {

// What of the interface the frame shows, whichever way it is drawn.
struct UiState {
    GameDate date;       // of the calendar; not valid: there is none
    bool saved = false;  // the "Saved" note
};

class UiLayer {
public:
    // The pack must outlive this. Starts switched on, with nothing loaded.
    UiLayer(SDL_Renderer* renderer, ArtPack& pack) : art_(pack), draw_(renderer, art_) {}

    void switchOn(bool on) { on_ = on; }  // F8
    // The group is drawn in high resolution. False for all while switched off.
    bool on(UiGroup group) { return on_ && draw_.ready(group); }
    // Load what the game uses, so that no frame has to: while the game loads, and
    // when F8 or a reset brings the art back.
    void prepare();
    void retry() { draw_.retry(); }
    void devicesReset() { draw_.devicesReset(); }

    bool shows(const UiState& state) { return !make(state, 0).list.empty(); }  // any of it is drawn here

    struct Frame {
        int width;  // original pixels
        const Palette& pal;
        const std::vector<int16_t>& overlays;  // Widescreen::overlays()
        SDL_Color light;                       // SceneDraw::dimming()
    };
    // Draw a frame on stage's canvas. drawRest(without) must draw all but what
    // `without` has on (nullptr: draw everything) and return the canvas, or nullptr
    // if the driver failed; it is called again with nullptr if the painting fails.
    using DrawRest = std::function<SDL_Texture*(UiLayer* without)>;
    SDL_Texture* show(SceneDraw& stage, const Frame& frame, const UiState& state, const DrawRest& drawRest);

    UiDraw& painter() { return draw_; }

private:
    struct Made { UiList list; std::vector<UiRect> under; };  // under: parts the game's overlays go back over
    Made make(const UiState& state, int width);
    bool paint(SceneDraw& stage, const Frame& frame, const Made& made, SDL_Texture* canvas);

    UiArt art_;
    UiDraw draw_;
    bool on_ = true;
};

// The 8-bit calendar and note on `out` (width x 200), but for those that
// `without` has on (nullptr: both), with the game's overlays back on top. Only
// writes pixels, and the same ones whatever is there: the scene's UI is drawn twice.
void drawNotes(uint8_t* out, int width, const Palette& pal, const std::vector<int16_t>& overlays,
               const UiState& state, UiLayer* without);

}  // namespace rh
