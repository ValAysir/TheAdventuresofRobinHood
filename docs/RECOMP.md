# The recompiled original

The game logic of `ISOVGA.EXE` is **statically recompiled** to C++: every routine becomes a
C++ function that does exactly what the 16-bit x86 code did. At run time there's no CPU
emulator, only generated code plus a small runtime that stands in for DOS and the PC hardware.

```
ISOVGA.EXE ──tools/recomp.py──▶ src/generated/recomp_*.cpp           (337 routines)
ADLIB.OVL  ──tools/recomp.py──▶ src/generated/recomp_adlibovl_*.cpp  (driver glue, 10)
ADLIB.BIN  ──tools/recomp.py──▶ src/generated/recomp_adlibbin_*.cpp  (music driver, 59)
                                       │
src/recomp/cpu.h      registers, flags, ALU/string helpers the generated code calls
src/recomp/machine.*  memory, DOS, VGA DAC, keyboard, mouse driver, 50 Hz timer
src/original.cpp      SDL frontend: video, keyboard→scancodes, controller→mouse
```

## Generating

`src/generated/` is produced from **your** `ISOVGA.EXE` and is a derivative of the original
program, so it's in `.gitignore`: don't publish it. CMake regenerates it automatically when
it's missing, or with `-DRH_REGENERATE=ON` (needs Python 3 and `pip install capstone`). The main
program:

```
python3 tools/recomp.py ../the-adventures-of-robin-hood/ISOVGA.EXE \
        tools/isovga_dispatch_entries.txt src/generated
```

The recompiler unpacks EXEPACK, discovers routines (entry point, interrupt handlers, mouse
callback `3F00`, rule-VM tables `670A`/`676E`, motion tables `5E06`/`5E9A`), and emits one
function per routine. Code shared between routines through jumps is duplicated into each.
Calls push a dummy return address on the emulated stack so `[bp+n]` argument offsets match
the original.

## Runtime decisions

| Original | Port |
|----------|------|
| Load segment | Image at linear 0, code/data segment `0x80`, stack `0000:0800`, PSP `9F00` |
| `INT 21h` | file I/O against the data folder; files the game creates or deletes go to the save folder (`SDL_GetPrefPath`) |
| `INT 33h` | virtual mouse. The game's callback (`0080:3F00`) reads the **mickey counters SI/DI as its pointer position** (x = SI, y = DI/2), not CX/DX |
| `INT 8` at 50 Hz | `Machine::poll` runs the original handler `0080:2611` on real time |
| `INT 9` + port 0x60 | SDL keys → PC set-1 scancodes → original handler `0080:2542` |
| VGA | `A000:0000` is shown directly; palette from writes to ports 0x3C8/0x3C9 |
| Sound driver far call `[2238]` | recompiled ADLIB.OVL → recompiled ADLIB.BIN → OPL ports 0x388/0x389 → ymfm YM3812 → SDL audio (see Sound below) |
| Main loop `683A` | host loop: `6842` (events) + `6883` (one character script) + poll |
| Busy-wait loops | every backward branch calls `Cpu::poll`, which services timer, input and display |

### The scripts' turn

The world is updated in the timer handler, every 11th tick; the scripts run in the main loop, one
character per pass. Some of what an update tells them lasts until the next one only: conditions 18 and
19 ("has just come near", "has just left", `DS:0351`), and a timer that has run out (condition 34, two
updates). A script that isn't run in time misses it for good; in the opening scene that left Robin unable
to move. The original's main loop had all the time the handler left it. Ours shares it with drawing and
sleeping, so `Machine`:

* doesn't sleep while a script or an event is waiting (`scriptsBehind`);
* holds back the next update until the main loop has once had nothing waiting (`runTimerTick`). It sets the
  handler's own busy flag `DS:2208` for that tick, so the BIOS clock and the sound driver's tick go on at
  50 Hz and only the world waits. It tries again at the next tick.

Both end after `MAX_SCRIPT_WORK` = 2000 polls (of 64 loop turns) since the last update: some rules wait for
updates themselves (pictures and pauses, `0080:7D0D`, count down `DS:6706`), and a script may wake itself
for ever. It counts work, not time, so a slow computer gets as much done. Measured over 5,900 updates of
play and the opening scene: where the scripts finished before the next update, they needed at most 512
polls in 99.9 % of them, and more than 1024 once; 2000 polls take about 2 ms. When the game keeps up nothing is ever held.
That figure leaves out the updates whose scripts hadn't finished within the 2000 polls. Counted separately, over 11,900
updates on a simulated clock (the opening scene, then random clicks and walking): 938 of them (8 %) ran into the bound, none
in the opening scene. Of the rest, 99.4 % needed at most 512 polls.

`MachineOptions::clock` replaces the real clock; `tests/opening_test.cpp` plays the opening scene on a
simulated one, with slow drawing, late sleeps and a slow computer. The game's random numbers start from the
BIOS clock: `0080:25E4` stores the low word of INT 1Ah in `CS:25ED` as the program starts, and `0080:25EF` makes each
number from the one before (times 4E35h). That low word now comes from this clock too, not from SDL's, so with a
simulated clock the same input gives the same game.

### Returning past the caller

Some routines discard their own return address to abort the routine that called them: the
speech guard `0080:7540` does `pop ax; ret` when the speaker is off screen, which leaves the
calling action handler. Every generated function records SP on entry. A `ret` with SP above
it sets `Cpu::unwind`, and each call site returns immediately while `unwind` is set. Without
this the stack drifted two bytes per skipped speech and the rule interpreter ran off its
stream after about a minute. `--check-stack` makes the recompiler verify SP after every call
(allowing for `ret n`), which is how that bug was found.

## Sound

`ADLIB.OVL` (loaded with DOS 4B03 at its own segment) is the driver the game calls through
`[2238]` with AH = function: 0 init (ES:BX = ADLIB.BIN), 1 tick (from the 50 Hz timer),
2 play tune/effect AL (with source cell and camera, so effects are positional), 3 set source,
4/5 camera/stop, 6 shut down. It loads `ROBIN.MUS` (53 entries) and calls `ADLIB.BIN`, the
music driver (Richard Joseph's), through a far pointer. Both are recompiled like the main
program (`--module`, loaded at offset 0; one computed jump into an unrolled multiply in
ADLIB.BIN is given its targets with `--computed`). Far calls are routed by segment, and CS is
switched to the overlay's segment for the duration.

OPL writes go to [ymfm](https://github.com/aaronsgiles/ymfm) (BSD-3-Clause, fetched by CMake)
emulating the YM3812 at 49,716 Hz. Audio for each 20 ms tick is generated right after the
timer handler (which runs the driver tick), so music timing is exactly the original's; SDL
resamples for the device and the queue keeps 60–150 ms. The status register reports timer
flags as soon as a timer starts, which is all the driver's AdLib detection needs.
`--no-sound` uses the built-in silent driver; `--wav FILE` records everything.
The PC-speaker driver (BLEEP.OVL/BMUS.BIN) isn't hooked up.

## Widescreen (`src/widescreen.cpp`)

`--hooks` takes addresses: the generated code calls `Host::hook` before executing that
instruction, wherever its code is inlined (`6331` is reached by jumps from four walk
sub-steps, so it gets five call sites). The port uses `4cc5` (below) and `6331`
(eight-direction walking, `docs/CONTROLS.md`). `--hooks 4cc5` makes the recompiled
view-to-screen copy call `Machine::hook`, which snapshots
the finished view buffer `[2152]`, its backdrop `[215A]`, the live map `[2162]`, cube
attributes, camera, animation phase and every character's position, height and frame
(computed like `5DB1`, including the smoke counter `1A99` and the marker `[801B]`). Graphics
are read live from `[2166]` (cubes), `[216A]`/`[216E]` (MEN/MEN2) and `[2172]` (ideograms).

Per snapshot (once per game update):
1. `renderWorld(onlyView)` redraws the original 8×8 view over the game's backdrop. Pixels that
   differ from the game's buffer are things the game drew that the renderer doesn't model;
   they're kept as extras. In testing this difference is 0 pixels, and a few dozen at
   moments with the smoke effect.
2. The frame art's view column is mirror-tiled across the width, the whole map is drawn
   over it, and the extras are pasted at the original position.

**Sprite centring.** The original character art isn't centred in its 16×16 box: Robin's feet
are at column 4.5, so he's drawn 3 px left of his position, and the mirrored facings 3 px
right, a 6 px sideways jump on every turn between them. The widescreen renderer shifts each
character so the feet of its current facing's standing frame (`base + facing offset`) sit on
the box centre; mirrored frames get the opposite shift, and riders use their mount's.
`tests/sprite_centring_test.cpp` checks it (`ctest`): original ±3.0 px, centred 0.0 px in all
four facings. The exact 8×8 comparison still uses uncentred sprites.
`--no-sprite-centring` restores the original placement.

**Smooth scrolling.** The game recentres by stepping its camera (`DS:2200/2202`) a cell at a
time inside one update (`0080:5BF0`), redrawing after each step but without pausing, and scene
changes set it outright (`791B`); both read as a jump. The renderer keeps a visual camera that
follows the game's with a critically damped spring (ω = 13/s): a recentre eases in and out
over about half a second, a multi-step pan glides at a steady speed, and jumps over 8 cells
snap. The world is drawn at an origin offset by the difference (`-(dx-dy)·16, -(dx+dy)·8`
for a camera difference of dx, dy cells), and rebuilt every frame while the offset is
non-zero. Game overlays (pointer, speech) stay in screen space; the controller's target
bracket follows the world. `--no-smooth-scroll` restores the jump; `RH_WATCH_SCROLL=1` logs the
offset per frame.

Per frame: the game's pointer is taken off a copy of the screen (docs/CONTROLS.md, Pointer), the left
panel comes from that copy unless the art pack's is drawn, and pixels in the view column that differ
from the snapshot buffer (or from the frame art outside it) are overlays drawn after the copy
(speech), pasted at the same offset; the pointer goes on last. The live view is detected by the screen
matching the last snapshot buffer; other screens (title, pictures, aerial map) are shown 4:3
centred. The original view sits in the middle of the world area. Mouse coordinates are mapped
back to the original screen, so clicks work where the original view is.

## Speech (`src/speech.cpp`, `src/uispeech.cpp`)

**Text.** A rules file has some 380 messages: `DS:217E` points to their offsets (`DS:2182` of them) into the text at `DS:217A`.
A message begins with one `[` for each further wording, and has `]` after each but the last; 0 ends it. Action 2 and its like take a
wording at random (`833C`), 3 and 4 a certain one (`837C`). Bytes from 80h up are words and parts of words: FFh is the first of a list
of 96 at `DS:[801F]` with `|` after each. `@#` would be the number in `DS:8023`, but no message has it. Below 20h are accented letters: 01 â,
02 ä, 04 ç, 05 Ç, 06 è, 07 é, 0B ì, 0C ï, 0D ò, 0E ô, 0F ö, 10 ù, 11 ü, 12 ß, 13 ê, 15 î, 16 û, 17 à, and for one prayer in Old English
1B+1C æ, 1D þ, 1E ī, 1F ð. There are no other control codes. Names of pictures are messages too (action 83).

**Printing.** `8256` unpacks into `DS:7F78` (A0h bytes), and `81F5` breaks it: the 61st letter of a line starts the next line at the last space
(a `|` there), but on the second line ends the text. No English message is that long; eight in the other languages are, and lose their
end. `81B8` sets the time `DS:801D` to letters / `DS:801E` + 4 updates, `5196` draws the bubble over the strip above the view (rows 0 to 15) and
`520D` the letters. `81DE` counts down once per update, puts the strip back (kept at `DS:215E`) and sets the speaker `DS:801B` to FFFF. Nothing
fades. A map or picture covers the words while their time stands still, and coming back from it (`54BC`) draws a clean strip. The line to the
speaker is in the view (`4C6F`). Also in that strip: captions under story pictures (action 84, no speaker). `83E6` prints numbers (coins, status screen)
through the **same buffer**, so that may hold "4" while the words show. `5875` prints disk errors elsewhere, by itself.

**Reading it.** `SpeechWatch` looks at memory once per frame, with no hook: what the buffer and the wordings of the last message (`DS:7F76`)
would look like is compared with the strip. Only a whole match counts as showing. A frame can fall into the middle of printing; then the words before
stay, and the pixels are still known to be speech. The whole message is told, also what the game cut off. `tests/speech_test.cpp` prints every
wording in all four languages with the game's own code and reads the letters back off its screen.

**Drawing it.** `Widescreen::Without::speech` leaves out the bubble and the line; `UiLayer` draws the scroll. `SpeechPlace` puts it beside the
calendar, or below it if three lines don't fit there or the speaker can't be reached from there, and keeps it still while one text shows, except to
follow a speaker who walks out from under it. The "Saved" note makes room.

**Captions.** Action 83 (`7CAA`) fades out, loads the picture its message names (`547A` keeps the name at `DS:546D`) and fades in; 84 prints
a caption over it, in the same strip; 85 (`7CF5`) waits for a key, a click or its number of 0.22 s (0: no end); 86 (`7D3B`) fades back to
the view. While `DS:2209` is 1 no time runs, so a caption stays until the next one is printed over it or the picture goes. Nothing is
ever put back beneath it.

| Picture | English messages | Wait |
|---------|------------------|------|
| WIZARD.GFX, the druid Aelfstan: his gift | 165, 166, 167 | 40, 40, 90 |
| the same, his runes | two or three of 206 to 223 | 40 each, the last 90 |
| GALLOWS.GFX: somebody hanged | 355 | 60 |
| GALLOWS.GFX or DYING.GFX: Robin's end | 81, 82 or 83 | 0 |
| DYING.GFX: his remorse | 335 | 0 |
| WON1.GFX | 342 or 343 | 0 |
| WON2.GFX | 352 | 0 |

The other pictures have none. `StoryPictures` (`src/storypicture.cpp`) knows the picture by that name and by its pixels below the strip, and has
its file's pixels for `SpeechWatch` and for `Widescreen`, which puts them where the caption was left out. `captionSpot`
(`src/uispeech.cpp`) says for each picture where the scroll goes and what a tail points at. The druid's mouth moves (action 88: `7E08`, `7DB4`),
so what is below the strip always comes from the screen.

## Scene canvas, gliding and pacing

The widescreen live view is drawn by `SceneDraw` (`src/scenedraw.cpp`) on an off-screen
canvas where one original pixel is exactly 5 × 6 canvas pixels (the original's 5:6 pixel
shape, so tiles meet without seams), then scaled once, smoothly, to the window.

* `src/scene.cpp` turns the snapshot into an ordered list of pieces, with the order and
  projection of `renderWorld`. `tests/scene_test.cpp` compares the two pixel for pixel.
* Layers: backdrop, the pieces, the extras the renderer doesn't model, then the UI. The UI
  routines draw as before, once on black and once on white; what comes out the same is what
  they cover.
* The classic renderer (`Widescreen`) is still used for the other screens, for 4:3, for save
  thumbnails, with `--classic-graphics`, on computers without graphics acceleration, and if
  the graphics driver refuses the canvas.
* **Art packs** (`src/artpack.cpp`): HD pieces each have their own texture and are loaded as
  they come into view, a few milliseconds a frame. A restart (quick load, new game) rebuilds
  the textures made from the game's memory and keeps the pack's, its tiles only if the
  season is the same. A device reset drops everything.
* **Character pictures** (`src/artcache.cpp` decides, `SceneDraw` loads) are loaded within the
  same time per frame: first the pieces in view, then the in-between each running change should
  show now, then the rest of those changes, then everything the characters in or near the view
  use: all their frames, then their in-betweens, the player's first, then those in view, then
  those near it. What one uses is its sheet, from its base frame (`DS:0261`) over both facings
  (`DS:02D9` apart), and the folders `AAA-BBB` with AAA in it. At most 256 MB are held (30,720
  bytes each). Over that, one goes for each that comes: of those nobody present uses the
  longest unused, then in-betweens of those present, and only then their frames, again the
  longest undrawn first; never one drawn in the last two seconds. (All in-betweens of a change
  on screen count as drawn.) In the background, an in-between never replaces one of somebody
  present: if they need more than fits, the rest load when they are to be drawn. While a frame
  isn't in yet, the character's frame before it stays, if it was on the same sheet. If the
  driver refuses an in-between, no more of them are loaded, but the other pieces still are.
* Mirrored characters are the same texture drawn with `SDL_FLIP_HORIZONTAL`. At its own size and
  whole-pixel positions that samples every pixel at its centre in SDL's Direct3D and OpenGL
  renderers, as unflipped, and is exact in the software renderer. (The game's own art is scaled
  up and keeps its mirrored copies.)
* **The window** starts at 384 × 240 times `--scale` (320 × 240 with `--no-widescreen`),
  smaller if it and its borders wouldn't fit the desktop's usable part.

**Gliding** (`src/glide.cpp`). The game moves characters once per update (11 ticks, 0.22 s).
The displayed position travels to the new one in a straight line over that time. It snaps
when a character moves more than one cell on either axis, appears or disappears, or the live
view returns. Riders follow their mount. Depth order and hiding use the displayed cell.
Clicks and targeting use the game's positions.

Walking straight, Robin is drawn further on by the fraction of a unit `extraStep` still owes him
(`restX`/`restY` in the snapshot), so his steps look even.

`Glide` also times each change of character frame over the same 0.22 s: the frame before and a
progress from 0 to 1, passed on in `CharPose` and `Piece`. `SceneDraw` picks picture
floor(progress × (K + 1)) of the K in-betweens. Whatever snaps, or turns to a mirrored facing,
shows the new frame at once. A move on foot without a change of frame is timed the same way
(`step`) and plays the folder AAA-AAA, if there is one. A change that arrives early starts from
the last game frame. All pictures of a change are centred like the new frame.

**Pacing** (`src/recomp/pacing.h`). With a display that presenting waits for, the frontend is
called once per refresh (above 240 Hz, every second or later one); otherwise 60 times a
second by the timer. It aims 1 Hz above the reported rate, as systems report 59.94 Hz as 59, and
presenting waits for the display. The game's 50 Hz clock is separate. `RH_FAKE_HZ=N` pretends to be an
N Hz display in headless runs.

### Copy protection

Two checks are skipped, so no manual is needed:
1. `0080:43CB` asks for a word from the manual: not called.
2. `0080:445B` (during setup) hangs forever unless the stored hash `[43C7]` is `0x2BB`, the
   value it accepts unconditionally. The port sets it before setup.

### Debugging

* `RH_TRACE=1` logs DOS calls, opened files, mouse events, and once a second the vram fill
  and the last loop address (`Cpu::lastLoop`), which finds hangs quickly.
* `--headless --frames N --shot out.bmp --script "120:click 160 100;400:shot a.bmp"` drives
  the game without a window.

## Replacing routines

Any generated routine can be swapped for hand-written C++ with the same contract (registers +
memory in, registers + memory out). The native renderer in `src/iso.cpp` is the first
candidate. That's the path to enhancements such as widescreen, smooth scrolling and
higher-resolution UI.
