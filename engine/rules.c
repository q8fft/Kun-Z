/* rules.c - content match rules: loader and the period logic (rules.h). */
#include "rules.h"
#include "shootout.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static EngRules s_rules[ENG_MAX_RULES];
static int      s_count;

int             eng_rules_count(void) { return s_count; }
const EngRules *eng_rules_at(int i) { return i >= 0 && i < s_count ? &s_rules[i] : NULL; }
const EngRules *eng_rules_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_rules[i].key, key)) return &s_rules[i];
    return NULL;
}

/* "m:ss", decimal, 0:01 .. 9:59 */
static bool clock_value(const char *v, uint8_t *m, uint8_t *s)
{
    unsigned a, b;
    char tail;
    if (sscanf(v, "%u:%u%c", &a, &b, &tail) != 2 || a > 9 || b > 59 || a + b == 0) return false;
    *m = (uint8_t)a; *s = (uint8_t)b;
    return true;
}

static bool points(const char *v, long lo, long hi, EngRules *r, uint8_t *out)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (end == v || *end || n < lo || n > hi) return false;
    *out = (uint8_t)n;
    return r->scoring = true;
}

static bool load_file(const char *path, EngRules *r)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    memset(r, 0, sizeof(*r));
    r->goal = 1;
    char line[256];
    int lineno = 0;
    bool ok = true;
    while (ok && fgets(line, sizeof(line), f)) {
        lineno++;
        char *h = strchr(line, '#');
        if (h) *h = 0;
        char *t = eng_trim(line);
        if (!*t) continue;
        char *eq = strchr(t, '=');
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(t), *v = eng_trim(eq + 1);
        if (!strcmp(k, "key")) { ok = *v && strlen(v) < sizeof(r->key); if (ok) snprintf(r->key, sizeof(r->key), "%s", v); }
        else if (!strcmp(k, "title")) snprintf(r->title, sizeof(r->title), "%s", v);
        else if (!strcmp(k, "period")) ok = r->has_period = clock_value(v, &r->period_min, &r->period_sec);
        else if (!strcmp(k, "periods")) { ok = strlen(v) == 1 && *v >= '1' && *v <= '9'; r->periods = (uint8_t)(*v - '0'); }
        else if (!strcmp(k, "shootout")) { ok = strlen(v) == 1 && *v >= '1' && *v <= '9'; r->shootout = (uint8_t)(*v - '0'); }
        else if (!strcmp(k, "players")) { int n = atoi(v); ok = n >= 6 && n <= 16; r->players = (uint8_t)n; }
        else if (!strcmp(k, "extra")) ok = clock_value(v, &r->extra_min, &r->extra_sec);
        else if (!strcmp(k, "goal")) ok = points(v, 0, 9, r, &r->goal);
        else if (!strcmp(k, "knockdown")) ok = points(v, 0, 9, r, &r->knockdown);
        else if (!strcmp(k, "target")) ok = points(v, 1, 99, r, &r->target);
        else if (!strcmp(k, "stadium")) { ok = *v && strlen(v) < sizeof(r->stadium); if (ok) snprintf(r->stadium, sizeof(r->stadium), "%s", v); }
        else if (!strcmp(k, "ball")) { ok = *v && strlen(v) < sizeof(r->ball); if (ok) snprintf(r->ball, sizeof(r->ball), "%s", v); }
        else if (!strcmp(k, "draw")) {
            if (!strcmp(v, "loss")) r->extra_time = false;
            else if (!strcmp(v, "extra_time")) r->extra_time = true;
            else ok = false;
        }
        else if (!strcmp(k, "golden_goal")) {
            if (!strcmp(v, "yes")) r->golden_goal = true;
            else if (!strcmp(v, "no")) r->golden_goal = false;
            else ok = false;
        }
        else ok = false;
    }
    fclose(f);
    if (!ok) fprintf(stderr, "rules: %s line %d: not understood\n", path, lineno);
    else if (!r->key[0]) { fprintf(stderr, "rules: %s: needs a key\n", path); ok = false; }
    else if (r->extra_time && r->extra_min + r->extra_sec == 0) { fprintf(stderr, "rules: %s: draw = extra_time needs `extra`\n", path); ok = false; }
    return ok;
}

static void add(const char *path)
{
    if (s_count < ENG_MAX_RULES && load_file(path, &s_rules[s_count])) s_count++;
}

int eng_rules_load_dir(const char *dir)
{
    eng_each_file(dir, ".rules", add);
    return s_count;
}

static uint8_t bcd(uint8_t v) { return (uint8_t)((v / 10) << 4 | (v % 10)); }

uint8_t eng_rules_period_start(const EngRules *r, EngRulesState *st, const EngBus *b, uint8_t rom_minutes)
{
    uint8_t period = (uint8_t)(st->at_break ? st->period + 1 : 1), de = eng_rd(b, 0x00DE);
    memset(st, 0, sizeof(*st));
    st->period = period;
    eng_wr(b, 0x00DE, (uint8_t)(period & 1 ? de & ~0x20 : de | 0x20));
    if (!r->has_period) return rom_minutes;
    eng_wr(b, 0x050E, bcd(r->period_sec));
    return r->period_min;
}

EngRulesEnd eng_rules_period_end(const EngRules *r, EngRulesState *st, const EngBus *b)
{
    uint8_t s1 = eng_rd(b, 0x050B), s2 = eng_rd(b, 0x050C), de = eng_rd(b, 0x00DE);
    bool practice = (eng_rd(b, 0x00DD) & 0x80) != 0;
    if (st->shootout && !st->won) {
        if (!eng_shootout_time(r, st, b)) return RULES_RUN;
        st->won = true;
    }
    if (!st->won && !st->extra_used && st->period < (r->periods ? r->periods : practice ? 1 : 2)) {
        st->at_break = true;
        eng_wr(b, 0x00DE, de | 0x10);            /* as the game after a first half: 0F:E4C4 */
        return RULES_BREAK;
    }
    if (r->shootout && !st->won && s1 == s2 && (!r->extra_time || st->extra_used)) {
        eng_shootout_begin(st, b);
        return RULES_RUN;
    }
    if (!r->extra_time || st->extra_used || st->won || s1 != s2) {
        eng_wr(b, 0x00DE, (uint8_t)(practice ? de & ~0x20 : de | 0x20));        /* a last half, to the game */
        return RULES_OVER;
    }
    st->extra_used = st->in_extra = true;
    st->score[0] = s1; st->score[1] = s2;
    eng_wr(b, 0x050F, r->extra_min);
    eng_wr(b, 0x050E, bcd(r->extra_sec));
    eng_wr(b, 0x050D, 0x20);                     /* a full game second, as 06:8D73 */
    return RULES_EXTRA;
}

/* Scores are BCD and stop at 99, as in the game (06:8E5A). */
static int score(const EngBus *b, int side)
{
    uint8_t v = eng_rd(b, (uint16_t)(0x050B + side));
    return (v >> 4) * 10 + (v & 15);
}
static void add_points(const EngBus *b, int side, int n)
{
    n += score(b, side);
    eng_wr(b, (uint16_t)(0x050B + side), bcd((uint8_t)(n > 99 ? 99 : n)));
}

void eng_rules_goal(const EngRules *r, const EngRulesState *st, const EngBus *b, int side)
{
    if (!st->shootout) add_points(b, side, r->goal - 1);
}

void eng_rules_knockdown(const EngRules *r, const EngRulesState *st, const EngBus *b, int side)
{
    if (r->knockdown && !st->shootout && (eng_rd(b, 0x050F) | eng_rd(b, 0x050E))) add_points(b, !side, r->knockdown);
}

void eng_rules_frame(const EngRules *r, EngRulesState *st, const EngBus *b)
{
    bool golden = st->in_extra && r->golden_goal
                  && (eng_rd(b, 0x050B) != st->score[0] || eng_rd(b, 0x050C) != st->score[1]);
    bool target = r->target && !st->won && !st->shootout && (score(b, 0) >= r->target || score(b, 1) >= r->target);
    if (!golden && !target && !(!st->won && eng_shootout_goal(r, st, b))) return;
    st->in_extra = false;                        /* it is decided: the next clock tick ends the match */
    st->won = true;
    eng_wr(b, 0x050F, 0);
    eng_wr(b, 0x050E, 0);
    eng_wr(b, 0x050D, 1);
}
