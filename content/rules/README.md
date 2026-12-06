# content/rules — match rules defined in data

A `.rules` file changes how practice/VS matches are played. It is chosen at
start:

```powershell
.\builds\windows-x64-dev\NekketsuSoccer.exe .\original\nekketsu_soccer_j.nes --content content --rules golden
```

Without `--rules`, every match is played by the game's own rules, through its
own code.

## Format

```
key         = golden          # file id, chosen with --rules golden
title       = Golden goal     # for people
period      = 1:00            # minutes:seconds, decimal, at most 9:59 (the game: 2:30)
periods     = 4               # 1-9 (the game: 1, in a tournament 2); between two come the strategy
                              #   screen, fresh stamina and a kickoff by the other side
draw        = extra_time      # loss | extra_time (the game: a draw ends the match)
extra       = 0:40            # length of extra time
shootout    = 5               # still level: 1-9 runs a side, one player against the keeper
players     = 11              # 6-16 on each side, the keeper included (the game: 6)
golden_goal = yes             # during extra time the first goal ends the match
goal        = 3               # points for a goal (the game: 1)
knockdown   = 1               # points for knocking an opponent off his feet (the game: 0)
target      = 12              # the first side with this many points wins at once
stadium     = rink            # the content stadium it is played on (practice/VS)
ball        = beach           # the ball it is played with (content/balls)
```

Every key is optional. A missing key keeps the game's rule.

In the game itself, SELECT on the practice/VS **team list** goes through the loaded
rules, and on the **ground screen** through the stadiums; a line above the picture
names the choice. The first choice is always the original game's. Rules with a
`stadium` bring it along.

## How it runs

- The clock is the game's own (`$050F:$050E`). The engine
  sets its starting value at `0F:E886`, where the game sets it.
- When the clock runs out (`06:8D47`) with the scores level and
  `draw = extra_time`, the engine restarts the clock at `extra` instead of
  ending the match. Play goes on from where it stopped, after the whistle.
- With `golden_goal = yes`, a goal in extra time sets the clock to its last
  tick, so the game's own code ends the match at once and shows the score.
- With `players` the engine keeps the men beyond six and trades them with the game's
  six as play comes near them (`engine/crowd.h`). They are the team's bench, or
  doubles of its lineup if it has too few. `tests/crowd_check.py` proves it.
- Extra time that ends level ends the match as the game does, or with `shootout` goes
  on until one side is ahead: the sides take turns, each player starting with the ball
  before the halfway line and six seconds to score. `tests/shootout_check.py` proves it.
- With `goal`, `knockdown` or `target` the score is shown above the clock. Every way
  of felling an opponent counts: a tackle, a shot, or his team mate flying into him.
- Extra time and the golden goal are DESIGNED behaviour: the game has no
  such rule. Everything else is the game's own
  code.

## Proof

`tests/rules_check.py` plays `tests/routes-mod/team6.txt` with
`content/rules/golden.rules` and with a short-period fixture
(`tests/content/rules-gg`). It reads the clock, scores and flow flags every
frame and checks each event against the rules file:

- the clock starts at the period length;
- a match level at the end goes to extra time of the given length;
- a match won in regular time ends at full time;
- a goal in extra time ends the match.

It requires all three outcomes to happen (a win in regular time, extra time,
a golden goal). With `--control` it expects a period one second longer and
must fail.

## Limits for now

- The attract-mode match the game plays by itself on the title screen is a
  practice match, so the chosen rules govern it too.
- Penalties and the speed of the clock need more engine code.

`tests/periods_check.py` does the same for `periods`, in practice and tournament matches.
