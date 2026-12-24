# Painting an art pack

An art pack is a folder of PNG pictures that the port shows in place of the game's own art.
Every picture is optional: whatever you haven't painted shows the original.

## 1. Make a template

You need your copy of the game, Python 3, and two libraries (`pip install pillow numpy`).
From the `port` folder:

```
python3 tools/rhassets.py hd-template "../the-adventures-of-robin-hood" "../hd"
```

(On Windows, type `python` instead of `python3`.) This writes every piece of the game's art
into the new folder `hd`, enlarged to the right size and with the right name. The folder must
be new or empty, so it never overwrites your painting.

A template is made from the original game's art, and so is anything painted over it. Keep it
for yourself; don't share or publish it.

## 2. Put it where the game looks

Either put the folder, named `hd`, next to the program (`robinhood` or `robinhood.exe`), or
say where it is:

```
robinhood --art-pack "path/to/my pack"
```

The world's art shows in the widescreen view only. The window starts wide enough for it; a window
dragged to the old 4:3 shape keeps the old drawing of the world, but shows the interface's art
(section 8). `--no-widescreen` keeps all of the old drawing. F11 (or Alt+Enter)
fills the screen. While playing, **F8** switches between your art and the original.

The game keeps the pictures it has read, so a changed file may not show until you close the
game and start it again.

## 3. What is in the folder

| Files | Size | What they are |
|-------|------|---------------|
| `tiles/spring/00.png` .. `59.png` | 160 x 192 | the blocks the world is built from |
| `tiles/summer/`, `tiles/autumn/`, `tiles/winter/` | 160 x 192 | the same blocks in the other seasons |
| `characters/000.png` .. `479.png` | 80 x 96 | every animation frame of everybody |
| `characters/AAA-BBB/1.png` .. `12.png` | 80 x 96 | extra pictures between two frames (section 5); not in the template |
| `characters/side/`, `up/`, `down/` | 80 x 96 | the same two for walking straight (section 5); not in the template |
| `icons/00.png` .. `99.png` | 80 x 96 | small pictures; used only where the game shows one in the world |
| `backdrop.png` | 1280 x 1200 | the leafy surround behind the world |
| `ui/` | see section 8 | the interface; not in the template |

Save them as 32-bit PNGs (colour with transparency), at exactly these sizes. The names must
keep their leading zeros. Numbers with nothing in them have no file in the template.

The title and other full-screen pictures and the map always use the original art.

## 4. Painting

**Tiles.** Blocks are drawn from back to front and overlap their neighbours. Where an edge
meets a neighbouring block, keep it **solid (not soft or see-through) and exactly on the
template's outline**, or thin lines of whatever is behind will show between blocks. Free
edges such as leaves or flames can be soft.

**Characters.** Each frame is drawn for two of the four directions; for the other two the
game shows its **mirror image**. So a sword or a badge changes sides when someone turns, and
lettering would read backwards. Keep the figure standing where it stands in the template: the
game lines your frame up by the original one.

**Backdrop.** One picture serves all seasons. The world covers much of it, and it repeats to
both sides, every other copy mirrored.

When the game fades the screen, your art is darkened with it.

## 5. In-between pictures

The original shows a new frame about 4.5 times a second. To make a movement smoother, add
pictures between two frames. For the change from frame 001 to frame 002, make the folder
`characters/001-002` with `1.png`, `2.png` and so on in it:

* Folder names have three digits, a dash and three digits. File names have no leading zeros.
* Use 5 to 8 pictures; 12 is the limit. A 60 Hz screen draws about 13 frames during one change,
  so with more than 8 most pictures show for a single frame and some may be skipped.
* Number them from 1 without a gap: those after a gap aren't used, and the log says so.
* They are spread evenly over the 0.22 seconds until the game's next frame. Five pictures show
  for about 0.04 seconds each: first frame 001, then 1 to 5, then frame 002.
* 001-002 and 002-001 are different changes with a folder each. A walk that goes back and
  forth between two frames needs both; with five pictures in each it has 12 in all.
* Walking **away**, and each **other action**, uses other frame numbers, so each needs its own
  folders. So does **turning** between the front and the back view. The mirrored directions
  use the same pictures, mirrored; a turn to a mirrored direction has no in-betweens.
* Paint frames 001 and 002 as well as the pictures between them. If you paint only one, its
  pose flickers at the start of the change towards it, and the change away from it ends with
  the original art. If you paint neither, every change starts and ends with the original art.
* A short press of a direction moves Robin one step in his standing frame, so he slides. A
  folder with the same number twice, such as `characters/000-000` (from behind: `040-040`), holds
  pictures for that. They play once for each step taken on foot without a change of frame, and end
  back on the same frame. A walk that goes on starts with 000-001 instead.

Any change without a folder goes straight to the new frame, as before. So do characters who
appear or jump to another place, and everyone with `--no-smooth-motion`.

### Walking straight across, up and down

The game's own frames all face a corner of the screen. With the stick or two arrow keys Robin
also walks straight across, up and down, and you can paint him for that:

* `characters/side` faces **right**; for left the game mirrors it. `characters/up` shows his back,
  `characters/down` his front. Neither is ever mirrored.
* Inside, everything is as in `characters`: `side/001.png`, `side/001-002/1.png` and so on.
* Always use the numbers of the **front** view, for Robin 000 to 029. `up/001.png` is right, not
  `up/041.png`.
* Start with frames 000, 001 and 002 and the changes 000-001, 001-002, 002-001, 001-000 and 002-000.
* A frame you leave out, such as the bow, shows as his ordinary picture. A change shows from these
  folders only if both its frames are there too.
* He keeps the picture when he stops, until he turns or walks another way. Sliding along a wall
  he shows his ordinary one, and so does a rider.
* Place the feet as in the front standing frame (000) of the template, for all three.

To see which changes the game really makes, let it write a list after a while of playing
(7200 drawings are about two minutes at 60 a second):

```
robinhood --script "7200:frames"
```

The log (section 9) then has a line for each change, the most frequent first, such as
`[frames] 001-002 57 Robin`: seen 57 times, and it was Robin. After his name comes `side`, `up` or
`down` if he was walking straight, or standing after it; the numbers are still the game's own, so
take 40 from those from behind (`041-042` is `up/001-002`). Lines without a name are everybody
else, in view or not. A line such as `000-000` counts steps without a change of frame.

A character's frames and in-betweens load when they come near the view, and stay. Each picture
takes at least 30 KB of memory, so 2,000 of them take at least 61 MB: Windows may keep a second
copy in ordinary memory besides the one in graphics memory. The game holds up to 256 MB of
character pictures, about 8,700. In a larger pack, new ones take the place of those unused for
longest, first of characters who aren't near. If the characters near need more than fits, the
in-betweens that found no room load when their change is played.

## 6. Frame numbers

To find a frame, make picture sheets of the original art (give it a new folder, as it
overwrites files of the same names):

```
python3 tools/rhassets.py extract "../the-adventures-of-robin-hood" "../art-sheets"
```

* `sprites/MEN.png` holds frames 0 to 239, 16 to a row, counting from 0 at the top left:
  frame = row x 16 + column.
* `sprites/MEN2.png` holds frames 240 to 479: the same sum, plus 240.
* `sprites/IDEOGRAM.png` holds the icons, 10 to a row.
* `cubes/CUBES0.png` to `CUBES3.png` hold the tiles, 10 to a row. CUBES0 is spring,
  CUBES1 **winter**, CUBES2 **summer** and CUBES3 **autumn**.

## 7. Tile numbers

"Ground", "middle" and "top" are the map's three layers. They show where the map puts a tile
when a new game starts; the game can change the map as the story goes on.

* A tile marked **A/B** in the middle or top layer switches between those two pictures all
  the time (flames, water, flags), so paint both.
* Anyone standing in a square with a middle-layer tile is hidden, unless that tile is marked
  **seen**.

| Tile | Used in | Notes |
|------|---------|-------|
| 00 | ground, middle, top |  |
| 01 | ground, middle, top |  |
| 02 | ground, top |  |
| 03 | ground |  |
| 04 | ground, middle, top |  |
| 05 | ground, middle, top |  |
| 06 | ground, middle, top |  |
| 07 | ground, middle, top |  |
| 08 | ground, middle, top |  |
| 09 | ground, middle, top |  |
| 10 | ground, middle, top |  |
| 11 | ground, middle, top |  |
| 12 | ground, middle, top |  |
| 13 | ground, middle |  |
| 14 | ground |  |
| 15 | ground, middle, top |  |
| 16 | ground, middle |  |
| 17 | ground |  |
| 18 | ground, middle |  |
| 19 | ground |  |
| 20 | middle, top |  |
| 21 | middle |  |
| 22 | middle |  |
| 23 | ground |  |
| 24 | ground |  |
| 25 | not at the start |  |
| 26 | not at the start |  |
| 27 | middle, top |  |
| 28 | ground, middle | 28/29 |
| 29 | not at the start | 28/29 |
| 30 | middle |  |
| 31 | middle |  |
| 32 | middle, top |  |
| 33 | top | 33/34 |
| 34 | not at the start | 33/34 |
| 35 | middle, top |  |
| 36 | top |  |
| 37 | middle |  |
| 38 | middle | seen |
| 39 | not at the start | seen |
| 40 | middle |  |
| 41 | middle, top |  |
| 42 | middle |  |
| 43 | top |  |
| 44 | top |  |
| 45 | middle | seen |
| 46 | top | seen |
| 47 | ground |  |
| 48 | middle |  |
| 49 | middle |  |
| 50 | middle | 50/51 |
| 51 | not at the start | 50/51 |
| 52 | not at the start | 52/53 |
| 53 | not at the start | 52/53 |
| 54 | top |  |
| 55 | ground |  |
| 56 | middle |  |
| 57 | middle |  |
| 58 | ground |  |
| 59 | middle |  |

## 8. The interface

The folder `ui` holds a typeface and pictures for the interface, in groups. A group is used only if
**all** its files are there and good; otherwise that part of the interface looks as in the original,
and the log says which file was the first one wrong. Every group but the pointer needs the base
group too. The game draws all of them.

Pictures are 32-bit PNGs at exactly these sizes, in canvas pixels: the whole screen is 1200 high, and
1920 wide in a 16:10 window. A **plate** is stretched to the size needed: its corners stay as drawn,
its edges are stretched along and its middle both ways. The border is how far the corners reach.

| Group | Files | Size | Plate border |
|-------|-------|------|--------------|
| base | `font.ttf` | TrueType | |
| base | `slip.png`: notices, with a 10 pixel margin for the shadow | 240 x 60 | 24 |
| calendar | `season-0.png` .. `season-3.png`: spring, summer, autumn, winter | 44 x 44 | |
| panel | `panel.png`: the whole strip with an empty bar and coin box, clear where the world shows | 320 x 1200 | |
| panel, pad | `icon-00.png` .. `icon-17.png`, the same with `-grey` (recovering) and with `-red` (pressed) | 80 x 96 | |
| panel, pad | `armed.png`: round an icon that waits for a target | 100 x 116 | |
| panel, pad | `bar-blue.png`, `bar-red.png`: the filling, bottom to top | 24 x 600 | |
| panel, pad | `tip-blue.png`, `tip-red.png`: on its end, while it last rose or fell | 28 x 24 | |
| panel, pad | `portrait.png`, `portrait-red.png` | 120 x 120 | |
| panel, pad (optional) | `portrait-hurt.png`, `portrait-weak.png`, the same with `-red`: Robin injured, and too weak to run | 120 x 120 | |
| panel, pad | `purse.png` | 70 x 90 | |
| pad | `disc.png`, `disc-red.png` | 116 x 116 | |
| pad, windows | `button-a.png`, `button-b.png` | 48 x 48 | |
| pad | `button-x.png`, `button-y.png` | 48 x 48 | |
| pad, windows | `tab.png`: under "L2", "R2", "LB" and "RB" | 66 x 48 | |
| pad | `tab-on.png` | 66 x 48 | |
| pad | `coins.png` | 76 x 54 | |
| pad | `bar-pad.png` | 160 x 28 | |
| pad | `bracket.png`, `bracket-armed.png` | 120 x 140 | |
| pointer | `pointer.png`, `pointer-green.png`: fingertip at (24, 4) | 80 x 96 | |
| speech | `scroll.png`: the sheet begins 33 from the left and right, 5 from the top, 20 from the bottom | 400 x 100 | 60 left and right, 24 top and bottom |
| speech | `tail.png`: stretched downwards, its point in the middle of the lower edge at the speaker | 40 x 200 | |
| windows | `window.png`: the save window's and the question's sheet, with a margin of 16 for its shadow | 400 x 400 | 48 |
| windows | `row.png`, `row-on.png`, `row-dim.png`: a save, the chosen one, one that can't be used | 200 x 120 | 20 |
| windows | `frame.png`: round a save's picture, clear in the middle | 100 x 100 | 12 |
| windows | `key.png`, `key-on.png`: tabs and buttons, the open tab or the button under the hand | 160 x 80 | 16 |
| status | `status.png`: the whole screen with empty bars, words and buttons, everything where the original has it; black behind it | 1600 x 1200 | |
| status | `status-bar.png`: the bars' filling | 60 x 40 | 6 |
| status | `status-on.png`: round the button the pad would use | 100 x 100 | 16 |

The four optional portraits show how Robin is (docs/CONTROLS.md, "Panel"). No group needs them. Each face counts only
with both its pictures, the one for pressed too; without it the next better one shows, weak - hurt - ordinary. The log
has a line for a bad picture and none for a missing one.

Speech is written in letters of size 56. In Grenze their capitals are 34 pixels tall, about four fifths of the
original's 42. A text gets up to three lines, and smaller letters only if it doesn't fit in those; with Grenze every
text does. The captions of the game's pictures (the druid, the gallows, the ends) are on the same scroll, over the
picture, along its top or, where a face would be covered, its bottom. The druid's is left of his head, on up to four
lines (in a 4:3 window some have slightly smaller letters, 49 at least), with `tail.png` leaning to him. The pictures
themselves, and the lettering painted into the title and the credits, stay the original's.

The typeface may be any TrueType font (not OpenType with PostScript outlines); keep its licence beside
it, as `font-licence.txt`. Its lining figures (feature `lnum`) are used if it has them. The game checks
the file for damage, but use only fonts from a source you trust.

## 9. When something is wrong

The game never stops because of a pack.

A file is read, and a bad one logged, only when its piece first comes into view, so an empty
log doesn't prove that the whole pack is good. A character's frames and in-betweens are all read
soon after they come near the view.

With `--classic-graphics`, `--no-widescreen` or no graphics acceleration the pack isn't opened
at all.

* A file that is missing shows the original. In `ui/`, its whole group does.
* A file of the wrong size, or one that can't be read, shows the original, and the log gets
  one line, for example `Art pack: characters/010.png: 81x96 instead of 80x96, using the
  original`. In place of a bad in-between, the nearer of its two frames shows.
* If the folder holds nothing with a name from the table in section 3, the log says
  `nothing usable`. Check that `tiles`, `characters` and the rest are directly inside it, not
  one folder further down.
* Capitals don't matter in names. On Linux (and the Steam Deck), two files that differ only
  in capital letters clash: one is used and the other ignored.

The log is `robinhood.log`, next to the program (or in the save folder, if the program's own
folder can't be written to).
