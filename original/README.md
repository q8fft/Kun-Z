# original/

Put **your own copy** of the supported game here as `nekketsu_soccer_j.nes`. It is read while building and by the programs;
it is never part of this repository (`.gitignore` keeps `*.nes` out) and must never be shared.

`rom.toml` describes the supported copy. `tools/build.ps1` checks the SHA-1 of the file without its 16-byte header
(`headerless_sha1`) before it builds.
