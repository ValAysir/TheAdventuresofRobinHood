# Data formats: The Adventures of Robin Hood (DOS VGA, Millennium 1991)

All multi-byte values are little-endian. "Confirmed" means it was verified against the
disassembly of `ISOVGA.EXE` and the files decode with no bytes left over.
"Provisional" means it was reconstructed visually and still needs checking against the code.

## Compression: RLE (confirmed, ISOVGA 0080:2A96)

Every compressed file uses the same byte-oriented RLE:

| Byte `n`      | Meaning                                    |
|---------------|--------------------------------------------|
| `0xFF`        | end of stream                              |
| `0x00`–`0x7F` | copy the next `n` bytes literally          |
| `0x80`–`0xFE` | repeat the next byte `n & 0x7F` times      |

The loader clamps the output to the destination buffer size and stops there.

## Full-screen pictures `*.GFX` (confirmed)

`TITLE CREDITS SCREEN AERIAL PAUSE SPRING SUMMER AUTUMN WINTER WIZARD SOUL DYING FIRE GALLOWS WON1 WON2`

* 768 bytes: VGA palette, 256 × RGB, 6 bits per channel (0–63)
* RLE stream that decodes to 320 × 200 8-bit pixels

`SCREEN.GFX` is the in-game frame. Its 256×176 region at (64,16) is copied as the backdrop
*behind* the isometric view (confirmed, 0080:5114).

## Cube tiles `CUBES0.GFX`–`CUBES3.GFX` (confirmed, 0080:49A9)

There's no palette; they use the `SCREEN.GFX` palette. The RLE stream decodes to `0xF000`
bytes = **60 cubes × 32 × 32** pixels, 1024 bytes each, stored one after another. Colour 0
is transparent. There is one set per season.

Each cube has an attribute byte in the rules file (section 8, 60 bytes, `DS:223D`):

| Bit    | Meaning |
|--------|---------|
| `0x80` | animated: draw cube `n + phase`, where phase toggles each game update (water, fire) |
| `0x10` | enterable: characters in a cell whose layer-1 cube lacks this bit are not drawn |
| `0x07` | terrain bits: a character may enter only if `(~ability[0301] & 7) & attr == 0` |

## World map `ISOMAP.DTA` (confirmed size, partly decoded)

16384 bytes = **64 × 64 cells × 4 bytes**, row-major (`(y*64+x)*4`), loaded raw.

| Byte | Meaning |
|------|---------|
| 0    | ground cube (layer 0), drawn into the cached background (confirmed) |
| 1    | layer-1 cube, `0xFF` = empty; drawn before the characters in that cell (confirmed) |
| 2    | layer-2 cube, `0xFF` = empty; drawn after the characters (confirmed) |
| 3    | low nibble: which cell edges can be crossed (see Movement below); bit 7: special edge handling (0080:6276) |

### View geometry (confirmed)

* The view is **8×8 cells**. Its top-left cell is `DS:2200` (x), `DS:2202` (y).
* Cube at view cell (cx,cy), layer L: `x = (7+cx−cy)·16`, `y = (4+cx+cy−2L)·8` in a
  **256×176** buffer. That buffer is copied opaquely to the screen at **(64,16)**.
* Draw order: backdrop → all layer 0 → for each row cy, for each cx: layer 1, the characters
  in that cell, layer 2.

### Movement (confirmed, 0080:6331 / 638F)

Directions: 0 = +x, 1 = −y, 2 = +y, 3 = −x. Positions are 1/8 cell (0–511). Moving into another
cell needs the exit bit `[8,4,2,1][d]` in the current cell's byte 3, the entry bit
`[1,2,4,8][d]` in the target's byte 3, and passable terrain (cube attribute bits 0–2 against
the character's ability byte `0301`). Turn tables: `[1,3,0,2]` and `[2,0,3,1]`.

## Sprite sheets `*.VGA` (confirmed, 0080:4AFC)

One RLE stream each, no palette. Character frames are **16×16, 256 bytes**.

| File           | Buffer | Frames | Frame numbers |
|----------------|--------|--------|---------------|
| `MEN.VGA`      | 0xF000 | 240    | 0–239         |
| `MEN2.VGA`     | 0xF000 | 240    | 240–479       |
| `IDEOGRAM.VGA` | 0x6400 | 100    | negative numbers (−n → frame n) |
| `ISOCHARS.VGA` | 0x1000 | 32-byte glyphs (font, 0080:515A) | |

### Character drawing (confirmed, 0080:5A17 / 5DB1)

* frame = `base[0261] + anim[02B1]` (+ `facing[02D9]` if direction bit 0); direction bit 1 = mirror
* rx, ry = world position − camera·8 (world = cell·8+4); h = height `[00A9]`
* screen `x = ((60+rx−ry)·2) & 0xFF`, `y = (20+rx+ry−h) & 0xFF` in the view buffer
* sort: cell y, cell x, height, screen y
* riders (`parent[00F9] ≠ 0xFF`) copy the parent's direction and position, shifted by
  `offset[0121]` along that direction (0: −x, 1: +y, 2: −y, 3: +x), plus `height[0149]`

## Rules `ERULES/FRULES/GRULES/IRULES.PRG` (confirmed layout)

Read in this order by ISOVGA `0080:3BF9`. The filename's first letter comes from the
command line (`ISOSTART` passes the language). All four files have identical scripts;
only the text differs. `tools/rules.py` and `src/rules.cpp` parse them byte-exactly.

| Order | Content | Destination |
|-------|---------|-------------|
| 1 | `u16` header | `DS:0000` |
| 2 | `u16 len` + `len` bytes: **motion programs** (see below) | seg `[2176]` |
| 3 | `u16 N` characters (39), each: `u16 x, u16 y` (map cell), `u16 height`, `u16 baseFrame`, 10 × `u8` (parent, parent offset, parent height, facing offset, direction, ?, ?, script, ?, ?), 32 bytes table A, 32 bytes table B | `DS:0009`, `0059`, `00A9`, `0261`, `F9 121 149 2D9 D1 301 171 14D1 14F9 1521`, `0FD1+32i`, `1599+32i` |
| 4 | `u16 A, u16 B`, `A*2` bytes, `B` bytes | seg `[217E]`, `[217A]` |
| 5 | `u16 n` + `n` words: **init rules** | seg `[2184]` |
| 6 | `u16 n` + `n` words: **event rules** | seg `[2188]` |
| 7 | `u16 n` + `n` words: script offsets; `u16 m` + `m` bytes: **character scripts** | `[2192]`, `[218C]` |
| 8 | 60 cube attribute bytes | `DS:223D` |
| 9 | `u8 n`, `n` lengths, then the strings | `DS:220E`, seg `[220A]` |
| 10 | `u16 n` × (4 × `u16`) | `DS:227B/22CB/231B/236B` |
| 11 | `u16`, 20 bytes, 20 × `u16`, 20 × `u16` | `DS:2768`, `27BA`, `276A`, `2792` |
| 12 | 20 ASCII letters → scancodes (keyboard map) | `DS:27CF` |

### Rule bytecode (confirmed structure, ISOVGA 0080:694F)

A rule list is a stream of 16-bit words:

```
cond cond ... 0xFFF8 act act ... 0xFFF7   ; one rule
...                                       ; more rules
0xFFF6                                    ; end of list
```

* Condition word `c`: if `c >= 1000` the test is negated (`c − 1000`). The handler is
  `table[0x670A + 2*c]` (**50 conditions**).
* All conditions must pass for the actions to run. Action handler is
  `table[0x676E + 2*a]` (**102 actions**). Handlers read their inline operands from the stream.
* Init rules run once; in "run all" mode every matching rule fires, otherwise the first match stops.

Operand kinds (`tools/handler_sigs.txt`, from `tools/handlers.py`): **C** character reference
(`<1000` literal; 1000 player, 1001 self, 1002 "other" `[6700]`, 1003 self table A[6],
1004 `[0004]`), **L** cell `(x<<8)|y` with tagged forms (`FFxx` self home, `FEnn` home of nn,
`FD` here, `FCnn` cell of nn, `FB` cell of other, `FA` self target, `F9` self A[4..5],
`F8nn` named place nn, `F7` cell of A[6], `F6` stored), **w** literal word. A failed
condition skips to `FFF7`, so only actions need exact lengths. With those signatures
`tools/rulesdis.py` disassembles all 1,579 rules of all four languages with every stream
aligned. Condition 6 keeps a counter **inside the script** (self-modifying), so script data must stay writable.

### Motion programs (confirmed, 0080:5E26, 6466)

159 programs separated by `FFFF`. A script action copies program *n* into the character's
16-word queue (`DS:1B11+32i`, position `DS:2011[i]`, `0x10` = idle). One command runs per
game update unless it says "continue". Word = `op<<12 | n<<8 | lo`:

| op | meaning |
|----|---------|
| 0 | animation frame = table B[lo]; sub-step n: 0 none, 1/2/10 forward 2/4/3, 3 back 2, 4/5 turn, 6–9 height ±1/±2 |
| 1 | face direction n&3, frame B[lo] |
| 10 / 12 | walk towards a character / to the target cell (waypoint graph from section 10) |
| 11 | sound effect lo |
| 13 | set ability byte `0301` = lo |
| 14 | repeat: jump back n words, lo times (lo = 0: forever); counter self-resets |
| 15 | end: idle, wake the character's script |

`tools/motion.py` lists them.

## Sound

* `ADLIB.OVL` / `BLEEP.OVL`: sound-effect drivers (AdLib / PC speaker), loaded as overlays
* `ADLIB.BIN` / `BMUS.BIN`: music drivers (AdLib / PC speaker)
* `ROBIN.MUS`: music data; it starts with a `u16` count (0x35) and an offset table

Not decoded yet. The plan is to reimplement the driver over an OPL2 emulator (e.g. Nuked-OPL3).
