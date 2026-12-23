// Speech as SpeechWatch reads it, against the game's own printer: every message in
// every language, letter by letter; when it appears and goes, in the running game;
// maps, pictures and a new game in between. Needs the game's data files.
#include <algorithm>
#include <cstdio>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "assets.h"
#include "gamepointer.h"
#include "recomp/machine.h"
#include "recomp_funcs.h"
#include "speech.h"

using namespace rh;
using recomp::Machine;
using Bytes8 = std::vector<uint8_t>;

namespace {

constexpr int W = 320, H = 200, STRIP_H = 16;
int failures = 0, checks = 0;

void check(bool ok, const std::string& what) {
    ++checks;
    if (ok) return;
    if (++failures <= 40) std::printf("FAILED: %s\n", what.c_str());
}

struct SimClock : recomp::Clock {
    uint64_t t = 1000000;
    uint64_t now() override { return t += step; }
    uint64_t frequency() override { return 1000000; }
    void sleep(uint32_t) override { t += 1060; }
    uint64_t step = 5;  // what a look at the clock takes: more, and frames fall into the game's work
};

uint32_t farPtr(const Machine& m, int at) { return uint32_t(m.ds16(uint16_t(at + 2))) * 16 + m.ds16(uint16_t(at)); }

// The strip above the view as it is without speech (0080:51C2 keeps it there).
bool stripClean(Machine& m, const Bytes8& screen) {
    const uint8_t* const kept = m.memory() + farPtr(m, 0x215E);
    for (int y = 0; y < STRIP_H; ++y)
        if (!std::equal(kept + y * 252, kept + y * 252 + 252, &screen[size_t(y * W + 66)])) return false;
    return true;
}

// Read a line of the game's letters off its screen; '\x7F' for what is no letter.
std::string readLetters(Machine& m, const Bytes8& screen, int x, int y, int count) {
    const uint8_t* const font = m.memory() + farPtr(m, 0x2196);
    std::string out;
    for (int k = 0; k < count; ++k, x += 4) {
        char found = '\x7F';
        for (int g = 1; g <= 127 && found == '\x7F'; ++g) {
            const int glyph = (g + 31) % 127;  // the usual ones first: some of the others are blank too
            if (glyph == 0) continue;
            bool same = true;
            for (int r = 0; r < 8 && same; ++r)
                same = std::equal(font + glyph * 32 + r * 4, font + glyph * 32 + r * 4 + 4, &screen[size_t((y + r) * W + x)]);
            if (same) found = char(glyph);
        }
        out += found;
    }
    return out;
}

int letterCount(const std::string& utf8) {
    return int(std::count_if(utf8.begin(), utf8.end(), [](char c) { return (uint8_t(c) & 0xC0) != 0x80; }));
}

// The words are in row y of the game's screen, with nothing but the bubble beside them.
// Letters may take two glyphs (ae), so how many there are is tried out.
bool lineIs(Machine& m, const Bytes8& screen, const std::string& line, int y) {
    for (int extra = 0; extra <= 2; ++extra) {
        const int n = letterCount(line) + extra, x = 0x46 + (61 - n) * 2;
        if (n > 61 || speechText(readLetters(m, screen, x, y, n)) != line) continue;
        bool alone = true;
        for (int r = 0; r < 8; ++r)
            for (int c = 0xC0 - 0x7A; c < 0xC0 + 0x7A; ++c)
                alone &= (c >= x && c < x + 4 * n) || screen[size_t((y + r) * W + c)] == 0x11;
        return alone;
    }
    return false;
}

bool stripIs(Machine& m, const Bytes8& screen, const Speech& s) {
    const bool two = s.lines.size() == 2;
    for (size_t k = 0; k < s.lines.size(); ++k)
        if (!lineIs(m, screen, s.lines[k], two ? int(k) * 8 : 4)) return false;
    return !s.lines.empty();
}

void checkScreen(Machine& m, const Bytes8& screen, const Speech& s, const std::string& what) {
    check(stripIs(m, screen, s), what + ": on the screen: " + s.words);
}

std::string joined(const Speech& s) {
    std::string all;
    for (const std::string& line : s.lines) all += (all.empty() ? "" : " ") + line;
    return all;
}

void call(Machine& m, void (*routine)(recomp::Cpu&)) {
    m.cpu().push(0xFFFF);
    routine(m.cpu());
    m.cpu().unwind = 0;
}

// Point ES:DI at `value` somewhere in the game's rules, as an action finds its operand.
bool operand(Machine& m, uint16_t value) {
    for (const int list : {0x2188, 0x218C}) {  // of events, of characters
        const uint32_t rules = farPtr(m, list);
        for (uint32_t k = 0; k < 0xFFF0; k += 2)
            if ((m.memory()[rules + k] | m.memory()[rules + k + 1] << 8) == value) {
                m.cpu().es = uint16_t(rules >> 4);
                m.cpu().di = uint16_t((rules & 15) + k);
                return true;
            }
    }
    return false;
}

struct Counts { int messages = 0, wordings = 0, cut = 0, longest = 0; };

struct Game {
    Machine* m = nullptr;
    PointerLifter lifter;
    SpeechWatch watch;
    Speech last;
    Bytes8 screen;
    int frames = 0;

    void look() {
        const uint32_t icons = farPtr(*m, 0x2172);
        screen.assign(m->vram(), m->vram() + W * H);
        lifter.lift(m->memory() + 0x800, icons ? m->memory() + icons : nullptr, screen.data());
        last = watch.look(m->memory(), screen.data());
        ++frames;
    }
};

// Every message through the game's own printer.
Counts everyMessage(Game& g, char language) {
    Machine& m = *g.m;
    Counts n;
    n.messages = speechformat::messages(m.memory());
    std::set<std::string> cut;
    for (int k = 0; k < n.messages; ++k) {
        const auto all = speechformat::wordings(m.memory(), k);
        check(!all.empty(), "a message has words");
        for (size_t w = 0; w < all.size(); ++w) {
            const std::string what = std::string(1, language) + " " + std::to_string(k) + "." + std::to_string(w);
            m.cpu().ax = uint16_t(k);
            m.cpu().cx = uint16_t(w);
            call(m, recomp::f_837c);
            if (all[w].empty()) continue;
            g.look();
            const Speech& s = g.last;
            ++n.wordings;
            check(s.shown, what + ": shown");
            check(s.words.find('?') == std::string::npos || all[w].find('?') != std::string::npos,
                  what + ": every letter known: " + s.words);
            for (const char c : all[w]) check(c != speechformat::BREAK, what + ": no line break in the file");
            check(s.lines.size() <= 2, what + ": two lines at most");
            checkScreen(m, g.screen, s, what);
            // The words are the lines, and what the game cut off.
            std::string shown = joined(s), whole = speechText(all[w]);
            check(whole.compare(0, shown.size(), shown) == 0, what + ": the message begins as it shows");
            whole.erase(std::remove(whole.begin(), whole.end(), '['), whole.end());
            whole.erase(0, whole.find_first_not_of(' '));
            whole.erase(whole.find_last_not_of(' ') + 1);
            check(s.words == whole, what + ": all its words: " + s.words + " / " + whole);
            n.longest = std::max(n.longest, letterCount(whole));
            if (shown.size() < speechText(all[w]).size()) {
                ++n.cut;
                std::printf("  cut by the game, %s: %s\n", what.c_str(), whole.c_str());
                check(cut.insert(shown).second, what + ": cut, and no other looks the same");
            }
        }
    }
    return n;
}

// The map, a story picture and its caption, in the middle of a speech.
void interruptions(Game& g) {
    Machine& m = *g.m;
    auto say = [&](int message, int speaker) {
        m.setByte(0x801B, uint8_t(speaker));
        m.setByte(0x801C, 0);
        m.cpu().ax = uint16_t(message);
        m.cpu().cx = 0;
        call(m, recomp::f_837c);
        g.look();
    };
    say(43, 3);
    check(g.last.shown && g.last.words == "Quack!" && g.last.speaker == 3, "a speech and who says it");
    const uint32_t serial = g.last.serial;
    say(43, 5);
    g.look();
    check(g.last.shown && g.last.serial == serial && g.last.speaker == 5, "the same words from another");
    // The game counts coins into the same buffer (action 82), here before a frame saw the words.
    m.cpu().ax = 41;
    m.cpu().cx = 2;
    call(m, recomp::f_837c);
    m.cpu().ax = 25;
    m.cpu().bx = 25;
    m.cpu().dx = 188;
    call(m, recomp::f_83e6);
    g.look();
    check(g.last.shown && g.last.words.rfind("Pathetic man!", 0) == 0, "words whose buffer has a number by now");
    say(43, 5);
    if (!operand(m, 0xFFF7)) return check(false, "an operand for the map");
    call(m, recomp::f_7bfc);  // action 79: the map opens
    g.look();
    check(m.ds8(0x801D) > 0, "its time stands still on the map");
    check(!g.last.shown, "no speech on the map");
    call(m, recomp::f_7d3b);  // back to the view
    g.look();
    check(m.ds8(0x801D) > 0 && stripClean(m, g.screen), "after the map the strip is clean though time is left");
    check(!g.last.shown, "and no speech");
    say(5, 3);
    check(g.last.shown && g.last.words == "I'm with you Robin!", "the next speech shows");
    if (!operand(m, 79)) return check(false, "an operand for the picture");
    call(m, recomp::f_7caa);  // action 83: the gallows
    g.look();
    check(!g.last.shown, "no speech on a new picture");
    if (!operand(m, 342)) return check(false, "an operand for the caption");
    call(m, recomp::f_7cd7);  // action 84
    g.look();
    check(g.last.shown && g.last.speaker == -1, "a caption is nobody's");
    call(m, recomp::f_7d3b);
    g.look();
    check(!g.last.shown, "the caption goes with the picture");
}

void run(const char* data, char language, bool natural) {
    const DataDir dir(data);
    Game g;
    SimClock clock;
    recomp::MachineOptions options;
    options.sound = false;
    options.clock = &clock;
    int live = 0, wrong = 0, worst = 0, lag = 0, speeches = 0, halfway = 0, blinks = 0, midway = 0;
    bool testing = false, printing = false;
    uint32_t serial = 0;
    std::set<int> speakers;
    std::mt19937 dice(5);
    auto finish = [&](Machine& m) {
        if (g.frames < 200000) return;
        check(false, "the live view was reached");
        m.requestQuit();
    };
    auto frontend = [&](Machine& m) {
        const Speech before = g.last;
        g.look();
        const bool isLive = m.viewSnapshot().serial > 0 && m.ds8(0x6708) == 0 && m.ds8(0x2209) == 0;
        // Whatever the moment, only whole texts of the game's are ever told.
        if (g.last.shown && !testing) {
            if (g.last.serial != serial) {
                ++speeches;
                serial = g.last.serial;
                speakers.insert(g.last.speaker);
                if (natural && speeches <= 12)
                    std::printf("  #%d: %s\n", g.last.speaker, g.last.words.c_str());
                checkScreen(m, g.screen, g.last, "in the game");
            }
        }
        if (printing) {
            if (before.shown && !g.last.shown) ++blinks;
            midway += g.last.shown && g.last.lines == before.lines && !stripIs(m, g.screen, before);
        }
        if (isLive && !testing) {
            ++live;
            const bool there = !stripClean(m, g.screen);
            lag = there != g.last.shown ? lag + 1 : 0;
            wrong += lag > 0;
            worst = std::max(worst, lag);
            const int time = m.ds8(0x801D);
            if (g.last.shown) check(time > 0, "shown while its time runs");
            if (time > 0 && there && !g.last.shown) ++halfway;
        }
        if (natural && live == 9000 && isLive) {  // all icons, the game's own way: Alt 4 7 2
            for (const uint8_t code : {0x38, 0x05, 0x85, 0x08, 0x88, 0x03, 0x83, 0xB8})
                m.keyEvent(uint8_t(code & 0x7F), code < 0x80);
        }
        if (natural && live > 9300 && !testing && isLive) {  // use them on whoever is there
            if (g.frames % 45 == 0) {
                const bool icon = dice() % 2;
                m.mouse().x = icon ? (dice() % 2 ? 48 : 16) : 64 + int(dice() % 256);
                m.mouse().y = icon ? 24 + 16 * int(dice() % 7) : 16 + int(dice() % 176);
                m.mouseChanged(true, false, false, false, false);
                m.mouse().left = true;
                m.mouseChanged(false, true, false, false, false);
            } else if (g.frames % 45 == 10) {
                m.mouse().left = false;
                m.mouseChanged(false, false, true, false, false);
            }
            return finish(m);
        }
        const bool click = g.frames % 60 == 0;
        const bool toView = m.viewSnapshot().serial == 0 || m.ds8(0x6708) != 0 || live < 30;
        if (toView || m.mouse().left) {
            auto& mouse = m.mouse();
            const bool down = click && toView;
            const bool pressed = down && !mouse.left, released = !down && mouse.left;
            mouse.left = down;
            m.mouseChanged(true, pressed, released, false, false);
        }
        finish(m);
    };
    Machine machine(dir, "speech_test_saves", language, frontend, options);
    g.m = &machine;
    machine.setSafePoint([&](Machine& m) {
        if (live < (natural ? 60000 : 60) || testing) return;
        testing = true;
        printing = true;
        clock.step = 400;
        const Counts n = everyMessage(g, language);
        clock.step = 5;
        printing = false;
        std::printf("%c: %d messages, %d wordings, %d cut by the game, the longest has %d letters\n", language, n.messages,
                    n.wordings, n.cut, n.longest);
        check(n.messages > 370 && n.wordings > 600, "all of them were seen");
        if (natural) interruptions(g);
        m.requestQuit();
    });
    machine.run();
    std::printf("%c: %d frames fell into the middle of printing; %d without speech\n", language, midway, blinks);
    check(midway > 20 && blinks == 0, "nothing flickers while one speech follows another");
    if (!natural) return;
    std::printf("%d live frames, %d speeches of %zu characters; wrong in %d frames, %d at a stretch, %d of them halfway\n", live,
                speeches, speakers.size(), wrong, worst, halfway);
    check(speeches >= 40 && speakers.size() >= 8, "enough was said");
    check(worst <= 1, "it comes and goes with the game's, within a frame");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: speech_test DATA\n"), 2;
    for (const char language : {'E', 'F', 'G', 'I'}) run(argv[1], language, language == 'E');
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
