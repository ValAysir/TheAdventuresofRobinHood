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
* It holds while he stands afterwards, so he stops facing the way he walked.
* It ends when he moves any other way (along one axis, as when sliding along a wall), when the game
  changes his facing while he isn't walking straight, on a snap, when the view returns, and when he gets on or
  off a mount.
* The rule is general, but only a character whose pack has such pictures is affected.

## Fallback

A picture is looked up in the heading's folder first. If the current frame has none there, the ordinary picture
is used, so an action that isn't drawn for that heading (bow, sword) shows in the game's own facing. A
change plays from the heading's folder only if both its frames are there; otherwise the change is taken
from the ordinary folders. A pack without these folders draws exactly as before.

A change of heading needs no in-betweens in this version. The centring shift is that of the front standing frame,
mirrored for left; up and down are never mirrored.

## Loading

The same on-demand rules and limit. These pictures belong to the character whose front frames they are named after.
