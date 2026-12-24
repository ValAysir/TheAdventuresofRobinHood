// Runs the recompiled original game (src/generated) inside the port's window.
// Keyboard -> PC scancodes; mouse -> INT 33h; controller -> virtual mouse.
#include "original.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <memory>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

#include "artcache.h"
#include "artpack.h"
#include "controller.h"
#include "gamepointer.h"
#include "glide.h"
#include "hud.h"
#include "mousehand.h"
#include "panelstate.h"
#include "pendingsaves.h"
#include "scene.h"
#include "scenedraw.h"
#include "widescreen.h"
#include "recomp/machine.h"
#include "report.h"
#include "calendar.h"
#include "savemenu.h"
#include "saves.h"
#include "speech.h"
#include "storypicture.h"
#include "uilayer.h"
#include "uistatus.h"
#include "uiwindows.h"

namespace rh {

namespace {

uint8_t pcScancode(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) {
        static const uint8_t letters[26] = {0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                            0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C};
        return letters[s - SDL_SCANCODE_A];
    }
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return uint8_t(0x02 + (s - SDL_SCANCODE_1));
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F10) return uint8_t(0x3B + (s - SDL_SCANCODE_F1));
    switch (s) {
        case SDL_SCANCODE_0: return 0x0B;
        case SDL_SCANCODE_ESCAPE: return 0x01;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return 0x1C;
        case SDL_SCANCODE_SPACE: return 0x39;
        case SDL_SCANCODE_BACKSPACE: return 0x0E;
        case SDL_SCANCODE_TAB: return 0x0F;
        case SDL_SCANCODE_MINUS: return 0x0C;
        case SDL_SCANCODE_EQUALS: return 0x0D;
        case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return 0x1D;
        case SDL_SCANCODE_LSHIFT: return 0x2A;
        case SDL_SCANCODE_RSHIFT: return 0x36;
        case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return 0x38;
        case SDL_SCANCODE_UP: case SDL_SCANCODE_KP_8: return 0x48;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_KP_2: return 0x50;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_KP_4: return 0x4B;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_KP_6: return 0x4D;
        case SDL_SCANCODE_HOME: case SDL_SCANCODE_KP_7: return 0x47;
        case SDL_SCANCODE_PAGEUP: case SDL_SCANCODE_KP_9: return 0x49;
        case SDL_SCANCODE_END: case SDL_SCANCODE_KP_1: return 0x4F;
        case SDL_SCANCODE_PAGEDOWN: case SDL_SCANCODE_KP_3: return 0x51;
        case SDL_SCANCODE_KP_5: return 0x4C;
        case SDL_SCANCODE_COMMA: return 0x33;
        case SDL_SCANCODE_PERIOD: return 0x34;
        case SDL_SCANCODE_SLASH: return 0x35;
        default: return 0;
    }
}

struct Pad {
    SDL_GameController* gc = nullptr;
    float fx = 160, fy = 100;  // sub-pixel pointer (left stick on the crystal-ball map)
    bool a = false, b = false;  // previous A/B (map mode)
    bool escDown = false;       // B sent Escape (map mode)
    bool inMap = false;
    bool parked = false;        // pointer moved out of sight since the pad took over
    PadState prev;              // last frame's pad (menu edges)
    float repeat = 0;           // menu navigation auto-repeat timer
};

PadState readPad(SDL_GameController* gc) {
    PadState p;
    if (!gc) return p;
    auto ax = [&](SDL_GameControllerAxis a) { return SDL_GameControllerGetAxis(gc, a) / 32767.f; };
    auto bt = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(gc, b) != 0; };
    p.connected = true;
    p.lx = ax(SDL_CONTROLLER_AXIS_LEFTX);
    p.ly = ax(SDL_CONTROLLER_AXIS_LEFTY);
    p.rx = ax(SDL_CONTROLLER_AXIS_RIGHTX);
    p.ry = ax(SDL_CONTROLLER_AXIS_RIGHTY);
    p.lt = ax(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    p.rt = ax(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    p.a = bt(SDL_CONTROLLER_BUTTON_A);
    p.b = bt(SDL_CONTROLLER_BUTTON_B);
    p.x = bt(SDL_CONTROLLER_BUTTON_X);
    p.y = bt(SDL_CONTROLLER_BUTTON_Y);
    p.lb = bt(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    p.rb = bt(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    p.start = bt(SDL_CONTROLLER_BUTTON_START);
    p.back = bt(SDL_CONTROLLER_BUTTON_BACK);
    p.l3 = bt(SDL_CONTROLLER_BUTTON_LEFTSTICK);
    p.r3 = bt(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
    p.up = bt(SDL_CONTROLLER_BUTTON_DPAD_UP);
    p.down = bt(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    p.left = bt(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    p.right = bt(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    return p;
}

bool setPadField(PadState& p, const std::string& name, bool v) {
    struct F { const char* n; bool PadState::*m; };
    static const F fields[] = {{"a", &PadState::a},       {"b", &PadState::b},       {"x", &PadState::x},
                               {"y", &PadState::y},       {"lb", &PadState::lb},     {"rb", &PadState::rb},
                               {"start", &PadState::start}, {"back", &PadState::back}, {"up", &PadState::up},
                               {"down", &PadState::down}, {"left", &PadState::left}, {"right", &PadState::right},
                               {"r3", &PadState::r3}};
    for (const auto& f : fields)
        if (name == f.n) { p.*(f.m) = v; return true; }
    if (name == "lt") { p.lt = v ? 1.f : 0.f; return true; }
    if (name == "rt") { p.rt = v ? 1.f : 0.f; return true; }
    return false;
}

// "Loading": a dark frame with the word in the middle (palette: the game's).
void drawLoading(Video& video, const Palette& pal) {
    const uint8_t black = nearestColour(pal, 0, 0, 0), ink = nearestColour(pal, 245, 230, 190);
    std::fill(video.pixels(), video.pixels() + size_t(video.width()) * Video::H, black);
    const char* t = "Loading...";
    drawText(video.pixels(), video.width(), (video.width() - textWidth(t)) / 2, Video::H / 2 - 4, t, ink);
}

}  // namespace

int runOriginal(const DataDir& dir, char language, const std::string& saveDir, Video& video, const OriginalOptions& opt) {
    Pad pad;
    for (int i = 0; i < SDL_NumJoysticks() && !pad.gc; ++i)
        if (SDL_IsGameController(i)) pad.gc = SDL_GameControllerOpen(i);

    int framesLeft = opt.frames;
    struct Step { int frame; std::string cmd; std::string a, b; };
    std::vector<Step> script;
    {
        std::stringstream ss(opt.script);
        std::string item;
        while (std::getline(ss, item, ';')) {
            const auto colon = item.find(':');
            if (colon == std::string::npos) continue;
            Step s;
            s.frame = std::atoi(item.substr(0, colon).c_str());
            std::stringstream is(item.substr(colon + 1));
            is >> s.cmd >> s.a >> s.b;
            script.push_back(s);
        }
    }
    int frameNo = 0;
    ControllerScheme scheme;
    scheme.setStepSpeedScreen(opt.screenSpeed);
    struct { bool up = false, down = false, left = false, right = false; } arrows;
    auto arrowKey = [&](SDL_Scancode sc) {
        return sc == SDL_SCANCODE_UP      ? &arrows.up
               : sc == SDL_SCANCODE_DOWN  ? &arrows.down
               : sc == SDL_SCANCODE_LEFT  ? &arrows.left
               : sc == SDL_SCANCODE_RIGHT ? &arrows.right
                                          : nullptr;
    };
    Picture screenArt;
    try {
        screenArt = loadPicture(dir, "SCREEN.GFX");
    } catch (const std::exception& ex) {
        reportError(ex.what(), opt.headless ? nullptr : video.window());
        if (pad.gc) SDL_GameControllerClose(pad.gc);
        return 1;
    }
    Picture pauseArt;  // the status screen (floppy / bin / ear), to recognise it
    try {
        pauseArt = loadPicture(dir, "PAUSE.GFX");
    } catch (const std::exception&) {
    }
    Widescreen wide(screenArt);
    wide.setCentreSprites(opt.centreSprites);
    wide.setSmoothScroll(opt.smoothScroll);
    Widescreen::Layout layout;
    std::unique_ptr<ArtPack> artPack;  // only if there's something in it
    bool hdArt = false;                // it's switched on (F8)
    // The layered renderer for the live view; without it, or whenever it can't
    // draw, everything goes through the classic frame in video.pixels().
    std::unique_ptr<SceneDraw> stage;
    if (opt.widescreen && !opt.classicGraphics) {
        if (opt.headless || !video.softwareRendering()) stage = std::make_unique<SceneDraw>(video.renderer());
        else logLine("Graphics: no graphics acceleration, using the classic renderer");  // the canvas takes ~70 ms
    }
    if (stage && !opt.artPack.empty()) {
        artPack = std::make_unique<ArtPack>(opt.artPack);
        if (artPack->empty()) artPack.reset();
        hdArt = artPack != nullptr;
        stage->setArtPack(artPack.get());
        if (opt.headless) stage->setArtBudget(1e9);  // test pictures show the pack at once
    }
    // The interface in high resolution, over the canvas: group by group, whatever the pack has all of.
    std::unique_ptr<UiLayer> uiLayer;
    if (artPack) {
        uiLayer = std::make_unique<UiLayer>(video.renderer(), *artPack);
        uiLayer->prepare();
    }
    Glide glide;
    glide.setEnabled(opt.smoothMotion);
    // Where the characters are drawn now. Counts the changes of frame on the
    // way: how often each was seen, Robin's apart from the others', and by the
    // pictures for his heading ("side", "up", "down" or "").
    struct SeenChange {
        bool robin;
        int from, to;
        std::string view;
        bool operator<(const SeenChange& o) const {
            return std::tie(robin, from, to, view) < std::tie(o.robin, o.from, o.to, o.view);
        }
    };
    std::map<SeenChange, int> frameChanges;
    auto posesNow = [&](recomp::Machine& m, double dt) -> const std::vector<CharPose>& {
        const std::vector<CharPose>& poses = glide.update(m.viewSnapshot(), dt);
        const size_t robin = m.ds16(0x0004);
        for (const Glide::Change& c : glide.changed()) {
            const bool his = c.who == robin;
            ++frameChanges[{his, c.from, c.to, his ? viewName(viewOf(c.heading)) : ""}];
        }
        return poses;
    };
    std::vector<uint8_t> uiOnBlack, uiOnWhite, uiMask;  // the UI layer, see drawStage
    bool statusUp = false;  // the status screen (Robin's portrait) is showing
    std::vector<uint8_t> screen320(Video::W * Video::H);  // the game's screen, without its pointer
    MouseHand mouseHand;
    SDL_Point mouseAt{0, 0};  // in the window
    PointerChoice hand;       // of this frame
    PointerLifter lifter;
    GamePointer pointer;
    PanelWatch panelWatch;
    SpeechWatch speechWatch;
    Speech speech;
    StoryPictures stories([&](const std::string& name) { return loadPicture(dir, name); });
    PanelState panel;
    StatusScreen status;
    // With the pad in use, the button HUD replaces the icon panel.
    auto hudShown = [&](const recomp::Machine& m) { return scheme.active() && !ControllerScheme::mapMode(m); };
    // Work out the next frame: what it shows, its width and scrolling. With
    // `still` no time passes (a second look at the same moment). Returns the
    // seconds since the last one.
    Uint64 lastCompose = SDL_GetPerformanceCounter();
    auto prepareFrame = [&](recomp::Machine& m, bool still = false) {
        const Uint64 nowC = SDL_GetPerformanceCounter();
        float cdt = float(nowC - lastCompose) / float(SDL_GetPerformanceFrequency());
        if (opt.headless) cdt = 1.0f / 60.0f;  // deterministic in tests
        if (still) cdt = 0;
        else lastCompose = nowC;
        std::copy_n(m.vram(), screen320.size(), screen320.begin());
        const uint8_t* const ds = m.memory() + recomp::Machine::CODE_SEG * 16;
        const uint32_t icons = uint32_t(m.ds16(0x2174)) * 16 + m.ds16(0x2172);
        pointer = lifter.lift(ds, icons ? m.memory() + icons : nullptr, screen320.data());
        panel = panelWatch.read(ds, screen320.data());
        const Picture* const story = stories.look(m.memory(), screen320.data());
        // Not of the status screen and others that never have a caption.
        const uint8_t* const under = story && captionSpot(stories.name()) ? story->pixels.data() : nullptr;
        speech = speechWatch.look(m.memory(), screen320.data(), under);
        status = readStatus(ds, screen320.data(), pauseArt);
        int w = Video::W;
        if (opt.widescreen) w = opt.width > 0 ? opt.width : (opt.headless ? 426 : video.widthForWindow());
        video.setWidth(w);
        wide.setHidePanel(hudShown(m));
        layout = wide.prepare(m, screen320.data(), video.width(), cdt, lifter.lifted(), speechWatch.pixels(),
                              under);
        video.setPalette(m.palette());
        return cdt;
    };
    auto hudInput = [&](const recomp::Machine& m) {
        HudInput in = hudInputFrom(m, screen320.data(), screenArt.pixels.data());
        in.layer = scheme.layer();
        return in;
    };
    // Of what lies on the frame's 8-bit part, `without` draws this.
    auto leftOut = [](UiLayer* without) {
        return Widescreen::Without{without && without->on(UiGroup::Panel), without && without->on(UiGroup::Pointer),
                                   without && without->on(UiGroup::Speech)};
    };
    // Paint the prepared frame the classic way, into `out`: the game's screen,
    // widened, + HUD and target bracket. Leaves out what `without` draws.
    auto paintFrame = [&](recomp::Machine& m, uint8_t* out, UiLayer* without = nullptr) {
        const Palette pal = m.palette();
        const Widescreen::Without left = leftOut(without);
        const bool newPad = without && without->on(UiGroup::Pad);
        const int w = video.width();
        wide.paint(m, screen320.data(), out, left);
        // Port overlays go on the composed frame: panel items at their place,
        // view items following the (possibly scrolling) world.
        if (wide.liveView()) {
            const bool hud = hudShown(m);
            if (!layout.world && (hud || left.panel)) {
                // 4:3: repaint the panel strip with plain foliage from the art
                for (int y = 0; y < Video::H; ++y)
                    for (int x = 0; x < 64; ++x)
                        out[y * w + layout.pictureX + x] = screenArt.pixels[size_t(y * 320 + 38 + x % 20)];
                if (!left.pointer)  // on the strip, if the pad isn't in use
                    for (const ScreenPixel& p : wide.onTop().pointer) out[p.at] = p.colour;
            }
            if (hud && !newPad) {
                if (layout.world) drawHud(out, w, pal, hudInput(m));
                else drawHud(out, w, pal, hudInput(m), layout.pictureX, true);
            }
        }
        if (ControllerScheme::mapMode(m) || statusUp || newPad) {
            // no target bracket on the crystal-ball map or the status screen
        } else if (layout.world)
            scheme.drawOverlay(m, out, w, pal, 0, layout.viewX + layout.scrollX, 16 + layout.scrollY);
        else
            scheme.drawOverlay(m, out, w, pal, layout.pictureX, layout.pictureX + 64, 16);
    };
    PadState scripted;      // test script input, merged with the real pad
    bool scriptedPad = false;
    std::vector<std::pair<int, int>> pendingUps;  // frame, button (1=left 2=right) or key<<8
    Uint64 lastFrame = SDL_GetPerformanceCounter();

    // Save slots (src/saves.h): saves are taken at the main loop's safe point;
    // loading restarts the game with the slot served as STATUS.DTA and
    // fast-forwards (turbo, title skipped) until the live view shows.
    SaveStore store(saveDir);
    store.migrateLegacy();
    int startSlot = opt.newGame ? -1 : store.newest();
    bool restartPending = false;
    int restartSlot = -1;
    bool loading = false;
    PendingSaves pendingSaves;  // written at the next safe point
    bool quitting = false;      // the window was closed
    float toastLeft = 0;      // seconds the "Saved" note still shows
    bool saveFailed = false;  // it says that instead
    Uint64 lastLoadingPresent = 0;
    int loadingFrames = 0;
    bool backPrev = false;
    // Status screen (Robin's portrait): its floppy opens the save window, its
    // bin offers a new game (STATUS_BUTTONS in uistatus.h).
    int statusSel = 0;
    bool newGamePrompt = false;
    SaveMenu menu;
    SlotList slots{};
    SlotPictures slotPictures;  // while the window is open
    auto refreshSlots = [&]() {
        for (int i = 0; i < SLOT_COUNT; ++i) {
            slots[size_t(i)] = store.meta(i);
            slotPictures[size_t(i)] = slotPicture(slots[size_t(i)], store.picture(i));
        }
    };
    auto openMenu = [&](bool saveTab) {
        refreshSlots();
        menu.open(saveTab);
    };
    // The last view picture, for save thumbnails (the status screen covers it): the
    // small one, and what the large one is made of, where the canvas can't show it.
    std::vector<uint8_t> liveThumb, livePicture;
    double thumbAge = 0;  // seconds of play since it was taken
    std::array<uint8_t, 768> liveThumbPal{};
    // A save whose picture is still to be taken: a season's first view, which is when
    // the game saves by itself, has the original's art until the pack's is loaded.
    struct { int slot = -1; std::vector<uint8_t> status; double age = 0; } pictureDue;
    constexpr double PICTURE_WAITS = 3;  // seconds of play, at most
    // How the canvas last showed the game in play, to draw that again for a save.
    struct { bool any = false; Widescreen::Layout layout; std::vector<CharPose> poses; uint32_t serial = 0; } lastPlay;
    uint32_t seenSeasonChanges = 0;
    // Calendar (src/calendar.h): the game keeps season and day; the port counts years.
    int year = 1;
    int lastSeasonByte = -1;
    auto statusScreenShown = [&](const uint8_t* screen) {
        if (pauseArt.pixels.size() != 64000) return false;
        const StatusButton& b = STATUS_BUTTONS[0];
        int same = 0, all = 0;
        for (int y = b.y0; y < b.y1; ++y)
            for (int x = b.x0; x < b.x1; ++x, ++all) same += screen[y * 320 + x] == pauseArt.pixels[size_t(y * 320 + x)];
        return same * 10 >= all * 9;
    };
    auto requestLoad = [&](int slot) {
        restartPending = true;
        restartSlot = slot;
    };
    auto canQuickSave = [&]() { return !loading && !restartPending && !menu.isOpen() && !statusUp && !newGamePrompt; };
    // The large picture for a save: the view as last seen in play, only the world. Drawn
    // for the purpose: reading the canvas back makes the program wait for the graphics
    // chip, which is all right now and then but not in every frame.
    auto takePicture = [&](recomp::Machine& m, Image& out) {
        if (stage && stage->ok() && lastPlay.any) {
            const recomp::ViewSnapshot& s = m.viewSnapshot();
            const Widescreen::Layout& at = lastPlay.layout;
            const SDL_Point origin = SceneDraw::viewOrigin(at);
            const bool same = s.serial == lastPlay.serial && lastPlay.poses.size() == s.chars.size();
            std::vector<Piece> pieces = buildScene(s, same ? lastPlay.poses : restPoses(s), m.memory(),
                                                   {at.width, origin.x, origin.y, opt.centreSprites});
            pieces.erase(std::remove_if(pieces.begin(), pieces.end(),
                                        [](const Piece& p) { return p.kind == Piece::Beam; }),
                         pieces.end());
            // Round the middle of the game's view.
            const int left = std::clamp(at.viewX + recomp::ViewSnapshot::VW / 2 - PICTURE_W / 2, 0,
                                        at.width - PICTURE_W);
            const bool drawn = stage->draw(m, pieces, at, wide.viewExtras(m), screenArt, screenArt.palette, nullptr,
                                           nullptr);
            if (drawn && !stage->complete() && pictureDue.age < PICTURE_WAITS) return false;
            if (drawn &&
                stage->shrunk({left * SX, 0, PICTURE_W * SX, PICTURE_H * SY}, PICTURE_W, PICTURE_H, out))
                return true;
        }
        if (livePicture.size() != size_t(PICTURE_W) * PICTURE_H) return false;
        out.w = PICTURE_W;
        out.h = PICTURE_H;
        out.rgba.clear();
        for (const uint8_t c : livePicture) {
            for (size_t k = 0; k < 3; ++k) out.rgba.push_back(liveThumbPal[size_t(c) * 3 + k]);
            out.rgba.push_back(255);
        }
        return true;
    };
    // Leaves it due if there is more art to come, but not when this run ends.
    auto takePictureDue = [&](recomp::Machine& m) {
        if (quitting || restartPending) pictureDue.age = PICTURE_WAITS;
        const Uint64 began = SDL_GetPerformanceCounter();
        Image picture;
        const bool taken = takePicture(m, picture);
        if (!taken && stage && stage->ok() && !stage->complete() && pictureDue.age < PICTURE_WAITS) return;
        const Uint64 drawn = SDL_GetPerformanceCounter();
        const bool stored = taken && store.writePicture(pictureDue.slot, pictureDue.status, picture);
        if (std::getenv("RH_WATCH_SAVE")) {  // diagnostics: what a save costs
            const double ms = 1000.0 / double(SDL_GetPerformanceFrequency());
            std::fprintf(stderr, "[save] slot %d: picture %.1f ms, its file %.1f ms%s, after %.2f s\n", pictureDue.slot,
                         double(drawn - began) * ms, double(SDL_GetPerformanceCounter() - drawn) * ms,
                         stored ? "" : " (none)", pictureDue.age);
        }
        pictureDue.slot = -1;
    };
    auto takeSave = [&](recomp::Machine& m, int slot) {
        SlotMeta meta;
        meta.savedAt = int64_t(std::time(nullptr));
        const GameDate date = gameDate(year, m.ds8(SEASON_BYTE), m.ds8(COUNT_BYTE));
        meta.season = date.season;
        meta.year = year;
        meta.day = date.valid() ? date.day : 0;
        if (!liveThumb.empty()) {  // the view as last seen in play
            meta.thumbW = 80;
            meta.thumbH = 50;
            meta.thumb = liveThumb;
            meta.pal = liveThumbPal;
        }
        const std::vector<uint8_t> data = m.statusBlock();
        const Uint64 began = SDL_GetPerformanceCounter();
        saveFailed = !store.write(slot, data, meta);
        toastLeft = 1.5f;
        if (saveFailed) {
            pictureDue.slot = -1;
            logLine(("Couldn't write " + store.path(slot)).c_str());
            return;
        }
        if (std::getenv("RH_WATCH_SAVE"))
            std::fprintf(stderr, "[save] slot %d: files %.1f ms\n", slot,
                         double(SDL_GetPerformanceCounter() - began) * 1000.0 /
                                                                              double(SDL_GetPerformanceFrequency()));
        // The save is safe now, whatever becomes of its picture.
        if (pictureDue.slot >= 0 && pictureDue.slot != slot) {  // the last save's now or never
            pictureDue.age = PICTURE_WAITS;
            takePictureDue(m);
        }
        pictureDue = {slot, data, 0};
        takePictureDue(m);
    };

    // Keys the port handles itself (never passed to the game). True if used.
    auto portKey = [&](SDL_Scancode sc, bool down) {
        if (sc == SDL_SCANCODE_F5) {  // quick save
            if (down && canQuickSave()) pendingSaves.ask(QUICK);
            return true;
        }
        if (sc == SDL_SCANCODE_F9) {  // quick load
            if (down && !loading && !restartPending) {
                const SlotMeta q = store.meta(QUICK);
                if (q.used && !q.damaged) requestLoad(QUICK);
            }
            return true;
        }
        if (sc == SDL_SCANCODE_F8) {  // original or full-colour art
            if (down && artPack) {
                hdArt = !hdArt;
                stage->setArtPack(hdArt ? artPack.get() : nullptr);
                uiLayer->switchOn(hdArt);
                uiLayer->prepare();
            }
            return true;
        }
        return false;
    };

    // Yellow box over the status screen icon the pad would use.
    auto drawStatusHighlight = [&](recomp::Machine& m, uint8_t* px) {
        const StatusButton& b = STATUS_BUTTONS[statusSel];
        const uint8_t yellow = nearestColour(m.palette(), 255, 230, 40);
        const int ox = layout.world ? 0 : layout.pictureX, W = video.width();
        const int x0 = ox + b.x0 - 2, x1 = ox + b.x1 + 1, y0 = std::max(0, b.y0 - 2), y1 = b.y1 + 1;
        for (int x = x0; x <= x1; ++x) { px[y0 * W + x] = yellow; px[y1 * W + x] = yellow; }
        for (int y = y0; y <= y1; ++y) { px[y * W + x0] = yellow; px[y * W + x1] = yellow; }
    };
    // Which pointer this frame has, and the system's arrow with it.
    auto pickPointer = [&](const recomp::Machine* m) {
        hand = PointerChoice();  // the arrow, while loading
        if (m) {
            MouseHand::Frame f;
            const Uint32 flags = opt.headless ? SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_MOUSE_FOCUS
                                              : SDL_GetWindowFlags(video.window());
            f.focused = (flags & SDL_WINDOW_INPUT_FOCUS) != 0;
            f.inWindow = (flags & SDL_WINDOW_MOUSE_FOCUS) != 0;
            f.ourWindow = menu.isOpen() || newGamePrompt;
            f.padInUse = scheme.active();
            f.padView = hudShown(*m) && wide.liveView();
            f.handArt = stage && stage->ok() && uiLayer && uiLayer->on(UiGroup::Pointer);
            video.windowToCanvas(mouseAt.x, mouseAt.y, f.canvasX, f.canvasY);
            hand = mouseHand.choose(*m, layout, pointer, f);
        }
        if (hand.arrow) wide.dropPointer();
        const int arrow = hand.arrow ? SDL_ENABLE : SDL_DISABLE;
        if (SDL_ShowCursor(SDL_QUERY) != arrow) SDL_ShowCursor(arrow);
    };
    // The windows are on parchment: then their places are too.
    auto windowsHd = [&] { return stage && stage->ok() && uiLayer && uiLayer->on(UiGroup::Windows); };
    constexpr const char* NEW_GAME = "Start a new game?";
    // What the interface shows now, whichever way it is drawn. poses: where the
    // characters are drawn, nullptr = where the game has them (4:3).
    auto uiState = [&](const recomp::Machine& m, const std::vector<CharPose>* poses) {
        UiState state;
        const bool hud = hudShown(m);
        if (wide.liveView() && !statusUp) {
            state.view = hud ? UiState::View::Pad : UiState::View::Panel;
            state.panel = panel;
            state.layer = scheme.layer();
            const ControllerScheme::Bracket bracket = scheme.bracket(m);
            const size_t target = size_t(std::max(0, scheme.target()));
            if (bracket.shown && !ControllerScheme::mapMode(m) && (!poses || target < poses->size())) {
                state.bracket.shown = true;
                state.bracket.armed = bracket.armed;
                if (poses) {
                    const SDL_Point origin = SceneDraw::viewOrigin(layout);
                    const SpritePos at = spritePos(m.viewSnapshot(), (*poses)[target]);
                    state.bracket.x = origin.x + int(std::lround(at.x * SX));
                    state.bracket.y = origin.y + int(std::lround(at.y * SY));
                } else {
                    state.bracket.x = (layout.pictureX + 64 + m.ds8(uint16_t(0x59C3 + target))) * SX;
                    state.bracket.y = (16 + m.ds8(uint16_t(0x59EB + target))) * SY;
                }
            }
        }
        if (wide.liveView() && !statusUp) {
            state.speech.traces = wide.onTop().speech || m.viewSnapshot().marker >= 0;
            state.speech.shown = speech.shown;
            state.speech.covered = menu.isOpen();
            state.speech.words = speech.words;
            state.speech.speaker = speech.speaker;
            state.speech.serial = speech.serial;
            if (!newGamePrompt) {
                const SDL_Point origin = poses ? SceneDraw::viewOrigin(layout)
                                               : SDL_Point{(layout.pictureX + 64) * SX, 16 * SY};
                state.speech.tip = speakerTip(m.viewSnapshot(), poses, speech.speaker, origin.x, origin.y,
                                              const_cast<recomp::Machine&>(m).memory(), poses && opt.centreSprites);
            }
        } else if (!wide.liveView() && captionSpot(stories.name())) {  // the caption of a picture
            state.speech.picture = stories.name();
            state.speech.pictureX = layout.pictureX * SX;
            state.speech.traces = !speechWatch.pixels().empty();
            state.speech.shown = speech.shown;
            state.speech.covered = menu.isOpen() || newGamePrompt;
            state.speech.words = speech.words;
            state.speech.serial = speech.serial;
        }
        state.pointer.shown = hand.hand == PointerChoice::AtGame || hand.hand == PointerChoice::AtMouse;
        state.pointer.green = mouseHand.green() && !menu.isOpen() && !newGamePrompt;
        state.pointer.x = mouseHand.tipX();
        state.pointer.y = mouseHand.tipY();
        if (opt.calendar && wide.liveView() && !statusUp && !menu.isOpen() && !newGamePrompt &&
            !ControllerScheme::mapMode(m))
            state.date = gameDate(year, m.ds8(SEASON_BYTE), m.ds8(COUNT_BYTE));
        state.saved = toastLeft > 0;
        state.saveFailed = saveFailed;
        state.status = status;
        if (scheme.active() && !menu.isOpen() && !newGamePrompt) state.status.chosen = statusSel;
        state.saves = saveWindow(menu, slots, slotPictures);
        state.newGame.shown = newGamePrompt;
        state.newGame.words = NEW_GAME;
        if (mouseHand.inUse() && (menu.isOpen() || newGamePrompt)) {
            double x, y;
            video.windowToCanvas(mouseAt.x, mouseAt.y, x, y);
            const int w = video.width() * SX;
            state.newGame.pointed = state.saves.pointedAnswer = questionAt(w, x, y);
            const int row = menu.confirming() ? -1 : saveWindowAt(w, x, y, false).slot;
            if (menu.isOpen() && row >= 0 && state.saves.rows[size_t(row)].usable) state.saves.pointed = row;
        }
        return state;
    };
    // Port UI over the frame `out`: status highlight, save window, prompt, note.
    // Leaves out what `without` draws. Only writes to `out`, and changes nothing
    // else: drawScene runs it twice.
    auto drawUi = [&](recomp::Machine& m, uint8_t* out, UiLayer* without = nullptr) {
        const bool newStatus = status.shown && without && without->on(UiGroup::Status);
        if (statusUp && !newStatus && !menu.isOpen() && !newGamePrompt && scheme.active()) drawStatusHighlight(m, out);
        if (!(without && without->on(UiGroup::Windows))) {
            if (menu.isOpen()) menu.draw(out, video.width(), m.palette(), slots);
            if (newGamePrompt) drawPrompt(out, video.width(), m.palette(), NEW_GAME);
        }
        drawNotes(out, video.width(), m.palette(), wide.onTop(), uiState(m, nullptr), without);
    };
    // The layered renderer shows the prepared frame.
    auto onStage = [&](bool statusShown) { return stage && stage->ok() && layout.world && !statusShown; };
    // Paint the prepared frame on the scene canvas, characters at `poses`, dt
    // seconds after the last one, without what `without` draws. nullptr if the driver can't.
    auto drawScene = [&](recomp::Machine& m, const std::vector<CharPose>& poses, double dt, UiLayer* without) {
        const recomp::ViewSnapshot& s = m.viewSnapshot();
        const Palette pal = m.palette();
        const int w = video.width(), target = scheme.target();
        const SDL_Point origin = SceneDraw::viewOrigin(layout);
        const SceneView view{w, origin.x, origin.y, opt.centreSprites};
        std::vector<Piece> pieces = buildScene(s, poses, m.memory(), view);
        if (artPack) stage->setCast(castNear(s, poses, view, m.ds16(0x0004)), dt);
        const Widescreen::Without left = leftOut(without);
        if (left.speech)
            pieces.erase(std::remove_if(pieces.begin(), pieces.end(),
                                        [](const Piece& p) { return p.kind == Piece::Beam; }),
                         pieces.end());
        // Mostly there is no 8-bit UI: all of it is drawn in high resolution, over this.
        if (without && without->showsAll(uiState(m, &poses)) && wide.onTop().boxOf(left.speech).w == 0 &&
            (left.pointer || wide.onTop().pointer.empty()) && !statusUp)
            return stage->draw(m, pieces, layout, wide.viewExtras(), screenArt, pal, nullptr, nullptr);
        // The UI routines only write pixels, so what they cover is what comes
        // out the same on two different backgrounds.
        auto paintUi = [&](std::vector<uint8_t>& out, uint8_t background) {
            out.assign(size_t(w) * Video::H, background);
            wide.paintOverlays(out.data(), screen320.data(), left);
            const bool newPad = without && without->on(UiGroup::Pad);
            if (hudShown(m) && !newPad) drawHud(out.data(), w, pal, hudInput(m));
            if (!newPad && target >= 0 && target < int(poses.size()) && !ControllerScheme::mapMode(m)) {
                // On this layer it moves in whole original pixels.
                const SpritePos at = spritePos(s, poses[size_t(target)]);
                scheme.drawBracket(m, out.data(), w, pal, layout.viewX + int(std::lround(layout.scrollFx + at.x)),
                                   16 + int(std::lround(layout.scrollFy + at.y)));
            }
            drawUi(m, out.data(), without);
        };
        paintUi(uiOnBlack, 0);
        paintUi(uiOnWhite, 255);
        uiMask.resize(uiOnBlack.size());
        for (size_t k = 0; k < uiMask.size(); ++k) uiMask[k] = uiOnBlack[k] == uiOnWhite[k];
        return stage->draw(m, pieces, layout, wide.viewExtras(), screenArt, pal, uiOnBlack.data(), uiMask.data());
    };
    // The frame's canvas, with the high-resolution interface where it is on.
    auto showLayer = [&](recomp::Machine& m, const UiState& state, const UiLayer::DrawRest& drawRest) {
        const Palette pal = m.palette();
        // Pictures and the status screen have palettes of their own. The game keeps the
        // one it fades in or out, at full brightness, at DS:455A (0080:489C, 4900).
        const Palette full = wide.liveView() ? screenArt.palette
                                             : paletteFromVga(m.memory() + recomp::Machine::CODE_SEG * 16 + 0x455A);
        return uiLayer->show(*stage, {video.width(), pal, wide.onTop(), SceneDraw::dimming(pal, full)}, state,
                             drawRest);
    };
    auto drawStage = [&](recomp::Machine& m, const std::vector<CharPose>& poses, double dt) {
        if (!uiLayer) return drawScene(m, poses, dt, nullptr);
        return showLayer(m, uiState(m, &poses),
                         [&](UiLayer* without) { return drawScene(m, poses, std::exchange(dt, 0.0), without); });
    };
    // The classic frame with the high-resolution interface over it: 4:3 and what isn't
    // the live view. nullptr: there is none of that to show, or the driver can't. A
    // pointer that comes and goes doesn't count: the picture is scaled a little differently
    // this way, which would show.
    std::vector<uint8_t> flat;
    auto drawFlat = [&](recomp::Machine& m) -> SDL_Texture* {
        if (!uiLayer || !stage->ok()) return nullptr;
        const UiState state = uiState(m, nullptr);
        if (!uiLayer->on(UiGroup::Pointer) && !uiLayer->shows(state)) return nullptr;
        return showLayer(m, state, [&](UiLayer* without) {
            flat.resize(size_t(video.width()) * Video::H);
            paintFrame(m, flat.data(), without);
            drawUi(m, flat.data(), without);
            return stage->drawFrame(flat.data(), video.width(), m.palette());
        });
    };
    auto takeThumb = [&] {
        const int fw = video.width(), x0 = std::max(0, (fw - 320) / 2);
        liveThumb.resize(80 * 50);
        for (int y = 0; y < 50; ++y)
            for (int x = 0; x < 80; ++x) liveThumb[size_t(y * 80 + x)] = video.pixels()[(y * 4 + 2) * fw + x0 + x * 4 + 2];
        livePicture.resize(size_t(PICTURE_W) * PICTURE_H);
        for (int y = 0; y < PICTURE_H; ++y)
            std::copy_n(video.pixels() + y * fw + x0, PICTURE_W, livePicture.data() + y * PICTURE_W);
        liveThumbPal = screenArt.palette.rgb;  // the view's own: it may be fading at this moment
        thumbAge = 0;
    };
    // Draw and present one frame. The classic frame is painted when the canvas can't
    // be, and when a save thumbnail (from play only) or the final --shot is made from it.
    auto showFrame = [&](recomp::Machine& m, bool inPlay) {
        const float cdt = prepareFrame(m);
        const bool statusShown = statusScreenShown(screen320.data());
        const bool staged = onStage(statusShown);
        const bool canThumb = inPlay && wide.liveView() && !statusShown;
        if (canThumb) thumbAge += cdt;
        if (canThumb && !staged) lastPlay.any = false;  // play goes on without the canvas: what that had is old
        const bool thumbDue = canThumb && (liveThumb.empty() || thumbAge >= 0.5);
        statusUp = statusShown;
        if (!menu.isOpen()) slotPictures = {};
        pickPointer(&m);
        bool classic = thumbDue || !opt.shot.empty();
        if (classic) paintFrame(m, video.pixels());
        if (thumbDue) takeThumb();
        SDL_Texture* canvas = nullptr;
        if (staged) {
            const std::vector<CharPose>& poses = posesNow(m, cdt);
            if (canThumb) {
                lastPlay.any = true;
                lastPlay.layout = layout;
                lastPlay.poses = poses;
                lastPlay.serial = m.viewSnapshot().serial;
            }
            if (!opt.headless) canvas = drawStage(m, poses, cdt);
        } else {
            glide.reset();  // nobody glides in from before a picture, the map or a menu
            if (!opt.headless) canvas = drawFlat(m);
        }
        if (!classic && !canvas && !opt.headless) {
            classic = true;
            paintFrame(m, video.pixels());
        }
        if (classic) drawUi(m, video.pixels());
        if (canvas) video.presentCanvas(canvas);
        else if (!opt.headless) video.present();
        else video.skipPresent();
        if (canThumb && pictureDue.slot >= 0) {
            pictureDue.age += cdt;
            if (!staged || stage->complete() || pictureDue.age >= PICTURE_WAITS) takePictureDue(m);
        }
    };
    auto handleMenu = [&](const MenuResult& r) {
        if (r.kind == MenuResult::Save) {
            pendingSaves.ask(r.slot, statusUp);
            menu.close();
        } else if (r.kind == MenuResult::Load) {
            menu.close();
            requestLoad(r.slot);
        }
    };
    auto statusUse = [&](int which, recomp::Machine* m) {
        if (which == 0) openMenu(true);
        else if (which == 1) newGamePrompt = true;
        else if (m) {  // ear: the game's own F3
            m->keyEvent(0x3D, true);
            m->keyEvent(0x3D, false);
        }
    };
    // Keys for the save window, the new-game prompt and the status screen.
    // True when used (not passed to the game).
    auto uiKey = [&](SDL_Scancode sc, bool down) {
        // The screen is closing for a save: only a quick load still counts, and waits for it.
        if (statusUp && pendingSaves.leaving()) return down && sc != SDL_SCANCODE_F9;
        if (menu.isOpen()) {
            if (!down) return true;
            switch (sc) {
                case SDL_SCANCODE_UP: handleMenu(menu.input(MenuInput::Up, slots)); break;
                case SDL_SCANCODE_DOWN: handleMenu(menu.input(MenuInput::Down, slots)); break;
                case SDL_SCANCODE_LEFT: handleMenu(menu.input(MenuInput::Left, slots)); break;
                case SDL_SCANCODE_RIGHT: handleMenu(menu.input(MenuInput::Right, slots)); break;
                case SDL_SCANCODE_TAB: handleMenu(menu.input(MenuInput::TabNext, slots)); break;
                case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: handleMenu(menu.input(MenuInput::Confirm, slots)); break;
                case SDL_SCANCODE_ESCAPE: handleMenu(menu.input(MenuInput::Back, slots)); break;
                default: break;
            }
            return true;
        }
        if (newGamePrompt) {
            if (down && (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER)) { newGamePrompt = false; requestLoad(-1); }
            if (down && sc == SDL_SCANCODE_ESCAPE) newGamePrompt = false;
            return true;
        }
        if (statusUp && (sc == SDL_SCANCODE_F1 || sc == SDL_SCANCODE_F2)) {
            if (down) statusUse(sc == SDL_SCANCODE_F1 ? 0 : 1, nullptr);
            return true;
        }
        return false;
    };
    // Mouse buttons for the same. True when used.
    // clicks: how many came quickly one after the other on this spot, as SDL counts them. at: when.
    auto uiClick = [&](int wx, int wy, int button, bool down, int clicks, Uint32 at) {
        if (statusUp && pendingSaves.leaving()) return down;
        int fx, fy;
        video.windowToFrame(wx, wy, fx, fy);
        double cx, cy;
        video.windowToCanvas(wx, wy, cx, cy);
        if (menu.isOpen()) {
            if (down && button == SDL_BUTTON_LEFT)
                handleMenu(menu.press(windowsHd() ? saveWindowAt(video.width() * SX, cx, cy, menu.confirming())
                                                  : menu.spotAt(fx, fy, video.width()), slots, clicks, at));
            if (down && button == SDL_BUTTON_RIGHT) handleMenu(menu.input(MenuInput::Back, slots));
            return true;
        }
        if (newGamePrompt) {
            const Answer answer = !down                          ? Answer::None
                                  : button == SDL_BUTTON_RIGHT   ? Answer::No
                                  : button != SDL_BUTTON_LEFT    ? Answer::None
                                  : windowsHd()                  ? questionAt(video.width() * SX, cx, cy)
                                                                 : promptAt(fx, fy, video.width(), NEW_GAME);
            if (answer != Answer::None) newGamePrompt = false;
            if (answer == Answer::Yes) requestLoad(-1);
            return true;
        }
        if (statusUp && button == SDL_BUTTON_LEFT) {
            const int ox = layout.toOriginalX(fx);
            for (int i = 0; i < 2; ++i) {
                const StatusButton& b = STATUS_BUTTONS[i];
                if (ox >= b.x0 && ox < b.x1 && fy >= b.y0 && fy < b.y1) {
                    if (down) statusUse(i, nullptr);
                    return true;
                }
            }
        }
        return false;
    };

    auto texturesLost = [&]() {
        video.devicesReset();
        if (stage) stage->devicesReset();
        if (uiLayer) {
            uiLayer->devicesReset();
            uiLayer->prepare();
        }
    };
    auto targetsLost = [&]() {
        if (stage) stage->targetsReset();
        if (uiLayer) uiLayer->retry();
    };

    // The mouse is at this point of the window, and was used last.
    auto mouseMoved = [&](int wx, int wy) {
        mouseAt = {wx, wy};
        mouseHand.setInUse(true);
        scheme.mouseUsed();
        pad.parked = false;
    };

    // Ends any wait of the game's for a key; no icon has it.
    auto pressEscape = [&](recomp::Machine& m) {
        m.keyEvent(0x01, true);
        pendingUps.push_back({frameNo + recomp::framesLasting(4, m.paceHz()), 0x01 << 8});
    };

    bool leftUpOwed = false;
    recomp::Machine* mp = nullptr;
    auto frontend = [&](recomp::Machine& m) {
        m.setDisplayPaced(video.refreshRate());  // the window may have moved to another display
        auto& mouse = m.mouse();
        bool moved = false, ld = false, lu = false, rd = false, ru = false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            // An arrow key let go is let go, whatever has the keys now: nobody tells of it again.
            if (e.type == SDL_KEYUP) {
                if (bool* const arrow = arrowKey(e.key.keysym.scancode)) *arrow = false;
                m.keyLetGo(pcScancode(e.key.keysym.scancode));  // A S Z X
            }
            // On the way out: the game may still be led to its safe point, by the port alone.
            if ((quitting || restartPending) && e.type >= SDL_KEYDOWN && e.type <= SDL_MOUSEWHEEL) continue;
            switch (e.type) {
                case SDL_QUIT: quitting = true; break;
                case SDL_RENDER_TARGETS_RESET: targetsLost(); break;
                case SDL_RENDER_DEVICE_RESET: texturesLost(); break;
                case SDL_KEYDOWN:
                case SDL_KEYUP: {
                    if (e.type == SDL_KEYDOWN && (e.key.keysym.scancode == SDL_SCANCODE_F11 ||
                                                  (e.key.keysym.scancode == SDL_SCANCODE_RETURN &&
                                                   (e.key.keysym.mod & KMOD_ALT)))) {
                        video.toggleFullscreen();
                        break;
                    }
                    if (e.key.repeat) break;
                    if (loading) break;  // no input reaches the game while loading
                    if (uiKey(e.key.keysym.scancode, e.type == SDL_KEYDOWN)) break;
                    if (portKey(e.key.keysym.scancode, e.type == SDL_KEYDOWN)) break;
                    // Arrow keys walk screen-relative (the game itself doesn't use them).
                    if (bool* const arrow = arrowKey(e.key.keysym.scancode)) {
                        *arrow = e.type == SDL_KEYDOWN;
                        break;
                    }
                    if (uint8_t sc = pcScancode(e.key.keysym.scancode)) m.keyEvent(sc, e.type == SDL_KEYDOWN);
                    break;
                }
                case SDL_MOUSEMOTION: {
                    mouseMoved(e.motion.x, e.motion.y);  // the game hears of it once it has loaded
                    break;
                }
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP: {
                    if (loading) break;
                    const bool down = e.type == SDL_MOUSEBUTTONDOWN;
                    if (uiClick(e.button.x, e.button.y, e.button.button, down, e.button.clicks,
                                e.button.timestamp)) {
                        leftUpOwed |= !down && e.button.button == SDL_BUTTON_LEFT && mouse.left;
                        break;
                    }
                    if (e.button.button == SDL_BUTTON_LEFT) { mouse.left = down; (down ? ld : lu) = true; }
                    if (e.button.button == SDL_BUTTON_RIGHT) { mouse.right = down; (down ? rd : ru) = true; }
                    break;
                }
                case SDL_MOUSEWHEEL:
                    if (menu.isOpen() && e.wheel.y != 0)
                        handleMenu(menu.input(e.wheel.y > 0 ? MenuInput::Up : MenuInput::Down, slots));
                    break;
                case SDL_CONTROLLERDEVICEADDED:
                    if (!pad.gc) pad.gc = SDL_GameControllerOpen(e.cdevice.which);
                    break;
                case SDL_CONTROLLERDEVICEREMOVED:
                    if (pad.gc && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad.gc)) == e.cdevice.which) {
                        SDL_GameControllerClose(pad.gc);
                        pad.gc = nullptr;
                    }
                    break;
                default: break;
            }
        }

        // Pressed in the game and let go over a window of ours: told once that is gone.
        if (leftUpOwed && !menu.isOpen() && !newGamePrompt) {
            leftUpOwed = false;
            if (mouse.left) { mouse.left = false; lu = true; }
        }

        // Scripted test input
        ++frameNo;
        for (const auto& s : script)
            if (s.frame == frameNo && s.cmd == "mouse") mouseMoved(std::atoi(s.a.c_str()), std::atoi(s.b.c_str()));
        // Tell the game where the mouse is now, also when the picture under it has
        // changed: window -> canvas -> the game's 320x200 screen.
        if (!loading) {
            double cx, cy;
            video.windowToCanvas(mouseAt.x, mouseAt.y, cx, cy);
            moved = mouseHand.send(m, layout, cx, cy) || moved;
            if (mouseHand.inUse()) {
                pad.fx = float(mouse.x);
                pad.fy = float(mouse.y);
            }
        }
        static const bool watchRobin = std::getenv("RH_WATCH_ROBIN") != nullptr;
        if (watchRobin) {  // diagnostics: Robin's facing/position/animation whenever they change
            static int last = -1;
            const int pl = m.ds16(0x0004);
            const int st = (m.ds8(uint16_t(0x00D1 + pl)) << 24) ^ (m.ds16(uint16_t(0x0009 + 2 * pl)) << 12) ^
                           m.ds16(uint16_t(0x0059 + 2 * pl)) ^ (m.ds8(uint16_t(0x02B1 + pl)) << 20);
            if (st != last) {
                std::fprintf(stderr, "[robin f%d] dir=%d pos=(%d,%d) anim=%d\n", frameNo, m.ds8(uint16_t(0x00D1 + pl)),
                             m.ds16(uint16_t(0x0009 + 2 * pl)), m.ds16(uint16_t(0x0059 + 2 * pl)), m.ds8(uint16_t(0x02B1 + pl)));
                last = st;
            }
        }
        for (auto it = pendingUps.begin(); it != pendingUps.end();) {
            if (it->first <= frameNo) {
                if (it->second == 1) { mouse.left = false; lu = true; }
                else if (it->second == 2) { mouse.right = false; ru = true; }
                else m.keyEvent(uint8_t(it->second >> 8), false);
                it = pendingUps.erase(it);
            } else {
                ++it;
            }
        }
        for (const auto& s : script) {
            if (s.frame != frameNo) continue;
            if (s.cmd == "click" || s.cmd == "rclick" || s.cmd == "move") {
                mouse.x = std::atoi(s.a.c_str());
                mouse.y = std::atoi(s.b.c_str());
                pad.fx = float(mouse.x);
                pad.fy = float(mouse.y);
                moved = true;
                mouseHand.setInUse(false);
                scheme.mouseUsed();
                pad.parked = false;
                if (s.cmd == "click") { mouse.left = true; ld = true; pendingUps.push_back({frameNo + 4, 1}); }
                if (s.cmd == "rclick") { mouse.right = true; rd = true; pendingUps.push_back({frameNo + 4, 2}); }
            } else if (s.cmd == "key") {
                const int sc = int(std::strtol(s.a.c_str(), nullptr, 16));
                m.keyEvent(uint8_t(sc), true);
                pendingUps.push_back({frameNo + 4, sc << 8});
            } else if (s.cmd == "fontdump") {  // test scaffolding: colours used by the text font
                const uint32_t font = uint32_t(m.ds16(0x2198)) * 16 + m.ds16(0x2196);
                int count[256] = {};
                for (int i = 0; i < 4096; ++i) ++count[m.memory()[font + i]];
                std::fprintf(stderr, "[font] at %05X:", font);
                for (int c = 0; c < 256; ++c) if (count[c]) std::fprintf(stderr, " %d:%d", c, count[c]);
                std::fprintf(stderr, "\n");
            } else if (s.cmd == "poke") {  // poke <DS offset hex> <byte>: test scaffolding
                m.setByte(uint16_t(std::strtol(s.a.c_str(), nullptr, 16)), uint8_t(std::atoi(s.b.c_str())));
            } else if (s.cmd == "hkey") {  // a key the port handles: hkey F5
                const SDL_Scancode sc = SDL_GetScancodeFromName(s.a.c_str());
                if (!uiKey(sc, true)) portKey(sc, true);
                if (!uiKey(sc, false)) portKey(sc, false);
            } else if (s.cmd == "realkey") {  // a key as the system sends it: realkey Right 1, realkey Right 0
                SDL_Event k{};
                k.type = std::atoi(s.b.c_str()) ? SDL_KEYDOWN : SDL_KEYUP;
                k.key.keysym.scancode = SDL_GetScancodeFromName(s.a.c_str());
                SDL_PushEvent(&k);
            } else if (s.cmd == "press" || s.cmd == "press2" || s.cmd == "rpress") {
                // A mouse button in the window: press X Y; press2: the second click of a double click.
                const int x = std::atoi(s.a.c_str()), y = std::atoi(s.b.c_str());
                mouseMoved(x, y);
                const int button = s.cmd == "rpress" ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
                const int clicks = s.cmd == "press2" ? 2 : 1;
                const bool used = uiClick(x, y, button, true, clicks, SDL_GetTicks());
                uiClick(x, y, button, false, clicks, SDL_GetTicks());
                std::fprintf(stderr, "[press f%d] %s\n", frameNo, used ? "ours" : "the game's");
            } else if (s.cmd == "keydown" || s.cmd == "keyup") {  // hold a key (e.g. Alt codes)
                m.keyEvent(uint8_t(std::strtol(s.a.c_str(), nullptr, 16)), s.cmd == "keydown");
            } else if (s.cmd == "state") {
                const int pl = m.ds16(0x0004);
                std::fprintf(stderr, "[state f%d] robin=#%d pos=(%d,%d) armed=%d icons=", frameNo, pl,
                             m.ds16(uint16_t(0x0009 + 2 * pl)), m.ds16(uint16_t(0x0059 + 2 * pl)), m.ds8(0x27CE));
                for (int i = 0; i < 19; ++i) std::fprintf(stderr, "%d", m.ds8(uint16_t(0x1AE9 + i)));
                std::fprintf(stderr, " cam=(%d,%d) map=%d mouse=(%d,%d) target=%d inview=", m.ds16(0x2200), m.ds16(0x2202), m.ds8(0x6708), m.mouse().x, m.mouse().y, scheme.target());
                for (int c = 0; c < std::min<int>(m.ds16(0x0007), 40); ++c)
                    if (c != pl && m.ds8(uint16_t(0x5973 + c)) != 0xFF && m.ds16(uint16_t(0x0261 + 2 * c)) != 0xFFFF)
                        std::fprintf(stderr, "%d@(%d,%d) ", c, m.ds8(uint16_t(0x59C3 + c)), m.ds8(uint16_t(0x59EB + c)));
                std::fprintf(stderr, " bar=%d%s coins=%d hand=%s(%d,%d)", panel.level, panel.rising ? "up" : "down",
                             panel.coins,
                             !pointer.shown ? "none" : pointer.green ? "green" : "plain", pointer.x, pointer.y);
                static const char* const names[] = {"none", "the-game's", "at-game", "at-mouse"};
                std::fprintf(stderr, " shown=%s arrow=%d", names[hand.hand], SDL_ShowCursor(SDL_QUERY));
                std::fprintf(stderr, " season=%d left=%d status=%d%s menu=%s prompt=%d sel=%d\n", m.ds8(0x0FFE),
                             m.ds8(0x0FFF), statusUp ? 1 : 0, status.shown ? "" : "*",
                             menu.isOpen() ? (menu.saveTab() ? "save" : "load") : "closed", newGamePrompt ? 1 : 0,
                             menu.selected());
            } else if (s.cmd == "pad") {
                setPadField(scripted, s.a, std::atoi(s.b.c_str()) != 0);
                scriptedPad = true;
            } else if (s.cmd == "keys") {  // keys X Y : arrow keys -1/0/1
                scripted.keyX = std::atoi(s.a.c_str());
                scripted.keyY = std::atoi(s.b.c_str());
                scriptedPad = true;
            } else if (s.cmd == "rstick") {
                scripted.rx = float(std::atof(s.a.c_str()));
                scripted.ry = float(std::atof(s.b.c_str()));
                scriptedPad = true;
            } else if (s.cmd == "stick") {
                scripted.lx = float(std::atof(s.a.c_str()));
                scripted.ly = float(std::atof(s.b.c_str()));
                scriptedPad = true;
            } else if (s.cmd == "shot") {
                prepareFrame(m, true);
                pickPointer(&m);
                paintFrame(m, video.pixels());
                drawUi(m, video.pixels());
                video.saveBMP(s.a);
            } else if (s.cmd == "shotscene") {  // the canvas, drawn anew; no time passes
                prepareFrame(m, true);
                pickPointer(&m);
                SDL_Texture* canvas = nullptr;
                if (onStage(statusScreenShown(screen320.data())))
                    canvas = drawStage(m, posesNow(m, 0), 0);
                else
                    canvas = drawFlat(m);
                if (!canvas || !video.saveCanvasBMP(canvas, s.a))
                    std::fprintf(stderr, "[shotscene f%d] no scene canvas: %s not written\n", frameNo, s.a.c_str());
            } else if (s.cmd == "frames") {  // changes of frame so far, the most frequent first
                std::vector<std::pair<int, std::string>> lines;
                for (const auto& [change, count] : frameChanges) {
                    char line[64];
                    std::snprintf(line, sizeof line, "[frames] %03d-%03d %d%s%s%s", change.from, change.to, count,
                                  change.robin ? " Robin" : "", change.view.empty() ? "" : " ", change.view.c_str());
                    lines.push_back({count, line});
                }
                std::stable_sort(lines.begin(), lines.end(),
                                 [](const auto& a, const auto& b) { return a.first > b.first; });
                for (const auto& line : lines) logLine(line.second.c_str());
            } else if (s.cmd == "quit") {  // as closing the window
                quitting = true;
            } else if (s.cmd == "devicereset") {
                texturesLost();
            } else if (s.cmd == "targetsreset") {
                targetsLost();
            } else if (s.cmd == "wide") {  // report native-vs-game mismatch
                prepareFrame(m, true);
                std::fprintf(stderr, "[wide f%d] world=%d width=%d mismatch=%d scroll=(%d,%d)\n", frameNo,
                             layout.world ? 1 : 0, layout.width, wide.lastMismatch(), layout.scrollX, layout.scrollY);
                const auto& vs = m.viewSnapshot();
                const int pl = m.ds16(0x0004);
                if (pl < int(vs.chars.size())) {
                    const auto& rc = vs.chars[size_t(pl)];
                    std::fprintf(stderr, "[wide] robin frame=%d anchor=%d parent=%d mirrored=%d\n", rc.frame,
                                 rc.anchorFrame, rc.parent, rc.mirrored ? 1 : 0);
                }
            }
        }

        const bool ending = quitting || restartPending;  // leave this run; runOriginal may start another
        const PendingSaves::Step step = pendingSaves.frame(
            ending, statusUp, !loading && m.viewSnapshot().serial > 0,
            double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency()),
            recomp::framesLasting(PendingSaves::PRESS_EVERY, m.paceHz()));
        if (step.press) pressEscape(m);
        if (ending) {
            if (pictureDue.slot >= 0) takePictureDue(m);
            if (step.end) m.requestQuit();
            else m.setTurbo(true);  // to the safe point; the window keeps the last picture
            return;
        }
        if (loading) {
            // Fast-forward: skip the title and credits with clicks, show
            // "Loading" now and then, and stop at the first live view.
            ++loadingFrames;
            static const bool watchLoadF = std::getenv("RH_WATCH_LOAD") != nullptr;
            if (watchLoadF && loadingFrames % 100 == 0)
                std::fprintf(stderr, "[load] frame %d at %u ms turbo=%d\n", loadingFrames, unsigned(SDL_GetPerformanceCounter() * 1000 / SDL_GetPerformanceFrequency()), m.turbo() ? 1 : 0);
            if (loadingFrames > 6000) {  // never reached the view (~100 s of game time): show the game as it is
                std::fprintf(stderr, "Loading: no game view after %d frames, carrying on\n", loadingFrames);
                loading = false;
                m.setTurbo(false);
                lastFrame = SDL_GetPerformanceCounter();
                if (mouse.left) { mouse.left = false; m.mouseChanged(false, false, true, false, false); }
                scheme.releaseWalk(m);  // as below
                return;
            }
            const int phase = loadingFrames % 30;
            if (loadingFrames % 4 == 0 || phase == 10) {
                prepareFrame(m);
                if (wide.liveView()) {
                    static const bool watchLoad = std::getenv("RH_WATCH_LOAD") != nullptr;
                    if (watchLoad)
                        std::fprintf(stderr, "[load] live at frame %d after %d loading frames, %u ms\n", frameNo, loadingFrames,
                                     unsigned(SDL_GetPerformanceCounter() * 1000 / SDL_GetPerformanceFrequency()));
                    loading = false;
                    m.setTurbo(false);
                    lastFrame = SDL_GetPerformanceCounter();
                    if (mouse.left) { mouse.left = false; m.mouseChanged(false, false, true, false, false); }
                    scheme.releaseWalk(m);  // saved while he walked: nobody holds that arrow now
                    return;
                }
                // Not live yet: a click skips the title and credits. Checked on
                // the same frame, so it never lands in play.
                if (phase == 10) { mouse.x = 160; mouse.y = 100; mouse.left = true; m.mouseChanged(true, true, false, false, false); }
            }
            if (phase == 14 && mouse.left) { mouse.left = false; m.mouseChanged(false, false, true, false, false); }
            const Uint64 t = SDL_GetPerformanceCounter();
            if (t - lastLoadingPresent > SDL_GetPerformanceFrequency() / 30) {
                lastLoadingPresent = t;
                pickPointer(nullptr);
                drawLoading(video, m.palette());
                if (!opt.headless) video.present();
                else video.skipPresent();
            }
            if (opt.frames > 0 && --framesLeft <= 0) m.requestQuit();
            return;
        }

        // Controller: the scheme drives the game (src/controller.cpp).
        const Uint64 now = SDL_GetPerformanceCounter();
        const float dt = float(now - lastFrame) / float(SDL_GetPerformanceFrequency());
        lastFrame = now;
        PadState ps = readPad(pad.gc);
        ps.keyX = (arrows.right ? 1 : 0) - (arrows.left ? 1 : 0);
        ps.keyY = (arrows.down ? 1 : 0) - (arrows.up ? 1 : 0);
        if (scriptedPad) {
            const int kx = ps.keyX, ky = ps.keyY;
            ps = scripted;
            ps.connected = true;
            if (!scripted.keyX && !scripted.keyY) { ps.keyX = kx; ps.keyY = ky; }
        }
        auto shape = [](float v) {
            const float dz = 0.18f;
            if (std::fabs(v) < dz) return 0.f;
            const float s = (std::fabs(v) - dz) / (1 - dz);
            return std::copysign(s * s, v);
        };
        // Save window, new-game prompt and status screen take the pad first.
        const PadState& pq = pad.prev;
        auto pedge = [](bool a, bool b) { return a && !b; };
        const bool uiActive = menu.isOpen() || newGamePrompt || statusUp;
        if (menu.isOpen()) {
            const int vy = (ps.up || ps.ly < -0.5f) ? -1 : (ps.down || ps.ly > 0.5f) ? 1 : 0;
            const int pvy = (pq.up || pq.ly < -0.5f) ? -1 : (pq.down || pq.ly > 0.5f) ? 1 : 0;
            if (vy != 0 && (vy != pvy || (pad.repeat -= dt) <= 0)) {
                pad.repeat = vy != pvy ? 0.35f : 0.12f;
                handleMenu(menu.input(vy < 0 ? MenuInput::Up : MenuInput::Down, slots));
            }
            if (pedge(ps.lb, pq.lb) || pedge(ps.left, pq.left)) handleMenu(menu.input(MenuInput::TabPrev, slots));
            if (pedge(ps.rb, pq.rb) || pedge(ps.right, pq.right)) handleMenu(menu.input(MenuInput::TabNext, slots));
            if (pedge(ps.a, pq.a)) handleMenu(menu.input(MenuInput::Confirm, slots));
            if (pedge(ps.b, pq.b)) handleMenu(menu.input(MenuInput::Back, slots));
        } else if (newGamePrompt) {
            if (pedge(ps.a, pq.a)) { newGamePrompt = false; requestLoad(-1); }
            if (pedge(ps.b, pq.b)) newGamePrompt = false;
        } else if (statusUp && !pendingSaves.leaving()) {
            const bool l = ps.left || ps.lx < -0.5f, r = ps.right || ps.lx > 0.5f;
            const bool pl = pq.left || pq.lx < -0.5f, pr = pq.right || pq.lx > 0.5f;
            if (l && !pl) statusSel = std::max(0, statusSel - 1);
            if (r && !pr) statusSel = std::min(2, statusSel + 1);
            if (pedge(ps.a, pq.a)) statusUse(statusSel, &m);
            if (pedge(ps.b, pq.b)) {  // close it: the game leaves on any other key
                pressEscape(m);
            }
        } else if (!statusUp) {
            statusSel = 0;
        }
        pad.prev = ps;
        if (uiActive) {
            scheme.absorb(ps);
            backPrev = ps.back;
            if (moved || ld || lu || rd || ru) m.mouseChanged(moved, ld, lu, rd, ru);
            if (m.seasonChanges() != seenSeasonChanges) seenSeasonChanges = m.seasonChanges();
            showFrame(m, false);
            if (toastLeft > 0) toastLeft -= dt;
            if (opt.frames > 0 && --framesLeft <= 0) {
                if (!opt.shot.empty()) video.saveBMP(opt.shot);
                m.requestQuit();
            }
            return;
        }
        // Speech text in one colour: the font (4x8 glyphs, 32 bytes each, far
        // pointer DS:2196) shades letters 53..61 top to bottom; make the
        // printable characters' shades the darkest one.
        if (opt.solidText) {
            const uint32_t font = uint32_t(m.ds16(0x2198)) * 16 + m.ds16(0x2196);
            if (font != 0 && font + 4096 <= 0x100000) {
                uint8_t* g = m.memory() + font;
                for (int i = 33 * 32; i < 127 * 32; ++i)
                    if (g[i] >= 53 && g[i] <= 60) g[i] = 61;
            }
        }
        // A new year when Winter turns to Spring.
        {
            const int sb = m.ds8(SEASON_BYTE);
            if (sb >= 0 && sb < 4) {
                if (lastSeasonByte == 3 && sb == 0) ++year;
                lastSeasonByte = sb;
            }
        }
        // Autosave when the season changes.
        if (m.seasonChanges() != seenSeasonChanges) {
            seenSeasonChanges = m.seasonChanges();
            if (!pendingSaves.any()) pendingSaves.ask(AUTO);
        }

        if (ControllerScheme::mapMode(m)) {
            // Crystal-ball map: the left stick moves the game's pointer, A picks
            // the place, B leaves (the game leaves on any key).
            const float vx = shape(ps.lx) * 220.f, vy = shape(ps.ly) * 160.f;
            if (!pad.inMap && mouseHand.inUse()) {  // the mouse is where it is
                pad.inMap = true;
            } else if (!pad.inMap) {  // start in the middle of the map
                pad.fx = 128;
                pad.fy = 96;
                mouse.x = 128;
                mouse.y = 96;
                moved = true;
                pad.inMap = true;
            }
            if (vx != 0 || vy != 0) {
                mouseHand.setInUse(false);  // however gently the stick is pushed
                pad.fx = std::clamp(pad.fx + vx * dt, 0.f, 319.f);
                pad.fy = std::clamp(pad.fy + vy * dt, 0.f, 199.f);
                if (int(pad.fx) != mouse.x || int(pad.fy) != mouse.y) {
                    mouse.x = int(pad.fx);
                    mouse.y = int(pad.fy);
                    moved = true;
                }
            }
            if (ps.a && !pad.a) { mouse.left = true; ld = true; }
            if (!ps.a && pad.a) { mouse.left = false; lu = true; }
            if (ps.b && !pad.b) { m.keyEvent(0x01, true); pad.escDown = true; }
            if (!ps.b && pad.escDown) { m.keyEvent(0x01, false); pad.escDown = false; }
            pad.parked = false;
            wide.setLook(0, 0);
        } else {
            pad.inMap = false;
            // The right stick looks around (port-side view shift, widescreen).
            wide.setLook(shape(ps.rx), shape(ps.ry));
            // No free pointer with the pad: park the game's pointer on the
            // (hidden) panel once the pad takes over.
            if (scheme.active() && !pad.parked) {
                mouse.x = 44;  // over the panel, away from the money corner
                mouse.y = 140;
                pad.fx = 44;
                pad.fy = 140;
                moved = true;
                pad.parked = true;
            }
        }
        pad.a = ps.a;
        pad.b = ps.b;
        if (ps.back && !backPrev && canQuickSave()) pendingSaves.ask(QUICK);
        backPrev = ps.back;
        scheme.update(m, ps, dt);
        if (scheme.active()) mouseHand.setInUse(false);
        if (moved || ld || lu || rd || ru) m.mouseChanged(moved, ld, lu, rd, ru);

        showFrame(m, true);
        if (toastLeft > 0) toastLeft -= dt;
        static const bool watchScroll = std::getenv("RH_WATCH_SCROLL") != nullptr;
        if (watchScroll && (layout.scrollX || layout.scrollY))
            std::fprintf(stderr, "[scroll f%d] cam=(%d,%d) offset=(%d,%d)\n", frameNo, m.viewSnapshot().camX,
                         m.viewSnapshot().camY, layout.scrollX, layout.scrollY);
        if (opt.frames > 0 && --framesLeft <= 0) {
            if (!opt.shot.empty()) video.saveBMP(opt.shot);
            m.requestQuit();
        }
    };

    try {
        int slot = startSlot;
        for (;;) {
            recomp::MachineOptions mo;
            mo.sound = opt.sound;
            mo.wavCapture = opt.wav.empty() ? nullptr : opt.wav.c_str();
            mo.statusFile = slot >= 0 ? store.path(slot) : std::string();
            auto machine = std::make_unique<recomp::Machine>(dir, saveDir, language, frontend, mo);
            mp = machine.get();
            machine->setSafePoint([&](recomp::Machine& m) {
                if (!pendingSaves.any()) return;
                statusUp = false;  // the game is past it, though no frame has shown that yet
                for (const int asked : pendingSaves.take()) takeSave(m, asked);
                if (quitting || restartPending) m.requestQuit();
            });
            loading = slot >= 0;
            loadingFrames = 0;
            year = slot >= 0 ? std::max(1, store.meta(slot).year) : 1;
            lastSeasonByte = -1;
            if (loading) machine->setTurbo(true);
            if (std::getenv("RH_WATCH_LOAD"))
                std::fprintf(stderr, "[load] start slot %d at %u ms\n", slot,
                             unsigned(SDL_GetPerformanceCounter() * 1000 / SDL_GetPerformanceFrequency()));
            machine->run();
            for (const int lost : pendingSaves.take())
                logLine(("Not saved, the game didn't get there in time: " + store.path(lost)).c_str());
            if (!restartPending || quitting) break;
            // Restart into the requested save (or a new game: slot -1).
            restartPending = false;
            slot = restartSlot;
            mp = nullptr;
            machine.reset();
            wide.reset();
            glide.reset();
            if (stage) stage->machineRestarted();  // the game's art belongs to the old machine
            if (uiLayer) {
                uiLayer->retry();
                uiLayer->prepare();
            }
            lifter.reset();
            mouseHand.restarted();
            panelWatch.reset();
            speechWatch.reset();
            scheme = ControllerScheme();
            scheme.setStepSpeedScreen(opt.screenSpeed);
            pad.parked = pad.inMap = false;
            pendingUps.clear();  // keys and buttons the old machine was told of
            leftUpOwed = false;
            seenSeasonChanges = 0;
            statusUp = newGamePrompt = false;
            menu.close();
            liveThumb.clear();
            livePicture.clear();
            lastPlay.any = false;
            pictureDue.slot = -1;
        }
    } catch (const std::exception& ex) {
        SDL_ShowCursor(SDL_ENABLE);
        if (!opt.shot.empty()) video.saveBMP(opt.shot);
        reportError(ex.what(), opt.headless ? nullptr : video.window());
        if (pad.gc) SDL_GameControllerClose(pad.gc);
        return 1;
    }
    (void)mp;
    SDL_ShowCursor(SDL_ENABLE);
    if (pad.gc) SDL_GameControllerClose(pad.gc);
    return 0;
}

}  // namespace rh
