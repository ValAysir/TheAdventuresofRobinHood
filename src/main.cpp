// The Adventures of Robin Hood (Millennium, 1991) - modern engine reimplementation.
// Requires the original DOS data files.
#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <memory>
#include <vector>
#include <algorithm>
#include <cctype>
#include <climits>

#include "game.h"
#include "original.h"
#include "report.h"

namespace fs = std::filesystem;
using namespace rh;

namespace {

struct Options {
    std::string data;
    char lang = 'E';
    int scale = 3;
    bool fullscreen = false;
    std::string shot;        // headless: write a BMP after N ticks and exit
    std::string shotState = "world";
    int shotTicks = 1;
    int season = 0;
    int camX = INT32_MIN, camY = INT32_MIN;
    bool viewer = false;     // asset/world viewer instead of the game
    bool headless = false;
    int frames = 0;
    std::string script;
    bool sound = true;
    std::string wav;
    bool widescreen = true;
    int width = 0;
    bool screenSpeed = false;
    bool centreSprites = true;
    bool smoothScroll = true;
    bool smoothMotion = true;
    bool classicGraphics = false;
    std::string artPack;     // folder; empty: "hd" next to the program, if there
    bool useArtPack = true;
    bool newGame = false;
    bool calendar = true;
    bool solidText = true;
};

const char* kUsage =
        "robinhood [options] [DATA_FOLDER]\n"
        "  --data DIR        folder with the original DOS files (ISOVGA.EXE, *.GFX, ...)\n"
        "  --lang E|F|G|I    language of the rules file (default E)\n"
        "  --scale N         size of the starting window: N x 384x240 (default 3), smaller\n"
        "                    if it wouldn't fit the desktop; N x 320x240 with --no-widescreen\n"
        "  --fullscreen\n"
        "  --shot FILE.bmp   render one frame headlessly and exit (testing)\n"
        "  --shot-state S    title|world|aerial|paused|gallery\n"
        "  --season N        0-3\n"
        "  --cam X Y         world camera position\n"
        "  --viewer          asset/world viewer instead of the game\n"
        "  --frames N        quit after N frames (with --shot: screenshot, testing)\n"
        "  --headless        no window (testing)\n"
        "  --no-sound        don't load the AdLib driver\n"
        "  --no-widescreen   keep the original 4:3 view\n"
        "  --width N         fixed frame width 320-640 (default: fit the window)\n"
        "  --walk-speed M    ground (default) or screen: speed of straight up/down/left/right walking\n"
        "  --no-sprite-centring  draw sprites at their original (off-centre) positions\n"
        "  --no-smooth-scroll    let the camera jump as in the original\n"
        "  --no-smooth-motion    let the characters hop as in the original\n"
        "  --classic-graphics    draw the game's view at the original resolution\n"
        "  --art-pack DIR    folder with full-colour art (default: hd next to the program);\n"
        "                    F8 switches between it and the original while playing\n"
        "  --no-art-pack     original art only\n"
        "  --new-game        start a new game instead of resuming the newest save\n"
        "  --no-calendar     hide the Year / Season / Day panel\n"
        "  --gradient-text   keep the original shaded speech text\n"
        "  --wav FILE        also record the audio to a WAV file\n"
        "The world is drawn anew, or from the art pack, in widescreen only; a 4:3 window\n"
        "keeps the old drawing of it. The pack's interface (its ui folder) shows at any\n"
        "window shape, but not with --classic-graphics or without graphics acceleration.\n"
        "The title and the map, and with --no-widescreen everything, keep the old\n"
        "drawing.\n";

void usage() {
    std::puts(kUsage);
    // A Windows GUI build has no console: show it in a box as well.
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "The Adventures of Robin Hood", kUsage, nullptr);
}

bool looksLikeData(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_directory(p, ec)) return false;
    return !DataDir(p.u8string()).resolve("ISOMAP.DTA").empty();
}

std::string findData(const std::string& requested, const char* argv0) {
    if (!requested.empty()) return requested;
    std::vector<fs::path> c = {"data", "the-adventures-of-robin-hood", "../the-adventures-of-robin-hood",
                               "../../the-adventures-of-robin-hood"};
    if (char* base = SDL_GetBasePath()) {
        fs::path b = fs::u8path(base);
        SDL_free(base);
        c.push_back(b / "data");
        c.push_back(b / "../the-adventures-of-robin-hood");
        c.push_back(b / "../../the-adventures-of-robin-hood");
    }
    (void)argv0;
    for (auto& p : c)
        if (looksLikeData(p)) return p.u8string();
    return {};
}

// The art pack's folder (UTF-8), empty for none.
std::string findArtPack(const Options& o) {
    if (!o.useArtPack) return {};
    if (!o.artPack.empty()) return o.artPack;
    std::string dir;
    if (char* base = SDL_GetBasePath()) {
        dir = std::string(base) + "hd";
        SDL_free(base);
    }
    std::error_code ec;
    return fs::is_directory(fs::u8path(dir), ec) ? dir : std::string();
}

// argv is UTF-8 on Windows too: SDL2main makes it from the wide command line.
bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--data") o.data = next();
        else if (a == "--lang") o.lang = static_cast<char>(std::toupper(next()[0]));
        else if (a == "--scale") o.scale = std::max(1, std::atoi(next()));
        else if (a == "--fullscreen") o.fullscreen = true;
        else if (a == "--shot") o.shot = next();
        else if (a == "--shot-state") o.shotState = next();
        else if (a == "--season") o.season = std::atoi(next());
        else if (a == "--cam") { o.camX = std::atoi(next()); o.camY = std::atoi(next()); }
        else if (a == "--viewer") o.viewer = true;
        else if (a == "--headless") o.headless = true;
        else if (a == "--frames") o.frames = std::atoi(next());
        else if (a == "--script") o.script = next();
        else if (a == "--no-sound") o.sound = false;
        else if (a == "--no-widescreen") o.widescreen = false;
        else if (a == "--width") o.width = std::atoi(next());
        else if (a == "--walk-speed") o.screenSpeed = std::string(next()) == "screen";
        else if (a == "--no-sprite-centring") o.centreSprites = false;
        else if (a == "--no-smooth-scroll") o.smoothScroll = false;
        else if (a == "--no-smooth-motion") o.smoothMotion = false;
        else if (a == "--classic-graphics") o.classicGraphics = true;
        else if (a == "--art-pack") o.artPack = next();
        else if (a == "--no-art-pack") o.useArtPack = false;
        else if (a == "--new-game") o.newGame = true;
        else if (a == "--no-calendar") o.calendar = false;
        else if (a == "--gradient-text") o.solidText = false;
        else if (a == "--wav") o.wav = next();
        else if (a == "-h" || a == "--help") { usage(); return false; }
        else if (!a.empty() && a[0] != '-' && fs::is_directory(fs::u8path(a))) o.data = a;  // bare folder = data folder
        else {
            const std::string msg = "Unknown option: " + a + "\n\n" + kUsage;
            reportError(msg.c_str(), nullptr);
            return false;
        }
    }
    if (!std::strchr("EFGI", o.lang)) o.lang = 'E';
    return true;
}

Game::State stateFromName(const std::string& s) {
    if (s == "title") return Game::State::Title;
    if (s == "aerial") return Game::State::Aerial;
    if (s == "paused") return Game::State::Paused;
    if (s == "gallery") return Game::State::Gallery;
    return Game::State::World;
}

int runHeadless(Game& game, const Options& o) {
    auto vp = std::make_unique<Video>();  // offscreen: only the framebuffer is used
    Video& v = *vp;
    Input in;
    game.start(stateFromName(o.shotState));
    for (int t = 0; t < o.shotTicks; ++t) game.tick(in);
    game.render(v);
    if (!v.saveBMP(o.shot)) {
        std::fprintf(stderr, "SaveBMP failed: %s\n", SDL_GetError());
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    if (!parse(argc, argv, o)) return 1;

    if (o.headless) SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    const bool headless = o.viewer && !o.shot.empty();
    if (SDL_Init(headless ? 0 : (SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS)) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    const std::string dataDir = findData(o.data, argv[0]);
    if (dataDir.empty()) {
        const char* msg =
            "Could not find the original game files.\n"
            "Run with --data <folder containing ISOMAP.DTA, SCREEN.GFX, ERULES.PRG ...>\n"
            "or copy them into a 'data' folder next to the executable.";
        std::fprintf(stderr, "%s\n", msg);
        reportError(msg, nullptr);
        SDL_Quit();
        return 1;
    }

    if (!o.viewer) try {
        auto videoPtr = std::make_unique<Video>();
        Video& video = *videoPtr;
        if (!video.init("The Adventures of Robin Hood", o.widescreen ? Video::WIDE_W : Video::W, o.scale,
                        o.fullscreen, o.headless)) {
            reportError((std::string("Could not open a window: ") + SDL_GetError()).c_str(), nullptr);
            SDL_Quit();
            return 1;
        }
        std::string saveDir = "saves";
        if (char* pref = SDL_GetPrefPath("RobinHoodPort", "RobinHood")) {
            saveDir = pref;
            SDL_free(pref);
        }
        OriginalOptions oo;
        oo.headless = o.headless;
        oo.frames = o.frames;
        oo.shot = o.shot;
        oo.script = o.script;
        oo.sound = o.sound;
        oo.widescreen = o.widescreen;
        oo.width = o.width;
        oo.screenSpeed = o.screenSpeed;
        oo.centreSprites = o.centreSprites;
        oo.smoothScroll = o.smoothScroll;
        oo.smoothMotion = o.smoothMotion;
        oo.classicGraphics = o.classicGraphics;
        oo.artPack = findArtPack(o);
        oo.newGame = o.newGame;
        oo.calendar = o.calendar;
        oo.solidText = o.solidText;
        oo.wav = o.wav;
        const int rc = runOriginal(DataDir(dataDir), o.lang, saveDir, video, oo);
        video.shutdown();
        SDL_Quit();
        return rc;
    } catch (const std::exception& ex) {
        reportError(ex.what(), nullptr);
        SDL_Quit();
        return 1;
    }

    try {
        auto gamePtr = std::make_unique<Game>(DataDir(dataDir), o.lang);
        Game& game = *gamePtr;
        game.setSeason(o.season);
        if (o.camX != INT32_MIN) game.setCamera(o.camX, o.camY);
        if (headless) {
            int rc = runHeadless(game, o);
            SDL_Quit();
            return rc;
        }

        auto videoPtr = std::make_unique<Video>();
        Video& video = *videoPtr;
        if (!video.init("The Adventures of Robin Hood", Video::W, o.scale, o.fullscreen)) {
            reportError((std::string("Could not open a window: ") + SDL_GetError()).c_str(), nullptr);
            return 1;
        }
        Input input;
        input.init();
        game.start();

        const double tickMs = 1000.0 / 50.0;  // original PIT rate (divisor 0x5D37)
        double acc = 0;
        Uint64 last = SDL_GetPerformanceCounter();
        const double freq = double(SDL_GetPerformanceFrequency());
        while (game.running()) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT) game.requestQuit();
                if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F11) video.toggleFullscreen();
                if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_RETURN &&
                    (e.key.keysym.mod & KMOD_ALT)) {
                    video.toggleFullscreen();
                    continue;
                }
                input.handleEvent(e);
            }
            const Uint64 now = SDL_GetPerformanceCounter();
            acc += (now - last) * 1000.0 / freq;
            last = now;
            if (acc > 250) acc = 250;  // avoid spiral after a stall
            bool ticked = false;
            while (acc >= tickMs) {
                game.tick(input);
                input.beginFrame();  // presses are consumed by exactly one tick
                ticked = true;
                acc -= tickMs;
            }
            game.render(video);
            video.present();
            if (!ticked) SDL_Delay(1);
        }
        input.shutdown();
        video.shutdown();
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Error: %s\n", ex.what());
        reportError(ex.what(), nullptr);
        SDL_Quit();
        return 1;
    }
    SDL_Quit();
    return 0;
}
