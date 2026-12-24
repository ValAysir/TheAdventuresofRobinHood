#include "uispeech.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "widescreen.h"

namespace rh {

namespace {

constexpr int TOP = 10, GAP = 6, MOST_LINES = 3, SMALLEST = 24;
constexpr int MOST_BESIDE = 4;            // lines of a scroll beside somebody in a picture
constexpr int PICTURE_WIDTH = 320, PICTURE_HEIGHT = 200;  // of the game's
constexpr int UNDER = 15;                 // the scroll goes that much further below its sheet than above
constexpr int RIBBON = 33;                // of the scroll beside its sheet
constexpr int SIDES = 84, FRAME_H = 34;   // of the sheet, more than the words
constexpr int LEAST_W = 160;
constexpr int TAIL_W = 40, TAIL_LEAST = 30, TAIL_UNDER = 4;  // it begins that far under the sheet
constexpr int TAIL_ROOM = 60, TAIL_EDGE = 30;  // from the sheet's ends, as it should be and as it may be
constexpr int LEAN_W = 60, LEAN_EDGE = 80;  // the same of one that leans, which makes it thinner
constexpr int TAIL_OFF = 36;              // further from the speaker's middle it would point beside him

int pitch(int size) { return size * 50 / 44; }
int baseline(int size) { return 17 + size * 38 / 44; }
int height(int size, size_t lines) { return FRAME_H + pitch(size) * int(lines); }

std::vector<std::string> split(const std::string& words) {
    std::vector<std::string> all;
    for (size_t at = 0; at < words.size();) {
        const size_t end = std::min(words.find(' ', at), words.size());
        if (end > at) all.push_back(words.substr(at, end - at));
        at = end + 1;
    }
    return all;
}

// As many words on each line as go into `width`. A longer word has a line of its own.
std::vector<std::string> fill(const std::vector<std::string>& words, int size, int width, const UiMeasure& measure) {
    std::vector<std::string> lines;
    for (const std::string& word : words) {
        if (!lines.empty()) {
            const std::string longer = lines.back() + " " + word;
            if (measure(longer, size) <= width) {
                lines.back() = longer;
                continue;
            }
        }
        lines.push_back(word);
    }
    return lines;
}

int longest(const std::vector<std::string>& lines, int size, const UiMeasure& measure) {
    int w = 0;
    for (const std::string& line : lines) w = std::max(w, measure(line, size));
    return w;
}

bool overlap(const UiRect& a, const UiRect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

bool fits(const std::vector<std::string>& words, int size, int width, const UiMeasure& measure,
          int most = MOST_LINES) {
    const auto lines = fill(words, size, width, measure);
    return lines.size() <= size_t(most) && longest(lines, size, measure) <= width;
}

// The words in look.size on a sheet up to `room` wide, which is still to be placed: no more
// lines than it takes, and those about as long as each other.
void layOut(SpeechLook& look, const std::vector<std::string>& words, int room, const UiMeasure& measure) {
    int most = room - SIDES, least = 0;
    look.lines = fill(words, look.size, most, measure);
    while (most - least > 4) {
        const int middle = (least + most) / 2;
        const auto lines = fill(words, look.size, middle, measure);
        if (lines.size() <= look.lines.size() && longest(lines, look.size, measure) <= middle) most = middle;
        else least = middle;
    }
    look.lines = fill(words, look.size, most, measure);
    int w = LEAST_W;
    for (const std::string& line : look.lines) {
        look.widths.push_back(measure(line, look.size));
        w = std::max(w, look.widths.back() + SIDES);
    }
    look.sheet = {0, 0, w, height(look.size, look.lines.size())};
}

// The scroll, `from` .. `to` its room, so that a tail from it can reach the tip; and that tail.
void reachTip(SpeechLook& look, const SpeechTip& tip, int from, int to) {
    UiRect& s = look.sheet;
    if (tip.shown) s.x = std::clamp(s.x, std::min(tip.x + TAIL_ROOM - s.w, tip.x - TAIL_ROOM), tip.x - TAIL_ROOM);
    s.x = std::max(from, std::min(s.x, to - s.w));
    look.tail = UiRect();
    const int top = s.y + s.h - TAIL_UNDER;
    if (tip.shown && tip.y - top >= TAIL_LEAST) {
        const int x = std::clamp(tip.x, s.x + TAIL_EDGE, s.x + s.w - TAIL_EDGE);
        if (std::abs(x - tip.x) <= TAIL_OFF) look.tail = {x - TAIL_W / 2, top, TAIL_W, tip.y - top};
    }
}

}  // namespace

const CaptionSpot* captionSpot(const std::string& picture) {
    static constexpr CaptionSpot SPOTS[] = {
        {"WIZARD.GFX", false, {true, 146, 57}, 148},
        {"GALLOWS.GFX", true, {}, 0},
        {"DYING.GFX", true, {}, 0},
        {"WON1.GFX", true, {}, 0},
        {"WON2.GFX", false, {}, 0},
    };
    for (const CaptionSpot& spot : SPOTS)
        if (picture == spot.picture) return &spot;
    return nullptr;
}

SpeechTip speakerTip(const recomp::ViewSnapshot& s, const std::vector<CharPose>* poses, int speaker, int originX,
                     int originY, const uint8_t* mem, bool centred) {
    if (speaker < 0 || size_t(speaker) >= s.chars.size() || (poses && size_t(speaker) >= poses->size())) return {};
    const CharPose pose = poses ? (*poses)[size_t(speaker)] : restPoses(s)[size_t(speaker)];
    // Off the map he is nowhere: the rules take characters off it, also in mid-speech. The
    // game's own line to him ends then too.
    if (pose.cellX < 0 || pose.cellY < 0 || pose.cellX >= 64 || pose.cellY >= 64) return {};
    if (!poses && !s.chars[size_t(speaker)].inView) return {};
    const SpritePos at = spritePos(s, pose);
    const int middle = 8 - (centred ? 0 : spriteShift(mem, s, speaker));
    return {true, originX + int(std::lround((at.x + middle) * SX)), originY + int(std::lround(at.y * SY))};
}

void SpeechPlace::choose(const std::string& words, const SpeechTip& tip, const UiMeasure& measure) {
    struct Option { bool below; int top, to; };
    std::vector<Option> options;
    const UiRect& calendar = room_.calendar;
    const int edge = room_.canvasW - SPEECH_LEFT_FREE - RIBBON;
    if (calendar.w > 0) {
        options.push_back({false, TOP, calendar.x - GAP - RIBBON});
        options.push_back({true, calendar.y + calendar.h + GAP + 5, edge});
    } else {
        options.push_back({false, TOP, edge});
    }
    from_ = room_.left + RIBBON;
    const std::vector<std::string> all = split(words);
    auto fitsIn = [&](const Option& o, int size) { return fits(all, size, o.to - from_ - SIDES, measure); };
    auto reaches = [&](const Option& o) {
        return !tip.shown || (tip.x >= from_ + TAIL_EDGE - TAIL_OFF && tip.x <= o.to - TAIL_EDGE + TAIL_OFF);
    };
    // At the top if there is room for three lines and the speaker can be reached from there.
    const Option* best = nullptr;
    int size = SPEECH_SIZE;
    for (const bool reach : {true, false})
        for (const Option& o : options)
            if (!best && fitsIn(o, size) && (!reach || reaches(o))) best = &o;
    if (!best) {  // smaller letters, in the wider place
        best = &options.back();
        while (size > SMALLEST && !fitsIn(*best, size)) --size;
    }
    to_ = best->to;
    look_ = SpeechLook();
    look_.size = size;
    look_.below = best->below;
    layOut(look_, all, to_ - from_, measure);
    look_.sheet.x = (room_.left + room_.canvasW - look_.sheet.w) / 2;
    look_.sheet.y = best->top;
}

const SpeechLook& SpeechPlace::place(const std::string& words, int speaker, uint32_t serial, const SpeechRoom& room,
                                     const SpeechTip& tip, const UiMeasure& measure) {
    // The calendar's date gets longer now and then: that alone doesn't move the scroll,
    // unless it is in the way.
    const bool same = !look_.lines.empty() && picture_.empty() && words == words_ &&
                      speaker == speaker_ && serial == serial_ && room.canvasW == room_.canvasW &&
                      room.left == room_.left &&
                      (room.calendar.w > 0) == (room_.calendar.w > 0) &&
                      !(room.calendar.w > 0 && overlap(look_.whole(), room.calendar));
    if (!same) {
        picture_.clear();
        words_ = words;
        speaker_ = speaker;
        serial_ = serial;
        room_ = room;
        choose(words, tip, measure);
    }
    reachTip(look_, tip, from_, to_);
    return look_;
}

const SpeechLook& SpeechPlace::caption(const std::string& words, uint32_t serial, const std::string& picture,
                                       int left, const UiMeasure& measure) {
    const CaptionSpot* const spot = captionSpot(picture);
    const bool beside = spot && spot->to > 0;
    from_ = (beside ? 0 : left) + SPEECH_LEFT_FREE + RIBBON;
    to_ = left + (beside ? spot->to * SX : PICTURE_WIDTH * SX - SPEECH_LEFT_FREE) - RIBBON;
    if (picture != picture_ || from_ != room_.left || to_ != room_.canvasW ||
        serial != serial_ || words != words_ || look_.lines.empty()) {
        picture_ = picture;
        room_ = SpeechRoom();
        room_.left = from_;
        room_.canvasW = to_;
        serial_ = serial;
        words_ = words;
        look_ = SpeechLook();
        const std::vector<std::string> all = split(words);
        const int most = beside ? MOST_BESIDE : MOST_LINES;
        while (look_.size > SMALLEST && !fits(all, look_.size, to_ - from_ - SIDES, measure, most))
            --look_.size;
        layOut(look_, all, to_ - from_, measure);
    }
    look_.sheet.x = beside ? to_ - look_.sheet.w : (from_ + to_ - look_.sheet.w) / 2;
    look_.sheet.y = spot && spot->bottom ? PICTURE_HEIGHT * SY - TOP - UNDER - look_.sheet.h : TOP;
    SpeechTip tip = spot ? spot->tip : SpeechTip();
    tip.x = left + tip.x * SX;
    tip.y *= SY;
    if (!beside) {
        reachTip(look_, tip, from_, to_);
        return look_;
    }
    const int x = look_.sheet.x + look_.sheet.w - LEAN_EDGE, top = look_.sheet.y + look_.sheet.h - TAIL_UNDER;
    look_.tail = {x - LEAN_W / 2, top, LEAN_W, tip.y - top};
    look_.lean = tip.x - x;
    return look_;
}

void addSpeech(UiList& list, const SpeechLook& look) {
    if (look.tail.h > 0) {
        list.push_back(uiPicture("tail", look.tail));
        list.back().lean = look.lean;
    }
    list.push_back(uiPlate("scroll", look.whole()));
    int y = look.sheet.y + baseline(look.size);
    for (size_t k = 0; k < look.lines.size(); ++k) {
        list.push_back(uiText(look.lines[k], look.sheet.x + (look.sheet.w - look.widths[k]) / 2, y, look.size, UI_INK));
        y += pitch(look.size);
    }
}

}  // namespace rh
