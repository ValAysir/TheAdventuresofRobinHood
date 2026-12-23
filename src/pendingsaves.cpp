#include "pendingsaves.h"

#include <algorithm>

namespace rh {

void PendingSaves::ask(int slot, bool leaveStatus) {
    if (std::find(slots_.begin(), slots_.end(), slot) == slots_.end()) slots_.push_back(slot);
    leave_ = leave_ || leaveStatus;
}

std::vector<int> PendingSaves::take() {
    std::vector<int> slots;
    slots.swap(slots_);
    leave_ = false;
    frames_ = 0;
    return slots;
}

PendingSaves::Step PendingSaves::frame(bool ending, bool statusUp, bool inGame, double now, int pressEvery) {
    Step step;
    if (!ending) endingSince_ = -1;
    else if (endingSince_ < 0) endingSince_ = now;
    if (ending && (!any() || !inGame || now - endingSince_ >= PATIENCE)) {
        step.end = true;
        return step;
    }
    const bool atOnce = leave_ && statusUp;
    if (!any() || (!ending && !atOnce)) {
        frames_ = 0;
        return step;
    }
    // Again now and then: a key that comes before the game waits for one is lost. In play
    // no key is needed, so when ending the first one comes only after a while.
    step.press = frames_ % pressEvery == 0 && (frames_ > 0 || statusUp);
    ++frames_;
    return step;
}

}  // namespace rh
