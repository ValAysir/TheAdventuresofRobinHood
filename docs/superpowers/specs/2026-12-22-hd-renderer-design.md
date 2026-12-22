# Smooth movement and HD art support: design

Status: approved 2026-12-22.

## Intent

Smooth out play and let the game take on a new look. Characters hop about 4.5 times a
second while the camera glides at 60 frames a second, and pixels are uneven on most
screens. The look is to be upgraded too, so the new drawing stage is built around
higher-resolution, full-colour art from the start.

**Goals**
1. Characters glide between game updates.
2. Even pixels and fine-grained scrolling at any window size.
3. Full-colour, higher-resolution art can replace any tile or character frame, one file at a
   time, with the original art filling the gaps.
4. The game itself (rules, timing, collision, saves) is unchanged.

**Non-goals (later projects)**
* The full set of new art: about 395 character frames and 203 tiles, plus icons and pictures.
  Choosing the style is the first step of that project.
* Extra in-between animation frames, shadows, lighting and water effects. The new stage
  should leave room for them, but they aren't built here.
* HD versions of full-screen pictures, the crystal-ball map, the font, HUD and menus.

**Would count as failure:** controls that feel slower, a game that can't be played with a
half-finished art pack, visible seams between tiles, or losing the original look as an option.

## How it works today

* The game updates every 11 ticks of its 50 Hz timer (220 ms). Each time it copies its view,
  `Machine::hook` (0080:4CC5) takes a `ViewSnapshot`: map, camera, characters.
* `Widescreen::rebuild` paints the world into an indexed frame 200 lines high.
  `Widescreen::compose` (since split into `prepare` and `paint`) adds the game's overlays (speech, pointer). `original.cpp` then paints
  the target bracket, HUD, calendar and menus into the same frame.
* `Video::present` stretches that frame to the window with nearest-pixel scaling. On the Deck
  (384x200 to 1280x800) a pixel is 3.33 x 4 screen pixels, so columns are uneven.
* Scrolling is rounded to whole original pixels.

## Approaches

| | Approach | Trade-off |
|---|---|---|
| **A (chosen)** | Layered scene on the graphics chip: tiles and characters drawn separately, UI as a layer on top | Rebuilds the final drawing stage; allows full colour, soft edges, later lighting |
| B | The same software painting on a canvas 4-6 times larger | Smaller change, but the processor does all the work (Deck battery) and lighting is hard |
| C | Full 3D | Nearly a new game, and loses the hand-drawn feel |

## Design

### 1. The scene canvas

The world is drawn with `SDL_Renderer` into an off-screen canvas where **one original pixel is
exactly 5 x 6 canvas pixels**. That ratio is the original 5:6 pixel shape, so every tile
position is a whole number and neighbouring tiles meet without seams. The finished canvas is
then scaled once, smoothly, to the window.

| | Original | On the canvas |
|---|---|---|
| Tile | 32 x 32 | 160 x 192 |
| Character or icon frame | 16 x 16 | 80 x 96 |
| Deck view | 384 x 200 | 1920 x 1200 |

* Scrolling and gliding move in canvas pixels, finer than one screen pixel on the Deck.
* On the Deck and at 1080p the canvas is scaled down, so art is as sharp as the screen allows.
  At 1440p it is enlarged by 1.2 and at 4K by 1.8, slightly soft.
* This replaces the 192 x 230 tile size suggested in conversation: at that size tiles would
  land on fractions of a pixel and show seams.

Layers, bottom to top: backdrop; ground tiles; layer 1, characters and layer 2 in the
original depth order (including the marker beam); pixels the game drew into its view that the
renderer doesn't model (smoke); the UI layer.

### 2. The UI layer

Speech, the pointer, original panel, target bracket, HUD, calendar, "Saved" note and menus
keep their present look and drawing code, on a transparent layer at the original
resolution, enlarged evenly over the world. These routines only write pixels and never read
the frame, so transparency can be found without rewriting them. Game speech stays above the
calendar, as now (`restoreOverlays`).

The target bracket follows the character's displayed (gliding) position.

### 3. Gliding

Each character has a **displayed position** (x, y, height) separate from the game's.

* When the game moves a character, the displayed position travels in a straight line from
  where it is now to the new position over one game update (11 ticks). It starts on the next
  drawn frame, so the response to the stick begins as soon as it does today. The displayed
  position arrives up to 220 ms after the game's.
* Several snapshots can come from one update (the game redraws while recentring). Only a
  changed position starts a new glide; a repeated snapshot never restarts one.
* **Snap instead of glide** when a character moves more than one cell on either axis, appears
  or disappears, or the live view has just returned (loading, scene change, map, menus,
  pictures).
* **Walls:** depth order and the "hidden inside this tile" rule use the cell of the displayed
  position. If a diagonal glide clips a cell that is neither its start nor its end, the end
  cell is used, so nobody flickers behind a corner.
* **Riders** take their mount's displayed position plus the game's rider offset, so they
  never drift apart.
* Animation frames still change when the game changes them: smooth travel, original stride.
* Only what's drawn changes. Clicks and targeting still use the game's positions.

### 4. Frame pacing

Drawing is currently requested 60 times a second by a timer and then waits for the display,
two clocks that can disagree. With the new stage, drawing follows the display's refresh (60 or
90 Hz on Decks). The game's 50 Hz clock and sound stay on their own timing. If the display
gives no refresh wait, the 60-a-second timer remains.

### 5. Art packs

A folder of ordinary 32-bit PNGs with transparency. Every file is optional.

```
hd/
  tiles/spring/00.png .. 59.png      160 x 192
  tiles/summer/  tiles/autumn/  tiles/winter/
  characters/000.png .. 479.png      80 x 96, numbered as in FORMATS.md
  icons/00.png .. 99.png             80 x 96 (only icons shown in the world)
  backdrop.png                       1280 x 1200, the leafy surround
```

* Season folders map to the original files as Spring 0, Summer 2, Autumn 3, Winter 1.
* Looked for in `--art-pack DIR`, otherwise in an `hd` folder next to the program.
* Missing file: the original piece is used. Wrong size or unreadable: the original is used
  and one line goes to the log. A bad pack never stops the game.
* Only the current season's tiles are loaded. Mirroring for facings, and sprite centring, work
  as now, with the shift taken from the original frame so original and HD frames line up.
* If the game changes the palette (a fade), original pieces are recoloured and HD pieces are
  dimmed to match.

`rhassets.py hd-template` writes every original piece enlarged to the right size with the
right name: a starting pack to paint over that also shows each tile's exact edge.
Tile edges that meet a neighbour must stay solid, not soft, and this goes in the guide.

Packs made by enlarging or painting over the originals derive from the game's art, so `hd/`
is added to `.gitignore`.

### 6. Options

| Option | Effect |
|---|---|
| (default) | New stage, gliding on, art pack if there is one |
| `--classic-graphics` | The present renderer, unchanged |
| `--no-smooth-motion` | No gliding |
| `--no-art-pack` | Original art only |
| F8 | Switch between original and HD art while playing |

The new stage covers the widescreen live view. A 4:3 window, `--no-widescreen` and all
non-play screens use the present path. If the graphics driver can't provide the canvas, the
port falls back to the present renderer and logs it.

Save thumbnails still come from the present renderer.

### 7. Structure

| Unit | Job |
|---|---|
| `glide` | Snapshots + time in, displayed positions out. No SDL. |
| `scene` | Snapshot + displayed positions in, ordered list of pieces to draw out. No SDL. |
| `artpack` | Finds, checks and loads PNGs; answers "HD piece or original?" |
| `scenedraw` | Draws the list with SDL and composites the UI layer |
| `widescreen` | Kept as the classic renderer, overlay source and correctness reference |

PNG loading uses `stb_image` (single file, public domain), so there's no new library to install.

## Checking it

* **Scene order:** with gliding off, painting the `scene` list with original art must match
  `renderWorld` pixel for pixel, over several cameras and seasons.
* **Glide:** unit tests for steady walking, turning, repeated snapshots, teleports, riders,
  clipped corners and returning from a menu.
* **Art pack:** missing, wrong-size and damaged files; season mapping; a partial pack.
* **Seams:** a headless picture of flat ground over a bright backdrop shows no backdrop.
* **Speed:** 60 frames a second in fullscreen on the Deck; processor and battery use compared
  with the present version. This and the feel of the controls need checking on a real Deck.
* The existing six tests still pass.

## Order of work

1. New stage with original art (even pixels, fine scrolling).
2. Gliding and frame pacing.
3. Art packs and `hd-template`.
4. A small sample to prove the pipeline: a few ground, tree and wall tiles and one Robin walk
   cycle. It is test art, and a cheap way to try a style before the full art project.

Each stage is playable on its own.

## Left to the builder

Class and function shapes, texture atlases, how UI transparency is detected, and test layout.
