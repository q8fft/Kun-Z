# content/teams — teams added to the game

Each `<key>.team` file adds one team to practice / VS mode, next to the
game's own 13 teams; no original team is replaced or moved. The native layer
reads this folder when the game runs with `--content content` (shots and
AI profiles first, then teams) or `--teams content/teams` for teams alone
(`recomp/extras/registry.c` and its modules). Files hold only our own data:
names are glyph ids of the game's font, values are numbers we chose, and
nothing here is copied from the ROM.

```
key         = fukumoto          # file id; teams are ordered by key
title       = Fukumoto Gakuen   # for people; not shown in the game
display     = صقور الخليج       # optional: its name on every screen, in any script (UTF-8)
base        = 03                # original team (00-0C) for inherited attributes
name        = 0A 06 07 08       # glyph ids 01-1A of the game's kanji font; not needed with `display`
short_name  = 0A 00 06          # optional: score screen, 3 glyph blocks, 00 = blank
kana_name   = ふくもとがくえん    # optional: lineup screen, up to 8 kana (UTF-8)
heads       = fukumoto-heads.png # optional: the players' heads in a match ("Player art")
sprites     = fukumoto-body.png  # optional: the players' other sprite tiles ("Player art")
goal_sound  = cheer             # optional: a content/sounds/*.sound when the team scores
portraits   = fukumoto-faces.png # optional: the players' faces in the status bar ("Player art")
kit_pattern = stripes 16 2       # optional: kit colour in stripes or hoops ("Player art")
kit         = 0F 30 26 0F 27 26 # two sprite sub-palettes, NES colour indices
clash_kit   = 0F 30 26 0F 13 26 # optional: side 2 when the team meets itself
pressing    = 03                # optional: CPU players sent to press the ball
tactic      = 02                # optional: the game's tactic class 0-2, or a content tactic's key

[player 1]                      # lineup member 0 = row 1 of the roster
stamina     = 30                # optional: start value of $0184
speed       = 04                # optional: signed speed bonus, e.g. -01
shot        = 85                # optional: special shot id 80-95, or the key of a
                                # content/shots/*.shot (needs --content)
shot_step   = 03                # optional: running step that gives a human the shot; any: every shot of his
display     = سالم              # optional: his name on the lineup screen, in any script
kana        = いかずち            # optional: name on the lineup screen, up to 5 kana
ai          = 0E                # optional: original class 00-15 whose decisions it uses,
                                # or the key of a content/ai/*.ai profile (needs --content)
reach       = 08                # optional ability: the ball is this many pixels closer to
                                # him on every side, 00-28 (the original game: 00 for all)
power       = 48                # optional ability: speed of his ordinary shots, 08-80;
                                # /8 = pixels per tick (the original game: 38 for all)
trap        = 50                # optional ability: chance in percent (decimal) to stop any
                                # shot that hits him and keep the ball, instead of falling
curve       = 03                # optional ability: his ordinary shots turn while they fly, 01-08 of a
                                # circle's 256 steps per tick: hold up or down (the CPU picks a post)
charge      = bulldozer         # optional: his own shoulder charge, the key of a content/moves/*.move
slide       = scythe            # optional: his own slide, likewise
kick        = rainbow           # optional: his own passes and aim, the key of a content/kicks/*.kick
technique   = whirl             # optional: an action of his own, on SELECT: ../techniques
frames      = ikazuchi.png      # optional: his own drawings of every animation frame ("Player art")
```

Values are hex (`speed` may have a minus sign). `#` starts a comment.
`[player 1]` … `[player 6]` are the six lineup members a team has in practice
mode; the lineup screen decides which member plays in which position.

**The bench.** A team may have up to 24 players: `[player 7]` and on sit on the
bench. On the lineup screen (answer はい to "change positions?") SELECT sends the
player under the cursor to the end of the bench and brings the first one in; a
player who has his position already stays. In a match, pause (START) and press SELECT: the
one you play with goes off with the stamina he has left, and the first of the bench comes on
where he stood. A team with a bench must give every
player a `kana` or `display` name, so the screen can show him. In a tournament, the rows the
game adds over the rounds are the next players of the squad.

## The team list

The practice / VS list holds the 5 original teams and every registry team (up to
any number), in pages of six rows; LEFT and RIGHT turn the page. Page 0 is the original screen plus a sixth row; the
page shown follows the cursor that moved last, and each player's cursor is
drawn on its own page only (`recomp/extras/team_select.c`).

## What a team owns, and what it inherits

| Attribute | Source | Reader |
|---|---|---|
| Place in the team list | registry (order of `key`) | `06:94A6` select screen |
| Name in the list | `name` | drawn by the registry |
| Short name on the score screen (halftime, goals) | `short_name` (default: first glyph, blank, second glyph, the game's layout for two-glyph names) | `06:9258` |
| Kit, clash kit | `kit`, `clash_kit` | `0E:D0A2` |
| Stamina, speed, special shot and its step, AI decision tables | `[player N]` keys, each one separately | `05:B154`, `0C:9F79`, `0D:B302`, `05:AB00` |
| Pressing count, tactic class | `pressing`, `tactic` | `0C:870C`, `0C:8737`, `0C:96D9` |
| Lineup screen (practice/VS): team-name panel and the six player names | `kana_name`, `[player N] kana`, each separately | `06:9DB1` (hook `06:9DF0`, `team_match.c`) |
| Players' look in a match: heads, other sprite tiles, kit pattern | `heads`, `sprites`, `kit_pattern` | drawn by the presentation (`team_art.c`); the game itself is not changed |
| Everything else that reads the team id: HUD name plates, sprite graphics bank of the pairing, sprite flags, music, the stadium-hazard rule of team 0B | **inherited from `base`** | the game's own tables |

A missing key is inherited, value by value: a player without `speed` runs
with the base team's speed bonus for that member (base 00: the member's own
class; any other base: the one class all its six players share).
`--teams-report` prints, per team and per player, what is own and what is
inherited. A team with no gameplay keys plays exactly like its base team
(`tests/routes-mod/team6_inherit.txt` checks this bit for bit).

The meaning of each value comes from reading the game's code; the ranges the
original teams use are a good guide: stamina 16–3C, speed −02…10, shot steps
00 03 07 09, pressing 1–3. `ai` picks one of the 22 original classes (00–09:
the ten Nekketsu members, 0A–15: one per opponent team 01–0C), whose
decision tables are then used exactly as the game uses them. `tactic` picks
one of the game's three tactic classes, with their zone thresholds and
formation offsets, or names a tactic of `content/tactics/` (its own
formation, pools, zone and kickoff offsets, run by the game's positioning
rules; see that folder's README). The 22 special shots are code in the game, so a player can
use any of them; a new kind of shot needs new code.

## Starting from an original team

`python tools/content_tool.py from 03 myteam` turns an original team (00-0C) into a pack of your
own, `mods/local-myteam/`: its `.team` file, its players' heads and faces, and a sheet of all 42
movements for each of them, drawn from your ROM. Untouched, it looks exactly like the original in
a match. Give one player another hairstyle, or redraw him whole; `play.cmd` loads the pack. The
pictures are the original game's, so the pack stays on your computer: git ignores it, and
`content_tool.py pack` refuses it as long as it holds the game's tiles.

With the official sequel's ROM in `Kunio-kun*/`, `from s1` to `from sF` gives a team the heads of
one of the sequel's fifteen opponents; their bodies and movements are this game's.

## Player art

A player can have drawings of his own for the whole body (`frames`, below). These
optional keys give a team's players their own look in a match. Each
works alone; together, heads come from `heads`, other pieces from `sprites`,
and `kit_pattern` paints the kit colour of pieces neither sheet redraws.

```
heads       = fukumoto-heads.png   # PNG next to the .team file
sprites     = fukumoto-body.png    # PNG next to the .team file
kit_pattern = stripes 16 2         # stripes|hoops, NES colour (hex), width 1-8
```

**`heads`**: 24 × 48 pixels, one row of three 8 × 8 cells per player, rows in
`[player N]` order:

| cell | x | what |
|---|---|---|
| 0 | 0–7 | front of the head, left half |
| 1 | 8–15 | front of the head, right half |
| 2 | 16–23 | the head from the side, **facing left** (the game mirrors it) |

**`sprites`**: 128 × 96 pixels, the game's 192 shared sprite tiles `00`–`BF`
in order, 16 a row (tile `t` at x = 8 × (t mod 16), y = 8 × (t div 16)).
Bodies, legs, arms and their 42 animation frames are built from these
tiles, so a redrawn tile changes every frame that uses it, for this team's
players only (other teams, the ball, shadows and markers keep the game's).
A tile with no opaque pixel keeps the game's tile.

**`kit_pattern`**: the kit colour (sub-palette 2 of `kit`, colour 2: the
shorts) drawn in two colours, `stripes` (columns) or `hoops` (rows) of the
given width, in the given NES colour. It follows the kit: with `clash_kit`
the base colour changes, the pattern colour stays.

**`portraits`**: 16 pixels wide, 21 per player (126 for six), any colours: his
face in the status bar. A transparent pixel shows the game's picture there.

**`frames`** (in a `[player N]` section): a sheet of the game's 42 animation
frames drawn as you like, 7 cells a row, 6 rows. Cells are square, 64 pixels or
more; the player stands in the middle, his soles at 9/16 of the height, and looks
left (the game mirrors him). More groups of 6 rows are further steps of every
frame, shown in turn, up to 16. An empty cell keeps the game's drawing. Any
colours, and as large as you like: the console's limits (three colours a piece,
eight pieces a line) do not apply. In an indexed PNG, entries 1-3 and 4-6 are the
colours of his kit. `python tools/frame_guide.py` draws the game's frames from your
own ROM as a template to trace (it stays on your computer: do not share it).

**Colours** (`heads`, `sprites`). A pixel with alpha below 128 is transparent: what is behind it
shows, as for any sprite. In an **indexed** PNG (palette PNG), palette
entries 1, 2 and 3 mean the piece's own kit colours 1–3 (so a redrawn tile
follows `kit` and `clash_kit`, as the game's tiles do) and entry 0 is
transparent. Every other pixel shows as the nearest NES colour, so art stays
in the console's palette; `tools/art/nes_palette.py` has the 64 colours
exactly as the game shows them. `tools/art/fukumoto_heads.py` (draws
福本's heads from text) and `tests/content/art-sprites/make_sheet.py` (an
indexed `sprites` sheet) are examples to start from. The kits' skin colour
is `$26`.

**How it works.** In a match the picture the window shows is rebuilt from
the console's own background and sprite list by the console's rules
(8 sprites per line, sprite priority, background priority), and each piece
of a registry player is drawn from the team's art with that piece's
position, mirroring and visibility. Heads are known by their tiles (the
game keeps a player's identity there: `$BE+2m`, `$BF+2m`, `$DD+m`); other pieces by watching the game draw (which object each
sprite slot came from). The emulated machine never sees the art: its RAM,
video memory and picture are the same with or without these keys
(`tests/art_check.py`). In a frame where the game switches rendering on or
off (scene changes), the game's own picture is shown.

## The game's kanji glyphs

The font has 26 glyphs, each a 3×3-tile block (`$937E` gives the first tile).
Glyphs identified so far from the original team names:

| Id | Glyph | Id | Glyph | Id | Glyph |
|---|---|---|---|---|---|
| 01 | 熱 | 07 | 学 | 0D | 魔 |
| 02 | 血 | 08 | 園 | 13 | 部 |
| 03 | 高 | 09 | 七 | 17 | 釣 |
| 04 | 校 | 0A | 福 | 18 | 水 |
| 05 | 服 | 0B | 死 | 19 | 産 |
| 06 | 本 | 0C | 愚 | 1A | 一 |

Ids 0E–12 and 14–16 are used in the short names of tournament teams and are
not identified yet. Some tiles store two glyphs, one per bit plane, and the
palette picks which one shows, so a glyph looks right only on a screen whose
palette selects its plane. `1A` (一) has a drawing rule of its own (middle
row only), which the registry follows. New glyph art needs free CHR tiles
(not done yet).

## Not used: the long-name VS screen

The game has a routine that draws both teams' long names (`06:93DA`, strings
at `$9340`), but nothing calls it: its only entry is the bank trampoline
`$FACF`, which no code references.

## Limits

- In a tournament any registry team can be the player's: LEFT / RIGHT on the title
  menu, `--team KEY`, or the tournament's `team`. What its players do not give is
  Nekketsu's there (their stamina, speed and shots), and so are the scenes.
- Art covers a team's players in a match. Poses are the game's 42 (each may have
  up to 16 steps); the scene pictures are the game's.
- Six players a side are on the pitch.
- Kana are written in hiragana or katakana (UTF-8): the game's kana font
  holds あ..ん with dakuten and handakuten. Small kana (ゃ, っ) and the long
  vowel mark have no tile, and are refused with a message.
