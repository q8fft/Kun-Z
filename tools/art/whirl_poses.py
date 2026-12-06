#!/usr/bin/env python3
"""whirl_poses.py - draws content/techniques/whirl.png: a player spun into a whirlwind.

Five rows (the phases of whirl.technique), four steps each, cells of 64 pixels; his
soles are at row 36 of a cell. Only NES colours, in the game's thick outlines.
"""
import math, os
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CELL, SOLE, STEPS, PHASES = 64, 36, 4, 5
CLEAR, INK, KIT, SKIN, WIND, DUST = range(6)
# palette entries 1-3 are the colours of the player's own kit
RGB = [(255, 0, 255), (10, 0, 1), (10, 0, 2), (10, 0, 3), (236, 238, 236), (152, 150, 152)]


def cell(px, ox, oy, phase, step):
    turn = step / STEPS * 2 * math.pi
    size = (0.6, 1.0, 1.15, 1.15, 0.7)[phase]
    top = SOLE - int(34 * size)
    for y in range(top, SOLE):
        up = (SOLE - y) / (34 * size)                           # 0 at the ground, 1 at the top
        half = (2 + 11 * up ** 0.8) * size
        mid = CELL / 2 + math.sin(turn + up * 5) * 2.2 * (1 - 0.4 * up)
        for x in range(int(mid - half), int(mid + half) + 1):
            u = (x - mid) / half
            band = math.sin(up * 17 + turn * 2 + u * 1.3)       # ribbons of wind, kit and face going round
            c = INK if abs(u) > 1 - 1.4 / half or y == top else WIND if band > 0.45 else KIT if band > -0.35 else SKIN if up > 0.6 else DUST
            px[ox + x, oy + y] = c
    for i in range(5):                                          # dust thrown out at the ground
        a = turn + i * 2 * math.pi / 5
        x, y = int(CELL / 2 + math.cos(a) * 13 * size), int(SOLE - 2 + math.sin(a) * 2)
        for dx, dy in ((0, 0), (1, 0), (0, -1)): px[ox + x + dx, oy + y + dy] = DUST


im = Image.new("P", (CELL * STEPS, CELL * PHASES), CLEAR)
im.putpalette([v for c in RGB for v in c] + [0] * (768 - 3 * len(RGB)))
p = im.load()
for ph in range(PHASES):
    for st in range(STEPS): cell(p, st * CELL, ph * CELL, ph, st)
im.save(os.path.join(ROOT, "content", "techniques", "whirl.png"), transparency=0)
