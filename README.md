# The Adventures of Robin Hood: modern port

A C++17/SDL2 port of *The Adventures of Robin Hood* (Millennium, 1991; engine by S. L. Grand /
Brainware) for Windows, Linux and Steam Deck. It runs the original game logic natively, with no
DOS or emulator, and adds controller support, widescreen, save slots and optional HD art.

**You need the original DOS game files.** Neither they nor an art pack are in this repository.
The original game can be found here: https://www.myabandonware.com/game/the-adventures-of-robin-hood-1j5
The art pack can be downloaded from here https://pixeldrain.com/u/xWziJCUh

<iframe width="560" height="315" src="https://www.youtube.com/embed/wdC2XV8P5-Y?si=yqw-JsWhlqq9KUlC" title="YouTube video player" frameborder="0" allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture; web-share" referrerpolicy="strict-origin-when-cross-origin" allowfullscreen></iframe>

## Before and after

"Before" is the original look (`--classic-graphics --no-widescreen --no-art-pack --no-calendar`).
"After" is the port in widescreen with an HD art pack, which is not included here.

| Before | After |
|:---:|:---:|
| ![The castle in the original graphics](docs/images/castle-before.png) | ![The castle in widescreen HD](docs/images/castle-after.png) |
| ![The village in the original graphics](docs/images/village-before.png) | ![The village in widescreen HD](docs/images/village-after.png) |

## Controls

### Controller

| Control | What it does |
|---------|--------------|
| Left stick | Walk, in eight screen directions |
| Right stick | Look around; a push past halfway also picks a target that way |
| D-pad | Pick the nearest character in that direction; press again for the next one |
| Start | Robin's portrait screen (status, saves, new game) |
| Back (View on Steam Deck) | Quick save |

The face buttons perform actions. Hold a trigger to switch to another set:

| Held | Y | X | B | A |
|------|---|---|---|---|
| nothing | Bow | Sword | Run | Talk |
| L2 | Lightning | Take | Crystal ball | Give |
| R2 | Feather | Horn | Ring | Hood |
| L2 + R2 | | | | Mushroom |

* Actions used on someone go to the marked character (the nearest by default) in one press.
* A diamond at the bottom left shows the current set. Items Robin hasn't found stay hidden.
* When only speech is showing, A clicks to continue.
* On the crystal-ball map, the left stick moves the pointer, A picks a place and B leaves.

### Keyboard and mouse

| Action | Keys / mouse |
|--------|--------------|
| Walk (eight directions) | Arrow keys |
| Walk (the original four diagonals) | Hold A, S, Z or X, or click the arrow icons |
| Run | H, or click the heart |
| Use an action | Click its icon, then the character if it is used on someone |
| Bow / look / portrait / crystal ball | Enter / Space / P / B |
| Quick save / quick load | F5 / F9 |
| Art pack on / off | F8 |
| Fullscreen | F11 or Alt+Enter |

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

## What's different from the original

* Widescreen view that fills 16:10, 16:9 and 21:9 screens
* Eight-direction walking, quicker turns, smooth scrolling and smooth character movement
* Controller play with an on-screen button diagram
* Five save slots, a quick save and an autosave each season
* A year, season and day calendar
* Optional HD art packs with a parchment interface (see [docs/ART-PACKS.md](docs/ART-PACKS.md))
* A merry man's loot reaches Robin as soon as the man announces it, so walking away no longer loses it
* The manual-word copy protection is skipped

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

On a Steam Deck, use the Linux build. To use an art pack, put its `hd` folder next to the program.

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
