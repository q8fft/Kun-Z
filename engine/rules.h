/* rules.h - match rules defined by content files.
 *
 * A rules file (content/rules/<key>.rules) changes how a practice/VS match
 * is played. The clock and the period logic are the game's:
 * the clock $050F:$050E (minutes, BCD seconds) is set at
 * 0F:E867 and counted down by 06:8D3A, which ends the period at 0:00 by
 * setting $DE bit 2 (full time; practice has one period).
 *
 *   key         = golden          file id, chosen with --rules golden
 *   title       = Golden goal     for people
 *   period      = 1:00            minutes:seconds (decimal, at most 9:59)
 *   periods     = 4               how many of them, 1-9 (the game: 1, in a tournament 2); between
 *                                 two come the strategy screen, fresh stamina and a kickoff
 *   draw        = extra_time      loss (the game: a draw ends the match) | extra_time
 *   extra       = 0:30            length of the extra period
 *   shootout    = 5               still level at the end: 1-9 runs a side against the keeper (shootout.h)
 *   players     = 11              7-16 on each side, keeper included (crowd.h; the game: 6)
 *   golden_goal = yes             during extra time the first goal ends the match
 *   goal        = 1               points for a goal, 0-9
 *   knockdown   = 1               points each time a player of the other side is
 *                                 knocked off his feet, 0-9 (the game: 0)
 *   target      = 5               the first side with this many points wins, 1-99
 *   stadium     = rink            the stadium it is played in (content/stadiums)
 *   ball        = beach           the ball it is played with (content/balls)
 *
 * With any of `goal`, `knockdown` and `target` the score stands above the clock.
 * Every key is optional; a missing one keeps the game's rule (period 2:30,
 * a draw ends the match, a goal is one point).
 *
 * DESIGNED: extra time and the golden goal do not
 * exist in the game. At the end of the period (06:8D47) with the scores
 * $050B/$050C equal, the engine restarts the clock at `extra` instead of
 * ending the match; play goes on from where it stopped. With golden_goal, a
 * goal during extra time sets the clock to its last tick, so the game's own
 * end-of-period code ends the match at once.
 */
#pragma once
#include "eng.h"

#define ENG_MAX_RULES 16

typedef struct EngRules {
    char    key[32], title[96];
    bool    has_period;
    uint8_t periods;                   /* 0: the game's */
    uint8_t period_min, period_sec;    /* binary */
    bool    extra_time, golden_goal;
    uint8_t extra_min, extra_sec;
    uint8_t shootout;                  /* runs a side, 0: none */
    uint8_t players;                   /* a side, 0: the game's six */
    bool    scoring;                   /* goal, knockdown or target is given */
    uint8_t goal, knockdown, target;
    char    stadium[32], ball[32];
} EngRules;

int             eng_rules_load_dir(const char *dir);
const EngRules *eng_rules_by_key(const char *key);
int             eng_rules_count(void);
const EngRules *eng_rules_at(int i);

enum { SHOOTOUT_NONE, SHOOTOUT_NEXT, SHOOTOUT_RUN };         /* above RUN: ticks since a run failed */

/* Per-match state of the rule logic (reset at each period start). */
typedef struct {
    bool    in_extra, extra_used, won;
    bool    at_break;
    uint8_t period;                    /* being played, from 1 */
    uint8_t score[2];                  /* $050B/$050C when extra time began; in a shootout, in binary */
    uint8_t shootout, runs, runner, total;      /* shootout.c */
    bool    second;                    /* pad 2 has been used in open play */
} EngRulesState;

/* 0F:E886 (STY $050F) in a practice/VS match: the period's minutes for Y;
 * writes the seconds $050E. Resets `st`; the sides kick off in turn ($DE bit 5). */
uint8_t eng_rules_period_start(const EngRules *r, EngRulesState *st, const EngBus *b, uint8_t rom_minutes);

/* 06:8D47, the period has run out: the game ends the match, or it goes on at
 * once, with a shootout's next run, or after a break (the caller then returns from the routine). */
typedef enum { RULES_OVER, RULES_EXTRA, RULES_BREAK, RULES_RUN } EngRulesEnd;
EngRulesEnd eng_rules_period_end(const EngRules *r, EngRulesState *st, const EngBus *b);

/* 06:8E78, the game has counted a goal of `side`: make it worth `goal` points. */
void eng_rules_goal(const EngRules *r, const EngRulesState *st, const EngBus *b, int side);

/* A player of `side` is knocked off his feet (0D:A1F0). */
void eng_rules_knockdown(const EngRules *r, const EngRulesState *st, const EngBus *b, int side);

/* Once per frame: the golden goal, the target. */
void eng_rules_frame(const EngRules *r, EngRulesState *st, const EngBus *b);
