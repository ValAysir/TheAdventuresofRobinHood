#include "video.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

namespace rh {

std::array<uint32_t, 256> argbColours(const Palette& pal) {
    std::array<uint32_t, 256> argb;
    for (size_t i = 0; i < 256; ++i)
        argb[i] = 0xFF000000u | (uint32_t(pal.rgb[i * 3]) << 16) | (uint32_t(pal.rgb[i * 3 + 1]) << 8) |
                  pal.rgb[i * 3 + 2];
    return argb;
}

SDL_Rect startingWindow(int w, int h, const SDL_Rect& usable, const WindowBorders& borders) {
    const int roomW = std::max(1, usable.w - borders.left - borders.right);
    const int roomH = std::max(1, usable.h - borders.top - borders.bottom);
    const double fit = std::min({1.0, double(roomW) / w, double(roomH) / h});
    w = std::clamp(int(w * fit + 0.5), 1, roomW);
    h = std::clamp(int(h * fit + 0.5), 1, roomH);
    return {usable.x + borders.left + (roomW - w) / 2, usable.y + borders.top + (roomH - h) / 2, w, h};
}

bool Video::init(const std::string& title, int width, int scale, bool fullscreen, bool headless) {
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    if (headless) flags |= SDL_WINDOW_HIDDEN;
    if (const char* hz = headless ? std::getenv("RH_FAKE_HZ") : nullptr) fakeHz_ = std::max(0.0, std::atof(hz));
    SDL_Rect at{int(SDL_WINDOWPOS_CENTERED), int(SDL_WINDOWPOS_CENTERED), width * scale, 240 * scale}, usable;
    const bool fit = !headless && SDL_GetDisplayUsableBounds(0, &usable) == 0;
    if (fit) at = startingWindow(width * scale, 240 * scale, usable, {});
    window_ = SDL_CreateWindow(title.c_str(), at.x, at.y, at.w, at.h, flags);
    if (!window_) return false;
    if (fit) {
        askedW_ = width * scale;
        askedH_ = 240 * scale;
    }
    if (!headless) {
        // Render targets are for the scene canvas; the classic picture does without.
        const Uint32 wanted = SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC;
        renderer_ = SDL_CreateRenderer(window_, -1, wanted | SDL_RENDERER_TARGETTEXTURE);
        if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, wanted);
    }
    if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer_) return false;
    if (!fullscreen) fitBorders();  // now, as making the renderer may make the window anew
    return true;
}

// Only once there is a window with borders can the system say how thick they are.
void Video::fitBorders() {
    WindowBorders b;
    SDL_Rect usable;
    if (askedW_ > 0 && SDL_GetWindowBordersSize(window_, &b.top, &b.left, &b.bottom, &b.right) == 0 &&
        SDL_GetDisplayUsableBounds(std::max(0, SDL_GetWindowDisplayIndex(window_)), &usable) == 0) {
        const SDL_Rect at = startingWindow(askedW_, askedH_, usable, b);
        SDL_SetWindowSize(window_, at.w, at.h);
        SDL_SetWindowPosition(window_, at.x, at.y);
    }
    askedW_ = 0;  // from now on its size is the player's business
}

bool Video::softwareRendering() const {
    SDL_RendererInfo info;
    return SDL_GetRendererInfo(renderer_, &info) == 0 && (info.flags & SDL_RENDERER_SOFTWARE) != 0;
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
    double cx, cy;
    windowToCanvas(wx, wy, cx, cy);
    fx = int(std::floor(cx / 5));
    fy = int(std::floor(cy / 6));
}

void Video::windowToCanvas(int wx, int wy, double& cx, double& cy) const {
    // window (logical) -> renderer output pixels -> frame
    int lw = 1, lh = 1, ow = 1, oh = 1;
    if (window_) SDL_GetWindowSize(window_, &lw, &lh);
    if (renderer_) SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    const double sx = double(ow) / std::max(1, lw), sy = double(oh) / std::max(1, lh);
    SDL_Rect d;
    displayRect(ow, oh, d);
    cx = (wx * sx - d.x) * width_ * 5 / std::max(1, d.w);
    cy = (wy * sy - d.y) * H * 6 / std::max(1, d.h);
}

void Video::present() {
    if (texWidth_ != width_) {
        if (texture_) SDL_DestroyTexture(texture_);
        texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width_, H);
        texWidth_ = texture_ ? width_ : 0;  // no texture: try again next frame
    }
    const std::array<uint32_t, 256> lut = argbColours(pal_);
    const int n = width_ * H;
    for (int i = 0; i < n; ++i) rgba_[i] = lut[fb_[i]];
    SDL_UpdateTexture(texture_, nullptr, rgba_.data(), width_ * 4);
    show(texture_);
}

double Video::refreshRate() const {
    if (fakeHz_ > 0) return fakeHz_;
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(renderer_, &info) != 0 || !(info.flags & SDL_RENDERER_PRESENTVSYNC)) return 0;
    if (softwareRendering()) return 0;  // it has that flag even when it wasn't asked to wait
    SDL_DisplayMode mode;
    const int display = SDL_GetWindowDisplayIndex(window_);
    return display >= 0 && SDL_GetCurrentDisplayMode(display, &mode) == 0 ? mode.refresh_rate : 0;
}

void Video::skipPresent() const {
    if (fakeHz_ <= 0) return;
    using Clock = std::chrono::steady_clock;
    const auto period = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / fakeHz_));
    std::this_thread::sleep_until(Clock::time_point((Clock::now().time_since_epoch() / period + 1) * period));
}

void Video::presentCanvas(SDL_Texture* canvas) {
    SDL_SetTextureScaleMode(canvas, SDL_ScaleModeLinear);
    show(canvas);
}

void Video::devicesReset() {
    if (texture_) SDL_DestroyTexture(texture_);
    texture_ = nullptr;
    texWidth_ = 0;
}

void Video::show(SDL_Texture* frame) {
    int ow, oh;
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    SDL_Rect dst;
    displayRect(ow, oh, dst);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    SDL_RenderCopy(renderer_, frame, nullptr, &dst);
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

bool Video::saveCanvasBMP(SDL_Texture* canvas, const std::string& path) {
    int w = 0, h = 0;
    if (SDL_QueryTexture(canvas, nullptr, nullptr, &w, &h) != 0) return false;
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGB888);
    if (!s) return false;
    SDL_Texture* const before = SDL_GetRenderTarget(renderer_);
    const bool ok = SDL_SetRenderTarget(renderer_, canvas) == 0 &&
                    SDL_RenderReadPixels(renderer_, nullptr, s->format->format, s->pixels, s->pitch) == 0 &&
                    SDL_SaveBMP(s, path.c_str()) == 0;
    SDL_SetRenderTarget(renderer_, before);
    SDL_FreeSurface(s);
    return ok;
}

void Video::toggleFullscreen() {
    const bool fs = SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(window_, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (fs && askedW_ > 0) {  // it started in fullscreen: a window for the first time
        SDL_PumpEvents();     // X11 tells of the borders in an event
        fitBorders();
    }
}

}  // namespace rh
