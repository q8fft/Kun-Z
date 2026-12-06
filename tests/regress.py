#!/usr/bin/env python3
"""regress.py — behavioural regression gate for the recompiled build.

For each route in tests/routes/ and tests/routes-mod/, runs the headless
build with --hash-out and --ram-init zeros, then:
  1. compares the per-frame hash file against tests/golden/<route>.sha256
     (SHA-256 of the whole hash file: trace, memory, registers, hardware);
  2. with --diff-interp, also runs --interp-only for the first N frames and
     requires byte-identical per-frame hashes (native == interpreter).

Usage:
  regress.py [--exe PATH] [--frames N] [--diff-interp N] [--update]
--update rewrites the golden files (only after a reviewed, intended change).
Golden files hold hashes only; no ROM data enters the repository.
A route's first line may be `#! args: ...`: extra command-line options (mod
routes in tests/routes-mod/, e.g. --teams content/teams).
"""
import argparse, hashlib, os, shutil, subprocess, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools")); import scratch  # noqa: E402,F401  (what this starts ends with it)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.path.join(ROOT, "original", "nekketsu_soccer_j.nes")
EXE = os.environ.get("KUNZ_EXE", os.path.join(ROOT, "build", "headless", "nes_game.exe"))
ROUTES = os.path.join(ROOT, "tests", "routes")
MOD_ROUTES = os.path.join(ROOT, "tests", "routes-mod")
GOLDEN = os.path.join(ROOT, "tests", "golden")

def route_args(route):
    first = open(route).readline()
    return [os.path.join(ROOT, x) if x.startswith(("content/", "tests/")) else x
            for x in first[len("#! args:"):].split()] if first.startswith("#! args:") else []

def run(exe, route, frames, out, interp=False):
    cmd = [exe, ROM, "--frames", str(frames), "--ram-init", "zeros", "--input", route, "--hash-out", out]
    cmd += route_args(route)
    if interp:
        cmd.append("--interp-only")
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("run failed (%d): %s\n%s" % (r.returncode, " ".join(cmd), r.stderr[-2000:]))
    return open(out, "rb").read()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=EXE); ap.add_argument("--frames", type=int, default=6000)
    ap.add_argument("--diff-interp", type=int, default=0); ap.add_argument("--update", action="store_true")
    ap.add_argument("--routes", default="", help="comma-separated route names (default: all)")
    a = ap.parse_args()
    os.makedirs(GOLDEN, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="kunz-regress-")
    failed = 0
    routes = [os.path.join(ROUTES, f) for f in sorted(os.listdir(ROUTES)) if f.endswith(".txt")]
    if os.path.isdir(MOD_ROUTES):
        routes += [os.path.join(MOD_ROUTES, f) for f in sorted(os.listdir(MOD_ROUTES)) if f.endswith(".txt")]
    if a.routes:
        want_routes = set(a.routes.split(","))
        routes = [r for r in routes if os.path.basename(r)[:-4] in want_routes]
    for route in routes:
        name = os.path.basename(route); stem = name[:-4]
        data = run(a.exe, route, a.frames, os.path.join(tmp, stem + ".native.txt"))
        digest = hashlib.sha256(data).hexdigest()
        gpath = os.path.join(GOLDEN, "%s.%d.sha256" % (stem, a.frames))
        if a.update or not os.path.exists(gpath):
            open(gpath, "w").write(digest + "\n"); status = "GOLDEN WRITTEN"
        else:
            want = open(gpath).read().strip()
            status = "PASS" if want == digest else "FAIL (golden %s, got %s)" % (want[:12], digest[:12])
            failed += status != "PASS"
        print("%-14s %d frames  %s" % (stem, a.frames, status))
        if a.diff_interp:
            n = a.diff_interp
            ref = run(a.exe, route, n, os.path.join(tmp, stem + ".interp.txt"), interp=True).splitlines()
            nat = data.splitlines()[:n]
            first = next((i for i, (x, y) in enumerate(zip(nat, ref)) if x != y), None)
            ok = first is None and len(ref) == n
            failed += not ok
            print("%-14s native==interp over %d frames: %s" % (stem, n, "PASS" if ok else "FAIL at frame %s" % first))
    shutil.rmtree(tmp, ignore_errors=True)
    sys.exit(1 if failed else 0)

if __name__ == "__main__":
    main()
