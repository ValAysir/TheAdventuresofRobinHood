# Controls

## How the original takes input (ISOVGA 0080:28EE, 285C, 3F61)

The mouse callback stores a left-button press at `DS:219B/219D` and sets `DS:219A = 1`
(release: `2`). Once per game update (~4.5 Hz), `28EE` consumes it:

* **icon hit** (16×16 boxes at `276A[i]`, `2792[i]`, count `[2768]`): `285C` raises
  *icon pressed* (event 1, `[6707]`) and, on release, *icon released* (event 2). Icons whose
  flag in `27BA` is set don't fire at once: they **arm** (`[27CE] = 1`, targeting pointer)
  and the next click on a character raises event 3. Pressing an icon again cancels.
* **character hit** (sprite boxes at `59C3/59EB`, never Robin `[0004]`): the character goes
  to `[21A0]` (the scripts' "player" reference) and event 4 is raised (3 when armed).
* **ground**: the clicked cell goes to `[21A1]`, event 5.

Keys go through the same path: the 20-letter keymap in the rules file sends icon *n*.
Icon state lives at `1AE9[i]`: 0 hidden, 1 recovering (a grey shape; `1AFD[i]` counts down to ready), 2 ready,
3 pressed. The panel (`2817`) shows sprite `20 * state + i` of IDEOGRAM. An armed icon is the pressed one flagged in
`27BA`, while `27CE` is 1.

| Icon | Picture | Key | Kind |
|------|---------|-----|------|
| 0 | bow | Enter | action |
| 1 | sword | | use on someone |
| 2 | eye | Space | action |
| 3 | heart | H (the port's) | action |
| 4 | lips | | use on someone |
| 5 | open hand | | use on someone |
| 6 | fist | | use on someone |
| 7–12 | hood, lightning, ring, horn, mushroom, feather (items, when carried) | | 8, 9, 11 use on someone |
| 13 | crystal ball | B | action |
| 14–17 | walk up-left / up-right / down-left / down-right (hold) | A S Z X | hold |
| 18 | Robin's portrait | P | action |

## Controller scheme (`src/controller.cpp`, `src/padmap.cpp`)

Everything is sent as the clicks above, so the game behaves exactly as with a mouse.

| Held | Y | X | B | A |
|------|---|---|---|---|
| nothing | 0 bow (held) | 1 sword | 3 run (heart) | 4 talk (lips) |
| L2 | 8 lightning | 6 take (fist) | 13 crystal ball | 5 give (open hand) |
| R2 | 12 feather | 10 horn | 9 ring | 7 hood |
| L2 + R2 | | | | 11 mushroom |

* A button whose icon is hidden (`1AE9[i] < 2`: Robin hasn't got it) does nothing.
* Icons flagged in `27BA` (used on someone) take one press: the icon is pressed, and once the
  game has armed it (`27CE`) the selected character is clicked. With nobody in the game's
  view nothing happens; if the target leaves the view before the game arms the icon, the icon
  is pressed again to disarm it. The click is on the character, not on a place (`Machine::queueTarget`): the game reads
  clicks once an update, after it has moved the view and everybody in it, and finds the first character in its list whose
  box (17 x 17) is there (`29B2`). The port gives it a click on nothing, and as it is read tells the rules what a hit
  would (`21A0`, event 3 or 4), if he is in the view then. If he isn't, nobody is clicked and the icon goes on waiting.
* **An icon that waits** (after a miss, or armed with the mouse): its own button uses it on whoever is marked now. With nobody
  marked it is put away, and any other icon's button, B's heart too, puts it away as well, as clicking another icon does in the
  game; the other icon takes a second press. An arrow doesn't: the push, key or click that puts the icon away also sends him
  off (`Machine::pressIcon`; the game used it up).
* With no icons shown at all (speech, "click to continue"), A clicks the middle of the screen.
* **D-pad:** the nearest character within 45° of that direction from Robin (sprite centres on
  screen); the same direction again moves to the next one that way, nearest first, wrapping.
* **Right stick:** a push past halfway also picks a target that way, like the d-pad (any
  direction; within 45° of the last pick it cycles). It looks around too. The view shifts up to 64×32 pixels (about two cells) toward
  the stick and eases back (`Widescreen::setLook`, widescreen only).
* **Crystal-ball map** (`DS:6708 = 1`): the left stick moves the game's pointer (starting in
  the middle), A clicks, B sends Escape (the game leaves the map on any key).
* **Start:** Robin's portrait (icon 18), the status screen.
* There is no free pointer with the pad: the game's pointer is parked over the hidden panel.

### HUD (`src/hud.cpp`)

This is the look without an art pack, or with one that lacks the `pad` group; see "Panel" below for the other.

While the pad is in use the original icon panel is left out (in widescreen the world fills
the whole width) and a diamond of the current layer's icons is drawn bottom-left, each with
its button (Y yellow, X blue, B red, A green) and an L2 / R2 badge for the other layers.
Icons come from the game's own sprites (`[2172]`, `40 + i`, pressed `60 + i`). Beside it:
Robin's portrait, the energy bar turned horizontal (read from the original bar: x 29–31,
rows 28–127, colour 23 empty) and the money corner of the panel. In 4:3 the same HUD is
drawn compactly in the 64-pixel strip. In widescreen the portrait, bar and money sit at the
bottom right instead. Moving the mouse brings back the original panel.

### Panel (`src/panelstate.cpp`, `src/uipanel.cpp`)

With the pack's `panel` and `pad` groups the strip and the pad's view are drawn in high resolution from the
game's memory, not its pixels. Click areas and the view stay where they are; the world shows round the strip (in 4:3,
where the world is the game's own picture, the foliage of the game's frame).

* **Icons** as above, each on its click area (`276A`, `2792`), with green corners round an armed one. On the pad a
  recovering one is grey (the old view leaves it out), a pressed one has a red roundel.
* **Bar:** how much of a hero Robin is, not his energy. `[57F8]` points to what it measures (character #1's attribute
  20, set by action 89) and `57FA` is the level drawn, 0 to 25, a step per update towards it (`57FF`). Blue (colour 150)
  when it last rose, red (40) when it last fell; the game keeps that only as the colour, so `PanelWatch` watches it move.
* **Coins:** Robin's attribute 13 divided by 10, written at (25, 188) by action 82: when the rules say so, and every
  few seconds. `PanelWatch` takes the new number when what is written there changes.
* **Portrait:** his health, attribute 14 (`DS:103F`, 0 to 255, the heart bar of the status screen), if the pack has the
  faces: weak below 50, where the heart no longer makes him run; injured below 150; else healthy. So two uses of the
  heart from full health leave him healthy, a third soon after them doesn't, nor do four or more blows. He looks worse
  at once and better 6 points above the limit, or at once by a leap of more than 6. The game gives him 2 every fifth tick
  of its timekeeper, about 20 s, so 40 take some 6 minutes; food, drink and rest give 20 and more at once.

`tests/panel_test.cpp` plays the real game and compares all of this with the game's own panel in every frame.

### Pointer (`src/gamepointer.cpp`, `src/mousehand.cpp`)

The game draws its own hand (`5410`) and takes it away (`53CC`) round everything else it draws: `52C0` it is there,
`52C2` its shape (IDEOGRAM 80, or the green 81 to pick a target or a place on the map: there are no others),
`53C8/53CA` its place, `52C8` the 16x16 pixels beneath. `PointerLifter` uses those to take it off a copy of the screen,
so it is apart from the speech and the rest (`OnTop` in `src/widescreen.h`); it is drawn last of all. A click counts for the pixel
(5, 1) from the sprite's top left (`3F8A`), and the sprite stays within 0..304 x 0..184 (`3F39`).

* **The mouse** is translated so that this pixel is the one under it (`mouseSpot`). Between the panel and the game's
  view, and beyond the view, the game has nothing: a click there counts for the nearest pixel it has. The place is sent again
  until the game has it (`52C4/52C6`, where it wants its pointer): a new game hears nothing before it has asked for the mouse.
* **With the pack's `pointer` group** the hand is drawn at the mouse itself, all over the picture, to the canvas pixel and in the
  same frame; the game's own comes a frame later. Its shape, and whether it shows, are the game's. If the game doesn't take the mouse's
  place, or the pad moves the pointer (the map), our hand is where the game's is.
* **The system's arrow** (`choosePointer`) shows when no hand does, never beside one: while loading, when the window hasn't the
  keyboard, with the mouse beside the picture, and wherever the game shows no hand. Without the `pointer` group also
  over the save window and the new-game question, and where the game's hand can't go (the gap, the margins); its
  hand is left out of the picture then. A pointer the game takes away for up to three frames doesn't count as gone. With the pad in use there is neither, until the mouse moves.

### Hidden items and debug codes

The right-hand icon column holds seven items, each shown once Robin has it: hood (7),
lightning (8), ring (9), horn (10), mushroom (11), feather (12) and crystal ball (13).

The game also has debug codes, typed like Alt codes: hold Alt, type three digits, release
Alt (0080:3FD7 collects the digits, event 6, condition 48 matches them). Alt+472 shows every
icon. About 15 others in the rules move Robin or characters and set flags (search the rules
for `c48(`).

### Eight-direction walking

Directions follow the screen, in eight 45° sectors. The original can only walk along the two
map axes, which show as the screen's isometric diagonals:

| Stick / arrows | Arrow icon held | Extra axis |
|----------------|-----------------|------------|
| ↗ ↖ ↙ ↘ | 15 (−y), 14 (−x), 16 (+y), 17 (+x) | none: the original walk |
| → | 17 (+x) or 15 (−y), whichever Robin faces | the other |
| ← | 14 (−x) or 16 (+y) | the other |
| ↑ | 14 (−x) or 15 (−y) | the other |
| ↓ | 17 (+x) or 16 (+y) | the other |

For straight directions the held arrow keeps the original walk program running (animation,
footsteps, camera), and `Machine::extraStep` (hooked at `0080:6331`, the step routine, which
the walk sub-steps jump into) splits each of Robin's steps into two single-axis steps through
that same routine. The perpendicular step goes first with his facing swapped temporarily,
then the cached current cell (`5923/594B`) is refreshed so the original step's edge checks
start from the right cell. Walls, cell edges and terrain therefore block exactly as in the
original, and a blocked axis simply doesn't move, so Robin slides along walls.

Speed: by default each axis gets 1/√2 of the step, so walking straight covers the same ground
as walking along an axis (measured: 26–28 units per 3 s in every direction).
`--walk-speed screen` gives equal on-screen speed instead. There are only four facing
animations, so walking straight shows the facing of the held axis; the port keeps the one
Robin already had, so he doesn't turn. An art pack can have pictures for walking straight
(`docs/ART-PACKS.md`); `Glide` works out the heading. Only Robin is affected: NPCs, scripted walks and the
original A/S/Z/X keys are unchanged.

A step is split, and the facing set (below), only while Robin walks by an arrow: his state `DS:0FD1+32*3`
is 28 (`Machine::playerWalks`). Only the event rules of icons 14-17 give it to him, whatever he wears or
carries and however he walks (motion program 87, or 88 when he runs), and a state below 28 keeps those rules
from running (condition 37): scenes, talk, fights, being carried off. Clicking the ground (29) or following
(30) walks him by himself. So a direction held during a scene does nothing. The arrow is pressed once, when
the direction is first held, so once the icons work again let go and push again (or push another way). Such a
direction used to bend his path, which could break the opening scene.

### Turning quickly

The game reads one click per update (~4.5 per second), so releasing one arrow and pressing
the next cost two updates and showed Robin stopping in his standing frame between them. Now:

* switching arrows sends only the press; the game un-presses the old icon itself (`28B6`);
* while he's walking by the arrows, his facing (`DS:00D1`) is set at once. His walk program reads it on
  every step, so the next step already goes the new way.

Measured: from the input to the first step in the new direction went from 33 frames (~0.55 s,
with a stop) to 4–6 frames (the next game update).

### Running

The heart (event rule for icon 3) sets character #1's attribute 15 (`DS:1000`) to Robin's health / 50 + 1, so 1 to 6, takes
40 off his health (`DS:103F`) and lets the icon recover for 80 counts, about 35 s. It doesn't toggle. Character #1's script
takes 1 off about every 4 s, so he can run for some 20 s in full health; below 50 not at all. The walk by the arrows
(script 26) picks its motion only as it begins: 88, 4 units a step, if more than 1 is left, or else 87, 2 units a step. A
run under way goes on until 0 is left, and then only until something wakes his script.

`Machine::keepPace` looks after every turn of the scripts. While he walks by an arrow (state 28, begun) and the
other motion is due, it gives it to him by the game's own routine (`0080:645C`, action 24): a run if more than 1 is left, a
walk once it is 0. The next step is the first at the new pace, with the other leg. State, facing, position, health and
time are the game's, and nobody else and no other walk is touched. There are no in-betweens from a walking to a running
picture in the pack; he glides on, and the picture changes with the step.

A release ends the walk only if it is the arrow's, and the game takes any release of the mouse's button for that of the icon
last pressed (`27E4`). With the heart pressed on the way he went on for ever when the stick or the arrow was let go. The
port says whose release it is just before the update that reads it (`Machine::updateWorld`; for the mouse, the icon the
button went down on). Not while an icon waits for its target (`27CE`): the rules then ask `27E4` which one that is, and the
game reads releases for nothing. Nor can the game be told of a release still in its one slot (`219A`, `219F`) when the next
click comes. In both cases the port does what the release would have done (`Machine::stopWalk`: icon up, state 38). And
what waits for a key or a click (the status screen, the map, pictures, captions: `7CF5`, `7BA2`, `7BFC`) throws away a
release it finds, or takes a letter's for the key. So the port keeps count of who holds which arrow (pad or arrow keys, letters,
the mouse), and `Machine::settleWalk` sees to it that he walks by one that is held: with two held and one let go he goes the
way of the other (of the last one pressed, if there are more), and when nobody holds any, and no click or key is on its way,
his walk ends. A click on the ground, the panel or another icon doesn't stop him while a direction is held; its release used
to count for the arrow. A letter
let go while an icon waits left its own arrow in `27E4`: the target was lost and he walked off; that is put right too. So the heart
can also be clicked while a key or the pad walks him. Who holds an arrow icon with the mouse
has the pad's button, or H: the port gives the heart that key in the game's keymap (`27CF`), where it had none.

`tests/pace_test.cpp` walks him in all eight directions with the pad, the arrow keys, the letters and the mouse, and plays
arrows, icons and targets at random: when all is let go he stops, and the icon that waits stays the one that was pressed.

The HUD and the target bracket are drawn on the presented frame only. They appear once the
pad is used and hide when the mouse moves. Keyboard and mouse work as in the original.

Test scripts can drive the pad: `--script "7310:stick 0.9 0.9;7700:stick 0 0;8270:pad a 1;8276:pad a 0;8330:state"`
(`pad lt|rt|a|b|x|y|start|up|down|left|right 0/1`, `stick X Y`, `rstick X Y`, `keys X Y` for
the arrow keys, `keydown`/`keyup`/`key` with a PC scancode in hex, `state` prints Robin's
position, the armed flag, icon states, map mode, the target and the characters in view).

## Art packs

F8 switches between the pack's art and the original while playing (`docs/ART-PACKS.md`). It does
nothing without a pack. The world's art shows only on the widescreen live view, the interface's
(`ui/`) at 4:3 and on the status screen too. The interface is a list of items in canvas pixels
(`src/uilist.h`), painted over the finished canvas (`src/uidraw.h`), a group at a time
(`src/uiart.h`): the panel or the pad's view, the target's bracket, calendar, notices and speech
(docs/RECOMP.md), or the status screen. What else the game drew itself is then put back over them
(its speech bubble too, if the speech group is off), then come the save window and the new-game
question, and the pointer last of all. `src/uilayer.h` fits that together with the 8-bit drawing of
the parts that are off.

## Saving (`src/saves.cpp`, `src/savemenu.cpp`, `src/original.cpp`)

The original has one save. Robin's portrait opens the status screen (PAUSE.GFX, rules
script 162): the floppy (F1) is rule action 12, which writes `STATUS.DTA` and quits to DOS;
the bin (F2), action 16, deletes it and quits; the ear (F3) toggles sound. `STATUS.DTA`
(24,855 bytes) is 0x4000 bytes from the far pointer `DS:2162` (the map) followed by
`DS:0000..2116` (0080:3E3B); the game reads it only at startup (0080:3E6C), after the
title and credits.

The port keeps seven saves in that format: `quick.sav`, `auto.sav`, `slot1.sav` .. `slot5.sav`, each
with a `.meta` file (time, season, an 80×50 thumbnail and its palette) and a `.view` file: a picture
of the view, 320×200 in full colour. Builds before the parchment windows know nothing of `.view` and
leave it as it is, so it holds the checksum of the `.sav` it was taken for, and one of its pixels:
if either is wrong, or there is no such file, the window shows the small thumbnail. All three are
written beside the old one and renamed.

* **The picture** is the view as last seen in play, drawn once more on the scene canvas without
  panel, speech and pointer after a save is made, made small there and read back (`takePicture`).
  Reading makes the program wait for the graphics chip, so this is never done in play for a save
  that may not come. The save itself (`.sav`, then `.meta`) is on the disk by then and doesn't
  depend on it: a picture that can't be drawn or written is left out, and if there is no room for a
  save, the pictures of all slots go and it is tried once more. In a new season the pack's art is
  still being loaded when the game saves by itself; that picture is taken as soon as it is there, at
  most 3 seconds later. Where there is no scene (4:3, `--classic-graphics`) it is made of the 8-bit
  frame the thumbnail comes from. `RH_WATCH_SAVE=1` in the environment prints what each save takes.

* **Saving** copies the two blocks from memory at the main loop's safe point
  (`Machine::setSafePoint`, between 0080:6883 and the next 0080:6842), so it is instant and
  never half way through a rule.
* **Getting there** (`src/pendingsaves.h`): the status screen is a rule that waits for a key, so the
  safe point only comes after it. When a save is chosen there, the port presses Escape, as pad B
  does, and again every half second should the game miss it: the save is written as the screen
  closes and the note shows in play. What the player presses until then is ignored, but for F9 and
  closing the window. Quitting, a new game and loading wait for any save still asked for, a quick
  save or autosave too, with the game in turbo and Escape pressed if it waits somewhere; after
  2 seconds they go ahead, and `robinhood.log` says what was not saved. A picture still waiting for art (above) is taken then as
  it is.
* **Loading** restarts the machine with the chosen file served as `STATUS.DTA`
  (`MachineOptions::statusFile`), runs it in turbo (a virtual clock, no sound) and clicks
  through the title until the live view appears: about a quarter of a second.
  If he was saved while walking, the arrow is let go (`ControllerScheme::releaseWalk`): nobody holds it now.
* **Launch** resumes the newest save; `--new-game` doesn't. An old `STATUS.DTA` in the
  save folder becomes Slot 1.
* **Status screen:** recognised by comparing the floppy area with PAUSE.GFX. F1 / click / pad A on
  the floppy opens the save window; the bin asks "Start a new game?" (Yes: A, Enter or a click on
  Yes; No: B, Escape, a click on No or the right button; a click elsewhere does nothing, in the
  8-bit box too, where the words are the buttons); the ear is passed on. On the pad, left/right
  moves a highlight and B closes the screen (Escape).
* **Its bars** (`src/uistatus.h`): the rule of icon 18 loads PAUSE.GFX (action 83) and then draws
  each bar once with action 87 (`0080:7E4D`, `57A3`): an attribute (`DS:0FD1` + 32 x character +
  attribute) as part of 70 columns, 4 rows of colour 2, at least one column. Heart: Robin's 14 of
  255; strength 21 of 40; money 13 of 200, which can run on beyond the frame; cowardly to brave 20,
  pessimistic to optimistic 16, and villain to hero character #1's 20, of 255, from column 159 to
  the right or from 158 to the left. The parchment reads them off the game's screen, since later
  changes to the attributes aren't drawn. It shows only while `DS:2209` is 1 (a picture is up) and
  every pixel but the pointer and the fillings is PAUSE.GFX's: with anything else on it the game's
  own screen shows. The ear (action 97) switches the sound and leaves the screen; nothing on it
  changes.
* **Quick save** F5 or pad Back, **quick load** F9; ignored while loading or while the
  window, the prompt or the status screen is up.
* **Autosave** when the season changes: the machine counts opens of `CUBES0..3.GFX` with a
  new number (the first after a start doesn't count).

* **The windows** (`src/uiwindows.h` on parchment, `src/savemenu.cpp` in 8 bits) share their
  behaviour (`SaveMenu`); only the places differ, so a click is first turned into what it is on
  (`MenuSpot`). On parchment "Save here", "Close" and the answers of "Overwrite Slot 1?" are buttons
  too. The row under the hand is tinted if a click there would do something; the keys and the pad
  still act on the one in the frame. While a window or question is open, F5, F8 and F9 do nothing.
* **"Overwrite Slot 1?"** is answered like "Start a new game?": Yes, A or Enter overwrites; No, B, Escape or the right
  button cancels, and the window stays. A click anywhere else, on any row, on a tab or beside the window, does nothing. The
  answers lie over the rows, so once a click has brought up the question or answered it, the further ones of a double click
  don't count for half a second.

Script commands for tests: `press X Y` and `rpress X Y` click there in the window, for the port's
own windows, and `press2 X Y` is the second click of a double click; `mouse X Y` moves the mouse there in the window (`click` and `move` put the game's
pointer somewhere instead); `hkey F5` presses a key the port handles; `state` also prints `status=`,
`menu=` and `prompt=`. `shot FILE` saves the classic picture, `shotscene FILE` the scene canvas
(of the widescreen live view; with the pack's interface on also at 4:3, on the status screen and
on the map), `quit` closes the window, `devicereset` acts as if the graphics device had lost its
textures, `realkey Right 1` (0 to let go) sends a key as the system does, and
`targetsreset` as if it had lost only the canvas, which Direct3D 9 does whenever the window changes
size. `frames` lists every change from one character frame to another so far, as `AAA-BBB`, how
often it happened, and `Robin` if it was his, then `side`, `up` or `down` if he walked straight: the
folders worth painting in-betweens for (`docs/ART-PACKS.md`). `AAA-AAA` is a step on foot without a
change of frame. It counts everybody on the map, most frequent first, on the widescreen live view
only and not with `--no-smooth-motion`; the lines go to `robinhood.log` too.

## Calendar (`src/calendar.cpp`)

The game has a timekeeper: character #1 runs a script (rules 180–200) whose attribute 13
(`DS:0FFE`) is the season (0 Spring, 1 Summer, 2 Autumn, 3 Winter) and attribute 14
(`DS:0FFF`) counts down one per tick (condition 41, about every 4 s of play). When it
reaches 1 the season advances (message 80 → rules 189–192: the season picture, action 69
loading the cubes, and a new count: Spring 95, Summer 70, Autumn 95, Winter 60). A new
game starts in Spring at 135. Note action 69's cube numbers are not in season order:
Spring CUBES0, Summer CUBES2, Autumn CUBES3, Winter CUBES1.

The port treats a tick as a day: day = season length − count + 1 (clamped to 1..length;
the first Spring of year 1 is 135 long). Years are counted by the port (Winter → Spring)
and stored with each save (meta version 2, which also stores the timekeeper's season;
version 1 metas stored the CUBES digit and are converted). The panel shows only on the
live view, not on the map, the status screen, pictures, menus or while loading.

The calendar (and the "Saved" note) is drawn under the game's own overlays: `Widescreen`
records every pixel the game drew over the view or its frame (`onTop()`: speech bubbles, and
apart from them the pointer), and `drawNotes` puts them back inside the box.

Speech text: the font (4×8 glyphs, 32 bytes each, far pointer `DS:2196`) shades letters in
colours 53..61, lightest at the bottom. By default the port turns the printable characters'
shades into the darkest (61) every frame; `--gradient-text` keeps the original.

Test scaffolding: the `poke <DS offset in hex> <byte>` and `fontdump` script commands.
