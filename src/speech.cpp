#include "speech.h"

#include <algorithm>
#include <cstddef>

namespace rh {

namespace {

constexpr uint32_t DS = 0x800;  // the game's data segment, linear
constexpr uint32_t MEMORY = 0x110000;  // the machine's, all a far pointer can reach
// A sound file has at most 386 messages of 7 wordings of 134 letters: more is damaged data.
// LONGEST is of the letters, and of the bytes read for them: words can be empty.
constexpr size_t LONGEST = 1024;
constexpr int MOST_WORDINGS = 32, MOST_MESSAGES = 1024;
constexpr int FONT_SIZE = 256 * 32;
constexpr int MESSAGES = 0x2182, OFFSETS = 0x217E, TEXTS = 0x217A;  // of the rules file: count, far pointers
constexpr int FONT = 0x2196, STRIP = 0x215E;  // far pointers: its letters; the strip without speech
constexpr int STRIP_X = 66, STRIP_W = 252;
constexpr int BUBBLE_ROWS = 0x5176, BUBBLE_MIDDLE = 0xC0, BUBBLE_COLOUR = 0x11;
constexpr int LINES_X = 0x46;  // of a line of 61 letters
constexpr int MESSAGE = 0x7F76, BUFFER_AT = 0x7F78, SPEAKER = 0x801B, TIME_LEFT = 0x801D;
constexpr int WORDS = 0x801F, NUMBER = 0x8023;  // where the packed words are; a number for "@#"

int word(const uint8_t* mem, int at) { return mem[DS + uint32_t(at)] | mem[DS + uint32_t(at) + 1] << 8; }
uint32_t farPtr(const uint8_t* mem, int at) { return uint32_t(word(mem, at + 2)) * 16 + uint32_t(word(mem, at)); }
// What the far pointer `at` leads to, nullptr if there is none or not all `size` bytes are in the memory.
const uint8_t* block(const uint8_t* mem, int at, uint32_t size) {
    const uint32_t from = farPtr(mem, at);
    return from != 0 && from <= MEMORY && size <= MEMORY - from ? mem + from : nullptr;
}

// The byte `value` as the game's packed text means it, added to out, which gets no longer than LONGEST.
void unpack(const uint8_t* mem, uint8_t value, std::string& out) {
    if (value < 0x80) {
        out += char(value);
        return;
    }
    // FF is the first of a list of words and pieces of words, with '|' after each.
    const uint8_t* p = mem + DS + word(mem, WORDS);
    const uint8_t* const end = p + std::min<ptrdiff_t>(LONGEST, mem + DS + 0xFFFF - p);  // the list has 404 bytes
    for (int skip = 0xFF - value; skip > 0 && p < end; --skip)
        while (p < end && *p++ != speechformat::BREAK) {}
    while (p < end && *p != speechformat::BREAK && out.size() < LONGEST) out += char(*p++);
}

std::string bufferText(const uint8_t* mem) {
    const char* const at = reinterpret_cast<const char*>(mem + DS + BUFFER_AT);
    return std::string(at, std::find(at, at + speechformat::BUFFER, '\0'));
}

bool matches(const std::vector<int16_t>& pixels, const uint8_t* screen) {
    for (size_t k = 0; k < pixels.size(); ++k)
        if (pixels[k] >= 0 && pixels[k] != screen[k]) return false;
    return !pixels.empty();
}

// What is beneath the words, from column STRIP_X on.
struct Beneath {
    const uint8_t* at;
    int pitch;
};

// The strip has no speech on it at all.
bool stripClean(const Beneath& strip, const uint8_t* screen) {
    for (int y = 0; y < speechformat::STRIP_H; ++y)
        if (const uint8_t* const row = strip.at + y * strip.pitch;
            !std::equal(row, row + STRIP_W, screen + y * speechformat::SCREEN_W + STRIP_X)) return false;
    return true;
}

// The game is just drawing `b` over `a`, or taking `a` off: there is nothing but parts of
// those and the strip. Tells which pixels are speech; none if it is something else.
std::vector<int16_t> halfDrawn(const Beneath& strip, const uint8_t* screen, const std::vector<int16_t>& a,
                               const std::vector<int16_t>& b) {
    using namespace speechformat;
    std::vector<int16_t> seen(size_t(SCREEN_W) * STRIP_H, -1);
    bool any = false;
    for (size_t k = 0; k < seen.size(); ++k) {
        const int was = a.empty() ? -1 : a[k], is = b.empty() ? -1 : b[k];
        if (was < 0 && is < 0) continue;
        const int x = int(k) % SCREEN_W, y = int(k) / SCREEN_W;
        if (x >= STRIP_X && x < STRIP_X + STRIP_W && screen[k] == strip.at[y * strip.pitch + x - STRIP_X]) continue;
        if (screen[k] != is && screen[k] != was && screen[k] != BUBBLE_COLOUR) return {};
        seen[k] = screen[k];
        any = true;
    }
    if (!any) seen.clear();
    return seen;
}

}  // namespace

std::string speechText(const std::string& glyphs) {
    std::string out;
    for (const char c : glyphs) {
        const uint8_t g = uint8_t(c);
        if (g >= 32 && g < 127) {
            out += c;
            continue;
        }
        int letter = '?';  // in Latin-1
        switch (g) {
            case 0x01: letter = 0xE2; break;  // a circumflex
            case 0x02: letter = 0xE4; break;  // a umlaut
            case 0x04: letter = 0xE7; break;  // c cedilla
            case 0x05: letter = 0xC7; break;  // C cedilla
            case 0x06: letter = 0xE8; break;  // e grave
            case 0x07: letter = 0xE9; break;  // e acute
            case 0x0B: letter = 0xEC; break;  // i grave
            case 0x0C: letter = 0xEF; break;  // i diaeresis
            case 0x0D: letter = 0xF2; break;  // o grave
            case 0x0E: letter = 0xF4; break;  // o circumflex
            case 0x0F: letter = 0xF6; break;  // o umlaut
            case 0x10: letter = 0xF9; break;  // u grave
            case 0x11: letter = 0xFC; break;  // u umlaut
            case 0x12: letter = 0xDF; break;  // sharp s
            case 0x13: letter = 0xEA; break;  // e circumflex
            case 0x15: letter = 0xEE; break;  // i circumflex
            case 0x16: letter = 0xFB; break;  // u circumflex
            case 0x17: letter = 0xE0; break;  // a grave
            // The old priest's prayer to Herne, in Old English.
            case 0x1B: letter = 0xE6; break;  // ae, two glyphs wide
            case 0x1C: continue;              // its other half
            case 0x1D: letter = 0xFE; break;  // thorn
            case 0x1E: letter = 0xED; break;  // a long i; with a bar over it there, which Latin-1 has not
            case 0x1F: letter = 0xF0; break;  // eth
            default: break;
        }
        if (letter < 0x80) {
            out += char(letter);
        } else {
            out += char(0xC0 | letter >> 6);
            out += char(0x80 | (letter & 0x3F));
        }
    }
    return out;
}

namespace speechformat {

int messages(const uint8_t* mem) { return std::min(word(mem, MESSAGES), MOST_MESSAGES); }

std::vector<std::string> wordings(const uint8_t* mem, int message) {
    std::vector<std::string> all;
    if (message < 0 || message >= messages(mem)) return all;
    const uint8_t* const offsets = block(mem, OFFSETS, 2 * uint32_t(messages(mem)));
    const uint8_t* const texts = block(mem, TEXTS, 1);
    if (!offsets || !texts) return all;
    const uint8_t* const end = mem + MEMORY;
    const uint32_t offset = uint32_t(offsets[2 * message] | offsets[2 * message + 1] << 8);
    if (offset >= uint32_t(end - texts)) return all;
    const uint8_t* p = texts + offset;
    // As many '[' as there are further wordings; ']' after each but the last.
    int more = 0;
    for (; p < end && *p == '['; ++p) ++more;
    more = std::min(more, MOST_WORDINGS - 1);
    for (; more >= 0 && p < end; --more) {
        std::string glyphs;
        const uint8_t* const stop = p + std::min<ptrdiff_t>(LONGEST, end - p);
        while (p < stop && *p && *p != ']' && glyphs.size() < LONGEST) {
            if (*p != '@') {
                unpack(mem, *p++, glyphs);
                continue;
            }
            // "@#" is a number, "@" with anything else is left out. No message has either.
            if (++p == stop) break;
            if (*p == '#') glyphs += std::to_string(mem[DS + NUMBER]);
            if (*p) ++p;
        }
        all.push_back(std::move(glyphs));
        if (p < end && *p == ']') ++p;
        else break;  // the last one, or it is too long
    }
    return all;
}

std::string laidOut(std::string glyphs) {
    if (glyphs.size() >= size_t(BUFFER)) glyphs.resize(size_t(BUFFER - 1));  // 0080:823E
    // 0080:81F5: the 61st letter of a line begins the next one at the last space, or on
    // the second line ends it all. A BREAK already there would count too.
    int line = 0, letters = 0;
    for (size_t k = 0; k < glyphs.size(); ++k) {
        if (glyphs[k] == BREAK) {
            ++line;
            letters = 0;
        } else if (++letters > LINE) {
            if (line == 1) {
                glyphs.resize(k);
                break;
            }
            const size_t space = glyphs.rfind(' ', k);
            if (space == std::string::npos) break;  // the game would run on into other memory
            glyphs[space] = BREAK;
            ++line;
            letters = 0;
            k = space;
        }
    }
    return glyphs;
}

std::vector<int16_t> drawn(const uint8_t* mem, const std::string& laid) {
    std::vector<int16_t> out(size_t(SCREEN_W) * STRIP_H, -1);
    for (int y = 0; y < STRIP_H; ++y) {
        const int half = std::min(word(mem, BUBBLE_ROWS + 2 * y) / 2, BUBBLE_MIDDLE);
        std::fill_n(out.begin() + y * SCREEN_W + BUBBLE_MIDDLE - half,
                    std::min(2 * half, SCREEN_W - BUBBLE_MIDDLE + half), int16_t(BUBBLE_COLOUR));
    }
    const uint8_t* const font = block(mem, FONT, FONT_SIZE);
    if (!font) return out;
    const size_t first = std::min(laid.find(BREAK), laid.size());
    auto print = [&](size_t from, size_t to, int top) {
        int x = LINES_X + (LINE + 1 - int(to - from)) * 2;
        for (size_t k = from; k < to; ++k, x += 4)
            for (int y = 0; y < 8 && x >= 0 && x + 4 <= SCREEN_W; ++y)
                std::copy_n(font + uint8_t(laid[k]) * 32 + y * 4, 4, out.begin() + (top + y) * SCREEN_W + x);
    };
    const bool two = first < laid.size();
    print(0, first, two ? 0 : 4);
    if (two) print(first + 1, std::min(laid.find(BREAK, first + 1), laid.size()), 8);
    return out;
}

}  // namespace speechformat

void SpeechWatch::findCandidates(const uint8_t* mem) {
    using namespace speechformat;
    std::string buffer = bufferText(mem);
    const int message = word(mem, MESSAGE);
    if (!candidates_.empty() && message == message_ && buffer == candidates_[0].laid) return;
    message_ = message;
    candidates_.clear();
    candidates_.push_back({"", buffer, drawn(mem, buffer)});
    for (std::string& glyphs : wordings(mem, message)) {
        std::string laid = laidOut(glyphs);
        // The one in the buffer is found first, so it must know its words.
        if (laid == buffer && candidates_[0].whole.empty()) candidates_[0].whole = std::move(glyphs);
        else if (laid != buffer) candidates_.push_back({std::move(glyphs), laid, drawn(mem, laid)});
    }
}

// This one is on the screen: tell its words.
void SpeechWatch::adopt(const uint8_t* mem, const Text& text) {
    using namespace speechformat;
    pixels_ = text.pixels;
    std::string whole = text.whole;
    if (whole.empty()) {
        // Not of the message noted last: the game notes one that turns out empty too.
        whole = text.laid;
        std::replace(whole.begin(), whole.end(), BREAK, ' ');
        bool found = false;
        for (int k = 0; k < messages(mem) && !found; ++k)
            for (const std::string& glyphs : wordings(mem, k))
                if (laidOut(glyphs) == text.laid) {
                    whole = glyphs;
                    found = true;
                    break;
                }
    }
    std::string words = speechText(whole);
    // One Italian message has a space before its '[[', so the game takes them for letters.
    words.erase(std::remove(words.begin(), words.end(), '['), words.end());
    const size_t from = words.find_first_not_of(' '), to = words.find_last_not_of(' ');
    speech_.words = from == std::string::npos ? "" : words.substr(from, to - from + 1);
    speech_.lines.clear();
    for (size_t at = 0; at <= text.laid.size() && speech_.lines.size() < 2;) {
        const size_t end = std::min(text.laid.find(BREAK, at), text.laid.size());
        speech_.lines.push_back(speechText(text.laid.substr(at, end - at)));
        at = end + 1;
    }
    ++speech_.serial;
}

void SpeechWatch::reset() {
    const uint32_t serial = speech_.serial;
    *this = SpeechWatch();
    speech_.serial = serial;
}

// The words on the screen are known now, if they are all there.
bool SpeechWatch::find(const uint8_t* mem, const uint8_t* screen) {
    if (matches(pixels_, screen)) return true;
    findCandidates(mem);
    for (const Text& text : candidates_)
        if (matches(text.pixels, screen)) {
            adopt(mem, text);
            return true;
        }
    return false;
}

const Speech& SpeechWatch::look(const uint8_t* mem, const uint8_t* screen, const uint8_t* under) {
    const bool before = speech_.shown;
    speech_.shown = false;
    seen_.clear();
    const Beneath strip = under ? Beneath{under + STRIP_X, speechformat::SCREEN_W}
                                : Beneath{block(mem, STRIP, STRIP_W * speechformat::STRIP_H), STRIP_W};
    if (!strip.at || !block(mem, FONT, FONT_SIZE) || stripClean(strip, screen)) return speech_;
    // The time left is only part of the answer: a map or a picture takes the words
    // off the screen, and the time stands still.
    const bool timed = mem[DS + TIME_LEFT] != 0;
    const uint32_t serial = speech_.serial;
    if (!timed || !find(mem, screen)) {
        seen_ = halfDrawn(strip, screen, pixels_, timed ? candidates_[0].pixels : std::vector<int16_t>());
        speech_.shown = timed && before && !seen_.empty();
        return speech_;
    }
    seen_ = pixels_;
    speech_.shown = true;
    if (!before && serial == speech_.serial) ++speech_.serial;  // the same words said anew
    // Who speaks is noted before the words are drawn. With the same words again only that
    // changes, and is taken when it is seen twice.
    int speaker = word(mem, SPEAKER);
    if (speaker == 0xFFFF) speaker = -1;
    if (!before || serial != speech_.serial || speaker == newSpeaker_) speech_.speaker = speaker;
    newSpeaker_ = speaker;
    return speech_;
}

}  // namespace rh
