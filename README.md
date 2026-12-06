





# Kun-Z

**A data-driven engine and no-code creative studio for *Nekketsu Koukou Dodgeball-bu: Soccer Hen* (Famicom, 1990), running
natively on Windows.**

By **[AthbiStudio](https://athbistudio.pages.dev/)** · Official website: **<https://athbistudio.pages.dev/>**

> [!IMPORTANT]
> **The original game is not included, and Kun-Z does not work without it.** You need your own, legally obtained copy
> of the one supported game ([Supported game](#supported-game)). Kun-Z contains no ROM, no code translated from one, and
> none of the game's graphics, music or text. Please do not ask for a copy here.

> [!NOTE]
> **Kun-Z is an independent, extended project.** It does not need *Nekketsu Soccer Recomp*: you do not have to download
> or install it. If you only want to play the original game natively on Windows, without the engine and the studio, see
> the sister project **[Nekketsu Soccer Recomp](https://github.com/q8fft/Nekketsu-Soccer-Recomp)**.

> [!WARNING]
> **Active development has stopped.** This repository is the source as it stood when work ended in December 2026. It
> is published so the community can study it, use it and carry it on. No further development, fixes or support are
> planned or promised. Several parts are unfinished; [KNOWN-ISSUES.md](KNOWN-ISSUES.md) lists them honestly.

Kun-Z is an independent fan project. Its makers are not connected with the owners of the original game, and those
owners have not approved or endorsed it.

| Gameplay | Kun-Z Studio |
|---|---|
| ![A match in Kun-Z: a content team on a stormy stadium, with a custom special shot](screenshots/gameplay.png) | ![The shot laboratory in Kun-Z Studio](screenshots/studio.png) |

[![YouTube](https://img.shields.io/badge/YouTube-Watch_Video-FF0000?style=for-the-badge&logo=youtube&logoColor=white)](https://www.youtube.com/watch?v=d8bxDF1evLU)

## Download and play

A ready-to-run Windows x64 package, **Kun-Z 0.9.0 Beta**, is in **[Releases](https://github.com/q8fft/Kun-Z/releases)**
(marked *Pre-release*). You do not need Visual Studio, Python or any other development tool, and you do not build
anything.

1. Download the zip file and extract the whole folder, for example to the desktop.
2. Open `Kun-Z.exe`.
3. Choose your own copy of the game once. Kun-Z checks it against the hashes below and copies it into its own folder;
   it never leaves your computer.

The first time, Kun-Z also prepares the game for your computer in the background. That takes a few minutes, and you
can play meanwhile. It needs Windows 10 or later, 64-bit.

## Supported game

Only this one game works:

| | |
|---|---|
| ROM | **Nekketsu Koukou Dodgeball-bu - Soccer Hen (Japan).nes** |
| Japanese title | 熱血高校ドッジボール部 サッカー編 |
| Platform, year, region | Famicom / NES, 1990, Japan |
| Format | iNES (`.nes`): a 16-byte header, then the game's 262,144 bytes |

**The whole file, with the usual header** (what most tools show):

| | |
|---|---|
| Size | 262,160 bytes |
| CRC32 | `4E6E3334` |
| MD5 | `9C05CE01FD6026D6D25ED6C9788F02CD` |
| SHA-1 | `A8D78B7FCFDCE87BBCBF8D34824F42AA7A98B182` |
| SHA-256 | `64FDC94955110C3B0683C6556E08D51A568EFDC39F33CD6BA466E99F7D95A7C1` |

**The game data only, without the header** (Kun-Z checks this SHA-1):

| | |
|---|---|
| Size | 262,144 bytes |
| CRC32 | `64FD3BA6` |
| MD5 | `D3CFA3FFD3414A94B6CE768E27D729EE` |
| SHA-1 | `ED8A0B142B42BB7571D97CA934AB58E7C3295716` |
| SHA-256 | `558897A4E2083B95BD77D230E1F2CF932800A01B0BA246F1D84C3AA64B236F21` |

The usual header is `4E 45 53 1A 08 10 40 00 00 00 00 00 00 00 00 00`. A correct copy with a different header has
other hashes for the whole file and still works.

> [!WARNING]
> The sequel, *Kunio-kun no Nekketsu Soccer League*, and *Nintendo World Cup*, the version made for other countries,
> are different games and are not supported.

## The vision

The aim was a native Nekketsu Soccer engine for Windows with these properties:

- **Faithful.** A match plays as the original does, step for step. Where the engine takes over one of the game's
  routines, the port is checked against the original on the original's content before it replaces anything.
- **Data-driven.** New content comes from plain text files and pictures, with no recompiling. That covers teams,
  players, shots, stadiums, rules, tournaments, music, sounds and stories.
- **Beyond the old limits.** Remove the cartridge's limits where the game does not need them: slowdown, flicker,
  vanishing sprites, a fixed number of teams.
- **For creators.** A studio where all of this is made with the mouse, with the result seen in the real engine.

The engine was built step by step on a static recompilation of the game. It used
[NESRecomp](https://github.com/mstan/nesrecomp), which translates the game's 6502 code into C and runs it with a
cycle-accurate model of the console. Systems were then moved, one at a time, into a readable engine (`engine/`) and
into content formats. The original stayed the reference throughout.

## What works today

### The game
- The original game, recompiled to native code, in exact step with the console.
- No slowdown and no flicker; sprites no longer vanish on a crowded line. `--pace console --sprites console` restores
  the NES behaviour.
- Smooth motion between the game's logic steps (`--motion smooth`).
- Wide views: `--view wide`, `21:9`, `32:9`, `fit`.
- A timing overlay on **F3**.

### The engine and its content formats
Each format is documented in the README of its `content/` folder:

| Content | What a file can define |
|---|---|
| Teams and players | any number of teams; names (kana and the game's kanji); kits; stats; abilities; AI; heads, faces and drawn animation frames |
| Special shots | entirely new shots: flight phases, waves, rises, speed, aim, and effects on the players and keeper they hit |
| Moves, kicks, techniques | players' own tackles, passes and actions, with drawn poses |
| AI and tactics | decision profiles per player; team positioning |
| Stadiums | physics, hazards, walls, goal sizes, length, weather (storms, tornadoes, lightning), look and music |
| Rules | match length, players per side (up to 16), extra time, golden goal, shootouts |
| Tournaments | rounds, opponents, stadiums, music, scenes; leagues; progress saved |
| Music and sounds | new tunes and effects for a port of the game's own sound driver; recordings |
| Stories | scenes with pictures, words, people, music and sounds, before and after matches |

### The studio
Open it with `studio.cmd`. It is in English and Arabic.

- A shot laboratory that shows each change in the real engine within seconds.
- Makers for:
  - teams and players, including their drawings and moves;
  - stadiums, rules and tournaments;
  - tactics and AI characters;
  - music, sounds and stories.
- A workshop that opens the game's own music and sound effects from your copy, shows them as the sound driver reads
  them, and lets you edit notes with the mouse. Changes are saved as separate files, never as the game's bytes.
- A library of the game's own cutscenes, read from your copy, to watch, duplicate and change. This part is
  **unfinished** (see [KNOWN-ISSUES.md](KNOWN-ISSUES.md)).
- Content is shared as a single file and imported with one click. `mods/ippon/` is an example pack.

## Building from source

This is only for those who want to change the code. To play, the [package](#download-and-play) is enough.

Requirements:
- Windows 10 or later, 64-bit;
- Visual Studio 2022 with *Desktop development with C++*;
- Python 3.11+ and Git;
- your own copy of the game.

[BUILDING.md](BUILDING.md) has the details.

```powershell
git clone --recursive https://github.com/q8fft/Kun-Z.git
cd Kun-Z
copy C:\path\to\your-copy.nes original\nekketsu_soccer_j.nes
.\tools\build.ps1          # checks your copy, then builds the windowed program into bin\
.\play.cmd                 # play, with the example content and every pack in mods\
.\studio.cmd               # open the studio
```

The first build takes about ten minutes on a four-core machine. A build made this way contains code translated from
your copy of the game, so it is for you alone: never share `build\` or `bin\`. To make a program that can be given
away without the game, see [BUILDING.md](BUILDING.md#a-package-without-the-game). That program compiles each
player's own copy on the player's computer.

## Repository layout

| Path | What it is |
|---|---|
| `engine/` | the engine: C11 ports of game routines and the content systems |
| `recomp/` | the NESRecomp game project (`game.toml` holds hook addresses and checksums only) and the code that joins the engine and studio to the game |
| `studio/` | the studio's pages (HTML/JS), served by the program itself |
| `content/`, `mods/ippon/` | example content, with each format's documentation |
| `tools/` | build, packaging and content helpers; the scripts that drew the example art |
| `tests/regress.py` | regression test: per-frame hashes of the emulated machine on eight recorded routes |
| `third_party/nesrecomp` | NESRecomp, a Git submodule pinned to the commit this source was written for |

## Contributing

Development by the original authors has ended, and this repository is not monitored. You are welcome to fork it and
carry the work on under the licence's terms. Where to start:

- [ROADMAP.md](ROADMAP.md): where the work would naturally go next. These are ideas, not commitments.
- [KNOWN-ISSUES.md](KNOWN-ISSUES.md): what is unfinished and what the engine cannot do yet.
- Keep the original exact. Run `python tests\regress.py` against a headless build (`.\tools\build.ps1 -Headless`)
  before and after a change. A `FAIL` means the game's behaviour changed.
- Never add any part of the game to a repository: no ROM, extracted graphics, music, text or tables.

## Licence

Kun-Z is **source-available and noncommercial**. Copyright © 2026 AthbiStudio. AthbiStudio's code and content here are
licensed under the [PolyForm Noncommercial License 1.0.0](LICENSE). You may use, change and share them for
noncommercial purposes. Commercial use is not licensed, and all other rights are reserved.

Third-party components keep their own licences ([THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)). Every program built
from this source includes NESRecomp, which is noncommercial too. The original game is not covered by any licence here.
[LICENSING.md](LICENSING.md) explains what is and is not covered.
