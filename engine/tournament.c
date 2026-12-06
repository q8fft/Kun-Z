/* tournament.c - content tournaments: loader and defaults (tournament.h). */
#include "tournament.h"
#include "files.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static EngTournament s_t[ENG_MAX_TOURNAMENTS];
static int           s_count;

bool eng_tour_window_original(EngRomByte rom, void *user, EngTourWindow *w)
{
    for (unsigned i = 0; i < ENG_TOUR_ORIGINAL; i++) {
        w->opponent[i] = rom(user, 15, (uint16_t)(0xE845 + i));
        w->ground[i] = rom(user, 15, (uint16_t)(0xE839 + i));
        w->music[i] = rom(user, 15, (uint16_t)(0xE82D + i));
        w->roster[i] = rom(user, 15, (uint16_t)(0xE9EB + i));
    }
    /* The game's shape: twelve different opponents 01-0C, grounds
     * 0-5, rosters 0-4 growing to 4 in the final. Anything else is another ROM. */
    unsigned seen = 0;
    for (unsigned i = 0; i < ENG_TOUR_ORIGINAL; i++) {
        if (w->opponent[i] < 1 || w->opponent[i] > 0x0C || w->ground[i] > 5 || w->roster[i] > 4) return false;
        seen |= 1u << w->opponent[i];
    }
    return seen == 0x1FFEu && w->roster[ENG_TOUR_ORIGINAL - 1] == 4;
}

const EngTournament *eng_tournament_at(int i) { return i >= 0 && i < s_count ? &s_t[i] : NULL; }

const EngTournament *eng_tournament_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_t[i].key, key)) return &s_t[i];
    return NULL;
}

static bool hex8(const char *v, unsigned max, uint8_t *out)
{
    unsigned x;
    char e;
    if (!*v || strlen(v) > 2 || sscanf(v, "%x%c", &x, &e) != 1 || x > max) return false;
    *out = (uint8_t)x;
    return true;
}

static bool key_ok(const char *v, size_t cap)
{
    if (!*v || strlen(v) >= cap) return false;
    for (const char *p = v; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '_' && *p != '-') return false;
    return true;
}

static bool load_file(const char *path, EngTournament *t)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    memset(t, 0, sizeof *t);
    bool ok = true;
    EngTourRound *r = NULL;
    char line[512];
    int lineno = 0;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *s = eng_trim(line);
        if (!*s) continue;
        if (!strcmp(s, "[round]")) {
            if (t->nrounds >= ENG_TOUR_ROUNDS_MAX) { fprintf(stderr, "tournaments: %s: more than %d rounds\n", path, ENG_TOUR_ROUNDS_MAX); ok = false; break; }
            r = &t->round[t->nrounds];
            r->scenes = (uint8_t)(t->nrounds < ENG_TOUR_ORIGINAL ? t->nrounds : ENG_TOUR_ORIGINAL - 1);
            t->nrounds++;
            continue;
        }
        char *eq = strchr(s, '=');
        if (!eq) { ok = false; fprintf(stderr, "tournaments: %s line %d: not understood\n", path, lineno); continue; }
        *eq = 0;
        char *k = eng_trim(s), *v = eng_trim(eq + 1);
        bool good = true;
        if (!r) {
            if (!strcmp(k, "key")) good = key_ok(v, sizeof t->key) && snprintf(t->key, sizeof t->key, "%s", v) > 0;
            else if (!strcmp(k, "title")) snprintf(t->title, sizeof t->title, "%s", v);
            else if (!strcmp(k, "rules")) good = key_ok(v, sizeof t->rules_key) && snprintf(t->rules_key, sizeof t->rules_key, "%s", v) > 0;
            else if (!strcmp(k, "team")) good = key_ok(v, sizeof t->team_key) && snprintf(t->team_key, sizeof t->team_key, "%s", v) > 0;
            else if (!strcmp(k, "format")) { t->league = !strcmp(v, "league"); good = t->league || !strcmp(v, "cup"); }
            else if (!strcmp(k, "lost")) good = key_ok(v, sizeof t->lost) && snprintf(t->lost, sizeof t->lost, "%s", v) > 0;
            else if (!strcmp(k, "ending")) good = key_ok(v, sizeof t->ending) && snprintf(t->ending, sizeof t->ending, "%s", v) > 0;
            else good = false;
        } else if (!strcmp(k, "scenes")) good = hex8(v, ENG_TOUR_ORIGINAL - 1, &r->scenes);
        else if (!strcmp(k, "opponent")) {
            if (hex8(v, 0x0C, &r->opponent) && r->opponent >= 1) r->has_opponent = true;
            else if (key_ok(v, sizeof r->opponent_key)) snprintf(r->opponent_key, sizeof r->opponent_key, "%s", v);
            else good = false;
        } else if (!strcmp(k, "stadium")) {
            if (strlen(v) == 1 && hex8(v, 5, &r->ground)) r->has_ground = true;
            else if (key_ok(v, sizeof r->stadium_key)) snprintf(r->stadium_key, sizeof r->stadium_key, "%s", v);
            else good = false;
        } else if (!strcmp(k, "music")) good = r->has_music = hex8(v, 0xFF, &r->music);
        else if (!strcmp(k, "roster")) good = r->has_roster = hex8(v, 4, &r->roster);
        else if (!strcmp(k, "before") || !strcmp(k, "halftime") || !strcmp(k, "after")) {
            char *to = k[0] == 'b' ? r->before : k[0] == 'h' ? r->halftime : r->after;
            good = key_ok(v, sizeof r->before) && snprintf(to, sizeof r->before, "%s", v) > 0;
        }
        else good = false;
        if (!good) { ok = false; fprintf(stderr, "tournaments: %s line %d: bad '%s = %s'\n", path, lineno, k, v); }
    }
    fclose(f);
    if (!t->key[0]) { fprintf(stderr, "tournaments: %s: no key\n", path); ok = false; }
    if (!t->nrounds) { fprintf(stderr, "tournaments: %s: no [round]\n", path); ok = false; }
    return ok;
}

static void add(const char *path)
{
    if (s_count >= ENG_MAX_TOURNAMENTS) { fprintf(stderr, "tournaments: more than %d; %s skipped\n", ENG_MAX_TOURNAMENTS, path); return; }
    if (load_file(path, &s_t[s_count])) s_count++;
    else fprintf(stderr, "tournaments: %s not loaded\n", path);
}

int eng_tournaments_load_dir(const char *dir)
{
    eng_each_file(dir, ".tournament", add);
    return s_count;
}

static void defaults(EngTournament *t, const EngTourWindow *w)
{
    for (int i = 0; i < t->nrounds; i++) {
        EngTourRound *r = &t->round[i];
        uint8_t s = r->scenes;
        if (!r->has_opponent && !r->opponent_key[0]) { r->opponent = w->opponent[s]; r->has_opponent = true; }
        if (!r->has_ground && !r->stadium_key[0]) { r->ground = w->ground[s]; r->has_ground = true; }
        if (!r->has_music) { r->music = w->music[s]; r->has_music = true; }
        if (!r->has_roster) { r->roster = w->roster[s]; r->has_roster = true; }
    }
}

void eng_tournaments_bind(const EngTourWindow *w)
{
    for (int i = 0; i < s_count; i++) defaults(&s_t[i], w);
}
