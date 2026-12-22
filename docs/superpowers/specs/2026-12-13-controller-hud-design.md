# Controller layout and button HUD: design

## Intent

Play the whole game from a pad, with the screen showing which button does what. The icon
column is replaced by a diamond of icons, each labelled with its button, in the style of the
original panel (bow on top, sword left, lips right, heart below).

## Button layout (decided by the user)

| Layer | Y | X | B | A |
|-------|---|---|---|---|
| none | bow (0) | sword (1) | run / heart (3) | talk / lips (4) |
| L2 held | lightning (8) | take / fist (6) | crystal ball (13) | give / open hand (5) |
| R2 held | feather (12) | horn (10) | ring (9) | hood (7) |
| L2 + R2 | | | | mushroom (11) |

The A/B order follows the user's text, not their sketch (lips right, heart bottom).

* **D-pad**: choose a target in that screen direction. The first press picks the nearest
  character in a 90° cone around the direction. Pressing the same direction again cycles
  through the others in that cone, nearest first.
* **Right stick**: look around, like the eye icon. The view shifts a little toward the stick
  and eases back on release.
* **Left stick**: walk (eight directions, unchanged). On the crystal ball map it moves the
  pointer instead, and A picks the destination.
* **Start**: the menu (Robin's portrait, icon 18).
* With a controller there is no free mouse pointer (the right-stick pointer and R3 click go).
* R2 alone has no other use. Back, L1, R1, L3 and R3 are unassigned.

## Approaches considered

1. Repaint the original 64-pixel panel with the new HUD. Same in every mode, but too narrow
   for legible button glyphs.
2. **Chosen:** in widescreen, drop the panel, let the world fill the whole width and float
   the HUD over the bottom-left corner. In 4:3 (`--no-widescreen`) fall back to repainting
   the panel strip, since the world can't grow there.

## Behaviour

* All buttons still become the clicks the game understands (`Machine::queueClick`), so the
  game logic is untouched.
* An icon whose state (`1AE9[i]`) is below 2 is not available: it is hidden, as in the
  original, and its button does nothing.
* Targeted actions (flag `27BA[i]` = 1: sword, lips, open hand, fist, lightning, ring,
  mushroom) take one press: click the icon, then click the selected target on the next
  update. The target is the nearest on-screen character unless the d-pad chose another.
  With no character on screen the press does nothing (no arming).
* Bow keeps its hold behaviour. The other actions are a single click.
* Map mode (`[6708] = 1`): the left stick moves the game's pointer, A clicks there and B
  leaves the map (the game leaves it on any key).
* The look-around shift is done in the port, using the smooth-scroll offset: up to about
  two cells, widescreen only.
* Moving the mouse brings back the original panel and pointer; touching the pad brings back
  the HUD. Keyboard and mouse play are unchanged.

## HUD

* Icon pictures come from the game's own icon sprites (`[2172]`, sprite `40 + i`,
  `60 + i` pressed). Slots for items Robin hasn't got are empty, with no button glyph.
* Button glyphs are small coloured discs drawn by the port (Y yellow, X blue, B red,
  A green) with a letter. Holding L2 or R2 swaps the diamond to that layer and shows a
  small L2/R2 badge. Empty slots in the L2+R2 layer are left blank.
* Robin's portrait and the money counter are copied from the original panel into a small
  strip beside the diamond. The energy bar becomes a horizontal bar under the portrait,
  drawn by the port from the original bar's fill.
* The target bracket stays as it is now.

## Non-goals

* No change to the game's rules, item behaviour or the keyboard and mouse controls.
* No button remapping yet.

## Left to the builder

* The exact HUD position, size and backing, and where the bar, portrait and counter sit.
* How the copied panel parts are found in video memory.
* The cone and cycling details, and the look-around distance and speed.
