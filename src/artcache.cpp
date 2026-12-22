#include "artcache.h"

#include <algorithm>
#include <utility>

namespace rh {

using recomp::ViewSnapshot;

SheetRange sheetRange(const ViewSnapshot& s, size_t who) {
    const ViewSnapshot::Ch& c = s.chars[who];
    const int base = c.baseFrame;
    int end = base + 2 * c.facingOffset;  // the poses facing away follow those facing us
    if (c.facingOffset <= 0) {            // one facing, and nothing says how many poses
        end = base + 10;
        for (const ViewSnapshot::Ch& other : s.chars)
            if (other.baseFrame > base) end = std::min(end, other.baseFrame);
    }
    int last = end - 1;
    if (c.frame >= 0 && c.frame < ArtCache::FRAMES) last = std::max(last, c.frame);
    last = std::min(last, ArtCache::FRAMES - 1);
    return {base, last, c.facingOffset > 0 ? std::min(base + c.facingOffset - 1, last) : last};
}

std::vector<SheetRange> castNear(const ViewSnapshot& s, const std::vector<CharPose>& poses, const SceneView& view,
                                 int player) {
    // Half a screen of the original around the view: a second or more of walking.
    constexpr int NEAR_X = 160 * SX, NEAR_Y = 100 * SY;
    std::vector<SheetRange> mine, inView, close;
    const size_t n = std::min(s.chars.size(), poses.size());
    for (size_t i = 0; i < n; ++i) {
        const ViewSnapshot::Ch& c = s.chars[i];
        const CharPose& p = poses[i];
        if (c.baseFrame < 0 || c.baseFrame >= ArtCache::FRAMES || c.frame == 0xFFFF) continue;
        if (p.cellX < 0 || p.cellY < 0 || p.cellX >= 64 || p.cellY >= 64) continue;
        const SpritePos at = spritePos(s, p);
        const double x = view.originX + at.x * SX, y = view.originY + at.y * SY;
        auto within = [&](int marginX, int marginY) {
            return x + 16 * SX > -marginX && x < view.width * SX + marginX && y + 16 * SY > -marginY &&
                   y < 200 * SY + marginY;
        };
        if (within(0, 0)) (int(i) == player ? mine : inView).push_back(sheetRange(s, i));
        else if (within(NEAR_X, NEAR_Y)) close.push_back(sheetRange(s, i));
    }
    std::vector<SheetRange> cast;
    for (const auto* group : {&mine, &inView, &close})
        for (const SheetRange& r : *group)
            if (std::find(cast.begin(), cast.end(), r) == cast.end()) cast.push_back(r);
    return cast;
}

void ArtCache::reset(const std::vector<bool>& frames, const std::vector<ArtPack::Change>& changes, size_t limit) {
    size_t count = frames.size();
    keys_ = int(count);
    firstOf_.clear();
    for (const ArtPack::Change& c : changes) {
        firstOf_.push_back(int(count));
        count += size_t(c.count);
    }
    changes_ = changes;
    pictures_.assign(count, Picture());
    for (size_t id = 0; id < count; ++id) pictures_[id].exists = id >= frames.size() || frames[id];
    held_ = 0;
    limit_ = limit;
    haveCandidates_ = false;
    queueUp();
}

void ArtCache::frame(double seconds, const std::vector<SheetRange>& cast) {
    if (seconds > 0) now_ += seconds;
    haveCandidates_ = false;
    if (cast == cast_) return;
    cast_ = cast;
    queueUp();
}

// Everybody's frames before anybody's in-betweens: without those there is still
// a picture, without a frame there may be none.
void ArtCache::queueUp() {
    for (const int id : queue_)
        if (size_t(id) < pictures_.size()) {
            pictures_[size_t(id)].place = -1;
            pictures_[size_t(id)].left = now_;
        }
    queue_.clear();
    next_ = 0;
    auto add = [&](int id) {
        Picture& p = pictures_[size_t(id)];
        if (!p.exists || p.place >= 0) return;
        p.place = int(queue_.size());
        queue_.push_back(id);
    };
    if (pictures_.empty()) return;
    auto lastIn = [](const SheetRange& r, int view) { return view == 0 || r.lastFront < 0 ? r.last : r.lastFront; };
    const int views = keys_ / FRAMES;
    for (int view = 0; view < views; ++view)
        for (const SheetRange& r : cast_)
            for (int frame = r.first; frame <= lastIn(r, view); ++frame) add(view * FRAMES + frame);
    for (const SheetRange& r : cast_)
        for (int view = 0; view < views; ++view) {
            auto at = std::lower_bound(changes_.begin(), changes_.end(), std::pair(View(view), r.first),
                                       [](const ArtPack::Change& c, const std::pair<View, int>& wanted) {
                                           return std::pair(c.view, c.from) < wanted;
                                       });
            for (; at != changes_.end() && at->view == View(view) && at->from <= lastIn(r, view); ++at)
                for (int n = 0; n < at->count; ++n) add(firstOf_[size_t(at - changes_.begin())] + n);
        }
}

void ArtCache::playing(int first, int count) {
    for (int id = first; id < first + count; ++id) drawn(id);
}

bool ArtCache::pending(int id) const {
    const Picture& p = pictures_[size_t(id)];
    return p.exists && !p.held && !p.bad;
}

int ArtCache::next() {
    while (next_ < queue_.size() && !pending(queue_[next_])) ++next_;
    return next_ < queue_.size() ? queue_[next_] : -1;
}

// Of two that may go: those nobody about uses come first, then in-betweens, then
// frames; among each, the longest unused.
bool ArtCache::goesBefore(int a, int b) const {
    const Picture &pa = pictures_[size_t(a)], &pb = pictures_[size_t(b)];
    if ((pa.place < 0) != (pb.place < 0)) return pa.place < 0;
    if (pa.place < 0) {
        const double ua = std::max(pa.drawn, pa.left), ub = std::max(pb.drawn, pb.left);
        return ua != ub ? ua < ub : a > b;
    }
    if ((a < keys_) != (b < keys_)) return b < keys_;
    return pa.drawn != pb.drawn ? pa.drawn < pb.drawn : pa.place > pb.place;
}

bool ArtCache::makeRoom(int id, bool inView, int& drop) {
    drop = -1;
    if (held_ < limit_) return true;
    auto later = [this](int a, int b) { return goesBefore(b, a); };
    if (!haveCandidates_) {
        candidates_.clear();
        for (size_t k = 0; k < pictures_.size(); ++k)
            if (pictures_[k].held && now_ - pictures_[k].drawn >= KEEP) candidates_.push_back(int(k));
        std::make_heap(candidates_.begin(), candidates_.end(), later);
        haveCandidates_ = true;
    }
    while (!candidates_.empty()) {
        const int first = candidates_.front();
        const Picture& p = pictures_[size_t(first)];
        if (p.held && now_ - p.drawn >= KEEP) {
            if (!inView && p.place >= 0 && (id >= keys_ || first < keys_)) return false;
            drop = first;
            return true;
        }
        std::pop_heap(candidates_.begin(), candidates_.end(), later);
        candidates_.pop_back();
    }
    return false;
}

void ArtCache::loaded(int id) {
    Picture& p = pictures_[size_t(id)];
    if (!p.held) ++held_;
    p.held = true;
}

void ArtCache::dropped(int id) {
    Picture& p = pictures_[size_t(id)];
    if (p.held) --held_;
    p.held = false;
    if (p.place >= 0) next_ = std::min(next_, size_t(p.place));  // it is wanted back when there is room
}

void ArtCache::retry() {
    for (Picture& p : pictures_) p.bad = false;
    next_ = 0;
}

void ArtCache::clear() {
    for (Picture& p : pictures_) p.held = p.bad = false;
    held_ = 0;
    next_ = 0;
    haveCandidates_ = false;
}

}  // namespace rh
