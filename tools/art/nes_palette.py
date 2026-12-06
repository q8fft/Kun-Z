"""nes_palette.py - the 64 NES colours as the runtime shows them.

An independent Python port of the 2C02 NTSC decode in
third_party/nesrecomp/runner/cyc/hw_palette.c (emphasis off): measured
voltage levels, 12 samples per colour cycle, YUV to RGB. Art tools use it to
draw in exactly the colours the game shows, and checks use it to know which
NES colour an art pixel snaps to.
"""
import math

LOW = (0.350, 0.518, 0.962, 1.550)
HIGH = (1.094, 1.506, 1.962, 1.962)
BLACK, WHITE = 0.518, 1.962


def _byte(c):
    return 0 if c <= 0 else 255 if c >= 1 else int(c * 255.0 + 0.5)


def colour(value):
    """(r, g, b) of NES colour value 0-63."""
    hue, level = value & 0x0F, (value >> 4) & 3
    if hue > 13:
        level = 1
    low, high = LOW[level], HIGH[level]
    if hue == 0:
        low = high
    if hue > 12:
        high = low
    y = u = v = 0.0
    for p in range(12):
        s = high if (hue + p) % 12 < 6 else low
        s = (s - BLACK) / (WHITE - BLACK)
        a = math.pi * (p - 0.5) / 6.0
        y += s; u += s * math.cos(a); v -= s * math.sin(a)
    y /= 12.0; u *= 2.0 / 12.0; v *= 2.0 / 12.0
    return (_byte(y + 1.140 * v), _byte(y - 0.395 * u - 0.581 * v), _byte(y + 2.032 * u))


PALETTE = [colour(v) for v in range(64)]

# Values art may snap to: $0D (blacker than black) and the duplicate blacks
# $xE / $1F-$3F are left out, so black is always $0F.
USABLE = [v for v in range(64) if v != 0x0D and (v & 0x0F) < 0x0E or v == 0x0F]


def snap(rgb):
    """The NES value an art pixel shows as: the nearest usable colour (squared
    RGB distance; the lowest value on a tie), as recomp/extras/team_art.c does."""
    best = None
    for v in USABLE:
        p = PALETTE[v]
        d = sum((a - b) ** 2 for a, b in zip(p, rgb))
        if best is None or d < best[0]:
            best = (d, v)
    return best[1]
