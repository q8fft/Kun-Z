/* league.h - the table of a league (`format = league` of a tournament file).
 *
 * Everybody plays in every round: the player's match is played, the others' are
 * made up by the engine (the official sequel's league has the same two kinds).
 * Three points for a win, one for a draw; then goal difference, then goals.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define ENG_LEAGUE_TEAMS 16

typedef struct {
    uint8_t  team;                      /* id in the game's RAM */
    uint8_t  won, drawn, lost;
    uint16_t scored, conceded;
} EngLeagueRow;

typedef struct { uint8_t a, b, ga, gb; } EngLeagueMatch;

typedef struct {
    int            n, round;            /* teams; rounds played. Row 0 is the player's */
    EngLeagueRow   row[ENG_LEAGUE_TEAMS];
    int            nmatches;            /* of the last round, the player's first */
    EngLeagueMatch match[ENG_LEAGUE_TEAMS];
    uint8_t        met[ENG_LEAGUE_TEAMS][ENG_LEAGUE_TEAMS];
    uint32_t       seed;
} EngLeague;

/* `team[0]` is the player's; the others from the weakest to the strongest. */
void eng_league_start(EngLeague *l, const uint8_t *team, int n, uint32_t seed);
/* One round: the player's result against row `opponent`, and everybody else's matches. */
void eng_league_round(EngLeague *l, int opponent, int scored, int conceded);
int  eng_league_points(const EngLeagueRow *r);
/* Rows from the first place to the last. */
void eng_league_order(const EngLeague *l, int order[ENG_LEAGUE_TEAMS]);
