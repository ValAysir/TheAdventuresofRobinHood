// Which of a pack's character pictures are loaded and dropped, and when.
#include <algorithm>
#include <cstdio>
#include <set>
#include <vector>

#include "artcache.h"

using namespace rh;
using recomp::ViewSnapshot;

namespace {

int fails = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++fails;
}

using Ids = std::vector<int>;

ViewSnapshot::Ch person(int wx, int wy, int base, int facing, int frame = -1) {
    ViewSnapshot::Ch c;
    c.wx = wx;
    c.wy = wy;
    c.baseFrame = base;
    c.facingOffset = facing;
    c.frame = frame < 0 ? base : frame;
    return c;
}

void ranges() {
    ViewSnapshot s;
    s.chars = {person(0, 0, 0, 40), person(0, 0, 460, 5), person(0, 0, 453, 0), person(0, 0, 456, 2),
               person(0, 0, 196, 0), person(0, 0, 300, 0), person(0, 0, 470, 20)};
    auto is = [&](size_t who, int first, int last) { return sheetRange(s, who) == SheetRange{first, last}; };
    check(is(0, 0, 79) && is(1, 460, 469), "both facings, as many poses as lie between them");
    check(is(2, 453, 455), "one facing: up to the next character's");
    check(is(4, 196, 205), "one facing and nobody near: ten poses");
    check(is(5, 300, 309), "the same");
    check(is(6, 470, 479), "no further than the sheets go");
    s.chars[2].frame = 458;
    check(is(2, 453, 458), "always the frame it shows");
    s.chars[0].baseFrame = 120;
    s.chars[0].frame = 125;
    s.chars[0].facingOffset = 20;
    check(is(0, 120, 159), "after a change of base frame");
}

void cast() {
    // The view is 384 wide; the camera's corner is in its middle, at the top.
    ViewSnapshot s;
    s.camX = s.camY = 20;
    const SceneView view{384, 64 * SX, 16 * SY, true};
    auto at = [](int cx, int cy, int base) { return person((20 + cx) * 8, (20 + cy) * 8, base, 10); };
    s.chars = {at(4, 4, 100), at(4, 4, 200), at(5, 5, 100), at(12, -3, 300), at(40, -20, 400), at(5, 4, 0)};
    auto near = [&](int player) { return castNear(s, restPoses(s), view, player); };
    using Cast = std::vector<SheetRange>;
    check(near(5) == Cast{{0, 19}, {100, 119}, {200, 219}, {300, 319}},
          "the player, those in view, those near it; each sheet once, nobody far away");
    check(near(-1) == Cast{{100, 119}, {200, 219}, {0, 19}, {300, 319}}, "no player");
    s.chars[1].frame = -0x52;
    check(near(5).size() == 4, "smoke is somebody too");
    s.chars[1].frame = 0xFFFF;
    check(near(5) == Cast{{0, 19}, {100, 119}, {300, 319}}, "not one who isn't there");
    s.chars[0].wx = 600;
    s.chars[2].wy = -20;
    check(near(5) == Cast{{0, 19}, {300, 319}}, "nor one off the map");
}

constexpr int BETWEEN = ArtCache::FRAMES;  // the first in-between
std::vector<bool> all() { return std::vector<bool>(ArtCache::FRAMES, true); }

// What gets loaded in the background, one after another, until there is nothing or no room.
Ids fill(ArtCache& cache, Ids* dropped = nullptr) {
    Ids got;
    for (int id; got.size() < 100000 && (id = cache.next()) >= 0;) {
        int drop = -1;
        if (!cache.makeRoom(id, false, drop)) break;
        if (drop >= 0) {
            cache.dropped(drop);
            if (dropped) dropped->push_back(drop);
        }
        cache.loaded(id);
        got.push_back(id);
    }
    return got;
}

void order() {
    // 000-001 has 2, 001-000 1, 010-011 3, 020-000 1.
    const std::vector<ArtPack::Change> changes = {{0, 1, 2}, {1, 0, 1}, {10, 11, 3}, {20, 0, 1}};
    std::vector<bool> frames = all();
    frames[11] = false;  // not painted
    ArtCache cache;
    cache.reset(frames, changes, 1000);
    check(cache.next() == -1, "nobody there: nothing to load");
    cache.frame(0.02, {{10, 12}, {0, 1}});
    check(fill(cache) == Ids{10, 12, 0, 1, BETWEEN + 3, BETWEEN + 4, BETWEEN + 5, BETWEEN, BETWEEN + 1, BETWEEN + 2},
          "everybody's frames, then the changes that start in them");
    check(cache.next() == -1 && cache.held() == 10, "then nothing more");
    cache.frame(0.02, {{0, 1}});
    cache.frame(10, {{10, 12}, {0, 1}});
    check(cache.next() == -1 && cache.held() == 10, "below the limit nothing goes, whoever leaves");
    cache.frame(0.02, {{0, 1}, {20, 20}});
    check(fill(cache) == Ids{20, BETWEEN + 6}, "only what is new");

    cache.dropped(0);
    cache.failed(1);  // it is held: no matter
    check(fill(cache) == Ids{0}, "one that went is loaded again");
    cache.clear();
    check(cache.held() == 0 && fill(cache).size() == 7, "after a device reset all of them");
    cache.reset(frames, changes, 1000);
    cache.frame(0, {{0, 1}});
    cache.failed(cache.next());
    check(cache.next() == 1, "one that failed isn't tried again");
    cache.retry();
    check(cache.next() == 0, "until a restart");
}

// Pictures for walking straight belong to whoever's front frames they are named after.
void headings() {
    constexpr int F = ArtCache::FRAMES, FIRST = F * VIEWS;
    std::vector<bool> keys(size_t(FIRST), false);
    for (const int id : {0, 1, 40, 41, 100, F + 0, F + 1, F + 41, 2 * F + 1, 3 * F + 100}) keys[size_t(id)] = true;
    const std::vector<ArtPack::Change> changes = {
        {0, 1, 1}, {40, 41, 1}, {100, 101, 1}, {0, 1, 2, View::Side}, {41, 40, 1, View::Side}, {1, 0, 1, View::Down}};
    ArtCache cache;
    cache.reset(keys, changes, 1000);
    check(cache.has(F + 1) && !cache.has(2 * F) && cache.has(FIRST), "which pictures there are");
    ViewSnapshot s;
    s.chars = {person(0, 0, 0, 40), person(0, 0, 100, 0)};
    cache.frame(0.02, {sheetRange(s, 0), sheetRange(s, 1)});
    check(fill(cache) == Ids{0, 1, 40, 41, 100, F, F + 1, 2 * F + 1, 3 * F + 100,  // not F + 41, no front frame
                             FIRST, FIRST + 1, FIRST + 3, FIRST + 4, FIRST + 6, FIRST + 2},
          "everybody's frames, those for headings after them, then each one's in-betweens");
    cache.reset(keys, changes, 9);
    cache.frame(3, {sheetRange(s, 0), sheetRange(s, 1)});
    check(fill(cache).size() == 9 && cache.next() == FIRST, "a heading's frame comes before in-betweens");
}

void limit() {
    ArtCache cache;
    cache.reset(all(), {}, 10);
    cache.frame(1, {{100, 103}});
    fill(cache);
    cache.frame(1, {{200, 203}});
    fill(cache);
    cache.frame(5, {{300, 301}});
    Ids dropped;
    fill(cache, &dropped);
    check(cache.held() == 10 && dropped.empty(), "up to the limit nothing goes");
    cache.frame(5, {{100, 100}});  // 101-103 are the oldest now, then 200-203
    cache.drawn(102);
    cache.frame(1, {{400, 402}});
    check(fill(cache, &dropped).size() == 3 &&
              std::set<int>(dropped.begin(), dropped.end()) == std::set<int>{101, 103, 203},
          "the ones unused for longest go first, nothing drawn just now");
    check(cache.held() == 10, "and it stays at the limit");
}

void twoSeconds() {
    ArtCache cache;
    cache.reset(all(), {}, 4);
    cache.frame(1, {{0, 3}});
    fill(cache);
    for (int id = 0; id < 4; ++id) cache.drawn(id);
    int drop = -1;
    cache.frame(1.9, {{10, 13}});
    check(fill(cache).empty() && !cache.makeRoom(10, true, drop),
          "nothing drawn in the last two seconds goes, even for a piece in view");
    cache.drawn(2);
    cache.frame(0.2, {{10, 13}});
    Ids dropped;
    check(fill(cache, &dropped) == Ids{10, 11, 12} && std::find(dropped.begin(), dropped.end(), 2) == dropped.end(),
          "after that it does, but not the one drawn since");
    check(cache.held() == 4, "still at the limit");
}

// Those present need more than fits: no loading in circles.
void tooMany() {
    const std::vector<ArtPack::Change> changes = {{0, 1, 5}, {100, 101, 5}};
    ArtCache cache;
    cache.reset(all(), changes, 9);
    const std::vector<SheetRange> cast = {{0, 1}, {100, 101}};
    cache.frame(0.02, cast);
    check(fill(cache).size() == 9, "as many as fit, the first ones");
    for (int k = 0; k < 500; ++k) {
        cache.frame(0.02, cast);
        check(fill(cache).empty(), "then nothing more is loaded in the background");
    }
    // One in view, though, takes the place of the least important.
    int drop = -1;
    check(cache.makeRoom(BETWEEN + 7, true, drop) && drop == BETWEEN + 4,
          "a picture in view replaces the last in line");
    cache.dropped(drop);
    cache.loaded(BETWEEN + 7);
    cache.drawn(BETWEEN + 7);
    cache.frame(0.02, cast);
    check(fill(cache).empty(), "which isn't put back in its place at once");
    // The frames of somebody new come before in-betweens already there.
    cache.frame(3, {{0, 1}, {100, 101}, {200, 201}});
    Ids dropped;
    check(fill(cache, &dropped).size() >= 2 && cache.pending(200) == false && cache.pending(201) == false,
          "frames come before in-betweens");
    check(std::all_of(dropped.begin(), dropped.end(), [](int id) { return id >= BETWEEN; }), "whose place they take");
    check(cache.held() == 9, "at the limit");
}

// Plays `seconds` at 60 frames a second as SceneDraw does, 40 files a frame at
// most: what `scene` says is in view first, then the background. Returns the files read.
template <typename Scene> int play(ArtCache& cache, int seconds, Scene scene) {
    int reads = 0;
    for (int f = 0; f < seconds * 60; ++f) {
        std::vector<SheetRange> cast;
        Ids inView;
        scene(f / 60.0, cast, inView);
        cache.frame(1.0 / 60, cast);
        for (const int id : inView) cache.drawn(id);
        int left = 40;
        auto load = [&](int id, bool wanted) {
            int drop = -1;
            if (left == 0 || !cache.makeRoom(id, wanted, drop)) return false;
            if (drop >= 0) cache.dropped(drop);
            cache.loaded(id);
            if (wanted) cache.drawn(id);
            --left;
            ++reads;
            return true;
        };
        for (const int id : inView)
            if (cache.pending(id)) load(id, true);
        for (int id; (id = cache.next()) >= 0;)
            if (!load(id, false)) break;
    }
    return reads;
}

// Those present need more than fits, and the least of them does something now and then.
void repeatedChange() {
    std::vector<ArtPack::Change> changes;
    for (int from = 0; from < 480; ++from)
        for (int k = 0; k < 2; ++k) changes.push_back({from, from / 20 * 20 + (from + 1 + k) % 20, 12});
    ArtCache cache;
    cache.reset(all(), changes, 8738);
    std::vector<SheetRange> cast;
    for (int k = 0; k < 24; ++k) cast.push_back({k * 20, k * 20 + 19});
    auto quiet = [&](double, std::vector<SheetRange>& who, Ids&) { who = cast; };
    check(play(cache, 10, quiet) == 8738, "filled to the limit, each picture read once");
    const int last = BETWEEN + 480 * 24 - 12;  // the last change of the last character
    const int reads = play(cache, 60, [&](double t, std::vector<SheetRange>& who, Ids& inView) {
        who = cast;
        inView = {460};
        const double since = t - int(t / 3) * 3;
        if (since < 0.22)
            for (int n = 0; n < 12; ++n) inView.push_back(last + n);
    });
    if (reads != 12) std::printf("%d reads\n", reads);
    check(reads == 12, "a change that plays again and again is read once");
    check(cache.held() == 8738, "at the limit");
}

// The same as SceneDraw does it, a change at a time: only the picture that is due
// counts as drawn, and is loaded first, then the rest of the change. At any
// speed, once loaded they stay.
void repeatedChangeAsDrawn() {
    std::vector<ArtPack::Change> changes;
    for (int from = 0; from < 480; ++from)
        for (int k = 0; k < 2; ++k) changes.push_back({from, from / 20 * 20 + (from + 1 + k) % 20, 12});
    std::vector<SheetRange> cast;
    for (int k = 0; k < 24; ++k) cast.push_back({k * 20, k * 20 + 19});
    const int first = BETWEEN + 480 * 24 - 12;  // the last change of the last character
    for (const int fps : {30, 40, 60})
        for (const int files : {1, 2, 10}) {
            ArtCache cache;
            cache.reset(all(), changes, 8738);
            cache.frame(1, cast);
            fill(cache);
            Ids reads;
            for (int turn = 0; turn < 12; ++turn) {  // every three seconds
                reads.push_back(0);
                for (int f = 0; f < 3 * fps; ++f) {
                    cache.frame(1.0 / fps, cast);
                    const double progress = f / (0.22 * fps);
                    int left = files;
                    auto load = [&](int id, bool wanted) {
                        int drop = -1;
                        if (!cache.pending(id)) return true;
                        if (left == 0 || !cache.makeRoom(id, wanted, drop)) return false;
                        if (drop >= 0) cache.dropped(drop);
                        cache.loaded(id);
                        --left;
                        ++reads.back();
                        return true;
                    };
                    if (progress < 1) {
                        const int due = inBetween(progress, 12);
                        auto show = [&] {
                            if (due >= 1 && due <= 12 && !cache.pending(first + due - 1)) cache.drawn(first + due - 1);
                        };
                        cache.playing(first, 12);
                        show();
                        if (due >= 1 && due <= 12) load(first + due - 1, true);
                        for (int n = 0; n < 12; ++n) load(first + n, true);
                        show();
                    }
                    for (int id; (id = cache.next()) >= 0;)
                        if (!load(id, false)) break;
                }
            }
            const bool settled = std::all_of(reads.begin() + 4, reads.end(), [](int n) { return n == 0; });
            check(settled, "a change that plays again and again settles");
            if (settled) continue;
            std::printf("  %d fps, %d files a frame, reads per turn:", fps, files);
            for (const int n : reads) std::printf(" %d", n);
            std::puts("");
        }
}

void changingOrder() {
    std::vector<ArtPack::Change> changes;
    for (int from = 0; from < 300; ++from)
        for (int k = 0; k < 3; ++k) changes.push_back({from, from / 20 * 20 + (from + 1 + k) % 20, 10});
    ArtCache cache;  // 15 sheets of 620 pictures: 9300
    cache.reset(all(), changes, 8738);
    auto crossing = [](double t, std::vector<SheetRange>& who, Ids&) {
        for (int k = 0; k < 15; ++k) who.push_back({k * 20, k * 20 + 19});
        if (int(t / 5) % 2) std::rotate(who.begin(), who.begin() + 1, who.end());  // the first is now the last
    };
    const int reads = play(cache, 60, crossing);
    if (reads != 8738) std::printf("%d reads\n", reads);
    check(reads == 8738, "one crossing the edge of the view makes nobody else's pictures go");
}

// Recent use counts among those present, but their frames stay before in-betweens.
void presentByUse() {
    ArtCache cache;
    cache.reset(all(), {{0, 1, 3}, {100, 101, 3}}, 8);
    const std::vector<SheetRange> cast = {{0, 1}, {100, 101}};
    cache.frame(1, cast);
    fill(cache);  // the frames, then all of 000-001 and one of 100-101
    cache.drawn(BETWEEN + 3);
    cache.frame(1, cast);
    cache.drawn(BETWEEN + 1);
    cache.frame(5, cast);
    Ids gone;
    for (const int id : {BETWEEN + 4, BETWEEN + 5}) {
        int drop = -1;
        check(cache.makeRoom(id, true, drop) && drop >= 0, "room for one in view");
        int again = -1;
        check(cache.makeRoom(id, true, again) && again == drop, "asking changes nothing");
        cache.dropped(drop);
        cache.loaded(id);
        cache.drawn(id);
        gone.push_back(drop);
    }
    check(gone == Ids{BETWEEN + 2, BETWEEN}, "those never drawn go first");
    int drop = -1;
    check(cache.makeRoom(BETWEEN + 2, true, drop) && drop == BETWEEN + 3,
          "then the one drawn longest ago, not a frame");
    check(!cache.makeRoom(BETWEEN + 2, false, drop), "the background doesn't take from those present");
}

}  // namespace

int main() {
    ranges();
    cast();
    order();
    headings();
    limit();
    twoSeconds();
    tooMany();
    repeatedChange();
    repeatedChangeAsDrawn();
    changingOrder();
    presentByUse();
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
