# Parchment interface: implementation plan

> **For agentic workers:** use superpowers:subagent-driven-development. Your task's section, the Global Constraints
> and the picture table are your requirements; the spec settles anything left open.

**Goal:** the interface in high resolution, in the parchment style the user chose, with the game's behaviour unchanged.

**Architecture:** each frame, plain functions turn the game's state into a list of UI items (pictures, stretched
plates, text) in canvas pixels. `UiDraw` paints the list over the scene canvas with SDL, keeping textures for pictures
and lines of text. Each group of the interface can be switched on alone; a group that is off, or lacks a picture, is
drawn by today's 8-bit code.

**Tech stack:** C++17, SDL2, stb_image, stb_truetype 1.26 (public domain, in `src/third_party/`).

**Spec:** `docs/superpowers/specs/2026-12-23-parchment-ui-design.md`. Look: `hd-ui/mockups/b-*.png` beside `port/`;
the numbers behind it: `hd-ui/source/ui.py` (`st == 'b'`), whose pixels are canvas pixels (1920 x 1200 = 384 x 200
original pixels, so 5 x 6 each).

## Global Constraints
- Original logic, rules, timing, wording and controls unchanged. Every click area stays where the original has it.
- F8 (art off), `--classic-graphics`, `--no-art-pack` and a pack without `ui/` look exactly as at bd0a12b.
- A group with a missing or unusable picture is drawn the old way as a whole, with one line in the log.
- Every window shape, 320 to 640 original pixels wide, 4:3 included. Readable at 1280 x 800.
- Text and pictures are rasterised once and kept; no per-pixel CPU work each frame for a group that is on.
- Survives `devicesReset`, `targetsReset`, quick load and F8 at any moment.
- Saves from older builds load. Saves from this build are read by older builds without an error.
- No new library except stb_truetype. No warnings with -Wall -Wextra; suits MSVC /W4.
- Art and the font stay out of git, in the pack; `docs/ART-PACKS.md` lists every file and size.

## Pictures: `ui/` in the art pack (PNG, straight alpha)
"Plate" = stretched: corners as drawn, edges and middle stretched; the number is its border on every side.

| Group | Files | Size |
|---|---|---|
| base | `font.ttf` (Grenze 600), `font-licence.txt`; `slip.png` plate 24 | 240 x 60 |
| calendar | `season-0..3.png` (spring, summer, autumn, winter) | 44 x 44 |
| panel | `panel.png` (whole strip, rules, empty bar and coin box drawn in) | 320 x 1200, clear where the world shows |
| panel, pad | `icon-00..17.png`, `icon-00..17-grey.png`, `icon-00..17-red.png` | 80 x 96 |
| panel, pad | `armed.png` (green corners) | 100 x 116 |
| panel, pad | `bar-blue.png`, `bar-red.png` (filling, bottom to top), `tip-blue.png`, `tip-red.png` | 24 x 600; 28 x 24 |
| panel, pad | `portrait.png`, `portrait-red.png`, `purse.png` | 120 x 120; 70 x 90 |
| pad | `disc.png`, `disc-red.png`; `button-a/b/x/y.png` | 116 x 116; 48 x 48 |
| pad | `tab.png`, `tab-on.png` (under "L2", "R2"); `coins.png` (box); `bar-pad.png` (empty, level) | 66 x 48; 76 x 54; 160 x 28 |
| pad | `bracket.png` (round the pad's target), `bracket-armed.png` | 120 x 140 |
| pointer | `pointer.png`, `pointer-green.png`, fingertip at (24, 4) | 80 x 96 |
| speech | `scroll.png` plate 60 left and right, 24 top and bottom; `tail.png` (stretched downwards) | 400 x 100; 40 x 200 |
| windows | `window.png` plate 48; `row.png`, `row-on.png`, `row-dim.png` plate 20; `frame.png` plate 12 | 400 x 400; 200 x 120; 100 x 100 |
| windows | `key.png`, `key-on.png` plate 16 (buttons and tabs) | 160 x 80 |
| status | `status.png` (whole screen, empty bars, all words and the three buttons with F1 F2 F3) | 1600 x 1200 |
| status | `status-bar.png` plate 6 (filling), `status-on.png` plate 16 (highlight) | 60 x 40; 100 x 100 |

## Tasks

### Task A1 (art): groups base, calendar, panel, pad, pointer, speech
Made from `hd-ui/source/` into `hd-ui2/ui/`, with a composed check picture for each group against `b-*.png`.
### Task A2 (art): groups windows and status
Same place. `status.png` keeps every button and bar where the original screen has them.

### Task 1: the UI layer, with the calendar and notices on it
Files: create `src/uiart.*`, `src/uidraw.*`, `src/uilist.*`, `src/third_party/stb_truetype.h`, `tests/ui_test.cpp`;
change `artpack.*`, `original.cpp`, `calendar`/`savemenu` users, `CMakeLists.txt`, `docs/ART-PACKS.md`.
Produces: `struct UiItem` (picture | plate | text; destination in canvas pixels; colour; opacity; name),
`using UiList = std::vector<UiItem>`; `UiArt::has(UiGroup)`; `UiDraw::draw(const UiList&, SDL_Texture* canvas)`;
`UiDraw::textWidth(text, size)`. Text: Latin-1 letters at least, figures as tall as capitals (the `lnum` forms).
Tests: plates keep their corners; text measures as drawn; accents; a missing file switches only its group off; a
bad one too; nothing drawn twice after a device or target reset; the calendar's place at 320, 384, 426 and 640 wide.
Also the five minor points of the freeze review, listed at the end of the spec.

### Task 2: panel, pad view and pointer
The world is drawn under the panel, the view exactly where it is today (`viewX` unchanged). Icon states 0 hidden,
1 recovering, 2 ready, 3 pressed or armed, with the armed corners only for icons that wait for a target. The bar shows
the panel's level and direction in both views. The game's own pointer pixels are left out while ours is drawn; the
pointer stays at the game's position. Order: world, panel or pad view, bracket, calendar, speech, pointer.
Tests: list for every icon state and pad layer; click areas against drawn places; level 0, full, rising, falling;
no trace of the old panel or pointer in the canvas; the game's other overlays still there.

### Task 3: speech
A hook where the game prints speech hands over the line's text (its own packing and accent codes decoded), speaker
and time; the game's bubble pixels and beam are left out while ours is drawn. Wrapped to at most three lines, whole on
screen, clear of the calendar and the panel; tail to the speaker as he glides; text fades or changes as today.
Tests: every string in the game's text files decodes without an unknown code and fits; a speaker at each edge;
speech across a quick load; two speeches in a row; F8 during a speech.

### Task 4: save window and new-game question
Same keys, pad buttons and results as `SaveMenu` today. Yes and No are buttons: only a click on Yes starts a new game;
a click on No or right click closes; elsewhere does nothing; A/Enter and B/Escape as today. Thumbnails: 320 x 200, full
colour, taken from the canvas with no visible hitch, in a file of their own beside the save's `.meta`, which keeps the
old small one. The window also opens over the status screen, pictures and map.
Tests: rows, tabs and buttons hit where drawn at each width; a save without the new file, with a damaged one, and one
overwritten by an older build (stale picture) show the right thing.

### Task 5: status screen
The game's screen, its bars read from the game's own picture or data, redrawn from the `status` group; pad highlight;
every click area unchanged. Tests: bars at both ends and either side of the middle; save window and question above it.

### Finish
Whole-branch review from bd0a12b; pictures installed in `hd/ui/`; fresh builds; live test in a real window with mouse,
keys and F8 at 16:10, 16:9 and 4:3; delivery.

## Review Focus
- Speech while the panel is hidden by the pad, and when switching between mouse and pad mid-speech: whole and once.
- A quick load or F8 with the save window, a speech or an armed icon showing: no leftovers from before.
- A pack from yesterday (no `ui/`): exactly today's interface.
- A very wide or 4:3 window: nothing overlaps or runs off the edge.
- An odd overlay the game draws itself (map, messages): still visible.
