# Pictures for walking straight across, up and down

Asked for by the user on 2026-12-22. The game has four facings, all diagonal on screen. Eight-way walking
moves Robin straight left, right, up and down with a diagonal picture, so he looks sideways-on to his path and his
feet slip. Art packs can now hold pictures for those headings.

## Files

`characters/side/`, `characters/up/` and `characters/down/`, laid out like `characters/`: `NNN.png`,
`AAA-BBB/1.png ..`, `AAA-AAA/1.png ..`. `side` faces right on screen; left is its mirror image. Numbers
are the **front** frame numbers (Robin 000-029) whichever facing the game is using: 041 looks up 001. Every
file is optional.

## Which heading

* Taken from the game's own movement in an update: x and y both change, by the same amount.
  `x+ y-` is right, `x- y+` left, `x+ y+` down, `x- y-` up.
  Checked in the running game, both walk speeds: while the stick or keys ask for a straight way, a free
  step is always equal on both axes (1 to 3 units, never 0). Two things are not:
  * **The end of a walk.** Once the stick is let go his steps are no longer split, but the game takes one
    more, sometimes two, along one axis. These keep the heading. As they look the same as a turn to a
    diagonal, the snapshot says what the stick asked for at his last step.
  * **A wall.** One axis is blocked, so he slides. Just before a wall a step of 2 is blocked but the next,
    of 1, isn't: a single equal step in a slide doesn't bring the heading back, a second one does.
  An update without a move, or unequal steps the same way on both axes, keep the heading too.
* It holds while he stands afterwards, so he stops facing the way he walked.
* A rider is carried, not walking, so it has no heading.
* It ends when he moves any other way (along one axis, as when sliding along a wall), when the game
  changes his facing while he isn't walking straight (but see below), on a snap, when the view returns, and when he gets on or
  off a mount.
* Setting off from standing in a way that needs another facing, the game turns him first and moves him an
  update later. If the stick asks for a straight way at that moment and he now faces one of its two axes, in
  his standing frame, the turn already shows that heading. Any other turn ends the heading.
* The rule is general, but only a character whose pack has such pictures is affected.

## Even steps

The game moves him by whole units, so straight steps alternate between a shorter and a longer one (1 and 2 units on
each axis at ground speed). The fraction the port still owes him is in the snapshot, and with smooth motion he is drawn
that much further on, so every full straight step covers the same distance. This is for drawing only, with any art.

* He is drawn less than one unit on each axis from where he would be otherwise. Depth order and hiding ignore it.
* An axis the game didn't move keeps the fraction it had, so nothing creeps along a wall.
* Letting go, he keeps it through his last steps and while he stands. The next walk's first step takes it up, so
  that one, and the first after a turn, can be shorter or longer. A walk of the game's own or getting on a mount
  eases it out over one update; a jump drops it.
* The classic drawing doesn't glide, so it is as before.

## Fallback

"There" means that the pack has the file, loaded or not. While it loads, the nearest frame from the
heading's folder shows, then the ordinary picture. One that can't be used shows the ordinary picture.

A picture is looked up in the heading's folder first. If the current frame has none there, the ordinary picture
is used, so an action that isn't drawn for that heading (bow, sword) shows in the game's own facing. A
change plays from the heading's folder only if both its frames are there; otherwise the change is taken
from the ordinary folders. A pack without these folders draws exactly as before.

A change of heading needs no in-betweens in this version. The centring shift is that of the front standing frame,
mirrored for left; up and down are never mirrored.

## Loading

The same on-demand rules and limit. These pictures belong to the character whose front frames they are named after.
