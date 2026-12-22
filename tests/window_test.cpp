// The starting window: its shape, that it fits the desktop, and that leaving
// fullscreen returns to it. On SDL's dummy desktop, 1024 x 768.
#define SDL_MAIN_HANDLED  // an ordinary main(), on Windows too
#include <SDL.h>

#include <cstdio>
#include <memory>

#include "video.h"

using namespace rh;

namespace {

int fails = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++fails;
}

bool is(const SDL_Rect& r, int x, int y, int w, int h) { return r.x == x && r.y == y && r.w == w && r.h == h; }

void fits() {
    const SDL_Rect desktop{0, 0, 1920, 1040};
    const WindowBorders none{}, some{30, 8, 8, 8};
    check(is(startingWindow(1152, 720, desktop, none), 384, 160, 1152, 720), "room enough: as asked, in the middle");
    check(is(startingWindow(1152, 720, {100, 40, 1152, 720}, none), 100, 40, 1152, 720), "just enough room");
    check(is(startingWindow(1152, 720, {0, 0, 1024, 768}, none), 0, 64, 1024, 640), "too wide: smaller, same shape");
    check(is(startingWindow(1920, 1200, desktop, none), 128, 0, 1664, 1040), "too tall: smaller, same shape");
    check(is(startingWindow(1536, 960, {-1920, 0, 1536, 800}, none), -1792, 0, 1280, 800), "a desktop to the left");
    const SDL_Rect framed = startingWindow(1920, 1200, desktop, some);
    check(framed.x >= 8 && framed.y >= 30 && framed.x + framed.w + 8 <= 1920 && framed.y + framed.h + 8 <= 1040,
          "the title bar and borders fit too");
    check(framed.h == 1002 && framed.w == 1603, "and it is no smaller than that takes");
    check(startingWindow(1152, 720, {0, 0, 0, 0}, none).w > 0, "a desktop of no size");
}

void opens(int width, int scale, bool fullscreen, int w, int h, int frame) {
    auto video = std::make_unique<Video>();
    check(video->init("test", width, scale, fullscreen), "a window opens");
    if (!video->window()) return;
    auto size = [&](int wantW, int wantH) {
        int gotW = 0, gotH = 0;
        SDL_GetWindowSize(video->window(), &gotW, &gotH);
        if (gotW != wantW || gotH != wantH) std::printf("%dx%d instead of %dx%d\n", gotW, gotH, wantW, wantH);
        return gotW == wantW && gotH == wantH;
    };
    if (fullscreen) video->toggleFullscreen();
    check(size(w, h), "the starting size");
    check(video->widthForWindow() == frame, "the picture's width in it");
    int x = 0, y = 0, x2 = 0, y2 = 0;
    SDL_GetWindowPosition(video->window(), &x, &y);
    video->toggleFullscreen();
    check(size(1024, 768), "fullscreen");
    video->toggleFullscreen();
    SDL_GetWindowPosition(video->window(), &x2, &y2);
    check(size(w, h) && x == x2 && y == y2, "and back to the same window");
    video->shutdown();
}

}  // namespace

int main(int, char**) {
    fits();
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::printf("SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    for (const bool fullscreen : {false, true}) {
        opens(Video::WIDE_W, 2, fullscreen, 768, 480, 384);
        opens(Video::WIDE_W, 3, fullscreen, 1024, 640, 384);  // 1152 x 720 doesn't fit
        opens(Video::W, 3, fullscreen, 960, 720, 320);
    }
    SDL_Quit();
    std::printf(fails ? "FAIL: %d checks\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
