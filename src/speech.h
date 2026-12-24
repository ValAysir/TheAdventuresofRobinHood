// What is being said, read from the game's memory: the words, who says them and
// whether they show now. The game unpacks a message of its rules file into
// DS:7F78 (0080:8256), breaks and cuts it to two lines (81F5), draws it over the
// strip above its view (5196, 520D) and counts DS:801D down to take it off again
// (81DE). docs/RECOMP.md, "Speech". Nothing here changes the game's memory.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rh {

struct Speech {
    bool shown = false;              // on the game's screen now, all of it
    std::string words;               // the whole message, also what the game cut off; UTF-8
    std::vector<std::string> lines;  // as the game shows it: at most two
    int speaker = -1;                // a character; -1 is nobody, as under a story picture
    uint32_t serial = 0;             // another one for other words, or for the same after a gap
};

// The game's letters (one of its 4x8 glyphs per byte) in UTF-8. Bytes that no message has give '?'.
std::string speechText(const std::string& glyphs);

// How the game packs, breaks and cuts its messages; for SpeechWatch and its test.
namespace speechformat {
constexpr int BUFFER = 0xA0;    // the unpacked message and its closing 0
constexpr int LINE = 60;        // letters of a line at most
constexpr char BREAK = '|';
constexpr int STRIP_H = 16, SCREEN_W = 320;

int messages(const uint8_t* mem);  // how many the rules file has
// Every wording of a message (the game takes one at random, or in turn), unpacked. Empty if there is no such message.
std::vector<std::string> wordings(const uint8_t* mem, int message);
// What the game's buffer holds of it in the end: cut to size, with BREAK for the space at the end of a line.
std::string laidOut(std::string glyphs);
// The strip as the game draws a laid out message: SCREEN_W x STRIP_H, -1 where it draws nothing.
std::vector<int16_t> drawn(const uint8_t* mem, const std::string& laid);
}  // namespace speechformat

class SpeechWatch {
public:
    // Once per frame. mem: the machine's memory; screen: its 320x200 without the
    // pointer (PointerLifter). A frame can fall into the middle of the game's
    // printing: then what was there before still counts.
    // under: the 320x200 picture the screen shows (StoryPictures), nullptr if none: then
    // its pixels are beneath the words, not the strip above the view.
    const Speech& look(const uint8_t* mem, const uint8_t* screen, const uint8_t* under = nullptr);
    // What of that screen is speech, also while it is only half drawn or half gone:
    // SCREEN_W x STRIP_H, -1 = nothing. Empty if there is none.
    const std::vector<int16_t>& pixels() const { return seen_; }
    void reset();  // another machine; the serial goes on

private:
    struct Text {
        std::string whole, laid;      // whole is empty if only the buffer is known
        std::vector<int16_t> pixels;  // of the strip
    };
    void findCandidates(const uint8_t* mem);
    void adopt(const uint8_t* mem, const Text& text);
    bool find(const uint8_t* mem, const uint8_t* screen);

    Speech speech_;
    std::vector<int16_t> pixels_;  // of the one shown last
    std::vector<int16_t> seen_;
    // What may be on the strip instead: the buffer, then every wording of the message
    // said last. The buffer alone isn't enough: the game writes the number of
    // coins with the same routine, over the words while they still show (0080:83E6).
    std::vector<Text> candidates_;
    int message_ = -1;             // the candidates are of this one
    int newSpeaker_ = -1;
};

}  // namespace rh
