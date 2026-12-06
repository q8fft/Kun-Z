# Tournaments

A `.tournament` file is a tournament: its rounds in order, who each round
is against, where it is played, with what music and what rules. Play one
with

```
NekketsuSoccer.exe nekketsu_soccer_j.nes --content content --tournament cup
```

then choose the tournament (1P) on the title screen. Or choose it there: with the
cursor on a tournament row, SELECT goes through the loaded tournaments and LEFT /
RIGHT through the teams you can play it with; two lines above the picture name
the choice. The first choices are the game's own tournament and Nekketsu. Without
a choice, the tournament is the game's own, and loading content changes
nothing in it (`tests/tournament_check.py` compares every frame).

The game's tournament flow runs unchanged: the VS intro, the strategy
screen, the halves, the halftime and result scenes, "retry?" after a loss,
the next round after a win, the ending after the final. Where the game reads
its round tables (`0F:E845` opponent, `0F:E839` ground, `0F:E82D` music,
`0F:E9EB` roster, the final test `0F:E523`, the halftime scene `0F:EC57`, the
bank-4 scene scripts), the engine gives the content round's
value instead (`recomp/extras/tour_glue.c`).

## Format

Values are hex unless the line says otherwise; `#` starts a comment.

```
key   = cup                 # required; letters, digits, _ and -
title = Fukumoto Cup        # optional
rules = cup                 # optional: content/rules/<key>.rules for every
                            #   match; without it the game's (2 x 1:30, a draw
                            #   is a loss)

ending = champions          # optional: a scene (content/scenes) in place of the game's ending
team  = fukumoto            # optional: the player's team (a content team key), unless
                            #   he chooses another; without it Nekketsu

[round]                     # one section per round, 1 to 64 rounds
scenes   = 3                # 0-B: the game's round whose scenes this round
                            #   shows (VS intro, halftime, result scripts) and
                            #   whose values fill every key not given;
                            #   default: the round's own number, B from the
                            #   twelfth round on
opponent = fukumoto         # a team: 01-0C (the game's) or a content team key
stadium  = mud              # 0-5 (a game ground) or a content stadium key
music    = 13               # the match music (a sound id)
roster   = 1                # 0-4: extra lineup members (the game: 0 growing to 4), at
                            #   most as many as the player's team has beyond six
before   = rooftop          # scenes of your own (content/scenes): before the match (once),
halftime = mudtalk          #   at half time,
after    = cheers           #   and after winning it; the final has `ending`
```

- The **last round is the final**: winning it ends the tournament with the
  game's ending; its halftime has the final's music.
- **Continue later**: a content tournament is saved whenever a new round begins. On the
  title menu SELECT then also offers it from there (`ROUND 3, CUP`). The files are in
  `saves` beside the program (`--saves DIR` for another place; `--tournament KEY --continue`
  without the menu).
- The card before a match shows the number of the round being played.
- A lost or drawn match is retried, as in the game.
- A content tournament takes **no password** (the game's name its own twelve rounds).
- `rules` apply to tournament matches only; `--rules` still sets
  practice/VS matches.

## Leagues

`format = league` makes the rounds a season: every match counts, won or lost, and the next
one follows. After each match a table shows where everybody stands.

```
format = league             # the default is `cup`
lost   = sorry              # optional: a scene for a season that did not end in first place
```

- The table has the player's team and every opponent of the file, at most 16 teams. The
  others play each other too, as often as the player's team does; the engine makes up those
  results, and an opponent further down the file is stronger.
- A win gives three points, a draw one. Then goal difference decides, then goals.
- First after the last round: the ending. Otherwise `lost`, and the title screen.
- `after` scenes follow a won match, as in a cup.

## Files

| file | what |
|---|---|
| `cup.tournament` | three rounds: 福本学園 on the mud stadium, team 05 on the rink, the game's final; cup rules (0:20 halves, golden goal) |
| `school.tournament` | a league: six opponents, each met once, two of them on grounds of their own |

## Proof

`tests/league_check.py [--control]` plays a season, a league that is won, and a season
continued after the program was closed, against an independent model of the table.

`python -I tests/tournament_check.py [--control]` plays the cup from
power-on to the ending (`tests/routes-tour/cup.txt`, losses retried) and the
game's own tournament with and without content loaded (from power-on
through round 2, `tournament.txt`, and the final from its password, lost
and retried, `final.txt`), and checks every match against an independent model of
these files and the ROM's tables. `tests/tour_team_check.py` plays with a content
team, chosen on the title menu and by a tournament.
