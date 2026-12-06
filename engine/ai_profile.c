/* ai_profile.c - content AI profiles: loader, checks and the draw (ai_profile.h). */
#include "ai_profile.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(_MSC_VER)
#define strtok_s strtok_r
#endif

static EngAiProfile s_prof[ENG_MAX_AI_PROFILES];
static int          s_count;

int eng_ai_profile_count(void) { return s_count; }

const EngAiProfile *eng_ai_profile_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_prof[i].key, key)) return &s_prof[i];
    return NULL;
}

const EngAiProfile *eng_ai_profile_by_class(uint8_t cls)
{
    int i = cls - ENG_CLASSES;
    return cls >= ENG_CLASSES && i < s_count ? &s_prof[i] : NULL;
}

/* ---- loader -------------------------------------------------------------------- */

static bool load_file(const char *path, EngAiProfile *p)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    memset(p, 0, sizeof(*p));
    p->base = 0xFF;
    char line[256];
    int type = -1, lineno = 0;
    bool ok = true;
    while (ok && fgets(line, sizeof(line), f)) {
        lineno++;
        char *h = strchr(line, '#');
        if (h) *h = 0;
        char *t = eng_trim(line);
        if (!*t) continue;
        unsigned n;
        if (sscanf(t, "[type %x]", &n) == 1) {
            ok = n < ENG_AI_TYPES && !p->has[n];
            type = (int)n;
            continue;
        }
        char *eq = strchr(t, '=');
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(t), *v = eng_trim(eq + 1);
        if (type >= 0) {
            if (strcmp(k, "chance")) { ok = false; break; }
            unsigned sum = 0, cnt = 0;
            char *save = NULL, *w = strtok_s(v, " \t", &save);
            while (w && ok) {
                char *end;
                long c = strtol(w, &end, 10);                 /* decimal percent */
                ok = *end == 0 && c >= 0 && c <= 100 && cnt < ENG_AI_MAX_OUTCOMES;
                if (ok) { p->chance[type][cnt++] = (uint8_t)c; sum += (unsigned)c; }
                w = strtok_s(NULL, " \t", &save);
            }
            ok = ok && cnt > 0 && sum == 100;
            if (ok) { p->has[type] = true; p->n[type] = (uint8_t)cnt; }
        } else if (!strcmp(k, "key")) {
            ok = *v && strlen(v) < sizeof(p->key);
            if (ok) snprintf(p->key, sizeof(p->key), "%s", v);
        } else if (!strcmp(k, "title")) {
            snprintf(p->title, sizeof(p->title), "%s", v);
        } else if (!strcmp(k, "base")) {
            char *end;
            long b = strtol(v, &end, 16);
            ok = *end == 0 && b >= 0 && b < ENG_CLASSES;
            if (ok) p->base = (uint8_t)b;
        } else ok = false;
    }
    fclose(f);
    if (!ok) fprintf(stderr, "ai: %s line %d: not understood (chances are decimal and sum to 100)\n", path, lineno);
    else if (!p->key[0] || p->base == 0xFF) { fprintf(stderr, "ai: %s: needs a key and a base class\n", path); ok = false; }
    return ok;
}

static int by_key(const void *a, const void *b) { return strcmp(((const EngAiProfile *)a)->key, ((const EngAiProfile *)b)->key); }

static void add(const char *path)
{
    if (s_count < ENG_MAX_AI_PROFILES && load_file(path, &s_prof[s_count])) s_count++;
}

int eng_ai_profiles_load_dir(const char *dir)
{
    int first = s_count;                    /* classes given to an earlier pack's profiles stay */
    eng_each_file(dir, ".ai", add);
    qsort(s_prof + first, (size_t)(s_count - first), sizeof(EngAiProfile), by_key);
    for (int i = first; i < s_count; i++) {
        s_prof[i].cls = (uint8_t)(ENG_CLASSES + i);
        if (eng_ai_profile_by_key(s_prof[i].key) != &s_prof[i]) fprintf(stderr, "ai: duplicate key %s\n", s_prof[i].key);
    }
    return s_count;
}

/* ---- the original's outcome range ------------------------------------------------ */

/* 05:AE7F's walk without side effects: outcome for BCD roll `bcd`. */
static uint8_t walk(const EngContent *c, uint16_t start, uint8_t bcd)
{
    uint8_t a = 0;
    for (unsigned idx = 0; idx < 256; idx++) {
        uint8_t m;
        if (!eng_ai_stream_byte(c, (uint16_t)(start + idx), &m)) return 0xFF;
        unsigned lo = (a & 0x0Fu) + (m & 0x0Fu), hi = a & 0xF0u;
        if (lo >= 10) { lo -= 10; hi += 0x10; }
        unsigned s = (m & 0xF0u) + hi;
        if (s > 0xFF) return (uint8_t)idx;                       /* carry: $99 */
        a = (uint8_t)(s | lo);
        if (a >= 0xA0) return (uint8_t)idx;
        if (a != 0 && a >= bcd) return (uint8_t)idx;
    }
    return 0xFF;
}

uint8_t eng_ai_outcomes(const EngContent *c, uint8_t t)
{
    if (t >= ENG_AI_TYPES || !c->loaded) return 0;
    uint8_t most = 0;
    for (unsigned cls = 0; cls < ENG_CLASSES; cls++) {
        uint16_t start = (uint16_t)(c->ai_type[t].ptr + (unsigned)c->ai_type[t].size * cls);
        for (unsigned r = 0; r < 100; r++) {
            uint8_t o = walk(c, start, (uint8_t)((r / 10) << 4 | (r % 10)));
            if (o != 0xFF && o + 1u > most) most = (uint8_t)(o + 1);
        }
    }
    return most;
}

int eng_ai_profiles_check(const EngContent *c)
{
    int dropped = 0;
    for (int i = 0; i < s_count; i++)
        for (uint8_t t = 0; t < ENG_AI_TYPES; t++) {
            if (!s_prof[i].has[t]) continue;
            uint8_t most = eng_ai_outcomes(c, t);
            if (s_prof[i].n[t] > most) {
                fprintf(stderr, "ai: %s type %02X lists %u outcomes; the game's callers know %u. Using base %02X for it\n",
                        s_prof[i].key, t, s_prof[i].n[t], most, s_prof[i].base);
                s_prof[i].has[t] = false;
                dropped++;
            }
        }
    return dropped;
}

uint8_t eng_ai_profile_outcome(const EngAiProfile *p, uint8_t t, uint8_t roll)
{
    unsigned sum = 0;
    for (uint8_t i = 0; i < p->n[t]; i++) {
        sum += p->chance[t][i];
        if (roll < sum) return i;
    }
    return (uint8_t)(p->n[t] - 1);
}
