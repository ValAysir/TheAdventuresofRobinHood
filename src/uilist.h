// What the high-resolution interface shows in a frame: a list of pictures,
// stretched plates, lines of text and plain colours, back to front, in canvas
// pixels (5 x 6 to an original pixel). Made by plain functions from the game's state; UiDraw
// paints it. No SDL here.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "calendar.h"

namespace rh {

struct Image;  // artpack.h

struct UiRect { int x = 0, y = 0, w = 0, h = 0; };
struct UiColour { uint8_t r = 255, g = 255, b = 255; };

struct UiItem {
    enum Kind { Picture, Plate, Text, Fill, Pixels } kind = Picture;
    std::string name;    // a piece of the pack's ui folder ("slip"), or the words, in UTF-8
    UiRect at;           // of text only x and y count: where it starts, and its baseline
    int size = 0;        // of text: its em in pixels
    UiColour colour;     // of text and fills; it tints a picture
    double opacity = 1;
    UiRect from;         // of a picture or pixels: the part of it to show; no width = all of it
    int lean = 0;        // of a picture: its lower edge is that much further right than its upper, at.x
    bool turned = false; // a picture or pixels turned a quarter clockwise; at is where it is then
    // Of Pixels: a picture from memory, such as a save's. UiDraw makes its texture
    // once and knows it by this pointer: never change the picture, hand over another
    // one. The texture goes when nobody has the picture any more.
    std::shared_ptr<const Image> pixels;
};
using UiList = std::vector<UiItem>;

UiItem uiPicture(std::string name, UiRect at);
UiItem uiPart(std::string name, UiRect from, UiRect at);  // that part of the picture, stretched to at
UiItem uiTurned(std::string name, UiRect at);  // a quarter clockwise
UiItem uiPixels(std::shared_ptr<const Image> pixels, UiRect at);
UiItem uiPlate(std::string name, UiRect at);  // corners as drawn, the rest stretched
UiItem uiFill(UiRect at, UiColour colour, double opacity);
UiItem uiText(std::string words, int x, int baseline, int size, UiColour colour);

constexpr UiColour UI_INK{50, 30, 20};

// How far a line of text goes to the right: UiDraw::textWidth.
using UiMeasure = std::function<int(const std::string& words, int size)>;

// A slip of parchment in the top right corner with a few words on it, and the
// season's emblem (0 spring .. 3 winter) before them unless it is -1. Returns
// where its sheet is; its shadow goes SLIP_MARGIN further on every side.
// Needs UiGroup::Base, with an emblem UiGroup::Calendar.
constexpr int CALENDAR_TOP = 30, NOTICE_TOP = 108, SLIP_H = 66, SLIP_MARGIN = 10;
UiRect addNotice(UiList& list, int canvasW, int top, const std::string& words, int season, const UiMeasure& measure);
UiRect addCalendar(UiList& list, int canvasW, const GameDate& date, const UiMeasure& measure);

}  // namespace rh
