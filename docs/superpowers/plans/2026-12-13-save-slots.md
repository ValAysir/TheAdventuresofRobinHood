# Save slots Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Five save slots plus quicksave (F5 / Back, F9 to load) and a per-season autosave, a save window opened from the status screen's floppy, and launching into the newest save.

**Architecture:** Saves are the game's own `STATUS.DTA` block, copied from memory at the main loop's safe point (`Machine::run`'s loop, between `f_6883` and the next `f_6842`). Loading restarts the `Machine` with the slot served as `STATUS.DTA`, fast-forwarding and skipping the title until the live view appears. Slot files, the save window and the status-screen handling are port code around the machine.

**Tech Stack:** C++17, SDL2, CMake/CTest.

**Spec:** `docs/superpowers/specs/2026-12-13-save-slots-design.md`

## Global Constraints

- Save data = 0x4000 bytes from far pointer `DS:2162`, then `DS:0000..2116` (24,855 bytes), exactly `STATUS.DTA`.
- Files in the save folder: `quick.sav`, `auto.sav`, `slot1.sav` .. `slot5.sav`, each with `<name>.meta`.
- Rows in order: Quicksave, Autosave, Slot 1 .. Slot 5. Quicksave and Autosave are load-only in the window.
- Keys: F5 quick save, F9 quick load; pad Back quick save. Status screen: F1 floppy, F2 bin, F3 ear (unchanged).
- Launch resumes the newest of the seven saves; `--new-game` starts fresh.
- An old `STATUS.DTA` in the save folder becomes Slot 1 if Slot 1 is empty (then is removed).
- Game data and `src/generated` are never committed.

## Review Focus

- A save file that is truncated or the wrong size (copied by hand, disk full): it must be listed as damaged/empty and never loaded. Test in Task 1.
- Quick load (F9) with no quicksave yet: nothing happens, no restart. Test in Task 2.
- F5 pressed while the save window or the status screen is up, or during loading: ignored (no half-state saves, no double restarts). Test in Task 2/4.
- The meta file missing but the `.sav` present: the slot still loads, shown with the file's time and no picture. Test in Task 1.
- Closing the window (B/Esc) after an "Overwrite?" prompt: nothing is written. Test in Task 3.

---

### Task 1: Slot files

**Files:**
- Create: `src/saves.h`, `src/saves.cpp`, `tests/saves_test.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces:
  - `enum SlotId { QUICK = 0, AUTO = 1, SLOT1 = 2 /* .. SLOT5 = 6 */, SLOT_COUNT = 7 };`
  - `constexpr size_t STATUS_SIZE = 24855;`
  - `struct SlotMeta { bool used = false, damaged = false; int64_t savedAt = 0 /* unix s */; int season = -1; int thumbW = 0, thumbH = 0; std::vector<uint8_t> thumb /* indexed */; std::array<uint8_t,768> pal{}; };`
  - `class SaveStore { public: explicit SaveStore(std::string dir); std::string path(int slot) const; SlotMeta meta(int slot) const; bool write(int slot, const std::vector<uint8_t>& status, const SlotMeta& m); bool read(int slot, std::vector<uint8_t>& status) const; int newest() const /* -1 none */; void migrateLegacy(); static const char* label(int slot); };`
  - `bool seasonFromFile(const std::string& name, int& season)` (true for `CUBES0.GFX`..`CUBES3.GFX`, any case).
- [ ] **Step 1: Tests** in a temp dir: write slot 3 with 24,855 bytes and meta (time 1000, season 2, 4×2 thumb) → `meta(3)` equals it, `read` returns the bytes; `newest()` picks the larger `savedAt`; a 100-byte `slot2.sav` → `meta.damaged`, `read` false, not chosen by `newest()`; `.sav` without `.meta` → `used`, `season == -1`, `savedAt` = file time; `STATUS.DTA` present and slot 1 empty → after `migrateLegacy()` `slot1.sav` exists and `STATUS.DTA` doesn't; `seasonFromFile("cubes2.gfx", s) && s == 2`; `label(QUICK) == "Quicksave"`.
- [ ] **Step 2: Add `saves_test` + `add_test`; run; expect failures. Implement; run; PASS. Commit.**

### Task 2: Save, restart and quick save/load

**Files:**
- Modify: `src/recomp/machine.h/.cpp`, `src/original.h/.cpp`, `src/main.cpp`

**Interfaces:**
- Consumes: `SaveStore`, `STATUS_SIZE`, `seasonFromFile`.
- Produces:
  - `MachineOptions::statusFile` (std::string; empty = no save): an open of `STATUS.DTA` reads this file instead.
  - `std::vector<uint8_t> Machine::statusBlock() const` (the 24,855 bytes).
  - `void Machine::setSafePoint(std::function<void(Machine&)>)`: called from `run`'s loop after `f_6883`.
  - `int Machine::season() const`, `uint32_t Machine::seasonChanges() const` (opens of a CUBES file with a different n after the first).
  - `void Machine::setTurbo(bool)`: timer and frames advance on every poll instead of real time.
  - `OriginalOptions::newGame`; `--new-game` in `main.cpp`.
- [ ] **Step 1: Frontend restart loop:** `runOriginal` builds and runs machines in a loop; `requestLoad(int slot)` / `requestNewGame()` set the next start and `requestQuit()`; the next machine gets `statusFile` = that slot's path (or none). On launch: `migrateLegacy()`, then `newest()` unless `--new-game`.
- [ ] **Step 2: Loading screen:** while loading (`turbo` on, from start until `wide.liveView()` first true), present a dark frame with "Loading…" at most every 1/30 s real time, send a click at (160,100) every 30 game frames, keep input from reaching the game. Turbo off at the live view.
- [ ] **Step 3: Quick save:** F5 or Back (not in the save window, status screen or loading) → at the next safe point `store.write(QUICK, m.statusBlock(), meta)`; meta: now, `m.season()`, 80×50 thumbnail sampled from the composed frame's world area, palette. Show "Saved" for 1.5 s (Task 3's font). F9 → `requestLoad(QUICK)` if `meta(QUICK).used`.
- [ ] **Step 4: Headless checks** (fresh `HOME`): play to 9400, `key 3f` (F5) → `quick.sav` is 24,855 bytes; relaunch → `state` at the first live frame shows the same Robin position, before frame 1500; `key 43` (F9) with no quicksave in a fresh folder → no restart (`state` frames continue). Commit.

### Task 3: Save window

**Files:**
- Create: `src/savemenu.h`, `src/savemenu.cpp`, `src/font8x8.h`, `tests/savemenu_test.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `SlotMeta`, `SlotId`, `SaveStore::label`.
- Produces:
  - `enum class MenuInput { Up, Down, Left, Right, Confirm, Back, TabPrev, TabNext };`
  - `struct MenuResult { enum { None, Save, Load, Close } kind = None; int slot = -1; };`
  - `class SaveMenu { public: void open(bool saveTab); bool isOpen() const; MenuResult input(MenuInput, const std::array<SlotMeta,7>&); MenuResult click(int x, int y, const std::array<SlotMeta,7>&); void draw(uint8_t* frame, int width, const Palette&, const std::array<SlotMeta,7>&) const; };`
  - `void drawText(uint8_t* frame, int width, int x, int y, const char* s, uint8_t colour)` (8×8, public-domain font8x8_basic).
- [ ] **Step 1: Tests:** opened on Save, selection starts on Slot 1 and Up from Slot 1 stops (Quicksave/Autosave skipped on Save); Confirm on an empty slot → `{Save, slot}`; on a used slot → None, then Confirm → `{Save, slot}`; on a used slot → None, then Back → None and still open (prompt cancelled), Back again → `{Close}`; TabNext → Load tab, Up reaches Quicksave; Confirm on an empty or damaged slot in Load → None; on a used one → `{Load, slot}`; `draw` of a used slot paints its thumbnail pixels.
- [ ] **Step 2: Run; FAIL. Implement; PASS. Commit.**

### Task 4: Status screen, window wiring, autosave

**Files:**
- Modify: `src/original.cpp`, `src/controller.cpp` (no face actions while the menu/status screen is up)

**Interfaces:**
- Consumes: everything above.
- [ ] **Step 1: Status screen detection:** load `PAUSE.GFX`; the status screen is up when the game screen matches it in the floppy box (x 118–146, y 4–52) for ≥ 90% of pixels.
- [ ] **Step 2: Intercepts while it is up:** F1 / a click in the floppy box / pad A on the floppy → open the window on Save; F2 / bin box (149–176) / A on the bin → prompt "Start a new game?" (A/Enter yes, B/Esc no) → `requestNewGame()`; F3 / ear (180–202) passes through. Pad left/right moves a highlight box over the three; pad B sends Escape (closes it). These keys never reach the game.
- [ ] **Step 3: Window wiring:** keyboard (arrows, Enter, Esc, Tab), pad (d-pad/stick with repeat, A, B, LB/RB), mouse (click, wheel); `Save` → write at the next safe point (thumbnail from the frame under the status screen kept when it opened: the last live-view frame), then refresh; `Load` → `requestLoad`. No game input while open.
- [ ] **Step 4: Autosave:** when `seasonChanges()` increases and not loading → `write(AUTO, …)` at the next safe point.
- [ ] **Step 5: Headless checks:** status screen (Start), `key 3b` → window open (script `state` shows `menu=save`), `pad a` → `slot1.sav` written, game still on the status screen; `pad b` ×2 → back in play; `key 3c` then `pad a` → new game (intro). F5 with the window open → no `quick.sav`. Screenshot of the window, looked at. Commit.

### Task 5: Docs, full check, review, delivery

- [ ] README and `docs/CONTROLS.md`: saving section (window, F5/F9/Back, autosave, launch, files, `--new-game`).
- [ ] Clean clone build, `ctest`, 90 s run with sound; final review; copy changed files to `F:\Projects\Robin Hood\port`.
