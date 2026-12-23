// Save slots: the game's own STATUS.DTA data (see docs/CONTROLS.md, Saving),
// one file per slot in the port's save folder, plus a small .meta file with
// when it was saved, the season and a thumbnail of the view, and a .view file with
// a larger picture of it in full colour, which builds before it don't know of.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rh {

struct Image;  // artpack.h

enum SlotId { QUICK = 0, AUTO = 1, SLOT1 = 2, SLOT_COUNT = 7 };  // SLOT1..SLOT1+4 = slots 1..5

// 0x4000 bytes from the far pointer DS:2162, then DS:0000..2116 (0080:3E3B).
constexpr size_t STATUS_SIZE = 0x4000 + 0x2117;

constexpr int PICTURE_W = 320, PICTURE_H = 200;  // of the .view file

struct SlotMeta {
    bool used = false, damaged = false;
    int64_t savedAt = 0;  // seconds since 1970
    int season = -1;      // 0 Spring .. 3 Winter (the game's timekeeper), -1 unknown
    int year = 1;         // counted by the port (src/calendar.h)
    int day = 0;          // day of the season, 0 unknown
    int thumbW = 0, thumbH = 0;
    std::vector<uint8_t> thumb;      // palette indices
    std::array<uint8_t, 768> pal{};  // 8-bit RGB
};

class SaveStore {
public:
    explicit SaveStore(std::string dir);  // UTF-8, as is path()
    std::string path(int slot) const;
    SlotMeta meta(int slot) const;
    // True once the save and its .meta are there. If they can't be written,
    // for want of room say, the pictures of all slots are given up for it.
    bool write(int slot, const std::vector<uint8_t>& status, const SlotMeta& m);
    // After that, and only for show: the view, PICTURE_W x PICTURE_H, of the save with this status.
    bool writePicture(int slot, const std::vector<uint8_t>& status, const Image& picture);
    // The one stored with this very save: nullptr without one, with a damaged one,
    // or if an older build has saved over the slot since.
    std::shared_ptr<const Image> picture(int slot) const;
    bool read(int slot, std::vector<uint8_t>& status) const;
    int newest() const;    // slot saved last, -1 if none
    void migrateLegacy();  // an old STATUS.DTA becomes slot 1 if that is free
    static const char* label(int slot);

private:
    void dropPictures();
    std::string dir_;
};

// The season a CUBESn.GFX file belongs to.
bool seasonFromFile(const std::string& name, int& season);

}  // namespace rh
