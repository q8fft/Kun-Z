/* scene.c - reads content/scenes (scene.h). */
#include "scene.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static EngScene *s_scene[ENG_MAX_SCENES];
static int       s_count;
static bool      s_ok;

const EngScene *eng_scene_at(int i) { return i >= 0 && i < s_count ? s_scene[i] : NULL; }
const EngScene *eng_scene_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++) if (!strcmp(s_scene[i]->key, key)) return s_scene[i];
    return NULL;
}
const EngScene *eng_scene_replacing(int id)
{
    for (int i = 0; i < s_count; i++) if (s_scene[i]->replaces == id) return s_scene[i];
    return NULL;
}

/* Room for one more of `n` things of `size` in *p, `have` of them kept: twice as much each time. */
static bool grow(void **p, int n, int *have, size_t size, int most)
{
    if (n < *have) return true;
    if (n >= most) return false;
    int more = *have ? *have * 2 : 8;
    if (more > most) more = most;
    void *q = realloc(*p, (size_t)more * size);
    if (!q) return false;
    memset((char *)q + (size_t)*have * size, 0, (size_t)(more - *have) * size);
    *p = q;
    *have = more;
    return true;
}

static bool text(const char *v, char *out, size_t n) { return *v && strlen(v) < n && snprintf(out, n, "%s", v) > 0; }
static bool yes(const char *v, bool *out) { *out = !strcmp(v, "yes"); return *out || !strcmp(v, "no"); }

static bool number(const char *v, float lo, float hi, float *out)
{
    char *end;
    if (!v) return false;
    *out = strtof(v, &end);
    return end != v && !*end && *out >= lo && *out <= hi;
}

static char *poses(char *next, uint8_t *pose, uint8_t *hold, uint8_t *n)     /* "1 2 3/8 2 ...": the word after them */
{
    float v, h;
    for (*n = 0; next; next = strtok(NULL, " ")) {
        char *slash = strchr(next, '/');
        if (slash) *slash = 0;
        if (!number(next, 0, 255, &v) || (slash && !number(slash + 1, 1, 255, &h))) { if (slash) *slash = '/'; break; }
        if (*n == ENG_ACTOR_POSES) return "?";
        if (hold) hold[*n] = slash ? (uint8_t)h : 0;
        pose[(*n)++] = (uint8_t)v;
    }
    return *n ? next : "?";
}

/* "2", "-1", "1/3": dots a frame, as a fraction. */
static bool rate(const char *v, int16_t *num, uint8_t *den)
{
    char *end;
    if (!v) return false;
    long a = strtol(v, &end, 10), b = 1;
    if (end == v) return false;
    if (*end == '/') { const char *d = end + 1; b = strtol(d, &end, 10); if (end == d || b < 1 || b > 255) return false; }
    if (*end || a < -255 || a > 255) return false;
    *num = (int16_t)a;
    *den = (uint8_t)b;
    return true;
}

/* "at X Y to X Y steps N size N pose N N N right", each part optional. */
static bool actor_words(EngActor *a, char *word)
{
    bool moves = false;
    a->size = 1;
    a->steps = 1;
    a->every = 8;
    while (word) {
        char *next = strtok(NULL, " ");
        float n;
        if (!strcmp(word, "right")) a->right = true;
        else if (!strcmp(word, "at") || !strcmp(word, "to")) {
            bool to = word[0] == 't';
            if (!number(next, -4096, 4096, to ? &a->to_x : &a->x) || !number(strtok(NULL, " "), -4096, 4096, to ? &a->to_y : &a->y)) return false;
            moves |= to;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "steps")) {
            if (!number(next, 1, 255, &n)) return false;
            a->steps = (uint8_t)n;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "size")) {
            if (!number(next, 0.1f, 16, &a->size)) return false;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "pose")) {
            next = poses(next, a->pose, NULL, &a->nposes);
        } else if (!strcmp(word, "every")) {
            if (!number(next, 1, 240, &n)) return false;
            a->every = (uint8_t)n;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "from") || !strcmp(word, "until")) {
            if (!number(next, 0, 1e7f, &n)) return false;
            *(word[0] == 'f' ? &a->from : &a->until) = (unsigned)n;
            next = strtok(NULL, " ");
        } else return false;
        word = next;
    }
    if (!moves) { a->to_x = a->x; a->to_y = a->y; }
    return true;
}

static bool actor(EngMoment *m, const char *path, char *v, bool player)
{
    if (m->nactors == ENG_MOMENT_ACTORS) return false;
    EngActor *a = &m->actor[m->nactors++];
    char *word = strtok(v, " ");
    if (!word) return false;
    if (player) {
        float n;
        if (!text(word, a->team, sizeof a->team) || !number(strtok(NULL, " "), 1, 24, &n)) return false;
        a->member = (uint8_t)n;
    } else {                                            /* next to the file */
        const char *slash = strrchr(path, '/');
        int dir = slash ? (int)(slash - path) + 1 : 0;
        if (snprintf(a->picture, sizeof a->picture, "%.*s%s", dir, path, word) >= (int)sizeof a->picture) return false;
    }
    return actor_words(a, strtok(NULL, " "));
}

/* A step `by`: the whole dots it has gone after n of its frames. It moves in its first frame and then on every per-th;
 * `after` counts the moves it had made before, which decide where the fractions fall (C division, toward zero). */
long eng_step_gone(const EngStep *s, int axis, unsigned long n)
{
    long moves = s->per > 1 ? (long)((n + s->per - 1) / s->per) : (long)n, a = s->after;
    return (a + moves) * s->num[axis] / s->den[axis] - a * s->num[axis] / s->den[axis];
}

/* "FRAMES to X Y pose N N every N left|right sound KEY", each part but the first optional: as it was before. */
static int s_have_steps;                                /* of the actor being read */
static bool step(EngActor *a, char *v)
{
    float n;
    if (!a->nsteps) s_have_steps = 0;
    if (!grow((void **)&a->step, a->nsteps, &s_have_steps, sizeof *a->step, ENG_ACTOR_STEPS)) return false;
    EngStep *s = &a->step[a->nsteps], *was = a->nsteps ? s - 1 : NULL;
    if (was) {
        *s = *was; s->sound[0] = 0;
        if (s->by) for (int i = 0; i < 2; i++) (&s->x)[i] += (float)eng_step_gone(s, i, s->frames);                  /* where the last left him */
        s->by = false; s->per = 0; s->after = 0;
    }
    else { s->x = a->x; s->y = a->y; s->nposes = a->nposes; s->every = a->every; s->right = a->right; memcpy(s->pose, a->pose, sizeof s->pose); memset(s->hold, 0, sizeof s->hold); }
    if (!number(strtok(v, " "), 0, 1e6f, &n)) return false;
    s->frames = (unsigned)n;
    for (char *word = strtok(NULL, " "); word; ) {
        char *next = strtok(NULL, " ");
        if (!strcmp(word, "right") || !strcmp(word, "left")) s->right = word[0] == 'r';
        else if (!strcmp(word, "to")) {
            if (!number(next, -4096, 4096, &s->x) || !number(strtok(NULL, " "), -4096, 4096, &s->y)) return false;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "by")) {
            if (!rate(next, &s->num[0], &s->den[0]) || !rate(strtok(NULL, " "), &s->num[1], &s->den[1])) return false;
            s->by = true;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "per") || !strcmp(word, "after")) {
            if (!number(next, word[0] == 'p' ? 1 : 0, word[0] == 'p' ? 255 : 65535, &n)) return false;
            if (word[0] == 'p') s->per = (uint8_t)n; else s->after = (uint16_t)n;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "pose")) next = poses(next, s->pose, s->hold, &s->nposes);
        else if (!strcmp(word, "every")) {
            if (!number(next, 1, 240, &n)) return false;
            s->every = (uint8_t)n;
            next = strtok(NULL, " ");
        } else if (!strcmp(word, "sound")) {
            if (!next || !text(next, s->sound, sizeof s->sound)) return false;
            next = strtok(NULL, " ");
        } else return false;
        word = next;
    }
    a->nsteps++;                                        /* a step `by` keeps in x, y where it begins */
    return true;
}

static bool moment_key(EngMoment *m, const char *path, const char *k, char *v)
{
    float n;
    if (!strcmp(k, "time")) return number(v, 0, 600, &m->time);
    if (!strcmp(k, "wait")) return !strcmp(v, "forever") ? (m->wait = m->forever = true) : yes(v, &m->wait);
    if (!strcmp(k, "caption")) return text(v, m->caption, sizeof m->caption);
    if (!strcmp(k, "music")) return text(v, m->music, sizeof m->music);
    if (!strcmp(k, "sound")) {                          /* "KEY", or "KEY at FRAME" */
        char *at = strstr(v, " at ");
        if (!at) return text(v, m->sound, sizeof m->sound);
        *at = 0;
        int have = m->ncues ? m->ncues : 0;
        for (have = 8; have < m->ncues; have *= 2) {}
        if (!m->ncues) have = 0;
        if (!grow((void **)&m->cue, m->ncues, &have, sizeof *m->cue, ENG_MOMENT_CUES) || !number(eng_trim(at + 4), 0, 1e7f, &n)) return false;
        EngCue *c = &m->cue[m->ncues++];
        c->frame = (unsigned)n;
        return text(eng_trim(v), c->key, sizeof c->key);
    }
    if (!strcmp(k, "words")) {                          /* "FRAME WORDS" */
        char *end;
        unsigned long f = strtoul(v, &end, 10);
        if (end == v || (*end && *end != ' ')) return false;
        int have = 0;
        for (have = m->nwords ? 8 : 0; have && have < m->nwords; have *= 2) {}
        if (!grow((void **)&m->words, m->nwords, &have, sizeof *m->words, ENG_WORDS)) return false;
        EngWords *w = &m->words[m->nwords];
        w->frame = (unsigned)f;
        if (!(w->text = strdup(*end ? end + 1 : end))) return false;      /* blanks before the words are letters too */
        for (size_t n = strlen(w->text); n && (w->text[n - 1] == 32 || w->text[n - 1] == 9 || w->text[n - 1] == 13); n--) w->text[n - 1] = 0;   /* blank, tab, CR */
        m->nwords++;
        return true;
    }
    if (!strcmp(k, "shake")) return number(v, 0, 32, &n) && (m->shake = (uint8_t)n, true);
    if (!strcmp(k, "fade")) {                           /* "in", "out" or "both", how many frames, and `game`: in the game's steps */
        char *space = strchr(v, ' '), *how = space ? strchr(space + 1, ' ') : NULL;
        if (how) { *how = 0; if (strcmp(eng_trim(how + 1), "game")) return false; m->fade_game = true; }
        if (space) { *space = 0; if (!number(space + 1, 1, 120, &n)) return false; }
        m->fade = space ? (uint8_t)n : 20;
        m->fade_in = !strcmp(v, "in") || !strcmp(v, "both");
        m->fade_out = !strcmp(v, "out") || !strcmp(v, "both");
        return m->fade_in || m->fade_out;
    }
    if (!strcmp(k, "colour")) {
        char *end;
        m->colour = (uint32_t)strtoul(v, &end, 16);
        return strlen(v) == 6 && !*end;
    }
    if (!strcmp(k, "ink")) {                            /* the colour of the words in the game's letters: "RRGGBB", "RRGGBB from F" */
        char *end, *from = strstr(v, " from ");
        float f = 0;
        if (m->ninks == 8 || (from && !number(eng_trim(from + 6), 0, 1e7f, &f))) return false;
        if (from) *from = 0;
        m->ink[m->ninks] = (uint32_t)strtoul(v, &end, 16) | 1u << 24;
        m->ink_from[m->ninks++] = (unsigned)f;
        return strlen(v) == 6 && !*end;
    }
    if (!strcmp(k, "say")) {                            /* each one a line; it waits for the reader */
        size_t at = strlen(m->say);
        if (!at) m->wait = true;
        return *v && snprintf(m->say + at, sizeof m->say - at, "%s%s", at ? "\n" : "", v) < (int)(sizeof m->say - at);
    }
    if (!strcmp(k, "picture") || !strcmp(k, "player")) return actor(m, path, v, k[1] == 'l');
    EngActor *a = m->nactors ? &m->actor[m->nactors - 1] : NULL;        /* of the one above */
    if (a && !strcmp(k, "step")) return step(a, v);
    if (a && !strcmp(k, "loop")) return yes(v, &a->loop);
    if (a && !strcmp(k, "on")) return number(v, 1, ENG_MOMENT_ACTORS, &n) && (a->on = (uint8_t)n, true);
    return false;
}

static bool top_key(EngScene *s, const char *k, const char *v)
{
    float n;
    if (!strcmp(k, "key")) return text(v, s->key, sizeof s->key);
    if (!strcmp(k, "title")) return text(v, s->title, sizeof s->title);
    if (!strcmp(k, "font")) return text(v, s->font, sizeof s->font);
    if (!strcmp(k, "detail")) return number(v, 1, 4, &n) && (s->detail = (uint8_t)n, true);
    if (!strcmp(k, "letters")) return number(v, 0, 60, &n) && (s->letters = (uint8_t)n, true);
    if (!strcmp(k, "grid")) return yes(v, &s->grid);
    if (!strcmp(k, "letter_sound")) {                   /* the game's sound id, or `none` */
        char *end;
        long id = strtol(v, &end, 16);
        if (!strcmp(v, "none")) { s->letter_sound = -1; return true; }
        if (end == v || *end || id < 0 || id > 0xFF) return false;
        s->letter_sound = (int)id;
        return true;
    }
    if (!strcmp(k, "replaces")) {
        char *end;
        long id = strtol(v, &end, 16);
        if (end == v || *end || id < 1 || id > 0x2B) return false;
        s->replaces = (int)id;
        return true;
    }
    return false;
}

static bool load_file(const char *path, EngScene *s)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char line[1024];
    int lineno = 0;
    bool ok = true;
    int have = 0;
    s->detail = 1;
    s->replaces = -1;
    s->letter_sound = 0x38;                             /* the game's own letter sound */
    while (ok && fgets(line, sizeof line, f)) {
        lineno++;
        char *start = lineno == 1 && !memcmp(line, "\xEF\xBB\xBF", 3) ? line + 3 : line;    /* Notepad's mark */
        char *hash = strchr(start, '#');
        if (hash) *hash = 0;
        char *t = eng_trim(start), *eq = strchr(t, '=');
        if (!*t) continue;
        if (!strcmp(t, "[moment]")) {
            ok = grow((void **)&s->moment, s->nmoments, &have, sizeof *s->moment, ENG_SCENE_MOMENTS);
            if (ok) s->moment[s->nmoments++].time = 3;
            continue;
        }
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(t), *v = eng_trim(eq + 1);
        ok = s->nmoments ? moment_key(&s->moment[s->nmoments - 1], path, k, v) : top_key(s, k, v);
    }
    fclose(f);
    if (!ok) fprintf(stderr, "scenes: %s line %d: not understood\n", path, lineno);
    else if (!s->key[0] || !s->nmoments) { fprintf(stderr, "scenes: %s: needs a key and a [moment]\n", path); ok = false; }
    else if (eng_scene_by_key(s->key)) { fprintf(stderr, "scenes: %s: key %s is taken\n", path, s->key); ok = false; }
    return ok;
}

static void add(const char *path)
{
    if (s_count == ENG_MAX_SCENES) { fprintf(stderr, "scenes: more than %d\n", ENG_MAX_SCENES); s_ok = false; return; }
    EngScene *s = calloc(1, sizeof *s);
    if (s) s->moment = calloc(ENG_SCENE_MOMENTS, sizeof *s->moment);
    if (s && s->moment && load_file(path, s)) { s_scene[s_count++] = s; return; }
    for (int i = 0; s && s->moment && i < s->nmoments; i++) for (int a = 0; a < ENG_MOMENT_ACTORS; a++) free(s->moment[i].actor[a].step);
    if (s) free(s->moment);
    free(s);
    s_ok = false;
}

int eng_scenes_load_dir(const char *dir)
{
    s_ok = true;
    eng_each_file(dir, ".scene", add);
    return s_ok ? s_count : -1;
}
