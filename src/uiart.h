// The interface's pictures and typeface in an art pack (folder ui/), in groups.
// A group is on when the pack has all of it and all of it is good; otherwise
// that part of the interface is drawn the original way. Optional pieces don't count
// for that: whoever draws them asks for them first. No SDL here.
#pragma once
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "artpack.h"
#include "uifont.h"

namespace rh {

// Base: the typeface and the slip of short notices. Every other group but the
// pointer needs it too.
enum class UiGroup { Base, Calendar, Panel, Pad, Pointer, Speech, Windows, Status };
constexpr int UI_GROUPS = 8;

struct UiPiece {
    std::string name;  // of the file, without ".png"
    int w, h;
    int borderX, borderY;  // of a plate: left and right, top and bottom; 0 = not one
    std::vector<UiGroup> groups;
    bool optional = false;  // the groups do without it, missing or bad
};
const std::vector<UiPiece>& uiPieces();

class UiArt {
public:
    explicit UiArt(ArtPack& pack) : pack_(pack) {}  // the pack must outlive this

    // Everything the group needs is there and good. The first time for a group,
    // this reads its files; the first thing wrong with it goes to the log.
    // To draw it, ask UiDraw::ready() instead, which keeps the pictures.
    bool has(UiGroup group);
    // nullptr for any other name.
    static const UiPiece* piece(const std::string& name);
    // Of a group that is on, until release(). If the file has gone bad since
    // has(), nullptr, and its groups are off. An optional one: nullptr if there is no good one.
    const Image* image(const UiPiece& piece);
    const UiFont* font();  // nullptr without a good one
    // The pictures can go: read again if they are asked for again.
    void release() { pack_.freeImages(); }

private:
    enum class State { Unknown, On, Off };
    bool check(UiGroup group);
    ArtPack& pack_;
    State state_[UI_GROUPS] = {};
    std::set<const UiPiece*> good_;  // read already: another group with it needn't
    std::unique_ptr<UiFont> font_;
    bool fontTried_ = false;
};

}  // namespace rh
