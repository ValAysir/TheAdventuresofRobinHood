// What the live view shows, as an ordered list of pieces for the layered
// renderer: the order and projection of renderWorld, on a canvas with 5 x 6
// pixels per original pixel. No SDL here.
#pragma once
#include <cstdint>
#include <vector>

#include "heading.h"
#include "recomp/machine.h"

namespace rh {

constexpr int SX = 5, SY = 6;  // canvas pixels per original pixel

// Where a character is drawn. x and y are map units (1/8 cell) and may fall
// between two; cellX/cellY decide depth order and hiding.
struct CharPose {
    double x, y, height;
    int cellX, cellY;
    // While it changes from one of the game's character frames to another: the
    // one before, and how far the change is, 0 to 1. Otherwise -1 and 1.
    int fromFrame = -1;
    double progress = 1;
    int before = -1;  // the character frame it showed before this one, however long ago
    // How far a move without a change of frame is, 0 to 1. Otherwise 1.
    double step = 1;
    Heading heading = Heading::None;  // walks straight, or stands after it
    Heading headingBefore = Heading::None;  // the one before that
    // Walking straight in whole units, he is drawn this much further on to look
    // even. Not part of x and y: order and hiding don't go by it.
    double restX = 0, restY = 0;
};

// Which of `count` in-between pictures, spread evenly over a change, to show:
// 0 is the frame before, 1..count the pictures, count + 1 the new frame.
int inBetween(double progress, int count);

// Cube: index into the season's cubes (0-59). Man: 0-479, MEN2 from 240. Icon: 0-99.
enum class Art { Cube, Man, Icon };

struct Piece {
    enum Kind { Sprite, Beam } kind;  // Beam: a solid column of the marker's beam; art and index unused
    Art art;
    int index;
    int x, y, w, h;  // canvas pixels, top-left
    bool mirrored;
    int from = -1;        // a character's change of frame, as in CharPose
    double progress = 1;
    double step = 1;      // a character's move, as in CharPose
    int before = -1;      // as in CharPose
    // A character walking straight, which a pack may have pictures for. They are
    // numbered by the frames facing us and stand at headingX instead of x.
    Heading heading = Heading::None;
    int headingX = 0;
    Heading headingBefore = Heading::None;  // as in CharPose, and where its pictures stand
    int beforeX = 0;
    int front = -1, frontFrom = -1, frontBefore = -1;  // index, from and before as numbered there
};

struct SceneView {
    int width;             // of the view, original pixels
    int originX, originY;  // where the game's view-buffer origin lands, canvas pixels
    bool centreSprites;
};

// Where a character's 16x16 sprite goes: its top-left in original pixels from
// the game's view-buffer origin (0080:5A17), before any centring. With the rest.
struct SpritePos { double x, y; };
SpritePos spritePos(const recomp::ViewSnapshot& s, const CharPose& pose);

// Every character where the snapshot has it, one pose per character.
std::vector<CharPose> restPoses(const recomp::ViewSnapshot& s);

// The pieces to draw, back to front. poses[i] belongs to s.chars[i]; mem is the
// machine's memory (only needed to centre sprites).
std::vector<Piece> buildScene(const recomp::ViewSnapshot& s, const std::vector<CharPose>& poses, const uint8_t* mem,
                              const SceneView& view);

}  // namespace rh
