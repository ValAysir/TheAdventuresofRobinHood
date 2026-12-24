#include "storypicture.h"

#include <algorithm>
#include <exception>

#include "report.h"
#include "uispeech.h"

namespace rh {

namespace {
constexpr uint32_t NAME = 0x800 + 0x546D;  // of the picture loaded last (0080:547A)
constexpr size_t LONGEST = 13;             // 8.3, and its closing 0
constexpr int W = 320, H = 200, STRIP_H = 16;  // the strip has the caption
}  // namespace

const Picture* StoryPictures::look(const uint8_t* mem, const uint8_t* screen) {
    const char* const at = reinterpret_cast<const char*>(mem + NAME);
    const std::string name(at, std::find(at, at + LONGEST, '\0'));
    shown_ = false;
    if (name.empty() || name.size() == LONGEST) return nullptr;
    if (name != name_) {
        name_ = name;
        try {
            picture_ = load_(name);
        } catch (const std::exception&) {
            picture_ = Picture();
        }
        if (picture_.pixels.size() != size_t(W) * H && captionSpot(name) && unread_.insert(name).second)
            logLine(("Captions: can't read " + name + ", leaving them as they were").c_str());
    }
    if (picture_.pixels.size() != size_t(W) * H) return nullptr;
    // The name stays when the picture is gone. Some of it may differ: the druid's mouth moves.
    int same = 0;
    for (int k = STRIP_H * W; k < H * W; ++k) same += screen[k] == picture_.pixels[size_t(k)];
    shown_ = same * 10 >= (H - STRIP_H) * W * 9;
    return shown_ ? &picture_ : nullptr;
}

}  // namespace rh
