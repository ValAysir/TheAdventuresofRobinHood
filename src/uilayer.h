// Which parts of the interface are drawn in high resolution now, and how that
// fits together with the 8-bit drawing: the frame is drawn without the parts
// that are on, those are painted over it, and what the game draws itself (its speech
// bubble, if speech isn't one of them) goes back on top, then the pointer. If the painting fails, the same frame is
// drawn again wholly the old way. The game's loop is in original.cpp.
#pragma once
#include <SDL.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "assets.h"
#include "calendar.h"
#include "scenedraw.h"
#include "uiart.h"
#include "uidraw.h"
#include "uilist.h"
#include "uipanel.h"
#include "uispeech.h"
#include "uistatus.h"
#include "uiwindows.h"

namespace rh {

// What of the interface the frame shows, whichever way it is drawn.
struct UiState {
    GameDate date;       // of the calendar; not valid: there is none
    bool saved = false;  // the "Saved" note
    bool saveFailed = false;  // it says "Couldn't save" instead
    enum class View { None, Panel, Pad } view = View::None;  // None: not the live view
    PanelState panel;    // of either
    int layer = 0;       // of the pad's triggers (padmap.h)
    struct { bool shown = false, armed = false; int x = 0, y = 0; } bracket;  // the target's sprite, canvas pixels
    struct { bool shown = false, green = false; int x = 0, y = 0; } pointer;  // its fingertip, canvas pixels
    struct {
        bool shown = false;    // the game shows it
        bool covered = false;  // but a window of ours is over it
        // The game's screen has something of its bubble or beam on it, also half drawn or
        // while no words are shown: it is left out whenever speech is drawn here.
        bool traces = false;
        std::string words;
        int speaker = -1;
        uint32_t serial = 0;  // Speech::serial
        SpeechTip tip;  // canvas pixels
        // The file of the game's picture they are the caption of, empty over the live view
        // (nobody speaks then, and there is no tip), and that picture's first column, canvas pixels.
        std::string picture;
        int pictureX = 0;
    } speech;
    StatusScreen status;
    SaveWindow saves;
    Question newGame;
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

    bool shows(const UiState& state);  // any of it is drawn, or left out, here

    // All of it is, so nothing of it is left for the 8-bit drawing.
    bool showsAll(const UiState& state);

    struct Frame {
        int width;  // original pixels
        const Palette& pal;
        const OnTop& onTop;  // Widescreen::onTop()
        SDL_Color light;     // SceneDraw::dimming()
    };
    // Draw a frame on stage's canvas. drawRest(without) must draw all but what
    // `without` has on (nullptr: draw everything) and return the canvas, or nullptr
    // if the driver failed; it is called again with nullptr if the painting fails.
    using DrawRest = std::function<SDL_Texture*(UiLayer* without)>;
    SDL_Texture* show(SceneDraw& stage, const Frame& frame, const UiState& state, const DrawRest& drawRest);

    UiDraw& painter() { return draw_; }

private:
    // under: parts of list the game's overlays go back over; top: what goes over those,
    // the windows and the pointer.
    struct Made { UiList list; std::vector<UiRect> under; UiList top; };
    Made make(const UiState& state, int width);
    // Left in the notice's place, or where it is clear of the scroll.
    UiRect placeNotice(UiList& list, const std::string& words, int canvasW, const UiRect& calendar, bool ownCalendar,
                       const SpeechLook* speech);
    // The pack's face for his health, or the next better one it has, pressed and not.
    PanelState::Health faceFor(PanelState::Health health);
    // The status screen is shown, and drawn here.
    bool drawsStatus(const UiState& state);
    bool paint(SceneDraw& stage, const Frame& frame, const Made& made, SDL_Texture* canvas);

    UiArt art_;
    UiDraw draw_;
    SpeechPlace place_;
    bool on_ = true;
};

// The 8-bit calendar and note on `out` (width x 200), but for those that
// `without` has on (nullptr: both), with the game's overlays back on top, and its
// pointer unless `without` has that on. Only writes pixels, and the same ones
// whatever is there: the scene's UI is drawn twice.
void drawNotes(uint8_t* out, int width, const Palette& pal, const OnTop& onTop,
               const UiState& state, UiLayer* without);

}  // namespace rh
