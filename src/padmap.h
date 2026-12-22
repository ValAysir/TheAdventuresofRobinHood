// Pure helpers for the controller scheme (no machine access), so they can be
// unit-tested: which icon each face button fires on each trigger layer.
#pragma once
#include <vector>

namespace rh {

enum class Face { Y, X, B, A };
enum Layer { BASE = 0, L2 = 1, R2 = 2, BOTH = 3 };

// The game icon a face button fires on a layer, or -1 for an empty slot.
int iconFor(int layer, Face f);
// The layer selected by the held triggers.
int layerFor(bool l2, bool r2);

// A target candidate: character id and its screen position.
struct Cand { int id; float x, y; };
// D-pad targeting: the candidates within 45 degrees either side of (dx, dy)
// from (ox, oy), nearest first. repeat=false picks the nearest; repeat=true
// with `current` in that cone picks the next one after it (wrapping). An
// empty cone keeps `current`.
int pickInDirection(float ox, float oy, const std::vector<Cand>& c, float dx, float dy, int current, bool repeat);

// Two directions within 45 degrees of each other (a zero vector matches nothing):
// pressing "the same way again" cycles targets instead of picking anew.
bool sameDirection(float ax, float ay, float bx, float by);

}  // namespace rh
