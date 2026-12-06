#!/usr/bin/env python3
"""package.py - Kun-Z as it is given away: a folder and its zip, without any part of the game.

    package.py [--no-build] [--no-zip]      -> package/Kun-Z/, package/Kun-Z.zip

Needs build/release (tools/build.ps1 -Release, run by this script unless --no-build) and an LLVM folder with
bin/clang.exe and bin/libwinpthread-1.dll (KUNZ_LLVM, else the newest Android NDK under %LOCALAPPDATA%): the package
compiles the player's own copy on the player's computer. Your own copy of the game must be at original/ (BUILDING.md).

    Kun-Z.exe   the launcher (recomp/release/launcher.c)      engine/     the program, without the game's code
    studio/     its pages            content/, mods/          what is tracked by git, so the project's own
    compiler/   NESRecomp and clang, with one header that holds all the compiled code needs
    licenses/   the terms of everything inside

Then the package is searched (scan): no 16 bytes in a row of either cartridge, in any file or picture, and nothing that tells who built it.
The package and the zip are yours to check before you share them; the program may not be sold (licenses/).
"""
import glob, io, os, re, shutil, subprocess, sys, zipfile
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME = False
NAME = "Kun-Z"
BUILD, OUT = os.path.join(ROOT, "build", "release"), os.path.join(ROOT, "package", NAME)
ZIP = os.path.join(ROOT, "package", NAME + ".zip")
NES = os.path.join(ROOT, "third_party", "nesrecomp")
NDK = os.environ.get("KUNZ_LLVM") or (sorted(glob.glob(os.path.expandvars(r"%LOCALAPPDATA%\Android\Sdk\ndk\*\toolchains\llvm\prebuilt\windows-x86_64"))) or [""])[-1]
RUN = 16
ADDRESSES = bytes.fromhex("72a49ba4cba4a7a555a6a7a6ffa756a8")                   # engine/ball.c: where eight of the game's routines begin, not what they are
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import facts  # noqa: E402
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools")); import scratch  # noqa: E402,F401  (what this starts ends with it)


def copy(source, *to):
    path = os.path.join(OUT, *to)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    shutil.copyfile(source, path)


def assemble():
    shutil.rmtree(OUT, ignore_errors=True)
    assert "game_cyc" not in open(os.path.join(BUILD, "build.ninja"), encoding="utf-8").read(), "the program would hold the game's code"
    copy(os.path.join(BUILD, NAME + ".exe"), NAME + ".exe")
    copy(os.path.join(BUILD, "nes_game.exe"), "engine", "NekketsuSoccer.exe")
    for dll in glob.glob(os.path.join(BUILD, "*.dll")): copy(dll, "engine", os.path.basename(dll))
    for f in subprocess.run(["git", "ls-files", "-z", "studio", "content", "mods"], cwd=ROOT, capture_output=True, check=True).stdout.decode().split("\0"):
        if f and not f.endswith(".gitkeep"): copy(os.path.join(ROOT, f), f)
    copy(os.path.join(BUILD, "nesrecomp-host", "NESRecomp.exe"), "compiler", "NESRecomp.exe")
    copy(os.path.join(BUILD, "vcruntime140.dll"), "compiler", "vcruntime140.dll")
    for f in ("clang.exe", "libwinpthread-1.dll"): copy(os.path.join(NDK, "bin", f), "compiler", f)
    for f in ("game.toml", "cycle_seeds.txt"): copy(os.path.join(ROOT, "recomp", f), "compiler", f)
    stubs = os.path.join(BUILD, "stubs")
    os.makedirs(stubs, exist_ok=True)
    for h, text in (("stdio.h", "typedef struct FILE FILE;\n"), ("stdlib.h", ""), ("string.h", "void *memcpy(void *, const void *, __SIZE_TYPE__);\nvoid *memset(void *, int, __SIZE_TYPE__);\n")):
        open(os.path.join(stubs, h), "w").write("#pragma once\n#include <stddef.h>\n" + text)
    runner = os.path.join(NES, "runner")
    subprocess.run([os.path.join(NDK, "bin", "clang.exe")] + facts.FLAGS.split() + ["-I" + stubs] + ["-I" + d for d in (os.path.join(runner, "cyc"), os.path.join(runner, "include"), os.path.join(NES, "common"))]
                   + ["-E", "-P", "-dD", os.path.join(runner, "cyc", "cyc_recomp.h"), "-o", os.path.join(OUT, "compiler", "cyc_recomp.h")], check=True)
    here = os.path.join(ROOT, "tools", "release", "package")
    copy(os.path.join(here, "README.txt"), "README.txt")
    for f in os.listdir(os.path.join(here, "licenses")): copy(os.path.join(here, "licenses", f), "licenses", f)
    copy(os.path.join(ROOT, "LICENSE"), "licenses", "kun-z.txt")
    cores = os.path.join(NES, "external", "shared-cores")
    for source, name in ((os.path.join(NES, "LICENSE"), "nesrecomp.txt"), (os.path.join(NES, "PERMISSIONS.md"), "nesrecomp-permissions.md"), (os.path.join(runner, "cyc", "LICENSE.TriCNES"), "tricnes.txt"),
                         (os.path.join(runner, "cyc", "vendor", "emu2413", "LICENSE"), "emu2413.txt"), (os.path.join(cores, "recomp-persistence-core", "third_party", "zlib", "LICENSE"), "zlib.txt"),
                         (os.path.join(runner, "external", "SDL2", "COPYING.txt"), "sdl2.txt"), (os.path.join(NDK, "NOTICE"), "llvm.txt")): copy(source, "licenses", name)
    with open(os.path.join(OUT, "licenses", "shared-cores.txt"), "w", encoding="utf-8") as f:
        for core in ("audio", "diagnostics", "input", "mod", "persistence", "presentation"):
            d = os.path.join(cores, "recomp-%s-core" % core)
            for t in [os.path.join(d, "LICENSE"), os.path.join(d, "LICENSE-SCOPE.md")] + sorted(glob.glob(os.path.join(d, "LICENSES", "*MIT*"))):
                f.write("==== recomp-%s-core: %s ====\n\n%s\n\n" % (core, os.path.basename(t), open(t, encoding="utf-8").read()))


# ---- the search ----

def grams(b, step=1):                                                           # every 8 bytes in a row, as a number
    a = np.frombuffer(b, np.uint8)
    if len(a) < 8: return np.zeros(0, np.uint64)
    return np.lib.stride_tricks.sliding_window_view(a, 8)[::step].copy().view(np.uint64).ravel()


def known():
    """The cartridges' data, where it is more than a few repeated values."""
    out = []
    for f in [os.path.join(ROOT, "original", "nekketsu_soccer_j.nes")] + glob.glob(os.path.join(ROOT, "Kunio-kun*", "*.nes")):
        out.append(open(f, "rb").read()[16:])
    return out


def rich(b):                                                                   # not a few repeated values, not plain counting
    return len(set(b)) >= 7 and not any(len(set(b[i] - b[i - d] & 255 for i in range(k + d, len(b), w))) == 1 and (w == 1 or len(set(b[k ^ 1::2])) == 1) for d, w, k in ((1, 1, 0), (2, 2, 0), (2, 2, 1)))


def leaks(data, roms):
    """(offset, length) of each long enough piece of a cartridge in data."""
    mine, out = grams(data), []
    for rom, table in roms:
        at = np.flatnonzero(np.isin(mine, table))
        runs = np.split(at, np.flatnonzero(np.diff(at) > 1) + 1) if len(at) else []
        for r in runs:
            n = len(r) + 7
            if n < RUN: continue
            for i in range(int(r[0]), int(r[0]) + n - RUN + 1):                 # the same 8s in a row need not be one piece
                piece = data[i:i + RUN]
                if rich(piece) and piece in rom: out.append((i, piece.hex())); break
    return out


def scan(folder=OUT):
    from PIL import Image
    roms = [(r, np.unique(grams(r))) for r in known()]
    bad, count = [], 0
    private = rb"(?!)"
    others = {"clang.exe", "llvm.txt", "SDL2.dll", "libwinpthread-1.dll"}                     # made by others, long before
    who = [w.encode() for w in {os.environ.get("USERNAME", ""), *subprocess.run(["git", "config", "user.email"], cwd=ROOT, capture_output=True, text=True).stdout.split()} if len(w) > 3]
    for path in sorted(glob.glob(folder + "/**/*", recursive=True)):
        name = os.path.basename(path)
        if path.startswith(os.path.join(folder, "game")): continue                  # the player's own, once he has chosen it (the package is made without)
        if os.path.isdir(path) or name in others or re.match(r"(msvcp|vcruntime|concrt)140", name): continue
        data = open(path, "rb").read().replace(ADDRESSES, bytes(16))
        count += 1
        for w in who:
            if w.lower() in data.lower() or w.decode().encode("utf-16le") in data: bad.append("%s: tells who built it" % name)
        for m in {m[0] for t in (data, data.replace(b"\0", b"")) for m in re.finditer(private, t, re.I)}: bad.append("%s: says %r" % (name, m))
        for at, piece in leaks(data, roms): bad.append("%s: at %X, a piece of a cartridge" % (os.path.relpath(path, folder), at))
        if name.endswith(".png"):                                               # a drawing of the game is a pattern table again
            px = np.array(Image.open(io.BytesIO(data)).convert("RGB").quantize(64).convert("L"))
            bad += tiles(px, roms, os.path.relpath(path, folder))
        if name.endswith((".nes", ".fds", ".o")): bad.append(name + ": does not belong here")
    return count, bad


def tiles(px, roms, name):
    """Drawings that are the cartridge's own: 8x8 squares, anywhere on a grid of 8, that only change its colours."""
    chrs, hit, seen = [roms[0][0][0x20000:]], 0, 0
    if not hasattr(tiles, "known"):
        t = np.frombuffer(chrs[0], np.uint8).reshape(-1, 16)
        bits = np.unpackbits(t, axis=1).reshape(-1, 2, 64)
        tiles.known = {shape(v) for v in bits[:, 0] + 2 * bits[:, 1]} - {None}
    h, w = px.shape
    for y in range(0, h - 7, 8):
        for x in range(0, w - 7, 8):
            s = shape(px[y:y + 8, x:x + 8].ravel())
            if s is None: continue
            seen += 1
            hit += s in tiles.known
    return ["%s: %d of its %d squares are drawings of the game" % (name, hit, seen)] if hit > max(2, seen // 20) else []


def shape(v):
    """The square without its colours; None if there is next to nothing in it, or only straight stripes: the edge of anything."""
    values, first, back, count = np.unique(v, return_index=True, return_inverse=True, return_counts=True)
    if len(values) < 3 or len(values) > 4 or count.max() > 48: return None
    if (v.reshape(8, 8) == v[:8]).all() or (v.reshape(8, 8).T == v[::8]).all(): return None
    order = np.argsort(np.argsort(first))
    return bytes(order[back].astype(np.uint8))


def main():
    if "--no-build" not in sys.argv:
        subprocess.run(["powershell", "-NoProfile", "-File", os.path.join(ROOT, "tools", "build.ps1"), "-Release", "-Jobs", "3"], check=True, stdout=subprocess.DEVNULL)
    if not os.path.exists(os.path.join(NDK, "bin", "clang.exe")): sys.exit("no clang: set KUNZ_LLVM to an LLVM folder")
    assemble()
    count, bad = scan()
    print("\n".join(bad) or "%d files searched: nothing of the game, nothing of the builder" % count)
    if bad: sys.exit(1)
    if "--no-zip" not in sys.argv:
        os.makedirs(os.path.dirname(ZIP), exist_ok=True)
        with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for f in sorted(glob.glob(OUT + "/**/*", recursive=True)):
                if os.path.isfile(f): z.write(f, os.path.join(NAME, os.path.relpath(f, OUT)))
        print("%s: %.0f MB" % (ZIP, os.path.getsize(ZIP) / 1e6))


if __name__ == "__main__": main()
