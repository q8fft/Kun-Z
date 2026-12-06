#!/usr/bin/env python3
"""fukumoto_faces.py - draws content/teams/fukumoto-faces.png.

The six players' faces for the status bar (`portraits`, content/teams/README.md:
16 x 21 pixels each), made from their heads in fukumoto_heads.py: the same head seen
closer, over a shirt. Nothing is taken from the ROM.

    python tools/art/fukumoto_faces.py [OUT.png]
"""
import os, sys
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fukumoto_heads import COMMON, PLAYERS
from nes_palette import PALETTE

SKY, SHIRT = 0x2C, 0x27                     # behind them; the kit's orange
BODY = ["....KKSSSSKK....", "..KKTTTSSTTTKK..", ".KTTTTTTTTTTTTK."]


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "content", "teams", "fukumoto-faces.png")
    img = Image.new("RGB", (16, 21 * len(PLAYERS)), PALETTE[SKY])
    for j, (cols, front, _) in enumerate(PLAYERS):
        rows = [" " * 16] * 2 + [r for r in front for _ in (0, 1)] + BODY
        for y, row in enumerate(rows):
            for x, c in enumerate(row):
                v = dict(COMMON, T=SHIRT, **cols).get(c)
                if v is not None: img.putpixel((min(x + (y < 18), 15), 21 * j + y), PALETTE[v])
    img.save(out)
    print(out)


if __name__ == "__main__":
    main()
