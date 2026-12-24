// Speech as SpeechWatch reads it, against the game's own printer: every message in
// every language, letter by letter; when it appears and goes, in the running game;
// maps and pictures in between; and every message on the scroll, at every width.
// Needs the game's data files, and for the scroll a TrueType font (the second
// argument); without one those checks are skipped, and it says so.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "assets.h"
#include "gamepointer.h"
#include "recomp/machine.h"
#include "recomp_funcs.h"
#include "report.h"
#include "speech.h"
#include "storypicture.h"
#include "uifont.h"
#include "uispeech.h"
#include "widescreen.h"

using namespace rh;

// In place of report.cpp's, to count the lines.
static std::vector<std::string> logged;
void rh::logLine(const char* message) { logged.push_back(message); }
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

// Pixels of the strip that are neither its own nor told to be speech, and those told wrongly.
int unexplained(Machine& m, const Bytes8& screen, const std::vector<int16_t>& speech) {
    const uint8_t* const kept = m.memory() + farPtr(m, 0x215E);
    int n = 0;
    for (int y = 0; y < STRIP_H; ++y)
        for (int x = 0; x < W; ++x) {
            const size_t k = size_t(y * W + x);
            const int said = speech.empty() ? -1 : speech[k];
            if (said >= 0) n += said != screen[k];
            else if (x >= 66 && x < 318) n += kept[y * 252 + x - 66] != screen[k];
        }
    return n;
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
                same = std::equal(font + glyph * 32 + r * 4, font + glyph * 32 + r * 4 + 4,
                                  &screen[size_t((y + r) * W + x)]);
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

std::vector<std::string> everything;  // all that is ever said, in every language

// The classic picture without speech, for whoever draws it himself: the strip as in the frame
// art, no line to the speaker, everything else as on the game's screen.
struct Silence {
    Widescreen narrow, wide;
    const Picture& art;
    int frames = 0, lines = 0, erased = 0, line = 0, others = 0, extra = 0;
    explicit Silence(const Picture& a) : narrow(a), wide(a), art(a) {}
    void see(Machine& m, const Bytes8& screen, const std::vector<int16_t>& speech) {
        const Widescreen::Without without{false, false, true};
        narrow.prepare(m, screen.data(), W, 1.0f / 60, {}, speech);
        wide.prepare(m, screen.data(), 384, 1.0f / 60, {}, speech);
        if (!narrow.liveView() || !wide.liveView()) return;
        ++frames;
        others += narrow.onTop().boxOf(true).w != 0 || wide.onTop().boxOf(true).w != 0;
        Bytes8 out(size_t(W) * H), usual(out);
        if (!speech.empty() && frames % 50 == 0) {  // something else the game might draw there stays
            Bytes8 more = screen;
            const size_t places[] = {3 * W + 150, 6 * W + 190, 9 * W + 230, 100 * W + 200};
            for (const size_t at : places) more[at] = uint8_t(screen[at] == 200 ? 201 : 200);
            narrow.prepare(m, more.data(), W, 1.0f / 60, {}, speech);
            narrow.paint(m, more.data(), out.data(), without);
            bool kept = true;
            for (const size_t at : places) kept &= out[at] == more[at] && narrow.onTop().over(true)[at] == more[at];
            check(kept && std::count_if(narrow.onTop().over(true).begin(), narrow.onTop().over(true).end(),
                                        [](int16_t c) { return c >= 0; }) == 4,
                  "what else is over the bubble stays, and only that");
            narrow.prepare(m, screen.data(), W, 1.0f / 60, {}, speech);
            ++extra;
        }
        narrow.paint(m, screen.data(), usual.data());
        check(usual == screen, "with speech: the game's screen");
        narrow.paint(m, screen.data(), out.data(), without);
        for (int y = 0; y < 16; ++y)
            check(std::equal(&out[size_t(y * W + 64)], &out[size_t(y * W + 64)] + 256, &art.pixels[size_t(y * W + 64)]),
                  "without it: the strip of the frame art");
        // 0080:4C6F: columns of 11h from the top of the view, halving away from his middle.
        std::vector<bool> beam(size_t(W) * H);
        const auto& snap = m.viewSnapshot();
        const bool marked = snap.marker >= 0 && snap.marker < int(snap.chars.size()) &&
            snap.chars[size_t(snap.marker)].inView;
        if (marked) {
            ++lines;
            const auto& c = snap.chars[size_t(snap.marker)];  // placed as 0080:5A17 does
            const int rx = c.wx - snap.camX * 8, ry = c.wy - snap.camY * 8;
            const int px = 64 + (60 + rx - ry) * 2, py = 20 + rx + ry - c.height;
            for (int k = -8; k <= 8; ++k)
                for (int y = 0; y <= py >> std::abs(k); ++y)
                    if (px + 8 + k < W && 16 + y < H) beam[size_t((16 + y) * W + px + 8 + k)] = true;
        }
        for (int y = 16; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const size_t k = size_t(y * W + x);
                line += beam[k] && screen[k] == 0x11;
                if (out[k] == screen[k]) continue;
                ++erased;
                check(beam[k] && screen[k] == 0x11, "without it: only the line is gone from the view");
            }
    }
};

struct Counts { int messages = 0, wordings = 0, cut = 0, longest = 0; };

struct Game {
    Machine* m = nullptr;
    PointerLifter lifter;
    SpeechWatch watch;
    std::unique_ptr<StoryPictures> stories;
    const Picture* story = nullptr;  // on the screen
    Speech last;
    Bytes8 screen;
    int frames = 0;

    void look() {
        const uint32_t icons = farPtr(*m, 0x2172);
        screen.assign(m->vram(), m->vram() + W * H);
        lifter.lift(m->memory() + 0x800, icons ? m->memory() + icons : nullptr, screen.data());
        story = stories->look(m->memory(), screen.data());
        last = watch.look(m->memory(), screen.data(), story ? story->pixels.data() : nullptr);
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
            everything.push_back(s.words);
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

// Until the game has drawn its view anew, twice.
void letItDraw(Game& g) {
    const uint32_t from = g.m->viewSnapshot().serial;
    for (int k = 0; k < 2000000 && g.m->viewSnapshot().serial < from + 2; ++k) g.m->poll(g.m->cpu());
    check(g.m->viewSnapshot().serial >= from + 2, "the game goes on");
    g.look();
}

// Action 11 takes a character off the map: rules do that to who has just cried out.
void removed(Game& g) {
    Machine& m = *g.m;
    const int who = int(m.ds16(0x0004));  // Robin, who is in the view
    auto tip = [&] { return speakerTip(m.viewSnapshot(), nullptr, g.last.speaker, 0, 0, m.memory(), false); };
    m.setByte(0x801B, uint8_t(who));
    m.setByte(0x801C, 0);
    m.cpu().ax = 270;
    m.cpu().cx = 0;
    call(m, recomp::f_837c);
    letItDraw(g);
    check(g.last.shown && g.last.speaker == who && tip().shown, "Robin speaks, and is there");
    if (!operand(m, uint16_t(who))) return check(false, "an operand for the removal");
    const uint16_t x = m.ds16(uint16_t(0x09 + 2 * who)), y = m.ds16(uint16_t(0x59 + 2 * who));
    // Where the random play left him somebody may carry him, and would put him back.
    const uint16_t mountAt = uint16_t(0xF9 + who);
    const uint8_t mount = m.ds8(mountAt);
    m.setByte(mountAt, 0xFF);
    call(m, recomp::f_728d);
    check(m.ds16(uint16_t(0x09 + 2 * who)) == 0xFFFF, "he is removed");
    letItDraw(g);
    check(g.last.shown && g.last.speaker == who && !tip().shown, "his words stay, but nobody is there to point at");
    for (int k = 0; k < 2; ++k) {
        m.setByte(uint16_t(0x09 + 2 * who + k), uint8_t(x >> 8 * k));
        m.setByte(uint16_t(0x59 + 2 * who + k), uint8_t(y >> 8 * k));
    }
    m.setByte(mountAt, mount);
}

// Rules files gone bad: whatever the pointers and the text say, nothing outside the memory is read.
void damaged(Game& g) {
    const Bytes8 mem(g.m->memory(), g.m->memory() + 0x110000);  // exactly as large: ASan sees more
    auto put = [](Bytes8& b, int at, int value) {
        b[0x800 + size_t(at)] = uint8_t(value);
        b[0x801 + size_t(at)] = uint8_t(value >> 8);
    };
    auto far = [&](Bytes8& b, int at, int segment, int offset) { put(b, at, offset); put(b, at + 2, segment); };
    auto all = [&](Bytes8& b) {
        size_t most = 0;
        for (const int k : {0, 41, 200, 0x7FFF, 0xFFFF})
            for (const std::string& words : speechformat::wordings(b.data(), k)) most = std::max(most, words.size());
        const Bytes8 screen(size_t(W) * H, 0x11);
        SpeechWatch watch;
        b[0x801D + 0x800] = 9;
        for (int k = 0; k < 2; ++k) watch.look(b.data(), screen.data());
        speechformat::drawn(b.data(), "Turnip!");
        return most;
    };
    for (const int at : {0x217E, 0x217A, 0x2196, 0x215E}) {
        Bytes8 b = mem;
        put(b, 0x2182, 0xFFFF);
        far(b, at, 0xFFFF, 0xFFFF);
        check(all(b) <= 2000, "a far pointer to the end of the memory");
        far(b, at, 0xFFFF, 0xF000);
        check(all(b) <= 2000, "a far pointer near it");
    }
    Bytes8 b = mem;  // words of the list without an end
    put(b, 0x801F, 0x9000);
    std::fill(b.begin() + 0x800 + 0x9000, b.begin() + 0x800 + 0xFFFF, uint8_t('x'));
    check(all(b) <= 2000, "a packed word is never longer than the buffer by much");
    b = mem;  // text without an end
    std::fill(b.begin() + farPtr(*g.m, 0x217A), b.begin() + 0xA0000, uint8_t(0xFF));
    check(all(b) <= 2000, "a text without an end");
    std::fill(b.begin() + farPtr(*g.m, 0x217A), b.begin() + 0xA0000, uint8_t('['));
    check(all(b) <= 2000 && speechformat::wordings(b.data(), 0).size() <= 40, "nothing but brackets");
    // Words without letters: reading ends all the same, in the text and in the list of words.
    const auto at0 = farPtr(*g.m, 0x217A) + (mem[farPtr(*g.m, 0x217E)] | mem[farPtr(*g.m, 0x217E) + 1] << 8);
    for (const size_t far : {size_t(500), size_t(5000)}) {
        b = mem;
        put(b, 0x801F, 0x9000);
        std::fill_n(b.begin() + 0x800 + 0x9000, 0x6000, uint8_t('|'));
        std::fill_n(b.begin() + at0, far, uint8_t(0xFF));
        b[at0 + far] = 'x';
        b[at0 + far + 1] = 0;
        const auto text = speechformat::wordings(b.data(), 0);
        check(text.size() == 1 && text[0] == (far < 1000 ? "x" : ""), "a text of nothing but empty words");
        std::fill_n(b.begin() + 0x800 + 0x9000, far, uint8_t('y'));
        b[0x800 + 0x9000 + far + 1] = 'z';
        b[at0] = 0xFE;
        b[at0 + 1] = 0;
        const auto word = speechformat::wordings(b.data(), 0);
        check(word.size() == 1 && word[0] == (far < 1000 ? "z" : ""), "a list whose first word has no end");
    }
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
    auto told = [&](int message, size_t wording) {  // what the rules file has
        const auto all = speechformat::wordings(m.memory(), message);
        return wording < all.size() ? speechText(all[wording]) : "no such message";
    };
    say(43, 3);
    check(g.last.shown && g.last.words == told(43, 0) && g.last.speaker == 3, "a speech and who says it");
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
    check(g.last.shown && g.last.words == told(41, 2), "words whose buffer has a number by now");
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
    check(g.last.shown && g.last.words == told(5, 0), "the next speech shows");
    check(g.last.serial > serial + 1, "each has a number of its own");
    removed(g);
    say(5, 3);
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

// What the rules say over their pictures, by the numbers of the messages (tools/rulesdis.py: action 84 after 83).
struct Captions { const char* picture; std::vector<int> messages; };
std::vector<Captions> captionsOf(char language) {
    struct Numbers { int hanged, end, gift, runes, remorse, won, girl; };
    const Numbers n = language == 'E'   ? Numbers{355, 81, 165, 206, 335, 342, 352}
                      : language == 'F' ? Numbers{361, 81, 167, 208, 341, 348, 358}
                      : language == 'G' ? Numbers{367, 83, 171, 212, 347, 354, 364}
                                        : Numbers{365, 82, 171, 212, 345, 352, 362};
    std::vector<int> druid{n.gift, n.gift + 1, n.gift + 2};
    for (int k = 0; k < 18; ++k) druid.push_back(n.runes + k);
    const std::vector<int> end{n.end, n.end + 1, n.end + 2};
    std::vector<int> gallows = end, dying = end;
    gallows.push_back(n.hanged);
    dying.push_back(n.remorse);
    return {{"WIZARD.GFX", druid}, {"GALLOWS.GFX", gallows}, {"DYING.GFX", dying},
            {"WON1.GFX", {n.won, n.won + 1}}, {"WON2.GFX", {n.girl}}};
}

std::map<std::string, std::set<std::string>> captioned;  // all that is said over each picture, in every language

// Every frame from a picture's coming to its going, also those in the middle of a fade or of the
// printing: without its caption the strip is what the picture's file has, and the rest what the
// screen has, where the druid's mouth moves. At any width.
struct Uncaptioned {
    Widescreen narrow, wide;
    int frames = 0, dark = 0, partly = 0, blinks = 0, moved = 0;
    std::string words;  // shown before
    bool lit = false;   // the picture was seen, and since then the screen wasn't black
    explicit Uncaptioned(const Picture& art) : narrow(art), wide(art) {}
    void see(Game& g) {
        Machine& m = *g.m;
        const Palette now = m.palette();
        // On a black screen the next one is drawn, piece by piece.
        if (std::all_of(now.rgb.begin(), now.rgb.end(), [](uint8_t c) { return c == 0; })) {
            words.clear();
            lit = false;
            return;
        }
        check(!lit || g.story, "a picture is known in every frame of it");
        lit = g.story != nullptr;
        if (!g.story) return;
        ++frames;
        const Bytes8& file = g.story->pixels;
        const std::vector<int16_t>& speech = g.watch.pixels();
        dark += now.rgb != g.story->palette.rgb;
        partly += !speech.empty() && !(g.last.shown && stripIs(m, g.screen, g.last));
        blinks += !words.empty() && !g.last.shown;
        words = g.last.shown ? g.last.words : "";
        moved += !std::equal(file.begin() + STRIP_H * W, file.end(), g.screen.begin() + STRIP_H * W);
        for (const int width : {W, 384}) {
            Widescreen& w = width == W ? narrow : wide;
            w.prepare(m, g.screen.data(), width, 1.0f / 60, {}, speech, file.data());
            Bytes8 with(size_t(width) * H), without(with);
            w.paint(m, g.screen.data(), with.data());
            w.paint(m, g.screen.data(), without.data(), {false, false, true});
            const int left = (width - W) / 2;
            bool usual = !w.liveView(), whole = true;
            for (int y = 0; y < H; ++y) {
                usual &= std::equal(&g.screen[size_t(y * W)], &g.screen[size_t(y * W)] + W,
                                    &with[size_t(y * width + left)]);
                const Bytes8& from = y < STRIP_H ? file : g.screen;
                whole &= std::equal(&from[size_t(y * W)], &from[size_t(y * W)] + W,
                                    &without[size_t(y * width + left)]);
            }
            check(usual, "a picture with its caption: the game's screen");
            check(whole, "without it: the whole picture");
        }
    }
};

// Point ES:DI at the operands of the druid's action 88: number 0, at 164, 52, icons 87, 88 ...
bool mouth(Machine& m) {
    constexpr int WORDS[] = {88, 0, 164, 52, 87};
    for (const int list : {0x2188, 0x218C}) {
        const uint32_t rules = farPtr(m, list);
        for (uint32_t k = 0; k < 0xFF00; k += 2) {
            bool same = true;
            for (uint32_t w = 0; w < 5 && same; ++w)
                same = (m.memory()[rules + k + 2 * w] | m.memory()[rules + k + 2 * w + 1] << 8) == WORDS[w];
            if (!same) continue;
            m.cpu().es = uint16_t(rules >> 4);
            m.cpu().di = uint16_t((rules & 15) + k + 2);
            return true;
        }
    }
    return false;
}

// He speaks: his mouth moves under the caption, as while action 85 waits.
void mouthMoves(Game& g, Uncaptioned& seen, const std::string& what) {
    Machine& m = *g.m;
    std::set<Bytes8> looks;
    const int before = seen.moved;
    for (int k = 0; k < 8; ++k) {
        m.setByte(0x2204, uint8_t(m.ds8(0x2204) + 1));
        call(m, recomp::f_7db4);
        g.look();
        check(g.story && g.last.shown, what + ": the picture and its caption are known while his mouth moves");
        seen.see(g);
        looks.insert(Bytes8(g.screen.begin() + STRIP_H * W, g.screen.end()));
    }
    check(looks.size() >= 3 && seen.moved > before, what + ": his mouth moved");
}

// Files that can't be read, or aren't what the screen shows.
void unread(Machine& m, const Bytes8& screen, const Picture& other) {
    logged.clear();
    int loads = 0;
    const uint8_t* const mem = m.memory();
    StoryPictures throws([&](const std::string&) -> Picture { ++loads; throw std::runtime_error("no such file"); });
    StoryPictures empty([&](const std::string&) { return Picture(); });
    for (int k = 0; k < 3; ++k)
        check(!throws.look(mem, screen.data()) && throws.name().empty() && !empty.look(mem, screen.data()) &&
                  empty.name().empty(), "no file, no picture");
    check(loads == 1 && logged.size() == 2 && logged[0].find("WIZARD.GFX") != std::string::npos,
          "one try, and one line in the log each");
    logged.clear();
    StoryPictures wrong([&](const std::string&) { return other; });
    check(!wrong.look(mem, screen.data()) && wrong.name().empty() && logged.empty(), "another picture: not this one");
    // One without captions is nobody's loss. The name is the game's, of the picture loaded last.
    Bytes8 copy(mem, mem + 0x110000);
    const std::string title = "TITLE.GFX";
    std::copy_n(title.c_str(), title.size() + 1, copy.begin() + 0x800 + 0x546D);
    check(!empty.look(copy.data(), screen.data()) && logged.empty(), "no line about a picture without captions");
    std::fill_n(copy.begin() + 0x800 + 0x546D, 16, uint8_t('A'));
    check(!wrong.look(copy.data(), screen.data()) && logged.empty(), "a name without an end");
}

void pictures(Game& g, const Picture& other, char language, Uncaptioned& seen, bool& on) {
    Machine& m = *g.m;
    auto message = [&](const std::string& name) {
        for (int k = 0; k < speechformat::messages(m.memory()); ++k)
            if (const auto all = speechformat::wordings(m.memory(), k); !all.empty() && all[0] == name) return k;
        return -1;
    };
    for (const Captions& c : captionsOf(language)) {
        const std::string name = std::string(1, language) + " " + c.picture;
        const int number = message(c.picture);
        if (number < 0 || !operand(m, uint16_t(number))) return check(false, name + ": its message");
        on = true;
        call(m, recomp::f_7caa);  // action 83
        g.look();
        check(g.story && g.stories->name() == c.picture, name + ": known on the screen");
        check(!g.last.shown && g.watch.pixels().empty(), name + ": nothing said yet");
        const bool druid = std::string(c.picture) == "WIZARD.GFX";
        if (druid) {
            unread(m, g.screen, other);
            if (!mouth(m)) return check(false, name + ": the operands for his mouth");
            call(m, recomp::f_7e08);  // action 88
        }
        for (const int k : c.messages) {
            // Each wording once: action 84 takes one at random.
            for (const std::string& glyphs : speechformat::wordings(m.memory(), k))
                captioned[c.picture].insert(speechText(glyphs));
            for (int tries = 0; tries < 3; ++tries) {
                if (!operand(m, uint16_t(k))) return check(false, name + ": an operand for its caption");
                call(m, recomp::f_7cd7);
                g.look();
                seen.see(g);
                const std::string what = name + " " + std::to_string(k);
                check(g.last.shown && captioned[c.picture].count(g.last.words) == 1, what + ": " + g.last.words);
                checkScreen(m, g.screen, g.last, what);
                if (druid) mouthMoves(g, seen, what);
            }
        }
        call(m, recomp::f_7d3b);  // action 86: back to the view
        on = false;
        g.look();
        check(!g.last.shown && !g.story && g.stories->name().empty() && stripClean(m, g.screen),
              name + ": nothing left of it");
        m.cpu().ax = 5;
        m.cpu().cx = 0;
        call(m, recomp::f_837c);
        letItDraw(g);
        check(g.last.shown && stripIs(m, g.screen, g.last), name + ": and speech goes on after it");
    }
}

void run(const char* data, char language, bool natural) {
    const DataDir dir(data);
    Game g;
    SimClock clock;
    const Picture art = loadPicture(dir, "SCREEN.GFX");
    Silence silence(art);
    Uncaptioned uncaptioned(art);
    bool picture = false;  // one of the rules' is up
    g.stories = std::make_unique<StoryPictures>([&](const std::string& name) { return loadPicture(dir, name); });
    recomp::MachineOptions options;
    options.sound = false;
    options.clock = &clock;
    int live = 0, wrong = 0, worst = 0, lag = 0, speeches = 0, halfway = 0, blinks = 0, midway = 0, leftovers = 0,
        halves = 0;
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
        if (printing || (isLive && !testing)) {
            const int n = unexplained(m, g.screen, g.watch.pixels());
            leftovers += n > 0;
            check(n == 0, "every pixel of the strip is its own or speech");
            halves += !g.watch.pixels().empty() && (!g.last.shown || !stripIs(m, g.screen, g.last));
        }
        if (printing) {
            if (before.shown && !g.last.shown) ++blinks;
            midway += g.last.shown && g.last.lines == before.lines && !stripIs(m, g.screen, before);
        }
        if (picture) uncaptioned.see(g);
        if (natural && !testing) silence.see(m, g.screen, g.watch.pixels());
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
        std::printf("%c: %d messages, %d wordings, %d cut by the game, the longest has %d letters\n", language,
                    n.messages, n.wordings, n.cut, n.longest);
        check(n.messages > 370 && n.wordings > 600, "all of them were seen");
        clock.step = 400;
        pictures(g, art, language, uncaptioned, picture);
        clock.step = 5;
        std::printf("%c: %d frames of pictures, %d in a fade, %d with half a caption\n", language, uncaptioned.frames,
                    uncaptioned.dark, uncaptioned.partly);
        check(uncaptioned.dark > 20 && uncaptioned.partly > 5, "frames fell into fades and printing");
        check(uncaptioned.blinks == 0, "no caption goes before the picture does");
        if (natural) interruptions(g);
        if (natural) damaged(g);
        m.requestQuit();
    });
    machine.run();
    std::printf("%c: %d frames fell into the middle of printing; %d without speech\n", language, midway, blinks);
    check(midway > 20 && blinks == 0, "nothing flickers while one speech follows another");
    std::printf("%c: %d frames with half a bubble, %d with pixels of it untold\n", language, halves, leftovers);
    if (!natural) return;
    std::printf("%d live frames, %d speeches of %zu characters; wrong in %d frames, %d at a stretch, "
                "%d of them halfway\n", live, speeches, speakers.size(), wrong, worst, halfway);
    std::printf("left out in %d frames, %d with a line to the speaker: %d of its %d pixels changed\n", silence.frames,
                silence.lines, silence.erased, silence.line);
    check(silence.extra > 50, "something else was put over the bubble");
    check(silence.others <= 3, "nothing on top but speech, except as the game copies its view");
    check(silence.lines > 500 && silence.erased * 10 > silence.line * 9, "the line was there, and is gone");
    check(speeches >= 40 && speakers.size() >= 8, "enough was said");
    check(worst <= 1, "it comes and goes with the game's, within a frame");
}

// ---- on the scroll ----

bool apart(const UiRect& a, const UiRect& b) {
    return a.x >= b.x + b.w || b.x >= a.x + a.w || a.y >= b.y + b.h || b.y >= a.y + a.h;
}

struct Scroll {
    std::unique_ptr<UiFont> font;
    std::map<std::pair<std::string, int>, int> known;
    UiMeasure measure = [this](const std::string& words, int size) {
        const auto [at, fresh] = known.try_emplace({words, size});
        if (fresh) at->second = font->width(words, size);
        return at->second;
    };
};

// How tall a word is as drawn, from its baseline up.
int tall(const UiFont& font, const std::string& words, int size) { return -font.draw(words, size).top; }

// Everything about one scroll that must hold wherever it is.
void checkScroll(Scroll& f, const SpeechLook& look, const std::string& words, const SpeechRoom& room,
                 const std::string& what, size_t most = 3) {
    std::string all;
    int longest = 0;
    for (const std::string& line : look.lines) {
        all += (all.empty() ? "" : " ") + line;
        longest = std::max(longest, f.measure(line, look.size));
    }
    std::string single;  // some have two spaces after a stop
    for (const char c : words)
        if (c != ' ' || single.empty() || single.back() != ' ') single += c;
    check(all == single, what + ": all the words");
    check(look.lines.size() <= most, what + ": not too many lines");
    const UiRect whole = look.whole();
    check(longest + 60 <= look.sheet.w, what + ": the words on the sheet");
    check(whole.x >= room.left && whole.x + whole.w <= room.canvasW, what + ": clear of the panel and the edge");
    check(room.calendar.w == 0 || apart(whole, room.calendar), what + ": clear of the calendar");
    check(whole.y >= 0 && whole.y + whole.h <= 480, what + ": near the top");
    check(look.tail.h == 0 || (look.tail.h >= 30 && look.tail.x >= look.sheet.x &&
                               look.tail.x + look.tail.w <= look.sheet.x + look.sheet.w),
          what + ": the tail hangs from the sheet");
    check(look.tail.h == 0 || room.calendar.w == 0 || apart(look.tail, room.calendar),
          what + ": the tail clear of the calendar");
}

SpeechRoom roomAt(Scroll& f, int width, bool panel, const char* date = "Year 12   Autumn   Day 135") {
    SpeechRoom room;
    room.canvasW = width * 5;
    room.left = panel ? SPEECH_LEFT_PANEL : SPEECH_LEFT_FREE;
    if (!date) return room;
    const int w = f.measure(date, 42) + 96;  // addCalendar's, with its shadow
    room.calendar = {room.canvasW - 30 - w - 10, 20, w + 20, 86};
    return room;
}

// The letters are the right ones: a word for each of the game's accented glyphs.
void accents() {
    for (const char* const word :
         {"ch\xC3\xA2" "teau", "Kr\xC3\xA4" "fte", "le\xC3\xA7on", "\xC3\x87" "a va", "P\xC3\xA8re", "fatigu\xC3\xA9",
          "cos\xC3\xAC", "Ta\xC3\xAF" "aut", "Andr\xC3\xB2", "bient\xC3\xB4t", "pl\xC3\xB6tzlich", "pi\xC3\xB9",
          "f\xC3\xBCr", "Wei\xC3\x9Ft", "m\xC3\xAAme", "pla\xC3\xAEt", "br\xC3\xBBl\xC3\xA9", "citt\xC3\xA0",
          "h\xC3\xAD" "er \xC3\xBE\xC3\xA6t", "\xC3\xB0" "e "})
        check(std::any_of(everything.begin(), everything.end(),
                          [&](const std::string& s) { return s.find(word) != std::string::npos; }),
              std::string("somebody says ") + word);
}

// Where the tail points, for a speaker made up.
void tips() {
    recomp::ViewSnapshot s;
    s.camX = 20;
    s.camY = 30;
    s.chars.resize(3);
    const std::vector<uint8_t> mem(0x110000);  // no sprites: nothing to centre
    s.chars[1].wx = 24 * 8 + 4;
    s.chars[1].wy = 34 * 8 + 4;
    s.chars[1].inView = true;
    s.chars[2] = s.chars[1];
    s.chars[2].inView = false;  // beyond the game's own view
    auto tip = [&](int who, bool own = true) {
        const std::vector<CharPose> poses = restPoses(s);
        return speakerTip(s, own ? &poses : nullptr, who, 1000, 96, mem.data(), own);
    };
    for (const bool own : {true, false}) {
        const SpeechTip t = tip(1, own);
        check(t.shown && t.x == 1000 + (120 + 8) * 5 && t.y == 96 + (20 + 72) * 6, "the tip above his middle");
    }
    check(tip(2).shown && !tip(2, false).shown, "somebody beyond the game's view: only where he is drawn");
    check(!tip(-1).shown && !tip(3).shown, "nobody, or no such character");
    // 0080:728D takes a character off the map.
    s.chars[1].wx = s.chars[1].wy = 0xFFFF;
    check(!tip(1).shown && !tip(1, false).shown, "no tip at a speaker who was removed");
}

void scrolls(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::string why;
    Scroll f;
    f.font = UiFont::load(std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {}), why);
    check(bool(f.font), std::string("the font: ") + path + " " + why);
    if (!f.font) return;
    // The game's letters: capitals and l 7 pixels, small ones 5, each 6 canvas pixels.
    // Ours are smaller, so as not to hide too much. (At 1280 x 800 all are drawn at two thirds.)
    const int capital = tall(*f.font, "H", SPEECH_SIZE), small = tall(*f.font, "x", SPEECH_SIZE);
    std::printf("capitals %d, small letters %d canvas pixels tall; the game's 42 and 30\n", capital, small);
    check(capital * 5 >= 42 * 4 && small * 5 >= 30 * 4, "letters at least four fifths as tall as the game's");

    std::sort(everything.begin(), everything.end());
    everything.erase(std::unique(everything.begin(), everything.end()), everything.end());
    check(everything.size() > 2000, "every language is there");
    std::map<int, int> sizes;
    int below = 0, count = 0;
    auto one = [&](const std::string& words, int width, bool panel, bool calendar) {
        const SpeechRoom room = roomAt(f, width, panel, calendar ? "Year 12   Autumn   Day 135" : nullptr);
        SpeechPlace place;
        const SpeechLook& look = place.place(words, 3, 1, room, {}, f.measure);
        ++count;
        ++sizes[look.size];
        below += look.below;
        checkScroll(f, look, words, room, std::to_string(width) + (panel ? " mouse: " : " pad: ") + words);
    };
    for (const int width : {320, 384, 426, 640})
        for (const bool panel : {true, false})
            for (const std::string& words : everything) {
                one(words, width, panel, true);
                if (width == 320) one(words, width, panel, false);
            }
    // Over a picture: on it, at any width, clear of the faces (of the picture's own pixels).
    const std::map<std::string, UiRect> faces = {{"WIZARD.GFX", {148, 20, 48, 57}}, {"GALLOWS.GFX", {172, 10, 72, 134}},
                                                 {"DYING.GFX", {33, 20, 135, 34}}, {"WON1.GFX", {88, 6, 50, 48}},
                                                 {"WON2.GFX", {38, 33, 115, 62}}};
    std::map<size_t, int> tall3;
    std::map<std::pair<int, int>, int> besides;  // the druid's, by width and size of letters
    for (const auto& [picture, face] : faces) {
        const CaptionSpot* const spot = captionSpot(picture);
        check(spot != nullptr, picture + ": has a place for captions");
        auto over = [&](const std::string& words, int width, bool its) {
            const int left = (width - W) / 2 * SX;
            SpeechPlace place;
            const SpeechLook look = place.caption(words, 1, picture, left, f.measure);
            const bool beside = spot->to > 0;  // the druid's, left of his head
            SpeechRoom room;
            room.left = (beside ? 0 : left) + SPEECH_LEFT_FREE;
            room.canvasW = left + (beside ? spot->to * SX : W * SX - SPEECH_LEFT_FREE);
            const std::string what = std::to_string(width) + " " + picture + ": " + words;
            const UiRect whole = look.whole();
            SpeechLook top = look;  // at the bottom it is the same scroll
            top.sheet.y = 10;
            top.tail = UiRect();
            checkScroll(f, top, words, room, what, beside ? 4 : 3);
            if (!beside) check(look.size == SPEECH_SIZE, what + ": never smaller letters");
            check(whole.y >= 0 && whole.y + whole.h <= H * SY, what + ": on the picture");
            if (!its) return;
            ++tall3[look.lines.size()];
            if (beside) {
                ++besides[{width, look.size}];
                check(look.size >= (width < 384 ? 48 : SPEECH_SIZE),
                      what + ": letters as large as elsewhere, or nearly");
                check(look.size == SPEECH_SIZE || look.lines.size() == 4, what + ": smaller ones only on four lines");
            }
            const UiRect canvas{left + face.x * SX, face.y * SY, face.w * SX, face.h * SY};
            const UiRect swept{look.tail.x, look.tail.y, look.tail.w / 2 + look.lean, look.tail.h};  // to its point
            check(apart(whole, canvas) && (look.tail.h == 0 || apart(swept, canvas)), what + ": clear of a face");
            check((look.tail.h > 0) == (picture == "WIZARD.GFX"), what + ": a tail to the druid only");
            if (look.tail.h > 0)
                check(look.tail.x + look.tail.w / 2 + look.lean == left + spot->tip.x * SX && look.lean > 0 &&
                          look.tail.y + look.tail.h == spot->tip.y * SY && look.tail.h >= 40 &&
                          look.tail.x >= look.sheet.x && look.tail.x + look.tail.w <= look.sheet.x + look.sheet.w,
                      what + ": the tail from the sheet to beside his mouth");
        };
        check(!captioned[picture].empty(), picture + ": something is said over it");
        for (const int width : {320, 322, 336, 350, 384, 398, 426, 460, 500, 560, 600, 640})
            for (const std::string& words : captioned[picture]) over(words, width, true);
        for (const std::string& words : everything) over(words, 384, false);  // whatever a rule may say there
    }
    check(!captionSpot("PAUSE.GFX") && !captionSpot(""), "no captions on other screens");
    std::printf("captions of 1 to 4 lines: %d, %d, %d, %d; the druid's at 320, letters of size", tall3[1],
                tall3[2], tall3[3], tall3[4]);
    for (const auto& [at, n] : besides)
        if (at.first == 320) std::printf(" %d: %d", at.second, n);
    std::printf("\n");
    {  // from the picture to the view and back: each finds its own place
        SpeechPlace place;
        const std::string words = "Turnip!";
        const SpeechRoom room = roomAt(f, 384, true);
        const int live = place.place(words, 3, 1, room, {}, f.measure).sheet.x;
        const UiRect dying = place.caption(words, 1, "DYING.GFX", 160, f.measure).sheet;
        check(dying.y > 1000 && place.caption(words, 1, "WON2.GFX", 160, f.measure).sheet.y == 10, "another picture");
        const SpeechLook& back = place.place(words, 3, 1, room, {}, f.measure);
        check(back.sheet.x == live && back.sheet.y == 10 && back.tail.h == 0, "and back to the view");
        const int aside = place.place(words, 3, 1, room, {true, 420, 900}, f.measure).sheet.x;
        check(aside < live && place.place(words, 3, 1, room, {}, f.measure).sheet.x == aside, "where it stays again");
    }

    std::vector<std::string> longest = everything;
    std::sort(longest.begin(), longest.end(), [&](const std::string& a, const std::string& b) {
        return f.measure(a, 69) > f.measure(b, 69);
    });
    longest.resize(40);
    for (int width = 320; width <= 640; ++width)
        for (const bool panel : {true, false})
            for (const std::string& words : longest) one(words, width, panel, true);
    std::printf("%d scrolls, %d of them below the calendar; letters of size", count, below);
    for (const auto& [size, n] : sizes) std::printf(" %d: %d", size, n);
    std::printf("\n");
    check(sizes[SPEECH_SIZE] == count, "never smaller letters");
    {  // but a text longer than any still fits
        const std::string much = longest[0] + " " + longest[1];
        SpeechPlace place;
        const SpeechLook& look = place.place(much, 3, 1, roomAt(f, 320, true), {}, f.measure);
        checkScroll(f, look, much, roomAt(f, 320, true), "two long ones together");
        check(look.size < SPEECH_SIZE && look.size > 24, "two long ones together: smaller letters");
    }

    // Speakers everywhere, also at each edge and under the calendar.
    int reached = 0, asked = 0;
    for (const int width : {320, 384, 426, 640})
        for (const bool panel : {true, false}) {
            const SpeechRoom room = roomAt(f, width, panel);
            const int viewX = panel ? 64 + (width - 320) / 2 : (width - 256) / 2;  // of the game's own view
            for (const std::string& words : {std::string("Turnip!"), longest[0], longest[20]})
                for (int x = 0; x <= 224; x += 4)
                    for (const int y : {0, 40, 90, 150}) {
                        const SpeechTip tip{true, (viewX + x + 16) * 5, (16 + y) * 6};
                        SpeechPlace place;
                        const SpeechLook& look = place.place(words, 3, 1, room, tip, f.measure);
                        const std::string what = std::to_string(width) + (panel ? " mouse, " : " pad, ") +
                            std::to_string(x) + "," +
                                                 std::to_string(y) + ": " + words;
                        checkScroll(f, look, words, room, what);
                        const int bottom = look.sheet.y + look.sheet.h;
                        if (tip.y - bottom < 26) {
                            check(look.tail.h == 0, what + ": no tail so short");
                            continue;
                        }
                        ++asked;
                        const bool there = look.tail.h > 0 && std::abs(look.tail.x + 20 - tip.x) <= 36 &&
                                           look.tail.y + look.tail.h == tip.y;
                        reached += there;
                        check(there, what + ": the tail reaches him");
                    }
        }
    std::printf("the tail reaches the speaker in %d of %d places\n", reached, asked);

    // He walks from one side to the other: the tail stays with him, the scroll moves no more than
    // he does, and its words and height stay as they are.
    const SpeechRoom room = roomAt(f, 384, true);
    SpeechPlace walk;
    SpeechLook before = walk.place(longest[30], 3, 1, room, {true, 700, 900}, f.measure);
    for (int x = 700; x <= 1840; x += 4) {
        const SpeechLook now = walk.place(longest[30], 3, 1, room, {true, x, 900}, f.measure);
        check(std::abs(now.sheet.x - before.sheet.x) <= 4 && now.sheet.y == before.sheet.y && now.lines == before.lines,
              "the scroll follows evenly");
        checkScroll(f, now, longest[30], room, "walking");
        if (x < now.sheet.x + now.sheet.w)
            check(now.tail.h > 0 && std::abs(now.tail.x + 20 - x) <= 36, "and the tail with it");
        before = now;
    }
    // He is removed in the middle of it, or before the first frame: no tail, and the scroll in its place.
    const SpeechLook alone = walk.place(longest[30], 3, 1, room, {}, f.measure);
    check(alone.tail.h == 0 && alone.sheet.x == before.sheet.x && alone.sheet.y == before.sheet.y,
          "removed as he speaks");
    SpeechPlace never;
    const SpeechLook gone = never.place("Turnip!", 3, 1, room, {}, f.measure);
    check(gone.tail.h == 0 && std::abs(gone.sheet.x + gone.sheet.w / 2 - (room.left + room.canvasW) / 2) <= 1,
          "removed before the first frame: in the middle, without a tail");
    // A later date is longer; the scroll stays unless that would touch it.
    SpeechPlace dated;
    const SpeechLook first = dated.place("Turnip!", 3, 1, roomAt(f, 384, true, "Year 1   Spring   Day 9"),
                                         {true, 1000, 900}, f.measure);
    const SpeechLook later = dated.place("Turnip!", 3, 1, roomAt(f, 384, true, "Year 1   Spring   Day 10"),
                                         {true, 1000, 900}, f.measure);
    check(first.sheet.x == later.sheet.x, "a new day doesn't move the scroll");
    // To the pad and to another window.
    checkScroll(f, dated.place("Turnip!", 3, 1, roomAt(f, 384, false), {true, 1000, 900}, f.measure), "Turnip!",
                roomAt(f, 384, false), "to the pad");
    checkScroll(f, dated.place("Turnip!", 3, 1, roomAt(f, 320, true), {true, 1000, 900}, f.measure), "Turnip!",
                roomAt(f, 320, true), "to 4:3");
    // The list: tail, scroll, words, each centred.
    UiList list;
    const SpeechLook look = dated.place("Turnip!", 3, 1, roomAt(f, 384, true), {true, 1000, 900}, f.measure);
    addSpeech(list, look);
    check(list.size() == 3 && list[0].name == "tail" && list[1].name == "scroll" && list[1].kind == UiItem::Plate &&
              list[2].name == "Turnip!", "the tail under the scroll under the words");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: speech_test DATA [FONT]\n"), 2;
    for (const char language : {'E', 'F', 'G', 'I'}) run(argv[1], language, language == 'E');
    accents();
    tips();
    if (argc > 2 && *argv[2]) scrolls(argv[2]);
    else std::printf("SKIPPED: the scroll, without a font\n");
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
