# Large art packs: loading characters on demand

Robin alone needs about 125 MB of graphics memory (2,084 pictures). A full cast would need well over
1 GB if everything stayed loaded, too much for a Steam Deck that shares its memory with the game.

* Character key frames and in-betweens load when a character that uses them is in or near the
  view, a moment ahead where possible, within the existing per-frame loading budget.
* A limit on character pictures in memory: 256 MB. Over it, the ones unused for longest go first; nothing
  drawn in the last two seconds is ever dropped. Below it, nothing is dropped.
* "The pictures a character uses" means its sheet range: its base frame up to its last pose, both facings, and every
  change folder that starts in that range.
* A picture that isn't ready behaves as now: nearest key frame, never a gap.
* A pack smaller than the limit behaves as now once loaded: no loading cost per frame, no dropping.
* Mirrored copies shouldn't double the memory if drawing them flipped is exact with whole-pixel
  positions; keep them if it isn't.
* Tiles, icons and the backdrop are unchanged.
