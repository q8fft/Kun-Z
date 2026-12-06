# Tactics

A `.tactic` file gives a team its own positional play: where each player
stands as the ball moves up the pitch, which part of the pitch it defends,
and how it lines up at a restart. A team uses one with

```
tactic = catenaccio        # in the .team file: a tactic's key
```

(`tactic = 0`, `1` or `2` still picks one of the game's three classes.)

The game decides positions with two routines, the zone flag (`0C:8737`) and
the formation target (`0C:96D9`); the engine runs its exact ports of both
(`engine/tactics.c`, verified call by call against the ROM with `--shadow`)
on the tactic's tables, so a content tactic moves the players by the game's
own rules, random jitter included.

## Format

```
key   = catenaccio                 # required; letters, digits, _ and -
title = Catenaccio                 # optional
base  = 0                          # the game's class (0-2) for values not given
zone  = 0240 01C0                  # ball-x thresholds (hex), side 1 / side 2
slot1 = 180 0A0  1E0 0A0  240 0A0  2A0 098  pool 0
...                                # slot1-slot6: all six or none
pool0 = 300 090  300 090  2E0 0B0  320 0D0
kickoff = -32 -32 -96 -64 -64 -64  # x offsets at a restart (decimal or 0x..)
role4 = mark 1 20 rows 0-3         # roles (below), decimal pixels
role1 = ball 72 -24 rows 1-4
```

- **Coordinates** are for side 1, which attacks towards `x = $380`; the
  engine mirrors x for side 2 (`x → $400 − x`). x is 0–`7FFF`, y 0–`FFFF`
  (the pitch is about `$080`–`$380` by `$088`–`$130`).
- **`slotN`**: the target of slot N for each of five rows. While the others
  have the ball everybody goes to his row 0. While we have it the row follows
  the ball: 0 by our own goal (x below `$170`), 1 (below `$200`), 2 (below
  `$290`), 3 beyond. Row 4 was never seen in open play. `pool G` instead of
  a target takes one of pool G's four targets at random each time.
- **`poolG`** (G = 0–2): four targets. Pools not given are the game's.
- **`zone`**: where the defenders go out to an opponent with the ball (beyond
  it the forwards do): side 1 while the ball's x is at or below the first
  value, side 2 while it is at or above the second.
- **`kickoff`**: six signed x offsets added in defence and at a restart. Class 0 has none,
  so a `base = 0` file that gives `kickoff` plays as class 1 with its own
  offsets.
- **`roleN`**: what slot N does instead of going to its target while the ball
  is in the given rows (default all; `rows 0-0` is defence, `rows 1-4` attack). The original game has nothing like it:
  the target is renewed on every tick, so the player follows.
  - `mark M GAP`: stays GAP pixels goal-side of the opponent's slot M;
  - `ball DX DY`: stays DX pixels ahead of the ball (towards the goal his team
    attacks; negative: behind) and DY across.

  Roles act while the player has no other order (chasing the ball, tackling,
  restarts stay the game's). Proof: `tests/roles_check.py`.
- Anything not given is the base class's: the game's formation and pools
  (shared by all classes), the class's zone thresholds and kickoff offsets.

The game adds up to ±31 pixels of random jitter to every target; the engine
keeps it.

## Files

| file | what |
|---|---|
| `catenaccio.tactic` | a deep defensive shape: five players behind the ball, the first two break into the pools |
