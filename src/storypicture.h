// Which of the game's own pictures fills its screen now (the druid, the gallows, the
// ends), with the pixels of its file: what is beneath a caption, which the game draws
// over the picture and never takes off again. docs/RECOMP.md, "Speech".
#pragma once
#include <cstdint>
#include <functional>
#include <set>
#include <string>

#include "assets.h"

namespace rh {

class StoryPictures {
public:
    using Load = std::function<Picture(const std::string& name)>;  // may throw
    explicit StoryPictures(Load load) : load_(std::move(load)) {}
    // Once per frame. mem: the machine's memory; screen: its 320x200 without the pointer.
    // nullptr: there is none. A picture still counts while it fades. If the file of one that has
    // captions can't be read, a line in the log says so, and its captions stay the game's own.
    const Picture* look(const uint8_t* mem, const uint8_t* screen);
    const std::string& name() const { return shown_ ? name_ : none_; }  // its file; empty: there is none

private:
    Load load_;
    std::string name_, none_;
    Picture picture_;  // of name_, without pixels if it can't be read
    bool shown_ = false;
    std::set<std::string> unread_;  // the log has them
};

}  // namespace rh
