# In-between frames and a widescreen starting window: design

Asked for by the user on 2026-12-22, after the HD renderer. Builds on
`2026-12-22-hd-renderer-design.md`.

## Intent

The original walk alternates two pictures, 4.5 times a second. Characters now glide, so the
stride looks choppy. Art packs should be able to add extra pictures between any two of the
game's frames: walking first, then the bow, sword and other actions.

## What exists

The game picks one frame per character per update (0.22 s). `Glide` moves the character from the
old position to the new one over that time. So the time to play extra pictures is already there.

## Approaches

1. **Chosen: extra pictures for a change from frame A to frame B**, played while the character
   glides. Works for every action, needs no knowledge of what the action is, and anything not
   drawn falls back to today's behaviour.
2. Named animations ("walk", "shoot") with their own timing: smoother control, but the port would
   have to guess what the game's scripts are doing. Rejected.
3. Blending A into B by computer: ghosting at this size. Rejected.

## Files

`characters/AAA-BBB/1.png` .. `K.png`, 80 x 96, K from 1 to 12, for a change from game frame AAA to
BBB (three digits each). Evenly spread over the 0.22 s. With progress t from 0 to 1 the picture is
number floor(t * (K + 1)): 0 is frame AAA itself, 1..K the in-betweens; BBB shows from t = 1.
A walk of 001 and 002 with K = 5 both ways is a 12-picture cycle.

* Numbers must run from 1 without a gap; pictures after a gap are ignored, with one log line.
* AAA-BBB and BBB-AAA are separate folders.
* The same pictures are mirrored for the mirrored facings.

## Behaviour

* A change of frame starts the in-betweens, whether or not the character moves.
* No in-betweens, straight to BBB, when: the character snaps (teleport, appears, the view returns,
  quick load), its mirroring changes at the same time, the folder is missing, HD art is off (F8),
  or `--no-smooth-motion`.
* A new change that arrives before the last has finished starts from the last game frame.
* Pictures still loading: show the nearest key frame, never the original art if AAA or BBB has an HD
  picture. A pack's in-betweens load in the background once the visible pieces are in.
* Rules, timing and hits are the game's: an action's picture finishes up to 0.22 s after the game acts,
  as gliding already does.

## Starting window

With widescreen on, the window opens at 16:10: 384 x 240 times `--scale`. With `--no-widescreen` it
stays 320 x 240 times `--scale`. It is made smaller if it wouldn't fit the desktop.

## Addition: a step without a change of frame

On a short press, over before the game's next update, the game moves a character one step while it
stays in its standing frame, so it slides for 0.22 s. (With a direction held, the first step comes with
a change of frame, such as 000 to 001, and plays that folder.) A folder `characters/AAA-AAA/` holds pictures for exactly that: a character that moves
while its frame stays AAA. They play once per moving update, with the same spacing, and end back on
AAA. Standing still, or moving by a snap, plays nothing. Without the folder it looks as it does now.
A rider carried by its mount isn't walking, so it plays nothing.
