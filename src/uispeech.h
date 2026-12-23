// The scroll with what somebody says, as UI items (uilist.h): up to three lines,
// clear of the panel and the calendar, with a tail to the speaker. Canvas pixels.
#pragma once
#include <string>
#include <vector>

#include "uilist.h"

namespace rh {

// Capitals of this size are as tall as the game's own letters (7 of its pixels, 42 here).
constexpr int SPEECH_SIZE = 69;

struct SpeechRoom {
    int canvasW = 0;
    int left = 0;      // the first free column: beside the panel, or near the edge
    UiRect calendar;   // to keep clear of, with its shadow; no width: there is none
};
// Beside the mouse's panel, and without it.
constexpr int SPEECH_LEFT_PANEL = 290, SPEECH_LEFT_FREE = 10;

struct SpeechTip {
    bool shown = false;  // there is somebody to point at
    int x = 0, y = 0;    // above his head, as he is drawn
};

struct SpeechLook {
    std::vector<std::string> lines;
    int size = SPEECH_SIZE;
    UiRect sheet;        // the written part of the scroll
    bool below = false;  // the calendar; otherwise beside it, at the top
    UiRect tail;         // no height: none
    UiRect whole() const { return {sheet.x - 33, sheet.y - 5, sheet.w + 66, sheet.h + 25}; }  // ribbon and shadow too
};

// Keeps the scroll still while one text shows, but for what it takes to reach a speaker who walks.
class SpeechPlace {
public:
    const SpeechLook& place(const std::string& words, int speaker, const SpeechRoom& room, const SpeechTip& tip,
                            const UiMeasure& measure);

private:
    void choose(const std::string& words, const SpeechTip& tip, const UiMeasure& measure);
    SpeechLook look_;
    std::string words_;
    int speaker_ = -1;
    SpeechRoom room_;
    int from_ = 0, to_ = 0;  // the sheet stays between these columns
};

// Needs UiGroup::Speech.
void addSpeech(UiList& list, const SpeechLook& look, const UiMeasure& measure);

}  // namespace rh
