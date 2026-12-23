// Saves that wait for the game's safe point (src/pendingsaves.h): when a key is pressed
// for them and how long quitting waits, made up; then in the real game, from the status
// screen, the map and play. Usage: pendingsaves_test DATA_DIR
#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "assets.h"
#include "gamepointer.h"
#include "pendingsaves.h"
#include "recomp/machine.h"
#include "saves.h"
#include "uistatus.h"

using namespace rh;
using recomp::Machine;

namespace {

int fails = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what.c_str());
    ++fails;
}

void rules() {
    using Slots = std::vector<int>;
    const auto quiet = [](PendingSaves::Step s) { return !s.press && !s.end; };
    PendingSaves p;
    check(quiet(p.frame(false, false, true, 0)) && quiet(p.frame(false, true, true, 0)),
          "nothing asked for, nothing done");
    check(p.frame(true, true, true, 0).end, "nothing to wait for: quit at once");
    p.ask(QUICK);
    for (int k = 0; k < 100; ++k) check(quiet(p.frame(false, k > 50, true, k)), "a quick save leaves no screen");
    p.ask(SLOT1, true);
    p.ask(QUICK);
    check(p.leaving() && p.any(), "chosen on the status screen: it is left");
    int presses = 0;
    for (int k = 0; k < 61; ++k) {
        const PendingSaves::Step s = p.frame(false, true, true, 0);
        check(!s.end && s.press == (k % 30 == 0), "a key at once, and again every half second");
        presses += s.press;
    }
    check(presses == 3 && quiet(p.frame(false, false, true, 0)), "none once the screen is gone");
    check(p.take() == Slots{QUICK, SLOT1} && !p.any() && !p.leaving() && p.take().empty(), "each slot once, in order");
    check(quiet(p.frame(false, true, true, 0)), "the next status screen stays");
    // Quitting: a key if play doesn't get there by itself, and an end to it.
    p.ask(AUTO);
    check(quiet(p.frame(true, false, true, 10)), "quitting waits");
    int first = 0;
    for (int k = 1; k < 100 && !first; ++k) first = p.frame(true, false, true, 10.1).press ? k : 0;
    check(first == 30, "in play no key at first");
    check(!p.frame(true, false, true, 11.9).end && p.frame(true, false, true, 12).end, "for two seconds and no longer");
    check(p.take() == Slots{AUTO}, "what was not saved can be told");
    p.ask(AUTO);
    check(!p.frame(false, false, true, 50).end && !p.frame(true, false, true, 60).end, "the two seconds begin anew");
    check(p.frame(true, false, false, 60).end, "no game yet: no wait");
}

struct SimClock : recomp::Clock {
    uint64_t t = 1000000;
    uint64_t now() override { return t += 5; }
    uint64_t frequency() override { return 1000000; }
    void sleep(uint32_t) override { t += 1060; }
};

// As original.cpp does it, with P or the crystal ball's B for the screen to leave.
enum class Case { SaveHere, QuitThere, QuitOnMap, QuitInPlay };
void inGame(const char* data, Case which) {
    const std::string name = which == Case::SaveHere ? "save here" : which == Case::QuitThere ? "save and quit"
                             : which == Case::QuitOnMap ? "quit on the map" : "quit in play";
    const DataDir dir(data);
    const Picture pause = loadPicture(dir, "PAUSE.GFX");
    SimClock clock;
    recomp::MachineOptions options;
    options.sound = false;
    options.clock = &clock;
    PendingSaves pending;
    std::vector<uint8_t> last, saved;  // the blocks at the last safe point of play, and as saved
    std::vector<std::pair<int, uint8_t>> ups;
    int frame = 0, freeAt = -1, upAt = -1, askedAt = -1, savedAt = -1;
    uint64_t endingAt = 0, savedTime = 0;
    bool seenAfter = false;
    auto frontend = [&](Machine& m) {
        ++frame;
        auto& mouse = m.mouse();
        for (const auto& [at, code] : ups)
            if (at == frame) m.keyEvent(code, false);
        auto key = [&](uint8_t code) {
            m.keyEvent(code, true);
            ups.push_back({frame + 4, code});
        };
        const uint8_t* const ds = m.memory() + Machine::CODE_SEG * 16;
        if (freeAt < 0) {  // through the title and the opening scene
            const bool down = frame % 60 < 8;
            const bool pressed = down && !mouse.left, released = !down && mouse.left;
            mouse.x = 160, mouse.y = 100, mouse.left = down;
            m.mouseChanged(true, pressed, released, false, false);
            if (frame % 60 == 30 && m.viewSnapshot().serial > 0) key(1);
            if (ds[0x1AE9 + 17] == 2 && frame > 600 && !down) {
                freeAt = frame;
                m.setByte(0x1AE9 + 13, 2);  // the crystal ball
            }
        }
        const bool picture = ds[0x2209] == 1 || ds[0x6708] == 1;
        if (freeAt >= 0 && askedAt < 0 && upAt < 0) {
            if (picture || which == Case::QuitInPlay) upAt = frame;
            else if (frame % 40 == 0) key(which == Case::QuitOnMap ? 0x30 : 0x19);
        }
        const Bytes screen(m.vram(), m.vram() + 64000);
        const StatusButton& b = STATUS_BUTTONS[0];
        int same = 0;
        for (int y = b.y0; y < b.y1; ++y)
            for (int x = b.x0; x < b.x1; ++x) same += screen[size_t(y * 320 + x)] == pause.pixels[size_t(y * 320 + x)];
        const bool statusUp = same * 10 >= (b.x1 - b.x0) * (b.y1 - b.y0) * 9;
        if (upAt >= 0 && frame == upAt + (which == Case::QuitOnMap ? 3 : 200)) {  // before B is let go: that closes it
            check(statusUp == (which == Case::SaveHere || which == Case::QuitThere), name + ": the status screen");
            check(picture == (which != Case::QuitInPlay), name + ": what is up");
            pending.ask(SLOT1, statusUp);
            askedAt = frame;
            endingAt = clock.t;
        }
        const bool ending = askedAt >= 0 && savedAt < 0 && which != Case::SaveHere;
        if (ending) m.setTurbo(true);
        const PendingSaves::Step step = pending.frame(ending, statusUp, true, double(clock.t - endingAt) / 1e6);
        if (step.press) key(1);
        if (step.end) m.requestQuit();
        if (savedAt >= 0 && frame > savedAt + 120) {
            seenAfter = !picture && !statusUp;
            m.requestQuit();
        }
        if (frame > 20000) m.requestQuit();
    };
    Machine machine(dir, "pendingsaves_test_saves", 'E', frontend, options);
    machine.setSafePoint([&](Machine& m) {
        if (askedAt < 0) {
            if (m.memory()[Machine::CODE_SEG * 16 + 0x6707] == 0) last = m.statusBlock();
            return;
        }
        if (!pending.any()) return;
        check(pending.take() == std::vector<int>{SLOT1}, name + ": the slot");
        saved = m.statusBlock();
        savedAt = frame;
        savedTime = clock.t;
        const uint8_t* const ds = m.memory() + Machine::CODE_SEG * 16;
        check(ds[0x2209] == 0, name + ": no picture is up");  // the game goes on behind the map
        if (which != Case::SaveHere) m.requestQuit();
    });
    machine.run();
    check(savedAt >= 0, name + ": saved");
    if (savedAt < 0) return;
    int differ = 0;
    for (size_t k = 0; k < saved.size() && k < last.size(); ++k) differ += saved[k] != last[k];
    std::printf("%s: saved after %d frames, %.2f s; %d bytes differ from play before\n", name.c_str(),
                savedAt - askedAt, double(savedTime - endingAt) / 1e6, differ);
    check(saved.size() == STATUS_SIZE && differ < 400, name + ": the game as it was");
    check(savedTime - endingAt < 1500000, name + ": promptly");
    if (which == Case::SaveHere) check(seenAfter, name + ": and back in play");
}

}  // namespace

int main(int argc, char** argv) {
    rules();
    if (argc > 1)
        for (const Case c : {Case::SaveHere, Case::QuitThere, Case::QuitOnMap, Case::QuitInPlay}) inGame(argv[1], c);
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
