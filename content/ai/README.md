# content/ai — AI profiles defined in data

The game's CPU players make their choices through one routine, the decision
roll `05:AB00`. A player asks a question by **decision
type**, for example "type 04: I carry the ball at the edge of the box, what
now?". The roll answers with an **outcome**: 0 = shoot, 1 = pass, 2 = push
on, 3 = go wide. Each of the game's 22 character classes answers from its
own table of percentages.

An `.ai` file defines a new class, a **profile**, with its own chances. A
team gives it to a player with `ai = <key>` in its `.team` file
(`content/teams/README.md`). Run with the content root:

```powershell
.\builds\windows-x64-dev\NekketsuSoccer.exe .\original\nekketsu_soccer_j.nes --content content
```

## Format

```
key    = striker          # file id; teams name it in `ai = striker`
title  = Striker          # for people
base   = 0C               # original class 00-15 (hex): answers every type not listed

[type 04]                 # decision type 00-1C (hex)
chance = 60 25 5 10       # DECIMAL percent for outcome 0, 1, 2, ...; must sum to 100
```

- Types the profile does not list are answered exactly as the `base` class
  would answer them, through the same code the game uses.
- For a listed type, the engine draws a roll from 0 to 99 exactly as the
  game does, with the same random-number calls. The outcome is the first i
  with roll < chance 0 + … + chance i. So `chance = 60 25 5 10` means 60 %
  shoot, 25 % pass, 5 % push on and 10 % go wide.
- A profile may give at most as many outcomes as the game's own tables can
  produce for that type, so callers only see outcomes they handle. For
  type 04 that is 4 outcomes (0–3), for 07/08 it is 3. A type that lists more
  is reported at start and answered by `base`.
- Types that only test "0 or not 0" ("binary" types) need two
  numbers: the chance of 0, then the chance of anything else.

## Useful types

| Type | Situation | Outcomes |
|---|---|---|
| `04` | carrier at the edge of the box | 0 shoot, 1 pass, 2 push on, 3 go wide |
| `07` / `08` | carrier in the attacking half, free / under pressure | 0 shoot, 1 carry on, 2 go wide |
| `0F` / `10` | carrier in midfield / own third | 0 pass, 1 dribble |
| `16` | receiving a pass in front of goal | 0 control it, 1–3 three first-time shots |
| `18` | pressing the carrier | 0 long sliding tackle, 1 close tackle |
| `1B` | opponent's lofted pass in the air | 0 go for the landing point, 1 leave it |
| `15` / `1C` | keeper: carrier in the box / pass landing in the box | 0 come out, 1 stay |

The game uses one table for several types (07 = 08, 05 = 06 = 09, 19 = 1A).
A profile can give each of them its own chances.

## Proof

`tests/ai_profile_check.py` runs a match (`tests/routes-mod/team6.txt`, 18 000
frames) and records every decision taken for a profile player: the type, the
random-number state and the outcome. It then predicts each outcome from the
`.ai` files and the ROM alone, using its own model of the random numbers and
of the original tables. It requires:

- every call predicted;
- every call from a slot whose lineup member has a profile;
- at least one decision that differs from what the base class would have
  chosen.

With `--control` it predicts from rotated chances and must fail.

## Limits for now

- The strategy screen (`$0523`) still overrides some decisions on the
  human's side, as in the original game.
- Profiles choose among the outcomes the game's callers already handle. New
  kinds of action (a new pass type, a new run) need engine code.
- Up to 32 profiles. That is an array size, not a format limit.
