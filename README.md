# Kun-Z

**A data-driven engine and no-code creative studio for *Nekketsu Koukou Dodgeball-bu: Soccer Hen* (Famicom, 1990), running
natively on Windows.**

> [!IMPORTANT]
> **Active development has stopped.** This repository is the source as it stood when work ended in December 2026. It
> is published so the community can study it, use it and carry it on. No further development, fixes or support are
> planned or promised. Several parts are unfinished; [KNOWN-ISSUES.md](KNOWN-ISSUES.md) lists them honestly.

> [!NOTE]
> **No part of the game is included.** You need your own, legally obtained copy of the supported game to build and to
> play ([original/README.md](original/README.md)). Kun-Z is an independent fan project. Its makers are not connected
> with the owners of the original game, and those owners have not approved or endorsed it.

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

## Getting started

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
