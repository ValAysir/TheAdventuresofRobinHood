// 8-bit indexed framebuffer (320x200, or wider for widescreen) presented
// through SDL with the original's pixel aspect (VGA mode 13h pixels are 5:6).
#pragma once
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "assets.h"

namespace rh {

// The palette as opaque SDL_PIXELFORMAT_ARGB8888 values.
std::array<uint32_t, 256> argbColours(const Palette& pal);

struct WindowBorders { int top = 0, left = 0, bottom = 0, right = 0; };

// Where a w x h window opens: in the middle of the desktop's usable part, made
// smaller in the same shape if it and its borders wouldn't fit.
SDL_Rect startingWindow(int w, int h, const SDL_Rect& usable, const WindowBorders& borders);

class Video {
public:
    static constexpr int W = 320, H = 200, MAX_W = 640;
    static constexpr int WIDE_W = 384;  // the picture's width in a 16:10 window

    // The window starts at width x 240 times scale, or as much as fits the
    // desktop. headless: a hidden window and SDL's software renderer.
    bool init(const std::string& title, int width, int scale, bool fullscreen, bool headless = false);
    void shutdown();

    uint8_t* pixels() { return fb_.data(); }  // stride = width()
    int width() const { return width_; }
    void setWidth(int w) { width_ = std::clamp(w, W, MAX_W) & ~1; }
    // Width that fills the window at the original pixel aspect (for widescreen).
    int widthForWindow() const;
    void setPalette(const Palette& p) { pal_ = p; }
    void clear(uint8_t c = 0) { std::fill(fb_.begin(), fb_.end(), c); }
    void blit(const Bytes& src) { std::copy_n(src.begin(), std::min<size_t>(src.size(), size_t(W * H)), fb_.begin()); }
    // Convert window coordinates to framebuffer coordinates.
    void windowToFrame(int wx, int wy, int& fx, int& fy) const;
    // The same on the scene canvas, 5 x 6 of its pixels to one of the framebuffer's.
    void windowToCanvas(int wx, int wy, double& cx, double& cy) const;
    void present();
    // Refreshes a second of the display the window is on now, as the system
    // reports it. 0 if presenting doesn't wait for it, or headless.
    double refreshRate() const;
    // Headless, in place of presenting: with RH_FAKE_HZ=N (a test aid) wait
    // for the next refresh of a pretend N Hz display, which refreshRate reports.
    void skipPresent() const;
    // Show a finished canvas in the same place, scaled smoothly.
    void presentCanvas(SDL_Texture* canvas);
    // The graphics device lost its textures: make new ones from here on.
    void devicesReset();

    bool saveBMP(const std::string& path) const;  // works without a window
    bool saveCanvasBMP(SDL_Texture* canvas, const std::string& path);
    void toggleFullscreen();
    void setAspectCorrect(bool on) { aspect_ = on; }
    bool aspectCorrect() const { return aspect_; }
    SDL_Window* window() const { return window_; }
    SDL_Renderer* renderer() const { return renderer_; }
    bool softwareRendering() const;  // SDL draws without the graphics chip

private:
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    // On the heap: Windows threads get a 1 MB stack and a Video lives in main().
    std::vector<uint8_t> fb_ = std::vector<uint8_t>(size_t(MAX_W) * H, 0);
    std::vector<uint32_t> rgba_ = std::vector<uint32_t>(size_t(MAX_W) * H, 0);
    int width_ = W, texWidth_ = 0;
    double fakeHz_ = 0;
    SDL_Rect lastDst_{0, 0, 1, 1};
    int askedW_ = 0, askedH_ = 0;  // the starting window, until its borders are allowed for
    void fitBorders();
    void show(SDL_Texture* frame);
    void displayRect(int ow, int oh, SDL_Rect& dst) const;
    Palette pal_;
    bool aspect_ = true;  // VGA mode 13h pixels are 5:6 (display 320x240)
};

}  // namespace rh
