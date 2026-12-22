// Isometric view, reimplemented from ISOVGA.EXE:
//   0080:5114  backdrop = SCREEN.GFX region at (64,16), 256x176
//   0080:5C59  ground cache = backdrop + layer-0 cubes of the 8x8 view
//   0080:5C9F  per update: cache, then per cell (row-major) layer 1, the
//              characters standing in that cell, layer 2
//   0080:49A9  cube blit: x=(7+cx-cy)*16, y=(4+cx+cy-2*layer)*8, 32x32
//   0080:5A17  character projection + depth sort, 0080:4AFC sprite blit
//   0080:4CC5  copy 256x176 to the screen at (64,16), opaque
#pragma once
#include <array>
#include <vector>

#include "assets.h"

namespace rh {

struct ViewCharacter {
    int wx = 0, wy = 0;   // world position, 1/8 cell units (cell*8+4)
    int height = 0;       // DS:00A9
    int frame = -1;       // resolved sprite frame; <0 = ideogram -frame; 0xFFFF = hidden
    bool mirrored = false;
};

class IsoView {
public:
    static constexpr int VIEW = 8;              // cells per side
    static constexpr int W = 256, H = 176;      // view buffer
    static constexpr int SCREEN_X = 64, SCREEN_Y = 16;

    void setBackdrop(const Bytes& screen320x200);
    void setCubeAttributes(const std::array<uint8_t, 60>& a) { attrs_ = a; }
    void invalidate() { cacheValid_ = false; }

    // camX/camY: top-left map cell of the 8x8 view (DS:2200 / DS:2202).
    // animPhase: DS:2204, toggles 0/1 every game update.
    void render(const IsoMap& map, const CubeSet& cubes, int camX, int camY, int animPhase,
                const std::vector<ViewCharacter>& chars, const SpriteSheet& men, const SpriteSheet& men2,
                const SpriteSheet& ideograms);

    // Copy the view buffer onto a 320x200 frame.
    void present(uint8_t* screen) const;
    const uint8_t* pixels() const { return buf_.data(); }

    static constexpr uint8_t ATTR_ANIMATED = 0x80;  // draw cube+phase
    static constexpr uint8_t ATTR_ENTERABLE = 0x10; // characters inside stay visible

private:
    void blitCube(std::vector<uint8_t>& dst, const CubeSet& cubes, int cube, int cx, int cy, int layer) const;
    void blitSprite(const uint8_t* src, int x, int y, bool mirrored);

    std::vector<uint8_t> backdrop_ = std::vector<uint8_t>(W * H), cache_ = backdrop_, buf_ = backdrop_;
    std::array<uint8_t, 60> attrs_{};
    bool cacheValid_ = false;
    int cacheCamX_ = -1, cacheCamY_ = -1;
    const CubeSet* cacheCubes_ = nullptr;
};

}  // namespace rh
