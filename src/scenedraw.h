// Paints the live view with SDL: the ordered list of pieces (src/scene.h) and
// the UI over it, on one off-screen canvas where an original pixel is exactly
// 5 x 6 canvas pixels. Video scales the finished canvas to the window.
#pragma once
#include <SDL.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "artpack.h"
#include "assets.h"
#include "recomp/machine.h"
#include "scene.h"
#include "widescreen.h"

namespace rh {

class SceneDraw {
public:
    explicit SceneDraw(SDL_Renderer* renderer);

    // The canvas can be used. Turns false, with one line in the log, when the
    // graphics driver refuses something; a reset gives it another try.
    bool ok() const { return ok_; }
    // Drop all textures (the graphics device lost them); the next draw builds
    // them again.
    void devicesReset();
    // Only render targets were lost, as on Direct3D 9 whenever the window changes
    // size: the next draw makes a new canvas, everything else stays.
    void targetsReset();
    // The game was restarted (quick load, new game): what was made from the old
    // machine's memory is built again from the new one's. The pack's pieces
    // stay, its tiles only if the next draw shows the same season.
    void machineRestarted();

    // Full-colour art to use in place of the game's from the next draw on, where
    // the pack has it; nullptr: the game's art only. The pack must outlive this.
    void setArtPack(ArtPack* pack);
    // Pieces are loaded as they come into view, for about this long a frame
    // (always at least one); the rest show the game's art until their turn. The
    // in-betweens come after them, in view or not, until all are loaded.
    void setArtBudget(double seconds) { artBudget_ = seconds; }

    // Draw one frame. extras is Widescreen::viewExtras(). ui and uiMask are
    // layout.width x 200: palette colours, and non-zero where the UI covers the
    // world. Returns the canvas (layout.width * 5 x 1200), or nullptr if the
    // driver failed.
    SDL_Texture* draw(const recomp::Machine& m, const std::vector<Piece>& pieces, const Widescreen::Layout& layout,
                      const std::vector<int16_t>& extras, const Picture& frameArt, const Palette& pal,
                      const uint8_t* ui, const uint8_t* uiMask);

    // Where the game's view-buffer origin lands on the canvas, scrolling included.
    static SDL_Point viewOrigin(const Widescreen::Layout& layout);

private:
    struct Destroy { void operator()(SDL_Texture* t) const { SDL_DestroyTexture(t); } };
    using Texture = std::unique_ptr<SDL_Texture, Destroy>;

    bool makeTexture(Texture& t, SDL_TextureAccess access, int w, int h, SDL_BlendMode blend);
    bool upload(Texture& t, int w, int h, SDL_BlendMode blend, const std::vector<uint32_t>& pixels);
    bool resize(int width);
    bool updateArt(const recomp::Machine& m, const std::vector<int16_t>& extras, const Picture& frameArt,
                   const Palette& pal);
    bool updateUi(const Palette& pal, const uint8_t* ui, const uint8_t* uiMask);
    void dropHd(size_t from, size_t count);
    void loadHd(const std::vector<Piece>& pieces);
    SDL_Texture* hdTexture(size_t slot) const { return pack_ ? hd_[slot].texture.get() : nullptr; }
    struct Change { int from, to, count; size_t slot; };  // of its first in-between, in hd_
    struct Playing { const Change* change; double progress; };  // change nullptr: nothing
    Playing playingOf(const Piece& p) const;
    struct Shown { SDL_Texture* hd; int index; };  // hd nullptr: the game's art, with this index
    Shown pictureOf(const Piece& p) const;
    void fail();

    SDL_Renderer* renderer_;
    bool supported_ = false, ok_ = false;
    Texture canvas_, ui_;
    int width_ = 0;                      // of both, original pixels
    Texture atlas_, backdrop_, extras_;  // made from the game's art with artPal_
    std::vector<uint8_t> art_;           // the game's bytes in atlas_
    Palette artPal_;
    uint32_t artSerial_ = 0;             // the snapshot they were taken for
    bool anyExtras_ = false;

    // The pack's pieces, a texture each: tiles (of season_), characters, icons,
    // backdrop, in-betweens. All but the tiles have their mirror image to the right.
    struct HdPiece {
        Texture texture;  // none: the game's art is shown
        bool tried = false;
    };
    std::vector<HdPiece> hd_;
    std::vector<Change> changes_;  // the pack's, by from, then to
    size_t nextBetween_ = 0;       // in hd_: those before it have had their turn
    ArtPack *pack_ = nullptr, *hdFrom_ = nullptr;  // hdFrom_: the pack hd_ was loaded from
    int season_ = -1;                              // the n of the CUBESn.GFX in art_
    double artBudget_ = 0.005;
    bool hdFailed_ = false;  // the driver refused a texture: load no more
};

}  // namespace rh
