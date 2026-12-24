// Controller-first controls for the recompiled game. Everything is expressed
// as the clicks the original UI understands (see docs/CONTROLS.md):
//   walking   = holding one of the four arrow icons (14-17)
//   actions   = icons 0-13 (bow, sword, eye, heart, lips, hand, fist, items...)
//   targets   = clicking a character in the view (event 4, or event 3 while a
//               "use on someone" icon is armed)
#pragma once
#include <cstdint>
#include <vector>

#include "assets.h"
#include "padmap.h"

namespace rh {
namespace recomp { class Machine; }

struct PadState {
    float lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;  // -1..1 / 0..1
    bool a = false, b = false, x = false, y = false, lb = false, rb = false;
    bool start = false, back = false, l3 = false, r3 = false;
    bool up = false, down = false, left = false, right = false;
    bool connected = false;
    // Direction from the keyboard arrows (-1/0/1), combined with the stick.
    int keyX = 0, keyY = 0;
};

class ControllerScheme {
public:
    // Called once per frontend frame: 60 times a second, or once per refresh
    // of the display (src/recomp/pacing.h). `dt` in seconds.
    void update(recomp::Machine& m, const PadState& pad, float dt);
    // Draw selection highlights onto the 320x200 frame (only while the
    // controller is the active input).
    // `frame` is the presented frame (width x 200). Panel items are at their
    // original position + panelX; view items at + viewX/viewY (which include
    // any widescreen and smooth-scroll offset).
    void drawOverlay(const recomp::Machine& m, uint8_t* frame, int width, const Palette& pal, int panelX, int viewX,
                     int viewY) const;
    // The bracket round the target: hidden while the mouse is in use, or in the
    // pauses of its blinking while an action waits for a target.
    struct Bracket { bool shown = false, armed = false; };
    Bracket bracket(const recomp::Machine& m) const;
    // Just that, with its sprite's top-left at (x, y) of the frame.
    void drawBracket(const recomp::Machine& m, uint8_t* frame, int width, const Palette& pal, int x, int y) const;
    // The mouse was used: hide controller highlights until the pad is used again.
    void mouseUsed() { active_ = false; }
    bool active() const { return active_; }

    // Screen-relative walking: eight 45-degree sectors of the stick/arrows.
    // Returns the sector 0=right,1=up-right,2=up,...,7=down-right or -1.
    static int sectorFor(float x, float y);
    void setStepSpeedScreen(bool screen) { screenSpeed_ = screen; }

    // The crystal-ball map is up (DS:6708): the left stick is the pointer.
    static bool mapMode(const recomp::Machine& m);
    // After loading a save: if Robin was walking by an arrow nobody holds any
    // more, let go of it.
    void releaseWalk(recomp::Machine& m);
    // A menu or screen of the port's has the pad: remember the buttons
    // without acting, so one still held when it closes isn't a new press.
    void absorb(const PadState& p) { prev_ = p; }
    int layer() const { return layer_; }    // trigger layer (padmap.h Layer)
    int target() const { return target_; }  // selected character or -1

private:
    bool anyIconShown(const recomp::Machine& m) const;
    std::vector<int> visibleTargets(const recomp::Machine& m) const;
    bool inView(const recomp::Machine& m, int ch) const;
    void clickIcon(recomp::Machine& m, int icon, bool press);
    void clickCharacter(recomp::Machine& m, int ch);
    int nearestTarget(const recomp::Machine& m) const;
    bool targeting(const recomp::Machine& m) const;
    void faceButton(recomp::Machine& m, Face f, bool now, bool before);
    void updatePending(recomp::Machine& m, float dt);
    void useWaiting(recomp::Machine& m, int icon);
    void pickToward(recomp::Machine& m, const std::vector<int>& targets, float dx, float dy);

    PadState prev_;
    bool active_ = false;
    int walkIcon_ = -1;       // arrow icon currently held
    int walkSector_ = -1;     // screen direction being walked
    int walkPrimary_ = -1;    // map axis of the held arrow (0=+x 1=-y 2=+y 3=-x)
    bool screenSpeed_ = false;
    int layer_ = BASE;
    int target_ = -1;         // selected character
    float pickDx_ = 0, pickDy_ = 0;  // direction of the last d-pad / right-stick pick (0,0 = none)
    bool heldIcon_[20] = {};  // icons held down by a button (the bow)
    // A "use on someone" icon was pressed; its target is clicked once the game
    // has armed it (DS:27CE), or the icon is pressed again to disarm it if the
    // target has left the view meanwhile.
    int pendingIcon_ = -1, pendingTarget_ = -1;
    float pendingAge_ = 0;
    float blink_ = 0;
};

}  // namespace rh
