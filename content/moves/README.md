# content/moves - players' own tackles

In the game every player has the same shoulder charge and the same slide. A `.move`
file describes a tackle of another kind, and a player uses it in their place
(`content/teams`):

```
[player 1]
charge = bulldozer
slide  = scythe
```

## Format

Decimal numbers; `#` starts a comment. Only `key` is required: what is absent stays
as the game has it.

```
key    = bulldozer
title  = Bulldozer charge       # for people
damage = 12                     # stamina the victim loses (the game: charge 6, slide 3)
fall   = always                 # the victim always goes down, and a charger never loses the
                                #   clash (the game: the weaker player falls; a slide only
                                #   trips a player who has stamina left)
launch = 4                      # how high a falling victim flies: the game's times N, 0-16
push   = 3                      # how far, likewise
topple = yes                    # the flying victim knocks down everyone he hits, who then
                                #   do the same (friend and foe; not the tackler)
sound  = crunch                 # a content sound in place of the game's hit sound
```

The moves are meant to be exaggerated: that is the game's humour.

## How it runs

The game finds the contacts and runs the falls, as always; the engine changes the
values at the places where it decides them, and only for a hit by that player's own
tackle (`recomp/extras/moves.c`). Toppling is new: the
game has no such thing. The knock-downs it makes are the game's own.

## Proof

`python -I tests/moves_check.py [--control]` plays two matches full of tackles and
compares each one, and every topple, with the files.

## Limits

- The poses and the speed of the tackler are the game's.
- CPU players tackle as often as they do in the game, with or without a better move.
