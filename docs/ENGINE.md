# ISOVGA.EXE reverse-engineering notes

"This engine is copyright S.L.Grand, Brainware, 1991" (Steve Grand, later of *Creatures*).

## Getting a clean binary

`ISOVGA.EXE` is packed with **Microsoft EXEPACK** (stub at `04CE:0012`, "Packed file is corrupt").

```
python3 tools/mz.py        ISOVGA.EXE isovga.bin        # strip MZ header
python3 tools/unexepack.py isovga.bin isovga_unp.bin    # 35,872-byte image + .json (entry, relocs)
python3 tools/disasm16.py isovga_unp.bin isovga.asm $(cat tools/isovga_dispatch_entries.txt)
```

* Real entry `0080:23BB`, stack `0000:0800`, 4 relocations (all in segment 0).
* Code and data share **one segment, 0x0080** (DS = CS). Addresses below are `0080:xxxx`.
* The dispatch file adds the 50 condition and 102 action handlers so the
  disassembly covers ~12.7 KB of code.
* To load it in Ghidra: import `isovga_unp.bin` as raw x86 16-bit real mode at base `0000:0000`;
  the code segment is `0080`.

## Program structure

```
23BB  entry: shrink memory, parse cmd line (language letter -> rules filename at 21DB)
  2415  hook INT 09 (keyboard)
  24A1  setup: alloc buffers (2446), mode 13h, load MEN/MEN2/ISOMAP/ISOCHARS/IDEOGRAM,
        mouse init (3EB3), load rules (3BF9), hook INT 08 at 50 Hz (269A), run init rules (692C)
  683A  MAIN LOOP (foreground) = rule interpreter only:
          6842  if event pending (6707): run event rules [2188]
          6883  round-robin over characters with flag 0329[i] set:
                run that character's script  scripts[[2192][14D1[i]]]
  26C5  restore timer; 2434 restore INT 09; text mode; exit
```

Rendering, animation, movement and input all run in the **INT 08 handler at `2611`**,
reprogrammed to 1193182 / 0x5D37 = **50 Hz**:

* every 3rd tick it chains to the BIOS clock handler
* every **11th** tick (`2205` counts 10→0) it toggles the animation phase `2204` and runs the
  game update at `26DB`, so the world advances at **~4.5 updates/s**

Game update `26DB` (normal mode) calls, in order:
`5B8C, 81DE, 5C9F (draw view), 4CC5 (blit view to screen), 5E26, 2737 (per-character
countdown timers → script wake flags 0329), 64A0, 66BC, 69CF, 28EE, 27E5, 57FF`.
When `6708 = 1` an alternate sequence runs (`5731, 570C, ...`), probably the full-screen/map mode.

The port mirrors this split: `Game::tick()` at 50 Hz, a game update every 11 ticks.

## Renderer (done, see FORMATS.md "View geometry")

| Address | Routine |
|---------|---------|
| `5114` | snapshot SCREEN region (64,16) 256×176 → backdrop buffer `[215A]` |
| `5136` | backdrop → ground cache `[2156]`; `5C59` draws layer 0 into it |
| `5148` | ground cache → frame buffer `[2152]` |
| `5A17` | project characters, build draw list `58FB` (count `58FA`), `5B23` bubble sort |
| `58FB` | the draw list, back to front: one byte per character in the 8x8 view, its number. Sorted by cell y, cell x, height `00A9`, then screen y `59EB` as a signed byte. A full tie is swapped on every pass, so who is in front then depends on how many passes were made: take the order from the list (`ViewSnapshot::Ch::order`) |
| `5C9F` | draw layers 1/2 and characters (`5D53` draws the next character if it's in this cell) |
| `49A9` | 32×32 cube blit, `4AFC`/`4BCA` 16×16 sprite blit / mirrored |
| `4C6F` | marker (colour 0x11 columns) over the selected character `[801B]` |
| `4CC5` | frame buffer → VGA A000 at offset 0x1440 (64,16), 176 rows |

## Key data (DS offsets)

| Offset | Meaning |
|--------|---------|
| `0000` | rules header word |
| `0007` | number of characters |
| `0009 + 2i` / `0059 + 2i` | character x / y in pixels-ish (cell·8+4) |
| `0329 + i` | "script wants to run" flag |
| `14D1 + i` | character script index |
| `1549 + 2i` | per-character pending value consumed by the script (66FE) |
| `0FD1 + 32i`, `1599 + 32i` | per-character 32-byte tables (state/memory) |
| `2152…2196` | far pointers to allocated buffers (see `2446`) |
| `2184/2188/218C/2192` | rules: init / event / scripts / script offsets |
| `455A` | current palette copy |
| `670A` | condition handler table (50) |
| `676E` | action handler table (102) |
| `6705` | rule mode: 1 = run all matching rules, 0 = stop at first match |
| `66F8/66FA/66FC` | current character, its cell (y,x), pointer to its table A |

## Copy protection

`Please type word # from paragraph #, page ## of the manual` with access denied after failures.
This copy is cracked (RAZOR.COM). The port skips the check.

## Recompilation

Since milestone 3 the game logic runs as recompiled C++ (`docs/RECOMP.md`), so the notes above
now serve to *replace* routines with native code rather than to reimplement the game.

## Open tasks (in order)

1. ~~Renderer~~ (done). Remaining view details: selection marker `4C6F`, the `1A99` falling
   counter (frames −(n+0x52) from IDEOGRAM), camera follow rules.
2. ~~Character animation and movement~~ (decoded, see FORMATS.md; runs recompiled).
3. ~~Rule VM~~ operand layout solved (`tools/rulesdis.py`); semantics run recompiled.
   Naming the 152 handlers would make the scripts readable.
4. Movement/collision, the icon bar and mouse UI (to be mapped to the controller), text/ideograms.
5. ~~Music/SFX~~ (recompiled AdLib driver + ymfm, see RECOMP.md). PC-speaker driver not hooked up.
6. ~~Controller controls~~ (`docs/CONTROLS.md`). Next: rumble (find the health variable). Save slots are done (`docs/CONTROLS.md`, Saving).

## Loot

A merry man (characters 4 to 6) who has joined Robin and robbed somebody comes back with it
(script 133, activity 57, when his attribute 25 is 2). In the original he then tells Robin to
collect it (message 122, script 134); Robin walks up, thanks him and takes it, and any other order
meanwhile drops that for good. The port moves the money as soon as the man has spoken
(`Machine::takeSpoils`), and Robin is left to what he was doing.
