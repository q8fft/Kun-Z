#!/usr/bin/env python3
"""facts.py GENERATED OUT - what a program that is given away without the game still knows of it.

    facts.inc   where the engine's hooks are (game.toml) and the hashes that tell the right cartridge (native.c)
    build.h     how the player's computer compiles his own cartridge, and a name for this way of doing it: compiled
                parts made by another version are not used (native.c, launcher.c)

No code and no data of the game."""
import glob, hashlib, os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RUNNER = os.path.join(ROOT, "third_party", "nesrecomp", "runner")
FLAGS = ("--target=x86_64-pc-windows-msvc -O1 -ffreestanding -fno-asynchronous-unwind-tables -fno-stack-protector -mno-stack-arg-probe -w "
         "-DNESRECOMP_DEBUG_RINGS=0 -DNESRECOMP_ENABLE_MODS=1 -DNESRECOMP_NATIVE_INTERVALS=1 -DNESRECOMP_NATIVE_WAIT_LOOPS=1 "
         "-DNESRECOMP_PPU_HLE=1 -DNESRECOMP_PPU_NATIVE=1")


def write(path, text):
    if not os.path.exists(path) or open(path, encoding="utf-8").read() != text:
        open(path, "w", encoding="utf-8", newline="\n").write(text)


def main(generated, out):
    text = open(os.path.join(generated, "game_cyc.c"), encoding="utf-8").read()
    sites = re.findall(r'^    (\{ "[\w.-]+", 0x[0-9A-F]+, \d+, 0x[0-9A-F]+u \},)$', text, re.M)
    count = int(re.search(r"cyc_native_hook_site_count = (\d+)u", text)[1])
    assert len(sites) == count, (len(sites), count)
    inc = "const CycHookSite cyc_native_hook_sites[%d] = {\n    %s\n};\nconst uint32_t cyc_native_hook_site_count = %d;\n" % (count, "\n    ".join(sites), count)
    for name in ("prg", "cart"):
        inc += "const uint32_t cyc_native_%s_hash = %su;\n" % (name, re.search(r"cyc_native_%s_hash = (0x[0-9A-F]+)u" % name, text)[1])
    h = hashlib.sha256(FLAGS.encode())
    for f in sorted(glob.glob(os.path.join(generated, "*.c")) + glob.glob(os.path.join(RUNNER, "cyc", "*.h")) + glob.glob(os.path.join(RUNNER, "include", "*.h"))):
        h.update(open(f, "rb").read())
    sha = re.search(r'headerless_sha1\s*=\s*"(\w{40})"', open(os.path.join(ROOT, "original", "rom.toml"), encoding="utf-8").read())
    os.makedirs(out, exist_ok=True)
    write(os.path.join(out, "facts.inc"), inc)
    write(os.path.join(out, "build.h"), '#define KUNZ_BUILD "%s"\n#define KUNZ_ROM_SHA1 "%s"\n#define KUNZ_FLAGS "%s"\n' % (h.hexdigest()[:12], sha[1].lower(), FLAGS))


if __name__ == "__main__": main(*sys.argv[1:])
