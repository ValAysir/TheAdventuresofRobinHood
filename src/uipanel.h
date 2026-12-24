// The panel, the pad's view, the bracket round the pad's target and the pointer as
// UI items (uilist.h). Every place is that of hd-ui2/POSITIONS.txt, in canvas pixels.
#pragma once
#include <string>

#include "panelstate.h"
#include "uilist.h"

namespace rh {

// Of the portrait, pressed or not.
std::string portraitName(PanelState::Health health, bool pressed);
// The strip on the left, with each icon on its click area. Needs UiGroup::Panel.
void addPanel(UiList& list, const PanelState& state, const UiMeasure& measure);
// The buttons' icons of a trigger layer (padmap.h) at the bottom left, portrait, bar
// and coins at the bottom right. Needs UiGroup::Pad.
void addPad(UiList& list, int canvasW, const PanelState& state, int layer, const UiMeasure& measure);
// Where those two are, for what goes over them.
UiRect padLeft();
UiRect padRight(int canvasW);
// Round the character whose 16x16 sprite is at (x, y). Returns where. Needs UiGroup::Pad.
UiRect addBracket(UiList& list, int x, int y, bool armed);
// The pointing hand with its fingertip at (x, y). Needs UiGroup::Pointer.
void addPointer(UiList& list, int x, int y, bool green);

}  // namespace rh
