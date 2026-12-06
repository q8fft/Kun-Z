/* moves.c - content tackles: the file format (moves.h). */
#include "moves.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static EngMove s_move[ENG_MAX_MOVES];
static int     s_count;

int            eng_move_count(void) { return s_count; }
const EngMove *eng_move(int i) { return i >= 0 && i < s_count ? &s_move[i] : NULL; }
const EngMove *eng_move_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++) if (!strcmp(s_move[i].key, key)) return &s_move[i];
    return NULL;
}

int16_t eng_move_scale(int16_t v, uint8_t n)
{
    int32_t r = (int32_t)v * n;
    return (int16_t)(r > 0x7FFF ? 0x7FFF : r < -0x7FFF ? -0x7FFF : r);
}

static bool text(const char *v, char *out, size_t n)
{
    return *v && strlen(v) < n && snprintf(out, n, "%s", v) > 0;
}

static bool number(const char *v, long lo, long hi, uint8_t *out)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (end == v || *end || n < lo || n > hi) return false;
    *out = (uint8_t)n;
    return true;
}

static bool load_file(const char *path, EngMove *m)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    *m = (EngMove){ .launch = 1, .push = 1 };
    char line[256];
    int lineno = 0;
    bool ok = true;
    while (ok && fgets(line, sizeof line, f)) {
        lineno++;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *t = eng_trim(line), *eq = strchr(t, '=');
        if (!*t) continue;
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(t), *v = eng_trim(eq + 1);
        if (!strcmp(k, "key")) ok = text(v, m->key, sizeof m->key);
        else if (!strcmp(k, "title")) ok = text(v, m->title, sizeof m->title);
        else if (!strcmp(k, "sound")) ok = text(v, m->sound, sizeof m->sound);
        else if (!strcmp(k, "damage")) ok = m->has_damage = number(v, 0, 99, &m->damage);
        else if (!strcmp(k, "launch")) ok = number(v, 0, 16, &m->launch);
        else if (!strcmp(k, "push")) ok = number(v, 0, 16, &m->push);
        else if (!strcmp(k, "fall")) ok = m->fall_always = !strcmp(v, "always");
        else if (!strcmp(k, "topple")) { m->topple = !strcmp(v, "yes"); ok = m->topple || !strcmp(v, "no"); }
        else ok = false;
    }
    fclose(f);
    if (!ok) fprintf(stderr, "moves: %s line %d: not understood\n", path, lineno);
    else if (!m->key[0]) { fprintf(stderr, "moves: %s: needs a key\n", path); ok = false; }
    else if (eng_move_by_key(m->key)) { fprintf(stderr, "moves: %s: key %s is taken\n", path, m->key); ok = false; }
    return ok;
}

static bool s_ok;
static void add(const char *path)
{
    if (s_count >= ENG_MAX_MOVES) { fprintf(stderr, "moves: more than %d\n", ENG_MAX_MOVES); s_ok = false; }
    else if (load_file(path, &s_move[s_count])) s_count++;
    else s_ok = false;
}

int eng_moves_load_dir(const char *dir)
{
    s_ok = true;
    eng_each_file(dir, ".move", add);
    return s_ok ? s_count : -1;
}
