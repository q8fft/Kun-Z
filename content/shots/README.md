# content/shots — special shots defined in data

Each `<key>.shot` file defines one special shot that is not in the game. A
team gives it to a player with `shot = <key>` in its `.team` file
(`content/teams/README.md`). The game's 22 special shots (`$80`–`$95`) stay
ROM code and are untouched; a content shot gets id `$96` + its index in key
order and is flown by the engine's shot interpreter (`engine/shots.c`).

Run with the whole content root, so shots load before the teams that name
them:

```powershell
.\builds\windows-x64-dev\NekketsuSoccer.exe .\original\nekketsu_soccer_j.nes --content content
```

## How a content shot runs

The game decides *when* a player gets a special shot (stride counter equal to
the player's `shot_step`), launches the ball, and moves it
every logic tick (every 3–4 frames). Three places in that path are owned by
the engine when `$017F` holds a content id, and only then:

| Game routine | What the engine does for a content shot |
|---|---|
| `0D:AB3E` launch | sets the launch speed `$036E` from `speed` |
| `0D:AC6F` per-tick dispatcher | runs the current phase (below) and tells the game whether the ball holds or moves this tick |
| `0D:A9ED` ball sprite | picks the ball sprite from the phase's sprite row |

What the ball does to the players it touches is the file's `[hit]` and
`[keeper]` sections (below); without them, the game's own handling of every
special shot. Everything else the game does with a special ball is left to
the game's own code: goals and the pitch limits test only bit 7 of `$017F`.
When the phase moves, the game itself moves
the ball along the direction `$0361` at the current speed (`speed`/8 px per
tick).

## Format

Numbers are hex; a leading minus sign is allowed where a value is signed.
`#` starts a comment.

```
key    = raijin           # file id; teams name it in `shot = raijin`
title  = Raijin Drive     # for people
base   = 84               # optional: start from an original shot (80-95): its speed and sprite row
speed  = 30               # launch speed $036E: speed/8 px per tick (default 38)
sprite = 00               # ball sprite row 00-16 (the game's own rows)
sound  = thunderclap      # optional: launch sound, a content/sounds/*.sound (also under [hit])

[phase 1]                 # phases 1-8; a shot starts in phase 1
sprite = 10               # optional: sprite row while in this phase
start  = vz 0600 g 00C0 count 00   # optional: set when the phase is entered; also vx V
                          #   (forward), vy V, vy_in V (towards the middle of the pitch)
dir    = forward          # each tick: straight ahead for whoever touched the ball last
move   = yes              # yes: the ball advances this tick; no: it holds
wave   = y 1 0C           # y or z: += PIXELS, or -= PIXELS when bit SHIFT of the counter is set
add    = z 0180           # x, y or z += SPEED (signed, 1/256 px)
fall   = yes              # z += vz; then vz -= g (signed, 1/256 px)
fly    = yes              # y += vy; x += vx: the ball's own course, usually with `move = no`
bend   = x -0100          # x (forward) or y velocity += this, each tick: a curve
flip   = 3                # mirror the sprite while bit 3 of the counter is clear
count  = up               # the phase counter $0190 each tick: up, down or keep
until  = count 10         # count N | z_above N | z_ground | end_zone | never
then   = phase 2 aim mate speed 20 sound 2C   # what happens when `until` holds
```

### Players the ball touches

The game's contact code (bank 09) finds the players the ball
touches each tick. For a content shot, the file decides what follows. All
keys are optional; the defaults are the game's handling of its own special
shots.

```
[hit]
player = knock            # knock: he falls; through: the ball passes him untouched
ball   = continue         # continue: the shot flies on; stop: he meets it as an
                          #   ordinary shot (the flight ends, the ball drops loose)
launch = 4                # a knocked player's rise: the game's base for his fall
                          #   (table 0D:A25F) times N, 0-8 (the game: 4)
push   = 1                # his knock-back: the base times N, 0-8 (the game: 1)

[keeper]
save   = roll             # roll: the game's roll (decision types 19/1A of 05:AB00);
                          #   always: he gets to try the catch, as for an ordinary
                          #   ball; never: he is beaten and falls
```

### Each tick, in this order

1. On the first tick after the release, phase 1's `start` is applied.
2. `wave`, `add` and `fall` lines run in the order written. A phase holds up
   to 8 of them.
3. The counter `$0190` steps (`count`).
4. The `until` test:
   - `count N`: counter ≥ N (counting up or keep), or counter = N when
     counting down;
   - `z_above N`: the ball is at least N px high;
   - `z_ground`: the height went below 0. The height is then set to 0;
   - `end_zone`: the ball is in the first or last quarter of the pitch;
   - `never`: the phase lasts until the ball leaves shot state (a catch, a
     goal, a hit).
5. If it holds, `then` runs its actions in this fixed order, whatever order
   they are written in:
   1. `count N` sets the counter.
   2. `dir D` sets the direction `$0361`.
   3. `aim T` turns the ball toward T, using the game's own aiming routine
      (`0D:B3AB`), from where the ball is at that tick:
      - `goal` (also written `aim_goal`): the opponents' goal;
      - `mate`: the team-mate nearest to the ball of whoever touched it
        last (`$032C`), not himself and not his keeper;
      - `foe`: the opponent nearest to the ball, not the keeper;
      - `keeper`: the opponents' keeper.
      Nearest means the smallest dx² + dy² in pixels, the lower slot on a
      tie. Slots 0-5 are one side and 6-11 the other, keepers 5 and 11. The
      ball heads for where he stands at that tick; he may run on.
   4. `speed +N` / `speed -N` changes the speed.
   5. `phase N` enters phase N and applies its `start`.
   6. `sound N` plays one of the game's sounds.
   7. `hold` / `move` overrides the phase's `move` for this tick.
6. The ball advances (if moving) along `$0361`; the game draws it with the
   phase's sprite row.

## Start from one of the game's own shots

`studio/originals/game_80.shot` to `game_95.shot` are the 22
original special shots written in this format. They fly exactly like the
ROM's, so copy one and change it: a charge, a hop, a swerve, a banana.

## Proof

- `tests/shot_data_check.py` flies those 22 files beside the ROM's handlers
  from random launches, then plays the same match with each original shot and
  with its file: the ball must take the same path on every tick.

- `tests/teams_shot_check.py` checks that the registry gives the content
  shot's id (`$96`) to the player at the step the `.team` file names, and
  not at other steps.
- `tests/shot_flight_check.py` runs a real match in which that player shoots.
  For every logic tick, it replays the `.shot` file with its own model of
  this format, written separately from the engine. It requires:
  - x, y, z, phase, counter and speed to match on every tick;
  - at least one phase change;
  - every ball sprite to come from the row the file names.

  With `--control`, it replays a mutated file and must fail.
- `tests/shot_aim_check.py` plays three matches in which every shot turns
  toward a team-mate, an opponent or the keeper. For every aim, a model of
  this format written apart from the engine picks the same player from the
  positions alone; the point aimed at is where he stood, and the direction
  leads to him within 4 degrees. With `--control`, the model picks the
  farthest player instead and must fail.
- With content loaded, the original teams play exactly as without it
  (`tests/teams_gate.py --control`).

## Limits for now

- The new shot uses the game's own sprite rows (00–16). A shot's own art
  comes with the presentation layer.
- A knocked player's time on the ground is the game's.
- Up to 32 content shots with 8 phases each. These are array sizes, not
  format limits.
