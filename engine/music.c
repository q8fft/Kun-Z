/* music.c - content songs and sounds: compiler and player (music.h).
 * Formats: content/music/README.md and content/sounds/README.md. */
#include "music.h"
#include "files.h"
#include "tune.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAME_RATE 60.0988
#define MAX_INSTR  32
#define MAX_DRUMS  26

static EngTune s_tune[ENG_MAX_TUNES];
static int     s_count;

static void build(EngTune *t);
int eng_tune_count(void) { return s_count; }
const EngTune *eng_tune(int i) { if (i < 0 || i >= s_count) return NULL; build(&s_tune[i]); return &s_tune[i]; }
static uint8_t (*s_rom)(void *user, uint16_t addr);
static bool (*s_rom_ready)(void);
static EngTune s_game[ENG_GAME_TUNES + 1];
void eng_tunes_rom(uint8_t (*rd)(void *user, uint16_t addr), bool (*ready)(void)) { s_rom = rd; s_rom_ready = ready; }

/* ---- the game's own, changed (.tune, tune.h) ---------------------------------------------------- */

struct Tune *eng_tune_program(const EngTune *t, char *err, size_t n)
{
    if (!s_rom || (s_rom_ready && !s_rom_ready())) { snprintf(err, n, "no cartridge"); return NULL; }
    Tune *p = tune_open(t->base, s_rom, NULL, err, n);
    if (p && t->changes && !tune_change(p, t->changes, err, n)) { tune_close(p); return NULL; }
    if (p && tune_music(p) != t->music) { snprintf(err, n, "game-%02X is a %s", t->base, tune_music(p) ? "song" : "sound"); tune_close(p); return NULL; }
    return p;
}

/* Built on first use, when the cartridge can be read. One that cannot be built is silence, and says why. */
static void build(EngTune *t)
{
    static const uint8_t SILENT[2][6] = { { 0x01, 4, 5, 0xC0, 0xFF, 0xD3 }, { 0xFF, 0, 5, 0xC0, 0xFF, 0xD3 } };
    if (!t->base || t->built || !s_rom || (s_rom_ready && !s_rom_ready())) return;
    char err[256] = "";
    unsigned size = 0;
    Tune *p = eng_tune_program(t, err, sizeof err);
    uint8_t *buf = malloc(ENG_TUNE_MAX);
    bool ok = p && buf && tune_write(p, buf, ENG_TUNE_MAX, &size, err, sizeof err);
    tune_close(p);
    if (!ok) {
        fprintf(stderr, "music: %s: %s\n", t->key, err);
        free(buf);
        buf = malloc(sizeof SILENT[0]);
        if (buf) memcpy(buf, SILENT[t->music], size = sizeof SILENT[0]);
    }
    t->data = buf;
    t->size = buf ? size : 0;
    t->built = true;
}

bool eng_tune_text(const char *path, const char *text, EngTune *t)
{
    memset(t, 0, sizeof *t);
    t->volume = 100;
    t->loop = true;
    bool changes = false, ok = true;
    size_t n = 0;
    for (const char *p = text; p && *p && ok;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[1024];
        if (len >= sizeof line) { ok = false; break; }
        memcpy(line, p, len);
        line[len] = 0;
        p = e ? e + 1 : NULL;
        if (changes) {
            char *more = realloc(t->changes, n + len + 2);
            if (!more) { ok = false; break; }
            t->changes = more;
            memcpy(t->changes + n, line, len);
            n += len;
            t->changes[n++] = '\n';
            t->changes[n] = 0;
            continue;
        }
        char *hash = strchr(line, '#'), *s, *eq;
        if (hash) *hash = 0;
        if (!*(s = eng_trim(line))) continue;
        if (!strcmp(s, "[changes]")) { changes = true; continue; }
        if (!(eq = strchr(s, '='))) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(s), *v = eng_trim(eq + 1);
        unsigned id;
        if (!strcmp(k, "key")) snprintf(t->key, sizeof t->key, "%s", v);
        else if (!strcmp(k, "title")) snprintf(t->title, sizeof t->title, "%s", v);
        else if (!strcmp(k, "base")) ok = sscanf(v, "game-%2x", &id) == 1 && strlen(v) == 7 && id >= 1 && id <= ENG_GAME_TUNES && (t->base = (uint8_t)id);
        else if (!strcmp(k, "kind")) t->music = !strcmp(v, "song");
        else if (!strcmp(k, "volume")) ok = (id = (unsigned)atoi(v)) >= 1 && id <= 100 && (t->volume = (uint8_t)id);
        else if (!strcmp(k, "replaces")) {
            for (char *w = v; *w && ok;) {
                char *end;
                id = (unsigned)strtoul(w, &end, 16);
                ok = end != w && id >= 1 && id <= ENG_GAME_TUNES && t->nreplaces < (int)sizeof t->replaces;
                if (ok) t->replaces[t->nreplaces++] = (uint8_t)id;
                for (w = end; *w == ' ' || *w == '\t'; w++) {}
            }
        } else ok = false;
    }
    if (!ok || !t->key[0] || !t->base) {
        fprintf(stderr, "music: %s: %s\n", path, !ok ? "a line it does not understand" : !t->key[0] ? "no key" : "no base");
        free(t->changes);
        t->changes = NULL;
        return false;
    }
    return true;
}

static bool load_tune(const char *path, EngTune *t, bool music)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char *text = malloc(1 << 20);
    size_t n = text ? fread(text, 1, (1 << 20) - 1, f) : 0;
    fclose(f);
    if (!text) return false;
    text[n] = 0;
    for (char *p = text; *p; p++) if (*p == '\r') *p = ' ';
    bool ok = eng_tune_text(path, text, t);
    free(text);
    if (ok && t->music != music) {                      /* `kind` says what it is; it must be what the folder holds */
        fprintf(stderr, "music: %s: a %s among %s\n", path, t->music ? "song" : "sound", music ? "songs" : "sounds");
        free(t->changes);
        t->changes = NULL;
        return false;
    }
    return ok;
}

void eng_tune_free(EngTune *t)
{
    free(t->data);
    free(t->changes);
    t->data = NULL;
    t->changes = NULL;
}

/* `game-XX`: the original's header, copied; the tracks' pointers lead into the cartridge, below
 * ENG_TUNE_BASE, where the player reads the ROM. So the driver plays exactly the original. */
static const EngTune *game_tune(const char *key)
{
    unsigned id = 0;
    if (!s_rom || strlen(key) != 7 || strncmp(key, "game-", 5) || sscanf(key + 5, "%2x", &id) != 1 || !id || id > ENG_GAME_TUNES
        || !isxdigit((unsigned char)key[5]) || !isxdigit((unsigned char)key[6])) return NULL;
    EngTune *t = &s_game[id];
    if (!t->data) {
        uint8_t head[64];
        unsigned n = 0;
        uint16_t a = (uint16_t)(s_rom(NULL, (uint16_t)(0x8A00 + 2 * (id - 1))) | s_rom(NULL, (uint16_t)(0x8A01 + 2 * (id - 1))) << 8);
        if (a < 0x8000 || a >= ENG_TUNE_BASE) return NULL;                 /* no cartridge yet: try again later */
        head[n++] = s_rom(NULL, a++);
        while (n + 3 <= sizeof head) {
            uint8_t x = s_rom(NULL, a++);
            head[n++] = x;
            if (x & 0x80) break;
            head[n++] = s_rom(NULL, a++);
            head[n++] = s_rom(NULL, a++);
        }
        if (n < 5 || !(head[n - 1] & 0x80) || !(t->data = malloc(n))) return NULL;
        memcpy(t->data, head, n);
        t->size = n;
        t->music = head[0] == 0xFF;
        snprintf(t->key, sizeof t->key, "game-%02X", id);
        snprintf(t->title, sizeof t->title, "%s %02X", t->music ? "Game music" : "Game sound", id);
        t->volume = 100;
    }
    return t;
}

const EngTune *eng_tune_by_key(const char *key, bool music)
{
    const EngTune *g = game_tune(key);
    if (g) return g->music == music ? g : NULL;
    for (int i = 0; i < s_count; i++)
        if (s_tune[i].music == music && !strcmp(s_tune[i].key, key)) { build(&s_tune[i]); return &s_tune[i]; }
    return NULL;
}

/* ---- building ------------------------------------------------------------------ */

typedef struct { char name[16]; uint8_t duty, noise, level, release; uint8_t shape[2 * 12 + 2]; int nshape; uint16_t addr; } Voice;

typedef struct {
    EngTune    *t;
    const char *path;
    uint8_t    *buf;
    unsigned    n;
    bool        failed;
    double      bpm;
    int         quarter;                /* ticks per quarter note */
    bool        loop;
    Voice       instr[MAX_INSTR], drum[MAX_DRUMS];
    int         ninstr;
    char       *text[4];                /* music: the tracks' MML; sounds: their steps */
    uint8_t     duty[4];                /* sounds */
    uint8_t     priority;
} Build;

static void fail(Build *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "music: %s: ", b->path);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    b->failed = true;
}
static void put(Build *b, uint8_t v)
{
    if (b->n < ENG_TUNE_MAX) b->buf[b->n++] = v;
    else if (!b->failed) fail(b, "longer than %u bytes of stream", ENG_TUNE_MAX);
}
static void put16(Build *b, uint16_t v) { put(b, (uint8_t)v); put(b, (uint8_t)(v >> 8)); }
static uint16_t here(const Build *b) { return (uint16_t)(ENG_TUNE_BASE + b->n); }

/* Envelope record: start level, release cap, release step, then {step, frames}. */
static uint16_t put_envelope(Build *b, const Voice *v)
{
    uint16_t a = here(b);
    put(b, v->level);
    put(b, 0x7F);
    put(b, (uint8_t)-v->release);
    for (int i = 0; i < v->nshape; i++) put(b, v->shape[i]);
    put(b, 0);
    put(b, 0);
    return a;
}

/* ---- MML --------------------------------------------------------------------------- */

typedef struct { int octave, deflen; unsigned ticks, loop_ticks; uint16_t loop_at; } Mml;

static const char *skip(const char *p) { while (*p && (isspace((unsigned char)*p) || *p == '|')) p++; return p; }
static int number(const char **p, int none)
{
    if (!isdigit((unsigned char)**p)) return none;
    return (int)strtol(*p, (char **)p, 10);
}

/* Length after a note or rest: "8", "4.", "2^8"; in ticks. */
static int length(Build *b, const char **p, int deflen)
{
    int total = 0;
    for (;;) {
        int n = number(p, 0), whole = 4 * b->quarter, t = n ? whole / n : deflen;
        if (n && whole % n) fail(b, "length %d does not divide a whole note of %d ticks", n, whole);
        for (int half = t / 2; **p == '.'; (*p)++, half /= 2) t += half;
        total += t;
        if (**p != '^') return total;
        (*p)++;
    }
}

static void put_note(Build *b, int note, int ticks, bool hold, int *len)
{
    while (ticks > 0) {                                 /* a length byte holds up to 63 ticks */
        int t = ticks > 63 ? 63 : ticks;
        ticks -= t;
        if (t != *len) { put(b, (uint8_t)t); *len = t; }
        if (note < 0) put(b, 0xC9);
        else if (ticks || hold) { put(b, (uint8_t)(0x80 + note)); put(b, 0x80); }     /* no key-off: the next note carries on */
        else put(b, (uint8_t)(0x40 + note));
    }
}

static const char *mml(Build *b, const char *p, int track, Mml *m, int *len, int depth)
{
    static const int SEMI[7] = { 9, 11, 0, 2, 4, 5, 7 };            /* a b c d e f g */
    while (!b->failed) {
        p = skip(p);
        char c = *p;
        if (!c || c == ']') return p;
        p++;
        if (c == '[') {                                 /* [ ... ]n plays n times */
            if (depth > 8) { fail(b, "loops nested too deep"); return p; }
            const char *body = p, *end = p;
            int times = 1;
            for (int i = 0; i < times && !b->failed; i++) {
                end = mml(b, body, track, m, len, depth + 1);
                if (*end != ']') { fail(b, "[ without ]"); return end; }
                end++;
                times = number(&end, 2);
            }
            p = end;
        } else if (c == 'r') {
            int t = length(b, &p, m->deflen);
            put_note(b, -1, t, false, len);
            m->ticks += (unsigned)t;
        } else if (track == 3 && isalpha((unsigned char)c) && islower((unsigned char)c) && b->drum[c - 'a'].name[0]) {
            int t = length(b, &p, m->deflen);
            put_note(b, c - 'a', t, false, len);
            m->ticks += (unsigned)t;
        } else if (track != 3 && c >= 'a' && c <= 'g') {
            int semi = SEMI[c - 'a'];
            for (; *p == '+' || *p == '-'; p++) semi += *p == '+' ? 1 : -1;
            int note = 12 * (m->octave + 1) + semi - 33 + (track == 2 ? 12 : 0);      /* the triangle sounds an octave lower */
            int t = length(b, &p, m->deflen);
            if (note < 0 || note > 62) { fail(b, "note %c in octave %d is out of the channel's range", c, m->octave); return p; }
            put_note(b, note, t, *skip(p) == '&', len);
            m->ticks += (unsigned)t;
            p = skip(p);
            if (*p == '&') p++;
        }
        else if (c == 'o') m->octave = number(&p, 4);
        else if (c == '>') m->octave++;
        else if (c == '<') m->octave--;
        else if (c == 'l') m->deflen = length(b, &p, m->deflen);
        else if (c == 'v') { put(b, 0xC4); put(b, (uint8_t)(16 * (number(&p, 15) & 15) + 14)); /* the driver adds 1 in 8 bits */ }
        else if (c == 'q') { int q = 32 * number(&p, 7); put(b, 0xC7); put(b, (uint8_t)(q > 255 ? 255 : q)); }
        else if (c == 'L') { m->loop_at = here(b); m->loop_ticks = m->ticks; *len = 0; }
        else if (c == '~') {                            /* ~delay,speed,depth  (~0: off) */
            int d = number(&p, 0), sp = 0, dp = 0;
            if (*p == ',') { p++; sp = number(&p, 30); }
            if (*p == ',') { p++; dp = number(&p, 150); }
            if (!sp) put(b, 0xDD);
            else { put(b, 0xDB); put(b, (uint8_t)d); put(b, (uint8_t)(sp & 0x7F)); put(b, (uint8_t)dp); }
        } else if (c == '@') {
            char name[16];
            int n = 0;
            while ((isalnum((unsigned char)*p) || *p == '_') && n < 15) name[n++] = *p++;
            name[n] = 0;
            int i = 0;
            while (i < b->ninstr && strcmp(b->instr[i].name, name)) i++;
            if (i == b->ninstr) { fail(b, "no instrument '%s'", name); return p; }
            put(b, 0xCD);
            put16(b, b->instr[i].addr);
        } else fail(b, "unknown '%c' in track %d", c, track + 1);
    }
    return p;
}

static void compile_song(Build *b)
{
    b->quarter = b->bpm * 24 / 60 <= FRAME_RATE * 255 / 256 ? 24 : 12;
    unsigned tempo = (unsigned)(b->bpm * b->quarter / 60 / FRAME_RATE * 256 + 0.5);
    if (!tempo || tempo > 255) { fail(b, "tempo %.0f is out of range", b->bpm); return; }
    put(b, 0xFF);                                       /* music */
    unsigned heads = b->n;
    for (int x = 0; x < 4; x++) { put(b, (uint8_t)x); put16(b, 0); }
    put(b, 0xFF);
    for (int i = 0; i < b->ninstr; i++) {
        uint16_t env = put_envelope(b, &b->instr[i]);
        b->instr[i].addr = here(b);
        put16(b, env);
        put(b, b->instr[i].duty);
        put(b, 0x08);                                   /* sweep off, low notes allowed */
    }
    uint16_t env[MAX_DRUMS] = { 0 }, kit;
    int last = -1;
    for (int d = 0; d < MAX_DRUMS; d++)
        if (b->drum[d].name[0]) { env[d] = put_envelope(b, &b->drum[d]); last = d; }
    kit = here(b);
    for (int d = 0; d <= last; d++) { put16(b, env[d]); put(b, b->drum[d].noise); put(b, 0); }
    unsigned round = 0;
    for (int x = 0; x < 4; x++) {
        Mml m = { 4, b->quarter, 0, 0, 0 };
        int len = 0;
        uint16_t at = here(b);
        b->buf[heads + 3 * x + 1] = (uint8_t)at;
        b->buf[heads + 3 * x + 2] = (uint8_t)(at >> 8);
        m.loop_at = at;
        if (!b->text[x]) { put(b, 0xD3); continue; }
        if (x == 0) { put(b, 0xCC); put(b, (uint8_t)tempo); }
        if (x == 3) { put(b, 0xCD); put16(b, kit); }
        unsigned start = b->n;
        const char *e = mml(b, b->text[x], x, &m, &len, 0);
        if (*e == ']') fail(b, "] without [");
        if (b->n == start && b->loop) fail(b, "track %d is empty", x + 1);
        if (b->loop && round && m.ticks - m.loop_ticks != round)
            fprintf(stderr, "music: %s: track %d loops after %u ticks, an earlier one after %u: they will drift apart\n",
                    b->path, x + 1, m.ticks - m.loop_ticks, round);
        round = m.ticks - m.loop_ticks;
        if (b->loop) { put(b, 0xD0); put16(b, m.loop_at); }
        else put(b, 0xD3);
    }
}

/* ---- sounds --------------------------------------------------------------------------- */

/* "frames pitch volume": pitch a note ("c+5") or, on noise, the period 0-F
 * ("s" in front: the short, metallic noise). */
static void compile_sound(Build *b)
{
    static const int SEMI[7] = { 9, 11, 0, 2, 4, 5, 7 };
    put(b, b->priority);
    unsigned heads = b->n;
    int used = 0;
    for (int c = 0; c < 4; c++) if (b->text[c]) { put(b, (uint8_t)(4 + c)); put16(b, 0); used++; }
    put(b, 0xFF);
    if (!used) { fail(b, "no channel section"); return; }
    uint16_t instr[4] = { 0 };
    for (int c = 0; c < 4; c++)
        if (b->text[c] && c != 2) { instr[c] = here(b); put16(b, 0); put(b, b->duty[c]); put(b, 0x08); }
    for (int c = 0, i = 0; c < 4; c++) {
        if (!b->text[c]) continue;
        uint16_t at = here(b);
        b->buf[heads + 3 * i + 1] = (uint8_t)at;
        b->buf[heads + 3 * i + 2] = (uint8_t)(at >> 8);
        i++;
        if (instr[c]) { put(b, 0xCD); put16(b, instr[c]); }
        bool first = true;
        for (char *line = strtok(b->text[c], "\n"); line && !b->failed; line = strtok(NULL, "\n")) {
            int frames = 0, volume = 15, note = -1;
            char pitch[16] = "", *q = pitch;
            if (sscanf(line, "%d %15s %d", &frames, pitch, &volume) < 2 || frames < 1 || frames > 255 || volume < 0 || volume > 15) {
                fail(b, "bad step '%s'", line);
                return;
            }
            if (c == 3) {
                unsigned n;
                bool tone = *q == 's';
                if (sscanf(q + tone, "%x", &n) == 1 && n < 16) note = (tone ? 0x80 : 0x40) | (int)n;
            } else if (*q >= 'a' && *q <= 'g') {
                int semi = SEMI[*q++ - 'a'];
                for (; *q == '+' || *q == '-'; q++) semi += *q == '+' ? 1 : -1;
                int n = 12 * (atoi(q) + 1) + semi - 33 + (c == 2 ? 12 : 0);
                if (isdigit((unsigned char)*q) && n >= 0 && n < 63) note = 0x40 + n;
            }
            if (note < 0) { fail(b, "bad pitch '%s'", pitch); return; }
            put(b, (uint8_t)note);
            put(b, 0xC4);
            put(b, (uint8_t)(volume << 3));
            if (first) put(b, 0xCA);                    /* key-on */
            first = false;
            for (; frames > 0; frames -= 63) put(b, (uint8_t)(frames > 63 ? 63 : frames));
        }
        put(b, 0xD3);
    }
}

/* ---- files -------------------------------------------------------------------------------- */

static bool duty_of(const char *v, uint8_t *out)
{
    static const char *const D[4] = { "12", "25", "50", "75" };
    for (int i = 0; i < 4; i++)
        if (!strcmp(v, D[i])) { *out = (uint8_t)(i << 6 | 0x30); return true; }
    return false;
}

/* "-4x10 -1x20": change per frame in 1/8 volume steps, times frames. */
static bool shape_of(Voice *v, char *text)
{
    int level = v->level;
    v->nshape = 0;
    for (char *w = strtok(text, " \t"); w; w = strtok(NULL, " \t")) {
        int step, frames;
        if (sscanf(w, "%dx%d", &step, &frames) != 2 || frames < 1 || frames > 255 || v->nshape >= 24) return false;
        while (frames && (level + step * frames < 0 || level + step * frames > 127)) frames--;
        if (!frames) continue;                          /* already at the end of the range */
        level += step * frames;
        v->shape[v->nshape++] = (uint8_t)step;
        v->shape[v->nshape++] = (uint8_t)frames;
    }
    return true;
}

static void append(char **text, const char *line)
{
    size_t n = *text ? strlen(*text) : 0;
    char *t = realloc(*text, n + strlen(line) + 2);
    if (!t) return;
    strcpy(t + n, line);
    strcat(t, "\n");
    *text = t;
}

static bool head_key(Build *b, const char *k, char *v)
{
    EngTune *t = b->t;
    if (!strcmp(k, "key")) snprintf(t->key, sizeof t->key, "%s", v);
    else if (!strcmp(k, "title")) snprintf(t->title, sizeof t->title, "%s", v);
    else if (!strcmp(k, "replaces")) {
        for (char *w = strtok(v, " \t"); w; w = strtok(NULL, " \t")) {
            unsigned id;
            if (sscanf(w, "%x", &id) != 1 || id < 1 || id > ENG_GAME_TUNES || t->nreplaces >= (int)sizeof t->replaces) return false;
            t->replaces[t->nreplaces++] = (uint8_t)id;
        }
    }
    else if (!strcmp(k, "wave") && *v) {                /* beside the tune's file */
        size_t n = strlen(b->path);
        while (n && b->path[n - 1] != '/' && b->path[n - 1] != 92) n--;
        snprintf(t->wave, sizeof t->wave, "%.*s%s", (int)n, b->path, v);
    }
    else if (!strcmp(k, "volume")) {
        int n = atoi(v);
        if (n < 1 || n > 100) return false;
        t->volume = (uint8_t)n;
    }
    else if (t->music && !strcmp(k, "loop_at")) return (t->loop_at = atof(v)) >= 0;
    else if (t->music && !strcmp(k, "tempo")) return (b->bpm = atof(v)) > 0;
    else if (t->music && !strcmp(k, "loop")) b->loop = !strcmp(v, "yes");
    else if (!t->music && !strcmp(k, "priority")) {
        unsigned n;
        if (sscanf(v, "%x", &n) != 1 || n < 1 || n > 0x7F) return false;
        b->priority = (uint8_t)n;
    } else return false;
    return true;
}

static bool voice_key(Voice *o, const char *k, char *v, bool drum)
{
    unsigned n;
    if (!strcmp(k, "shape")) return shape_of(o, v);
    if (!drum && !strcmp(k, "duty")) return duty_of(v, &o->duty);
    if (drum && !strcmp(k, "noise")) {
        bool tone = *v == 's';
        if (sscanf(v + tone, "%x", &n) != 1 || n > 15) return false;
        o->noise = (uint8_t)(n | (tone ? 0x80 : 0));
        return true;
    }
    if (sscanf(v, "%u", &n) != 1) return false;
    if (!strcmp(k, "level") && n < 16) o->level = (uint8_t)(8 * n + 7);
    else if (!strcmp(k, "release") && n >= 1 && n < 128) o->release = (uint8_t)n;
    else return false;
    return true;
}

static bool is_section(const char *s, const char *name)
{
    size_t n = strlen(name);
    return *s == '[' && !strncmp(s + 1, name, n) && !strcmp(s + 1 + n, "]");
}

static bool load_file(const char *path, EngTune *t, bool music)
{
    static const char *const TRACK[4] = { "pulse1", "pulse2", "triangle", "noise" };
    FILE *f = fopen(path, "r");
    if (!f) return false;
    Build *b = calloc(1, sizeof *b);
    if (!b) { fclose(f); return false; }
    memset(t, 0, sizeof *t);
    t->music = music;
    t->volume = 100;
    b->t = t; b->path = path; b->bpm = 120; b->loop = true; b->priority = 0x40;
    b->buf = malloc(ENG_TUNE_MAX);
    if (!b->buf) b->failed = true;
    for (int i = 0; i < 4; i++) b->duty[i] = 0xB0;
    Voice *voice = NULL;
    int track = -1;
    bool drum = false;
    char line[1024];
    while (!b->failed && fgets(line, sizeof line, f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *s = eng_trim(line), name[16];
        if (!*s) continue;
        int channel = 3;
        while (channel >= 0 && !is_section(s, TRACK[channel])) channel--;
        bool section = true;
        if (music && sscanf(s, "[instrument %15[a-zA-Z0-9_]]", name) == 1 && b->ninstr < MAX_INSTR) {
            voice = &b->instr[b->ninstr++];
            drum = false;
        } else if (music && sscanf(s, "[drum %1[a-z]]", name) == 1 && name[0] != 'r') {
            voice = &b->drum[name[0] - 'a'];
            drum = true;
        } else if (channel >= 0) {
            track = channel;
            voice = NULL;
            if (!b->text[track]) append(&b->text[track], "");
            continue;
        } else section = false;
        if (section) {
            snprintf(voice->name, sizeof voice->name, "%s", name);
            voice->level = 0x7F; voice->release = 8; voice->duty = 0xB0;
            track = -1;
            continue;
        }
        char *eq = strchr(s, '=');
        if (track >= 0 && !(eq && !music)) { append(&b->text[track], s); continue; }
        if (!eq) { fail(b, "bad line '%s'", s); break; }
        *eq = 0;
        char *k = eng_trim(s), *v = eng_trim(eq + 1);
        bool ok = track >= 0 ? !strcmp(k, "duty") && duty_of(v, &b->duty[track])
                  : voice ? voice_key(voice, k, v, drum) : head_key(b, k, v);
        if (!ok) fail(b, "bad line '%s'", k);
    }
    fclose(f);
    if (!b->failed && !t->key[0]) fail(b, "no key");
    t->loop = b->loop;
    if (t->wave[0]) {                                   /* the driver plays silence: it keeps the time and the channels */
        if (b->text[0] || b->text[1] || b->text[2] || b->text[3]) fail(b, "notes and a recording in one file");
        b->loop = true;
        for (int i = 0; i < 4; i++) if (music || i == 3) append(&b->text[i], music ? "r1" : "1 F 0");
    }
    if (!b->failed) { if (music) compile_song(b); else compile_sound(b); }
    bool ok = !b->failed;
    for (int i = 0; i < 4; i++) free(b->text[i]);
    if (ok) { t->data = b->buf; t->size = b->n; }
    else free(b->buf);
    free(b);
    return ok;
}

bool eng_tune_load(const char *path, EngTune *t)
{
    const char *ext = strrchr(path, '.');
    if (ext && !strcmp(ext, ".tune")) {
        FILE *f = fopen(path, "rb");
        char kind[64] = "";
        if (f) { char line[256]; while (fgets(line, sizeof line, f)) if (sscanf(line, " kind = %63s", kind) == 1) break; fclose(f); }
        if (!load_tune(path, t, !strcmp(kind, "song"))) return false;
        build(t);
        return t->data != NULL;
    }
    return load_file(path, t, strcmp(ext, ".sound"));
}

static void add(const char *path, bool music)
{
    if (s_count >= ENG_MAX_TUNES) { fprintf(stderr, "music: more than %d; %s skipped\n", ENG_MAX_TUNES, path); return; }
    const char *ext = strrchr(path, '.');
    if (ext && !strcmp(ext, ".tune") ? load_tune(path, &s_tune[s_count], music) : load_file(path, &s_tune[s_count], music)) s_count++;
    else fprintf(stderr, "music: %s not loaded\n", path);
}

static void add_song(const char *path) { add(path, true); }
static void add_sound(const char *path) { add(path, false); }

int eng_tunes_load_dir(const char *dir, bool music)
{
    int before = s_count;
    eng_each_file(dir, music ? ".song" : ".sound", music ? add_song : add_sound);
    eng_each_file(dir, ".tune", music ? add_song : add_sound);
    return s_count - before;
}

/* ---- the player -------------------------------------------------------------------------------- */

/* Four tracks that end at once: what an original song without a content
 * stand-in is to the player (the machine plays it). */
static uint8_t SILENCE[] = { 0xFF, 0, 0x0E, 0xC0, 1, 0x0E, 0xC0, 2, 0x0E, 0xC0, 3, 0x0E, 0xC0, 0xFF, 0xD3 };
static const EngTune NO_TUNE = { "", "", true, { 0 }, 0, SILENCE, sizeof SILENCE };

static uint8_t player_rd(void *user, uint16_t a)
{
    EngPlayer *p = user;
    if (a >= 0x8A00 && a < 0x8A00 + 2 * ENG_GAME_TUNES) {   /* the id table (notes of 01 and 1B follow it): the tune bound to the id */
        const EngTune *t = p->bound(p->user, (uint8_t)((a - 0x8A00) / 2 + 1));
        if (!(a & 1)) p->loading = t && t->music ? t : &NO_TUNE;
        return a & 1 ? ENG_TUNE_BASE >> 8 : ENG_TUNE_BASE & 0xFF;
    }
    if (a < ENG_TUNE_BASE) return p->rom(p->user, a);
    const EngTune *t = p->loading ? p->loading : p->track[p->ram[0x0738] & 7];
    unsigned o = a - ENG_TUNE_BASE;
    return t && o < t->size ? t->data[o] : 0xD3;
}
static void player_apu(void *user, uint16_t a, uint8_t v) { EngPlayer *p = user; p->apu(p->user, a, v); }
static void player_read(void *user, uint8_t track, uint16_t a) { EngPlayer *p = user; p->read(p->user, track, a); }
static void player_started(void *user, uint8_t track) { EngPlayer *p = user; p->track[track & 7] = p->loading;
    if (p->started && p->loading && p->loading->wave[0]) p->started(p->user, p->loading); }

static EngSound sound(EngPlayer *p)
{
    EngSound s = { p->ram, player_rd, player_apu, p, player_started, p->read ? player_read : NULL };
    return s;
}

void eng_player_request(EngPlayer *p, uint8_t id, bool original_is_music)
{
    EngSound s = sound(p);
    if (id && id < 0x80 && !original_is_music) {
        const EngTune *t = p->bound(p->user, id);
        if (t) eng_player_sound(p, t);
        return;
    }
    p->ram[SND_ID] = id;
    eng_sound_request(&s);
    p->loading = NULL;
}

void eng_player_sound(EngPlayer *p, const EngTune *t)
{
    EngSound s = sound(p);
    p->loading = t;
    eng_sound_start(&s, ENG_TUNE_BASE);
    p->loading = NULL;
}

void eng_player_update(EngPlayer *p)
{
    EngSound s = sound(p);
    eng_sound_update(&s);
}

bool eng_player_has_music(const EngPlayer *p)
{
    for (int x = 0; x < 4; x++)
        if (p->track[x] && p->track[x] != &NO_TUNE && p->ram[SND_TRACK + x]) return true;
    return false;
}

const EngTune *eng_player_recording(const EngPlayer *p)
{
    const EngTune *t = p->track[0];
    return t && t->wave[0] && p->ram[SND_TRACK] && !(p->ram[SND_FLAGS] & 0x40) ? t : NULL;
}
