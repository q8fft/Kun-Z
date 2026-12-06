# Sounds (`*.sound`)

A sound effect as a list of steps, played by the game's sound driver beside
the machine (see `content/music/README.md`). Example: `thunderclap.sound`.

## Where a sound plays

- `sound = <key>` in a shot file: the shot's launch. Under `[hit]`: the
  moment it knocks a player down.
- `sound = <key>` in a move file: the tackle's hit.
- `goal_sound = <key>` in a team file: when it scores. The game silences everything for 11 frames
  at a goal, then again 99 frames later: notes are heard between the two (1.6 seconds).
- `sound = <key>` under a story's `[moment]`.
- The game's own 47 sounds can be changed on the studio's Workshop page; the change is a `.tune` file
  here (`kind = sound`). See "Changing one of the game's own" in `content/music/README.md`.

The studio's sounds page (`studio/sound.html`) writes these files from a line drawn with the mouse.
- `replaces = 2B` in the sound: everywhere the game would play that id (hex).
- Any of the game's own 47 sounds can be named instead of a sound file: `game-21` .. `game-4F`
  (hex), played from your cartridge as the game plays it.

A sound can be a recording: `wave = hit.ogg` (or a PCM WAV, beside this file) with
`volume = 80`, in place of the channel sections.

## File

    key      = my_sound
    title    = My Sound
    priority = 50        # hex 01-7F; lower priorities do not interrupt it (game: 40)

    [pulse2]             # also [pulse1], [triangle], [noise]; one or more
    duty = 12            # 12 25 50 75 (pulse channels)
    2 c6 15              # frames  pitch  volume (0-15)
    4 g+4 10

    [noise]
    3 s2 15              # pitch: noise period 0 (high) - F (low); s in front: metallic
