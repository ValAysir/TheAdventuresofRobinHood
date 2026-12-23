// Optional full-colour art: a folder of PNGs, each replacing one of the game's
// pieces (docs/superpowers/specs/2026-12-22-hd-renderer-design.md, section 5):
//   tiles/spring|summer|autumn|winter/00.png .. 59.png   160 x 192
//   characters/000.png .. 479.png, icons/00.png .. 99.png   80 x 96
//   characters/AAA-BBB/1.png .. 12.png   80 x 96, shown between frames AAA and BBB;
//     AAA-AAA: while a character moves without a change of frame
//   characters/side|up|down/...: the same two, for walking straight that way;
//     numbered by the frames facing us, side facing right
//   backdrop.png   1280 x 1200
//   ui/*.png, ui/font.ttf   the interface: its pieces and their sizes are in uiart.cpp
// Upper and lower case are the same (of two files that differ only in that, the
// first by name). Any file may be missing. One that can't be used is skipped,
// with one line in the log. No SDL here.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "heading.h"

namespace rh {

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;  // straight (not premultiplied) alpha
};

class ArtPack {
public:
    static constexpr int TILE_W = 160, TILE_H = 192, FRAME_W = 80, FRAME_H = 96, BACKDROP_W = 1280, BACKDROP_H = 1200;
    static constexpr int MAX_BETWEENS = 12;

    // dir is UTF-8. Looks at the names only; a missing folder is an empty pack.
    explicit ArtPack(std::string dir);
    bool empty() const { return files_.empty(); }  // no file has the name of a piece

    // The piece's picture, decoded when first asked for; nullptr = use the
    // original. Valid until freeImages(), or until a tile of another season is
    // asked for: only one season's tiles are kept.
    const Image* cube(int cubesFile, int index);  // the n of CUBESn.GFX, 0..59
    const Image* man(int index, View view = View::Own);  // 0..479
    bool hasMan(int index, View view = View::Own) const;  // there is a file for it, good or bad
    const Image* icon(int index);                 // 0..99
    const Image* backdrop();
    // The changes of character frame that have in-between pictures (numbered
    // 1..count without a gap), by view, from, then to. The same: a move without a change.
    struct Change { int from, to, count; View view = View::Own; };
    const std::vector<Change>& changes() const { return changes_; }
    const Image* between(int from, int to, int n, View view = View::Own);  // 1..count
    // The interface's (src/uiart.h). name: of the file in ui/, in lower case, without ".png".
    bool hasUi() const;  // there is any of it
    bool hasUi(const std::string& name) const { return files_.count("ui/" + name + ".png") > 0; }
    const Image* ui(const std::string& name, int w, int h) { return get("ui/" + name + ".png", w, h); }
    bool hasUiFont() const { return files_.count("ui/font.ttf") > 0; }
    std::vector<uint8_t> uiFont();  // the file as it is; empty if there is none to use
    // Forget the decoded pictures. Asked for again, they are read again.
    void freeImages();

    int problems() const { return problems_; }  // files rejected so far

private:
    struct File {
        std::filesystem::path path;
        bool rejected = false;
        std::unique_ptr<Image> image;
    };
    // False, with one line in the log, if the folder can't be listed.
    bool addFolder(const std::filesystem::path& folder, const std::string& key);
    void findChanges();
    const Image* get(const std::string& key, int w, int h);
    void reject(File& file, const std::string& key, const std::string& why);

    std::map<std::string, File> files_;  // by lower-case name in the pack, "tiles/spring/07.png"
    std::vector<Change> changes_;
    std::vector<File*> decoded_;         // those with an image
    int cubesFile_ = -1;                 // whose tiles are decoded
    int problems_ = 0;
};

}  // namespace rh
