# Controller layout and button HUD Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Four button layers (none / L2 / R2 / L2+R2) that fire the game's icons in one press, d-pad directional targeting, right-stick look-around, left-stick pointer on the crystal-ball map, and a floating button HUD that replaces the icon column in widescreen.

**Architecture:** `ControllerScheme` keeps turning pad input into the clicks the game understands (`Machine::queueClick`). Pure helpers (layer table, directional pick) live in `src/padmap.h/.cpp` so they can be unit-tested without a machine. A new `src/hud.h/.cpp` draws the HUD onto the composed frame. `Widescreen` gains a hidden-panel mode and an extra look offset added to the smooth-scroll offset.

**Tech Stack:** C++17, SDL2, CMake/CTest (existing project).

**Spec:** `docs/superpowers/specs/2026-12-13-controller-hud-design.md`

## Global Constraints

- Game logic untouched: every action is a click on an icon (`ICON_X/ICON_Y`) or a character (`CHAR_SX/CHAR_SY` + (64,16)), as now.
- Layers: none Y0 X1 B3 A4; L2 Y8 X6 B13 A5; R2 Y12 X10 B9 A7; L2+R2 A11 (Y/X/B empty). Icon numbers as in `docs/CONTROLS.md`.
- An icon with state `1AE9[i] < 2` is hidden in the HUD and its button does nothing.
- Targeted icons (`27BA[i] == 1`): one press = icon press + character click. No character in the game's view → nothing happens (no arming).
- Bow (0) is held while Y is held; every other action is a press+release.
- Keyboard and mouse behaviour unchanged; mouse motion shows the original panel and pointer.
- Generated code (`src/generated`) and game data never committed.

## Review Focus

- The selected target walks out of the game's 8x8 view between the icon press and the character click: the character click must not be sent (it would become a ground click and walk Robin). Test in Task 1.
- A face button pressed when no icons are shown (speech, "click to continue"): A still clicks (160,100) as before; the others do nothing. Test in Task 1.
- L2 or R2 held while walking: walking continues unaffected. Test in Task 1.
- Crystal-ball map up while L2 is held (the button that opened it): left stick must move the pointer, not walk, and A must click the map. Test in Task 3.
- Switching from pad to mouse with an icon still pressed (bow held): releasing Y after moving the mouse still releases the icon. Test in Task 1.

---

### Task 1: Button layers and one-press actions

**Files:**
- Create: `src/padmap.h`, `src/padmap.cpp`
- Modify: `src/controller.h`, `src/controller.cpp`, `CMakeLists.txt`
- Test: `tests/padmap_test.cpp`

**Interfaces:**
- Produces:
  - `enum class Face { Y, X, B, A };` `enum Layer { BASE = 0, L2 = 1, R2 = 2, BOTH = 3 };`
  - `int iconFor(int layer, Face f)` → icon number or -1 (table in Global Constraints).
  - `int layerFor(bool l2, bool r2)`.
  - `ControllerScheme::layer() const -> int`, `ControllerScheme::target() const -> int` (for the HUD).
- Removes from `ControllerScheme`: `cycleAction`, `action_`, LB/RB/d-pad action cycling, the yellow icon box, B-cancel, X/Y/Back shortcuts.

- [ ] **Step 1: Write the failing test** `tests/padmap_test.cpp` (no framework; `return 1` on failure):
  `iconFor(BASE,Y)==0`, `iconFor(BASE,X)==1`, `iconFor(BASE,B)==3`, `iconFor(BASE,A)==4`,
  `iconFor(L2,Y)==8`, `iconFor(L2,X)==6`, `iconFor(L2,B)==13`, `iconFor(L2,A)==5`,
  `iconFor(R2,Y)==12`, `iconFor(R2,X)==10`, `iconFor(R2,B)==9`, `iconFor(R2,A)==7`,
  `iconFor(BOTH,A)==11`, `iconFor(BOTH,Y)==-1`, `layerFor(true,true)==BOTH`, `layerFor(false,true)==R2`.
- [ ] **Step 2: Add `padmap_test` target + `add_test(NAME padmap COMMAND padmap_test)`; build; expect a link failure.**
- [ ] **Step 3: Implement `padmap.cpp`.**
- [ ] **Step 4: Rework `ControllerScheme::update`:** layer from `lt > 0.5`, `rt > 0.5`. On a face-button edge: icon = `iconFor(layer, f)`; skip if -1 or state < 2. Targeted (`27BA[icon]`): if `target_ >= 0` and still in view, queue icon press, then character press/release; keep the character index in `pendingTarget_` and, if it is no longer in view when the icon press has been consumed, drop the character click (add `Machine::clearClickQueue()` and queue the character click only after `ds8(0x27CE) == 1` is seen on a later frame). Otherwise skip. Bow: press on edge, release when Y goes up (track in `heldIcon_`, released even after `mouseUsed()`). Others: press+release. A with no icons visible: click (160,100) as now. Start: portrait (18) press+release.
- [ ] **Step 5: Headless check** (`build/robinhood --headless --no-sound --frames 8900 --script ...`): `pad x 1/0` with a soldier in view → `state` shows the sword used (icon 1 pressed then 2) and no ground walk; `pad y 1` … `pad y 0` → icon 0 state 3 while held, 2 after; `pad lt 1` + `stick 0.9 0` → Robin keeps walking; `pad b 1` with L2 and no crystal ball → icon states unchanged.
- [ ] **Step 6: Run `ctest`; expect padmap and sprite_centring PASS. Commit.**

### Task 2: D-pad directional targeting

**Files:**
- Modify: `src/padmap.h/.cpp`, `src/controller.cpp`
- Test: `tests/padmap_test.cpp`

**Interfaces:**
- Produces: `struct Cand { int id; float x, y; };` and
  `int pickInDirection(float ox, float oy, const std::vector<Cand>& c, float dx, float dy, int current, bool repeat)`:
  candidates inside the 90° cone around (dx,dy) from (ox,oy), screen coordinates (y down), sorted by distance. `repeat == false` → nearest; `repeat == true` and `current` in the cone → the next one after it (wrapping). Empty cone → `current`.

- [ ] **Step 1: Tests:** origin (0,0); cands {1:(10,0)}, {2:(30,2)}, {3:(0,-20)}, {4:(-15,0)}.
  `pickInDirection(0,0,c,1,0,-1,false)==1`; `(…,1,0,1,true)==2`; `(…,1,0,2,true)==1`; `(…,0,-1,-1,false)==3`; `(…,0,1,4,false)==4` (empty cone keeps current); `(…,-1,0,1,false)==4`.
- [ ] **Step 2: Run; expect FAIL. Implement. Run; expect PASS.**
- [ ] **Step 3: Wire:** on a d-pad edge, candidates = `visibleTargets` with sprite centres (`CHAR_SX+8`, `CHAR_SY+8`), origin = Robin's sprite centre; `repeat` = same direction as the previous d-pad press and `target_` was picked by it. Remove LT/RT target cycling.
- [ ] **Step 4: Headless check with two characters in view:** `pad right` picks the one to the right; a second press cycles. Commit.

### Task 3: Look-around, crystal-ball pointer, pointer removal

**Files:**
- Modify: `src/original.cpp`, `src/widescreen.h/.cpp`, `src/controller.h/.cpp`

**Interfaces:**
- Produces: `void Widescreen::setLook(float x, float y)` (stick, -1..1); the look offset (cells) eases toward `stick * 2` cells with the same spring as scrolling and is added to the scroll offset in `updateScroll`. `ControllerScheme::mapMode(const Machine&) -> bool` (`ds8(0x6708) == 1`).

- [ ] **Step 1: Remove the right-stick pointer and R3 click from `original.cpp`.** Pass `ps.rx, ps.ry` (dead zone 0.18) to `wide.setLook` every frame; zero when not in the world view.
- [ ] **Step 2: Map mode:** when `mapMode`, the scheme does no walking (release any held arrow, `setExtraStep(-1,-1,…)`) and no face actions; `original.cpp` moves the emulated mouse with the left stick (220 px/s × 160 px/s, the old right-stick feel) and A sends `mouseChanged` left down/up at the pointer; B sends key Escape (0x01) to leave.
- [ ] **Step 3: Park the game's pointer** at (8,190) (inside the panel, hidden in HUD mode) when the pad becomes active and not in map mode.
- [ ] **Step 4: Headless check:** `stick`-free run with `pad` right stick → `RH_WATCH_SCROLL` shows the offset moving toward ±32/16 px and back to 0. Use the crystal ball (Alt+472 then `pad lt 1`,`pad b 1`), move the left stick, `pad a` → Robin's position changes to the chosen place. Commit.

### Task 4: HUD and hidden panel

**Files:**
- Create: `src/hud.h`, `src/hud.cpp`
- Modify: `src/widescreen.h/.cpp`, `src/original.cpp`, `src/controller.cpp` (drop old panel box), `CMakeLists.txt`
- Test: `tests/hud_test.cpp`

**Interfaces:**
- Consumes: `iconFor`, `layerFor`, `ControllerScheme::layer()`, `ControllerScheme::target()`.
- Produces:
  - `void Widescreen::setHidePanel(bool)`: `viewX = (width - 256) / 2`, the panel columns are not copied, overlay diffs start at x = 64 as now.
  - `struct HudInput { int layer; uint8_t iconState[20]; const uint8_t* iconSprite[20]; const uint8_t* portrait; float energy; const uint8_t* moneyArea; };`
  - `HudInput hudInputFrom(const recomp::Machine& m, const uint8_t* screen320)`: sprites from the far pointer at `DS:2172`, sprite `40 + i` (`60 + i` when state 3), 16×16, same sprite format `renderWorld` reads; energy = filled fraction of the original panel bar (find its column/rows from a vram dump and note them in a comment); money area = the panel's bottom strip copied from `screen320`.
  - `void drawHud(uint8_t* frame, int width, const Palette& pal, const HudInput& in)`: bottom-left diamond (Y top, X left, B right, A bottom), 2-px dark backing, each shown icon with a 7-px disc glyph (Y yellow, X blue, B red, A green) and its letter (tiny built-in 3×5 font); hidden/empty slots draw nothing; "L2"/"R2" badge above the diamond for layers 1–3; portrait with a horizontal energy bar (portrait width, 3 px) below it and the money strip, to the right of the diamond.
- [ ] **Step 1: Test** `hud_test`: synthetic `HudInput` (solid 16×16 sprites of colour 7), layer 0, only icons 0 and 4 shown → pixels in the X and B icon boxes equal the background; the Y and A boxes contain colour 7; the Y glyph contains the palette index nearest yellow; `energy = 0.5` fills half the bar.
- [ ] **Step 2: Run; FAIL. Implement. Run; PASS.**
- [ ] **Step 3: Wire:** in world mode with `scheme.active()` → `wide.setHidePanel(true)` and `drawHud` after compose; otherwise the panel as now. In 4:3 / picture mode: paint the HUD into the 64-px strip (blank it with the panel background first) when the pad is active.
- [ ] **Step 4: Screenshots** at 426 wide: base, L2 held, R2 held (after Alt+472), L2+R2; and mouse moved (panel back). Look at each. Commit.

### Task 5: Docs and full check

**Files:** `docs/CONTROLS.md`, `README.md`

- [ ] **Step 1:** Replace the controller table with the four layers, d-pad, sticks, Start, map mode, HUD; add the hidden items and the Alt+three-digit debug codes (Alt+472 shows every icon).
- [ ] **Step 2:** Clean build from scratch, `ctest`, a 90 s headless run with sound (no faults). Commit, copy changed files to `F:\Projects\Robin Hood\port`.
