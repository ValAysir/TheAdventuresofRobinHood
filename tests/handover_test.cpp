// A merry man who comes back with loot: Robin has the money the moment the man
// says so, and is not walked through the collecting of it, which a push of the
// stick used to cut short, leaving the man with the money for good.
#include <cstdio>
#include <string>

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

struct SimClock : recomp::Clock {
    uint64_t t = 1000000;
    uint64_t now() override { return t += 5; }
    uint64_t frequency() override { return 1000000; }
    void sleep(uint32_t) override { t += 1060; }
};

constexpr int ROBIN = 3;
// A character's attributes: what he does, the step of it, the band he is in, his
// money and what he is bringing back.
constexpr int ACTIVITY = 0, STEP = 1, BAND = 11, MONEY = 13, BRINGS = 25;
constexpr uint8_t COLLECTING = 52, CHOOSING = 255, SPOILS = 2;
uint16_t attr(int who, int a) { return uint16_t(0x0FD1 + 32 * who + a); }

void run(const DataDir& dir, int man, int robinHas, int manHas) {
    SimClock clock;
    recomp::MachineOptions options;
    options.sound = false;
    options.clock = &clock;
    const uint64_t start = clock.t;
    double scene = -1, staged = -1, said = -1, done = -1;
    bool collected = false;
    int clicks = 0;
    Machine machine(dir, "handover_test_saves", 'E', [&](Machine& m) {
        const double t = (clock.t - start) / 1e6;
        clock.t += 2000;
        auto click = [&](bool down) {
            m.mouse().x = 160;
            m.mouse().y = 100;
            m.mouse().left = down;
            m.mouseChanged(down, down, !down, false, false);
        };
        if (t > 300) m.requestQuit();
        if (scene < 0) {  // title and credits
            if (m.ds16(0x0004) == ROBIN && m.ds8(attr(ROBIN, ACTIVITY)) != 0 && m.viewSnapshot().serial > 0) {
                scene = t;
                if (m.mouse().left) click(false);
            } else if (int(t / 0.5) != clicks) {
                clicks = int(t / 0.5);
                click(clicks % 2 == 1);
            }
            return;
        }
        if (staged < 0) {
            if (m.ds8(attr(ROBIN, ACTIVITY)) != 1 && m.ds8(0x1AE9 + 17) >= 2 && t > scene + 8) {
                staged = t;
                m.setByte(attr(man, BAND), uint8_t(m.ds8(attr(man, BAND)) | 1));
                m.setByte(attr(man, MONEY), uint8_t(manHas));
                m.setByte(attr(man, BRINGS), SPOILS);
                m.setByte(attr(ROBIN, MONEY), uint8_t(robinHas));
                m.setByte(attr(man, ACTIVITY), CHOOSING);
                m.setByte(attr(man, STEP), 0);
            }
            return;
        }
        if (said < 0 && m.ds8(attr(man, BRINGS)) == 0) said = t;
        if (said >= 0 && done < 0 && m.ds8(attr(man, MONEY)) == 0) done = t;
        if (m.ds8(attr(ROBIN, ACTIVITY)) == COLLECTING) collected = true;
        if (said >= 0 && t > said + 20) {
            const int want = robinHas + manHas > 255 ? 255 : robinHas + manHas;
            const std::string who = "man " + std::to_string(man) + " with " + std::to_string(manHas) + ": ";
            check(done >= 0 && done - said < 0.5, who + "the money moves as he says it");
            check(m.ds8(attr(ROBIN, MONEY)) == want,
                  who + "Robin has " + std::to_string(want) + ", not " + std::to_string(m.ds8(attr(ROBIN, MONEY))));
            check(m.ds8(attr(man, MONEY)) == 0, who + "none is left with him");
            check(!collected, who + "Robin is not made to walk over and collect it");
            check(m.ds8(attr(man, ACTIVITY)) != 57, who + "he goes back to his own business");
            m.requestQuit();
        }
    }, options);
    machine.run();
    check(said >= 0, "man " + std::to_string(man) + " came back and said so");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: handover_test DATA_DIR"); return 2; }
    const DataDir dir(argv[1]);
    run(dir, 4, 40, 50);
    run(dir, 5, 40, 50);
    run(dir, 4, 40, 250);  // a purse holds 255
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
