# Smooth Movement and HD Art Support Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Draw the live view as a layered scene at 5 x 6 canvas pixels per original pixel, with gliding characters and optional full-colour art packs.

**Architecture:** `glide` turns snapshots into displayed positions; `scene` turns those into an ordered list of pieces (neither uses SDL). `scenedraw` paints the list and a transparent UI layer into one SDL render-target canvas and scales it to the window. `Widescreen` stays as the classic renderer, the source of game overlays, and the reference the tests compare with.

**Tech Stack:** C++17, SDL2 >= 2.0.12 (`SDL_SetTextureScaleMode`), stb_image, CMake/CTest, Python 3 + Pillow for tools.

**Spec:** `docs/superpowers/specs/2026-12-22-hd-renderer-design.md`

## Global Constraints

- One original pixel = 5 x 6 canvas pixels; canvas = `width*5` x 1200. Tiles 160 x 192, characters and icons 80 x 96, backdrop 1280 x 1200.
- Glide time: 11 ticks of 50 Hz = 0.22 s. Snap when a character moves more than 8 units (one cell) on either axis.
- Season folders: spring = CUBES0, summer = CUBES2, autumn = CUBES3, winter = CUBES1.
- Options, exact names: `--classic-graphics`, `--no-smooth-motion`, `--no-art-pack`, `--art-pack DIR`; F8 switches HD art on and off.
- Game rules, timing, collision, clicks and saves don't change. `renderWorld` and `Widescreen::compose` keep their present output. (Later: `compose` had no callers left after the split into `prepare` and `paint` and was removed; `renderWorld` puts two characters on one spot in the game's own order.)
- New stage only when `Layout::world` is true (live view, wider than 320); everything else uses the present path.
- No game-derived images in git: `hd/` goes in `.gitignore`.
- Build and test: `cmake -B <dir> -S port && cmake --build <dir> -j && ctest --test-dir <dir>`, with `<dir>` outside the project folder. Baseline on 2026-12-22: 6/6 pass, `mismatch=0`.

## Review Focus

- The graphics device is reset (Alt+Tab, sleep on the Deck, fullscreen switch): textures come back and the view isn't black. Task 3.
- Quick load, new game or a season change in mid-glide: nobody slides across the map from an old position, and tiles are the new season's. Tasks 2 and 5.
- A stall (window dragged, Deck resumed): characters end on their true position, never overshoot. Task 2.
- A 90-144 Hz display: game speed, status-screen clicks and live-view detection behave as at 60 Hz. Task 4.
- A pack folder with odd contents (wrong case, 16-bit or palette PNGs, zero-byte files, spaces in the path): loads or falls back, never stops the game. Task 5.

## Files

| File | Responsibility |
|---|---|
| `src/glide.h/.cpp` (new) | Displayed positions from snapshots and time |
| `src/scene.h/.cpp` (new) | Ordered draw list |
| `src/artpack.h/.cpp` (new) | Find, check and decode PNGs |
| `src/scenedraw.h/.cpp` (new) | SDL canvas, textures, compositing |
| `src/third_party/stb_image.h` (new) | PNG decoding, with its licence text |
| `src/widescreen.*` | Split overlay/scroll work from painting |
| `src/video.*` | Present a canvas; software renderer in headless runs; report refresh rate |
| `src/recomp/machine.*` | Frame pacing setting |
| `src/original.*`, `src/main.cpp` | Wiring, options, F8 |
| `tools/rhassets.py` | `hd-template` command |

---

### Task 1: Scene list

**Files:** Create `src/scene.h`, `src/scene.cpp`, `tests/scene_test.cpp`; modify `src/widescreen.h/.cpp` (export `spriteShift`), `CMakeLists.txt`.

**Interfaces:**
- Produces:
  ```cpp
  struct CharPose { double x, y, height; int cellX, cellY; };   // map units (1/8 cell)
  enum class Art { Cube, Man, Icon };
  struct Piece { enum Kind { Sprite, Beam } kind; Art art; int index; int x, y, w, h; bool mirrored; };  // canvas px, top-left
  struct SceneView { int width; int originX, originY; bool centreSprites; };  // width in original px, origin in canvas px
  std::vector<CharPose> restPoses(const recomp::ViewSnapshot&);
  std::vector<Piece> buildScene(const recomp::ViewSnapshot&, const std::vector<CharPose>&, const uint8_t* mem, const SceneView&);
  int spriteShift(const uint8_t* mem, const recomp::ViewSnapshot&, int idx);  // widescreen.h, original px
  ```
- `Man` index 0-479 (MEN2 from 240), `Icon` index 0-99.

- [ ] **Step 1: Write `scene_test`** (takes the data folder, like `sprite_centring_test`). Load real cubes, MEN, MEN2, IDEOGRAM and ISOMAP into a fake memory; place 39 characters from fixed seeds, including two in one cell, a rider, a mirrored one, a smoke icon and a marker. Paint the list at 1:1 (divide x by 5, y by 6) onto a buffer and assert **zero differing pixels** against `renderWorld(..., onlyView=false, centre)` for cameras (0,0), (15,26), (28,40), (56,56), all four cube files, `centre` on and off, phase 0 and 1.
- [ ] **Step 2:** Add a test with a half-way pose: a character at x = 12.5 units past a cell edge lands on whole canvas pixels, `round(5 * px)` and `round(6 * py)`.
- [ ] **Step 3:** Build; expect failure to compile (`scene.h` missing).
- [ ] **Step 4:** Implement with the order and projection of `renderWorld`, using `cellX/cellY` from the pose for sorting and for the "hidden in this tile" rule. Leave out pieces wholly outside the canvas. Beam pieces have w = 5.
- [ ] **Step 5:** `ctest` 7/7. Commit `scene: ordered draw list matching the classic renderer`.

### Task 2: Gliding

**Files:** Create `src/glide.h`, `src/glide.cpp`, `tests/glide_test.cpp`; modify `CMakeLists.txt`.

**Interfaces:**
- Consumes: `CharPose`, `restPoses`.
- Produces:
  ```cpp
  class Glide {
  public:
      void setEnabled(bool);
      void reset();                                            // next update snaps
      const std::vector<CharPose>& update(const recomp::ViewSnapshot&, double dt);  // once per drawn frame
  };
  ```

- [ ] **Step 1: Write the tests** (positions in units, `dt` = 1/60 unless stated):
  - `steadyWalk`: +1 on x every 0.22 s for 10 updates: every frame advances by more than 0 and at most 0.1; never ahead of the target.
  - `startsAtOnce`: the first `update` after a new target has moved.
  - `repeatedSnapshot`: same position with a new `serial` doesn't restart the glide.
  - `retarget`: a new target half way continues from the displayed position with no jump.
  - `teleport`: +9 on x snaps; +8 glides. `appears`: frame 0xFFFF to visible snaps.
  - `stall`: `dt` = 5 lands exactly on the target.
  - `rider`: displayed rider minus displayed parent equals the game's offset on every frame, including while the parent turns.
  - `clippedCorner`: gliding from cell (3,3) to (4,4), `cellX/cellY` is only ever (3,3) or (4,4).
  - `loadMidGlide`: `reset()` then a different snapshot returns `restPoses`. `disabled`: always `restPoses`.
- [ ] **Step 2:** Build; expect failure to compile.
- [ ] **Step 3:** Implement: per character, from, to and elapsed; straight line on x, y and height over 0.22 s; riders computed after their parents.
- [ ] **Step 4:** `ctest` 8/8. Commit `glide: displayed positions between game updates`.

### Task 3: The canvas and UI layer, original art

**Files:** Create `src/scenedraw.h`, `src/scenedraw.cpp`; modify `src/widescreen.h/.cpp`, `src/video.h/.cpp`, `src/original.h/.cpp`, `src/main.cpp`, `CMakeLists.txt`.

**Interfaces:**
- Consumes: `buildScene`, `Glide`.
- Produces:
  ```cpp
  // widescreen.h: everything compose() does except painting the world
  Layout Widescreen::prepare(const recomp::Machine&, const uint8_t* screen320, int width, float dt);
  void Widescreen::paintOverlays(uint8_t* out, const uint8_t* screen320) const;  // panel + game overlays
  const std::vector<int16_t>& Widescreen::viewExtras() const;   // 256x176, -1 = none
  // Layout gains: double scrollFx, scrollFy (original px, unrounded)

  class SceneDraw {
  public:
      explicit SceneDraw(SDL_Renderer*);
      bool ok() const;                              // canvas supported
      void devicesReset();                          // drop all textures; rebuilt on next draw
      SDL_Texture* draw(const recomp::Machine&, const std::vector<Piece>&, const Widescreen::Layout&,
                        const Picture& frameArt, const Palette&, const uint8_t* ui, const uint8_t* uiMask);
  };
  void Video::presentCanvas(SDL_Texture*);          // same rectangle as present(), linear scaling
  bool Video::saveCanvasBMP(SDL_Texture*, const std::string&);
  ```

- [ ] **Step 1:** Split `compose` into `prepare` + painting. Check that `wide` still reports `mismatch=0` and that headless shots at frame 2000 are byte-identical to ones taken before the change (new game, 426 wide, script clicks at 200-1200).
- [ ] **Step 2:** In `original.cpp`, make the UI drawing (bracket, HUD, calendar, notes, menus) take a target buffer instead of `video.pixels()`. Shots still identical.
- [ ] **Step 3:** UI transparency: paint the UI twice, onto a buffer filled with 0 and one filled with 255; pixels that are equal in both are opaque. These routines never read the buffer, so this is exact.
- [ ] **Step 4:** `Video::init` uses `SDL_RENDERER_TARGETTEXTURE` and keeps a software renderer in headless runs. `SceneDraw::ok` is false if targets are unsupported or the maximum texture is smaller than the canvas; then log one line and use the classic path.
- [ ] **Step 5:** Implement `draw`: backdrop, pieces, extras, UI. Original art comes from RGBA atlases built from game memory, drawn with nearest scaling at exactly 5 x 6; rebuild when the palette or the art bytes change. Scroll offset on the canvas is `round(5*scrollFx)`, `round(6*scrollFy)`. The world shift, extras and target bracket all use the same offset; the bracket uses the target's displayed pose.
- [ ] **Step 6:** Handle `SDL_RENDER_TARGETS_RESET` and `SDL_RENDER_DEVICE_RESET` with `devicesReset()`.
- [ ] **Step 7:** Options `--classic-graphics` and `--no-smooth-motion`; script commands `shotscene FILE.bmp` and `devicereset`. `Glide::reset()` on restart and whenever the live view returns.
- [ ] **Step 8: Check headless.** With `--no-smooth-motion --no-smooth-scroll`, `shotscene` reduced by taking every 5th and 6th pixel equals `shot`, pixel for pixel, on the live view, with speech showing and with the pad HUD. After `devicereset` the next `shotscene` is identical. With gliding, shots on consecutive frames show characters between the two game positions. Save thumbnails are unchanged.
- [ ] **Step 9:** `ctest` 8/8. Commit `scene canvas with gliding characters`.

### Task 4: Frame pacing

**Files:** Modify `src/recomp/machine.h/.cpp`, `src/video.h/.cpp`, `src/widescreen.h/.cpp`, `src/original.cpp`.

**Interfaces:**
- Produces: `void Machine::setDisplayPaced(double refreshHz)` (0 = the present 60-a-second timer); `double Video::refreshRate() const` (0 without vsync or when headless).

- [ ] **Step 1:** When display-paced, the next frontend call is due 75% of a refresh period after the previous one **returned**; presenting then waits for the display. The remaining time belongs to the game. Don't call the frontend on every `poll`: `poll` runs at every loop in the recompiled code, so that would slow the game to a crawl. Cap at 144 Hz.
- [ ] **Step 2:** Turn counts of frames into times: `worldVisible`'s 45 frames become 0.75 s, and `pendingUps` delays in non-script code become `ceil(4 * hz / 60)` frames. Refresh is read again after a fullscreen or display change.
- [ ] **Step 3: Check.** `RH_TRACE=1` tick count over 20 s is 1000 +/- 10 in all three cases: timer, simulated 90 Hz, simulated 144 Hz (`RH_FAKE_HZ`, which sleeps in place of vsync). Headless script runs behave as before.
- [ ] **Step 4:** `ctest` 8/8. Commit `pace drawing by the display`.

### Task 5: Art packs

**Files:** Create `src/artpack.h`, `src/artpack.cpp`, `src/third_party/stb_image.h`, `tests/artpack_test.cpp`; modify `src/scenedraw.*`, `src/original.*`, `src/main.cpp`, `CMakeLists.txt`, `.gitignore`.

**Interfaces:**
- Produces:
  ```cpp
  struct Image { int w = 0, h = 0; std::vector<uint8_t> rgba; };
  class ArtPack {
  public:
      explicit ArtPack(std::string dir);                    // missing folder = empty pack
      const Image* cube(int cubesFile, int index);          // 0..3, 0..59; nullptr = use the original
      const Image* man(int index);                          // 0..479
      const Image* icon(int index);                         // 0..99
      const Image* backdrop();
      int problems() const;                                 // files rejected so far
  };
  ```

- [ ] **Step 1: Write `artpack_test`** using PNGs it writes to a temporary folder whose name has a space: a good tile loads; missing, wrong-size, zero-byte and truncated files give `nullptr`, one log line each however often they're asked for; palette and 16-bit PNGs load as RGBA; `Tiles/Spring/07.PNG` is found on Linux; cubes file 1 reads `winter`, 2 `summer`, 3 `autumn`.
- [ ] **Step 2:** Build; expect failure to compile. Implement, decoding on first use and keeping only the current season's tiles. `ctest` 9/9.
- [ ] **Step 3:** `SceneDraw` asks the pack first. HD textures use linear scaling, are mirrored like the originals, and keep the original frame's `spriteShift`. Season from `Machine::season()`. HD pieces are multiplied by live palette brightness / `SCREEN.GFX` palette brightness, per channel, limited to 1.
- [ ] **Step 4:** `--art-pack DIR`, `--no-art-pack`, `hd` next to the program by default, F8 on key down (not passed to the game). Script `hkey F8` works.
- [ ] **Step 5: Check headless.** A pack with one bright test tile and one test frame shows exactly those; F8 restores a picture identical to no pack; changing season swaps tile sets.
- [ ] **Step 6:** Commit `art packs: optional HD tiles, characters, icons and backdrop`.

### Task 6: Template tool, sample art, documents

**Files:** Modify `tools/rhassets.py`, `README.md`, `docs/CONTROLS.md`, `docs/RECOMP.md`, `docs/ENGINE.md`; create `docs/ART-PACKS.md`.

- [ ] **Step 1:** `rhassets.py hd-template <game_dir> <out_dir>` writes every non-empty tile, character and icon plus the backdrop, enlarged 5 x 6 with nearest scaling, as 32-bit PNGs in the pack layout. Refuses a non-empty folder, like `pack`.
- [ ] **Step 2: Check.** The game with the full template as its pack gives the same `shotscene` as with no pack, in all four seasons.
- [ ] **Step 3: Seam check.** Flat ground over a magenta test backdrop contains no magenta inside the ground area, at 426 and 640 wide and with a half-way scroll.
- [ ] **Step 4:** Sample pack in `hd-sample/` beside `port` (outside git): grass, path, one tree and one wall tile for Spring, and Robin's walking frames for one facing. Take the walk frame numbers from a headless walk (`wide` prints them). Marked as test art.
- [ ] **Step 5:** `ART-PACKS.md`: layout, sizes, solid edges where tiles meet, frame numbering, F8, `hd-template`. Update the README (options, milestone 11) and the renderer notes; correct the stale save-slot line in `ENGINE.md`.
- [ ] **Step 6:** Commit `art pack template tool and guide`.

### Task 7: Real machines

- [ ] **Step 1:** Windows build and Linux build; `ctest` on both.
- [ ] **Step 2 (needs the player):** On the Deck and the PC: walking feel, scrolling, speech, menus, quick load, season change, sleep and resume, F8. On the Deck, frame rate and power draw against `--classic-graphics`.
- [ ] **Step 3:** Fix what that finds, then finish the branch.
