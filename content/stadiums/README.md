# Stadiums

A `.stadium` file is a pitch: how the ball and the players move on it and
what lies on it. Play one with

```
NekketsuSoccer.exe nekketsu_soccer_j.nes --content content --stadium mud
```

(practice/VS matches; the ground chosen on the ground-select screen is
replaced by the stadium). Its physics, hazards and look are the file's; what
the file does not give is its `base` ground's.

The game reads the ground in eight places. The engine
runs exact ports of those routines (`engine/ground.c`, verified call by call
against the ROM with `--shadow`) on the stadium's values, so a content
stadium behaves by the game's own physics with its own numbers.

## Format

Values are hex, except the two storm keys; every key but `key` is optional and defaults to the base
ground's value.

```
key             = mud             # required; letters, digits, _ and -
title           = Mud             # optional
base            = 1               # 0 grass, 1 dirt, 2 concrete, 3 sand, 4 ice, 5 stones
pitch           = mud-pitch.png   # the ground as a picture (below); default: the base ground's
palette         = 31 30 0F 21 11 0F 21   # the game's ground recoloured (below)
music           = kickoff_storm   # content/music/*.song for matches here; default: the game's
player_decay    = 05              # sliding player: speed lost per tick (game 02-06)
ball_decay      = 04              # shot speed lost per tick (game 01-04)
impact_friction = 0200            # ball velocity lost when it lands (game 0100-0400, 8.8 px/tick)
roll_friction   = 0050            # ball velocity lost per tick rolling (game 0008-0040)
bounce          = 0A00            # bounce damping (game 0200-0800)
slide           = yes             # the ice rule: running and sliding starts are long slides
slide_speed     = 50              # speed of such a slide (game 40)
gravity         = 0080            # share of the game's gravity on the ball (0100 = the same; 0040-0400)
wind            = 0060 -0040      # drift of a ball in the air, x y, 8.8 px/tick (up to 0400)
tornado         = 25              # a tornado about every 25 seconds of play (decimal, up to 255; 0 never)
lightning       = 12              # a bolt of lightning about every 12 seconds (the same)
rain            = 5               # 1-9, to look at: put its effect on the ground in the keys above
zone            = 0100 0058 0200 0028 belt 0140 0000   # ground that does something; see below
walls           = 90 40 24               # a closed pitch; see below
goal            = 150 120                # goals half as wide again and a fifth higher; see below
length          = 200                    # a pitch twice as long, 75-400 percent; see below
stone           = 0180 00A0       # a hazard at pitch x, y; "wide" doubles its width
stones          = none            # no hazards (e.g. on base 5)
```

- **Stones** (up to 63): a player or the ball that touches one trips, as on
  the game's stones ground; the game's team `0B` keeps
  its footing. The game tests a stone only while it is on the camera's
  screen page; the engine keeps that rule. Pitch x runs about `$080`–`$380`
  (side 1 attacks towards `$380`), y about `$088`–`$130`.
- **Gravity and wind** are new: the original has one gravity and no wind.
  They act on the ball in free flight (bounces, passes, clearances), not on a
  shot's straight run or on players. Passes keep the game's aim, so they fly
  longer in light air. `python -I tests/air_check.py` proves them in a match.
- **Storms** follow the official sequel's. A tornado crosses the
  screen and draws in everybody near it and the ball. A shadow marks the place
  where lightning will strike a second later: whoever still stands there goes
  down. `python -I tests/weather_check.py` proves both in a match.
- **Walls** (`walls = 90`, or `walls = 90 40 24`): the pitch is closed. The ball comes off
  the lines as it does off the game's goalposts and keeps that share of its speed (10-200
  percent); there are no throw-ins, corners or goal kicks. The two other numbers move the
  near and the far wall that many pixels inside the touchlines (0-64, decimal).
  `python tests/walls_check.py` proves them in a match.
- **Goals** (`goal = WIDTH HEIGHT`, percent of the game's, 50-200 each): posts, bar, net and the
  corners shots go for move with them. `python -I tests/goals_check.py` proves them in a match.
- **Length** (`length = 200`, percent of the game's 1024 pixels, 75-400, in whole tiles): the grass
  between each penalty area and the centre circle is longer or shorter; both ends and the middle
  stay the game's. Everybody runs, passes and shoots as he always did: only the way is another.
  Zones are then given in the coordinates of the pitch as it is, up to its new length; a `pitch`
  picture as wide as that is drawn as it is, and one of 1024 is stretched like the game's ground.
  Stones are where the game's picture of them is. `python tests/length_check.py` proves it in matches.
- **Zones** (`zone = X Y WIDTH HEIGHT ...`, hex pitch coordinates of the corner with the
  smallest x and y, up to 24): `belt DX DY` carries whoever stands on it, 8.8 px/tick;
  `speed N` makes steps and a rolling ball N percent as long (decimal, 0-300); `spring V`
  throws a loose ball up. The engine draws them on the ground so players can see them.
  Neither original game has any. `python -I tests/zones_check.py` proves them in a match.
- **Slide**: on the game's ice a player who starts to run or slide is set to
  speed `slide_speed`, and the player move at `0D:A2E1` (state 6) gains
  twice its speed again (`0D:A2FA`).

## Look

- **`pitch`**: a PNG beside the file, up to 1024 x 480, in pitch coordinates:
  image x = pitch x, image y = 480 - pitch y. It is drawn under the players in
  place of the game's ground. Transparent pixels show the game's ground: leave
  the goals transparent, so their nets still move. Colours snap to the nearest
  NES colour. The rules use the game's field, so keep its markings where they
  are: the touchlines are at y 113 and 410, the halfway line at x 512 and the
  centre spot at (512, 248); `tools/art/mud_pitch.py` has them all.
  `python tools/art/pitch_template.py STADIUM` writes the ground as you see it
  now, to draw over (it holds the game's graphics: do not share it).
- **`palette`**: seven NES colours: the ground, then line, dark and shade
  colours of the pitch tiles, then three for goals and nets. The game's
  concrete is `10 30 0F 00 00 0F 00`.

`python tests/stadium_look_check.py` proves both against the files in a match.

## Files

| file | what |
|---|---|
| `mud.stadium` | own pitch picture (`mud-pitch.png`); heavy ball, short slides, six ruts in midfield under the puddles |
| `typhoon.stadium` | dirt in the rain's colours; wind, tornadoes, lightning, rain |
| `factory.stadium` | conveyor belts along both wings, quick ground in the middle, springs |
| `horizon.stadium` | a desert twice as long as the game's pitch |
| `rink.stadium` | concrete in ice colours; ice rules, faster slides, a ball that runs on |
