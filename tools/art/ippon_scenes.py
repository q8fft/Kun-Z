#!/usr/bin/env python3
"""ippon_scenes.py - draws the backgrounds of the Ippon pack's story (original art).

  python tools/art/ippon_scenes.py      -> mods/ippon/scenes/sunset.png, school.png, night.png, crowd.png
512 x 360 and wider: two picture pixels per NES pixel (detail = 2), above the words.
"""
import os, random
from PIL import Image, ImageDraw

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "mods", "ippon", "scenes")


def bands(w, h, colours):
    """A sky in flat bands whose edges are dithered, as the console's would be."""
    im = Image.new("RGBA", (w, h))
    px, n = im.load(), len(colours)
    for y in range(h):
        at = y / h * n
        for x in range(w):
            i = int(at) + (at % 1 > 0.7 and (x // 2 + y // 2) % 2 == 0)
            px[x, y] = colours[min(i, n - 1)]
    return im


def sunset():
    im = bands(512, 480, [(60, 30, 90), (120, 40, 100), (190, 60, 80), (240, 110, 60), (255, 170, 70), (255, 210, 120)])
    d = ImageDraw.Draw(im)
    d.ellipse((330, 170, 430, 270), fill=(255, 235, 170))
    for y in range(225, 270, 12): d.rectangle((330, y, 430, y + 3), fill=(255, 170, 70))
    return im


def school():
    """The roof they meet on and the town behind it, wide enough to slide by."""
    im = Image.new("RGBA", (700, 480))
    d = ImageDraw.Draw(im)
    rnd = random.Random(4)
    x = 0
    while x < 700:
        w, h = rnd.randrange(40, 90), rnd.randrange(40, 130)
        d.rectangle((x, 280 - h, x + w, 300), fill=(44, 26, 60))
        for wy in range(290 - h, 280, 18):
            for wx in range(x + 8, x + w - 10, 16):
                if rnd.random() < 0.4: d.rectangle((wx, wy, wx + 5, wy + 7), fill=(255, 220, 120))
        x += w + rnd.randrange(0, 12)
    for fx in range(0, 700, 24): d.rectangle((fx, 240, fx + 3, 300), fill=(90, 90, 110))
    for fy in (240, 262, 284): d.rectangle((0, fy, 700, fy + 2), fill=(120, 120, 140))
    d.rectangle((0, 300, 700, 480), fill=(130, 110, 100))
    for y in range(300, 480, 20):
        d.line((0, y, 700, y), fill=(105, 88, 84), width=2)
        for bx in range((y // 20 % 2) * 24, 700, 48): d.line((bx, y, bx, y + 20), fill=(105, 88, 84), width=2)
    return im


def night():
    im = bands(512, 480, [(8, 8, 32), (12, 14, 52), (20, 24, 80), (34, 40, 110)])
    d = ImageDraw.Draw(im)
    rnd = random.Random(9)
    for _ in range(90):
        x, y = rnd.randrange(0, 512, 2), rnd.randrange(0, 200, 2)
        d.rectangle((x, y, x + 1, y + 1), fill=(255, 255, rnd.choice((160, 255))))
    for x in (40, 440):                                 # floodlights
        d.rectangle((x + 12, 70, x + 18, 260), fill=(90, 90, 110))
        d.rectangle((x, 50, x + 30, 74), fill=(255, 255, 210))
    d.rectangle((0, 300, 512, 480), fill=(20, 110, 50))
    for y in range(300, 480, 40): d.rectangle((0, y, 512, y + 19), fill=(28, 130, 60))
    d.rectangle((0, 304, 512, 308), fill=(240, 240, 240))
    return im


def crowd():
    """Two pictures side by side: the stand jumps."""
    im = Image.new("RGBA", (1024, 80))
    d = ImageDraw.Draw(im)
    for step in range(2):
        rnd = random.Random(2)
        for row in range(3):
            for x in range(0, 512, 20):
                up = 8 if rnd.random() < 0.5 == (step == 0) else 0
                c = rnd.choice(((220, 60, 50), (240, 240, 240), (60, 90, 200), (250, 200, 60)))
                X, Y = 512 * step + x + 10 * (row % 2), 12 + 20 * row - up
                if X + 16 > 512 * (step + 1): continue
                d.rectangle((X + 3, Y + 12, X + 14, Y + 34), fill=c)
                d.rectangle((X + 4, Y, X + 13, Y + 11), fill=(250, 180, 130))
                d.rectangle((X + 3, Y - 3, X + 14, Y + 2), fill=(20, 20, 20))
    return im


for name, draw in (("sunset", sunset), ("school", school), ("night", night), ("crowd", crowd)):
    draw().save(os.path.join(OUT, name + ".png"), optimize=True)
