#include "video.h"

#include <algorithm>

namespace rh {

bool Video::init(const std::string& title, int scale, bool fullscreen) {
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    window_ = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               W * scale, 240 * scale, flags);
    if (!window_) return false;
    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer_) return false;
    return renderer_ != nullptr;
}

void Video::shutdown() {
    if (texture_) SDL_DestroyTexture(texture_);
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    texture_ = nullptr;
    renderer_ = nullptr;
    window_ = nullptr;
}

void Video::displayRect(int ow, int oh, SDL_Rect& dst) const {
    // Display aspect of the frame: width_ x 200 pixels that are 5:6 (4:3 at 320).
    const double targetAspect = aspect_ ? (width_ * 5.0) / (H * 6.0) : double(width_) / H;
    int dw = ow, dh = int(ow / targetAspect + 0.5);
    if (dh > oh) {
        dh = oh;
        dw = int(oh * targetAspect + 0.5);
    }
    dst = {(ow - dw) / 2, (oh - dh) / 2, dw, dh};
}

int Video::widthForWindow() const {
    if (!renderer_) return width_;
    int ow, oh;
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    if (oh <= 0) return W;
    const double pixelAspect = aspect_ ? 6.0 / 5.0 : 1.0;
    const int w = int(H * double(ow) / oh * pixelAspect + 0.5);
    return std::clamp(w, W, MAX_W) & ~1;
}

void Video::windowToFrame(int wx, int wy, int& fx, int& fy) const {
    // window (logical) -> renderer output pixels -> frame
    int lw = 1, lh = 1, ow = 1, oh = 1;
    if (window_) SDL_GetWindowSize(window_, &lw, &lh);
    if (renderer_) SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    const double sx = double(ow) / std::max(1, lw), sy = double(oh) / std::max(1, lh);
    SDL_Rect d;
    displayRect(ow, oh, d);
    fx = int((wx * sx - d.x) * width_ / std::max(1, d.w));
    fy = int((wy * sy - d.y) * H / std::max(1, d.h));
}

void Video::present() {
    if (texWidth_ != width_) {
        if (texture_) SDL_DestroyTexture(texture_);
        texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width_, H);
        texWidth_ = width_;
    }
    std::array<uint32_t, 256> lut;
    for (int i = 0; i < 256; ++i)
        lut[i] = 0xFF000000u | (uint32_t(pal_.rgb[i * 3]) << 16) | (uint32_t(pal_.rgb[i * 3 + 1]) << 8) |
                 pal_.rgb[i * 3 + 2];
    const int n = width_ * H;
    for (int i = 0; i < n; ++i) rgba_[i] = lut[fb_[i]];
    SDL_UpdateTexture(texture_, nullptr, rgba_.data(), width_ * 4);

    int ow, oh;
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    SDL_Rect dst;
    displayRect(ow, oh, dst);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    SDL_RenderCopy(renderer_, texture_, nullptr, &dst);
    SDL_RenderPresent(renderer_);
}

bool Video::saveBMP(const std::string& path) const {
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, width_, H, 8, SDL_PIXELFORMAT_INDEX8);
    if (!s) return false;
    SDL_Color cols[256];
    for (int i = 0; i < 256; ++i) cols[i] = {pal_.rgb[i * 3], pal_.rgb[i * 3 + 1], pal_.rgb[i * 3 + 2], 255};
    SDL_SetPaletteColors(s->format->palette, cols, 0, 256);
    for (int y = 0; y < H; ++y)
        std::copy_n(fb_.data() + y * width_, width_, static_cast<uint8_t*>(s->pixels) + y * s->pitch);
    const bool ok = SDL_SaveBMP(s, path.c_str()) == 0;
    SDL_FreeSurface(s);
    return ok;
}

void Video::toggleFullscreen() {
    const bool fs = SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(window_, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}

}  // namespace rh
