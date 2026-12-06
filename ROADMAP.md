# Ideas for anyone who continues (optional)

Development has stopped. This list is not a plan or a promise; it records where the work would naturally go next,
for anyone who wants to take it on.

1. **Finish the story library.** Make the ending scenes `20`-`2B` match the game, then check every other scene again.
   Then add scene `1D`'s choice, scene `10` and the variants of a scene on other game states.
   [KNOWN-ISSUES.md](KNOWN-ISSUES.md) lists what is known.
2. **Own more of the game's logic.** Move more of it into `engine/` one routine at a time: the contact test, the
   player state machine, the tournament mode. Keep each port checked against the original on the original's content,
   as the existing ports are (`--shadow`).
3. **Lift the console's remaining limits** listed in [KNOWN-ISSUES.md](KNOWN-ISSUES.md): objects in a match, the field's
   width, the game's step rate, and pictures beyond 256 pixels in menus and scenes.
4. **Content formats.**
   - Shots: own sprite art, new reactions and aim targets.
   - Positioning: new kinds of tactics.
   - Teams: the attributes they still inherit from a base team.
5. **Other platforms.** The engine is plain C11 and the recompiled game is C. A Linux build and a headless
   WebAssembly build are the likeliest first steps; NESRecomp has no browser target yet.
6. **Tests.** Add routes that reach the later tournament rounds and the endings. That widens native coverage
   (`cycle_seeds.txt`) and protects more of the game with `tests/regress.py`.
