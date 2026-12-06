# content/kicks - players' own passes and shots

In the game every player passes and aims alike. A `.kick` file describes another way,
and a player uses it whenever he kicks, a person's or the computer's (`content/teams`):

```
[player 1]
kick = rainbow
```

## Format

Decimal numbers; `#` starts a comment. Only `key` is required: what is absent stays as
the game has it.

```
key     = rainbow
title   = Rainbow pass          # for people

[pass]
way     = air                   # air or ground, always (the game: ground when near)
speed   = 100                   # percent of the game's, 10-500: through the air
roll    = 100                   # likewise, along the ground
loft    = 44                    # 0-100 ticks in the air beyond what the way takes (the game:
                                #   16): more is higher
gravity = 80                    # percent of the game's, 10-250, for this flight: less floats
lead    = 170                   # how far ahead of a running receiver, percent of the game's
                                #   (24 to 48 pixels), 0-500

[shot]
aim     = goal                  # goal, keeper, or opponent: the nearest on his feet
```

How fast his shots are, whether they bend and which special shot he has are keys of the
team file (`power`, `curve`, `shot`); a new special shot is a file in `content/shots`.

## How it runs

The game's own pass routines, ported to C and equal to the ROM on every call
(`engine/kicks.c`), run with the file's values; the receiver runs to where the ball will
land, as always. Throw-ins, free kicks and keepers keep the game's lob.

## Proof

`python -I tests/kicks_check.py [--control]` plays two matches and compares every pass,
on each tick of its flight, and every shot's direction with the files.
