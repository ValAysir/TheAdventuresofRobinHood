// The port's own windows on parchment: the save window (savemenu.h) and a question
// with two buttons. Plain functions to UI items, and back from a point to what is
// there. Everything in canvas pixels; the measures are those of the art's POSITIONS.txt.
// Needs UiGroup::Windows. No SDL here.
#pragma once
#include <array>
#include <memory>
#include <string>

#include "savemenu.h"
#include "uilist.h"

namespace rh {

using SlotPictures = std::array<std::shared_ptr<const Image>, SLOT_COUNT>;

// The save's own picture if there is one, else the small one in its .meta; nullptr without either.
std::shared_ptr<const Image> slotPicture(const SlotMeta& meta, std::shared_ptr<const Image> own);

struct SaveWindow {
    bool shown = false;
    bool saveTab = true;
    int chosen = SLOT1;    // what the keys act on
    int pointed = -1;      // the row under the hand, if a click there does something
    std::string question;  // asked over it; empty: none
    Answer pointedAnswer = Answer::None;
    struct Row {
        std::string name, detail, when;
        bool usable = false;
        std::shared_ptr<const Image> picture;
    };
    std::array<Row, SLOT_COUNT> rows;
};
SaveWindow saveWindow(const SaveMenu& menu, const SlotList& slots, const SlotPictures& pictures);

struct Question {
    bool shown = false;
    std::string words;
    Answer pointed = Answer::None;  // under the hand
};

// Both darken the canvas behind them.
void addSaveWindow(UiList& list, int canvasW, const SaveWindow& window, const UiMeasure& measure);
void addQuestion(UiList& list, int canvasW, const Question& question, const UiMeasure& measure);

// What is at a point. asking: the window has a question over it, and only its answers are there.
MenuSpot saveWindowAt(int canvasW, double x, double y, bool asking);
Answer questionAt(int canvasW, double x, double y);

}  // namespace rh
