# content/scenes - stories

A scene is told before, between or after the matches of a tournament, or when the game
starts. It is a text file: who is there, where they go, how long it takes, what they say.
The game's own players can act in it, so a story needs no drawing at all.

```
key    = rooftop
title  = On the roof          # for people
detail = 2                    # your pictures have 2 x 2 pixels where the game has one (1-4)
font   = Tahoma               # a font of this computer; without it Segoe UI. `game`: the cartridge's letters (A-Z, kana)
letters = 3                   # words are written, a letter every 3 frames; without it all at once
grid   = yes                  # everybody moves by whole dots, as on the console

[moment]                      # one thing after another, up to 32
time    = 4                   # seconds (3)
picture = town.png at 0 0 to -80 0
player  = ippon 1 at 280 170 to 150 170 pose 1 2 3 2
say     = القائد: الكأس يبدأ اليوم!
```

Play it at the start of the game while you write it:

```powershell
.\play.cmd --scene rooftop
```

**A** or **B** goes on to the next moment, **START** ends the scene.

## A moment

| key | what |
|---|---|
| `picture = FILE ...` | a PNG next to the scene file, transparent where you want |
| `player = TEAM N ...` | player N of a team: a content team's key, or one of the game's, `00`-`0C` (00 is Nekketsu with ten players, the others have six) |
| `say = WORDS` | in the box at the bottom, in any language; each `say` is a line. The moment then waits for a button |
| `caption = WORDS` | above, in the middle |
| `wait = yes` / `no` | wait for a button after `time`, or go on (below the words) |
| `time = 2.5` | seconds |
| `music = KEY` | a song of content/music, one of the game's (`13`), or `none` |
| `sound = KEY` | a sound of content/sounds, or one of the game's (`28`) |
| `fade = in` / `out` / `both` | from black, to black; `in 8` in 8 frames (20) |
| `shake = 4` | the picture trembles, in pixels |
| `colour = 3C80FC` | behind everything |

Up to 12 pictures and players; what comes later stands in front. After each, in any order:

| words | what |
|---|---|
| `at X Y` | where: a picture's top left corner, a player's feet. The screen is 256 x 240, the box of words begins at 180 |
| `to X Y` | and where he is when `time` is over |
| `size 2` | twice as large |
| `right` | looks (and is mirrored) to the right |
| `pose 1 2 3 2` | a player's frames, in turn (`tools/frame_guide.py` draws all 42); 1 2 3 2 runs |
| `steps 2` | a picture file holds 2 drawings side by side, shown in turn; `pose` chooses among them |
| `every 4` | each pose or drawing stays 4 frames (8) |

One can do several things in a moment, one after another. Each is a line under him:

```
player = 00 1 at 40 180
step   = 64 to 100 180 pose 1 2 3 2 right    # 64 frames: he walks there
step   = 30 pose 15 sound 28                 # then he kicks, and it is heard
step   = 60 pose 0 left
loop   = yes                                 # and all of it again
```

What a step does not say stays as it was. In the next moment `on = 1` under an actor lets
him go on with what the first actor of the moment before was doing: give him the same lines.
Up to 32 steps.

## The game's own stories

The stories page lists all 43 of the game's own stories ("قصص اللعبة الأصلية"): the opening, the
introduction before each match, each half time, the final won or lost, and the ending. A click opens a
copy, made from your cartridge, that you change with the same tools as any story. Kept, it is told in
the game in place of the original (`replaces`), until you untick that. The original is never changed.

Such a copy uses a few more words, which any story may use:

| words | what |
|---|---|
| `replaces = 1E` | at the top: told when the game begins its own story 1E, in its place |
| `picture = F.png ... from 120 until 300` | seen from frame 120 of the moment to frame 300 |
| `step = 40 to X Y by 1/4 -1 after 2 per 2 ...` | moves as the game moves its people: from X Y, 1/4 dot across and 1 up each time, whole dots, as if it had moved 2 times before, once every 2 frames |
| `pose 3/8 4/12` | picture 3 for 8 frames, then picture 4 for 12 |
| `sound = 33 at 90` | a sound at frame 90 of the moment |
| `words = 60 ABC{/}DEF{12}G` | words from frame 60, a letter every `letters` frames: `{/}` a new line, `{12}` 12 frames more. Blanks before the words are letters too |
| `words = 60 {@13,22}ABC` | with `font = game`: the next letters at column 13, row 22 of the screen's tiles (32 x 30) |
| `words = 200` | nothing after the frame: the words before are wiped at frame 200 |
| `words = 200 {wipe top}` | with `font = game`: the game's other clear, of the line above the box (rows 21-22) |
| `fade = in 8 game` | from black as the game brings its colours in: black, then three steps of light, two frames each |
| `ink = 30A0F0` | the colour of the words written in the game's letters (`font = game`) |
| `ink = 20A0F0 from 400` | from frame 400 of the moment the words have this colour (as many as needed) |
| `letter_sound = none` | at the top: no sound for each letter (`38` the game's, or any sound) |

With `font = game` the words go to the screen as the game sends its own: each letter, and each column a
wipe clears, waits its turn in the game's queue, which takes so much a frame. A wipe goes 6 or 7 columns a
frame and the letters after it wait for it. The frames written, and the letter sounds, stay where they are.

## In a tournament

```
ending   = champions          # at the top: in place of the game's ending

[round]
before   = rooftop            # before the match, once
halftime = mudtalk            # before the game's half time picture
after    = cheers             # when it is won
```

`mods/ippon` has three scenes and a tournament that uses them.

## How it works

The engine shows the picture itself, 1024 x 960 and never the machine's, while the game
waits where it was (`recomp/extras/scenes.c`). Players are drawn from your
own ROM as the game runs; a pack holds none of its graphics.

## Proof

`python tests/scenes_check.py [--control]` draws a scene again by itself and compares every
pixel, and plays a tournament through its scenes to its own ending.

`python tests/original_scene_check.py [--control]` makes the opening of the original game
again on the stories page with the mouse, and compares it with the original's.
