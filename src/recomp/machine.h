// The environment the recompiled ISOVGA code runs in: 1 MB of memory laid out
// like DOS loaded it, DOS file/memory services, VGA mode 13h + DAC palette,
// keyboard (port 0x60 + INT 9), mouse (INT 33h) and the 50 Hz timer (INT 8).
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "assets.h"
#include "audio/opl.h"
#include "recomp/cpu.h"
#include "recomp/pacing.h"

namespace rh::recomp {

struct MouseState {
    int x = 160, y = 100;  // 320x200 space
    bool left = false, right = false;
    bool present = true;
};

// Everything needed to redraw the game's view, captured when the game copies
// its finished view buffer to the screen (0080:4CC5), so it always matches the
// frame on screen. Used by the widescreen renderer.
struct ViewSnapshot {
    static constexpr int VW = 256, VH = 176;
    uint32_t serial = 0;
    std::vector<uint8_t> buffer = std::vector<uint8_t>(VW * VH);    // the game's finished view [2152]
    std::vector<uint8_t> backdrop = std::vector<uint8_t>(VW * VH);  // its backdrop [215A]
    std::vector<uint8_t> map = std::vector<uint8_t>(64 * 64 * 4);   // live ISOMAP [2162]
    std::array<uint8_t, 60> attrs{};          // cube attributes DS:223D
    int camX = 0, camY = 0, phase = 0, marker = -1;
    struct Ch {
        int wx = 0, wy = 0, height = 0, frame = 0xFFFF;  // frame as 0080:5DB1 computes it
        bool mirrored = false, inView = false;
        int baseFrame = -1;    // the first frame of its sheet, -1 none
        int facingOffset = 0;  // from a pose facing us to the same facing away
        int anchorFrame = -1;  // standing frame of the current facing (base + facing offset)
        int parent = -1;       // character this one rides on (DS:00F9), -1 none
        // Its place in the game's draw list (DS:58FB), which decides who is in
        // front of two on one spot. UNLISTED outside the 8x8 view.
        static constexpr int UNLISTED = 255;
        int order = UNLISTED;
        // Robin: where the stick or the arrow keys sent him at his last step,
        // -1 to 1 on each map axis; both for straight across, up or down
        // (setExtraStep). 0 0: nowhere, since he stands, and for everybody else.
        int askX = 0, askY = 0;
        int wantX = 0, wantY = 0;  // the same at this moment, whether he steps or not
        // Robin: the game moves him by whole units. The part of his last straight
        // step it is still owed, for drawing him evenly; less than 1 on each axis.
        double restX = 0, restY = 0;
    };
    std::vector<Ch> chars;
    uint32_t cubes = 0, men = 0, men2 = 0, ideo = 0;  // linear addresses of the graphics
};

// Where the machine gets the time and how it waits. Tests bring their own.
struct Clock {
    virtual ~Clock() = default;
    virtual uint64_t now() = 0;
    virtual uint64_t frequency() = 0;  // counts of now() in a second
    virtual void sleep(uint32_t ms) = 0;
};

struct MachineOptions {
    bool sound = true;            // load the AdLib driver (ADLIB.OVL + ADLIB.BIN)
    const char* wavCapture = nullptr;  // also write all audio to this WAV file
    std::string statusFile;            // served as STATUS.DTA (the save the game resumes); empty = none
    Clock* clock = nullptr;            // real time if nullptr
};

class Machine : public Host {
public:
    // `frontend` is called ~60 times a second, or as setDisplayPaced says, from
    // inside the game's own loops: poll SDL, feed input, present mem[A0000]
    // using palette().
    using Frontend = std::function<void(Machine&)>;

    Machine(DataDir data, std::string saveDir, char language, Frontend frontend, MachineOptions opt = {});

    void run();  // returns when the game quits
    void requestQuit() { quit_ = true; }

    // --- saving (src/saves.h) ---
    // The game's save data as STATUS.DTA holds it (0080:3E3B): 0x4000 bytes
    // from the far pointer DS:2162, then DS:0000..2116.
    std::vector<uint8_t> statusBlock() const;
    // Called from the main loop between iterations (after 0080:6883), where
    // no rule or script is half done: the place to take a save.
    void setSafePoint(std::function<void(Machine&)> f) { safePoint_ = std::move(f); }
    // Season of the cubes last loaded (CUBESn.GFX), and how often it changed.
    int season() const { return season_; }
    uint32_t seasonChanges() const { return seasonChanges_; }
    // Run the timer and frames as fast as possible (no real-time pacing, no sound).
    void setTurbo(bool on);
    bool turbo() const { return wantTurbo_; }
    uint32_t timerTicks() const { return biosTicks_; }  // of the 50 Hz timer so far
    // Call the frontend once per refresh of a display that presenting waits
    // for (its rate as the system reports it; at most 240 a second). 0 or an
    // impossible rate: 60 a second by the timer. Turbo ignores it.
    void setDisplayPaced(double refreshHz) { paceHz_ = displayPace(refreshHz); }
    double paceHz() const { return paceHz_; }  // 0: by the timer

    // Video
    const uint8_t* vram() const { return mem_.data() + 0xA0000; }
    Palette palette() const;
    bool paletteChanged() const { return palDirty_; }

    // Input from the frontend (PC set-1 scancodes; release = code | 0x80)
    void keyEvent(uint8_t scancode, bool down);
    // Nobody holds this key any more, whether or not keyEvent tells the game so.
    void keyLetGo(uint8_t scancode) { hold(Holder::Letter, arrowOf(scancode), false); }
    MouseState& mouse() { return mouse_; }
    bool takesMouse() const { return mouseMask_ != 0; }  // it has asked for the mouse's events
    // Call after changing mouse(): delivers the driver callback (INT 33h/0Ch).
    void mouseChanged(bool moved, bool leftDown, bool leftUp, bool rightDown, bool rightUp);

    // Game-state access for the controller layer (data segment 0x80).
    uint8_t ds8(uint16_t off) const { return mem_[(uint32_t(CODE_SEG) << 4) + off]; }
    uint16_t ds16(uint16_t off) const { return uint16_t(ds8(off) | (ds8(uint16_t(off + 1)) << 8)); }
    void setByte(uint16_t off, uint8_t v) { mem_[(uint32_t(CODE_SEG) << 4) + off] = v; }
    // Inject a left-button press (at x,y in 320x200 space) or release into the
    // game's click slot (DS:219A-219D), the way the mouse callback does.
    // Queued, and released only after the game consumed the previous one.
    void queueClick(int x, int y, bool press) { queue({x, y, press, -1, -1}); }
    // A press on this character, wherever he is in the view when the game reads it, and whoever
    // else is there. If he isn't in the view then, it is on nothing.
    void queueTarget(int who) { queue({0, 0, true, -1, who}); }
    // The release of this icon, whichever was pressed since. The game itself takes any for the
    // last icon pressed (0080:2923), so a heart pressed on the way kept him walking for ever.
    void queueRelease(int icon) { queue({0, 0, false, icon, -1}); }
    bool clickQueueEmpty() const { return clickQueue_.empty(); }
    bool clicksRead() const;  // every click so far, and the rules have heard of a target

    Cpu& cpu() { return cpu_; }
    uint8_t* memory() { return mem_.data(); }
    static constexpr uint16_t CODE_SEG = 0x80;

    // Host
    void interrupt(Cpu& c, uint8_t n) override;
    uint8_t in8(Cpu& c, uint16_t port) override;
    void out8(Cpu& c, uint16_t port, uint8_t v) override;
    void farCallHook(Cpu& c, uint16_t seg, uint16_t off) override;
    void poll(Cpu& c) override;
    void fault(Cpu& c, const char* what, uint16_t at) override;
    void hook(Cpu& c, uint16_t routine) override;

    const ViewSnapshot& viewSnapshot() const { return view_; }

    // Eight-direction walking for Robin (see docs/CONTROLS.md). While set, each
    // step of his walk along `primaryDir` (the held arrow's map axis, 0=+x
    // 1=-y 2=+y 3=-x) also moves him along `extraDir`, through the original
    // step routine 0080:6331 so collision is unchanged. extraDir < 0: off.
    enum class StepSpeed { World, Screen };
    void setExtraStep(int primaryDir, int extraDir, StepSpeed speed = StepSpeed::World);
    // Robin walks because an arrow icon is held, not because a scene walks him.
    // Only the event rules for the arrows give him this state (docs/CONTROLS.md).
    bool playerWalks() const { return ds16(0x0004) < 40 && ds8(uint16_t(0x0FD1 + 32 * ds16(0x0004))) == 28; }

private:
    void loadProgram();
    void callNear(void (*fn)(Cpu&));
    void runIsr(uint8_t vec);
    void runTimerTick();
    void runMouseHandler();
    void feedClickQueue();
    // The release the next update reads: the one in DS:219A, or the mouse's behind its press, DS:219F.
    enum class Release { None, Now, Late };
    Release nextRelease() const {
        return ds8(0x219A) == 2 ? Release::Now : ds8(0x219A) == 0 && ds8(0x219F) == 1 ? Release::Late : Release::None;
    }
    int iconAt(int x, int y) const;
    int arrowOf(uint8_t scancode) const;
    void pressIcon(int icon);
    void settleWalk();
    int arrowFaced() const;
    void lightArrow(int icon);
    void saveRelease();
    void letGo(int icon);
    void updateWorld();
    void hitTarget(int who);
    void stopWalk();
    void keepPace();
    void takeSpoils();
    void int21(Cpu& c);
    void int33(Cpu& c);
    void loadOverlay(Cpu& c);
    void renderAudio(double seconds);
    std::string readAsciiz(uint16_t seg, uint16_t off) const;

    DataDir data_;
    std::string saveDir_;
    char language_;
    Frontend frontend_;
    std::vector<uint8_t> mem_;
    Cpu cpu_;

    // DOS
    uint16_t nextFreeSeg_ = 0x0900;
    static constexpr uint16_t PSP_SEG = 0x9F00, MEM_TOP = 0x9F00;
    std::map<int, std::unique_ptr<std::fstream>> files_;
    int nextHandle_ = 5;
    std::array<uint32_t, 256> vectors_{};  // seg<<16 | off

    // Recompiled sound-driver overlays, by the segment they were loaded at
    struct Module {
        void (*dispatch)(Cpu&, uint16_t);
        bool (*has)(uint16_t);
    };
    std::map<uint16_t, Module> overlays_;
    MachineOptions opt_;
    ViewSnapshot view_;
    int stepPrimary_ = -1, stepExtra_ = -1;
    StepSpeed stepSpeed_ = StepSpeed::World;
    bool inStepHook_ = false;
    double stepAccPrimary_ = 0, stepAccExtra_ = 0;
    int askX_ = 0, askY_ = 0;  // what they asked for at his last step
    double restX_ = 0, restY_ = 0;  // what that step still owes him
    bool stepped_ = false;     // since the first view of the last update, blocked or not
    // The way the stick asks for, -1 to 1 on each map axis.
    // Nowhere while he isn't the player's to walk.
    int wantX() const { return !playerWalks() ? 0 : (stepPrimary_ == 0 || stepExtra_ == 0) - (stepPrimary_ == 3 || stepExtra_ == 3); }
    int wantY() const { return !playerWalks() ? 0 : (stepPrimary_ == 2 || stepExtra_ == 2) - (stepPrimary_ == 1 || stepExtra_ == 1); }
    void extraStep(Cpu& c);
    uint32_t farPtr(uint16_t at) const { return (uint32_t(ds16(uint16_t(at + 2))) << 4) + ds16(at); }
    audio::Opl opl_;
    audio::AudioOut audioOut_;
    bool audioOpen_ = false;
    std::vector<int16_t> audioBuf_;

    // VGA DAC
    std::array<uint8_t, 768> dac_{};
    int dacWrite_ = 0, dacRead_ = 0;
    bool palDirty_ = true;

    // Keyboard / mouse / timer
    std::deque<uint8_t> keyQueue_;
    uint8_t port60_ = 0;
    MouseState mouse_;
    uint16_t mouseHandlerSeg_ = 0, mouseHandlerOff_ = 0, mouseMask_ = 0, mousePending_ = 0;
    struct Click { int x, y; bool press; int icon, who; };
    void queue(const Click& k);
    std::deque<Click> clickQueue_;
    int mouseIcon_ = -1;       // the icon the mouse's button went down on, -1 none
    bool pressLost_ = false;   // the game missed that press, so its release is nobody's
    // Whose the releases in DS:219A and DS:219F are; -1: the icon's pressed last, as the game has it.
    int releaseIcon_ = -1, lateIcon_ = -1;
    int target_ = -1;          // the press in DS:219A is on this character, -1: on a place
    bool letGo_ = false;       // an arrow was, and the game can't be told by a click
    // Who holds which arrow icon now, the last one pressed at the end: queueClick (the stick, the
    // arrow keys) and the mouse one each, the letters any.
    enum class Holder { Queue, Mouse, Letter };
    struct Hold { Holder who; int icon; };
    std::vector<Hold> held_;
    int queuedIcon_ = -1;  // that queueClick pressed last, -1 none
    void hold(Holder who, int icon, bool down);
    bool holds(int icon) const;
    bool walked_ = false;  // when settleWalk last looked
    bool inIsr_ = false;
    bool quit_ = false;
    std::function<void(Machine&)> safePoint_;
    bool scriptsWaiting() const;  // an event or a script waits for the main loop
    // Since the last update of the world they haven't all had their turn, and
    // are still within the work they may do before it goes on without them.
    bool scriptsBehind() const { return inMainLoop_ && !scriptsDone_ && scriptWork_ < MAX_SCRIPT_WORK; }
    // In polls (64 loop turns each); docs/RECOMP.md, "The scripts' turn".
    static constexpr int MAX_SCRIPT_WORK = 2000;
    bool inMainLoop_ = false, scriptsDone_ = true;
    int scriptWork_ = 0;
    int season_ = -1;
    uint32_t seasonChanges_ = 0;
    bool turbo_ = false, wantTurbo_ = false;
    void applyTurbo();
    uint64_t virtualNow_ = 0;
    Clock& clock_;
    uint64_t nextTick_ = 0, nextFrame_ = 0, perfFreq_ = 1;
    double paceHz_ = 0;
    uint32_t biosTicks_ = 0;
};

}  // namespace rh::recomp
