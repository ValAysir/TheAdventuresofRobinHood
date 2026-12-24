// The scroll with what somebody says, as UI items (uilist.h): up to three lines,
// clear of the panel and the calendar, with a tail to the speaker. Canvas pixels.
#pragma once
#include <string>
#include <vector>

#include "scene.h"
#include "uilist.h"

namespace rh {

// Capitals of this size are 34 pixels tall, four fifths of the game's own (7 of its
// pixels, 42 here). As tall as those, the scroll hides too much of the world.
constexpr int SPEECH_SIZE = 56;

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

// poses: where the characters are drawn, nullptr = where the game has them (4:3, which shows
// only its own view). originX, originY: the view-buffer origin on the canvas. centred: his
// feet are drawn in the middle of his 16 columns.
SpeechTip speakerTip(const recomp::ViewSnapshot& s, const std::vector<CharPose>* poses, int speaker, int originX,
                     int originY, const uint8_t* mem, bool centred);

struct SpeechLook {
    std::vector<std::string> lines;
    std::vector<int> widths;  // of the lines
    int size = SPEECH_SIZE;
    UiRect sheet;        // the written part of the scroll
    bool below = false;  // the calendar; otherwise beside it, at the top
    UiRect tail;         // no height: none
    int lean = 0;        // the tail's point is that much further right than its beginning
    UiRect whole() const { return {sheet.x - 33, sheet.y - 5, sheet.w + 66, sheet.h + 25}; }  // ribbon and shadow too
};

// Where the caption of one of the game's pictures goes: along the top, where the game has
// it, or the bottom, if a face would be under it.
struct CaptionSpot {
    const char* picture;  // its file
    bool bottom;
    SpeechTip tip;  // of a tail, in the picture's own pixels; not shown: nobody speaks in it
    // The scroll stays left of this column of the picture, close to it, and the tail leans to
    // the tip; it may begin beside the picture. 0: it is in the middle.
    int to;
};
// nullptr: a picture without captions.
const CaptionSpot* captionSpot(const std::string& picture);

// Keeps the scroll still while one text shows, but for what it takes to reach a speaker who walks.
class SpeechPlace {
public:
    // serial: Speech::serial. The same words said anew find their place anew.
    const SpeechLook& place(const std::string& words, int speaker, uint32_t serial, const SpeechRoom& room,
                            const SpeechTip& tip, const UiMeasure& measure);
    // The same words over a picture of the game's. left: the picture's first column; the canvas begins at 0.
    const SpeechLook& caption(const std::string& words, uint32_t serial, const std::string& picture, int left,
                              const UiMeasure& measure);

private:
    void choose(const std::string& words, const SpeechTip& tip, const UiMeasure& measure);
    SpeechLook look_;
    std::string words_;
    int speaker_ = -1;
    uint32_t serial_ = 0;
    SpeechRoom room_;
    std::string picture_;    // the scroll is over this one; empty: over the live view
    int from_ = 0, to_ = 0;  // the sheet stays between these columns
};

// Needs UiGroup::Speech.
void addSpeech(UiList& list, const SpeechLook& look);

}  // namespace rh
