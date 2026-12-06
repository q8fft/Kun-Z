#!/usr/bin/env python3
"""frame_guide.py - the game's 42 animation frames as a guide for drawing your own.

  python tools/frame_guide.py                     -> assets/extracted/frames_guide.png
  python tools/frame_guide.py OUT.png --scale 2   cells of 128 pixels

The sheet has the layout of a player's `frames` (content/teams/README.md): draw over
it, frame by frame, and give your file to a player. It is made from your own ROM:
never share it. `tools/content_tool.py pack` refuses drawings that still hold the
game's tiles.
"""
import argparse, os
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.path.join(ROOT, "original", "nekketsu_soccer_j.nes")
PLAYER_BANKS = (0x60, 0x61, 0x62, 0x64)     # sprite CHR of a match, 1 KiB each; the last one differs per pair of teams
# 0 clear, 1-3 shirt and skin, 4-6 the second sub-palette (in a match: the team's kit)
COLOURS = [(0, 0, 0), (12, 12, 12), (90, 140, 250), (245, 150, 90), (24, 24, 24), (250, 250, 250), (230, 120, 60)]
FACE = [(54, 246, 51), (0, 0, 0), (255, 255, 255), (255, 132, 51)]      # the status bar's, for every face


def record(prg, p):
    """[(tile, attribute, dx, dy)] of the metasprite at p, 8K banks 08/09 at $8000-$BFFF."""
    rd = lambda a: prg[8 * 0x2000 + a - 0x8000]
    w16 = lambda a: rd(a) | rd(a + 1) << 8
    s8 = lambda v: v - 256 if v > 127 else v
    out = []
    while rd(p):
        n = rd(p)
        if n == 0xFF: out += record(prg, w16(p + 1)); p += 3; continue
        if n == 0xFE:
            n, at, ti, of = rd(p + 1), w16(p + 2), w16(p + 4), w16(p + 6); p += 8
            attrs = [rd(at + i) for i in range(n)]
        else: attrs, ti, of = [rd(p + 1)] * n, w16(p + 2), w16(p + 4); p += 6
        out += [(rd(ti + i), attrs[i], s8(rd(of + 2 * i)), s8(rd(of + 2 * i + 1))) for i in range(n)]
    return out


def pattern(chr_, banks, tile):
    at = banks[tile >> 6] * 0x400 + (tile & 0x3F) * 16
    return chr_[at:at + 16]


def draw(im, t, x0, y0):
    for i in range(64): im.putpixel((x0 + i % 8, y0 + i // 8), t[i // 8] >> 7 - i % 8 & 1 | (t[i // 8 + 8] >> 7 - i % 8 & 1) << 1)


def tile_of(tile, head, team):
    """The tile the game draws for `tile` of a shared metasprite (0E:DBB9, 0E:DD93): heads are per player, a few pieces per team."""
    if tile < 2: return tile + 0xBE + 2 * head if head else tile
    if tile == 2: return 0xDD + head if head else tile
    if tile == 3 and team in (2, 4, 6, 7, 9, 11) or 3 < tile < 8 and team in (2, 6, 11): return tile + 0xEA
    return tile


def sheet(rom, head, banks, shift=0, team=3, own={}):
    """Frames 00-29, 7 x 6 cells of 64 x 64, of the player with head number `head`
    ($0451 & $0F). `own`: other patterns for some of the shared tiles."""
    prg, chr_ = rom[16:16 + 0x20000], rom[16 + 0x20000:]
    im = picture(7 * 64, 6 * 64, COLOURS)
    px = im.load()
    for f in range(42):
        at = 8 * 0x2000 + 0x32 + 2 * f
        for tile, attr, dx, dy in record(prg, prg[at] | prg[at + 1] << 8):
            t = own.get(tile)
            if t is None:
                tile = tile_of(tile, head, team)
                t = pattern(chr_, banks, tile)
            for y in range(8):
                for x in range(8):
                    row, bit = (7 - y if attr & 0x80 else y), (x if attr & 0x40 else 7 - x)
                    v = t[row] >> bit & 1 | (t[row + 8] >> bit & 1) << 1
                    if v: px[f % 7 * 64 + 28 + dx + x + shift, f // 7 * 64 + 36 - dy + y] = v + 3 * (attr & 1)
    return im


def picture(w, h, colours):
    im = Image.new("P", (w, h))
    im.putpalette([v for c in colours for v in c])
    return im


def original(rom, team):
    """An original team's kit, and its six players as pictures: heads, status-bar faces, and one sheet of frames each."""
    prg, chr_ = rom[16:16 + 0x20000], rom[16 + 0x20000:]
    rd = lambda a: prg[14 * 0x2000 + (a & 0x1FFF)]
    kit = rd(0xD032 + 2 * team) | rd(0xD033 + 2 * team) << 8
    banks = PLAYER_BANKS[:3] + (rd(0xD273 + team),)
    ids = [0x0A + m if team else m for m in range(6)]
    heads, faces = picture(24, 48, COLOURS), picture(16, 126, FACE)
    for m, head in enumerate(ids):
        for c in range(3): draw(heads, pattern(chr_, banks, tile_of(c, head, team)), 8 * c, 8 * m)
        who, face = 2 * (head + 6 * (team - 1) if team else m) + 4, picture(16, 24, FACE)       # 05:B776
        for i, t in enumerate((0xB0, 0xB0, who, who + 1, 2, 3)): draw(face, pattern(chr_, range(0x38, 0x3C), t), i % 2 * 8, i // 2 * 8)
        faces.paste(face.crop((0, 3, 16, 24)), (0, 21 * m))             # the status bar cuts the first three lines off
    return [rd(kit + i) for i in range(6)], heads, faces, [sheet(rom, h, banks, team=team) for h in ids]


def sequel(rom, second, team):
    """Six players of a team (1-15) of the official sequel, in the first game's drawings: heads, the hair behind them
    (shared tiles 3-5), faces and frames."""
    prg, chr_ = second[16:16 + 0x20000], second[16 + 0x20000:]
    bank = prg[5 * 0x4000 + 0x3DF7 + 2 * team]
    heads, hair, faces, frames = picture(24, 48, COLOURS), picture(128, 96, COLOURS), picture(16, 126, FACE), []
    for m in range(6):
        at = 4 * 0x4000 + 0x2C6 + 6 * (0x12 + m)
        own = {i: pattern(chr_, (8, bank), prg[at + i]) for i in range(6)}
        for c in range(3): draw(heads, own[c], 8 * c, 8 * m)
        frames.append(sheet(rom, 0x0A, PLAYER_BANKS, own=own))
        x, y, _, _ = frames[m].crop((0, 0, 64, 64)).getbbox()           # standing: his head and chest, as they are
        bust = frames[m].crop((x, y, x + 16, y + 17))
        for i in range(336):
            v = bust.getpixel((i % 16, i // 16 - 4)) if i >= 64 else 1 + (i < 16)               # the panel's border, then he
            faces.putpixel((i % 16, 21 * m + i // 16), (v - 1) % 3 + 1 if v else 0)
    for c in range(3, 6): draw(hair, own[c], 8 * c, 0)
    return heads, hair, faces, frames


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Draw the game's 42 animation frames from your ROM, as a guide.")
    ap.add_argument("out", nargs="?", default=os.path.join(ROOT, "assets", "extracted", "frames_guide.png"))
    ap.add_argument("--scale", type=int, default=1)
    a = ap.parse_args()
    im = sheet(open(ROM, "rb").read(), 0x0A, PLAYER_BANKS)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    im.resize((im.width * a.scale, im.height * a.scale), Image.NEAREST).save(a.out, transparency=0)
    print("wrote %s (from your ROM: do not share it)" % a.out)
