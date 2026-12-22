#include "padmap.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rh {

namespace {
// Icon numbers (docs/CONTROLS.md), indexed [layer][Y, X, B, A].
constexpr int kLayout[4][4] = {
    {0, 1, 3, 4},      // none:   bow, sword, run (heart), talk (lips)
    {8, 6, 13, 5},     // L2:     lightning, take (fist), crystal ball, give (open hand)
    {12, 10, 9, 7},    // R2:     feather, horn, ring, hood
    {-1, -1, -1, 11},  // L2+R2:  mushroom
};
}  // namespace

int iconFor(int layer, Face f) {
    if (layer < 0 || layer > 3) return -1;
    return kLayout[layer][int(f)];
}

int pickInDirection(float ox, float oy, const std::vector<Cand>& c, float dx, float dy, int current, bool repeat) {
    const float dl = std::sqrt(dx * dx + dy * dy);
    if (dl == 0) return current;
    std::vector<std::pair<float, int>> cone;  // distance, id
    for (const Cand& k : c) {
        const float vx = k.x - ox, vy = k.y - oy, d = std::sqrt(vx * vx + vy * vy);
        if (d == 0) continue;
        if ((vx * dx + vy * dy) / (d * dl) >= 0.7071f) cone.push_back({d, k.id});  // within 45 degrees
    }
    if (cone.empty()) return current;
    std::sort(cone.begin(), cone.end());
    if (repeat)
        for (size_t i = 0; i < cone.size(); ++i)
            if (cone[i].second == current) return cone[(i + 1) % cone.size()].second;
    return cone[0].second;
}

bool sameDirection(float ax, float ay, float bx, float by) {
    const float la = std::sqrt(ax * ax + ay * ay), lb = std::sqrt(bx * bx + by * by);
    if (la == 0 || lb == 0) return false;
    return (ax * bx + ay * by) / (la * lb) >= 0.7071f;
}

int layerFor(bool l2, bool r2) { return (l2 ? L2 : 0) | (r2 ? R2 : 0); }

}  // namespace rh
