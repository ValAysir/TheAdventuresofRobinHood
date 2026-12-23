# Parchment interface: design

**Why.** The world is now drawn in high resolution, but the panel, speech,
calendar and menus are still 1991 pixels. The user asked for the interface next
and chose the "Parchment, ink and colour" mock-up ("looks good and bright").
Reference pictures: `hd-ui/mockups/b-*.png`; drawing code: `hd-ui/source/`
(both outside git, beside `port/`).

## Goals
1. **Mouse panel:** a narrow parchment strip (52 of the old 64 pixels wide, as in
   `b-mouse.png`) with the world showing round it. Inked icons, the hero bar,
   arrows, Robin's portrait, purse and coins. Each icon stays exactly where the
   original's click area is.
2. **Icon states** as the game has them: hidden, recovering (grey), ready,
   pressed or armed (red wash; green corners while waiting for a target).
3. **Pad view:** the same icons on parchment roundels, L2/R2 tabs, portrait, bar
   and coins, as in `b-pad.png`. Its bar shows the same as the panel's: how much
   of a hero Robin is, blue when it last rose, red when it last fell.
4. **Speech** on a scroll in the Grenze typeface, all lines whole (today a second
   line is cut off at the top), with the tail to the speaker. Same words, same
   time on screen. It never covers the calendar.
5. **Calendar** with a season emblem, and short notices such as "Saved", on slips
   of parchment.
6. **Save and load window** in parchment, with larger, full-colour pictures. Old
   saves still load and show the small picture they have.
7. **"Start a new game?"** gets real Yes and No buttons. A click elsewhere does
   nothing (today any click means yes).
8. **Pointer** redrawn: pointing hand, green when choosing a target.
9. **Status screen** (hearts, strength, money, brave/cowardly...) in the same
   parchment style, every button where it is now.

## Not in this round
Title and story pictures, the map, the game's rules, timing, wording and controls.

## Constraints
- F8, `--classic-graphics` and `--no-art-pack` still show the original interface;
  a missing or broken picture falls back to the original's piece.
- Readable on the Deck's 1280x800 screen at arm's length: speech about four
  fifths as tall as today's (settled in a real window; as tall hides too much).
- No extra work per frame that shows on the Deck: text and panels are drawn once
  and kept until they change. Works at every window shape, 4:3 included.
- Save files keep loading in both directions as far as the format allows; new
  picture data is added so older builds can still read or skip it.
- Pictures live in the art pack under `hd/ui/`. The font (Grenze, SIL OFL) ships
  with its licence. No new library: stb_truetype beside stb_image.

## Approaches considered
- **Draw over the finished picture at high resolution, reading the game's state**
  (chosen): crisp at any size, original logic untouched. Speech needs its text
  taken where the game prints it.
- **Swap in bigger icons only, keep the pixel text:** quick, but text is what
  looks most dated.
- **Recognise text from the screen's pixels:** no hook needed, but fragile with
  accents and fading text.

## Order of work, each reviewed before the next
1. A high-resolution interface layer: parchment pieces, text, F8 and fallback.
2. Mouse panel, pad view and pointer.
3. Speech, calendar and notices.
4. Save window, new-game question, status screen.
Then builds for PC and Deck, checked in a real window.

## Calls made here, easy to change
L2/R2 tabs always visible; Robin's portrait without the green cap, to match his
figure; the status screen is included because it opens in the middle of play.
Left over from the freeze review, done with step 1: release the held arrow when a
load gives up; correct the sentence on held arrows in CONTROLS.md; mention the
random seed's new source in RECOMP.md; have `opening_test` clear its old file.
