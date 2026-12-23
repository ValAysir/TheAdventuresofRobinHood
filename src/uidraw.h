// Paints a UiList over a finished canvas with SDL. Pictures and lines of text
// become textures the first time they are shown and stay until they are no
// longer used, so a frame costs a few copies.
#pragma once
#include <SDL.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "uiart.h"
#include "uilist.h"

namespace rh {

class UiDraw {
public:
    // art must outlive this.
    UiDraw(SDL_Renderer* renderer, UiArt& art) : renderer_(renderer), art_(art) {}

    // Paint the list; everything in it must be of groups that are on. light: how
    // bright the game shows its picture now (SceneDraw::dimming). False if something
    // couldn't be drawn, with one line in the log: the canvas may have part of the
    // list on it. Either ok() or a group's UiArt::has() is false from then on.
    bool draw(const UiList& list, SDL_Texture* canvas, SDL_Color light = {255, 255, 255, 255});
    // How far a line of text goes, in canvas pixels. 0 without a typeface.
    int textWidth(const std::string& words, int size);

    bool ok() const { return ok_; }  // the driver does what is asked
    void retry() { ok_ = true; }     // after a reset of any kind: it gets another try
    void devicesReset();             // the graphics device lost the textures: make them again

    int made() const { return made_; }  // textures made so far (for the tests)

private:
    struct Destroy { void operator()(SDL_Texture* t) const { SDL_DestroyTexture(t); } };
    using Texture = std::unique_ptr<SDL_Texture, Destroy>;
    struct Line {
        Texture texture;  // none: nothing to see
        SDL_Rect at{};    // from the start of the text on its baseline
        uint32_t used = 0;
    };
    static constexpr uint32_t KEEP_LINES = 600;  // draws without it before a line of text is dropped

    Texture upload(int w, int h, const uint32_t* argb);
    SDL_Texture* picture(const UiPiece& piece);  // nullptr if the file or the driver failed
    Line* line(const std::string& words, int size);  // the same
    bool drawItem(const UiItem& item, SDL_Color light);
    bool copyPlate(SDL_Texture* t, const UiPiece& piece, const SDL_Rect& at);

    SDL_Renderer* renderer_;
    UiArt& art_;
    std::map<std::string, Texture> pictures_;
    std::map<std::pair<std::string, int>, Line> lines_;
    uint32_t draws_ = 0;
    int made_ = 0;
    bool ok_ = true;
};

}  // namespace rh
