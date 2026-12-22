#include "scene.h"

#include <algorithm>
#include <cmath>

#include "widescreen.h"

namespace rh {

using recomp::ViewSnapshot;

namespace {
constexpr int CANVAS_H = 200 * SY;

// The same pose facing us.
int frontFrame(const ViewSnapshot::Ch& c, int frame) {
    const int away = c.baseFrame + c.facingOffset;
    return c.facingOffset > 0 && frame >= away && frame < away + c.facingOffset ? frame - c.facingOffset : frame;
}
}  // namespace

int inBetween(double progress, int count) {
    // The bit extra: a progress added up from many small steps may fall just short.
    return std::clamp(int(std::floor(progress * (count + 1) + 1e-9)), 0, count + 1);
}

std::vector<CharPose> restPoses(const ViewSnapshot& s) {
    std::vector<CharPose> poses;
    poses.reserve(s.chars.size());
    for (const auto& c : s.chars)
        poses.push_back({double(c.wx), double(c.wy), double(c.height), c.wx >> 3, c.wy >> 3});
    return poses;
}

SpritePos spritePos(const ViewSnapshot& s, const CharPose& pose) {
    const double rx = pose.x + pose.restX - s.camX * 8, ry = pose.y + pose.restY - s.camY * 8;
    return {(60 + rx - ry) * 2, 20 + rx + ry - pose.height};
}

std::vector<Piece> buildScene(const ViewSnapshot& s, const std::vector<CharPose>& poses, const uint8_t* mem,
                              const SceneView& view) {
    std::vector<Piece> out;
    const int canvasW = view.width * SX;
    auto across = [&](int x, int w) { return x + w > 0 && x < canvasW; };
    auto add = [&](Piece::Kind kind, Art art, int index, int x, int y, int w, int h, bool mirrored,
                   int from = -1, double progress = 1, double step = 1, int before = -1) {
        if (!across(x, w) || y + h <= 0 || y >= CANVAS_H) return;
        out.push_back({kind, art, index, x, y, w, h, mirrored, from, progress, step, before});
    };
    auto cubeAt = [&](int mx, int my, int layer, uint8_t c) {
        // 0080:49A9, as in renderWorld
        const int cx = mx - s.camX, cy = my - s.camY;
        add(Piece::Sprite, Art::Cube, c % 60, view.originX + (7 + cx - cy) * 16 * SX,
            view.originY + (4 + cx + cy - 2 * layer) * 8 * SY, 32 * SX, 32 * SY, false);
    };
    auto animated = [&](uint8_t c) { return (c < 60 && (s.attrs[c] & 0x80)) ? uint8_t(c + s.phase) : c; };

    for (int my = 0; my < 64; ++my)
        for (int mx = 0; mx < 64; ++mx) {
            const uint8_t g = s.map[size_t((my * 64 + mx) * 4)];
            if (g != 0xFF) cubeAt(mx, my, 0, g);
        }

    // Characters: project and sort like 0080:5A17 / 5B23. Between two places
    // positions carry rounding errors, which must not decide who is in front
    // (it would change from frame to frame): compare them in 1/1024 pixels.
    auto fine = [](double v) { return std::llround(v * 1024); };
    struct Placed { int idx; double px, py, depth; };
    std::vector<Placed> placed;
    const int n = int(std::min(s.chars.size(), poses.size()));
    for (int i = 0; i < n; ++i) {
        const CharPose& p = poses[size_t(i)];
        if (p.cellX < 0 || p.cellY < 0 || p.cellX >= 64 || p.cellY >= 64) continue;
        const SpritePos at = spritePos(s, p);
        // By depth it stands where it would without the rest: that must not
        // decide who is in front, nor break the ties the game's list settles.
        CharPose without = p;
        without.restX = without.restY = 0;
        placed.push_back({i, at.x, at.y, spritePos(s, without).y});
    }
    std::stable_sort(placed.begin(), placed.end(), [&](const Placed& a, const Placed& b) {
        const CharPose &pa = poses[size_t(a.idx)], &pb = poses[size_t(b.idx)];
        if (pa.cellY != pb.cellY) return pa.cellY < pb.cellY;
        if (pa.cellX != pb.cellX) return pa.cellX < pb.cellX;
        const auto ha = fine(pa.height), hb = fine(pb.height), ya = fine(a.depth), yb = fine(b.depth);
        if (ha != hb) return ha < hb;
        if (ya != yb) return ya < yb;
        return s.chars[size_t(a.idx)].order < s.chars[size_t(b.idx)].order;
    });

    size_t next = 0;
    for (int my = 0; my < 64; ++my) {
        for (int mx = 0; mx < 64; ++mx) {
            const uint8_t* cell = &s.map[size_t((my * 64 + mx) * 4)];
            const bool layer1 = cell[1] != 0xFF;
            if (layer1) cubeAt(mx, my, 1, animated(cell[1]));
            const bool hidden = layer1 && cell[1] < 60 && !(s.attrs[cell[1]] & 0x10);
            for (; next < placed.size(); ++next) {
                const Placed& p = placed[next];
                const CharPose& pose = poses[size_t(p.idx)];
                if (pose.cellX != mx || pose.cellY != my) break;
                const auto& c = s.chars[size_t(p.idx)];
                if (p.idx == s.marker) {
                    // 0080:4C6F: columns from the top of the view, halving in
                    // height away from the centre. None if the character is
                    // above the top (halving a negative never reaches zero).
                    const int top = int(std::lround(p.py));
                    auto column = [&](int dx, int len) {
                        add(Piece::Beam, Art::Cube, 0, view.originX + int(std::lround(SX * (p.px + dx))),
                            view.originY, SX, (len + 1) * SY, false);
                    };
                    if (top >= 0) {
                        for (int k = 0, len = top;; ++k, len >>= 1) {
                            column(8 - k, len);
                            if ((len >> 1) == 0) break;
                        }
                        for (int k = 1, len = top >> 1; len; ++k, len >>= 1) column(8 + k, len);
                    }
                }
                if (hidden || c.frame == 0xFFFF) continue;
                Art art = Art::Man;
                int index = c.frame;
                if (c.frame < 0) {
                    art = Art::Icon;
                    index = -c.frame;
                    if (index >= 100) continue;
                } else if (index >= 480) {
                    continue;
                }
                const int shift = (view.centreSprites && c.frame >= 0) ? spriteShift(mem, s, p.idx) : 0;
                const int x = view.originX + int(std::lround(SX * p.px));
                const int y = view.originY + int(std::lround(SY * p.py));
                if (art != Art::Man || (pose.heading == Heading::None && pose.headingBefore == Heading::None)) {
                    add(Piece::Sprite, art, index, x + shift * SX, y, 16 * SX, 16 * SY, c.mirrored, pose.fromFrame,
                        pose.progress, pose.step, pose.before);
                    continue;
                }
                Piece piece{Piece::Sprite, art, index, x + shift * SX, y, 16 * SX, 16 * SY, c.mirrored,
                            pose.fromFrame, pose.progress, pose.step, pose.before};
                const int ahead = view.centreSprites ? standingShift(mem, s, c.baseFrame) : 0;
                // Side is mirrored for left; up and down never are.
                auto placed = [&](Heading h) { return x + (h == Heading::Left ? -ahead : ahead) * SX; };
                piece.heading = pose.heading;
                piece.headingX = placed(pose.heading);
                piece.headingBefore = pose.headingBefore;
                piece.beforeX = placed(pose.headingBefore);
                piece.front = frontFrame(c, index);
                piece.frontFrom = frontFrame(c, pose.fromFrame);
                piece.frontBefore = frontFrame(c, pose.before);
                // Which of his pictures shows is up to the pack: either may be in view.
                if ((across(piece.x, piece.w) || (piece.heading != Heading::None && across(piece.headingX, piece.w))) &&
                    y + piece.h > 0 && y < CANVAS_H)
                    out.push_back(piece);
            }
            if (cell[2] != 0xFF) cubeAt(mx, my, 2, animated(cell[2]));
        }
    }
    return out;
}

}  // namespace rh
