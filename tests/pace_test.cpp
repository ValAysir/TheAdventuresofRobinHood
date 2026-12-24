// Running in the real game: the heart pressed while Robin walks by the arrows takes effect at his next step, and
// so does its end, however he is walked; he doesn't stop for it, and nobody else is touched. Then arrows, icons and
// targets in quick succession: he stops when all is let go, and an icon waiting for its target gets it. And the pad's
// target, clicked while he, Robin or the view moves.
// Usage: pace_test DATA_DIR [FIRST_SEED SEEDS [x]]: with seeds only the random part, a line for each; x: without
// the heart. pace_test DATA_DIR targets: only the pad's targets, more of them, and how many were hit.
// pace_test DATA_DIR waits: only what waits for a key, let go at every frame. between, holds: only those.
// PACE_SEEDS=N in the environment: N random seeds in the whole test instead of 40.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "controller.h"
#include "glide.h"
#include "recomp/machine.h"
#include "recomp_funcs.h"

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

constexpr int ROBIN = 3, X = 0x0009 + 2 * ROBIN, Y = 0x0059 + 2 * ROBIN, FACING = 0x00D1 + ROBIN;
constexpr int STATE = 0x0FD1 + 32 * ROBIN, HEALTH = STATE + 14;
constexpr int LEFT = 0x0FD1 + 32 + 15;  // how much longer he may run
constexpr int MOTION = 0x2039 + ROBIN, PICTURE = 0x02B1 + ROBIN, ICONS = 0x1AE9, HEART = 3, LIPS = 4;
constexpr int SOMEBODY = 12;  // to click on
constexpr int WALK = 87, RUN = 88, WALKING = 28, IDLE = 38;

// The game after an update, once the scripts have had a turn.
struct Update { int x, y, state, motion, picture, left, health, facing, armed, last, lit, used, aim, other, camX,
        camY, seen, lights, held; };
// lit: the state of the icon pressed last. used: a bit for each icon that recovers. aim: whom the pad has marked.
// other: whom Robin has to do with. seen: SOMEBODY is in the view.
// lights: a bit for each icon that is lit. held: frames since the arrows held last changed, 0 if none is (Hands).

struct Case {
    std::string name;
    int updates = 0;
    // Before the scheme sees the pad; `first`: the first frame since that update.
    std::function<void(Machine&, PadState&, int update, bool first)> play;
    std::function<void(const std::vector<Update>&)> judge;  // [1] is the first update
    int fromX = 0, fromY = 0;  // cells from the middle of the open ground
    bool even = false;         // from update 8 to 26 what is drawn moves on in every frame
    bool told = false;         // each update printed, whatever the judge says
    std::function<void(Machine&)> rule{};  // at the main loop's safe point, where rules are run
    bool portScreen = false;   // while a picture is up the port's own interface has the pad (the status screen)
};

void word(Machine& m, int at, int value) {
    m.setByte(uint16_t(at), uint8_t(value));
    m.setByte(uint16_t(at + 1), uint8_t(value >> 8));
}

int iconsAt(const Machine& m, int state) {  // a bit for each
    int icons = 0;
    for (int icon = 0; icon < 18; ++icon) icons |= (m.ds8(uint16_t(ICONS + icon)) == state) << icon;
    return icons;
}

int holding = 0;

void mouseOn(Machine& m, int icon, bool down) {
    m.mouse().x = m.ds16(uint16_t(0x276A + 2 * icon)) + 3;
    m.mouse().y = m.ds16(uint16_t(0x2792 + 2 * icon)) + 7;
    m.mouse().left = down;
    m.mouseChanged(true, down, !down, false, false);
}

void tell(const std::vector<Update>& seen) {
    for (size_t k = 1; k < seen.size(); ++k) {
        const Update& u = seen[k];
        std::printf("  %zu: at %d,%d facing %d state %d motion %d picture %d left %d health %d armed %d last %d lit %d "
                    "used %x aim %d seen %d view %d,%d\n", k, u.x, u.y, u.facing, u.state, u.motion, u.picture,
                    u.left, u.health, u.armed, u.last,
                    u.lit, u.used, u.aim, u.seen, u.camX, u.camY);
    }
}

// The pad's press on somebody, at 0,0 in the game's click slot, as it goes through this case, looked at in every
// frame: one put there and read within a frame goes unnoticed.
struct Reading {
    bool waits = false;   // in the slot at this frame
    int since = 0;        // the update it was put there
    int reads = 0;        // times the game has read one: not while a picture or the map is up, which throw it away
    bool seen = false;    // he was in the view at the last one
    bool thrown = false;  // one was thrown away by those
    bool late = false;    // one waited for more than an update, since a key was read first
    bool early = false;   // the rules had a hit while it was still unread, or behind a picture
    int event = 0, map = 0;  // at the last frame; frames with the map up
    int heart = 0, lost = 0;  // its icon at the last frame; times it was lit and went dark without having worked
} reading;

void watch(const Machine& m, int update) {
    Reading& r = reading;
    const bool waits = m.ds8(0x219A) == 1 && m.ds16(0x219B) == 0 && m.ds16(0x219D) == 0;
    const bool other = m.ds8(0x2209) == 1 || m.ds8(0x6708) == 1;
    if (waits && !r.waits) r.since = update;
    if (waits && update > r.since) r.late = true;
    if (r.waits && !waits && !other) {
        ++r.reads;
        r.seen = m.ds8(0x5973 + SOMEBODY) != 0xFF && m.ds16(0x0261 + 2 * SOMEBODY) != 0xFFFF;
    }
    // Read just before the picture came, all since the last frame: then the lips have worked already.
    r.thrown |= r.waits && !waits && other && m.ds8(ICONS + LIPS) != 1;
    const int event = m.ds8(0x6707);
    if ((waits || other) && event == 3 && r.event != 3) r.early = true;
    if (waits && r.waits && update == r.since + 1 && m.ds8(STATE) == 22) r.early = true;
    r.event = event;
    const int heart = m.ds8(ICONS + HEART);
    r.lost += r.heart == 3 && heart == 2;
    r.heart = heart;
    r.waits = waits;
    r.map += m.ds8(0x6708) == 1;
}

class Game {
public:
    Game(const char* data, std::vector<Case> cases) : cases_(std::move(cases)) {
        recomp::MachineOptions options;
        options.sound = false;
        options.clock = &clock_;
        machine_ = std::make_unique<Machine>(DataDir(data), "pace_test_saves", 'E', [this](Machine& m) { frontend(m); },
                                             options);
        machine_->setSafePoint([this](Machine& m) { safePoint(m); });
    }
    void play() {
        machine_->run();
        check(at_ == cases_.size(), "all were played");
    }

private:
    void frontend(Machine& m) {
        clock_.t += 2000;
        if (++frames_ > 60000 + 1000 * int(cases_.size())) m.requestQuit();
        auto& mouse = m.mouse();
        if (!free_) {  // through the title and the opening scene
            const bool down = frames_ % 60 < 8, pressed = down && !mouse.left, released = !down && mouse.left;
            mouse.x = 160, mouse.y = 100, mouse.left = down;
            m.mouseChanged(true, pressed, released, false, false);
            const bool escape = m.viewSnapshot().serial > 4;
            if (frames_ % 60 == 30 && escape) m.keyEvent(1, true);
            if (frames_ % 60 == 34 && escape) m.keyEvent(1, false);
            if (m.ds8(ICONS + 17) == 2 && m.ds8(STATE) == IDLE && !down && ++rest_ > 200) free_ = true;
            return;
        }
        if (start_.empty() || at_ >= cases_.size()) return;
        watch(m, int(seen_.size()));
        PadState pad;
        pad.connected = true;
        cases_[at_].play(m, pad, int(seen_.size()) - 1, first_);
        first_ = false;
        const float dt = float(clock_.t - last_) / 1e6f;
        last_ = clock_.t;
        if (at_ < cases_.size() && cases_[at_].portScreen && m.ds8(0x2209) == 1) scheme_.absorb(pad);
        else scheme_.update(m, pad, dt);
        drawn(m, dt);
    }

    void drawn(Machine& m, float dt) {
        const CharPose& p = glide_.update(m.viewSnapshot(), dt)[ROBIN];
        const double x = p.x + p.restX, y = p.y + p.restY, step = std::hypot(x - drawnX_, y - drawnY_) / dt;
        drawnX_ = x, drawnY_ = y;
        const int update = int(seen_.size()) - 1;
        if (!cases_[at_].even || update < 8 || update > 26) return;
        // A step may arrive a little after the one before was drawn to its end, but within the frame.
        check(step > 0 && step < 1.2 * 4 / 0.22,
              cases_[at_].name + ": drawn evenly, not " + std::to_string(step) + " at update " +
                  std::to_string(update));
        const auto& robin = m.viewSnapshot().chars[ROBIN];
        check(robin.frame != robin.anchorFrame, cases_[at_].name + ": no standing picture");
    }

    void safePoint(Machine& m) {
        if (!free_ || at_ >= cases_.size()) return;
        if (start_.empty()) {
            if (m.ds8(0x6707) != 0 || !m.clickQueueEmpty()) return;
            placeInTheOpen(m);
            start_.assign(m.memory(), m.memory() + 0x110000);
            begin(m);
        }
        if (cases_[at_].rule) cases_[at_].rule(m);
        const int phase = m.ds8(0x2204);
        if (phase == phase_) return;
        phase_ = phase;
        first_ = true;
        seen_.push_back({m.ds16(X), m.ds16(Y), m.ds8(STATE), m.ds8(MOTION), m.ds8(PICTURE), m.ds8(LEFT), m.ds8(HEALTH),
                         m.ds8(FACING), m.ds8(0x27CE), m.ds8(0x27E4),
                         m.ds8(uint16_t(ICONS + std::min<int>(m.ds8(0x27E4), 19))), iconsAt(m, 1), scheme_.target(),
                         m.ds8(STATE + 6), m.ds16(0x2200), m.ds16(0x2202),
                         m.ds8(0x5973 + SOMEBODY) != 0xFF, iconsAt(m, 3), holding});
        if (int(seen_.size()) <= cases_[at_].updates) return;
        const int before = fails;
        cases_[at_].judge(seen_);
        if (fails > before || cases_[at_].told) tell(seen_);
        if (++at_ == cases_.size()) return m.requestQuit();
        begin(m);
    }

    // The next case, from the same moment of the game.
    void begin(Machine& m) {
        std::copy(start_.begin(), start_.end(), m.memory());
        place(m, m.ds16(X) / 8 + cases_[at_].fromX, m.ds16(Y) / 8 + cases_[at_].fromY);
        scheme_ = ControllerScheme();
        m.setExtraStep(-1, -1);
        m.mouse().left = false;
        glide_.reset();
        seen_.assign(1, {});
        reading = {};
        holding = 0;
        phase_ = -1;
        first_ = true;
        last_ = clock_.t;
    }

    static void place(Machine& m, int x, int y) {
        word(m, X, x * 8 + 4);
        word(m, Y, y * 8 + 4);
        m.setByte(0x5923 + ROBIN, uint8_t(x));
        m.setByte(0x594B + ROBIN, uint8_t(y));
    }

    // The middle of the largest square nothing blocks, or his way would depend on it.
    static void placeInTheOpen(Machine& m) {
        const uint8_t* const map = m.memory() + m.ds16(0x2164) * 16 + m.ds16(0x2162);
        int ways = 0;
        for (int d = 0; d < 4; ++d) ways |= m.ds8(uint16_t(0x6454 + d)) | m.ds8(uint16_t(0x6458 + d));
        auto open = [&](int x, int y) {
            const uint8_t* const cell = map + (y * 64 + x) * 4;
            return (cell[3] & ways) == ways && !(cell[3] & 0x40) && cell[1] == 0xFF &&
                   (m.ds8(uint16_t(0x223D + cell[0])) & (7 ^ (m.ds8(0x0301 + ROBIN) & 7))) == 0;
        };
        int size = 0, atX = 0, atY = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                int n = 0;
                for (bool ok = true; ok;) {
                    ok = x + n < 64 && y + n < 64;
                    for (int k = 0; ok && k <= n; ++k) ok = open(x + n, y + k) && open(x + k, y + n);
                    n += ok;
                }
                if (n > size) size = n, atX = x, atY = y;
            }
        check(size >= 12, "open ground");
        const int x = atX + size / 2, y = atY + size / 2;
        place(m, x, y);
        word(m, 0x2200, x - 4);
        word(m, 0x2202, y - 4);
    }

    SimClock clock_;
    std::vector<Case> cases_;
    std::unique_ptr<Machine> machine_;
    ControllerScheme scheme_;
    Glide glide_;
    std::vector<uint8_t> start_;  // the memory every case begins with
    std::vector<Update> seen_;
    size_t at_ = 0;
    int frames_ = 0, rest_ = 0, phase_ = -1;
    bool free_ = false, first_ = false;
    uint64_t last_ = 0;
    double drawnX_ = 0, drawnY_ = 0;
};

struct Way { const char* name; int keyX, keyY, x, y; };  // on the screen and on the map
constexpr Way WAYS[8] = {{"right", 1, 0, 1, -1},      {"up-right", 1, -1, 0, -1}, {"up", 0, -1, -1, -1},
                         {"up-left", -1, -1, -1, 0},  {"left", -1, 0, -1, 1},     {"down-left", -1, 1, 0, 1},
                         {"down", 0, 1, 1, 1},        {"down-right", 1, 1, 1, 0}};
constexpr struct { int icon, key; Way way; } ARROWS[4] = {
    {14, 0x1E, WAYS[3]}, {15, 0x1F, WAYS[1]}, {16, 0x2C, WAYS[5]}, {17, 0x2D, WAYS[7]}};

// Walks from update 5 at the latest, the heart is pressed at 10, time is up at 18, let go at 27.
constexpr int SET_OFF = 2, PRESS = 10, OVER = 18, LET_GO = 27, LENGTH = 34;

std::function<void(const std::vector<Update>&)> pacesOf(const std::string& name, const Way& way) {
    return [=](const std::vector<Update>& u) {
        auto gone = [&](size_t k, int axis) {  // along his way
            return axis ? (u[k].y - u[k - 1].y) * way.y : (u[k].x - u[k - 1].x) * way.x;
        };
        const double part = way.x && way.y ? 0.70710678 : 1;
        size_t run = 0, walk = 0;
        for (size_t k = 5; k <= size_t(LET_GO); ++k) {
            const std::string what = name + ", update " + std::to_string(k) + ": ";
            if (!run && u[k].motion == RUN) run = k;
            if (run && !walk && u[k].motion == WALK) walk = k;
            check(u[k].state == WALKING, what + "he walks by the arrows");
            // His pictures: 1 2 and 3 4, with the hood 17 18 and 25 26. The motion may be newer than the step.
            const int picture = u[k].picture;
            const bool running = picture == 3 || picture == 4 || picture == 25 || picture == 26;
            check(running || picture == 1 || picture == 2 || picture == 17 || picture == 18, what + "the picture");
            check(running == (u[k].motion == RUN) || running == (u[k - 1].motion == RUN), what + "the pace");
            const double wanted = (running ? 4 : 2) * part;
            for (int axis = 0; axis < 2; ++axis)
                check((axis ? way.y : way.x) ? std::abs(gone(k, axis) - wanted) < 1
                                             : u[k].x * !axis + u[k].y * axis == u[4].x * !axis + u[4].y * axis,
                      what + "the way a step takes him");
            if (k > 5) check((picture + u[k - 1].picture) % 2 == 1, what + "one leg after the other");
            check(u[k].facing == u[k - 1].facing, what + "no turn");
        }
        // The game reads one click or key an update: one for the press, and the next step is a run.
        check(run > size_t(PRESS) && run <= size_t(PRESS) + 2, name + ": runs at once");
        check(u[run].left == 1 + u[1].health / 50, name + ": as soon as the heart has worked");
        check(walk > run && walk == size_t(OVER) + 1, name + ": walks as soon as time is up");
        check(u[LET_GO].health == u[1].health - 40, name + ": it costs what it costs");
        check(u[LENGTH].state == IDLE && u[LENGTH].x == u[LENGTH - 2].x && u[LENGTH].y == u[LENGTH - 2].y,
              name + ": he stops when let go");
    };
}

std::vector<Case> cases() {
    std::vector<Case> all;
    enum Heart { ByPad, ByKey, ByMouse };
    auto common = [](Machine& m, PadState& pad, int update, bool first, Heart heart) {
        if (heart == ByPad) pad.b = update == PRESS;
        if (heart == ByKey && first && update == PRESS) m.keyEvent(0x23, true);
        if (heart == ByKey && first && update == PRESS + 1) m.keyEvent(0x23, false);
        if (heart == ByMouse && first && update == PRESS) mouseOn(m, HEART, true);
        if (heart == ByMouse && first && update == PRESS + 2) mouseOn(m, HEART, false);
        if (first && update == OVER) m.setByte(LEFT, 0);
    };
    auto walking = [](int update) { return update >= SET_OFF && update < LET_GO; };
    for (const Way& way : WAYS) {
        const std::string name = std::string("stick ") + way.name;
        all.push_back({name, LENGTH,
                       [=](Machine& m, PadState& pad, int update, bool first) {
                           if (walking(update)) pad.lx = float(way.keyX) * 0.7f, pad.ly = float(way.keyY) * 0.7f;
                           common(m, pad, update, first, ByPad);
                       },
                       pacesOf(name, way), -4 * way.x, -4 * way.y, true});
        for (const Heart heart : {ByMouse, ByKey}) {
            const std::string keys = std::string("arrow keys ") + way.name + (heart == ByKey ? ", H" : ", mouse");
            all.push_back({keys, LENGTH,
                           [=](Machine& m, PadState& pad, int update, bool first) {
                               if (walking(update)) pad.keyX = way.keyX, pad.keyY = way.keyY;
                               common(m, pad, update, first, heart);
                           },
                           pacesOf(keys, way), -4 * way.x, -4 * way.y, true});
        }
    }
    for (const auto& a : ARROWS) {
        const std::string letter = std::string("letter ") + a.way.name, mouse = std::string("mouse ") + a.way.name;
        for (const Heart heart : {ByPad, ByMouse})
            all.push_back({letter, LENGTH,
                           [=](Machine& m, PadState& pad, int update, bool first) {
                               if (first && (update == SET_OFF || update == LET_GO))
                                   m.keyEvent(uint8_t(a.key), update == SET_OFF);
                               common(m, pad, update, first, heart);
                           },
                           pacesOf(letter, a.way), -4 * a.way.x, -4 * a.way.y, true});
        for (const Heart heart : {ByPad, ByKey})
            all.push_back({mouse, LENGTH,
                           [=](Machine& m, PadState& pad, int update, bool first) {
                               if (first && (update == SET_OFF || update == LET_GO))
                                   mouseOn(m, a.icon, update == SET_OFF);
                               common(m, pad, update, first, heart);
                           },
                           pacesOf(mouse, a.way), -4 * a.way.x, -4 * a.way.y, true});
    }
    // With the hood on, and wounded: less health, so less time.
    all.push_back({"with the hood", LENGTH + 20,
                   [=](Machine& m, PadState& pad, int update, bool first) {
                       if (first && update == 1) m.setByte(ICONS + 7, 2);
                       if (update == 2 || update == 3) pad.rt = 1, pad.a = update == 3;
                       if (update >= 20) pad.keyX = pad.keyY = walking(update - 20) ? 1 : 0;
                       common(m, pad, update - 20, first, ByPad);
                   },
                   [](const std::vector<Update>& u) {
                       const std::vector<Update> later(u.begin() + 20, u.end());
                       pacesOf("with the hood", WAYS[7])(later);
                   }, -4, 0});
    all.push_back({"wounded", LENGTH,
                   [=](Machine& m, PadState& pad, int update, bool first) {
                       if (first && update == 1) m.setByte(HEALTH, 90);
                       if (walking(update)) pad.keyX = 1;
                       common(m, pad, update, first, ByPad);
                   },
                   [](const std::vector<Update>& u) {
                       std::vector<Update> v = u;
                       v[1].health = 90;
                       pacesOf("wounded", WAYS[0])(v);
                   }, -4, 4, true});
    all.push_back({"too weak", LENGTH,
                   [=](Machine& m, PadState& pad, int update, bool first) {
                       if (first && update == 1) m.setByte(HEALTH, 45);
                       if (walking(update)) pad.keyX = 1;
                       pad.b = update == PRESS;
                   },
                   [](const std::vector<Update>& u) {
                       for (size_t k = 5; k < u.size(); ++k) check(u[k].motion != RUN, "too weak: he only walks");
                       check(u[LET_GO].left <= 1 && u[LET_GO].health == 5, "too weak: the heart worked");
                   }});
    // The time is the game's: as long as he runs who pressed the heart first. A run under way goes on through
    // the last count (rule 3 of script 26), a new walk would not begin one with it.
    auto natural = std::make_shared<std::vector<int>>();
    for (const bool before : {true, false}) {
        const std::string name = before ? "the heart, then off" : "the heart on the way";
        all.push_back({name, 150,
                       [=](Machine&, PadState& pad, int update, bool) {
                           pad.b = update == 6;
                           if (update >= (before ? 9 : 2) && update < 145) pad.keyX = pad.keyY = 1;
                       },
                       [=](const std::vector<Update>& u) {
                           int from = 0, to = 0, up = 0;
                           for (int k = 1; k < 145; ++k) {
                               if (u[size_t(k)].motion == RUN) from = from ? from : k, to = k;
                               if (u[size_t(k)].left > 0) up = k;
                           }
                           check(from && to == up, name + ": he runs until the time is up");
                           natural->push_back(up);
                           if (!before) check(std::abs((*natural)[0] - up) <= 9, name + ": no longer than that");
                           std::printf("%s: ran from update %d to %d\n", name.c_str(), from, to);
                       }});
    }
    // A click on the heart while it recovers does nothing: he goes on.
    all.push_back({"the heart again", LENGTH,
                   [=](Machine& m, PadState& pad, int update, bool first) {
                       if (walking(update)) pad.keyX = 1;
                       pad.b = update == 6;
                       if (first && (update == 12 || update == 13)) mouseOn(m, HEART, update == 12);
                   },
                   [](const std::vector<Update>& u) {
                       for (int k = 9; k <= LET_GO; ++k)
                           check(u[size_t(k)].motion == RUN && u[size_t(k)].state == WALKING,
                                 "the heart again: he runs on");
                       check(u[LENGTH].state == IDLE, "the heart again: he stops when let go");
                   }});
    // Turning while he runs: at the next step, as before.
    all.push_back({"turning in a run", LENGTH,
                   [=](Machine&, PadState& pad, int update, bool) {
                       pad.b = update == 6;
                       if (walking(update)) pad.keyX = 1, pad.keyY = update < 16 ? 1 : -1;
                   },
                   [](const std::vector<Update>& u) {
                       check(u[17].facing == 1 && u[17].y < u[16].y && u[20].motion == RUN, "turning in a run");
                   }});
    // Walks that aren't the player's: the ground clicked, and a scene.
    for (const int state : {29, 30}) {
        const std::string name = "state " + std::to_string(state);
        all.push_back({name, 12,
                       [=](Machine& m, PadState&, int update, bool first) {
                           if (!first || update != 4) return;
                           m.setByte(STATE, uint8_t(state));
                           m.setByte(STATE + 1, 1);
                           m.setByte(MOTION, WALK);
                           m.setByte(LEFT, 6);
                       },
                       [=](const std::vector<Update>& u) {
                           for (size_t k = 5; k < u.size(); ++k) check(u[k].motion != RUN, name + ": left alone");
                       }});
    }
    return all;
}

// ---- in quick succession ----

constexpr int ARROW_BITS = 15 << 14;  // of Update::lights

// What the hands do, in frames since the case began: about 13 to an update.
enum class Hand { Stick, ArrowKeys, Letter, MouseIcon, MouseTarget, PadButton, MouseAt, Key };  // MouseAt: x * 1000 + y
struct Act { int at; Hand hand; int what; bool down; };  // what: an icon, a face button, or a way to push

void bringSomebody(Machine& m) {  // to Robin's side
    const int x = m.ds16(X) + 8, y = m.ds16(Y) + 8;
    word(m, 0x0009 + 2 * SOMEBODY, x);
    word(m, 0x0059 + 2 * SOMEBODY, y);
    m.setByte(0x5923 + SOMEBODY, uint8_t(x >> 3));
    m.setByte(0x594B + SOMEBODY, uint8_t(y >> 3));
}

struct Hands {
    std::vector<Act> acts;
    int frame = 0, stick = -1, keys = -1, shown = 0;
    bool buttons[4] = {};
    unsigned letters = 0;  // a bit for each icon
    int mouse = -1;        // the arrow it holds

    void play(Machine& m, PadState& pad, bool first) {
        if (first && (m.ds8(STATE) == IDLE || m.ds8(STATE) == WALKING)) bringSomebody(m);
        if (frame == 0) {
            for (int icon : {8, 9, 11, 12, 13}) m.setByte(uint16_t(ICONS + icon), 2);
        }
        if (m.ds8(0x2209) == 1) {  // a picture, as the ring shows: any key ends it
            if (++shown % 10 == 5) m.keyEvent(1, shown % 20 == 5);
            return;
        }
        bool changed = false;
        for (const Act& a : acts) {
            if (a.at != frame) continue;
            changed |= a.hand != Hand::PadButton;
            switch (a.hand) {
                case Hand::Stick: stick = a.down ? a.what : -1; break;
                case Hand::ArrowKeys: keys = a.down ? a.what : -1; break;
                case Hand::Letter:
                    m.keyEvent(uint8_t(ARROWS[a.what - 14].key), a.down);
                    letters ^= 1u << a.what;
                    break;
                case Hand::PadButton: buttons[a.what] = a.down; break;
                case Hand::MouseIcon:
                    mouseOn(m, a.what, a.down);
                    mouse = a.down && a.what >= 14 ? a.what : -1;
                    break;
                case Hand::Key: m.keyEvent(uint8_t(a.what), a.down); break;
                case Hand::MouseAt:
                    m.mouse().x = a.what / 1000;
                    m.mouse().y = a.what % 1000;
                    m.mouse().left = a.down;
                    m.mouseChanged(true, a.down, !a.down, false, false);
                    break;
                case Hand::MouseTarget:
                    if (a.down && m.ds8(0x5973 + SOMEBODY) != 0xFF) {
                        m.mouse().x = m.ds8(0x59C3 + SOMEBODY) + 64 + 3;
                        m.mouse().y = m.ds8(0x59EB + SOMEBODY) + 16 + 7;
                    }
                    m.mouse().left = a.down;
                    m.mouseChanged(true, a.down, !a.down, false, false);
                    break;
            }
        }
        if (stick >= 0) pad.lx = WAYS[stick].keyX * 0.7f, pad.ly = WAYS[stick].keyY * 0.7f;
        if (keys >= 0) pad.keyX = WAYS[keys].keyX, pad.keyY = WAYS[keys].keyY;
        pad.a = buttons[0], pad.b = buttons[1], pad.x = buttons[2], pad.y = buttons[3];
        const bool any = stick >= 0 || keys >= 0 || letters || mouse >= 0;
        holding = !any ? 0 : changed ? 1 : holding + 1;
        ++frame;
    }
};

Case handsOn(const std::string& name, std::vector<Act> acts, std::function<void(const std::vector<Update>&)> judge) {
    int last = 0;
    for (const Act& a : acts) last = std::max(last, a.at);
    auto hands = std::make_shared<Hands>();
    hands->acts = std::move(acts);
    return {name, last / 13 + 12,
            [hands](Machine& m, PadState& pad, int, bool first) { hands->play(m, pad, first); }, judge};
}

bool stopped(const std::vector<Update>& u) { return u.back().state != WALKING; }

// While an icon waits for its target, and is lit, it is the one the rules will be told was pressed.
bool keptArmed(const std::vector<Update>& u) {
    return std::none_of(u.begin() + 1, u.end(), [](const Update& v) { return v.armed == 1 && v.lit != 3; });
}

bool talked(const std::vector<Update>& u) {
    return std::any_of(u.begin() + 1, u.end(), [](const Update& v) { return (v.used >> LIPS & 1) != 0; });
}

std::vector<Case> succession() {
    std::vector<Case> all;
    const struct { const char* name; Hand hand; int what; } holds[] = {
        {"stick", Hand::Stick, 0}, {"arrow key", Hand::ArrowKeys, 7}, {"letter", Hand::Letter, 17}};
    for (const auto& h : holds) {
        for (const int icon : {1, 4, 5, 6, 8, 9, 11})  // armed on the way, let go, and then the target
            for (const int later : {0, 6, 13, 26, 39}) {
                const std::string name = std::string(h.name) + ", icon " + std::to_string(icon) +
                                         " armed, let go after " + std::to_string(later);
                all.push_back(handsOn(name,
                                      {{15, h.hand, h.what, true}, {90, Hand::MouseIcon, icon, true},
                                       {96, Hand::MouseIcon, icon, false}, {96 + later, h.hand, h.what, false},
                                       {200, Hand::MouseTarget, 0, true}, {206, Hand::MouseTarget, 0, false}},
                                      [=](const std::vector<Update>& u) {
                                          check(keptArmed(u), name + ": it is still that icon");
                                          const auto armed = std::find_if(u.begin(), u.end(),
                                                                          [](const Update& v) { return v.armed == 1; });
                                          check(armed != u.end() && armed->last == icon, name + ": armed");
                                          const size_t by = size_t((96 + later) / 13 + 6);
                                          check(u[by].state != WALKING && stopped(u), name + ": he stops when let go");
                                          if (icon == LIPS) check(talked(u), name + ": they talk");
                                      }));
            }
        for (const int gap : {0, 1, 3, 8}) {  // let go, and the heart clicked at the same moment, in either order
            for (const bool first : {true, false}) {
                const std::string name = std::string(h.name) + (first ? " let go, the heart clicked after "
                                                                      : " let go after the heart by ") +
                                         std::to_string(gap);
                for (int shift = 0; shift < 13; shift += 3)
                    all.push_back(handsOn(name,
                                          {{15, h.hand, h.what, true},
                                           {90 + shift + (first ? 0 : gap), h.hand, h.what, false},
                                           {90 + shift + (first ? gap : 0), Hand::MouseIcon, HEART, true},
                                           {90 + shift + gap + 3, Hand::MouseIcon, HEART, false}},
                                          [=](const std::vector<Update>& u) {
                                              check(stopped(u), name + ": he stops");
                                              check(u.back().health < u[1].health, name + ": the heart works");
                                          }));
                const std::string both = std::string(h.name) + (first ? " let go, then the heart's button after "
                                                                       : " let go after the heart's button by ") +
                                         std::to_string(gap);
                for (int shift = 0; shift < 13; shift += 3)
                    all.push_back(handsOn(both,
                                          {{15, h.hand, h.what, true}, {60, Hand::MouseIcon, HEART, true},
                                           {90 + shift + (first ? 0 : gap), h.hand, h.what, false},
                                           {90 + shift + (first ? gap : 0), Hand::MouseIcon, HEART, false}},
                                          [=](const std::vector<Update>& u) {
                                              check(stopped(u), both + ": he stops");
                                          }));
            }
        }
    }
    for (const int gap : {1, 3, 8, 14})  // the mouse goes from an arrow to the heart
        for (int shift = 0; shift < 13; shift += 3) {
            const std::string name = "from the arrow to the heart in " + std::to_string(gap);
            all.push_back(handsOn(name,
                                  {{15, Hand::MouseIcon, 17, true}, {90 + shift, Hand::MouseIcon, 17, false},
                                   {90 + shift + gap, Hand::MouseIcon, HEART, true},
                                   {90 + shift + gap + 3, Hand::MouseIcon, HEART, false}},
                                  [=](const std::vector<Update>& u) { check(stopped(u), name + ": he stops"); }));
        }
    // The eye has no rule and doesn't recover: it is dark again however soon the next click comes.
    for (const int gap : {1, 3, 8})
        for (int shift = 0; shift < 13; shift += 3) {
            const std::string name = "from the eye to the ground in " + std::to_string(gap);
            all.push_back(handsOn(name,
                                  {{30 + shift, Hand::MouseIcon, 2, true}, {44 + shift, Hand::MouseIcon, 2, false},
                                   {44 + shift + gap, Hand::MouseTarget, 0, true},
                                   {47 + shift + gap, Hand::MouseTarget, 0, false}},
                                  [=](const std::vector<Update>& u) {
                                      check(u.back().last == 2 && u.back().lit == 2, name + ": the eye is dark");
                                  }));
        }
    // The lips armed, and something clicked that does nothing before the target is: a heart recovering, a hidden icon.
    for (const int idle : {HEART, 7}) {
        const std::string name = "armed, then icon " + std::to_string(idle);
        all.push_back(handsOn(name,
                              {{5, Hand::MouseIcon, HEART, true}, {10, Hand::MouseIcon, HEART, false},
                               {60, Hand::MouseIcon, LIPS, true}, {66, Hand::MouseIcon, LIPS, false},
                               {100, Hand::MouseIcon, idle, true}, {106, Hand::MouseIcon, idle, false},
                               {150, Hand::MouseTarget, 0, true}, {156, Hand::MouseTarget, 0, false}},
                              [=](const std::vector<Update>& u) {
                                  check(keptArmed(u), name + ": it is still that icon");
                                  check(talked(u), name + ": they talk");
                              }));
    }
    // With the pad alone: A while he walks, and the stick let go.
    for (int later = 0; later < 60; later += 4) {
        const std::string name = "A, and the stick let go after " + std::to_string(later);
        all.push_back(handsOn(name,
                              {{15, Hand::Stick, 0, true}, {60, Hand::PadButton, 0, true},
                               {64, Hand::PadButton, 0, false}, {60 + later, Hand::Stick, 0, false}},
                              [=](const std::vector<Update>& u) {
                                  check(stopped(u) && keptArmed(u) && talked(u), name);
                              }));
    }
    return all;
}

// Anything at any moment, 0 to 3 updates apart; in the end all is let go.
Case random(int seed, bool tell, bool hearts = true) {
    std::mt19937 dice{unsigned(seed)};
    auto up_to = [&](int n) { return int(dice() % unsigned(n)); };
    std::vector<Act> acts;
    int at = 5;
    int held[4] = {-1, -1, -1, -1};  // by stick, arrow keys, letter and the mouse's button
    auto wait = [&] { at += up_to(3 * 13 + 1); };
    auto letGo = [&](int by) {
        if (held[by] < 0) return;
        acts.push_back({at, by == 3 && held[3] == 100 ? Hand::MouseTarget : Hand(by), held[by], false});
        held[by] = -1;
    };
    const int icons[] = {HEART, HEART, LIPS, LIPS, LIPS, 1, 5, 6, 7, 8, 9, 11, 14, 15, 16, 17};
    for (int k = 0; k < 14; ++k, wait()) {
        const int what = up_to(8);
        if (what < 3) {
            if (held[what] >= 0) { letGo(what); continue; }
            held[what] = what == 2 ? 14 + up_to(4) : up_to(8);
            acts.push_back({at, Hand(what), held[what], true});
        } else if (what < 6) {
            if (held[3] >= 0) { letGo(3); continue; }
            held[3] = what == 5 ? 100 : icons[up_to(16)];
            if (held[3] == HEART && !hearts) held[3] = 7;
            acts.push_back({at, what == 5 ? Hand::MouseTarget : Hand::MouseIcon, held[3], true});
        } else {
            int button = up_to(3);
            if (button == 1 && !hearts) button = 0;
            acts.push_back({at, Hand::PadButton, button, true});
            acts.push_back({at + 2, Hand::PadButton, button, false});
        }
    }
    int order[4] = {0, 1, 2, 3};
    std::shuffle(order, order + 4, dice);
    for (const int by : order) { letGo(by); wait(); }
    const std::string name = "seed " + std::to_string(seed);
    std::string told;
    for (const Act& a : acts)
        told += " " + std::to_string(a.at) + (a.down ? "+" : "-") + "skltmpac"[int(a.hand)] + std::to_string(a.what);
    return handsOn(name, acts, [=](const std::vector<Update>& u) {
        std::string icons;  // that took effect, and when
        for (size_t k = 2; k < u.size(); ++k)
            for (int icon = 0; icon < 14; ++icon)
                if ((u[k].used & ~u[k - 1].used) >> icon & 1)
                    icons += " " + std::to_string(icon) + "@" + std::to_string(k);
        int stands = 0;  // updates, though an arrow has been held for three or more
        for (const Update& v : u) stands += v.state == IDLE && v.held > 40;
        if (tell) std::printf("%s: %s, stands held %d, armed %d, lit %d, lost %d,%s |%s\n", name.c_str(),
                              stopped(u) ? "stops" : "WALKS ON", stands, keptArmed(u),
                              (u.back().lights & ARROW_BITS) != 0, reading.lost, icons.c_str(), told.c_str());
        else check(stopped(u) && keptArmed(u) && !(u.back().lights & ARROW_BITS) && !reading.lost, name + ":" + told);
    });
}

// ---- what waits for a key or a click ----

// An action of the rules' with its operand, as they call it.
void action(Machine& m, void (*routine)(recomp::Cpu&), int operand) {
    for (uint32_t at = m.ds16(0x218E) * 16 + m.ds16(0x218C), k = 0; k < 0xFFF0; k += 2) {
        if ((m.memory()[at + k] | m.memory()[at + k + 1] << 8) != operand) continue;
        m.cpu().es = uint16_t(at >> 4);
        m.cpu().di = uint16_t((at & 15) + k);
        m.cpu().push(0xFFFF);
        routine(m.cpu());
        m.cpu().unwind = 0;
        return;
    }
    check(false, "an operand " + std::to_string(operand));
}

struct Wait { const char* name; int key; bool ports; int picture, words; };  // key 0: a rule does it
constexpr Wait WAITS[] = {{"status screen", 0x19, true, 0, 0}, {"map", 0x30, false, 0, 0},
                          {"picture", 0, false, 79, 342}, {"speech", 0, false, 0, 17}};
int walksOn[4][4], keepsOn[4][4];

// One of them comes up while he walks, and the arrow is let go around then, or not at all.
std::vector<Case> waits(int step) {
    std::vector<Case> all;
    const struct { const char* name; Hand hand; int what; } holds[] = {
        {"stick", Hand::Stick, 7}, {"arrow key", Hand::ArrowKeys, 0}, {"mouse", Hand::MouseIcon, 17},
        {"letter", Hand::Letter, 17}};
    constexpr int OPEN = 90, STILL = OPEN + 250;  // long after it has gone
    for (size_t w = 0; w < 4; ++w)
        for (size_t h = 0; h < 4; ++h)
            for (int later = 0; later <= 40 + step; later += step) {
                const Wait& wait = WAITS[w];
                const bool held = later > 40;
                const Hand hand = holds[h].hand;
                const int what = holds[h].what, off = held ? STILL : OPEN + later;
                struct Now { int frame = 0; bool due = false; };
                auto now = std::make_shared<Now>();
                const std::string name = std::string(wait.name) + ", " + holds[h].name +
                                         (held ? " still held" : " let go after " + std::to_string(later));
                auto play = [=](Machine& m, PadState& pad, int, bool) {
                    const int f = now->frame++;
                    if (f == 0) m.setByte(ICONS + 13, 2);
                    const bool down = f >= 15 && f < off;
                    if (hand == Hand::Stick && down) pad.lx = WAYS[what].keyX * 0.7f, pad.ly = WAYS[what].keyY * 0.7f;
                    if (hand == Hand::ArrowKeys && down) pad.keyX = WAYS[what].keyX, pad.keyY = WAYS[what].keyY;
                    if (f == 15 || f == off) {
                        if (hand == Hand::MouseIcon) mouseOn(m, what, down);
                        if (hand == Hand::Letter) m.keyEvent(uint8_t(ARROWS[what - 14].key), down);
                    }
                    if (f == OPEN) now->due = true;
                    if (wait.key && (f == OPEN || f == OPEN + 4)) m.keyEvent(uint8_t(wait.key), f == OPEN);
                    if (f == OPEN + 90 || f == OPEN + 100) m.keyEvent(1, f == OPEN + 90);  // and away again
                };
                auto rule = [=](Machine& m) {
                    if (wait.key || !now->due) return;
                    now->due = false;
                    if (wait.picture) action(m, recomp::f_7caa, wait.picture);
                    action(m, recomp::f_7cd7, wait.words);
                    action(m, recomp::f_7cf5, 0);  // waits
                    if (wait.picture) action(m, recomp::f_7d3b, 0);
                };
                auto judge = [=](const std::vector<Update>& u) {
                    int steps = 0;  // he takes 6 or 7 before it comes up
                    for (size_t k = 2; k < u.size(); ++k) steps += u[k].x != u[k - 1].x;
                    if (held) keepsOn[w][h] = steps;
                    else walksOn[w][h] += !stopped(u);
                    if (held) check(steps >= 13, name + ": he goes on");
                    check(stopped(u), name + ": he stops");
                };
                Case c{name, 30, play, judge};
                c.rule = rule;
                c.portScreen = wait.ports;
                all.push_back(std::move(c));
            }
    return all;
}

void tellWaits(int step) {
    for (size_t w = 0; w < 4; ++w)
        std::printf("%-14s walks on with nothing held: stick %d, arrow key %d, mouse %d, letter %d of %d; steps "
                    "when held: %d %d %d %d\n", WAITS[w].name, walksOn[w][0], walksOn[w][1], walksOn[w][2],
                    walksOn[w][3], 40 / step + 1, keepsOn[w][0], keepsOn[w][1], keepsOn[w][2], keepsOn[w][3]);
}

// ---- somebody else's click, and two held at once ----

int arrowOf(int facing) { constexpr int ARROW[4] = {17, 15, 16, 14}; return ARROW[facing & 3]; }

std::vector<Case> holds(bool many) {
    std::vector<Case> all;
    using Seen = std::vector<Update>;
    // He walks in every update from `from` to `to`; the facing at the last one, if it matters.
    auto walks = [](const Seen& u, size_t from, size_t to) {
        for (size_t k = from; k <= to; ++k)
            if (u[k].state != WALKING || (u[k].x == u[k - 1].x && u[k].y == u[k - 1].y)) return false;
        return true;
    };
    const struct { const char* name; Hand hand; int what; } ways[] = {
        {"stick", Hand::Stick, 7}, {"stick straight", Hand::Stick, 0}, {"arrow key", Hand::ArrowKeys, 7},
        {"letter", Hand::Letter, 17}};
    const struct { const char* name; Hand hand; int what; } clicks[] = {
        {"the ground", Hand::MouseAt, 200150}, {"the panel", Hand::MouseAt, 1002}, {"the eye", Hand::MouseIcon, 2},
        {"the heart", Hand::MouseIcon, HEART}, {"a hidden icon", Hand::MouseIcon, 7},
        {"somebody", Hand::MouseTarget, 0}};
    for (const auto& w : ways)
        for (const auto& c : clicks)
            for (int shift = 0; shift < 13; shift += 4) {
                const std::string name = std::string(w.name) + " held, a click on " + c.name + " (" +
                                         std::to_string(shift) + ")";
                all.push_back(handsOn(name,
                                      {{15, w.hand, w.what, true}, {80 + shift, c.hand, c.what, true},
                                       {84 + shift, c.hand, c.what, false}, {180, w.hand, w.what, false}},
                                      [=](const Seen& u) {
                                          check(walks(u, 5, 13), name + ": he goes on");
                                          if (c.hand == Hand::MouseIcon && c.what == HEART)
                                              check(u[13].used >> HEART & 1, name + ": the heart works");
                                          check(stopped(u), name + ": he stops when let go");
                                      }));
            }
    // Two at once, and one let go: the way of the other.
    const struct { const char* name; Hand hand; int what, icon; } hands[] = {
        {"stick", Hand::Stick, 1, 15}, {"arrow key", Hand::ArrowKeys, 3, 14}, {"letter", Hand::Letter, 17, 17},
        {"another letter", Hand::Letter, 16, 16}, {"mouse", Hand::MouseIcon, 15, 15}};
    for (const auto& a : hands)
        for (const auto& b : hands) {
            if (&a == &b || (a.hand <= Hand::ArrowKeys && b.hand <= Hand::ArrowKeys)) continue;  // those are one stick
            for (const bool first : {true, false})
                for (int shift = 0; shift < 13; shift += 4) {
                    const std::string name = std::string(a.name) + ", then " + b.name + ", the " +
                                             (first ? "first" : "second") + " let go (" + std::to_string(shift) + ")";
                    const auto& gone = first ? a : b;
                    const auto& left = first ? b : a;
                    all.push_back(handsOn(name,
                                          {{15, a.hand, a.what, true}, {60, b.hand, b.what, true},
                                           {105 + shift, gone.hand, gone.what, false},
                                           {190, left.hand, left.what, false}},
                                          [=](const Seen& u) {
                                              check(walks(u, 5, 14), name + ": he goes on");
                                              check(arrowOf(u[13].facing) == left.icon, name + ": the way still held");
                                              check(u[13].lights == 1 << left.icon, name + ": and its icon is lit");
                                              check(stopped(u) && !u.back().lights, name + ": he stops when let go");
                                          }));
                }
        }
    // An icon pressed around the moment when one of two is let go does what it does.
    int n = 0;
    for (const auto& a : hands)
        for (const auto& b : hands) {
            if (&a == &b || (a.hand <= Hand::ArrowKeys && b.hand <= Hand::ArrowKeys)) continue;
            const bool mouse = a.hand == Hand::MouseIcon || b.hand == Hand::MouseIcon;  // then by pad or by H
            for (const bool first : {true, false})
                for (int off = -4; off <= 8; off += 2)
                    for (int each = 0; each < (many ? 3 : 1); ++each) {
                        const int kind = many ? each + 3 * (n % 2) : n % 6;
                        const int down = kind % 3 == 0 ? 10 : kind % 3 == 1 ? 13 : 20;
                        const int icon = !mouse && kind >= 3 ? 0 : HEART;
                        const Hand by = !mouse ? Hand::MouseIcon : kind >= 3 ? Hand::PadButton : Hand::Key;
                        const int what = by == Hand::Key ? 0x23 : by == Hand::PadButton ? 1 : icon;
                        const auto& gone = first ? a : b;
                        const auto& left = first ? b : a;
                        const int at = 105 + n % 13;
                        const std::string name = std::string(a.name) + " and " + b.name + ", the " +
                                                 (first ? "first" : "second") + " let go, icon " +
                                                 std::to_string(icon) +
                                                 " by hand " + std::to_string(int(by)) + " at " + std::to_string(off) +
                                                 " for " + std::to_string(down);
                        all.push_back(handsOn(name,
                                              {{15, a.hand, a.what, true}, {60, b.hand, b.what, true},
                                               {at, gone.hand, gone.what, false}, {at + off, by, what, true},
                                               {at + off + down, by, what, false}, {190, left.hand, left.what, false}},
                                              [=](const Seen& u) {
                                                  check(u[14].used >> icon & 1, name + ": it works");
                                                  if (icon) check(walks(u, 5, 14), name + ": he goes on");
                                                  if (icon)
                                                      check(arrowOf(u[14].facing) == left.icon, name + ": the way");
                                                  check(stopped(u) && !(u.back().lights & ARROW_BITS),
                                                        name + ": he stops");
                                              }));
                        n += !many || each == 2;
                    }
        }
    // Three, let go one by one in any order: always the way of the last one pressed that is left.
    for (const auto& three : {std::array<int, 3>{0, 2, 3}, {2, 3, 0}, {3, 4, 2}, {4, 1, 2}})
        for (std::array<int, 3> off{0, 1, 2}; ; ) {
            const std::string name = std::string(hands[three[0]].name) + ", " + hands[three[1]].name + ", " +
                                     hands[three[2]].name + ", let go " + std::to_string(off[0]) +
                                     std::to_string(off[1]) +
                                     std::to_string(off[2]);
            std::vector<Act> acts;
            for (int k = 0; k < 3; ++k) {
                acts.push_back({15 + 39 * k, hands[three[k]].hand, hands[three[k]].what, true});
                acts.push_back({140 + 45 * k, hands[three[off[k]]].hand, hands[three[off[k]]].what, false});
            }
            all.push_back(handsOn(name, acts, [=](const Seen& u) {
                check(walks(u, 5, 17), name + ": he goes on");
                check(arrowOf(u[13].facing) == hands[three[off[0] == 2 ? 1 : 2]].icon, name + ": the last of two left");
                check(arrowOf(u[17].facing) == hands[three[off[2]]].icon, name + ": the one left");
                check(stopped(u) && !(u.back().lights & ARROW_BITS), name + ": he stops");
            }));
            if (!std::next_permutation(off.begin(), off.end())) break;
        }
    // The feather lights all four arrows, to look round with: they stay lit when he stops.
    for (int off = 80; off < 106; off += 4) {
        const std::string name = "the feather, let go at " + std::to_string(off);
        all.push_back(handsOn(name,
                              {{15, Hand::Stick, 7, true}, {60, Hand::MouseIcon, 12, true},
                               {66, Hand::MouseIcon, 12, false}, {off, Hand::Stick, 7, false},
                               {200, Hand::Key, 0, false}},
                              [=](const Seen& u) {
                                  int looks = 0;
                                  for (size_t k = 11; k < u.size(); ++k) {
                                      if (!(u[k].used >> 12 & 1)) continue;
                                      ++looks;  // the one let go is dark, by the game's own hand
                                      check((u[k].lights & 7 << 14) == 7 << 14, name + ": they stay lit");
                                  }
                                  check(looks > 5 && stopped(u), name + ": it is in use, and he stops");
                              }));
    }
    // More clicks than the queue takes: the last, dropped, are not taken for the arrow's before them.
    {
        auto frame = std::make_shared<int>(0);
        all.push_back({"the queue is full", 34, [=](Machine& m, PadState&, int, bool) {
                           const int f = (*frame)++;
                           if (f == 20) {
                               for (int k = 0; k < 15; ++k) m.queueClick(1, 1, true);
                               m.queueClick(m.ds16(0x276A + 34) + 8, m.ds16(0x2792 + 34) + 8, true);
                               m.queueClick(1, 1, true);
                               m.queueClick(1, 1, false);
                           }
                           if (f == 380) m.queueRelease(17);
                       }, [=](const Seen& u) {
                           check(walks(u, 22, 28), "the queue is full: he walks by the arrow that got in");
                           check(stopped(u), "the queue is full: he stops");
                       }});
    }
    // An icon waits, and he is sent off: the same push puts it away.
    const struct { const char* name; Hand hand; int what, icon; } offs[] = {
        {"stick", Hand::Stick, 7, 17}, {"arrow key", Hand::ArrowKeys, 5, 16}, {"letter", Hand::Letter, 15, 15},
        {"mouse", Hand::MouseIcon, 14, 14}};
    for (const auto& w : offs)
        for (const int icon : {1, LIPS})
            for (int shift = 0; shift < 13; shift += 4) {
                const std::string name = std::string(w.name) + " while icon " + std::to_string(icon) + " waits (" +
                                         std::to_string(shift) + ")";
                all.push_back(handsOn(name,
                                      {{20, Hand::MouseIcon, icon, true}, {26, Hand::MouseIcon, icon, false},
                                       {78 + shift, w.hand, w.what, true}, {160, w.hand, w.what, false}},
                                      [=](const Seen& u) {
                                          check(u[6].armed == 1, name + ": it waits");
                                          check(!u[9].armed && u[9].lights == 1 << w.icon, name + ": it is put away");
                                          check(walks(u, 10, 12) && arrowOf(u[12].facing) == w.icon,
                                                name + ": he walks");
                                          check(stopped(u) && !u.back().used, name + ": and stops");
                                      }));
            }
    // A short tap is a step, whoever taps.
    for (const auto& w : offs)
        for (int shift = 0; shift < 13; shift += 2) {
            const std::string name = std::string("a tap by ") + w.name + " (" + std::to_string(shift) + ")";
            all.push_back(handsOn(name, {{30 + shift, w.hand, w.what, true}, {32 + shift, w.hand, w.what, false}},
                                  [=](const Seen& u) {
                                      check(u.back().x != u[1].x || u.back().y != u[1].y, name + ": he takes a step");
                                      check(stopped(u), name + ": and stops");
                                  }));
        }
    // On the map there are no icons, whatever the mouse is on.
    for (int shift = 0; shift < 13; shift += 4) {
        const std::string name = "the button down on the map where an arrow would be (" + std::to_string(shift) + ")";
        all.push_back(handsOn(name,
                              {{15, Hand::Stick, 7, true}, {60, Hand::Key, 0x30, true},
                               {100, Hand::Stick, 7, false}, {110 + shift, Hand::MouseIcon, 14, true},
                               {230, Hand::MouseIcon, 14, false}, {250, Hand::Key, 0x30, false}},
                              [=](const Seen& u) {
                                  check(reading.map > 20, name + ": the map was up");
                                  check(u[13].state != WALKING && u[16].state != WALKING && stopped(u),
                                        name + ": he stands");
                              }));
    }
    return all;
}

// ---- the pad's target ----

void putAt(Machine& m, int who, int x, int y) {
    word(m, 0x0009 + 2 * who, x);
    word(m, 0x0059 + 2 * who, y);
}

// out: he was out of the view for an update between the press and the game's reading the click.
struct Tally {
    int tries = 0, hits = 0, others = 0, out = 0, outHits = 0, scrolled = 0, scrolledHits = 0, updates = 0;
};
struct Aimed {
    const char* name;
    int robin, his;             // units an update of Robin, and of the one he aims at: 0, 2 or 4
    bool opposite = false;      // the other way than Robin's
    int beside = -1;            // somebody on the same spot, who was not marked
    bool gone = false;          // the marked one is taken off the map as soon as the icon waits for him
};
constexpr Aimed AIMED[] = {{"both stand", 0, 0},
                           {"he walks", 0, 2},
                           {"he runs", 0, 4},
                           {"Robin walks", 2, 0},
                           {"Robin runs", 4, 0},
                           {"both run the same way", 4, 4},
                           {"both run, opposite ways", 4, 4, true},
                           {"somebody lower on the spot", 0, 0, false, 11},
                           {"somebody higher on the spot", 0, 0, false, 13},
                           {"on the spot, Robin runs", 4, 0, false, 11},
                           {"he is taken away", 0, 0, false, -1, true},
                           {"he is taken away, somebody is there", 0, 0, false, 11, true}};
Tally tallies[sizeof AIMED / sizeof *AIMED];

std::vector<Case> targets(bool many) {
    std::vector<Case> all;
    for (size_t kind = 0; kind < sizeof AIMED / sizeof *AIMED; ++kind)
        for (int d = 0; d < 8; ++d)
            for (int press = 8 * 13; press < 12 * 13; press += many ? 5 : 17) {
                const Aimed& a = AIMED[kind];
                const Way& way = WAYS[d];
                struct Now { int frame = 0, x = 0, y = 0; bool off = false; };
                auto now = std::make_shared<Now>();
                const std::string name = std::string(a.name) + ", " + way.name + ", pressed at " +
                                         std::to_string(press);
                auto play = [=](Machine& m, PadState& pad, int update, bool first) {
                    if (now->frame == 0 && a.robin == 4) m.setByte(LEFT, 6);
                    if (a.robin && update >= SET_OFF && m.ds8(STATE) != 22)
                        pad.lx = way.keyX * 0.7f, pad.ly = way.keyY * 0.7f;
                    if (first && update <= press / 13 - 2) {  // at Robin's side
                        now->x = m.ds16(X) + (way.x && way.y ? 8 * way.x : way.y ? 8 : 0);
                        now->y = m.ds16(Y) + (way.x && way.y ? -8 * way.y : way.y ? 0 : 8);
                    } else if (first) {
                        const int by = a.opposite ? -a.his : a.his;
                        const double part = way.x && way.y ? 0.70710678 : 1;
                        now->x += int(std::lround(by * way.x * part));
                        now->y += int(std::lround(by * way.y * part));
                    }
                    if (a.gone && m.ds8(0x27CE) == 1) now->off = true;
                    if (now->off) putAt(m, SOMEBODY, 0xFFFF, 0xFFFF);
                    else if (first) putAt(m, SOMEBODY, now->x, now->y);
                    if (first && a.beside >= 0 && now->frame >= press - 13) putAt(m, a.beside, now->x, now->y);
                    pad.a = now->frame >= press && now->frame < press + 4;
                    ++now->frame;
                };
                auto judge = [=](const std::vector<Update>& u) {
                    const size_t at = size_t(press / 13);
                    size_t hit = 0;
                    // If they have run apart the game breaks the talk off at once and gives the icon back.
                    for (size_t k = at; k < u.size() && !hit; ++k)
                        if (u[k].used >> LIPS & 1 || u[k].other != u[at].other) hit = k;
                    check(u[at].aim == SOMEBODY, name + ": he is marked");
                    Tally& t = tallies[kind];
                    const bool his = hit && u[hit].other == SOMEBODY;
                    const size_t end = at + 2;  // about when the game reads the click
                    const bool scrolled = u[at].camX != u[end].camX || u[at].camY != u[end].camY;
                    bool out = false;
                    for (size_t k = at; k <= at + 3; ++k) out |= !u[k].seen;
                    ++t.tries;
                    t.out += out && !a.gone;
                    t.outHits += out && his;
                    t.hits += his;
                    t.others += hit && !his;
                    t.scrolled += scrolled;
                    t.scrolledHits += scrolled && his;
                    if (his) t.updates += int(hit - at);
                    if (many) return;
                    if (a.gone) check(!hit && u.back().armed == 1, name + ": nobody is hit, the icon still waits");
                    else check(hit ? his : reading.reads ? !reading.seen : out,
                               name + ": he is hit, if he is in the view as it is read");
                    check(!reading.early, name + ": not before it is read");
                };
                const int back = a.robin == 4 ? -4 : 0;
                all.push_back({name, press / 13 + 8, play, judge, back * way.x, back * way.y});
            }
    return all;
}

void tellTargets() {
    for (size_t kind = 0; kind < sizeof AIMED / sizeof *AIMED; ++kind) {
        const Tally& t = tallies[kind];
        std::printf("%-36s %3d of %3d hit, %2d somebody else; %2d were out of the view, %2d hit; "
                    "it moved in %2d, %2d hit; %.2f updates\n", AIMED[kind].name, t.hits, t.tries, t.others, t.out,
                    t.outHits, t.scrolled, t.scrolledHits, t.hits ? double(t.updates) / t.hits : 0.0);
    }
}

// ---- what may come between, and the button again ----

struct Press { int at, icon; };  // frame; the pad's button for that icon
struct Between {
    std::vector<Press> presses;
    int letterOff = -1;                        // S held from 20 on, until then
    // Once the press on him is in the slot:
    bool hidden = false, gone = false, map = false;
    int back = 100000;                         // frame he is there again
    int picture = -1;                          // frame a picture comes up; Escape 60 later
    int mouse = -1;                            // frame somebody else is clicked, whom the pad has not marked
};

Case between(const std::string& name, const Between& b, int updates,
             std::function<void(const std::vector<Update>&)> judge) {
    struct Now { int frame = 0; bool slot = false, due = false; };  // due: the rule
    auto now = std::make_shared<Now>();
    constexpr int ELSE = 11;
    auto play = [=](Machine& m, PadState& pad, int, bool first) {
        const int f = now->frame++;
        if (f == 0) {
            for (int icon : {8, 9, 11}) m.setByte(uint16_t(ICONS + icon), 2);
            m.setByte(0x0FD1 + 32 * SOMEBODY + 12, 2);  // one who can be fought, robbed and given to
            m.setByte(0x0FD1 + 32 * SOMEBODY, 100);
        }
        if (reading.waits && !now->slot) {
            now->slot = true;
            now->due |= b.map;
        }
        const bool away = now->slot && b.gone && f < b.back;
        if (away) putAt(m, SOMEBODY, 0xFFFF, 0xFFFF);
        else if (first && (m.ds8(STATE) == IDLE || m.ds8(STATE) == WALKING)) bringSomebody(m);
        if (now->slot && b.hidden) word(m, 0x0261 + 2 * SOMEBODY, 0xFFFF);
        if (b.mouse >= 0 && first && f >= 40) putAt(m, ELSE, m.ds16(X) - 16, m.ds16(Y) + 8);
        if (f == b.mouse || f == b.mouse + 4) {
            m.mouse().x = m.ds8(0x59C3 + ELSE) + 64 + 3;
            m.mouse().y = m.ds8(0x59EB + ELSE) + 16 + 7;
            m.mouse().left = f == b.mouse;
            m.mouseChanged(true, f == b.mouse, f != b.mouse, false, false);
        }
        if (b.letterOff >= 0 && (f == 20 || f == b.letterOff)) m.keyEvent(0x1F, f == 20);
        const int up = b.map ? 200 : b.picture + 60;
        if ((b.picture >= 0 || b.map) && (f == up || f == up + 6)) m.keyEvent(1, f == up);
        for (const Press& p : b.presses) {
            if (f < p.at || f >= p.at + 3) continue;
            pad.lt = p.icon == 8 || p.icon == 6 || p.icon == 5;
            pad.y = p.icon == 8;
            pad.x = p.icon == 1 || p.icon == 6;
            pad.a = p.icon == LIPS || p.icon == 5;
            pad.b = p.icon == HEART;
        }
        if (f == b.picture) now->due = true;
    };
    auto rule = [=](Machine& m) {
        if (!now->due) return;
        now->due = false;
        if (b.map) return action(m, recomp::f_7bfc, 0);
        action(m, recomp::f_7caa, 79);
        action(m, recomp::f_7cf5, 0);
        action(m, recomp::f_7d3b, 0);
    };
    Case c{name, updates, play, judge};
    c.rule = rule;
    return c;
}

int late = 0, thrownAway = 0;

std::vector<Case> betweens() {
    std::vector<Case> all;
    using Seen = std::vector<Update>;
    constexpr int A = 100;  // the button's frame
    auto used = [](const Seen& u, int icon) {
        return std::any_of(u.begin() + 1, u.end(), [=](const Update& v) { return (v.used >> icon & 1) != 0; });
    };
    // Each action to its effect.
    for (const int icon : {1, 5, 6, 8}) {
        const std::string name = "icon " + std::to_string(icon) + " on him";
        all.push_back(between(name, {{{A, icon}}}, 20, [=](const Seen& u) {
            check(used(u, icon) && u.back().other == SOMEBODY && !u.back().armed, name);
        }));
    }
    for (int later = 0; later < 40; later += 3) {
        const std::string name = "a picture after " + std::to_string(later);
        Between b{{{A, LIPS}}};
        b.picture = A + later;
        all.push_back(between(name, b, 20, [=](const Seen& u) {
            thrownAway += reading.thrown;
            check(!reading.early, name + ": no hit behind it");
            check(!reading.thrown || !used(u, LIPS), name + ": no hit if the game doesn't read the press");
            check(reading.thrown || !reading.reads || used(u, LIPS), name + ": a hit if it does");
        }));
        b.mouse = b.picture + 100;
        all.push_back(between(name + ", then the mouse", b, 26, [=](const Seen& u) {
            if (reading.thrown) check(used(u, LIPS) && u.back().other == 11, name + ": the mouse's own click counts");
        }));
    }
    for (int sub = 0; sub < 13; sub += 3) {
        const std::string at = " (" + std::to_string(sub) + ")";
        Between b{{{A + sub, LIPS}}};
        b.hidden = true;
        all.push_back(between("hidden" + at, b, 18, [=](const Seen& u) {
            check(reading.reads == 1 && !used(u, LIPS), "hidden meanwhile: no hit" + at);
        }));
        b.hidden = false;
        b.map = true;
        all.push_back(between("map" + at, b, 24, [=](const Seen& u) {
            check(!used(u, LIPS) && !reading.early, "the map up meanwhile: no hit" + at);
            check(reading.map > 40, "the map up meanwhile: no place is picked on it" + at);
        }));
        // A letter let go is read first, and the press an update later.
        for (int off = 0; off < 40; off += 3) {
            const std::string name = "S let go after " + std::to_string(off) + at;
            Between k{{{A + sub, LIPS}}};
            k.letterOff = A + off;
            all.push_back(between(name, k, 20, [=](const Seen& u) {
                late += reading.late;
                check(!reading.early && used(u, LIPS) && u.back().other == SOMEBODY, name + ": he is hit, once read");
            }));
        }
        // The button again.
        Between g{{{A + sub, LIPS}, {A + sub + 90, LIPS}}};
        g.gone = true;
        g.back = A + sub + 60;
        all.push_back(between("missed, and again" + at, g, 24, [=](const Seen& u) {
            check(used(u, LIPS) && u.back().other == SOMEBODY && !u.back().armed,
                  "missed, and again: he is hit" + at);
        }));
        g.back = 100000;
        all.push_back(between("missed, and nobody there" + at, g, 24, [=](const Seen& u) {
            check(u[15].armed == 1 && !used(u, LIPS) && !u.back().armed && u.back().lit == 2,
                  "missed, and again with nobody there: the icon is put away" + at);
        }));
        g.back = A + sub + 60;
        g.presses[1].icon = 1;
        all.push_back(between("missed, and another" + at, g, 26, [=](const Seen& u) {
            check(!used(u, LIPS) && !used(u, 1) && !u.back().armed, "another icon's button puts it away" + at);
        }));
        g.presses.push_back({A + sub + 150, 1});
        all.push_back(between("missed, and another twice" + at, g, 32, [=](const Seen& u) {
            check(!used(u, LIPS) && used(u, 1) && u.back().other == SOMEBODY && !u.back().armed,
                  "and the second time uses that" + at);
        }));
        g.presses = {{A + sub, LIPS}, {A + sub + 90, HEART}};
        all.push_back(between("missed, and the heart" + at, g, 26, [=](const Seen& u) {
            check(!used(u, LIPS) && !used(u, HEART) && !u.back().armed, "the heart's button puts it away" + at);
        }));
    }
    // Twice in quick succession is once.
    for (int gap = 5; gap < 60; gap += 3) {
        const std::string name = "the button again after " + std::to_string(gap);
        all.push_back(between(name, {{{A, LIPS}, {A + gap, LIPS}}}, 24, [=](const Seen& u) {
            check(used(u, LIPS) && u.back().other == SOMEBODY && !u.back().armed && reading.reads <= 1,
                  name + ": once");
        }));
    }
    return all;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 1024);
    if (argc < 2) { std::puts("usage: pace_test DATA_DIR [FIRST_SEED SEEDS]"); return 2; }
    std::vector<Case> all;
    const bool aiming = argc == 3 && std::string(argv[2]) == "targets";
    const bool waiting = argc == 3 && std::string(argv[2]) == "waits";
    if (aiming) {
        all = targets(true);
    } else if (argc == 3 && std::string(argv[2]) == "between") {
        all = betweens();
    } else if (waiting) {
        all = waits(1);
    } else if (argc == 3 && std::string(argv[2]) == "holds") {
        all = holds(true);
    } else if (argc > 3) {
        for (int k = 0; k < std::atoi(argv[3]); ++k) all.push_back(random(std::atoi(argv[2]) + k, true, argc < 5));
        all.back().told = all.size() == 1 && std::atoi(argv[3]) == 1;
    } else {
        all = cases();
        for (Case& c : succession()) all.push_back(std::move(c));
        for (Case& c : targets(false)) all.push_back(std::move(c));
        for (Case& c : waits(5)) all.push_back(std::move(c));
        for (Case& c : betweens()) all.push_back(std::move(c));
        for (Case& c : holds(false)) all.push_back(std::move(c));
        const char* const seeds = std::getenv("PACE_SEEDS");  // more take long
        for (int seed = 1; seed <= (seeds ? std::atoi(seeds) : 40); ++seed) all.push_back(random(seed, false));
    }
    Game(argv[1], std::move(all)).play();
    if (argc < 4 && !waiting) tellTargets();
    if (argc == 2) {
        check(late > 0 && thrownAway > 0, "a key was read first, and a picture threw a press away");
        std::printf("a key read first in %d, the press thrown away in %d\n", late, thrownAway);
    }
    if (argc < 4 && !aiming) tellWaits(waiting ? 1 : 5);
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
