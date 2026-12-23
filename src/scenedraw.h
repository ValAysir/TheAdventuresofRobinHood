// Paints the live view with SDL: the ordered list of pieces (src/scene.h) and
// the UI over it, on one off-screen canvas where an original pixel is exactly
// 5 x 6 canvas pixels. Video scales the finished canvas to the window.
#pragma once
#include <SDL.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "artcache.h"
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
    // (always at least one); the rest show the game's art until their turn. What
    // else the characters of setCast use comes after them.
    void setArtBudget(double seconds) { artBudget_ = seconds; }
    // Before each draw(): the sheets of who is in or near the view (castNear),
    // and the seconds since the last time.
    void setCast(const std::vector<SheetRange>& cast, double seconds) { cache_.frame(seconds, cast); }
    // The most memory for character pictures. Over it, the ones unused for longest go.
    void setArtLimit(size_t bytes);
    size_t artBytes() const { return cache_.held() * MAN_BYTES; }  // in use now
    // Characters in the last draw() with the game's art, though the pack has a
    // picture of them that isn't loaded yet.
    int waiting() const { return waiting_; }
    // The last draw() had all the pack has for it, the ground, the walls and the icons too.
    bool complete() const { return waiting_ == 0 && tilesWaiting_ == 0; }

    // Draw one frame. extras is Widescreen::viewExtras(). ui and uiMask are
    // layout.width x 200: palette colours, and non-zero where the UI covers the
    // world; both nullptr if it does nowhere. Returns the canvas (layout.width * 5 x
    // 1200), or nullptr if the driver failed.
    SDL_Texture* draw(const recomp::Machine& m, const std::vector<Piece>& pieces, const Widescreen::Layout& layout,
                      const std::vector<int16_t>& extras, const Picture& frameArt, const Palette& pal,
                      const uint8_t* ui, const uint8_t* uiMask);

    // In place of draw(), for what has no scene (4:3, the status screen, pictures):
    // a finished frame, width x 200 palette colours, on the same kind of canvas.
    SDL_Texture* drawFrame(const uint8_t* frame, int width, const Palette& pal);
    // What the game drew itself (Widescreen::onTop) once more over a part of
    // the last canvas, after something else was drawn there. part: original pixels.
    // False if the driver failed: the canvas is gone.
    bool drawOver(const SDL_Rect& part, const std::vector<int16_t>& overlays, const Palette& pal);
    // The same for a few pixels of the frame (the pointer's, Widescreen::onTop).
    bool drawPixels(const std::vector<ScreenPixel>& pixels, const Palette& pal);
    // Part of the last canvas, made w x h: for a save's picture. Waits for the graphics
    // chip, so not for every frame. False if the driver can't; the canvas is as it was.
    bool shrunk(const SDL_Rect& part, int w, int h, Image& out);
    // How bright each channel of the palette is beside the usual one, 255 = as bright
    // or brighter. The game fades by its palette, which full-colour art doesn't use.
    static SDL_Color dimming(const Palette& pal, const Palette& usual);

    // Where the game's view-buffer origin lands on the canvas, scrolling included.
    static SDL_Point viewOrigin(const Widescreen::Layout& layout);

private:
    static constexpr size_t MAN_BYTES = size_t(ArtPack::FRAME_W) * ArtPack::FRAME_H * 4;
    struct Destroy { void operator()(SDL_Texture* t) const { SDL_DestroyTexture(t); } };
    using Texture = std::unique_ptr<SDL_Texture, Destroy>;

    bool makeTexture(Texture& t, SDL_TextureAccess access, int w, int h, SDL_BlendMode blend);
    bool upload(Texture& t, int w, int h, SDL_BlendMode blend, const std::vector<uint32_t>& pixels);
    bool resize(int width);
    bool updateArt(const recomp::Machine& m, const std::vector<int16_t>& extras, const Picture& frameArt,
                   const Palette& pal);
    bool updateUi(const Palette& pal, const uint8_t* ui, const uint8_t* uiMask);  // uiMask nullptr: all of it
    void dropHd(size_t from, size_t count);
    void startCache();
    void loadHd(const std::vector<Piece>& pieces);
    SDL_Texture* hdTexture(size_t slot) const { return pack_ ? hd_[slot].texture.get() : nullptr; }
    struct Change { int from, to, count; View view; size_t slot; };  // of its first in-between, in hd_
    struct Playing { const Change* change; double progress; };  // change nullptr: nothing
    Playing playingOf(const Piece& p) const;
    int keyOf(const Piece& p) const;
    // hd nullptr: the game's art, with this index. heading: whose picture it is, so how it is placed.
    struct Shown { SDL_Texture* hd; int index; size_t slot; Heading heading = Heading::None; };
    Shown pictureOf(const Piece& p) const;
    // The pack has this character frame (as cache_ numbers them), and it is still to be loaded.
    bool awaited(int key) const { return pack_ && !hdFailed_ && cache_.pending(key); }
    void markDrawn(const Shown& shown);
    void fail();

    SDL_Renderer* renderer_;
    bool supported_ = false, ok_ = false;
    Texture canvas_, ui_, over_;         // over_: of drawOver, made when first needed
    int width_ = 0;                      // of all three, original pixels
    Texture atlas_, backdrop_, extras_;  // made from the game's art with artPal_
    std::vector<uint8_t> art_;           // the game's bytes in atlas_
    Palette artPal_;
    uint32_t artSerial_ = 0;             // the snapshot they were taken for
    bool anyExtras_ = false;

    // The pack's pieces, a texture each: tiles (of season_), characters, icons,
    // backdrop, characters walking straight, in-betweens. What is loaded of the characters is up to cache_.
    struct HdPiece {
        Texture texture;  // none: the game's art is shown
        bool tried = false;  // not for characters
    };
    std::vector<HdPiece> hd_;
    std::vector<Change> changes_;  // the pack's, by view, from, then to
    ArtCache cache_;
    size_t artLimit_ = size_t(256) << 20;
    int waiting_ = 0, tilesWaiting_ = 0;
    bool betweensFailed_ = false;  // the driver refused one: load no more of them
    ArtPack *pack_ = nullptr, *hdFrom_ = nullptr;  // hdFrom_: the pack hd_ was loaded from
    int season_ = -1;                              // the n of the CUBESn.GFX in art_
    double artBudget_ = 0.005;
    bool hdFailed_ = false;  // the driver refused a texture: load no more
};

}  // namespace rh
