# The Adventures of Robin Hood: modern port

A from-scratch C++17/SDL2 reimplementation of the engine behind *The Adventures of Robin Hood*
(Millennium, 1991; engine by S. L. Grand / Brainware). It runs on Windows and Linux with
keyboard or game controller and reads the **original DOS data files**. No game data is
included in this repository.

## Status

**Milestone 1 (done): assets and viewer**
- All formats decoded: pictures, palettes, cube tiles, world map, rules files (all 4 languages)
- Isometric world over the original leafy screen frame, 4 seasons
- Title, aerial map, pause screen and a picture gallery
- Keyboard + controller input (hot-plug, rumble support), 50 Hz fixed timestep, 4:3 aspect, fullscreen

**Milestone 2 (done): original renderer**
- Exact reimplementation of ISOVGA's 8×8-cell view: backdrop, cube layers, animated cubes,
  characters (16×16 sprites, mirroring, riders) depth-sorted between layers
- All 39 characters shown at their starting positions; 4.5 Hz game-update cadence

**Milestone 3 (done): the whole game runs**
- The original game logic is statically recompiled to C++ from your ISOVGA.EXE
  (`docs/RECOMP.md`): all characters, scripts, animation, speech, the UI, the story
- Runs natively on Windows/Linux through SDL; no DOS, no emulator
- Mouse works directly; with a controller, buttons fire the actions (see Controls)
- Copy protection (manual word) bypassed

**Milestone 4 (done): sound and music**
- The original AdLib driver (ADLIB.OVL + ADLIB.BIN) is recompiled too and drives an emulated
  YM3812 (ymfm), so Richard Joseph's music and the positional effects play as in 1991
- Fixed a recompilation bug (routines that return past their caller) that broke the game
  after about a minute

**Milestone 5 (done): controller controls**
- Walk with the left stick, pick actions and targets with the shoulders/triggers or d-pad,
  A to act; built on the game's own icon and click events (`docs/CONTROLS.md`)

**Milestone 6 (done): widescreen**
- The world view fills any window shape (320–640 pixels wide, e.g. 16:9 or 21:9), drawing
  as much of the map as fits instead of the original 8×8 cells; pictures stay 4:3
- Drawn natively from the live game state; matches the original view pixel for pixel
  where they overlap (`docs/RECOMP.md`, Widescreen)

**Milestone 7 (done): eight-direction walking**
- Stick and arrow keys walk screen-relative in eight directions; straight up/down/left/right
  combine both map axes through the original step routine, so collision is unchanged

- Quick turns: the next step goes the new way (was ~0.5 s with a stop); sprites anchored on
  their feet so turning doesn't shift Robin sideways (`--no-sprite-centring` for the original)

- Smooth scrolling: the camera glides to the game's recentred position instead of jumping
  (`--no-smooth-scroll` for the original)

**Milestone 8 (done): button layout and HUD**
- Face buttons fire actions, L2/R2 switch to the item sets; a button diagram replaces the
  icon column; d-pad targeting by direction; right-stick look-around; crystal-ball map with
  the left stick

**Milestone 9 (done): save slots**
- Five slots plus quicksave and a per-season autosave, a save window from Robin's portrait
  screen, F5 / F9 quick save and load, and launching straight back into the newest save

**Milestone 10 (done): calendar**
- A `Year 1  Spring  Day 14` panel on the play screen from the game's own season clock
  (`--no-calendar` hides it); saves record the date

**Milestone 11 (done): smooth movement and HD art packs**
- The live view is drawn in layers at 5 × 6 canvas pixels per original pixel and scaled once
  to the window: even pixels and finer scrolling (`docs/RECOMP.md`, Scene canvas)
- Characters glide between the game's 4.5 updates a second (`--no-smooth-motion` for the
  original hops), and drawing follows the display's refresh rate
- Optional full-colour art, one PNG per piece, with a template to paint over, and extra
  pictures between the game's animation frames (`docs/ART-PACKS.md`)
- A pack can also show characters side-on, from behind and from the front when they walk straight

**Milestone 12 (done): parchment interface**
- Panel, pad view, pointer, speech, calendar, save window and Robin's portrait screen in high
  resolution, from the `ui/` folder of an art pack (`docs/ART-PACKS.md`); F8 shows the original

The new drawing of the world is used by the widescreen live view only: a 4:3 window, the title
and other pictures and the map keep the previous one. The parchment interface shows at every
window shape, and on the portrait screen too. `--no-widescreen` and `--classic-graphics` turn
off both, as does a computer without graphics acceleration. The window starts at 16:10, so the
new drawing shows from the start; F11 fills the screen.

**Next:** rumble, button remapping.

## Building

You need CMake ≥ 3.16 and a C++17 compiler. SDL2 is used if it's installed; otherwise it's
downloaded automatically.

**Linux**
```
sudo apt install build-essential cmake libsdl2-dev   # libsdl2-dev optional
cmake -B build && cmake --build build -j
```

**Windows (Visual Studio 2022)**
```
cmake -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
```

## Running

Point it at the folder with the original files (`ISOVGA.EXE`, `ISOMAP.DTA`, `SCREEN.GFX`, `ERULES.PRG`, …):

```
robinhood --data "../the-adventures-of-robin-hood"
```

(or just `robinhood "path\to\the-adventures-of-robin-hood"`). On Windows the program has no
console: problems are shown in a message box and written to `robinhood.log` next to it.

Or copy them into a `data` folder next to the executable. Options: `--lang E|F|G|I`, `--scale N`,
`--fullscreen`, `--no-sound`, `--no-widescreen`, `--width N`, `--walk-speed ground|screen`, `--no-smooth-scroll`, `--no-sprite-centring`, `--viewer` (the asset/world viewer
from milestones 1–2). Resize the window or go fullscreen and the view widens to fit.
`--help` lists every option, the testing ones included.

| Option | Effect |
|--------|--------|
| `--scale N` | size of the starting window: N × 384×240 (default 3), or N × 320×240 with `--no-widescreen`; smaller if it wouldn't fit the desktop |
| `--classic-graphics` | the previous drawing, at the original resolution |
| `--no-smooth-motion` | characters hop as in the original |
| `--art-pack DIR` | full-colour art from `DIR` (without it: a folder `hd` next to the program); F8 switches between it and the original while playing |
| `--no-art-pack` | original art only |
| `--new-game` | start a new game instead of resuming the newest save |
| `--no-calendar` | hide the Year / Season / Day panel |
| `--gradient-text` | keep the original shaded speech text (no effect on speech on parchment) |
| `--wav FILE` | also record the audio to a WAV file |

`ADLIB.OVL`, `ADLIB.BIN` and `ROBIN.MUS` are needed for sound.

The first CMake configure runs `tools/recomp.py` on `ISOVGA.EXE` if `src/generated/` is missing
(needs Python 3 + `pip install capstone`). Set `-DRH_ISOVGA_EXE=path` if your files live elsewhere.

## Controls (game)

Controller: the face buttons fire actions, and holding a trigger switches to another set.
An on-screen diamond (bottom left) shows the current set with its buttons; items Robin
hasn't found stay hidden, as in the original.

| Held | Y | X | B | A |
|------|---|---|---|---|
| nothing | bow | sword | run (heart) | talk (lips) |
| L2 | lightning | take (fist) | crystal ball | give (open hand) |
| R2 | feather | horn | ring | hood |
| L2 + R2 | | | | mushroom |

Actions used on someone go to the selected character (bracket; the nearest by default) in
one press. The d-pad, or a push of the right stick, picks the nearest character in that
direction, and pushing the same way again moves to the next one. Left stick walks (eight
screen directions), the right stick also looks around, Start shows Robin's portrait screen. On the crystal-ball map the left stick moves the
pointer, A picks the place and B leaves.

| Action | Keyboard / mouse |
|--------|------------------|
| Walk (8 directions, as seen on screen) | Arrow keys |
| Walk (original 4 diagonals) | A S Z X (hold), or click the arrow icons |
| Run (the heart; also while walking) | H, or click the heart |
| Use an action | click the icon (then the character, for actions used on someone) |
| Bow / look / portrait / crystal ball | Enter / Space / P / B |
| Fullscreen | F11 / Alt+Enter |
| Art pack on / off (if there is one) | F8 |

Moving the mouse brings back the original icon panel.

### Saving

| Action | Controller | Keyboard / mouse |
|--------|------------|------------------|
| Quick save | Back | F5 |
| Quick load | | F9 |
| Save window | Start, then A on the floppy | portrait, then F1 or click the floppy |
| New game | Start, then A on the bin | portrait, then F2 or click the bin |

The save window has **Save** and **Load** tabs (LB/RB, Tab or click) over Quicksave, Autosave and
Slots 1–5, each with a picture, the season and when it was saved. Saving over a used slot asks
first. "Start a new game?" is answered with its Yes and No (or A / Enter and B / Escape). The game
autosaves whenever the season changes. On launch it resumes the newest save; `--new-game` starts
fresh. Saves are kept in the port's save folder (`%APPDATA%\RobinHoodPort\RobinHood` on Windows,
`~/.local/share/RobinHoodPort/RobinHood` on Linux) in the original `STATUS.DTA` format.

Details and the original UI's internals are in `docs/CONTROLS.md`.

## Layout

```
src/      engine: assets, rules parser, video, input, native iso renderer, viewer
src/recomp/     runtime for the recompiled original (CPU helpers, DOS/hardware machine)
src/audio/      OPL2 emulation (ymfm) and SDL audio output
src/generated/  recompiled ISOVGA.EXE (generated, not committed)
tools/    Python reverse-engineering tools (EXEPACK unpacker, 16-bit disassembler, decoders)
docs/     FORMATS.md, ENGINE.md, RECOMP.md (recompilation), CONTROLS.md (input),
          ART-PACKS.md (painting new art), THIRD-PARTY.md (others' code and its licences)
```
