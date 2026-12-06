# Known issues and unfinished parts

This is the state when development stopped (December 2026). Nothing here is being worked on.

## Unfinished: the game's own stories in the studio

The story page has a library of the game's own scenes, read from your copy: their commands, timing, words, people's
moves, music, sounds and room changes (`studio/originals.js`, `recomp/extras/scenes.c`). A scene can be opened,
duplicated and changed, and a changed copy is told in the game in place of the original.

Checked against the game, picture by picture and sound by sound:
- The opening matches (no picture apart).
- The staff roll matches except one torn frame and the last frame.
- The first ending scene matches.
- A VS intro, a half time and the "final won" scene matched before the last change to how words are drawn. They were
  not checked again after it.

Not working or not checked:
- The later ending scenes (`20`-`2B`): `20`, `22` and `27` differ from the game, and the others were not checked
  after the last changes.
- The very last scene (three characters dancing for ever) is not reproduced. In the game it never ends, and that is
  normal.
- The other scenes were not checked after the last changes.
- The yes/no choice of scene `1D` is not offered.
- Scene `10`, and the variants a scene takes on other game states, are not done.
- A changed copy replaces the scene for every score and line-up, though it was made from one of them.

## Not included in this copy

- The 22 original special shots written as editable files. The shot laboratory still works, and new shots can be
  made, but there is no "start from an original shot" list. This was left out because those files describe the
  game's own shots.
- Most automated checks and the comparison tools against independent emulators. Only `tests/regress.py` is here.

## Limits of the engine

- **Teams:** a content team owns its name, kit, players and their stats, special shots, AI, abilities and drawings.
  Some other things the game looks up by team (name plates on the HUD, the pairing's sprite bank, sprite flags,
  music, one stadium rule) come from its `base` team.
- **Special shots:** what a content shot cannot do yet:
  - its own sprite art;
  - its own time on the ground for a knocked-down player;
  - aim targets other than the goal and players;
  - a re-launch after a bounce.

  Which players the ball reaches is still decided by the game's own contact code.
- **AI and tactics:** a profile only re-weights the choices the game already has. Tactics set the game's positioning
  numbers; new kinds of positioning are not possible.
- **Rules:** match rules apply to practice/VS matches and content tournaments, not to the game's own tournament.
- **Player art:** drawn only in a match picture. The lineup, title and scenes keep the game's drawings. On a frame
  where the game turns rendering on or off, the game's own picture shows (a few frames per scene change).
- **Stadiums:** the markings are the game's, and a field is at most the game's size.
- **Tournaments:** a content tournament has no password; it is saved instead. The game's own tournament was only
  tested up to round 2 and in its final.
- **Audio:** after loading a saved state, a content song starts again from its beginning. When a content song
  starts, the game's triangle channel is cut, which can be heard as a faint click.
- **The console's own limits that remain:**
  - 13 objects in a match;
  - one pitch width;
  - 20 game steps a second;
  - five sound channels for the game's music;
  - menus and scenes 256 pixels wide.
- **Native code coverage:** 99.8% of the game runs as native code on play tested so far. Code that was never reached
  in a recorded route (later tournament rounds, endings, passwords) runs on NESRecomp's interpreter, which is exact
  but slower. Routes reaching it can be added to `recomp/cycle_seeds.txt` with `--miss-log`.
- **Platforms:** Windows only. The engine's tests also ran on Android once, but there is no Android, Linux or
  browser program.

## Not tested

- No test was run on a clean Windows machine without development tools.
- The studio's pages were tested by automated checks and by hand on one computer. No outside users have tried them.
- The build was tested with Visual Studio 2022 17.13 (MSVC 19.43) only.
