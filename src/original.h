#pragma once
#include <string>

#include "assets.h"
#include "video.h"

namespace rh {

struct OriginalOptions {
    bool headless = false;  // no window presentation (testing)
    bool newGame = false;   // don't resume the newest save
    bool calendar = true;   // the Year / Season / Day panel on the play screen
    bool solidText = true;  // speech text in one colour (the original fades it)
    int frames = 0;         // >0: quit after this many frontend frames (~60/s)
    std::string shot;       // BMP written when quitting after `frames`
    // Test script: "frame:cmd args;..." with cmd = click X Y | rclick X Y |
    // move X Y | key SCANCODE(hex) | shot FILE.bmp | pad BUTTON 0|1 |
    // stick X Y (left stick, -1..1) | shotscene FILE.bmp (the scene canvas) |
    // devicereset (as if the graphics device had lost its textures) |
    // targetsreset (as if only its render targets, as Direct3D 9 does when the
    // window changes size) | frames (the changes of character frame so far)
    std::string script;
    bool sound = true;
    bool widescreen = true;  // widen the world view to the window's shape
    int width = 0;           // fixed frame width (0 = from the window)
    bool screenSpeed = false; // 8-way walking: equal screen speed instead of ground speed
    bool centreSprites = true; // anchor sprites on their feet (widescreen renderer)
    bool smoothScroll = true;  // glide the camera between the game's positions
    bool smoothMotion = true;  // glide the characters between the game's positions
    bool classicGraphics = false;  // the original-resolution renderer in the live view too
    std::string artPack;    // folder with full-colour art (src/artpack.h), UTF-8; empty = none
    std::string wav;        // capture audio to a WAV file (testing)
};

// Runs the recompiled original game. Returns a process exit code.
int runOriginal(const DataDir& dir, char language, const std::string& saveDir, Video& video,
                const OriginalOptions& opt);

}  // namespace rh
