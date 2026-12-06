#!/usr/bin/env python3
"""fukumoto_heads.py - draws content/teams/fukumoto-heads.png.

Original head art for the six players of the content team 福本学園 (drawn
for Kun-Z; nothing is taken from the ROM). Layout of a heads sheet
(content/teams/README.md, "Player art"): 24 x 48 pixels, one row of three
8 x 8 cells per player: front head left half, front head right half, side
head (facing left; the game mirrors it). Transparent pixels show what is
behind. Colours are written in the runtime's own NES colours
(tools/art/nes_palette.py), so they show exactly as drawn.

    python tools/art/fukumoto_heads.py [OUT.png]
"""
import os, sys
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nes_palette import PALETTE

# Symbols: . transparent, S skin, K black, W white, H hair, B band / cap.
PLAYERS = [
    # 1 いかずち: spiky black hair
    (dict(H=0x0F), [
        "..H..H..H..H....", ".HHHHHHHHHHHH...", "HHHHHHHHHHHHHH..", "HHSSSSSSSSSSHH..",
        ".HSKWSSSSKWSH...", ".HSSSSSSSSSSH...", "..SSSSKKSSSS....", "...SSSSSSSS.....",
    ], ["..H.H.H.", ".HHHHHHH", "HHHHHHHH", "SSSHHHHH", "KWSSSHHH", "SSSSSHH.", "SKSSSS..", ".SSSSS.."]),
    # 2 ばんどう: brown hair, red headband
    (dict(H=0x07, B=0x16), [
        "...HHHHHHHH.....", "..HHHHHHHHHH....", ".BBBBBBBBBBBBB..", ".HSSSSSSSSSSHBB.",
        ".SSKWSSSSKWSS...", ".SSSSSSSSSSSS...", "..SSSSKKSSSS....", "...SSSSSSSS.....",
    ], ["..HHHHH.", ".HHHHHHH", "BBBBBBBB", "SSSHHHHB", "KWSSHHHB", "SSSSSHH.", "SKSSSS..", ".SSSSS.."]),
    # 3 てつお: grey buzz cut
    (dict(H=0x00), [
        "................", "...HHHHHHHH.....", "..HHHHHHHHHH....", ".HSSSSSSSSSSH...",
        ".SSKKSSSSKKSS...", ".SSSSSSSSSSSS...", "..SSSKKKKSSS....", "...SSSSSSSS.....",
    ], ["........", "..HHHHH.", ".HHHHHHH", "SSSSHHHH", "KKSSSHHH", "SSSSSSH.", "KKSSSS..", ".SSSSS.."]),
    # 4 ぽんた: round orange-brown afro
    (dict(H=0x17), [
        "..HHHHHHHHHH....", ".HHHHHHHHHHHH...", "HHHHHHHHHHHHHH..", "HHSSSSSSSSSSHH..",
        "HHSKWSSSSKWSHH..", ".HSSSSSSSSSSH...", "..SSSSKKSSSS....", "...SSSSSSSS.....",
    ], ["..HHHHH.", ".HHHHHHH", "HHHHHHHH", "SSSHHHHH", "KWSSHHHH", "SSSSSHHH", "SKSSSSH.", ".SSSSS.."]),
    # 5 しんじ: long blond hair
    (dict(H=0x38), [
        "...HHHHHHHH.....", "..HHHHHHHHHH....", ".HHHHHHHHHHHH...", ".HHSSSSSSSSHH...",
        ".HSKWSSSSKWSH...", ".HSSSSSSSSSSH...", ".HSSSSKKSSSSH...", ".H.SSSSSSSS.H...",
    ], ["..HHHHH.", ".HHHHHHH", "HHHHHHHH", "SSSHHHHH", "KWSSHHHH", "SSSSSHHH", "SKSSSHHH", ".SSSSHH."]),
    # 6 まもる: keeper, blue cap over black hair
    (dict(H=0x0F, B=0x11), [
        "...BBBBBBBB.....", "..BBBBBBBBBB....", ".BBBBBBBBBBBB...", "BBBBBBBBBBBBBB..",
        ".SSKWSSSSKWSS...", ".SSSSSSSSSSSS...", "..SSSSKKSSSS....", "...SSSSSSSS.....",
    ], ["..BBBBB.", ".BBBBBBB", ".BBBBBBB", "BBBBBBBB", "KWSSHHHH", "SSSSSHH.", "SKSSSS..", ".SSSSS.."]),
]
COMMON = dict(S=0x26, K=0x0F, W=0x30)   # skin, black, white: the kits' own


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "content", "teams", "fukumoto-heads.png")
    img = Image.new("RGBA", (24, 48), (0, 0, 0, 0))
    for j, (cols, front, side) in enumerate(PLAYERS):
        cols = dict(COMMON, **cols)
        assert len(front) == 8 and all(len(r) == 16 for r in front), j
        assert len(side) == 8 and all(len(r) == 8 for r in side), j
        for y in range(8):
            row = front[y] + side[y]
            for x, ch in enumerate(row):
                if ch != ".":
                    img.putpixel((x, 8 * j + y), PALETTE[cols[ch]] + (255,))
    img.save(out)
    print("wrote", out)


if __name__ == "__main__":
    main()
