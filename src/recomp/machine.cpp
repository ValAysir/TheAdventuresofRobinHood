#include "recomp/machine.h"

#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

#include "recomp/exepack.h"
#include "saves.h"
#include "recomp_adlibbin_funcs.h"
#include "recomp_adlibovl_funcs.h"
#include "recomp_funcs.h"

namespace fs = std::filesystem;

namespace rh::recomp {

namespace {
const bool kTrace = std::getenv("RH_TRACE") != nullptr;
// Fake BIOS addresses handed out for vectors we don't own.
constexpr uint32_t BIOS_IRET = 0xF000FF53u;
constexpr uint16_t ICON_LAST = 0x27E4;   // the icon pressed last
constexpr uint16_t ICON_STATE = 0x1AE9;  // byte[]: 0 hidden, 1 recovering, 2 ready, 3 pressed
constexpr uint16_t ICON_WAITS = 0x27CE;  // 1: it is for a target, and waits for one
constexpr uint16_t EVENT = 0x6707;       // 1: an icon was pressed and the rules haven't heard yet
constexpr uint16_t PICTURE = 0x2209;     // 1: a picture is up
constexpr uint16_t MAP = 0x6708;         // 1: the crystal ball's map is up
constexpr uint16_t BUTTON = 0x3F5C;      // the mouse's, as the game last heard
constexpr uint16_t KEYMAP = 0x27CF;      // the scancode of each icon's key

bool isArrow(int icon) { return icon >= 14 && icon <= 17; }
constexpr int ARROWS[4] = {17, 15, 16, 14};  // by the way he faces, DS:00D1

struct RealClock : Clock {
    uint64_t now() override { return SDL_GetPerformanceCounter(); }
    uint64_t frequency() override { return SDL_GetPerformanceFrequency(); }
    void sleep(uint32_t ms) override { SDL_Delay(ms); }
} realClock;
}  // namespace

Machine::Machine(DataDir data, std::string saveDir, char language, Frontend frontend, MachineOptions opt)
    : data_(std::move(data)), saveDir_(std::move(saveDir)), language_(language), frontend_(std::move(frontend)),
      mem_(0x110000, 0), opt_(opt), clock_(opt.clock ? *opt.clock : realClock) {
    cpu_.mem = mem_.data();
    cpu_.host = this;
    vectors_.fill(BIOS_IRET);
    mem_[0xFFF53] = 0xCF;  // IRET at the fake BIOS vector
    // The game looks for a mouse driver by checking that the INT 33h vector
    // doesn't point at an IRET (0080:3EB3).
    vectors_[0x33] = 0xF000FF60u;
    mem_[0xFFF60] = 0xEA;
    perfFreq_ = clock_.frequency();
    loadProgram();
}

void Machine::loadProgram() {
    const Bytes exe = data_.read("ISOVGA.EXE");
    const UnpackedExe u = unpackExe(exe);
    if (u.image.size() > 0x9000 || u.cs != CODE_SEG || u.ip != 0x23BB)
        throw std::runtime_error("ISOVGA.EXE is not the expected version (entry " + std::to_string(u.cs) + ":" +
                                 std::to_string(u.ip) + ")");
    std::copy(u.image.begin(), u.image.end(), mem_.begin());  // load segment 0
    nextFreeSeg_ = uint16_t((u.image.size() + 15) / 16 + 0x40);

    // PSP: command tail " <lang>" (no sound letter = silent built-in driver).
    const uint32_t psp = uint32_t(PSP_SEG) << 4;
    mem_[psp + 0x80] = 2;
    mem_[psp + 0x81] = ' ';
    mem_[psp + 0x82] = uint8_t(language_);
    mem_[psp + 0x83] = '\r';
}

void Machine::callNear(void (*fn)(Cpu&)) {
    cpu_.push(0xFFFF);
    fn(cpu_);
    cpu_.unwind = 0;
}

void Machine::run() {
    Cpu& c = cpu_;
    c.cs = c.ds = CODE_SEG;
    c.ss = 0;
    c.sp = 0x0800;
    c.es = PSP_SEG;
    nextTick_ = nextFrame_ = clock_.now();
    applyTurbo();
    try {
        // Equivalent of the entry routine 0080:23BB without the manual-word
        // copy protection (0080:43CB) and the DOS memory shrink.
        c.wr16(CODE_SEG, 0x214C, PSP_SEG);
        c.wr16(CODE_SEG, 0x214A, c.sp);
        callNear(f_25e4);  // seed RNG from the BIOS clock
        // Copy protection: setup (0080:445B) hangs unless the manual-word hash
        // matches; 0x2BB is the value the check accepts unconditionally.
        c.wr16(CODE_SEG, 0x43C7, 0x02BB);
        c.wr8(CODE_SEG, 0x21DB, uint8_t(language_));  // rules filename letter
        // Sound card letter (0080:4514): 'A' loads ADLIB.BIN + ADLIB.OVL.
        const bool sound = opt_.sound && data_.exists("ADLIB.OVL") && data_.exists("ADLIB.BIN") &&
                           data_.exists("ROBIN.MUS");
        c.wr8(CODE_SEG, 0x2237, sound ? 'A' : 0);
        if (sound) {
            audioOpen_ = audioOut_.open();
            if (opt_.wavCapture) audioOut_.startCapture(opt_.wavCapture);
        }
        callNear(f_4514);  // sound driver (built-in silent one)
        callNear(f_2415);  // hook INT 9
        callNear(f_24a1);  // setup: buffers, graphics, data, rules, INT 8
        // The heart has no key, only the F that stands for none and is the sword's: H, for who
        // walks with the mouse and has no hand left to click it.
        if (ds8(KEYMAP + 3) == 0x21) setByte(KEYMAP + 3, 0x23);
        inMainLoop_ = true;
        for (;;) {         // 0080:683A main loop
            if (!scriptsDone_ && !scriptsWaiting()) scriptsDone_ = true;
            settleWalk();
            stopWalk();
            callNear(f_6842);
            callNear(f_6883);
            keepPace();
            takeSpoils();
            if (safePoint_) safePoint_(*this);
            c.poll();
            if (quit_) throw QuitGame{};
        }
    } catch (const QuitGame&) {
    }
}

void Machine::keepPace() {
    // The walk by the arrows chooses between walking and running only as it begins (script 26),
    // by what is left of the heart's time. For one under way do what that script does then: give
    // him the other motion, for the next step. It ends a run itself, but only when something
    // happens to wake it. Nothing else of the walk begins anew.
    constexpr uint8_t WALK = 87, RUN = 88;
    constexpr uint16_t LEFT = 0x0FD1 + 32 + 15;  // attribute 15 of character #1
    if (!playerWalks()) return;
    const uint16_t who = ds16(0x0004);
    if (ds8(uint16_t(0x0FD1 + 32 * who + 1)) != 1) return;  // it hasn't begun yet
    const uint16_t stepAt = uint16_t(0x2011 + who);
    const uint8_t motion = ds8(uint16_t(0x2039 + who)), step = ds8(stepAt);
    uint8_t pace = motion;
    if (motion == WALK && ds8(LEFT) > 1) pace = RUN;
    if (motion == RUN && ds8(LEFT) == 0) pace = WALK;
    if (pace == motion) return;
    const Cpu saved = cpu_;
    cpu_.ifl = false;  // no update in the middle of it
    cpu_.bx = who;
    cpu_.cx = pace;
    callNear(f_645c);  // as action 24
    cpu_ = saved;
    setByte(stepAt, step);  // both have a step of each leg: the other one's turn is still next
}

// Not as in the original: a merry man's loot is Robin's as soon as the man says he has brought
// it (docs/ENGINE.md, "Loot"). There Robin then walked over to collect it, and sending him
// elsewhere meanwhile left the man with the money for good.
void Machine::takeSpoils() {
    constexpr int ROBIN = 3, FIRST_MAN = 4, LAST_MAN = 6;
    constexpr uint8_t BRINGING = 57, SAID_SO = 3, CHOOSING = 255, COLLECT = 122, SHOW_PURSE = 95;
    constexpr uint16_t ATTRS = 0x0FD1, MONEY = 13, DUE = 0x0329, QUEUE = 0x2061;
    constexpr int QUEUED = 10;  // messages waiting their time: time, to whom, from whom, which
    for (int man = FIRST_MAN; man <= LAST_MAN; ++man) {
        const uint16_t him = uint16_t(ATTRS + 32 * man);
        if (ds8(him) != BRINGING || ds8(uint16_t(him + 1)) != SAID_SO) continue;
        const uint16_t purse = uint16_t(ATTRS + 32 * ROBIN + MONEY);
        setByte(purse, uint8_t(std::min(255, ds8(purse) + ds8(uint16_t(him + MONEY)))));
        setByte(uint16_t(him + MONEY), 0);
        // He is done, as when Robin has taken it.
        setByte(him, CHOOSING);
        for (int k = 1; k <= 3; ++k) setByte(uint16_t(him + k), 0);
        setByte(uint16_t(DUE + man), 1);
        // His word to Robin to come and collect becomes the one that redraws the coins.
        for (int k = 0; k < QUEUED; ++k) {
            const uint16_t at = uint16_t(QUEUE + 6 * k);
            if (ds16(uint16_t(at + 2)) == ROBIN && ds8(uint16_t(at + 4)) == man && ds8(uint16_t(at + 5)) == COLLECT)
                setByte(uint16_t(at + 5), SHOW_PURSE);
        }
    }
}

// ------------------------------------------------------------------ timing

std::vector<uint8_t> Machine::statusBlock() const {
    std::vector<uint8_t> v;
    v.reserve(0x4000 + 0x2117);
    const uint32_t map = farPtr(0x2162);
    v.insert(v.end(), mem_.data() + map, mem_.data() + map + 0x4000);
    const uint32_t ds = uint32_t(CODE_SEG) * 16;
    v.insert(v.end(), mem_.data() + ds, mem_.data() + ds + 0x2117);
    return v;
}

void Machine::setTurbo(bool on) {
    // Takes effect at the start of the next top-level poll: switching inside
    // a poll (the frontend runs in one) would mix the virtual and real clocks.
    wantTurbo_ = on;
}

void Machine::applyTurbo() {
    if (wantTurbo_ == turbo_) return;
    turbo_ = wantTurbo_;
    const uint64_t now = clock_.now();
    virtualNow_ = now;
    nextTick_ = nextFrame_ = now;  // either way, carry on from "now"
}

bool Machine::scriptsWaiting() const {
    const uint8_t event = ds8(0x6707);
    if (event != 0 && (ds8(0x27CE) != 1 || event == 3)) return true;  // as 0080:6842 decides
    const int n = std::min<int>(ds16(0x0007), 40);
    for (int i = 0; i < n; ++i)
        if (ds8(uint16_t(0x0329 + i)) != 0) return true;
    return false;
}

void Machine::runTimerTick() {
    // Every 11th tick (DS:2205 = 0) updates the world. Some of what an update
    // tells the scripts holds until the next one only ("he has just left"), so
    // that waits until they have seen it. The sound driver's tick doesn't: the
    // flag is the handler's own for "still busy with the last update".
    const bool updates = inMainLoop_ && ds8(0x2205) == 0 && ds8(0x2208) == 0;
    const bool hold = updates && scriptsBehind();
    if (hold) setByte(0x2208, 1);
    // The AdLib driver's tick runs inside (0080:264D).
    if (updates && !hold) updateWorld();
    else runIsr(8);
    if (hold) {
        setByte(0x2208, 0);
    } else if (updates) {
        scriptsDone_ = false;
        scriptWork_ = 0;
    }
}

void Machine::updateWorld() {
    // It reads one click or key (0080:28EE), and a release counts for the icon pressed last, DS:27E4.
    // Say whose it is. Not sooner: a script may still ask which icon was pressed.
    const Release release = nextRelease();
    const int icon = release == Release::Now ? releaseIcon_ : release == Release::Late ? lateIcon_ : -1;
    // But while an icon waits for its target, DS:27E4 is how the rules know which (condition 28).
    // The game reads releases then and does nothing with them; a key's leaves its own icon there.
    const bool armed = ds8(ICON_WAITS) == 1;
    const uint8_t last = ds8(ICON_LAST);
    if (icon >= 0 && !armed) setByte(ICON_LAST, uint8_t(icon));
    const uint8_t event = ds8(EVENT);
    // A press on somebody. What waits for a key or a click has its own use for one (as above), and
    // on the map it would be a place. While a picture is up the world stands still.
    if (ds8(0x219A) != 1) target_ = -1;
    if (target_ >= 0 && ds8(MAP) == 1) {
        setByte(0x219A, 0);
        target_ = -1;
    }
    const bool reads = target_ >= 0 && ds8(PICTURE) != 1 && ds16(0x219B) == 0 && ds16(0x219D) == 0;
    runIsr(8);
    if (reads && ds8(0x219A) == 0) {  // else a key came first
        hitTarget(target_);
        target_ = -1;
    }
    const int read = ds8(ICON_LAST);
    // An arrow let go while one is held, or a click on no icon, which counts for the arrow pressed
    // last: the rules would end his walk (settleWalk).
    if (event != 2 && ds8(EVENT) == 2 && isArrow(read) && !held_.empty()) {
        setByte(EVENT, 0);
        letGo_ = true;
    }
    if (!armed) return;
    if (ds8(ICON_WAITS) != 1) {
        // Any icon pressed puts the waiting one away, and that is all the game does with the press
        // (0080:28DD). An arrow is there to walk by: once more, now that none waits.
        if (isArrow(read)) pressIcon(read);
        return;
    }
    if (nextRelease() != release) letGo(icon);
    if (read != last) {
        setByte(ICON_LAST, last);
        letGo(read);
    }
}

void Machine::pressIcon(int icon) {
    const Cpu saved = cpu_;
    inIsr_ = true;  // part of the update
    cpu_.ifl = false;
    cpu_.cs = cpu_.ds = CODE_SEG;
    cpu_.ax = uint16_t(icon);
    cpu_.bx = 1;
    callNear(f_285c);
    inIsr_ = false;
    cpu_ = saved;
}

void Machine::hitTarget(int who) {
    // As 0080:29DA does for the first character it finds under a click, in this same update: it has
    // moved the view and placed everybody in it (0080:5A17) before it read the click.
    if (who == ds16(0x0004) || who >= ds16(0x0007)) return;
    if (ds8(uint16_t(0x5973 + who)) == 0xFF || ds16(uint16_t(0x0261 + 2 * who)) == 0xFFFF) return;
    setByte(0x21A0, uint8_t(who));
    setByte(EVENT, ds8(ICON_WAITS) == 1 ? 3 : 4);
}

int Machine::arrowOf(uint8_t scancode) const {
    for (int icon = 14; icon <= 17; ++icon)
        if (ds8(uint16_t(KEYMAP + icon)) == scancode) return icon;
    return -1;
}

bool Machine::clicksRead() const {
    return clickQueue_.empty() && ds8(0x219A) == 0 && ds8(0x219F) == 0 && ds8(EVENT) != 3;
}

void Machine::hold(Holder who, int icon, bool down) {
    held_.erase(std::remove_if(held_.begin(), held_.end(),
                               [&](const Hold& h) { return h.who == who && (h.icon == icon || who != Holder::Letter); }),
                held_.end());
    if (down && isArrow(icon)) held_.push_back({who, icon});
}

void Machine::settleWalk() {
    // He walks by an arrow: it must be one that is held, or he goes the way of the one pressed last
    // of those that are, and if there is none, his walk ends. A release may have been read while
    // another arrow was held (updateWorld), or got lost: what waits for a key or a click (pictures,
    // the status screen, the map, captions) throws away what it finds waiting (0080:7D03, 7D35,
    // 25BD), or takes a letter's release for the key. Not while a press or release is on its way,
    // or before the rules have heard of the last: they ask DS:27E4 which icon it was. While an icon
    // waits for its target they hear of no other.
    if (playerWalks()) walked_ = true;
    else if (!walked_) return;
    if (!clickQueue_.empty() || !keyQueue_.empty() || ds8(0x219A) != 0 || ds8(0x219F) != 0) return;
    if (ds16(0x253D) != ds16(0x253F)) return;  // the game's own queue of keys
    if (ds8(EVENT) != 0 && ds8(ICON_WAITS) != 1) return;
    if (!playerWalks()) {  // any more
        walked_ = false;
        if (held_.empty()) lightArrow(-1);
        return;
    }
    const int icon = arrowFaced();
    if (held_.empty()) return letGo(icon);
    if (holds(icon)) return;
    const int now = held_.back().icon;
    // His steps go the way he faces (0080:6331), as when the controller turns him.
    setByte(uint16_t(0x00D1 + ds16(0x0004)), uint8_t(std::find(ARROWS, ARROWS + 4, now) - ARROWS));
    if (ds8(ICON_WAITS) != 1) setByte(ICON_LAST, uint8_t(now));
    lightArrow(now);
}

bool Machine::holds(int icon) const {
    return std::any_of(held_.begin(), held_.end(), [&](const Hold& h) { return h.icon == icon; });
}

int Machine::arrowFaced() const { return ARROWS[ds8(uint16_t(0x00D1 + ds16(0x0004))) & 3]; }

void Machine::lightArrow(int icon) {
    // Of the arrows this one is lit, or none (-1). With the feather in use all four are, to look round.
    if (ds8(ICON_STATE + 12) == 1) return;
    bool changed = false;
    for (int i = 14; i <= 17; ++i) {
        const uint16_t at = uint16_t(ICON_STATE + i);
        const uint8_t state = ds8(at), wanted = i == icon ? 3 : 2;
        if (state < 2 || state == wanted) continue;
        setByte(at, wanted);
        changed = true;
    }
    if (!changed) return;
    const Cpu saved = cpu_;
    cpu_.ifl = false;
    callNear(f_2817);  // draws the panel
    cpu_ = saved;
}

void Machine::stopWalk() {
    // As the game and its rules do it when an arrow is let go. If another is held, settleWalk
    // sends him its way.
    if (!letGo_) return;
    letGo_ = false;
    if (!held_.empty()) {
        if (playerWalks() && holds(arrowFaced())) lightArrow(arrowFaced());  // else settleWalk will
        return;
    }
    lightArrow(-1);
    if (!playerWalks()) return;
    // Action 36: state 38, from its beginning.
    const uint16_t who = ds16(0x0004), state = uint16_t(0x0FD1 + 32 * who);
    setByte(state, 38);
    for (int k = 1; k < 4; ++k) setByte(uint16_t(state + k), 0);
    setByte(uint16_t(0x0329 + who), 1);  // his script's turn
}

void Machine::poll(Cpu& c) {
    if (!inIsr_) {
        applyTurbo();
        if (scriptWork_ < MAX_SCRIPT_WORK) ++scriptWork_;
    }
    const uint64_t tick = perfFreq_ / 50;  // PIT reprogrammed to 50 Hz (0x5D37)
    // Turbo: a virtual clock that moves a quarter tick per poll, so waits in
    // the game pass as fast as the code can run.
    const uint64_t now = turbo_ ? (virtualNow_ += tick / 4) : clock_.now();
    bool idle = true;
    if (!inIsr_ && c.ifl) {
        while (!keyQueue_.empty()) {
            port60_ = keyQueue_.front();
            keyQueue_.pop_front();
            runIsr(9);
            idle = false;
        }
        if (mousePending_) { runMouseHandler(); idle = false; }
        feedClickQueue();
        int guard = 0;
        while (now >= nextTick_ && guard++ < 5) {
            nextTick_ += tick;
            ++biosTicks_;
            runTimerTick();
            if (!turbo_) renderAudio(1.0 / 50.0);
            idle = false;
        }
        if (now > nextTick_ + tick * 10) nextTick_ = now;  // after a stall, don't fast-forward
    }
    if (now >= nextFrame_) {
        if (kTrace) {
            static int fr = 0;
            if (++fr % 60 == 0) {
                int nz = 0;
                for (int k = 0; k < 64000; ++k) nz += vram()[k] != 0;
                std::fprintf(stderr, "[frame %d] ms=%u vram nonzero=%d ticks=%u views=%u int8=%08X loop=%04X\n", fr,
                             unsigned(SDL_GetTicks()), nz, biosTicks_, view_.serial, vectors_[8], cpu_.lastLoop);
            }
        }
        frontend_(*this);
        // Timed from its return, or slow drawing would leave the game no time.
        // The virtual clock stands still meanwhile and needs no such care.
        nextFrame_ = turbo_ ? now + perfFreq_ / 60
                            : nextFrameDue(now, clock_.now(), perfFreq_, paceHz_);
        idle = false;  // `now` is old: the next poll decides whether to sleep
        if (quit_ && !inIsr_) throw QuitGame{};
    }
    if (idle && !inIsr_ && !turbo_ && !scriptsBehind()) {
        const uint64_t until = std::min(nextTick_, nextFrame_);
        if (until > now && (until - now) * 1000 / perfFreq_ >= 2) clock_.sleep(1);
    }
}

void Machine::runIsr(uint8_t vec) {
    const uint32_t v = vectors_[vec];
    const uint16_t seg = uint16_t(v >> 16), off = uint16_t(v);
    if (seg != CODE_SEG || !hasFunction(off)) return;
    Cpu saved = cpu_;  // a hardware interrupt is invisible to the interrupted code
    inIsr_ = true;
    cpu_.push(cpu_.flags());
    cpu_.push(cpu_.cs);
    cpu_.push(0xFFFF);
    cpu_.ifl = false;
    cpu_.cs = CODE_SEG;
    dispatch(cpu_, off);
    inIsr_ = false;
    const uint16_t sp = saved.sp;
    cpu_ = saved;
    cpu_.sp = sp;
}

void Machine::mouseChanged(bool moved, bool leftDown, bool leftUp, bool rightDown, bool rightUp) {
    mouse_.x = std::clamp(mouse_.x, 0, 319);
    mouse_.y = std::clamp(mouse_.y, 0, 199);
    mousePending_ |= uint16_t((moved ? 1 : 0) | (leftDown ? 2 : 0) | (leftUp ? 4 : 0) | (rightDown ? 8 : 0) |
                              (rightUp ? 16 : 0));
}

void Machine::runMouseHandler() {
    const uint16_t events = uint16_t(mousePending_ & mouseMask_);
    mousePending_ = 0;
    if (kTrace) std::fprintf(stderr, "[mouse] events=%X mask=%X handler=%04X:%04X at %d,%d\n", events, mouseMask_,
                             mouseHandlerSeg_, mouseHandlerOff_, mouse_.x, mouse_.y);
    if (!events || mouseHandlerSeg_ != CODE_SEG || !hasFunction(mouseHandlerOff_)) return;
    const bool wasDown = ds8(BUTTON) == 1;
    if (mouse_.left != wasDown) saveRelease();
    const uint8_t now = ds8(0x219A), late = ds8(0x219F);
    Cpu saved = cpu_;
    inIsr_ = true;
    cpu_.ax = events;
    cpu_.bx = uint16_t((mouse_.left ? 1 : 0) | (mouse_.right ? 2 : 0));
    cpu_.cx = uint16_t(mouse_.x * 2);
    cpu_.dx = uint16_t(mouse_.y);
    // The game ignores CX/DX and uses the cumulative mickey counters as its
    // pointer position: x = SI, y = DI/2 (0080:3F00 / 3F39).
    cpu_.si = uint16_t(mouse_.x);
    cpu_.di = uint16_t(mouse_.y * 2);
    cpu_.push(cpu_.cs);
    cpu_.push(0xFFFF);
    cpu_.cs = CODE_SEG;
    // A driver calls it with the direction flag clear. The game may be drawing a mirrored
    // character, backwards; it gets its own flag back with the rest.
    cpu_.df = false;
    dispatch(cpu_, mouseHandlerOff_);  // far routine, ends in RETF
    inIsr_ = false;
    cpu_ = saved;
    const bool down = ds8(BUTTON) == 1;
    if (down == wasDown) return;
    if (down) {
        // For the pointer's tip, as 0080:3F8A has it.
        mouseIcon_ = iconAt(std::min(mouse_.x, 0x130) + 5, std::min(mouse_.y, 0xB8) + 1);
        if (ds8(MAP) == 1) mouseIcon_ = -1;  // no icons there
        pressLost_ = now == 1;  // another hasn't been read yet
        if (!pressLost_) target_ = -1;
    }
    hold(Holder::Mouse, mouseIcon_, down && !pressLost_);
    if (pressLost_) {  // the game takes it, and its release, for a release of the other
        setByte(0x219A, now);
        setByte(0x219F, late);
    } else if (!down) {
        (now == 1 ? lateIcon_ : releaseIcon_) = mouseIcon_;
    }
}

void Machine::saveRelease() {
    // Another click is about to use DS:219A or 219F. If a release waits there, the game would never
    // hear of it, or too late, and he would walk on. A press stays, and the mouse's is lost, as ever.
    const Release release = nextRelease();
    if (release == Release::None) return;
    letGo(release == Release::Now ? releaseIcon_ : lateIcon_);
    setByte(release == Release::Now ? 0x219A : 0x219F, 0);
}

void Machine::letGo(int icon) {
    // Without the game's click slot: stopWalk does it. The rules ask for no other icon's release, and
    // another icon goes dark with the release of the click that took its place.
    if (!isArrow(icon)) return;
    letGo_ = true;
    if (ds8(EVENT) == 1 && ds8(ICON_LAST) == icon) setByte(EVENT, 0);  // before he set off
}

void Machine::renderAudio(double seconds) {
    if (overlays_.empty() || (!audioOpen_ && !opt_.wavCapture)) return;
    audioBuf_.clear();
    opl_.generate(seconds, audioBuf_);
    audioOut_.submit(audioBuf_);
}

void Machine::queue(const Click& k) {
    if (k.press) {
        queuedIcon_ = -1;
        if (clickQueue_.size() >= 16) return;
        queuedIcon_ = k.who < 0 ? iconAt(k.x, k.y) : -1;
        if (isArrow(queuedIcon_)) hold(Holder::Queue, queuedIcon_, true);
    } else if (const int icon = k.icon >= 0 ? k.icon : queuedIcon_; isArrow(icon)) {
        hold(Holder::Queue, icon, false);
    }
    clickQueue_.push_back(k);  // a release is never dropped
}

int Machine::iconAt(int x, int y) const {
    // As 0080:2984 finds it.
    for (int i = std::min<int>(ds16(0x2768), 20) - 1; i >= 0; --i) {
        const int left = ds16(uint16_t(0x276A + 2 * i)), top = ds16(uint16_t(0x2792 + 2 * i));
        if (x >= left && x <= left + 16 && y >= top && y <= top + 16) return i;
    }
    return -1;
}

void Machine::feedClickQueue() {
    // DS:219A: 0 = no click pending, 1 = press pending (coords at 219B/219D),
    // 2 = release pending (consumed by 0080:28EE once per game update).
    if (ds8(0x219A) != 0) return;
    // While an icon waits for its target the game would read a release for nothing, and what is
    // behind it, the click on the target, an update later.
    while (ds8(ICON_WAITS) == 1 && !clickQueue_.empty()) {
        const Click& next = clickQueue_.front();
        if (next.press || next.icon < 0) break;
        letGo(next.icon);
        clickQueue_.pop_front();
    }
    if (clickQueue_.empty()) return;
    saveRelease();  // the mouse's, let go before its press was read (DS:219F), comes first
    const Click k = clickQueue_.front();
    clickQueue_.pop_front();
    if (k.press) {
        cpu_.wr16(CODE_SEG, 0x219B, uint16_t(k.x));
        cpu_.wr16(CODE_SEG, 0x219D, uint16_t(k.y));
        cpu_.wr8(CODE_SEG, 0x219A, 1);
        target_ = k.who;  // at 0,0 there is nothing
    } else {
        cpu_.wr8(CODE_SEG, 0x219A, 2);
        releaseIcon_ = k.icon;
    }
}

void Machine::keyEvent(uint8_t scancode, bool down) {
    if (const int icon = arrowOf(scancode); icon >= 0) hold(Holder::Letter, icon, down);
    if (keyQueue_.size() < 32) keyQueue_.push_back(uint8_t(down ? scancode : (scancode | 0x80)));
}

// ------------------------------------------------------------------ ports

uint8_t Machine::in8(Cpu&, uint16_t port) {
    switch (port) {
        case 0x60: return port60_;
        case 0x388: case 0x228: case 0x220: return opl_.readStatus();
        case 0x61: return 0;
        case 0x3DA: {  // vertical retrace: toggle so wait loops finish
            static uint8_t t = 0;
            t ^= 0x09;
            return t;
        }
        case 0x3C9: {
            const uint8_t v = dac_[dacRead_ % 768];
            dacRead_ = (dacRead_ + 1) % 768;
            return v;
        }
        default: return 0xFF;
    }
}

void Machine::out8(Cpu&, uint16_t port, uint8_t v) {
    switch (port) {
        case 0x388: case 0x228: case 0x220: opl_.writeAddress(v); break;
        case 0x389: case 0x229: case 0x221: opl_.writeData(v); break;
        case 0x3C8: dacWrite_ = v * 3; break;
        case 0x3C7: dacRead_ = v * 3; break;
        case 0x3C9:
            dac_[dacWrite_ % 768] = v & 0x3F;
            dacWrite_ = (dacWrite_ + 1) % 768;
            palDirty_ = true;
            break;
        default: break;  // PIC EOI, PIT, speaker gate, keyboard ack
    }
}

Palette Machine::palette() const { return paletteFromVga(dac_.data()); }

// ------------------------------------------------------------------ interrupts

void Machine::interrupt(Cpu& c, uint8_t n) {
    switch (n) {
        case 0x21: int21(c); break;
        case 0x33: int33(c); break;
        case 0x10:
            if (c.ax == 0x13) std::fill(mem_.begin() + 0xA0000, mem_.begin() + 0xAFA00, 0);
            break;
        case 0x1A:  // BIOS ticks
            c.cx = uint16_t(biosTicks_ >> 16);
            c.dx = uint16_t(clock_.now() / (perfFreq_ / 1000) / 55);
            c.set_axl(0);
            break;
        default: std::fprintf(stderr, "[recomp] unhandled INT %02X ax=%04X\n", n, c.ax); break;
    }
}

std::string Machine::readAsciiz(uint16_t seg, uint16_t off) const {
    std::string s;
    for (int k = 0; k < 128; ++k) {
        const char ch = char(cpu_.rd8(seg, uint16_t(off + k)));
        if (!ch) break;
        s += ch;
    }
    return s;
}

void Machine::int21(Cpu& c) {
    if (kTrace) std::fprintf(stderr, "[int21] ax=%04X bx=%04X cx=%04X dx=%04X ds=%04X\n", c.ax, c.bx, c.cx, c.dx, c.ds);
    c.cf = false;
    switch (c.axh()) {
        case 0x25: vectors_[c.axl()] = (uint32_t(c.ds) << 16) | c.dx; break;
        case 0x35:
            c.es = uint16_t(vectors_[c.axl()] >> 16);
            c.bx = uint16_t(vectors_[c.axl()]);
            break;
        case 0x4A: break;  // resize program block
        case 0x48: {       // allocate bx paragraphs
            if (nextFreeSeg_ + c.bx > MEM_TOP) { c.cf = true; c.ax = 8; c.bx = uint16_t(MEM_TOP - nextFreeSeg_); break; }
            c.ax = nextFreeSeg_;
            nextFreeSeg_ = uint16_t(nextFreeSeg_ + c.bx);
            break;
        }
        case 0x09: {  // print $-string (copy protection / errors)
            std::string s;
            for (int k = 0; k < 400; ++k) {
                const char ch = char(c.rd8(c.ds, uint16_t(c.dx + k)));
                if (ch == '$') break;
                s += ch;
            }
            std::fprintf(stderr, "%s", s.c_str());
            break;
        }
        case 0x0A: c.wr8(c.ds, uint16_t(c.dx + 1), 0); break;  // buffered input: empty line
        case 0x3C:                                             // create
        case 0x3D: {                                           // open
            const std::string name = readAsciiz(c.ds, c.dx);
            std::string path;
            std::ios::openmode mode = std::ios::binary | std::ios::in;
            if (c.axh() == 0x3C) {
                fs::create_directories(fs::u8path(saveDir_));
                path = (fs::u8path(saveDir_) / name).u8string();
                mode = std::ios::binary | std::ios::out | std::ios::trunc;
            } else {
                std::string upper;
                for (char ch : name) upper += char(std::toupper(static_cast<unsigned char>(ch)));
                if (upper == "STATUS.DTA") {
                    // The save to resume is chosen by the frontend (save slots).
                    path = opt_.statusFile;
                } else {
                    const fs::path saved = fs::u8path(saveDir_) / name;
                    path = fs::exists(saved) ? saved.u8string() : data_.resolve(name);
                    if ((c.axl() & 3) != 0) mode |= std::ios::out;
                }
                int season = -1;
                if (seasonFromFile(name, season)) {
                    if (season_ >= 0 && season != season_) ++seasonChanges_;
                    season_ = season;
                }
            }
            auto f = std::make_unique<std::fstream>(fs::u8path(path), mode);
            if (path.empty() || !f->is_open()) { c.cf = true; c.ax = 2; break; }
            if (kTrace) std::fprintf(stderr, "[int21] open %s -> %s\n", name.c_str(), path.c_str());
            const int h = nextHandle_++;
            files_[h] = std::move(f);
            c.ax = uint16_t(h);
            break;
        }
        case 0x3E: files_.erase(c.bx); break;
        case 0x3F: {  // read
            auto it = files_.find(c.bx);
            if (it == files_.end()) { c.cf = true; c.ax = 6; break; }
            std::vector<char> buf(c.cx);
            it->second->read(buf.data(), c.cx);
            const auto n = it->second->gcount();
            it->second->clear();
            for (std::streamsize k = 0; k < n; ++k) c.wr8(c.ds, uint16_t(c.dx + k), uint8_t(buf[size_t(k)]));
            c.ax = uint16_t(n);
            break;
        }
        case 0x40: {  // write
            if (c.bx == 1 || c.bx == 2) { c.ax = c.cx; break; }
            auto it = files_.find(c.bx);
            if (it == files_.end()) { c.cf = true; c.ax = 6; break; }
            for (uint16_t k = 0; k < c.cx; ++k) it->second->put(char(c.rd8(c.ds, uint16_t(c.dx + k))));
            c.ax = c.cx;
            break;
        }
        case 0x41: {  // delete (save slots only)
            std::error_code ec;
            fs::remove(fs::u8path(saveDir_) / readAsciiz(c.ds, c.dx), ec);
            break;
        }
        case 0x42: {  // seek
            auto it = files_.find(c.bx);
            if (it == files_.end()) { c.cf = true; break; }
            const std::streamoff off = std::streamoff((uint32_t(c.cx) << 16) | c.dx);
            const auto dir = c.axl() == 0 ? std::ios::beg : c.axl() == 1 ? std::ios::cur : std::ios::end;
            it->second->seekg(off, dir);
            it->second->seekp(off, dir);
            const auto pos = uint32_t(it->second->tellg());
            c.dx = uint16_t(pos >> 16);
            c.ax = uint16_t(pos);
            break;
        }
        case 0x4E: {  // find first: the overlay loader only wants the size, at DTA (PSP:80)+1A
            const std::string p = data_.resolve(readAsciiz(c.ds, c.dx));
            if (p.empty()) { c.cf = true; c.ax = 2; break; }
            const uint32_t size = uint32_t(fs::file_size(fs::u8path(p)));
            const uint32_t dta = (uint32_t(PSP_SEG) << 4) + 0x80;
            for (int k = 0; k < 4; ++k) mem_[dta + 0x1A + k] = uint8_t(size >> (8 * k));
            break;
        }
        case 0x4B:
            if (c.axl() == 3) loadOverlay(c);
            else { c.cf = true; c.ax = 1; }
            break;
        case 0x4C: throw QuitGame{};
        default: std::fprintf(stderr, "[recomp] unhandled INT 21h AH=%02X\n", c.axh()); break;
    }
}

void Machine::int33(Cpu& c) {
    switch (c.ax) {
        case 0x00: c.ax = mouse_.present ? 0xFFFF : 0; c.bx = 2; break;
        case 0x01: case 0x02: break;  // show / hide pointer (the game draws its own)
        case 0x03:
            c.bx = uint16_t((mouse_.left ? 1 : 0) | (mouse_.right ? 2 : 0));
            c.cx = uint16_t(mouse_.x * 2);
            c.dx = uint16_t(mouse_.y);
            break;
        case 0x04: mouse_.x = c.cx / 2; mouse_.y = c.dx; break;
        case 0x0C:
            mouseMask_ = c.cx;
            mouseHandlerSeg_ = c.es;
            mouseHandlerOff_ = c.dx;
            break;
        default: break;
    }
}

void Machine::setExtraStep(int primaryDir, int extraDir, StepSpeed speed) {
    if (extraDir != stepExtra_ || primaryDir != stepPrimary_) stepAccPrimary_ = stepAccExtra_ = 0;
    stepPrimary_ = primaryDir;
    stepExtra_ = extraDir;
    stepSpeed_ = speed;
}

void Machine::extraStep(Cpu& c) {
    // Entry of 0080:6331 (AL = signed distance, SI = character, direction at
    // DS:00D1[SI]). For Robin walking along stepPrimary_, split the step into
    // two single-axis steps through the original routine.
    if (inStepHook_) return;
    const uint16_t ch = c.si;
    if (ch != ds16(0x0004) || ch >= 40) return;
    askX_ = wantX();
    askY_ = wantY();
    restX_ = restY_ = 0;
    stepped_ = true;
    if (stepExtra_ < 0 || !playerWalks()) return;
    const uint16_t dirAt = uint16_t(0x00D1 + ch);
    const uint8_t dir = ds8(dirAt);
    if (dir != stepPrimary_) return;
    const int amount = int8_t(c.axl());
    // Combined directions are the screen's horizontal and vertical. World:
    // same ground speed as walking along an axis (each axis 1/sqrt2). Screen:
    // same on-screen speed (an axis step of n covers n*sqrt5 pixels; a
    // horizontal step moves 4 px per unit on both axes, a vertical one 2 px).
    const bool horizontal = (stepPrimary_ + stepExtra_ == 1) || (stepPrimary_ + stepExtra_ == 5);
    const double k = stepSpeed_ == StepSpeed::World ? 0.70710678 : (horizontal ? 0.55901699 : 1.11803399);
    stepAccPrimary_ += amount * k;
    stepAccExtra_ += amount * k;
    const int primary = int(stepAccPrimary_), extra = int(stepAccExtra_);
    stepAccPrimary_ -= primary;
    stepAccExtra_ -= extra;
    auto along = [&](int dir) { return dir == stepPrimary_ ? stepAccPrimary_ : dir == stepExtra_ ? stepAccExtra_ : 0; };
    restX_ = along(0) - along(3);
    restY_ = along(2) - along(1);

    const Cpu saved = c;
    if (extra != 0) {
        inStepHook_ = true;
        c.wr8(CODE_SEG, dirAt, uint8_t(stepExtra_));
        c.set_axl(uint8_t(int8_t(extra)));
        c.push(0xFFFF);
        f_6331(c);
        c.unwind = 0;
        c.wr8(CODE_SEG, dirAt, dir);
        inStepHook_ = false;
        // 0080:638F compares against the cached current cell (refreshed only
        // once per update by 5A17); keep it current for the second step.
        c.wr8(CODE_SEG, uint16_t(0x5923 + ch), uint8_t(ds16(uint16_t(0x0009 + 2 * ch)) >> 3));
        c.wr8(CODE_SEG, uint16_t(0x594B + ch), uint8_t(ds16(uint16_t(0x0059 + 2 * ch)) >> 3));
    }
    c = saved;
    c.set_axl(uint8_t(int8_t(primary)));  // the original routine continues with this
}

void Machine::hook(Cpu& c, uint16_t routine) {
    if (routine == 0x6331) { extraStep(c); return; }
    if (routine != 0x4CC5) return;
    ViewSnapshot& v = view_;
    const uint32_t buf = farPtr(0x2152), back = farPtr(0x215A), map = farPtr(0x2162);
    std::copy_n(mem_.begin() + buf, v.buffer.size(), v.buffer.begin());
    std::copy_n(mem_.begin() + back, v.backdrop.size(), v.backdrop.begin());
    std::copy_n(mem_.begin() + map, v.map.size(), v.map.begin());
    for (int i = 0; i < 60; ++i) v.attrs[size_t(i)] = ds8(uint16_t(0x223D + i));
    v.camX = ds16(0x2200);
    v.camY = ds16(0x2202);
    // The game flips the phase once an update (0080:267B), before it draws. An
    // update can have several views: to recentre, the camera moves a cell at a
    // time with one for each (0080:5BF0).
    const bool newUpdate = v.phase != ds8(0x2204);
    v.phase = ds8(0x2204);
    v.cubes = farPtr(0x2166);
    v.men = farPtr(0x216A);
    v.men2 = farPtr(0x216E);
    v.ideo = farPtr(0x2172);
    const int marker = ds16(0x801B);
    const int n = std::min<int>(ds16(0x0007), 40);
    v.marker = marker < n ? marker : -1;
    v.chars.resize(size_t(n));
    for (int i = 0; i < n; ++i) {
        ViewSnapshot::Ch& ch = v.chars[size_t(i)];
        ch.order = ViewSnapshot::Ch::UNLISTED;
        ch.wx = ds16(uint16_t(0x0009 + 2 * i));
        ch.wy = ds16(uint16_t(0x0059 + 2 * i));
        ch.height = ds8(uint16_t(0x00A9 + i));
        ch.inView = ds8(uint16_t(0x5973 + i)) != 0xFF;
        const uint8_t dir = ds8(uint16_t(0x00D1 + i));
        ch.mirrored = (dir & 2) != 0;
        const uint16_t base = ds16(uint16_t(0x0261 + 2 * i));
        const uint8_t parent = ds8(uint16_t(0x00F9 + i));
        ch.parent = parent < n ? parent : -1;
        ch.askX = ch.askY = ch.wantX = ch.wantY = 0;
        ch.restX = ch.restY = 0;
        ch.anchorFrame = ch.baseFrame = -1;
        ch.facingOffset = ds8(uint16_t(0x02D9 + i));
        if (base == 0xFFFF) { ch.frame = 0xFFFF; continue; }
        ch.baseFrame = base;
        ch.anchorFrame = uint16_t(base + ((dir & 1) ? ds8(uint16_t(0x02D9 + i)) : 0));
        int f = uint16_t(base + ds8(uint16_t(0x02B1 + i)) + ((dir & 1) ? ds8(uint16_t(0x02D9 + i)) : 0));
        const uint8_t fall = ds8(uint16_t(0x1A99 + i));
        // 0080:5DD5: a running counter shows smoke frames (ideograms 0x52+n) and
        // is decremented as the character is drawn, which happened already for
        // characters in view.
        if (fall != 0xFF) f = -(int(fall) + (ch.inView ? 1 : 0) + 0x52);
        ch.frame = int16_t(f);
    }
    if (const size_t robin = ds16(0x0004); robin < v.chars.size()) {
        ViewSnapshot::Ch& ch = v.chars[robin];
        if (newUpdate && !stepped_ && ch.frame == ch.anchorFrame) askX_ = askY_ = 0;  // his walk is over
        ch.restX = restX_;
        ch.restY = restY_;
        ch.askX = askX_;
        ch.askY = askY_;
        ch.wantX = wantX();
        ch.wantY = wantY();
    }
    if (newUpdate) stepped_ = false;
    // The draw list as 0080:5B23 left it: a byte per character in view, back to front.
    const int listed = std::min<int>(ds8(0x58FA), n);
    for (int k = 0; k < listed; ++k)
        if (const int who = ds8(uint16_t(0x58FB + k)); who < n) v.chars[size_t(who)].order = k;
    ++v.serial;
}

void Machine::loadOverlay(Cpu& c) {
    // AX=4B03: load file DS:DX at segment ES:[BX], offset 0.
    std::string name = readAsciiz(c.ds, c.dx);
    for (auto& ch : name) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    const uint16_t seg = c.rd16(c.es, c.bx);
    Bytes data;
    try { data = data_.read(name); } catch (const std::exception&) { c.cf = true; c.ax = 2; return; }
    std::copy(data.begin(), data.end(), mem_.begin() + (uint32_t(seg) << 4));
    if (name == "ADLIB.OVL") overlays_[seg] = {adlibovl_dispatch, adlibovl_has};
    else if (name == "ADLIB.BIN") overlays_[seg] = {adlibbin_dispatch, adlibbin_has};
    else std::fprintf(stderr, "[recomp] overlay %s has no recompiled code\n", name.c_str());
    if (kTrace) std::fprintf(stderr, "[overlay] %s at %04X (%zu bytes)\n", name.c_str(), seg, data.size());
}

void Machine::farCallHook(Cpu& c, uint16_t seg, uint16_t off) {
    if (auto it = overlays_.find(seg); it != overlays_.end() && it->second.has(off)) {
        const uint16_t savedCs = c.cs;
        const Cpu before = c;
        c.push(c.cs);
        c.push(0xFFFF);
        c.cs = seg;
        it->second.dispatch(c, off);  // ends in RETF
        c.unwind = 0;
        c.cs = savedCs;
        if (kTrace && (c.sp != before.sp || c.ss != before.ss || c.di != before.di || c.si != before.si ||
                       c.es != before.es || c.ds != before.ds || c.bp != before.bp))
            std::fprintf(stderr, "[farcall %04X:%04X ah=%02X] regs changed: sp %04X->%04X ss %04X->%04X di %04X->%04X si %04X->%04X es %04X->%04X ds %04X->%04X\n",
                         seg, off, before.axh(), before.sp, c.sp, before.ss, c.ss, before.di, c.di, before.si, c.si,
                         before.es, c.es, before.ds, c.ds);
        return;
    }
    // Chained old INT 8 handler (the caller did PUSHF first): behave like IRET.
    if ((uint32_t(seg) << 16 | off) == BIOS_IRET) { c.pop(); return; }
    // 0080:4559 is the built-in silent sound driver (a lone RETF).
    if (!(seg == CODE_SEG && off == 0x4559)) std::fprintf(stderr, "[recomp] far call to %04X:%04X ignored\n", seg, off);
}

void Machine::fault(Cpu& c, const char* what, uint16_t at) {
    std::fprintf(stderr, "[fault] es:di=%04X:%04X ds=%04X ss:sp=%04X:%04X lastLoop=%04X\n[fault] stream:", c.es, c.di,
                 c.ds, c.ss, c.sp, c.lastLoop);
    for (int k = -24; k < 8; k += 2) std::fprintf(stderr, "%s%04X", k == 0 ? " |" : " ", c.rd16(c.es, uint16_t(c.di + k)));
    std::fprintf(stderr, "\n[fault] scripts seg=%04X init=%04X event=%04X\n", c.rd16(CODE_SEG, 0x218E),
                 c.rd16(CODE_SEG, 0x2186), c.rd16(CODE_SEG, 0x218A));
    char msg[200];
    std::snprintf(msg, sizeof msg, "Recompiled code fault: %s at %04X (ax=%04X bx=%04X cx=%04X dx=%04X)", what, at,
                  c.ax, c.bx, c.cx, c.dx);
    throw std::runtime_error(msg);
}

}  // namespace rh::recomp
