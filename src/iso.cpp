#include "iso.h"

#include <algorithm>

namespace rh {

void IsoView::setBackdrop(const Bytes& screen) {
    for (int y = 0; y < H; ++y)
        std::copy_n(screen.data() + (SCREEN_Y + y) * 320 + SCREEN_X, W, backdrop_.data() + y * W);
    cacheValid_ = false;
}

void IsoView::blitCube(std::vector<uint8_t>& dst, const CubeSet& cubes, int cube, int cx, int cy,
                       int layer) const {
    // 0080:49A9. The original writes past the buffer silently; we clip.
    const int x0 = (7 + cx - cy) * 16;
    const int y0 = (4 + cx + cy - 2 * layer) * 8;
    const uint8_t* src = cubes.cube(cube);
    for (int y = 0; y < CubeSet::H; ++y) {
        const int py = y0 + y;
        if (py < 0 || py >= H) continue;
        for (int x = 0; x < CubeSet::W; ++x) {
            const uint8_t c = src[y * CubeSet::W + x];
            const int px = x0 + x;
            if (c && px >= 0 && px < W) dst[py * W + px] = c;
        }
    }
}

void IsoView::blitSprite(const uint8_t* src, int x0, int y0, bool mirrored) {
    // 0080:4AFC / 4BCA (mirrored variant reads each row backwards)
    for (int y = 0; y < SpriteSheet::H; ++y) {
        const int py = y0 + y;
        if (py < 0 || py >= H) continue;
        for (int x = 0; x < SpriteSheet::W; ++x) {
            const uint8_t c = src[y * SpriteSheet::W + (mirrored ? SpriteSheet::W - 1 - x : x)];
            const int px = x0 + x;
            if (c && px >= 0 && px < W) buf_[py * W + px] = c;
        }
    }
}

void IsoView::render(const IsoMap& map, const CubeSet& cubes, int camX, int camY, int animPhase,
                     const std::vector<ViewCharacter>& chars, const SpriteSheet& men, const SpriteSheet& men2,
                     const SpriteSheet& ideograms) {
    auto cell = [&](int cx, int cy) -> const uint8_t* {
        const int mx = camX + cx, my = camY + cy;
        if (mx < 0 || my < 0 || mx >= IsoMap::SIZE || my >= IsoMap::SIZE) return nullptr;
        return map.cell(mx, my);
    };
    auto animated = [&](uint8_t c) {
        return (c < attrs_.size() && (attrs_[c] & ATTR_ANIMATED)) ? c + animPhase : c;
    };

    // Ground cache (0080:5C59): rebuilt only when the view moves.
    if (!cacheValid_ || camX != cacheCamX_ || camY != cacheCamY_ || &cubes != cacheCubes_) {
        cache_ = backdrop_;
        for (int cy = 0; cy < VIEW; ++cy)
            for (int cx = 0; cx < VIEW; ++cx)
                if (const uint8_t* c = cell(cx, cy); c && c[0] != 0xFF) blitCube(cache_, cubes, c[0], cx, cy, 0);
        cacheValid_ = true;
        cacheCamX_ = camX;
        cacheCamY_ = camY;
        cacheCubes_ = &cubes;
    }
    buf_ = cache_;

    // Project and depth-sort characters (0080:5A17 / 5B23).
    struct Placed { int idx, cx, cy, px, py; };
    std::vector<Placed> placed;
    for (int i = 0; i < int(chars.size()); ++i) {
        const auto& ch = chars[i];
        const int cx = (ch.wx >> 3) - camX, cy = (ch.wy >> 3) - camY;
        if (cx < 0 || cx >= VIEW || cy < 0 || cy >= VIEW) continue;
        const int rx = ch.wx - camX * 8, ry = ch.wy - camY * 8;
        placed.push_back({i, cx, cy, ((60 + rx - ry) * 2) & 0xFF, (20 + rx + ry - ch.height) & 0xFF});
    }
    std::stable_sort(placed.begin(), placed.end(), [&](const Placed& a, const Placed& b) {
        if (a.cy != b.cy) return a.cy < b.cy;
        if (a.cx != b.cx) return a.cx < b.cx;
        if (chars[a.idx].height != chars[b.idx].height) return chars[a.idx].height < chars[b.idx].height;
        return a.py < b.py;
    });

    size_t next = 0;
    for (int cy = 0; cy < VIEW; ++cy) {
        for (int cx = 0; cx < VIEW; ++cx) {
            const uint8_t* c = cell(cx, cy);
            const bool layer1 = c && c[1] != 0xFF;
            if (layer1) blitCube(buf_, cubes, animated(c[1]), cx, cy, 1);

            // Characters in this cell are hidden inside a solid layer-1 cube.
            const bool hidden = layer1 && c[1] < attrs_.size() && !(attrs_[c[1]] & ATTR_ENTERABLE);
            while (next < placed.size() && placed[next].cy == cy && placed[next].cx == cx) {
                const auto& p = placed[next++];
                const auto& ch = chars[p.idx];
                if (hidden || ch.frame == 0xFFFF) continue;
                const uint8_t* src = nullptr;
                if (ch.frame < 0) {
                    if (-ch.frame < ideograms.count()) src = ideograms.frame(-ch.frame);
                } else if (ch.frame < 0xF0) {
                    if (ch.frame < men.count()) src = men.frame(ch.frame);
                } else if (ch.frame - 0xF0 < men2.count()) {
                    src = men2.frame(ch.frame - 0xF0);
                }
                if (src) blitSprite(src, p.px, p.py, ch.mirrored);
            }

            if (c && c[2] != 0xFF) blitCube(buf_, cubes, animated(c[2]), cx, cy, 2);
        }
    }
}

void IsoView::present(uint8_t* screen) const {
    for (int y = 0; y < H; ++y) std::copy_n(buf_.data() + y * W, W, screen + (SCREEN_Y + y) * 320 + SCREEN_X);
}

}  // namespace rh
