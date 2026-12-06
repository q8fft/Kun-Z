# content/balls - balls of their own

A `.ball` file describes a ball. A match is played with it when its rules name it
(`ball = beach` in `content/rules`), on any ground or stadium.

## Format

Decimal numbers; `#` starts a comment. Only `key` is required.

```
key     = beach
title   = Beach ball            # for people
weight  = 45                    # percent of the game's ball, 10-1000: a light ball floats, and a
                                #   stadium's wind carries it further
bounce  = 220                   # how much life it has: at 200 it loses half as much at each bounce
roll    = 60                    # how far it rolls: at 50 the ground slows it twice as fast
drawing = beach.png             # a PNG next to this file: 4 square cells of 8 to 64 pixels in a
                                #   row, as it turns; it stands on the cell's lowest row
```

The size is only the drawing's: players reach every ball alike.

## How it runs

The ball's movement is the game's, which the engine has in C (`engine/ball.c`, `engine/motion.c`,
`engine/ground.c`); a content ball meets another ground and air. A special shot keeps its own
flight and pictures. `tests/balls_check.py` proves it in a match.
