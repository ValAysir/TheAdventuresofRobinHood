// Widescreen view for the recompiled game.
//
// The original draws an 8x8-cell isometric view into a 256x176 buffer that it
// copies to the screen at (64,16). Here the same world is drawn natively
// (exactly ISOVGA's rules: 0080:5C59/5C9F/5D53/49A9/4AFC/4C6F) across the whole
// width, then everything the game drew that isn't world is layered on top:
//   * pixels where the game's buffer differs from a native 8x8 render (e.g.
//     anything drawn into the view buffer that isn't map or characters), and
//   * pixels where the screen differs from that buffer / the frame art
//     (speech, text) - drawn after the view was copied.
// The game's pointer is kept apart from those: PointerLifter takes it off the screen
// first, and its pixels are drawn last, unless somebody else draws a pointer.
// Screens without a live view (title, pictures, map) are shown 4:3, centred.
#pragma once
#include <cstdint>
#include <vector>

#include "assets.h"
#include "gamepointer.h"
#include "recomp/machine.h"

namespace rh {

// Draw the world of a snapshot into dst (dw x dh, pre-filled with backdrop).
// (ox, oy) is where the game's view-buffer origin lands in dst. With
// onlyView the output reproduces the original 8x8 view exactly.
// With centreSprites, character sprites are shifted horizontally so the feet
// of each facing's standing frame sit on the character's position (the
// original art is drawn left of centre, so mirrored facings jump sideways).
void renderWorld(uint8_t* dst, int dw, int dh, int ox, int oy, const uint8_t* mem,
                 const recomp::ViewSnapshot& s, bool onlyView, bool centreSprites = false);

// The shift that centres a facing by its standing frame, seen as it is drawn.
int standingShift(const uint8_t* mem, const recomp::ViewSnapshot& s, int frame);

// The horizontal shift centreSprites gives character idx, in original pixels.
int spriteShift(const uint8_t* mem, const recomp::ViewSnapshot& s, int idx);

// What the game itself drew over the view and its frame, on the presented frame.
// Whoever draws over the frame puts it back: first this, the pointer last of all.
struct OnTop {
    // Speech bubbles and anything else but the pointer: width x 200, -1 = nothing there.
    std::vector<int16_t> overlays;
    // The part of the frame they are in; w is 0 if there are none.
    struct Box { int x = 0, y = 0, w = 0, h = 0; } box;
    std::vector<ScreenPixel> pointer;
    // The same two without speech, which somebody else may draw. Only if there is any:
    // ask with these.
    bool speech = false;
    std::vector<int16_t> rest{};
    Box restBox{};
    const std::vector<int16_t>& over(bool withoutSpeech) const { return speech && withoutSpeech ? rest : overlays; }
    const Box& boxOf(bool withoutSpeech) const { return speech && withoutSpeech ? restBox : box; }
};

class Widescreen {
public:
    explicit Widescreen(const Picture& screenFrame) : frame_(screenFrame) {}

    struct Layout {
        bool world = false;  // widescreen world view (else centred 4:3 picture)
        int width = 320;
        int viewX = 64;      // where original x=64 landed (world mode)
        int pictureX = 0;    // where original x=0 landed (picture mode)
        int scrollX = 0, scrollY = 0;  // smooth-scroll offset applied to the world this frame
        double scrollFx = 0, scrollFy = 0;  // the same before rounding (for the scene canvas)
        bool panel = true;   // the original panel is shown at x < 64
        // map an output x back to the original 320-wide screen
        int toOriginalX(int x) const;
        // Where column x of the original screen is on the output, or -1 if it isn't shown.
        int fromOriginalX(int x) const;
    };

    // Work out one output frame of `width` x 200 from the machine's state and
    // the 320x200 screen: what is shown, scrolling, the game's overlays and
    // extras. Once per frame. dt: seconds since the previous one (drives smooth
    // scrolling, and tells when the game has stopped updating its view).
    // screen320 is without the game's pointer; `pointer` is what was lifted off it
    // (PointerLifter::lifted), `speech` what of it is speech (SpeechWatch::pixels), empty = nothing;
    // `picture` the 320x200 one the screen shows (StoryPictures), beneath that speech.
    Layout prepare(const recomp::Machine& m, const uint8_t* screen320, int width, float dt,
                   const std::vector<ScreenPixel>& pointer = {}, const std::vector<int16_t>& speech = {},
                   const uint8_t* picture = nullptr);
    // What somebody else draws instead. Speech: the bubble, and the line from the speaker to it,
    // or the caption of a picture.
    struct Without { bool panel = false, pointer = false, speech = false; };
    // Paint the frame of the last prepare, with the same screen320. Without the
    // panel the world shows there (world mode only).
    void paint(const recomp::Machine& m, const uint8_t* screen320, uint8_t* out, Without without);
    void paint(const recomp::Machine& m, const uint8_t* screen320, uint8_t* out) {
        paint(m, screen320, out, Without());
    }
    // Only what lies over the world (world mode): the original panel, if
    // shown, the game's overlays and its pointer. Leaves every other pixel alone.
    void paintOverlays(uint8_t* out, const uint8_t* screen320, Without without) const;
    void paintOverlays(uint8_t* out, const uint8_t* screen320) const { paintOverlays(out, screen320, Without()); }
    // What the game drew into its view that isn't map or characters (smoke):
    // 256x176 at the view's origin, -1 = nothing. Valid after a world prepare.
    const std::vector<int16_t>& viewExtras() const { return extras_; }
    // The same of the machine's view as it is now, which may be newer than the last prepare's.
    const std::vector<int16_t>& viewExtras(const recomp::Machine& m) {
        if (m.viewSnapshot().serial != extrasSerial_) findExtras(m);
        return extras_;
    }
    void setCentreSprites(bool on) { centre_ = on; serial_ = ~0u; }
    void setSmoothScroll(bool on) { smooth_ = on; }
    // Look around (the right stick, -1..1): the view shifts toward it by up
    // to LOOK_X x LOOK_Y pixels, easing out and back like the smooth scroll.
    void setLook(float x, float y) { lookInX_ = x; lookInY_ = y; }
    static constexpr double LOOK_X = 64, LOOK_Y = 32;  // about two cells
    // Leave out the original icon panel: the world fills the whole width
    // (the controller HUD is drawn over it instead).
    void setHidePanel(bool on) { hidePanel_ = on; }
    const OnTop& onTop() const { return top_; }  // of the last prepare
    void dropPointer() { top_.pointer.clear(); }  // this frame has another one, or none
    // The last prepare saw the game's live view (gameplay), at any width.
    bool liveView() const { return live_; }

    int lastMismatch() const { return mismatch_; }  // native vs game, last snapshot
    // Forget everything about the last machine (the game was restarted).
    void reset() {
        base_.clear();
        serial_ = lastSerialSeen_ = extrasSerial_ = ~0u;
        baseWidth_ = 0;
        viewAge_ = VIEW_TIMEOUT;
        visValid_ = false;
        velX_ = velY_ = 0;
        builtViewX_ = -1;
        noBeamSerial_ = ~0u;
        lookX_ = lookY_ = lookVX_ = lookVY_ = 0;
        live_ = false;
    }

private:
    void rebuild(const recomp::Machine& m, int width, int viewX, int scrollX, int scrollY);
    void updateScroll(const recomp::ViewSnapshot& s, float dt, Layout& L);
    void findExtras(const recomp::Machine& m);
    bool worldVisible(const recomp::Machine& m, const uint8_t* screen320, float dt);
    const uint8_t* expectedRow(const recomp::Machine& m, int y) const;
    void findOverlays(const recomp::Machine& m, const uint8_t* screen320, int shift,
                      const std::vector<int16_t>& speech);
    const std::vector<uint8_t>& viewWithoutBeam(const recomp::Machine& m);

    const Picture& frame_;
    Layout layout_;  // of the last prepare
    std::vector<uint8_t> base_;  // world + extras for the current snapshot
    std::vector<int16_t> extras_ = std::vector<int16_t>(recomp::ViewSnapshot::VW * recomp::ViewSnapshot::VH, -1);
    uint32_t extrasSerial_ = ~0u;
    std::vector<uint8_t> noBeam_;  // the game's view without the line to a speaker, of this snapshot:
    uint32_t noBeamSerial_ = ~0u;
    uint32_t serial_ = ~0u;
    int baseWidth_ = 0;
    int mismatch_ = 0;
    uint32_t lastSerialSeen_ = ~0u;
    static constexpr double VIEW_TIMEOUT = 0.75;
    double viewAge_ = VIEW_TIMEOUT;  // seconds since the last new snapshot
    bool centre_ = true;
    // Smooth scrolling: a visual camera (in cells) easing toward the game's.
    bool smooth_ = true, visValid_ = false;
    double visX_ = 0, visY_ = 0, velX_ = 0, velY_ = 0;
    int builtScrollX_ = 0, builtScrollY_ = 0, builtViewX_ = -1;
    float lookInX_ = 0, lookInY_ = 0;
    bool hidePanel_ = false, live_ = false;
    OnTop top_;
    std::vector<ScreenPixel> uncaptioned_;  // the picture where its caption is
    double lookX_ = 0, lookY_ = 0, lookVX_ = 0, lookVY_ = 0;  // eased look offset, pixels
};

}  // namespace rh
