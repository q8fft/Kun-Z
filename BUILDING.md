# Building Kun-Z

## What you need

- Windows 10 or later, 64-bit.
- [Visual Studio 2022](https://visualstudio.microsoft.com/) with *Desktop development with C++*. MSVC, CMake and Ninja
  come with it. With MSVC 19.43 (Visual Studio 17.13), one NESRecomp file is compiled without optimisation to avoid an
  internal compiler error (`recomp/CMakeLists.txt`). Newer compilers do not need this.
- [Python](https://www.python.org/) 3.11 or later. For the content tools and the package, also `pip install numpy pillow`.
- [Git](https://git-scm.com/).
- **Your own copy of the supported game**, *Nekketsu Koukou Dodgeball-bu: Soccer Hen* (Japan), as an iNES file.
  [original/rom.toml](original/rom.toml) identifies it; the SHA-1 without the 16-byte header is
  `ED8A0B142B42BB7571D97CA934AB58E7C3295716`.

## Get the source

```powershell
git clone --recursive https://github.com/q8fft/Kun-Z.git
cd Kun-Z
```

`third_party/nesrecomp` is a submodule pinned to the NESRecomp commit this source was written for
(`3bf283f01dbe0de40785bea89d59ab568af5386d`), and it has submodules of its own. If you cloned without `--recursive`,
run `git submodule update --init --recursive`.

## Build

Put your copy at `original\nekketsu_soccer_j.nes`, or pass `-Rom` to the build script:

```powershell
.\tools\build.ps1                 # the windowed program: build\windowed, copied to bin\
.\tools\build.ps1 -Headless       # without window and sound, for the tests: build\headless
.\tools\build.ps1 -Jobs 2         # fewer parallel compilers (default 4)
```

The script first checks that the copy is the supported one. NESRecomp then translates the game into C inside the build
folder (`build\...\cycle-nes_game\generated\`) and compiles it into the program. That build is for you alone: it contains
the game's code, so never share `build\` or `bin\`.

## Run

- `play.cmd`: the game with `content\` and every pack in `mods\`. Options after it are passed on, for example
  `play.cmd --view wide --rules golden`.
- `studio.cmd`: opens the studio.
- `bin\NekketsuSoccer.exe` with no arguments lists every option.

What the studio saves goes to `mods\local-studio\`. Git ignores it.

## Test

```powershell
.\tools\build.ps1 -Headless
python tests\regress.py
```

`regress.py` plays eight recorded routes for 6000 frames each and compares a hash of every frame's machine state
with `tests\golden\`. The routes are five of the original game and three with content teams. A change that alters
the game's behaviour shows up as `FAIL`. The goldens were made with MSVC 19.43; another compiler should give the same
result, since the hashes cover the emulated machine, not the program. `--diff-interp 3000` also compares the native
code with NESRecomp's interpreter.

## A package without the game

`tools\release\package.py` builds `build\release` (`tools\build.ps1 -Release`) and puts the program people can be
given into `package\Kun-Z\` and `package\Kun-Z.zip`. That program holds no code of the game. On the player's computer,
it asks for the player's own copy and compiles it there, using NESRecomp and Clang. So the package needs an LLVM
folder with `bin\clang.exe` and `bin\libwinpthread-1.dll` (`KUNZ_LLVM`, or the newest Android NDK found under
`%LOCALAPPDATA%\Android\Sdk\ndk`).

The script then searches every file it made for any 16 bytes in a row of the cartridge and for any of its 8x8 drawings,
and for your user name. Check the result yourself before you share anything. The package may not be sold
([licenses/](licenses/)).
