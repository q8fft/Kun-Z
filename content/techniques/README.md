# content/techniques - players' own actions

In the game everybody runs, kicks, jumps, charges and slides. A technique is an action
of another kind: a jump that shakes the ground, a burst of speed, a player who turns
into a whirlwind. A player has one, named in his section of the team file:

```
[player 1]
technique = whirl
```

**SELECT** does it in a match (the game does not use that button there). CPU players
use theirs by themselves.

## Format

Decimal numbers; `#` starts a comment. A technique is a list of phases, done in order.

```
key     = quake
title   = Earthquake stomp      # for people
cost    = 5                     # stamina it takes; he needs more than that
wait    = 120                   # ticks until he can do it again (about 18 a second)
cpu     = 40                    # chance in percent that a CPU player starts it, each time he
when    = near 40               #   looks (once a second) while this holds:
                                #   near N    an opponent is within N pixels
                                #   ball N    a loose ball is
                                #   carry     he has the ball
                                #   defend N  the opponent with the ball is
sound   = KEY                   # a content sound as it starts
drawing = quake.png             # poses of his own, below

[phase]                         # up to 8
ticks  = 12                     # how long it lasts
pose   = 5                      # the game's animation frame, 0-41 (tools/frame_guide.py)
speed  = 24                     # eighths of a pixel per tick; a run is about 16
steer  = yes                    # he can turn on the way, not only as the phase begins
rise   = 6                      # he jumps: pixels per tick, pulled down by half a pixel a tick
land   = yes                    # the phase lasts until he is on the ground again
strike = 40                     # as it begins, every opponent within 40 pixels who is on his
                                #   feet goes down (not the keeper)...
move   = bowling                # ...as from this tackle (content/moves): damage, flight, toppling
pull   = 3                      # a loose ball comes to him, 3 pixels per tick
kick   = shot                   # as it begins he kicks the ball he has: shot, or pass
shot   = raijin                 #   the special shot it is (content/shots, or the game's 80-95)
```

**`drawing`**: a row of square cells for each phase, 64 pixels or more, up to 16 cells a
row, shown in turn (two ticks each). The player stands in the middle, his soles at 9/16 of
the height, looking left. Any colours and any size, as for `frames` (content/teams); an
empty row keeps the game's pose. `tools/art/whirl_poses.py` draws the whirlwind's.

## How it runs

While a player does it, the engine runs him in place of the game's own state machine
(`engine/techniques.c`). To everybody else he is a player on his feet: he
can be tackled or hit by a shot, and that ends it. He can do it with the ball. A match in
which nobody has a technique runs the game's code alone.

## Proof

`python tests/techniques_check.py [--control]` plays a match and compares every tick of
every technique, every knock-down and the drawings with the files.
