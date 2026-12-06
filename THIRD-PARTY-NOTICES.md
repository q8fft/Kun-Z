# Third-party notices

| Work | Where | Used for | Terms | Text |
|---|---|---|---|---|
| [NESRecomp](https://github.com/mstan/nesrecomp), © 2026 Matthew Stanley | `third_party/nesrecomp` (submodule, unchanged) | the recompiler and the runtime every program is built on | PolyForm Noncommercial 1.0.0, with additional permissions | `licenses/nesrecomp.txt`, `licenses/nesrecomp-permissions.md` |
| recomp shared cores, © Matthew Stanley and others | inside NESRecomp | sound, input, picture, saved states | MIT | `licenses/shared-cores.txt` |
| TriCNES | inside NESRecomp | parts of the runtime | MIT | `licenses/tricnes.txt` |
| emu2413, © Mitsutaka Okazaki | inside NESRecomp | parts of the runtime | MIT | `licenses/emu2413.txt` |
| [SDL 2](https://www.libsdl.org) | inside NESRecomp | window, sound, gamepads | zlib | `licenses/sdl2.txt` |
| [zlib](https://zlib.net) | inside NESRecomp | saved states | zlib | `licenses/zlib.txt` |
| stb_image, stb_vorbis, by Sean Barrett | inside NESRecomp | PNG pictures (`team_art.c` and others), Ogg recordings (`recordings.c`) | public domain or MIT | none required |
| [Clang / LLVM](https://llvm.org) | not in this repository; only a package made by `tools/release/package.py` carries it, unmodified | compiling the player's own copy on the player's computer | Apache 2.0 with LLVM exceptions | its `NOTICE`, copied into the package |
| winpthreads, of mingw-w64 | as Clang | needed by Clang | MIT and BSD | `tools/release/package/licenses/winpthreads.txt` |
| Microsoft Visual C++ runtime | as Clang | needed by the programs | Visual Studio redistributable files | |

The example art in `content/` and `mods/ippon/` was drawn for this project by the scripts in `tools/art/`. None of it is
taken from the game.

The game is not covered by anything here: see [LICENSE](LICENSE).
