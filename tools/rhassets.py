#!/usr/bin/env python3
"""Extract / repack the original DOS data files of The Adventures of Robin Hood.

  rhassets.py extract <game_dir> <assets_dir>
  rhassets.py pack    <game_dir> <assets_dir> <out_dir>
  rhassets.py verify  <game_dir> <assets_dir>
  rhassets.py hd-template <game_dir> <out_dir>

extract  decodes pictures, cube tiles, sprite sheets and music into editable files
         (indexed PNGs that keep the game's exact palette indices, standard .mid files).
pack     copies <game_dir> to <out_dir> and re-encodes every asset that differs from
         the original; untouched assets keep their original bytes. Run the port with
         <out_dir> as its data directory.
verify   checks that decode -> encode -> decode reproduces every original file.
hd-template
         writes a starting art pack to paint over: every piece enlarged 5 x 6, with the
         names and folders the port loads (port/docs/ART-PACKS.md).
Formats: port/docs/FORMATS.md.  Needs Pillow and numpy.
"""
import json, os, shutil, struct, sys
import numpy as np
from PIL import Image

PICTURES = "TITLE CREDITS SCREEN AERIAL PAUSE SPRING SUMMER AUTUMN WINTER WIZARD SOUL DYING FIRE GALLOWS WON1 WON2".split()
CUBES = [f"CUBES{i}" for i in range(4)]
# name: (decoded size, frame count, sheet columns)
SPRITES = {"MEN": (0xF000, 240, 16), "MEN2": (0xF000, 240, 16), "IDEOGRAM": (0x6400, 100, 10)}
MUSIC_MIDI_ENTRIES = (0, 16, 44)   # entries of ROBIN.MUS stored as plain Standard MIDI Files


# ---------------------------------------------------------------- RLE
def rle_decode(d, pos, limit):
    out = bytearray()
    while pos < len(d) and len(out) < limit:
        b = d[pos]; pos += 1
        if b == 0xFF: break
        if b & 0x80:
            out += bytes([d[pos]]) * min(b & 0x7F, limit - len(out)); pos += 1
        else:
            out += d[pos:pos + min(b, limit - len(out))]; pos += b
    return bytes(out).ljust(limit, b"\0")

def rle_encode(px):
    px = bytes(px); n = len(px); out = bytearray(); lit = bytearray(); i = 0
    def flush():
        nonlocal lit
        while lit:
            c = lit[:127]; out.append(len(c)); out.extend(c); lit = lit[127:]
    while i < n:
        j = i
        while j < n and px[j] == px[i] and j - i < 127: j += 1
        run = j - i
        if run >= 3 or (run == 2 and not lit):
            flush(); out.append(0x80 | run); out.append(px[i]); i = j
        else:
            lit.append(px[i]); i += 1
    flush(); out.append(0xFF)
    return bytes(out)


# ---------------------------------------------------------------- palette / images
def pal_to_rgb(vga):  # 6-bit -> 8-bit, exactly invertible with rgb_to_vga
    return [((v & 63) << 2) | ((v & 63) >> 4) for v in vga]

def rgb_to_vga(rgb): return bytes(v >> 2 for v in rgb)

def indexed(px, w, h, pal_rgb, transparent0=False):
    im = Image.frombytes("P", (w, h), bytes(px)); im.putpalette(pal_rgb)
    if transparent0: im.info["transparency"] = 0
    return im

def save_png(im, path, transparent0=False):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path, transparency=0) if transparent0 else im.save(path)

def image_to_indices(im, pal_vga, transparent0):
    """PNG -> palette indices. Indexed PNGs are used as-is; RGB(A) is matched to the palette."""
    if im.mode == "P":
        return np.asarray(im, dtype=np.uint8)
    rgba = np.asarray(im.convert("RGBA"), dtype=np.int32)
    pal = np.array(pal_to_rgb(pal_vga), dtype=np.int32).reshape(256, 3)
    flat = rgba[..., :3].reshape(-1, 3)
    start = 1 if transparent0 else 0
    best = np.empty(len(flat), np.uint8)
    for s in range(0, len(flat), 4096):
        d = ((flat[s:s + 4096, None, :] - pal[None, start:, :]) ** 2).sum(-1)
        best[s:s + 4096] = d.argmin(1) + start
    out = best.reshape(rgba.shape[:2])
    if transparent0: out[rgba[..., 3] < 128] = 0
    return out

def sheet_pack(frames, fw, fh, cols):
    rows = (len(frames) + cols - 1) // cols
    sheet = np.zeros((rows * fh, cols * fw), np.uint8)
    for i, f in enumerate(frames):
        r, c = divmod(i, cols)
        sheet[r * fh:(r + 1) * fh, c * fw:(c + 1) * fw] = np.frombuffer(f, np.uint8).reshape(fh, fw)
    return sheet

def sheet_unpack(arr, fw, fh, cols, count):
    return b"".join(arr[(i // cols) * fh:(i // cols + 1) * fh, (i % cols) * fw:(i % cols + 1) * fw].tobytes() for i in range(count))


# ---------------------------------------------------------------- asset table
def asset_list():
    """(kind, name, relative png path) for every image asset."""
    for n in PICTURES: yield "picture", n, f"pictures/{n}.png"
    for n in CUBES: yield "cubes", n, f"cubes/{n}.png"
    for n in SPRITES: yield "sprites", n, f"sprites/{n}.png"

def src_file(kind, name): return name + (".VGA" if kind == "sprites" else ".GFX")

def read(game, f):
    p = os.path.join(game, f)
    for e in os.listdir(game):
        if e.upper() == f.upper(): p = os.path.join(game, e); break
    return open(p, "rb").read()

def screen_pal(game): return read(game, "SCREEN.GFX")[:768]

def decode_asset(game, kind, name):
    """-> (PIL image, decoded pixel bytes)"""
    raw = read(game, src_file(kind, name))
    if kind == "picture":
        pal = raw[:768]; px = rle_decode(raw, 768, 64000)
        return indexed(px, 320, 200, pal_to_rgb(pal)), px
    pal = pal_to_rgb(screen_pal(game))
    if kind == "cubes":
        px = rle_decode(raw, 0, 0xF000)
        sheet = sheet_pack([px[i * 1024:(i + 1) * 1024] for i in range(60)], 32, 32, 10)
        return indexed(sheet.tobytes(), 320, 192, pal, True), px
    size, count, cols = SPRITES[name]
    px = rle_decode(raw, 0, size)
    sheet = sheet_pack([px[i * 256:(i + 1) * 256] for i in range(count)], 16, 16, cols)
    return indexed(sheet.tobytes(), cols * 16, sheet.shape[0], pal, True), px

def encode_asset(game, kind, name, png_path):
    """PNG -> (file bytes, decoded pixels)"""
    im = Image.open(png_path)
    if kind == "picture":
        if im.size != (320, 200): raise SystemExit(f"{png_path}: must be 320x200, got {im.size}")
        if im.mode == "P":
            p = im.getpalette()[:768]; p += [0] * (768 - len(p)); pal = rgb_to_vga(p)
            idx = np.asarray(im, np.uint8)
        else:  # full-colour image: build a new 256-colour palette
            q = im.convert("RGB").quantize(256, dither=Image.Dither.NONE)
            p = q.getpalette()[:768]; p += [0] * (768 - len(p)); pal = rgb_to_vga(p)
            idx = np.asarray(q, np.uint8)
        px = idx.tobytes()
        return pal + rle_encode(px), px
    pal = screen_pal(game)
    if kind == "cubes":
        if im.size != (320, 192): raise SystemExit(f"{png_path}: must be 320x192, got {im.size}")
        px = sheet_unpack(image_to_indices(im, pal, True), 32, 32, 10, 60)
    else:
        size, count, cols = SPRITES[name]
        want = (cols * 16, ((count + cols - 1) // cols) * 16)
        if im.size != want: raise SystemExit(f"{png_path}: must be {want[0]}x{want[1]}, got {im.size}")
        px = sheet_unpack(image_to_indices(im, pal, True), 16, 16, cols, count)
    return rle_encode(px), px


# ---------------------------------------------------------------- music
def mus_entries(game):
    d = read(game, "ROBIN.MUS"); n = struct.unpack_from("<H", d, 0)[0]
    offs = list(struct.unpack_from(f"<{n}H", d, 2)); ends = offs[1:] + [len(d)]
    return [d[o:e] for o, e in zip(offs, ends)]

def mus_name(i, blob):
    return f"music/tune_{i:02d}.mid" if blob[:4] == b"MThd" else f"music/packed_{i:02d}.bin"

def build_mus(entries):
    n = len(entries); off = 2 + 2 * n; table = []
    for e in entries: table.append(off); off += len(e)
    if off > 0xFFFF: raise SystemExit("ROBIN.MUS would exceed 64 KB (offsets are 16-bit)")
    return struct.pack("<H", n) + struct.pack(f"<{n}H", *table) + b"".join(entries)


# ---------------------------------------------------------------- commands
def cmd_extract(game, out):
    manifest = {"note": "Indexed PNGs: keep indexed mode; palette index 0 is transparent in cubes/sprites.", "assets": {}}
    for kind, name, rel in asset_list():
        im, px = decode_asset(game, kind, name)
        save_png(im, os.path.join(out, rel), transparent0=kind != "picture")
        manifest["assets"][rel] = {"source": src_file(kind, name), "original_bytes": len(read(game, src_file(kind, name)))}
        print("extracted", rel)
    # raw, not yet decoded
    raw = rle_decode(read(game, "ISOCHARS.VGA"), 0, 0x1000)
    os.makedirs(os.path.join(out, "raw"), exist_ok=True)
    open(os.path.join(out, "raw", "ISOCHARS.bin"), "wb").write(raw)
    manifest["assets"]["raw/ISOCHARS.bin"] = {"source": "ISOCHARS.VGA", "original_bytes": len(read(game, "ISOCHARS.VGA")), "note": "decoded 4096 bytes, layout not yet understood"}
    for i, blob in enumerate(mus_entries(game)):
        rel = mus_name(i, blob); os.makedirs(os.path.join(out, "music"), exist_ok=True)
        open(os.path.join(out, rel), "wb").write(blob)
    manifest["music"] = {"source": "ROBIN.MUS", "entries": len(mus_entries(game))}
    json.dump(manifest, open(os.path.join(out, "manifest.json"), "w"), indent=1)
    print("music: wrote", len(mus_entries(game)), "entries")

def cmd_pack(game, assets, out):
    if os.path.abspath(game) == os.path.abspath(out): raise SystemExit("out_dir must differ from game_dir")
    if os.path.exists(out) and os.listdir(out): raise SystemExit(f"{out} is not empty")
    shutil.copytree(game, out, dirs_exist_ok=True)
    changed = 0
    for kind, name, rel in asset_list():
        p = os.path.join(assets, rel)
        if not os.path.exists(p): continue
        data, px = encode_asset(game, kind, name, p)
        orig = read(game, src_file(kind, name)); f = src_file(kind, name)
        orig_px = rle_decode(orig, 768, 64000) if kind == "picture" else rle_decode(orig, 0, len(px))
        orig_pal = orig[:768] if kind == "picture" else b""
        if px == orig_px and data[:len(orig_pal)] == orig_pal: continue
        open(os.path.join(out, [e for e in os.listdir(out) if e.upper() == f][0]), "wb").write(data)
        warn = "  WARNING: larger than original (%d > %d)" % (len(data), len(orig)) if len(data) > len(orig) * 1.1 else ""
        print(f"packed {rel}: {len(orig)} -> {len(data)} bytes{warn}"); changed += 1
    ents = mus_entries(game); new = list(ents); mchanged = False
    for i, blob in enumerate(ents):
        p = os.path.join(assets, mus_name(i, blob))
        if os.path.exists(p) and open(p, "rb").read() != blob:
            new[i] = open(p, "rb").read(); mchanged = True; print("replaced music entry", i)
    if mchanged:
        open(os.path.join(out, [e for e in os.listdir(out) if e.upper() == "ROBIN.MUS"][0]), "wb").write(build_mus(new)); changed += 1
    print(f"done: {changed} file(s) changed; data dir is {out}")

# ---------------------------------------------------------------- art pack template
SEASONS = ("spring", "winter", "summer", "autumn")  # by CUBESn.GFX

def hd_png(px, pal, path, transparent0):
    """Palette indices -> a 32-bit PNG, 5 x 6 pixels for each."""
    px = np.repeat(np.repeat(px, 6, axis=0), 5, axis=1)
    rgba = np.zeros(px.shape + (4,), np.uint8)
    solid = px != 0 if transparent0 else np.ones(px.shape, bool)
    rgba[solid, :3] = pal[px[solid]]
    rgba[solid, 3] = 255
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray(rgba, "RGBA").save(path)

def cmd_hd_template(game, out):
    if os.path.exists(out) and (not os.path.isdir(out) or os.listdir(out)): raise SystemExit(f"{out} is not empty")
    pal = np.array(pal_to_rgb(screen_pal(game)), np.uint8).reshape(256, 3)

    def frames(data, side, folder, digits):
        written = 0
        for i in range(len(data) // (side * side)):
            px = np.frombuffer(data, np.uint8, side * side, i * side * side).reshape(side, side)
            if not px.any(): continue  # nothing drawn: no file
            hd_png(px, pal, os.path.join(out, folder, f"{i:0{digits}d}.png"), True)
            written += 1
        print(f"{folder}: {written} pieces")

    for n, season in enumerate(SEASONS):
        frames(rle_decode(read(game, f"CUBES{n}.GFX"), 0, 0xF000), 32, f"tiles/{season}", 2)
    men = b"".join(rle_decode(read(game, f"{m}.VGA"), 0, SPRITES[m][0]) for m in ("MEN", "MEN2"))
    frames(men, 16, "characters", 3)
    frames(rle_decode(read(game, "IDEOGRAM.VGA"), 0, SPRITES["IDEOGRAM"][0]), 16, "icons", 2)
    # The leafy surround: the part of the game's frame that lies behind the view.
    frame = rle_decode(read(game, "SCREEN.GFX"), 768, 64000)
    hd_png(np.frombuffer(frame, np.uint8).reshape(200, 320)[:, 64:320], pal, os.path.join(out, "backdrop.png"), False)
    print(f"done: the template is in {out}")

def cmd_verify(game, assets):
    ok = True
    for kind, name, rel in asset_list():
        orig = read(game, src_file(kind, name))
        data, px = encode_asset(game, kind, name, os.path.join(assets, rel))
        _, opx = decode_asset(game, kind, name)
        same = px == opx and (kind != "picture" or data[:768] == orig[:768])
        ident = data == orig
        print(f"{rel:28s} pixels {'OK' if same else 'MISMATCH'}  bytes {'identical' if ident else f'{len(orig)} -> {len(data)}'}")
        ok &= same
    ents = mus_entries(game)
    ok &= build_mus(ents) == read(game, "ROBIN.MUS"); print("ROBIN.MUS rebuild", "identical" if build_mus(ents) == read(game, "ROBIN.MUS") else "DIFFERS")
    raise SystemExit(0 if ok else 1)

if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "extract": cmd_extract(a[1], a[2])
    elif len(a) == 4 and a[0] == "pack": cmd_pack(a[1], a[2], a[3])
    elif len(a) == 3 and a[0] == "verify": cmd_verify(a[1], a[2])
    elif len(a) == 3 and a[0] == "hd-template": cmd_hd_template(a[1], a[2])
    else: print(__doc__); sys.exit(2)
