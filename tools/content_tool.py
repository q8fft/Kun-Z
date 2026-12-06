#!/usr/bin/env python3
"""content_tool.py - make, check and pack content for the engine.

  python tools/content_tool.py new DIR KEY          a new pack: one small working example of every kind
  python tools/content_tool.py from TEAM KEY        an original team (00-0C) to change: its heads, faces and drawings;
                                                    s1-sF: the heads of a team of the official sequel
  python tools/content_tool.py check DIR [--with BASE ...]
  python tools/content_tool.py pack DIR OUT.zip [--with BASE ...]

A pack is a folder like content/: teams, shots, moves, kicks, techniques, ai, tactics, stadiums, rules,
balls, tournaments, scenes, music, sounds. Play one, alone or after another (keys of earlier
packs can be used by later ones):

  NekketsuSoccer.exe nekketsu_soccer_j.nes --content content --content DIR

from writes mods/local-KEY, which play.cmd loads: the team as it is, in pictures and a
.team file to change. They come from your own ROM, so the pack is yours alone: git does
not see it, and pack refuses it while it holds the game's drawings.

check loads the pack in the engine itself, so it accepts exactly what the game
accepts, then looks for files nothing reads and for data of the original game:
its bytes, or its 8 x 8 tiles redrawn in a picture. Such files must not be
shared, so pack refuses them. (It finds copies, not imitations.)
"""
import argparse, glob, os, re, subprocess, sys, zipfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools")); import scratch  # noqa: E402,F401  (what this starts ends with it)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.path.join(ROOT, "original", "nekketsu_soccer_j.nes")
EXE = os.environ.get("KUNZ_EXE", os.path.join(ROOT, "build", "headless", "nes_game.exe"))
SEQUEL = glob.glob(os.path.join(ROOT, "Kunio-kun*", "*.nes"))            # the official sequel's ROM, if you put it there
KINDS = {"teams": ".team", "shots": ".shot", "moves": ".move", "kicks": ".kick", "techniques": ".technique", "ai": ".ai", "tactics": ".tactic", "stadiums": ".stadium", "rules": ".rules", "balls": ".ball",
         "tournaments": ".tournament", "scenes": ".scene", "music": ".song", "sounds": ".sound"}
TILE_LIMIT = 4                              # this many of the game's detailed tiles in one picture is a copy

NEW = {
"teams/{k}.team": """# {k} - format: content/teams/README.md
key       = {k}
title     = {k}
base      = 03                  # the original team everything not given comes from
name      = 0A 06 07 08         # name in the team list (kanji glyph codes)
kit       = 0F 30 26 0F 21 26
tactic    = {k}

[player 1]
stamina   = 30
power     = 48                  # his shots are faster than the game's 38
shot      = {k}
shot_step = 03
ai        = {k}
[player 2]
reach     = 06
charge    = {k}
technique = {k}
[player 3]
trap      = 40
kick      = {k}
""",
"shots/{k}.shot": """# {k} - format: engine/shots.h (hex numbers)
key    = {k}
title  = {k}
speed  = 38
sound  = {k}
sprite = 00

[phase 1]                       # rise, then dive at the goal
add    = z 0180
count  = up
until  = count 0C
then   = phase 2 aim_goal speed 10

[phase 2]
add    = z -0180
until  = z_ground
then   = phase 3

[phase 3]
move   = yes

[hit]
launch = 6
""",
"moves/{k}.move": """# {k} - format: content/moves/README.md (decimal numbers)
key    = {k}
title  = {k}
damage = 10
fall   = always
launch = 3
topple = yes
""",
"kicks/{k}.kick": """# {k} - format: content/kicks/README.md (decimal numbers)
key   = {k}
title = {k}
[pass]
way   = air
loft  = 40
[shot]
aim   = keeper
""",
"techniques/{k}.technique": """# {k} - format: content/techniques/README.md (decimal numbers)
key   = {k}
title = {k}
cost  = 4
wait  = 90
cpu   = 40
when  = near 40
[phase]
ticks = 10
pose  = 3
speed = 40
steer = yes
[phase]
ticks  = 8
pose   = 5
strike = 32
move   = {k}
""",
"sounds/{k}.sound": """# {k} - format: content/sounds/README.md: frames, pitch, volume
key      = {k}
title    = {k}
priority = 50

[pulse2]
duty = 50
3 c5 14
3 e5 13
4 g5 11
6 c6 8
""",
"ai/{k}.ai": """# {k} - format: content/ai/README.md
key   = {k}
title = {k}
base  = 0C

[type 04]                       # at the edge of the box: shoot, pass, push on, go wide
chance = 70 20 5 5
""",
"tactics/{k}.tactic": """# {k} - format: content/tactics/README.md
key   = {k}
title = {k}
base  = 0
role4 = mark 1 20 rows 0-3      # stays 20 px goal-side of their first player
role1 = ball 72 -24 rows 1-4    # runs ahead of the ball
""",
"stadiums/{k}.stadium": """# {k} - format: content/stadiums/README.md
key     = {k}
title   = {k}
base    = 2
palette = 17 37 0F 07 07 0F 07
bounce  = 0400
stone   = 0200 00C0 wide
""",
"balls/{k}.ball": """# {k} - format: content/balls/README.md (percent of the game's ball)
key    = {k}
title  = {k}
weight = 60
bounce = 150
""",
"rules/{k}.rules": """# {k} - format: content/rules/README.md
key    = {k}
title  = {k}
period = 1:30
draw   = extra_time
extra  = 0:30
golden_goal = yes
goal      = 3
knockdown = 1
ball      = {k}
""",
"tournaments/{k}.tournament": """# {k} - format: content/tournaments/README.md
key   = {k}
title = {k}
rules = {k}
ending = {k}

[round]
before   = {k}
opponent = {k}
stadium  = {k}
scenes   = 0

[round]                         # the game's final
scenes   = B
""",
"scenes/{k}.scene": """# {k} - format: content/scenes/README.md
key   = {k}
title = {k}

[moment]
colour = 3C80FC
player = {k} 1 at -20 150 to 100 150 pose 1 2 3 2 right
player = 00 1 at 160 150
say    = This is where your story begins!
""",
}


def new(folder, key):
    if not re.fullmatch(r"[a-z0-9_]{1,24}", key): sys.exit("key: 1-24 of a-z 0-9 _")
    if os.path.exists(folder) and os.listdir(folder): sys.exit("%s is not empty" % folder)
    for name, text in NEW.items():
        p = os.path.join(folder, name.format(k=key))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8", newline="\n") as f: f.write(text.replace("{k}", key))
    print("%s: %d files. Try: --content %s --stadium %s --rules %s" % (folder, len(NEW), folder, key, key))
    return 0


TEAM = """# {k} - made from an original team. All keys: content/teams/README.md
# The pictures beside this file come from your ROM: change them as you like, do not share them.
key         = {k}
title       = {k}
display     = {k}
# everything not given here is this original team's
base        = {t}
kit         = {kit}
# a row per player: front left, front right, side
heads       = {k}-heads.png
# a face per player, for the status bar
portraits   = {k}-faces.png
{more}"""
PLAYER = """
[player {n}]
# To redraw all of him, remove the # before frames (`heads` is then not used for him):
# frames    = {k}-{n}.png
# display   = NAME
# stamina   = 30
# power     = 48
"""


def original(team, key, folder):
    if not re.fullmatch(r"[a-z0-9_]{1,24}", key): sys.exit("key: 1-24 of a-z 0-9 _")
    if not re.fullmatch(r"0?[0-9a-cA-C]|[sS][1-9a-fA-F]", team): sys.exit("team: 00 to 0C, or s1 to sF of the sequel")
    later = team[0] in "sS"
    if not os.path.exists(ROM) or later and not SEQUEL: print("no ROM"); return 77
    folder = folder or os.path.join(ROOT, "mods", "local-" + key)
    if os.path.exists(folder) and os.listdir(folder): sys.exit("%s is not empty" % folder)
    import frame_guide
    rom, base, more = open(ROM, "rb").read(), 3 if later else int(team, 16), ""
    kit, heads, faces, frames = frame_guide.original(rom, base)
    if later: heads, hair, faces, frames = frame_guide.sequel(rom, open(SEQUEL[0], "rb").read(), int(team[1], 16))
    teams = os.path.join(folder, "teams")
    os.makedirs(teams)
    if later:
        hair.save(os.path.join(teams, key + "-hair.png"), transparency=0)
        more = "# the hair behind the heads (the other tiles stay the game's)\nsprites     = %s-hair.png\n" % key
    heads.save(os.path.join(teams, key + "-heads.png"), transparency=0)
    faces.save(os.path.join(teams, key + "-faces.png"))
    for i, im in enumerate(frames): im.save(os.path.join(teams, "%s-%d.png" % (key, i + 1)), transparency=0)
    with open(os.path.join(teams, key + ".team"), "w", encoding="utf-8", newline="\n") as f:
        f.write(TEAM.format(k=key, t="%02X" % base, more=more, kit=" ".join("%02X" % v for v in kit)))
        for n in range(1, 7): f.write(PLAYER.format(k=key, n=n))
    print("%s: 1 team, pictures from your ROM (do not share them)" % folder)
    return 0


# ---- the original game's data --------------------------------------------------------

def rom_marks():
    chunks, tiles = set(), set()
    for path in [ROM] + SEQUEL:
        rom = open(path, "rb").read()
        body, chr_rom = rom[16:], rom[16 + rom[4] * 0x4000:]
        chunks |= {body[i:i + 32] for i in range(0, len(body) - 31) if len(set(body[i:i + 32])) >= 14}
        for o in range(0, len(chr_rom) - 15, 16):
            t = tuple(((chr_rom[o + r] >> (7 - c)) & 1) | ((chr_rom[o + r + 8] >> (7 - c)) & 1) << 1 for r in range(8) for c in range(8))
            if detailed(t): tiles.add(shape(t))
    return chunks, tiles


def shape(t):
    """The tile with its colours numbered in order of appearance: recolouring does not hide it."""
    order = {}
    return tuple(order.setdefault(v, len(order)) for v in t)


def detailed(t):
    edges = sum(t[i] != t[i + 1] for i in range(63) if i % 8 != 7) + sum(t[i] != t[i + 8] for i in range(56))
    return len(set(t)) >= 3 and edges >= 30


def rom_data(path, marks):
    chunks, tiles = marks
    b = open(path, "rb").read()
    if any(b[i:i + 32] in chunks for i in range(len(b) - 31)): return "holds bytes of the original game"
    if path.lower().endswith(".png"):
        from PIL import Image
        im = Image.open(path).convert("RGBA")
        w, h = im.size
        px, found = im.load(), set()
        step = 1 if w * h <= 4096 else 8    # tiles need not be in line in a small picture (a sheet of faces)
        for y in range(0, h - 7, step):
            for x in range(0, w - 7, 8):
                t = tuple(px[x + i % 8, y + i // 8] if px[x + i % 8, y + i // 8][3] >= 128 else 0 for i in range(64))
                if detailed(t):
                    if shape(t) in tiles: found.add(shape(t))
        if len(found) >= TILE_LIMIT: return "holds %d tiles of the original game" % len(found)
    return None


# ---- check and pack --------------------------------------------------------------------

def check(folder, base):
    problems = []
    if not os.path.isdir(folder): sys.exit("no folder %s" % folder)
    cmd = [EXE, ROM, "--frames", "2"]
    for d in base + [folder]: cmd += ["--content", d]
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    problems += ["engine: " + l for l in r.stderr.splitlines() if l.strip() and not l.startswith("HR_")]
    if r.returncode and not problems: problems.append("engine: exit code %d" % r.returncode)
    marks, files, named, counts = rom_marks(), [], "", {}
    for d, _, names in os.walk(folder):
        files += [os.path.join(d, n) for n in names if not n.startswith(".")]
    for p in files:
        if p.endswith(tuple(KINDS.values())): named += open(p, encoding="utf-8", errors="replace").read()
    for p in sorted(files):
        rel = os.path.relpath(p, folder).replace(os.sep, "/")
        kind, ext = rel.split("/")[0], os.path.splitext(rel)[1].lower()
        if KINDS.get(kind) == ext: counts[kind] = counts.get(kind, 0) + 1
        elif ext in (".png", ".wav", ".ogg"):
            if os.path.basename(p) not in named: problems.append("%s: no file names this" % rel)
        elif ext not in (".md", ".txt"): problems.append("%s: the engine does not read this here" % rel)
        why = rom_data(p, marks)
        if why: problems.append("%s: %s" % (rel, why))
    for p in problems: print("  " + p)
    print("%s: %s: %s" % (folder, ", ".join("%d %s" % (n, k) for k, n in sorted(counts.items())) or "nothing",
                          "%d problems" % len(problems) if problems else "OK"))
    return problems, sorted(files)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("new"); p.add_argument("dir"); p.add_argument("key")
    p = sub.add_parser("from"); p.add_argument("team"); p.add_argument("key"); p.add_argument("--dir")
    p = sub.add_parser("check"); p.add_argument("dir"); p.add_argument("--with", dest="base", action="append", default=[])
    p = sub.add_parser("pack"); p.add_argument("dir"); p.add_argument("out"); p.add_argument("--with", dest="base", action="append", default=[])
    a = ap.parse_args()
    if a.cmd == "new": return new(a.dir, a.key)
    if a.cmd == "from": return original(a.team, a.key, a.dir)
    if not os.path.exists(ROM): print("no ROM"); return 77
    problems, files = check(a.dir, a.base)
    if problems: return 1
    if a.cmd == "pack":
        top = os.path.basename(os.path.abspath(a.dir))
        with zipfile.ZipFile(a.out, "w", zipfile.ZIP_DEFLATED) as z:
            for f in files: z.write(f, top + "/" + os.path.relpath(f, a.dir).replace(os.sep, "/"))
        print("%s: %d files, %d bytes" % (a.out, len(files), os.path.getsize(a.out)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
