/* techniques.c - players' own actions (techniques.h). */
#include "techniques.h"
#include "files.h"
#include "motion.h"
#include "moves.h"
#include "shots.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PLAYERS = 12, BALL = 12, POSES = 42, HELD = 0x80, GRAVITY = 0x80, AIR = 0x80 };

static EngTechnique s_tech[ENG_MAX_TECHNIQUES];
static int          s_count;

int                 eng_technique_count(void) { return s_count; }
const EngTechnique *eng_technique(int i) { return i >= 0 && i < s_count ? &s_tech[i] : NULL; }
int                 eng_technique_index(const EngTechnique *t) { return (int)(t - s_tech); }
const EngTechnique *eng_technique_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++) if (!strcmp(s_tech[i].key, key)) return &s_tech[i];
    return NULL;
}

/* ---- files ------------------------------------------------------------------------ */

static bool text(const char *v, char *out, size_t n) { return *v && strlen(v) < n && snprintf(out, n, "%s", v) > 0; }

static bool number(const char *v, long lo, long hi, long *out)
{
    char *end;
    *out = strtol(v, &end, 10);
    return end != v && !*end && *out >= lo && *out <= hi;
}

static bool byte(const char *v, long lo, long hi, uint8_t *out)
{
    long n;
    return number(v, lo, hi, &n) && (*out = (uint8_t)n, true);
}

static bool yes(const char *v, bool *out) { *out = !strcmp(v, "yes"); return *out || !strcmp(v, "no"); }

static bool when(const char *v, EngTechnique *t)
{
    char word[16];
    int range = 0, n = sscanf(v, "%15s %d", word, &range);
    static const char *const W[] = { "never", "near", "ball", "carry", "defend" };
    for (int i = 0; i < 5; i++)
        if (n > 0 && !strcmp(word, W[i])) {
            t->when = (uint8_t)i;
            t->range = (uint8_t)range;
            return i == WHEN_NEVER || i == WHEN_CARRY ? n == 1 : n == 2 && range > 0 && range < 256;
        }
    return false;
}

static bool top_key(EngTechnique *t, const char *path, const char *k, const char *v)
{
    long n;
    if (!strcmp(k, "key")) return text(v, t->key, sizeof t->key);
    if (!strcmp(k, "title")) return text(v, t->title, sizeof t->title);
    if (!strcmp(k, "sound")) return text(v, t->sound, sizeof t->sound);
    if (!strcmp(k, "cost")) return byte(v, 0, 99, &t->cost);
    if (!strcmp(k, "cpu")) return byte(v, 0, 100, &t->cpu);
    if (!strcmp(k, "wait")) return number(v, 0, 9999, &n) && (t->wait = (uint16_t)n, true);
    if (!strcmp(k, "when")) return when(v, t);
    if (!strcmp(k, "drawing")) {                        /* next to the file */
        const char *slash = strrchr(path, '/');
        int dir = slash ? (int)(slash - path) + 1 : 0;
        return *v && snprintf(t->drawing, sizeof t->drawing, "%.*s%s", dir, path, v) < (int)sizeof t->drawing;
    }
    return false;
}

static bool phase_key(EngTechniquePhase *p, const char *k, const char *v)
{
    if (!strcmp(k, "ticks")) return byte(v, 1, 255, &p->ticks);
    if (!strcmp(k, "pose")) return byte(v, 0, POSES - 1, &p->pose);
    if (!strcmp(k, "speed")) return byte(v, 0, 120, &p->speed);
    if (!strcmp(k, "rise")) return byte(v, 0, 15, &p->rise);
    if (!strcmp(k, "strike")) return byte(v, 1, 255, &p->strike);
    if (!strcmp(k, "pull")) return byte(v, 1, 15, &p->pull);
    if (!strcmp(k, "steer")) return yes(v, &p->steer);
    if (!strcmp(k, "land")) return yes(v, &p->land);
    if (!strcmp(k, "kick")) { p->kick = !strcmp(v, "shot") ? KICK_SHOT : !strcmp(v, "pass") ? KICK_PASS : KICK_NONE; return p->kick; }
    if (!strcmp(k, "shot")) return text(v, p->shot_key, sizeof p->shot_key);
    if (!strcmp(k, "move")) return text(v, p->move_key, sizeof p->move_key);
    return false;
}

static bool load_file(const char *path, EngTechnique *t)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    memset(t, 0, sizeof *t);
    char line[600];
    int lineno = 0;
    bool ok = true;
    while (ok && fgets(line, sizeof line, f)) {
        lineno++;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *s = eng_trim(line), *eq = strchr(s, '=');
        if (!*s) continue;
        if (!strcmp(s, "[phase]")) {
            ok = t->nphases < ENG_TECHNIQUE_PHASES;
            if (ok) t->phase[t->nphases++].ticks = 1;
            continue;
        }
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(s), *v = eng_trim(eq + 1);
        ok = t->nphases ? phase_key(&t->phase[t->nphases - 1], k, v) : top_key(t, path, k, v);
    }
    fclose(f);
    if (!ok) fprintf(stderr, "techniques: %s line %d: not understood\n", path, lineno);
    else if (!t->key[0] || !t->nphases) { fprintf(stderr, "techniques: %s: needs a key and a [phase]\n", path); ok = false; }
    else if (eng_technique_by_key(t->key)) { fprintf(stderr, "techniques: %s: key %s is taken\n", path, t->key); ok = false; }
    return ok;
}

static bool s_ok;
static void add(const char *path)
{
    if (s_count >= ENG_MAX_TECHNIQUES) { fprintf(stderr, "techniques: more than %d\n", ENG_MAX_TECHNIQUES); s_ok = false; }
    else if (load_file(path, &s_tech[s_count])) s_count++;
    else s_ok = false;
}

int eng_techniques_load_dir(const char *dir)
{
    s_ok = true;
    eng_each_file(dir, ".technique", add);
    return s_ok ? s_count : -1;
}

static uint8_t shot_id(const char *key)
{
    const EngShot *s = eng_shot_by_key(key);
    char *end;
    long id = strtol(key, &end, 16);
    return s ? s->id : !*end && id >= 0x80 && id < ENG_SHOT_FIRST_ID ? (uint8_t)id : 0;
}

bool eng_techniques_references(void)
{
    bool ok = true;
    for (int i = 0; i < s_count; i++)
        for (int p = 0; p < s_tech[i].nphases; p++) {
            EngTechniquePhase *q = &s_tech[i].phase[p];
            if (q->move_key[0] && !(q->move = eng_move_by_key(q->move_key))) {
                fprintf(stderr, "techniques: %s: no move `%s` loaded\n", s_tech[i].key, q->move_key);
                ok = false;
            }
            if (q->shot_key[0] && !(q->shot = shot_id(q->shot_key))) {
                fprintf(stderr, "techniques: %s: no shot `%s` loaded\n", s_tech[i].key, q->shot_key);
                ok = false;
            }
        }
    return ok;
}

/* ---- on the pitch ------------------------------------------------------------------ */

static uint8_t rd(const EngBus *b, int a) { return eng_rd(b, (uint16_t)a); }
static void    wr(const EngBus *b, int a, int v) { eng_wr(b, (uint16_t)a, (uint8_t)v); }
static int     pos(const EngBus *b, int lo, int hi, int x) { return (int16_t)(rd(b, lo + x) | rd(b, hi + x) << 8); }
static int     state(const EngBus *b, int x) { return rd(b, 0x03FC + x) & 0x7F; }

/* Both ways on the ground within n pixels: an ellipse would look the same and cost more. */
static bool within(const EngBus *b, int x, int y, int n)
{
    return abs(pos(b, 0x43, 0x51, x) - pos(b, 0x43, 0x51, y)) <= n && abs(pos(b, 0x6D, 0x7B, x) - pos(b, 0x6D, 0x7B, y)) <= n;
}

static int nearest(const EngBus *b, int x)
{
    int best = -1, least = 1 << 30;
    for (int y = x < 6 ? 6 : 0, end = y + 5; y < end; y++) {
        int dx = pos(b, 0x43, 0x51, x) - pos(b, 0x43, 0x51, y), dy = pos(b, 0x6D, 0x7B, x) - pos(b, 0x6D, 0x7B, y);
        if (dx * dx + dy * dy < least) { least = dx * dx + dy * dy; best = y; }
    }
    return best;
}

static bool held_by(const EngBus *b, int x) { return (rd(b, 0x0408) & 0x7F) == 3 && rd(b, 0x032C) == x; }
static bool loose(const EngBus *b) { int s = rd(b, 0x0408) & 0x7F; return s == 5 || s == 6; }

/* Who or what a CPU player goes for; -1: the goal he plays towards. */
static int target(const EngTechnique *t, const EngBus *b, int x)
{
    if (t->when == WHEN_BALL) return BALL;
    if (t->when == WHEN_DEFEND) return rd(b, 0x032C) < PLAYERS ? rd(b, 0x032C) : BALL;
    return t->when == WHEN_NEAR ? nearest(b, x) : -1;
}

bool eng_technique_when(const EngTechnique *t, const EngBus *b, int x)
{
    int y = target(t, b, x);
    switch (t->when) {
    case WHEN_NEAR:   return within(b, x, y, t->range);
    case WHEN_BALL:   return loose(b) && within(b, x, BALL, t->range);
    case WHEN_CARRY:  return held_by(b, x);
    case WHEN_DEFEND: return y < PLAYERS && y / 6 != x / 6 && held_by(b, y) && within(b, x, y, t->range);
    }
    return false;
}

bool eng_technique_ready(const EngTechnique *t, const EngAct *a, const EngBus *b, int x)
{
    return !a->t && !a->wait && (rd(b, 0x0329) & 0x7F) == 5 && state(b, x) <= 4 && !(rd(b, 0x0439 + x) & AIR) &&
           rd(b, 0x0184 + x) > t->cost;
}

/* The game's directions: 00 up, 40 right, 80 down, C0 left. */
static int direction(int dx, int dy)
{
    if (abs(dx) > 2 * abs(dy)) dy = 0;
    if (abs(dy) > 2 * abs(dx)) dx = 0;
    if (!dx) return dy > 0 ? 0x00 : 0x80;
    if (!dy) return dx > 0 ? 0x40 : 0xC0;
    return dx > 0 ? (dy > 0 ? 0x20 : 0x60) : (dy > 0 ? 0xE0 : 0xA0);
}

static void steer(const EngTechnique *t, const EngBus *b, int x, int pad)
{
    int dx, dy;
    if (pad >= 0) {
        dx = (pad & 1) - (pad >> 1 & 1);
        dy = (pad >> 3 & 1) - (pad >> 2 & 1);
        if (!dx && !dy) return;
    } else {
        int y = target(t, b, x);
        dx = y < 0 ? (x < 6 ? 1 : -1) : pos(b, 0x43, 0x51, y) - pos(b, 0x43, 0x51, x);
        dy = y < 0 ? 0 : pos(b, 0x6D, 0x7B, y) - pos(b, 0x6D, 0x7B, x);
    }
    int dir = direction(dx, dy);
    wr(b, 0x0355 + x, dir);
    if (dx) wr(b, 0x0348 + x, dir & 0x80);
}

void eng_technique_start(const EngTechnique *t, EngAct *a, const EngBus *b, int x)
{
    *a = (EngAct){ t, 0, 0, t->wait };
    wr(b, 0x0184 + x, rd(b, 0x0184 + x) - t->cost);
    wr(b, 0x03FC + x, HELD);                            /* to everyone else he is on his feet */
    wr(b, 0x0355 + x, rd(b, 0x0348 + x) & 0x80 ? 0xC0 : 0x40);
}

static void pull(const EngBus *b, int x, int n)
{
    if (!loose(b)) return;
    static const int AXIS[2][2] = { { 0x43, 0x51 }, { 0x6D, 0x7B } };
    for (int i = 0; i < 2; i++) {
        int from = pos(b, AXIS[i][0], AXIS[i][1], BALL), d = pos(b, AXIS[i][0], AXIS[i][1], x) - from;
        from += d > n ? n : d < -n ? -n : d;
        wr(b, AXIS[i][0] + BALL, from);
        wr(b, AXIS[i][1] + BALL, from >> 8);
    }
}

static void ground(const EngBus *b, int x)
{
    static const int Z[] = { 0x89, 0x97, 0xA5, 0x03C8, 0x03D5 };
    for (int i = 0; i < 5; i++) wr(b, Z[i] + x, 0);
    wr(b, 0x0439 + x, rd(b, 0x0439 + x) & ~AIR);
}

static void fly(const EngBus *b, int x)                 /* rise and fall; the directed run moved him along */
{
    int vz = pos(b, 0x03C8, 0x03D5, x), z = rd(b, 0x89 + x) | pos(b, 0x97, 0xA5, x) * 256;
    z += vz;
    vz -= GRAVITY;
    if (z <= 0) { ground(b, x); return; }
    wr(b, 0x89 + x, z); wr(b, 0x97 + x, z >> 8); wr(b, 0xA5 + x, z >> 16);
    wr(b, 0x03C8 + x, vz); wr(b, 0x03D5 + x, vz >> 8);
}

bool eng_technique_tick(EngAct *a, const EngBus *b, int x, int pad, const EngTechniquePhase **began)
{
    const EngTechniquePhase *p = &a->t->phase[a->phase];
    *began = NULL;
    if (rd(b, 0x03FC + x) != HELD) {                    /* knocked down, or a new kick-off */
        int s = state(b, x);
        if (s != 0x0A && s != 0x0B) ground(b, x);       /* the game's falls come down by themselves */
        a->t = NULL;
        return false;
    }
    bool air = (rd(b, 0x0439 + x) & AIR) != 0;
    if (a->tick >= p->ticks && !(p->land && air)) {
        a->tick = 0;
        if (++a->phase < a->t->nphases) p++;
        else if (air) { a->phase--; a->tick = p->ticks; }               /* nobody is left up there */
        else {
            a->t = NULL;
            wr(b, 0x03FC + x, 0);
            return false;
        }
    }
    if (!a->tick) {
        *began = p;
        if (p->rise) {
            if (!air) ground(b, x);
            wr(b, 0x03C8 + x, 0); wr(b, 0x03D5 + x, p->rise);
            wr(b, 0x0439 + x, rd(b, 0x0439 + x) | AIR);
            air = true;
        }
        steer(a->t, b, x, pad);
    }
    if (a->tick < 255) a->tick++;
    if (p->steer) steer(a->t, b, x, pad);
    wr(b, 0x0409 + x, rd(b, 0x0409 + x) & 0x7F);        /* what else he was asked to do waits */
    wr(b, 0x0362 + x, p->speed);
    EngRegs r = { 0 };
    if (p->speed) eng_directed_run(b, &r);
    if (air) fly(b, x);
    if (p->pull) pull(b, x, p->pull);
    wr(b, 0xC0 + x, p->pose ^ rd(b, 0x0348 + x) ^ 0x80);
    return true;
}
