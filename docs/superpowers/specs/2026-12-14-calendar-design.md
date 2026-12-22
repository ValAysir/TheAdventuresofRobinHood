# Calendar display: design

## Intent

Give the player a rough in-game date, so events (a hanging, a meeting) can be remembered as
"Year 1, Autumn, day 30" and compared between playthroughs. Not a real clock.

## What the game has (found in ERULES.PRG, script of character #1)

* Character #1 is the timekeeper. Attribute 13 (`DS:0FFE`) is the season: 0 Spring,
  1 Summer, 2 Autumn, 3 Winter. Attribute 14 (`DS:0FFF`) counts down one per tick
  (condition 41, about every 4 s of play); at 1 the season advances (rules 189–192,
  action 69 loads the season's cubes) and the count restarts at Spring 95, Summer 70,
  Autumn 95, Winter 60. A new game starts in Spring at 135.
* Action 69's cube files are not in season order: Spring CUBES0, Summer CUBES2, Autumn
  CUBES3, Winter CUBES1. (The save slots assumed CUBES order: a bug, fixed here.)
* The game keeps no year.

## Approaches

1. **Chosen:** read the timekeeper. Day = season length − count + 1 (first Spring of
   year 1: 135). The port counts years itself (Winter → Spring adds one) and keeps the year
   with each save. Always agrees with the game, survives saving and loading.
2. A port-side timer from real play time: drifts from the game's own seasons. Rejected.

## Behaviour

* A small panel at the top right of the play screen: `Year 1  Spring  Day 14`, in the
  save window's style. Only on the live view (not the map, status screen, pictures,
  menus, loading). `--no-calendar` hides it. The "Saved" note moves below it.
* Year: 1 for a new game; from the save's meta when loading; saves made before this
  change load as Year 1. Winter → Spring while playing adds one.
* Save slots record the year and the season from the timekeeper (meta version 2); the
  window shows `Year 1 Spring Day 14` on the first line and the date and time on the
  second. Old metas' season (a CUBES digit) is converted on reading.

## Non-goals

Day/night, real dates, changing how fast time passes.
