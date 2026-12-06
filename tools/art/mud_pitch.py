#!/usr/bin/env python3
"""mud_pitch.py - draws content/stadiums/mud-pitch.png.

Original art for the content stadium `mud` (drawn for Kun-Z; nothing is taken
from the ROM). A pitch picture is 1024 x 480 in pitch coordinates: image x =
pitch x, image y = 480 - pitch y (content/stadiums/README.md). The markings
follow the game's field, because its rules use it; the puddles lie on the
stones of mud.stadium, read from that file, so the hazards can be seen. The
goals are left transparent: the game's own goals and nets show there.
Colours are the runtime's own NES colours (tools/art/nes_palette.py).

    python tools/art/mud_pitch.py [OUT.png]
"""
import math, os, random, re, sys
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from nes_palette import PALETTE

ST = os.path.join(HERE, "..", "..", "content", "stadiums")
W, H = 1024, 480
MIRROR = 1025                                   # left x + right x of the field's markings
rgb = lambda v: tuple(PALETTE[v]) if not isinstance(PALETTE[v], int) else (PALETTE[v] >> 16 & 255, PALETTE[v] >> 8 & 255, PALETTE[v] & 255)
MUD, DARK, LIGHT, LINE, WATER, SHINE, WEED, WEED2 = (rgb(v) + (255,) for v in (0x17, 0x07, 0x27, 0x37, 0x0C, 0x1C, 0x09, 0x18))


def goal_line(y): return 157 - (y - 113) * 0.12    # the left one; the right is its mirror


def puddle(d, x, y, rx, ry):
    d.ellipse((x - rx - 2, y - ry - 1, x + rx + 2, y + ry + 2), fill=DARK)
    d.ellipse((x - rx, y - ry, x + rx, y + ry), fill=WATER)
    d.arc((x - rx + 3, y - ry + 2, x + rx - 5, y + ry - 1), 190, 300, fill=SHINE)


def main():
    rnd = random.Random(4)
    im = Image.new("RGBA", (W, H), MUD)
    d = ImageDraw.Draw(im)
    for _ in range(900):                            # trampled clods
        x, y = rnd.randrange(W), rnd.randrange(H)
        d.line((x, y, x + rnd.randint(1, 4), y), fill=rnd.choice((DARK, DARK, LIGHT)))
    for y0 in (150, 205, 300, 352):                 # cart tracks across the field
        for x in range(W):
            y = y0 + int(6 * math.sin(x / 61 + y0))
            if (x // 5) % 3: im.putpixel((x, y), DARK); im.putpixel((x, y + 7), DARK)
    for _ in range(5200):                           # weeds outside the touchlines
        x, y = rnd.randrange(W), rnd.choice((rnd.randrange(60, 108), rnd.randrange(417, H)))
        d.line((x, y, x + rnd.choice((-1, 0, 1)), y - rnd.randint(2, 4)), fill=rnd.choice((WEED, WEED2)))

    def line(pts, w=2):                             # chalk on mud: worn in places; and its mirror
        for side in (False, True):
            p = [(MIRROR - x, y) if side else (x, y) for x, y in pts]
            d.line(p, fill=LINE, width=w)
    line([(goal_line(113), 113), (512, 113)]); line([(goal_line(410), 410), (512, 410)])
    line([(goal_line(113), 113), (goal_line(410), 410)])
    d.line((512, 113, 512, 410), fill=LINE, width=3)
    d.ellipse((481, 218, 543, 278), outline=LINE, width=2)
    line([(147, 193), (226, 193), (210, 322), (132, 322)]); line([(144, 217), (187, 217), (178, 290), (135, 290)])
    for box, a0, a1 in (((190, 217, 255, 279), -83, 97), ((1025 - 255, 217, 1025 - 190, 279), 83, 263)): d.arc(box, a0, a1, fill=LINE, width=2)
    for _ in range(1500):
        x, y = rnd.randrange(W), rnd.randrange(105, 415)
        if im.getpixel((x, y)) == LINE: d.point((x, y), fill=MUD)

    for l in open(os.path.join(ST, "mud.stadium"), encoding="utf-8"):
        m = re.match(r"stone\s*=\s*(\w+)\s+(\w+)(\s+wide)?", l)
        if m: puddle(d, int(m[1], 16) + (8 if m[3] else 4), H - 4 - int(m[2], 16), 15 if m[3] else 9, 5)

    goal = [(109, 166), (144, 166), (141, 227), (135, 228), (133, 296), (90, 296), (100, 226)]   # the game's goal shows
    for g in (goal, [(MIRROR - x, y) for x, y in goal]): d.polygon(g, fill=(0, 0, 0, 0))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ST, "mud-pitch.png")
    im.save(out, optimize=True)
    print(out, os.path.getsize(out))


if __name__ == "__main__":
    main()
