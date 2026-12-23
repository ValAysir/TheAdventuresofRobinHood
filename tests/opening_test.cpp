// Plays the opening scene of the real game on a simulated clock: with drawing
// and sleeping so slow that the scripts hardly get a turn, and with an arrow
// held while the scene walks Robin. He must come out of it able to walk.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "controller.h"
#include "recomp/machine.h"

using namespace rh;
using recomp::Machine;

namespace {

int fails = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what.c_str());
    ++fails;
}

// A clock in microseconds. Every look at it takes a little time, a sleep takes
// as long as the plan says: never less than asked for, now and then far more.
struct SimClock : recomp::Clock {
    uint64_t t = 1000000;
    uint64_t sleeps = 0;
    int longSleeps = 0;  // per cent
    int lookUs = 5, sleepUs = 1060, longSleepUs = 6000;
    uint32_t seed = 1;
    uint64_t now() override { return t += uint64_t(lookUs); }
    uint64_t frequency() override { return 1000000; }
    void sleep(uint32_t) override {
        ++sleeps;
        seed = seed * 1103515245u + 12345u;
        t += uint64_t(int((seed >> 16) % 100) < longSleeps ? longSleepUs : sleepUs);
    }
};

struct Plan {
    std::string name;
    int frameUs = 2000;       // what drawing a frame takes
    int longSleeps = 0;       // how many sleeps in a hundred overshoot
    int sleepUs = 1060;
    int workUs = 5;           // what 64 loop turns of the game take
    uint32_t seed = 1;
    double holdFrom = -1;     // hold Left for 1.6 s from here on, in seconds of the scene
    bool restless = false;    // one script wakes itself for ever
    std::string save;         // resume this one instead of a new game
    std::string saveWalking;  // write a save there while he walks
};

constexpr uint16_t ROBIN = 3;
constexpr uint16_t STATE = 0x0FD1 + 32 * ROBIN;  // what he's doing: 1 the scene, 28 walking by the arrows
constexpr uint16_t ARROW = 0x1AE9 + 17;          // the arrow icon's state, 2 = shown

class Run {
public:
    Run(const DataDir& dir, const Plan& p) : plan_(p) {
        clock_.longSleeps = p.longSleeps;
        clock_.sleepUs = p.sleepUs;
        clock_.lookUs = p.workUs;
        clock_.seed = p.seed;
        recomp::MachineOptions options;
        options.sound = false;
        options.clock = &clock_;
        options.statusFile = p.save;
        machine_ = std::make_unique<Machine>(dir, "opening_test_saves", 'E', [this](Machine& m) { frontend(m); }, options);
        machine_->setSafePoint([this](Machine& m) {
            if (plan_.restless && sceneAt_ >= 0) m.setByte(0x0329, 1);
        });
        start_ = clock_.t;
    }

    void play() {
        machine_->run();
        const double took = (clock_.t - start_) / 1e6;
        std::printf("%-28s %s: %.0f s of play, scene over at %.0f s, %.2f updates a second\n", plan_.name.c_str(),
                    walked_ ? "walks" : "STUCK", took, freeAt_, rate_);
        check(walked_, plan_.name + ": Robin can walk after the scene");
        // The sound driver's tick never waits, whatever becomes of the updates.
        const double ticks = double(machine_->timerTicks() - ticksBefore_) / (took - countFrom_);
        check(std::abs(ticks - 50) < 0.5, plan_.name + ": 50 timer ticks a second, not " + std::to_string(ticks));
    }

    double updateRate() const { return rate_; }
    double sleepsPerUpdate() const { return sleepsPerUpdate_; }
    int slid() const { return slid_; }  // how far he went on by himself after loading

private:
    double seconds() const { return double(clock_.t - start_) / 1e6; }
    static int x(const Machine& m) { return m.ds16(0x0009 + 2 * ROBIN); }
    static int y(const Machine& m) { return m.ds16(0x0059 + 2 * ROBIN); }

    void click(Machine& m, bool down) {
        m.mouse().x = 160;
        m.mouse().y = 100;
        m.mouse().left = down;
        m.mouseChanged(down, down, !down, false, false);
    }

    void frontend(Machine& m) {
        const double t = seconds();
        const float dt = float(t - lastT_);
        lastT_ = t;
        ++frames_;
        const uint8_t phase = m.ds8(0x2204);
        if (phase != phase_) {
            phase_ = phase;
            ++updates_;
        }
        if (sceneAt_ < 0) {  // title and credits
            if (m.ds16(0x0004) == ROBIN && m.ds8(STATE) != 0 && m.viewSnapshot().serial > 0) {
                sceneAt_ = t;
                countFrom_ = t;
                ticksBefore_ = m.timerTicks();
                updates_ = 0;
                sleepsBefore_ = clock_.sleeps;
                if (m.mouse().left) click(m, false);
                if (!plan_.save.empty()) {
                    scheme_.releaseWalk(m);
                    loadedX_ = x(m);
                    loadedY_ = y(m);
                }
            } else if (int(t / 0.5) != clicks_) {
                clicks_ = int(t / 0.5);
                click(m, clicks_ % 2 == 1);
            }
            clock_.t += 2000;
            return;
        }
        PadState pad;
        pad.connected = true;
        const double scene = t - sceneAt_;
        if (plan_.holdFrom >= 0 && scene >= plan_.holdFrom && scene < plan_.holdFrom + 1.6) pad.keyX = -1;
        // Free once the scene is over and the arrows are there.
        if (freeAt_ < 0 && m.ds8(STATE) != 1 && m.ds8(ARROW) >= 2 && (plan_.save.empty() || scene > 3)) {
            freeAt_ = t;
            rate_ = updates_ / (t - countFrom_);
            sleepsPerUpdate_ = double(clock_.sleeps - sleepsBefore_) / updates_;
            if (!plan_.save.empty()) slid_ = std::abs(x(m) - loadedX_) + std::abs(y(m) - loadedY_);
        }
        if (freeAt_ >= 0) {  // to the right, then to the left: he moves whatever is in his way
            const double w = t - freeAt_ - 6;  // his farewell is over by then
            if (w >= 0 && w < 0.1) walkX_ = x(m);
            if (w >= 0 && w < 3) pad.keyX = 1;
            if (w >= 3.5 && w < 6.5) pad.keyX = -1;
            if (std::abs(x(m) - walkX_) >= 8 && m.ds8(STATE) == 28) walked_ = true;
            if (walked_ && !plan_.saveWalking.empty()) {
                const std::vector<uint8_t> block = m.statusBlock();
                std::ofstream(plan_.saveWalking, std::ios::binary)
                    .write(reinterpret_cast<const char*>(block.data()), std::streamsize(block.size()));
            }
            if (walked_ || w > 7) m.requestQuit();
        }
        if (t > 400 || (t > 140 && plan_.workUs < 50)) m.requestQuit();
        scheme_.update(m, pad, dt);
        clock_.t += uint64_t(plan_.frameUs);
    }

    Plan plan_;
    SimClock clock_;
    std::unique_ptr<Machine> machine_;
    ControllerScheme scheme_;
    uint64_t start_ = 0, sleepsBefore_ = 0;
    uint32_t ticksBefore_ = 0;
    double lastT_ = 0, sceneAt_ = -1, freeAt_ = -1, countFrom_ = 0, rate_ = 0, sleepsPerUpdate_ = 0;
    int clicks_ = 0, frames_ = 0, updates_ = 0, walkX_ = 0, loadedX_ = 0, loadedY_ = 0, slid_ = 0;
    uint8_t phase_ = 0;
    bool walked_ = false;
};

// The controller's choice of target: the nearest, also with somebody absurdly far away.
void nearest(const DataDir& dir) {
    SimClock clock;
    recomp::MachineOptions options;
    options.sound = false;
    options.clock = &clock;
    Machine m(dir, "opening_test_saves", 'E', [](Machine&) {}, options);
    auto word = [&](int at, int value) {
        m.setByte(uint16_t(at), uint8_t(value));
        m.setByte(uint16_t(at + 1), uint8_t(value >> 8));
    };
    word(0x0007, 3);
    word(0x0004, 0);
    m.setByte(0x6708, 0);  // not on the map
    const int places[3] = {0, 60000, 100};
    for (int who = 0; who < 3; ++who) {
        word(0x0009 + 2 * who, places[who]);
        word(0x0059 + 2 * who, places[who]);
        word(0x0261 + 2 * who, 1);
        m.setByte(uint16_t(0x5973 + who), 1);
        m.setByte(uint16_t(0x59C3 + who), uint8_t(10 * who));
    }
    ControllerScheme scheme;
    scheme.update(m, PadState(), 0.01f);
    check(scheme.target() == 2, "the nearest target, not " + std::to_string(scheme.target()));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: opening_test DATA_DIR"); return 2; }
    const DataDir dir(argv[1]);
    nearest(dir);
    const double RATE = 50.0 / 11;  // updates a second

    auto make = [](const char* name) { Plan p; p.name = name; return p; };
    {
        Plan p = make("steady");
        std::filesystem::remove("opening_test_walking.sav");  // an old one would hide that none was written
        p.saveWalking = "opening_test_walking.sav";
        Run run(dir, p);
        run.play();
        check(std::abs(run.updateRate() - RATE) < 0.03, "steady: 50/11 updates a second");
        // About 1 ms each: asleep nearly all the time, also with a tick or a frame in between.
        check(run.sleepsPerUpdate() > 100, "steady: the machine sleeps when the scripts are done");
    }
    for (uint32_t seed : {777u, 1554u, 2331u}) {
        Plan p = make("starved");
        p.name += " " + std::to_string(seed);
        p.frameUs = 55000;
        p.longSleeps = 60;
        p.seed = seed;
        Run(dir, p).play();
    }
    {
        Plan p = make("starved, coarse sleeps");
        p.frameUs = 55000;
        p.sleepUs = 15600;
        Run(dir, p).play();
    }
    {
        Plan p = make("very slow machine");  // the world has to wait for the scripts
        p.frameUs = 55000;
        p.workUs = 100;
        Run run(dir, p);
        run.play();
        check(run.updateRate() < 0.9 * RATE, "very slow machine: the world waits");
        check(run.updateRate() > 0.3 * RATE, "very slow machine: but not for long");
    }
    for (double from : {7.45, 7.7, 7.75, 7.8}) {
        Plan p = make("Left held");
        p.name += " from " + std::to_string(from).substr(0, 4) + " s";
        p.holdFrom = from;
        Run(dir, p).play();
    }
    {
        Plan p = make("a script never rests");
        p.restless = true;
        Run run(dir, p);
        run.play();
        check(std::abs(run.updateRate() - RATE) < 0.03, "a script never rests: the world goes on as before");
        check(run.sleepsPerUpdate() > 100, "a script never rests: the machine still sleeps");
    }
    {
        Plan p = make("saved while walking");
        p.save = "opening_test_walking.sav";
        Run run(dir, p);
        run.play();
        check(run.slid() <= 8, "saved while walking: he stops after loading, went " + std::to_string(run.slid()));
    }
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
