/* league.c - a league's table (league.h). */
#include "league.h"

#include <string.h>

static unsigned rnd(EngLeague *l)
{
    l->seed = l->seed * 1664525u + 1013904223u;
    return l->seed >> 16;
}

void eng_league_start(EngLeague *l, const uint8_t *team, int n, uint32_t seed)
{
    memset(l, 0, sizeof *l);
    l->n = n < ENG_LEAGUE_TEAMS ? n : ENG_LEAGUE_TEAMS;
    l->seed = seed;
    for (int i = 0; i < l->n; i++) l->row[i].team = team[i];
}

static void played(EngLeague *l, int a, int b, int ga, int gb)
{
    EngLeagueRow *x = &l->row[a], *y = &l->row[b];
    x->scored = (uint16_t)(x->scored + ga); x->conceded = (uint16_t)(x->conceded + gb);
    y->scored = (uint16_t)(y->scored + gb); y->conceded = (uint16_t)(y->conceded + ga);
    if (ga > gb) { x->won++; y->lost++; }
    else if (ga < gb) { x->lost++; y->won++; }
    else { x->drawn++; y->drawn++; }
    l->met[a][b]++; l->met[b][a]++;
    l->match[l->nmatches++] = (EngLeagueMatch){ (uint8_t)a, (uint8_t)b, (uint8_t)ga, (uint8_t)gb };
}

/* Six chances each; the strongest take about two in five, the weakest one in six. */
static int goals(EngLeague *l, int team)
{
    int n = 0;
    for (int i = 0; i < 6; i++) n += rnd(l) % 100 < 16u + 24u * (unsigned)team / (unsigned)l->n;
    return n;
}

void eng_league_round(EngLeague *l, int opponent, int scored, int conceded)
{
    uint8_t today[ENG_LEAGUE_TEAMS] = { 0 };
    l->nmatches = 0;
    played(l, 0, opponent, scored, conceded);
    today[opponent] = 1;
    l->round++;
    /* The others keep pace: as many matches each, on average, as the player has had, and
     * first those who have met least, then those who have not played today. */
    for (int due = (l->n - 2) * l->round / 2 - (l->n - 2) * (l->round - 1) / 2; due > 0; due--) {
        int a = 0, b = 0, best = 0;
        for (int i = 1; i < l->n; i++)
            for (int k = i + 1; k < l->n; k++) {
                int cost = 1 + 16 * l->met[i][k] + today[i] + today[k];
                if (!best || cost < best) { best = cost; a = i; b = k; }
            }
        today[a]++; today[b]++;
        int ga = goals(l, a), gb = goals(l, b);
        played(l, a, b, ga, gb);
    }
}

int eng_league_points(const EngLeagueRow *r) { return 3 * r->won + r->drawn; }

static int ahead(const EngLeagueRow *a, const EngLeagueRow *b)
{
    int d = eng_league_points(a) - eng_league_points(b);
    if (!d) d = (a->scored - a->conceded) - (b->scored - b->conceded);
    return d ? d : a->scored - b->scored;
}

void eng_league_order(const EngLeague *l, int order[ENG_LEAGUE_TEAMS])
{
    for (int i = 0; i < l->n; i++) {
        int k = i;
        for (; k > 0 && ahead(&l->row[i], &l->row[order[k - 1]]) > 0; k--) order[k] = order[k - 1];
        order[k] = i;
    }
}
