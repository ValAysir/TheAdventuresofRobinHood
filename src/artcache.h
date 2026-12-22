// Which of an art pack's character pictures are kept loaded: those the
// characters in or near the view use, up to a limit. Decides only; SceneDraw
// does the loading. No SDL here.
#pragma once
#include <cstddef>
#include <vector>

#include "artpack.h"
#include "scene.h"

namespace rh {

struct SheetRange {
    int first, last;     // character frames, both included
    int lastFront = -1;  // of those facing us, which a heading's pictures are named after; -1: last
    friend bool operator==(const SheetRange& a, const SheetRange& b) {
        return a.first == b.first && a.last == b.last;
    }
};

// The frames character `who` uses: all poses of both facings.
SheetRange sheetRange(const recomp::ViewSnapshot& s, size_t who);

// The sheets of the characters in or near the view, each once: the player's
// (its index, -1 for none) first, then those in view, then those near it.
std::vector<SheetRange> castNear(const recomp::ViewSnapshot& s, const std::vector<CharPose>& poses,
                                 const SceneView& view, int player);

class ArtCache {
public:
    static constexpr int FRAMES = 480;
    static constexpr double KEEP = 2;  // seconds a picture stays after it was last drawn

    // A new pack: pictures 0..479 are the frames (false: the pack has none), then
    // come those of each other View if `frames` goes on, 480 each, then the
    // in-betweens of `changes` in order. limit: pictures held at once.
    void reset(const std::vector<bool>& frames, const std::vector<ArtPack::Change>& changes, size_t limit);
    void setLimit(size_t limit) { limit_ = limit; }

    // Before drawing: seconds since the last time, and who is about.
    void frame(double seconds, const std::vector<SheetRange>& cast);
    void drawn(int id) { pictures_[size_t(id)].drawn = now_; }
    // A change of frame is on screen: its in-betweens first .. first + count - 1
    // count as drawn, or loading one would push out another before its turn.
    void playing(int first, int count);

    bool has(int id) const { return pictures_[size_t(id)].exists; }  // in the pack, good or bad
    // In the pack, not loaded, and not known to be bad.
    bool pending(int id) const;
    // The next one to load in the background, -1 for none.
    int next();
    // Is there room to load `id`? If one has to go first, drop is that one, else
    // -1; nothing has changed until dropped(). For a piece in view anything not
    // drawn just now may go. For the background, only what nobody about uses, or
    // for a frame also in-betweens: never one in-between for another of those
    // present, which would go round in circles.
    bool makeRoom(int id, bool inView, int& drop);

    void loaded(int id);
    void failed(int id) { pictures_[size_t(id)].bad = true; }
    void dropped(int id);
    void retry();  // the failed ones may be tried again
    void clear();  // everything was lost
    size_t held() const { return held_; }

private:
    static constexpr double NEVER = -1e9;
    struct Picture {
        bool exists = false, held = false, bad = false;
        int place = -1;  // in queue_: somebody about uses it
        double drawn = NEVER, left = NEVER;  // when it was last drawn, and last had a place
    };
    bool goesBefore(int a, int b) const;
    void queueUp();

    std::vector<Picture> pictures_;
    std::vector<ArtPack::Change> changes_;
    int keys_ = FRAMES;              // the first in-between's id: those before it are frames
    std::vector<int> firstOf_;       // the id of each change's first in-between
    std::vector<SheetRange> cast_;
    std::vector<int> queue_;         // what the cast uses, the most important first
    size_t next_ = 0;                // in queue_: those before it are done
    std::vector<int> candidates_;    // to drop in this frame, a heap with the first to go on top
    bool haveCandidates_ = false;
    size_t held_ = 0, limit_ = 0;
    double now_ = 0;
};

}  // namespace rh
