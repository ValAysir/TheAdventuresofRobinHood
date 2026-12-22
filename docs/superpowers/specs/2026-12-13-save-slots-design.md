# Save slots: design

## Intent

Stop losing progress and allow fallback points: five manual save slots, a quick save, an
autosave each season, and launching straight back into the newest save.

## What the original does (found in ISOVGA.EXE)

* Robin's portrait opens the status screen (PAUSE.GFX, rules script 162). Its icons:
  floppy (F1) = rule action 12: save `STATUS.DTA` and quit to DOS; bin (F2) = action 16:
  delete `STATUS.DTA` and quit; ear (F3) = sound toggle. Any other key closes the screen.
* `STATUS.DTA` (24,855 bytes) is 0x4000 bytes from the far pointer `DS:2162` followed by
  `DS:0000..2116` (routine 0080:3E3B). It is read only at startup (0080:3E6C, from the
  init at 3BF9), after the title and credits; play then resumes where it was saved.
* The season's cubes are loaded by opening `CUBES0.GFX` .. `CUBES3.GFX`.

## Approaches

1. **Chosen: the game's own save data.** Saving copies the same two memory blocks the game
   writes, at a safe point of the main loop, so it is instant and doesn't quit. Loading
   restarts the game with that file served as `STATUS.DTA`, so the game's own startup
   restores everything (season graphics, music, view), behind a "Loading…" screen that
   fast-forwards and skips the title. Files stay in the original format.
2. Whole-machine snapshots (all memory, CPU, sound chip, host state). Loads without a
   restart, but the recompiled code's native call stack can't be captured, every piece of
   host state must be serialised, and saves break whenever the port changes. Rejected.

## Behaviour

* **Status screen:** the floppy (F1, a click on it, or A on it) opens the save window instead
  of saving and quitting. The bin (F2 / click / A) asks "Start a new game?" and restarts
  without a save instead of quitting. The ear is unchanged. On the pad, left/right moves a
  highlight over floppy, bin and ear, A uses it, B closes the status screen.
* **Save window:** rows *Quicksave*, *Autosave*, *Slot 1* .. *Slot 5*. Each shows a small
  picture of the view, the season and the date and time saved; empty slots say "Empty".
  Two tabs, **Save** and **Load** (LB/RB, Tab or click). Quicksave and Autosave can be
  loaded but not saved into. Saving over a used slot asks "Overwrite?". Up/down (d-pad,
  stick, arrows, wheel) selects, A / Enter / click confirms, B / Esc closes. Game input is
  held while the window is open.
* **Quick save:** F5 or Back on the pad, any time in play; a brief "Saved" note shows.
  **Quick load:** F9.
* **Autosave:** when the season changes (a `CUBESn.GFX` open with a new n, ignoring the
  first after a start or load), overwrite *Autosave* at the next safe point.
* **Launch:** resume the newest save of all seven (by time saved); none → new game as now.
  `--new-game` starts fresh regardless.
* **Files** in the port's save folder: `quick.sav`, `auto.sav`, `slot1.sav` .. `slot5.sav`,
  each exactly the `STATUS.DTA` format, plus `<name>.meta` (time, season, 80×50 picture
  with its palette). A `STATUS.DTA` left by older versions becomes Slot 1 if that is empty.

## Non-goals

* No save during speech or cutscenes is prevented; the game's own save had no such limit.
* No cloud sync, no save names typed by the player.

## Left to the builder

* The safe point (the main loop's back branch at 0080:6840 via `Cpu::poll`), restart
  mechanics, fast-forward and title skipping, the window's look (built-in 8×8 font), how
  the status screen is detected.
