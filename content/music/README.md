# Songs (`*.song`)

A song is a text file played by the game's own sound driver (its C port,
`engine/sound.c`), so it sounds like the rest of the game and follows its
rules: it starts where the game would start its music, pauses at a goal,
resumes at the restart, and gives a channel up while a sound effect needs it.
The machine itself is not changed. One song can hold up to 16 KB of stream.

Write only music you composed or may use. Example: `kickoff_storm.song`.

## Where a song plays

- `music = <key>` in a stadium file: the match music on that stadium.
- Any of the game's own 35 tunes can be named instead of a song file: `game-01` .. `game-20`,
  `game-50` .. `game-52` (hex). The engine plays it from your cartridge, as the game does.
- `replaces = 16 03` in the song: everywhere the game would play those ids
  (hex; `16` practice/VS match, `11`-`15` tournament matches, `03` title,
  `04` menus).

## File

    key   = my_song
    title = My Song
    tempo = 144          # quarter notes a minute
    loop  = yes          # no: play once

    [instrument lead]
    duty    = 25         # pulse width: 12 25 50 75
    level   = 13         # volume at the start of a note, 0-15
    shape   = -2x8 -1x16 # change per frame in 1/8 of a volume step x frames; then it holds
    release = 6          # fall per frame after the note ends, same unit

    [drum k]             # one letter (not r); same keys, with the noise period
    noise = E            # 0 (high) - F (low); s in front: short, metallic

    [pulse1] [pulse2] [triangle] [noise]    # each on its own line, then notes

## A recording instead of notes

    key     = my_song
    wave    = my_song.ogg     # beside this file: OGG, or WAV (PCM, 8 or 16 bits), any rate
    volume  = 80              # percent
    loop    = yes             # no: play once
    loop_at = 4.5             # seconds: after its end it goes on from here

It starts, pauses at a goal and resumes as any song does, without the console's four
channels.

## Notes

`#` starts a comment. Tracks may run over several lines; `|` is ignored.

| Write | Meaning |
|---|---|
| `c d e f g a b` | note; `+` sharp, `-` flat; then a length: `c4`, `c8.`, `c2^8` |
| `r4` | rest |
| `o4` `>` `<` | octave; one up; one down |
| `l8` | length of notes written without one |
| `v12` | track volume, 0-15 |
| `q7` | how much of a note sounds, in eighths |
| `@lead` | instrument |
| `c4 & d4` | no gap: the second note is not struck again |
| `~20,30,150` | vibrato: delay, speed, depth; `~0` off |
| `[ ... ]4` | play 4 times (may be nested) |
| `L` | the song loops back to here |
| `k h s` | on `[noise]`: the drums |

Lengths divide a whole note of 96 ticks (48 above 149 quarter notes a minute),
so `16`, `12` and `8.` work. Tracks whose loops differ in length drift apart;
the loader says so.

## Changing one of the game's own (`*.tune`)

The studio's Workshop page opens any of the game's 35 tunes or 47 sounds and
shows how it is built, track by track. It plays it with a cursor that
follows the notes and lets you change them. What it saves is a `.tune` file:
a list of changes to one of the game's tunes, never its bytes.

- The engine reads that tune from your cartridge whenever it is needed and
  applies the changes (`engine/tune.c`).
- With no changes, the result plays exactly as the cartridge's driver plays.
  `--tunes-check` rebuilds all 82 and compares every write to the sound chip;
  `tests/tune_check.py` runs it.
- A `.tune` is kept in `music/` (`kind = song`) or in `sounds/`
  (`kind = sound`). Its key is chosen wherever a song or a sound is chosen,
  and `replaces` works as in a song.

    key   = my_match
    title = My match tune
    kind  = song             # song or sound
    base  = game-16          # the game's tune it changes
    volume = 100             # percent, as in a song
    [changes]
    set ACCF note 47         # this item now reads so
    before ACCF len 20       # an event of mine before it (i1, i2 ... in order)
    after ACCF len 12
    del ACD0                 # this item is taken away
    new n1 voice @BF42 112 8 # a record of mine, named n1, n2 ...

Each item is named by the cartridge address where it begins (four hex digits).
`@name` points at an item and follows it wherever it moves. `#ABCD` is a raw
cartridge address below `C000`. An end of a track (`jump`, `return`, `end`,
`stop`) cannot be taken away; it can only be changed into another end.

### One play of a note that plays many times

A note inside a loop, a called part or a `repeat` is one item that plays more
than once. To change only one of its plays:

    own 0 66 p1              # track 0's 66th play: from now on an item of its own, named p1
    set p1 note 46

- `own X R pN` counts the reads of track X (0-3 music, 4-7 sound) that are not
  `loop`, `loop2`, `jump`, `call`, `return` or `repeat`. The track's repeat
  from where it loops back counts on from its first pass.
- The engine unrolls what plays that item more than once, and only that: the
  `repeat` before it, the `call` it is in, or the loop around it. A loop is
  unrolled only when no other loop shares its counter.
- Otherwise the track is written out once, followed by a `jump` back to
  where it repeats.
- Everything else plays as before. `KUNZ_TUNES_OWN=1 --tunes-check` makes every
  play of all 82 tunes and sounds its own item. They still write the very same
  values to the sound chip, and no read is left shared.
- `unroll NAME` writes out the `loop`, `call` or `repeat` at NAME once, without
  naming anything.

### With the mouse

The Workshop draws each track as notes on a grid of semitones. On the notes:

- Drag up or down to change the pitch. Drag left or right to move the note
  in time. Drag its right end to change its length.
- Drag over an empty place, or Shift-click or Ctrl-click, to choose several
  notes.
- Ctrl+C copies, Ctrl+X cuts, Ctrl+V pastes from the chosen note on, over what
  follows. Delete turns the chosen notes into rests and keeps their time. The
  arrow keys move them one semitone (Shift: an octave) or one tick. Ctrl+Z
  takes back.
- Double-click a rest to put a note in it.
- A move, a longer note or a paste takes its time from what follows, so the
  end of the track and the other tracks stay in step.
- A note that plays in several places changes only in the place chosen
  (`own` above). The button above the grid switches to "every place".
- In a sound, a step's pitch is changed with `addnote` before its wait and
  back after it. The steps after it keep theirs, even after slides.
- `tests/tune_mouse_check.py` drives all of this with a real mouse. It compares
  the engine's own chip output before and after each change.

| Item | Meaning |
|---|---|
| `len N` | music: the length of the notes after it, in ticks, 0-63 |
| `wait N` | sound: wait N frames, 0-63 |
| `note N [F]` | music: note 0-63 (on the noise track: the drum's number in the kit); F: 128 tied, 64 short, 32 accented |
| `pitch N` | sound: the pitch byte, 0-127 (noise: the period) |
| `rest` | music: silence for one length |
| `setnote N` `addnote N` | pitch set, or stepped without striking again |
| `fine N` `slide N` | fine pitch; fine pitch stepped (a slide) |
| `volume N` `addvolume N` `accent N` | volume 0-255; stepped; accent |
| `gate N` `gatecap N` | how much of a note sounds (N/256); the length of a short note |
| `keyon` `keyoff` | the sound starts; stops |
| `tempo N` | speed (the whole tune) |
| `instrument P` | pulse or sound track: a `voice`; noise track: a `drums` kit |
| `loop N P` `loop2 N P` | play from P to here N times |
| `jump P` `call P` `return` `end` `stop N` | go on at P; play P and come back; back; the track ends |
| `sweep N` | the pulse's sweep register |
| `tie` `untie` | notes join without striking again; stop joining |
| `transpose N` | shift the notes after it |
| `repeat N` | play the next event N times |
| `vibrato D S P` `vibratoon` `vibratooff` | vibrato after D ticks, speed S, depth P |
| `pause` `request N` | in the driver, never used by the game's tunes |
| `voice P R0 R1` | an instrument: envelope P, duty and volume register, sweep register |
| `envelope S C R {STEP FRAMES} ... STEP 0` | start level; at release no more than C, then R a frame; steps of STEP a frame for FRAMES frames; the last holds (STEP 0) or keeps stepping |
| `drums {P NOISE B} ...` | a kit: per drum its envelope, its noise period (+128 short, metallic), an unused byte |
