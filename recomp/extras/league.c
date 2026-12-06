/* league.c - a league in the game's tournament (engine/league.h; tour_glue.c runs it).
 *
 * The table is a moment of the scenes' player (scenes.c), drawn here once per round.
 * The machine knows nothing of it: after loading a state the table goes back to the
 * round that state is in (a copy is kept for each).
 */
#include "kunz_extras.h"
#include "registry.h"
#include "cyc_core.h"
#include "tournament.h"
#include "league.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 1024, H = 960, TOP = 150, BOTTOM = 60 };

static EngLeague s_league, s_kept[ENG_TOUR_ROUNDS_MAX + 1];
static char      s_title[96];

void league_begin(const char *title, const uint8_t *team, int n)
{
    snprintf(s_title, sizeof s_title, "%s", title);
    eng_league_start(&s_league, team, n, (uint32_t)reg_frame() | 1);
    s_kept[0] = s_league;
}

/* The table as it was when `round` began (from 0). */
void league_at(int round)
{
    if (s_league.round != round && round <= ENG_TOUR_ROUNDS_MAX && s_kept[round].n) s_league = s_kept[round];
}
bool league_on(void) { return s_league.n > 0; }
void league_end(void) { s_league.n = 0; }

/* The table as text, for a tournament that is continued (progress.c). The teams are the
 * tournament file's, in its order, so only numbers are kept. */
void league_write(FILE *f)
{
    const EngLeague *l = &s_league;
    fprintf(f, "league %d %u\n", l->n, l->seed);
    for (int i = 0; i < l->n; i++) {
        const EngLeagueRow *r = &l->row[i];
        fprintf(f, "%d %d %d %d %d ", r->won, r->drawn, r->lost, r->scored, r->conceded);
        for (int k = 0; k < l->n; k++) fprintf(f, " %d", l->met[i][k]);
        fputc(10, f);
    }
}

bool league_read(FILE *f, int round)
{
    EngLeague l = s_league;
    int n = 0;
    if (fscanf(f, "league %d %u", &n, &l.seed) != 2 || n != l.n || round > ENG_TOUR_ROUNDS_MAX) return false;
    for (int i = 0; i < n; i++) {
        int v[5], met;
        for (int k = 0; k < 5; k++) if (fscanf(f, "%d", &v[k]) != 1) return false;
        l.row[i] = (EngLeagueRow){ l.row[i].team, (uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2], (uint16_t)v[3], (uint16_t)v[4] };
        for (int k = 0; k < n; k++) if (fscanf(f, "%d", &met) != 1) return false; else l.met[i][k] = (uint8_t)met;
    }
    l.round = round;
    s_league = s_kept[round] = l;
    return true;
}

void league_result(uint8_t opponent, int scored, int conceded)
{
    for (int i = 1; i < s_league.n; i++) if (s_league.row[i].team == opponent) { eng_league_round(&s_league, i, scored, conceded); break; }
    if (s_league.round <= ENG_TOUR_ROUNDS_MAX) s_kept[s_league.round] = s_league;
    if (!getenv("KUNZ_TOUR_TRACE")) return;
    int order[ENG_LEAGUE_TEAMS];
    eng_league_order(&s_league, order);
    fprintf(stderr, "league: frame %lu round %d matches", reg_frame(), s_league.round);
    for (int i = 0; i < s_league.nmatches; i++) {
        const EngLeagueMatch *m = &s_league.match[i];
        fprintf(stderr, " %02X-%02X:%d-%d", s_league.row[m->a].team, s_league.row[m->b].team, m->ga, m->gb);
    }
    fputs(" table", stderr);
    for (int i = 0; i < s_league.n; i++) {
        const EngLeagueRow *r = &s_league.row[order[i]];
        fprintf(stderr, " %02X:%d:%d:%d:%d:%d:%d", r->team, r->won, r->drawn, r->lost, r->scored, r->conceded, eng_league_points(r));
    }
    fputc('\n', stderr);
}

bool league_won(void)
{
    int order[ENG_LEAGUE_TEAMS];
    eng_league_order(&s_league, order);
    return order[0] == 0;
}

/* ---- the table's picture ------------------------------------------------------------- */

static void words(uint32_t *out, int x, int y, int w, int h, int size, bool centre, uint32_t colour, const char *say)
{
    uint8_t *mask = malloc((size_t)(w * h));
    if (!mask) return;
    kunz_text(mask, w, h, 0, size, centre, "", say);
    for (int j = 0; j < h && y + j < H; j++)
        for (int i = 0; i < w && x + i < W; i++) {
            uint32_t *d = &out[(y + j) * W + x + i], a = mask[j * w + i], c = 0xFF000000u;
            for (int s = 0; s < 24; s += 8) c |= (((colour >> s & 255) * a + (*d >> s & 255) * (255 - a)) / 255) << s;
            *d = c;
        }
    free(mask);
}

static void box(uint32_t *out, int x, int y, int w, int h, uint32_t colour)
{
    for (int j = y; j < y + h && j < H; j++) for (int i = x; i < x + w && i < W; i++) out[j * W + i] = 0xFF000000u | colour;
}

void league_draw(uint32_t *out)
{
    static const struct { const char *head; int x, w; } COL[] = {
        { "W", 560, 60 }, { "D", 620, 60 }, { "L", 680, 60 }, { "GOALS", 740, 130 }, { "POINTS", 870, 120 } };
    int order[ENG_LEAGUE_TEAMS], high = (H - TOP - BOTTOM) / s_league.n;
    if (high > 84) high = 84;
    eng_league_order(&s_league, order);
    box(out, 0, 0, W, H, 0x102840);
    box(out, 0, 0, W, 84, 0xD03020);
    box(out, 0, 84, W, 6, 0xFFFFFF);
    words(out, 40, 14, W - 80, 58, 46, true, 0xFFFFFF, s_title);
    for (unsigned k = 0; k < sizeof COL / sizeof *COL; k++) words(out, COL[k].x, TOP - 44, COL[k].w, 36, 26, true, 0xA0C8F0, COL[k].head);
    for (int i = 0; i < s_league.n; i++) {
        const EngLeagueRow *r = &s_league.row[order[i]];
        const RegTeam *t = reg_by_id(r->team);
        char text[96], id[4];
        int y = TOP + i * high, size = high > 40 ? high * 3 / 5 : high * 4 / 5;
        bool you = order[i] == 0;
        box(out, 24, y + 2, W - 48, high - 4, you ? 0xF0C020 : i & 1 ? 0x183858 : 0x204870);
        uint32_t ink = you ? 0x201000 : 0xFFFFFF;
        snprintf(text, sizeof text, "%d", i + 1);
        words(out, 32, y, 60, high, size, true, ink, text);
        snprintf(id, sizeof id, "%02X", r->team);
        art_player(out, W, H, t ? t->key : id, 0, 0, true, 120, y + high - 6, high >= 72 ? 2 : 1);
        if (t) snprintf(text, sizeof text, "%s", t->display[0] ? t->display : t->title);
        else if (!reg_orig_name(r->team, text, sizeof text)) snprintf(text, sizeof text, "%02X", r->team);
        words(out, 170, y, 380, high, size, false, ink, text);
        for (int k = 0; k < 5; k++) {
            if (k == 3) snprintf(text, sizeof text, "%d-%d", r->scored, r->conceded);
            else snprintf(text, sizeof text, "%d", k == 0 ? r->won : k == 1 ? r->drawn : k == 2 ? r->lost : eng_league_points(r));
            words(out, COL[k].x, y, COL[k].w, high, size, true, ink, text);
        }
    }
}
