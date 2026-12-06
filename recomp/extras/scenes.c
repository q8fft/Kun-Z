/* scenes.c - shows content scenes (engine/scene.h) in the game's flow.
 *
 *   kunz_scene(key, addr)   called by a hook at `addr`, a routine of the game's main
 *                           program. While the scene lasts the machine is sent back to
 *                           `addr` (it waits there, music and all), and the picture is
 *                           the scene's. Returns true until it is over.
 *   --scene KEY             plays it when the game starts (0F:EAE6, the title logo)
 *
 * The picture is 4 x 4 presentation pixels per NES pixel and never the machine's.
 * A and B go on to the next moment, START ends the scene.
 * KUNZ_SCENE_TRACE=1: one line per moment.
 */
#include <limits.h>
#include <stdlib.h>
#include "kunz_extras.h"
#include "registry.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include "cyc_overlay.h"
#include "cyc_render.h"
#include "mod_function_hooks.h"
#include "files.h"
#include "scene.h"
#include "music.h"
#include "sound.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SCALE = 4, W = 256 * SCALE, H = 240 * SCALE, FPS = 60, SONG_ID = 0x1D };

static const EngScene *s_scene;
static int             s_moment;
static unsigned long   s_since, s_clock[ENG_MOMENT_ACTORS];      /* when the moment began, and what each actor does */
static bool            s_written;                               /* a button: all the words at once */
static uint8_t         s_pads, s_pressed;
static const char     *s_preview;
static int             s_trace;                                 /* KUNZ_SCENE_TRACE: 1 the moments, 2 also every actor in every frame */

static unsigned long frames(const EngMoment *m) { return (unsigned long)lroundf(m->time * FPS); }

static EngMoment s_table_moment = { .time = 20, .fade_in = true, .fade = 20 };
static const EngScene s_table = { .key = KUNZ_TABLE, .detail = 4, .nmoments = 1, .moment = &s_table_moment };
static uint32_t s_table_px[W * H];

/* ---- pictures ------------------------------------------------------------------------ */

typedef struct { char path[256]; uint32_t *px; int w, h; } Picture;
static Picture s_pic[256];
static int     s_npics;

static const Picture *picture(const char *path)
{
    for (int i = 0; i < s_npics; i++) if (!strcmp(s_pic[i].path, path)) return &s_pic[i];
    if (s_npics == (int)(sizeof s_pic / sizeof s_pic[0])) return NULL;
    Picture *p = &s_pic[s_npics];
    p->px = art_load_png(path, &p->w, &p->h);
    if (!p->px) return NULL;
    snprintf(p->path, sizeof p->path, "%s", path);
    s_npics++;
    return p;
}

static void blend(uint32_t *d, uint32_t c, unsigned a)
{
    uint32_t v = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) v |= (((c >> s & 255) * a + (*d >> s & 255) * (255 - a)) / 255) << s;
    *d = v;
}

/* As the game fades: each colour of the NES palette at most `level` bright (0-3), black below 0. Colours that
 * are not the NES's are darkened in the same measure. */
extern uint32_t hw_palette_argb[512];          /* the NES colours, without emphasis (hw_internal.h) */
static void game_fade(uint32_t *out, int n, int level)
{
    static uint32_t rgb[256];
    static int8_t idx[256];
    for (int i = 0; i < n; i++) {
        uint32_t c = out[i] & 0xFFFFFFu, h = (c * 2654435761u) >> 24;
        if (level < 0) { out[i] = 0xFF000000u | hw_palette_argb[0x0F]; continue; }
        if (rgb[h] != c || !idx[h]) {
            int k = 0;
            while (k < 64 && (hw_palette_argb[k] & 0xFFFFFFu) != c) k++;
            rgb[h] = c; idx[h] = (int8_t)(k < 64 ? k + 1 : -1);
        }
        if (idx[h] > 0) { int v = idx[h] - 1; if (v >> 4 > level && (v & 15) < 14) out[i] = 0xFF000000u | hw_palette_argb[(level << 4) | (v & 15)]; }
        else blend(&out[i], 0, (unsigned)(255 - 255 * (level + 1) / 4));
    }
}

/* Cell `step` of a picture, its corner at (x, y), each of its pixels `size` wide. */
static void draw_picture(uint32_t *out, const Picture *p, int steps, int step, float x, float y, float size, bool flip)
{
    int w = p->w / steps, x0 = (int)x, y0 = (int)y, x1 = (int)(x + w * size), y1 = (int)(y + p->h * size);
    for (int j = y0 < 0 ? 0 : y0; j < y1 && j < H; j++)
        for (int i = x0 < 0 ? 0 : x0; i < x1 && i < W; i++) {
            int u = (int)((i - x0) / size), v = (int)((j - y0) / size);
            if (u >= w || v >= p->h) continue;
            uint32_t c = p->px[v * p->w + step * w + (flip ? w - 1 - u : u)];
            if (c >> 24) blend(&out[j * W + i], c, c >> 24);
        }
}

/* ---- words ----------------------------------------------------------------------------- */

static uint8_t s_ink[W * H / 4];                /* the words of the moment, the lower quarter */
static int     s_ink_shown;

/* Of words that are being written: as much of each line, from where it is read, as its share of the letters. */
static void write_part(uint8_t *ink, int w, int h, KunzLines l, int shown, int all)
{
    int from[64], to[64], n = 0, total = 0;
    for (int y = l.top; y < h && n < 64; y += l.high, n++) {
        from[n] = w; to[n] = 0;
        for (int i = y * w; i < (y + l.high < h ? y + l.high : h) * w; i++) if (ink[i]) { if (i % w < from[n]) from[n] = i % w; if (i % w >= to[n]) to[n] = i % w + 1; }
        if (to[n] > from[n]) total += to[n] - from[n];
    }
    int left = total * shown / all;
    for (int k = 0; k < n; k++) {
        int wide = to[k] - from[k], part = left < wide ? left : wide;
        if (wide <= 0) continue;
        for (int i = (l.top + k * l.high) * w; i < (l.top + (k + 1) * l.high < h ? l.top + (k + 1) * l.high : h) * w; i++)
            if (l.rtl ? i % w < to[k] - part : i % w >= from[k] + part) ink[i] = 0;
        left -= part;
    }
}
static const EngScene *s_ink_scene;

/* How many letters of the moment's words are there, and how many it has. */
static int letters(const EngMoment *m, int *all)
{
    *all = 0;
    for (const char *c = m->say; *c; c++) if ((*c & 0xC0) != 0x80) ++*all;
    unsigned long t = reg_frame() - s_since;
    return !s_scene->letters || s_written || t / s_scene->letters >= (unsigned long)*all ? *all : (int)(t / s_scene->letters) + 1;
}

/* `font = game`: the letters of the cartridge, kana, capitals and digits. Returns its tile and the mark above, or -1. */
static int letter(const char **c, int *mark)
{
    static const uint16_t OTHER[][2] = { { 0x3000, 0 }, { 0x3001, 0x78 }, { 0x3002, 0x3A }, { 0x300C, 0x3B }, { 0x300D, 0x3C }, { 0xFF0E, 0x3F }, { 0xFF01, 0x40 }, { 0xFF1F, 0xDF }, { 0x30FC, 0x79 }, { 0x2665, 0xFF },
        { 0x3041, 0x2F }, { 0x3043, 0x30 }, { 0x3045, 0x31 }, { 0x3047, 0x32 }, { 0x3049, 0x33 }, { 0x3083, 0x34 }, { 0x3085, 0x35 }, { 0x3087, 0x36 }, { 0x3063, 0x37 } };
    const uint8_t *p = (const uint8_t *)*c;
    uint32_t cp = *p;
    *mark = 0;
    *c += 1;
    if (cp == ' ') return 0;
    if (cp < 0x80) return cp >= 'a' && cp <= 'z' ? (int)cp + 0x80 : cp > ' ' && cp <= 'Z' ? (int)cp + 0xA0 : -1;
    if ((cp & 0xF0) != 0xE0 || !p[1] || !p[2]) return -1;
    cp = (cp & 15) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u);
    *c += 2;
    if (cp >= 0xF000 && cp <= 0xF0FF) return (int)(cp & 0xFF);          /* U+F000 + tile: the game's own tile, as it is */
    for (int i = 0; i < (int)(sizeof OTHER / sizeof OTHER[0]); i++) if (cp == OTHER[i][0]) return OTHER[i][1];
    bool kata = cp >= 0x30A1 && cp <= 0x30F6;
    for (int i = 10; kata && i < (int)(sizeof OTHER / sizeof OTHER[0]); i++) if (cp - 0x60 == OTHER[i][0]) return OTHER[i][1] + 0x40;
    const char one[4] = { (*c)[-3], (*c)[-2], (*c)[-1], 0 };
    uint8_t above, t;
    if (reg_kana_encode(one, &above, &t, 1) != 1) return -1;
    *mark = above;
    return t && kata ? t + 0x40 : t;
}

/* From a tile on, two rows for each line (the game begins at 2, 25: 28 letters wide), in the moment's ink. */
static uint32_t s_letters_ink = 0xFFFFFFFFu;
static uint32_t s_gone;                         /* the columns a clear has taken so far (the game's queue, below) */
static bool game_words(uint32_t *out, const char *say, int shown, int left, int y)
{
    const uint8_t *chr = art_rom();
    int tile, mark;
    if (!chr || strcmp(s_scene->font, "game")) return false;
    for (const char *c = say; *c; ) if (*c == '\n') c++; else if (*c == '\x01' && c[1] && c[2]) c += 3; else if (letter(&c, &mark) < 0) return false;
    chr += 0x20000;
    for (int x = left; *say && shown; ) {
        if (*say == '\n') { x = left; y += 2; say++; shown--; continue; }
        if (*say == '\x01') { x = say[1] - ' '; y = say[2] - ' '; say += 3; continue; }      /* from written(): {@C,R} */
        tile = letter(&say, &mark);
        for (int k = 0; k < 2 && x < 32 && y < 30 && !(s_gone >> x & 1); k++) {
            const uint8_t *t = chr + 16 * (k ? mark : tile);
            for (int i = 0; i < 64 * SCALE * SCALE; i++) {
                int px = i % (8 * SCALE), py = i / (8 * SCALE);
                if ((t[py / SCALE] | t[py / SCALE + 8]) >> (7 - px / SCALE) & 1) out[((y - k) * 8 * SCALE + py) * W + x * 8 * SCALE + px] = s_letters_ink;
            }
        }
        x++; shown--;
    }
    return true;
}

static void draw_caption(uint32_t *out, const EngMoment *m)
{
    static uint8_t ink[W * 128];
    static const EngMoment *drawn;
    int n = 0;
    if (!m->caption[0]) return;
    for (const char *c = m->caption; *c; c++) n += (*c & 0xC0) != 0x80;
    if (game_words(out, m->caption, n, n < 32 ? (33 - n) / 2 : 0, 4)) return;
    if (drawn != m) kunz_text(ink, W, 128, 16, 64, true, strcmp(s_scene->font, "game") ? s_scene->font : "", m->caption);
    drawn = m;
    for (int i = 0; i < W * 128; i++) { blend(&out[i + W * 32], 0, 144); if (ink[i]) blend(&out[i + W * 32], 0xFFFFFF, ink[i]); }
}

/* Words at frames (`words = FRAME ...`): the ones shown `t` frames into the moment. */
static const EngWords *words_now(const EngMoment *m, unsigned long t)
{
    const EngWords *w = NULL;
    for (int i = 0; i < m->nwords; i++) if (m->words[i].frame <= t) w = &m->words[i];
    return w;
}

/* As much of them as is written by `t`, plain, '\n' between lines: the first letter at their frame, each next one
 * `letters` frames later ({N}: N frames more). Returns the letters; *sounds: how many letter sounds the one that came at `t` makes.
 * shown: when each letter is seen instead (the game's queue, below); times, tiles: each letter's frame and its tiles (up to max). */
typedef struct { const unsigned long *shown; unsigned long *times; uint8_t *tiles; int max; } Written;
static int written_as(const EngWords *w, unsigned long t, char *out, size_t n, int *sounds, Written how)
{
    unsigned long at = w->frame;
    int count = 0;
    size_t o = 0;
    *sounds = 0;
    for (const char *c = w->text; *c; ) {
        if (*c == '{') {
            const char *e = strchr(c, '}');
            if (e) {
                unsigned col, row;
                if (c[1] == '/') { if (o + 1 < n) out[o++] = '\n'; }
                else if (c[1] == '@') {                 /* {@C,R}: the next letters at tile column C, row R (the game's letters) */
                    if (sscanf(c + 2, "%u,%u", &col, &row) == 2 && col < 32 && row < 30 && !strcmp(s_scene->font, "game") && o + 3 < n) {
                        out[o++] = '\x01'; out[o++] = (char)(' ' + col); out[o++] = (char)(' ' + row);
                    }
                }
                else at += strtoul(c + 1, NULL, 10);
                c = e + 1;
                continue;
            }
        }
        size_t len = 1;
        while ((c[len] & 0xC0) == 0x80) len++;
        if (count) at += s_scene->letters;
        if (how.shown ? how.shown[count] > t : at > t) break;
        const char *q = c;
        int mark, tile = strcmp(s_scene->font, "game") ? -1 : letter(&q, &mark);
        if (at == t)                                /* the game sounds each tile it writes that is not blank (04:9A66): a letter and its mark */
            *sounds = tile >= 0 ? (tile > 0) + (mark > 0) : c[0] != ' ' && strncmp(c, "\xE3\x80\x80", 3);
        if (how.times && count < how.max) { how.times[count] = at; how.tiles[count] = 1 + (tile >= 0 && mark > 0); }
        if (o + len < n) { memcpy(out + o, c, len); o += len; }
        count++;
        c += len;
    }
    out[o] = 0;
    return count;
}
static int written(const EngWords *w, unsigned long t, char *out, size_t n, int *sounds)
{
    return written_as(w, t, out, n, sounds, (Written){ 0 });
}

/* ---- the game's letters go through the game's queue ----
 * The game does not write its letters to the screen itself: 04:9A40 queues each tile (an entry of address, 0, 1 and the
 * tile: a letter, and its mark above as another), the box's clear (code 02, 04:98A3) 27 columns of 4 tiles from column 2,
 * the clear of the line above (code 07, 04:9904) 29 columns of 2 from column 0, and the NMI (0E:C645) takes the entries in
 * order while they fit in 120 a frame, each costing its tiles + 14. So a clear goes 6 or 7 columns a frame, and the letters
 * after it wait for it. `font = game` words go the same way: their frames and sounds stay the script's, what is seen is what
 * has gone through. `words = F` is the box's clear, `words = F {wipe top}` the line above's. */
enum { Q_LETTERS = 8192, Q_COLUMNS = 30 };
static struct {
    const EngScene *scene;
    const EngMoment *m;
    unsigned long start[ENG_WORDS];          /* an entry is seen from: its first letter, or its first column gone */
    int base[ENG_WORDS], wipe[ENG_WORDS];     /* where its letters' frames are; 1 the box's clear, 2 the line's, 0 words */
    unsigned long shown[Q_LETTERS];
    unsigned long gone[ENG_WORDS][Q_COLUMNS]; /* when a column of a clear is gone (ULONG_MAX: not by it) */
} s_q;

static int wipe_of(const EngWords *w)
{
    return !w->text[0] ? 1 : !strcmp(w->text, "{wipe top}") ? 2 : 0;
}

static void queue_for(const EngMoment *m)
{
    if (s_q.scene == s_scene && s_q.m == m) return;
    s_q.scene = s_scene;
    s_q.m = m;
    typedef struct { unsigned long frame, done; uint8_t cost; int word, k; } Entry;    /* k: a letter's index, or -1 - column */
    int n = 0, cap = 64;
    Entry *e = malloc(cap * sizeof *e);
    static unsigned long times[Q_LETTERS];
    static uint8_t tiles[Q_LETTERS];
    char none[1];
    int sounds, letters = 0;
    for (int i = 0; i < m->nwords && e; i++) {
        const EngWords *w = &m->words[i];
        s_q.wipe[i] = wipe_of(w);
        s_q.base[i] = letters;
        for (int c = 0; c < Q_COLUMNS; c++) s_q.gone[i][c] = ULONG_MAX;
        if (s_q.wipe[i]) {
            for (int c = s_q.wipe[i] == 1 ? 2 : 0; c <= 28; c++) {
                if (n == cap && !(e = realloc(e, (cap *= 2) * sizeof *e))) break;
                e[n++] = (Entry){ w->frame, 0, s_q.wipe[i] == 1 ? 4 + 14 : 2 + 14, i, -1 - c };
            }
            continue;
        }
        int count = written_as(w, ULONG_MAX, none, 1, &sounds, (Written){ NULL, times, tiles, Q_LETTERS - letters });
        if (count > Q_LETTERS - letters) count = Q_LETTERS - letters;
        for (int k = 0; k < count && e; k++)
            for (int j = 0; j < tiles[k]; j++) {
                if (n == cap && !(e = realloc(e, (cap *= 2) * sizeof *e))) break;
                e[n++] = (Entry){ times[k], 0, 1 + 14, i, k };
            }
        for (int k = 0; k < count; k++) s_q.shown[letters + k] = 0;
        letters += count;
    }
    if (!e) { s_q.m = NULL; return; }
    for (int i = 1; i < n; i++) {                       /* in the order they are queued (stable) */
        Entry x = e[i];
        int j = i;
        while (j > 0 && e[j - 1].frame > x.frame) { e[j] = e[j - 1]; j--; }
        e[j] = x;
    }
    unsigned long g = n ? e[0].frame : 0;
    for (int i = 0; i < n; g++) {
        if (e[i].frame > g) g = e[i].frame;
        for (int budget = 120; i < n && e[i].frame <= g && e[i].cost <= budget; i++) { budget -= e[i].cost; e[i].done = g; }
    }
    for (int i = 0; i < m->nwords; i++) s_q.start[i] = ULONG_MAX;
    for (int i = n - 1; i >= 0; i--) {
        int word = e[i].word;
        unsigned long *seen = e[i].k >= 0 ? &s_q.shown[s_q.base[word] + e[i].k] : NULL;
        if (seen && e[i].done > *seen) *seen = e[i].done;                /* a letter is seen with its mark, its last entry */
        else if (!seen) s_q.gone[word][-1 - e[i].k] = e[i].done;
        if (e[i].done < s_q.start[word]) s_q.start[word] = e[i].done;
    }
    for (int i = 0; i < m->nwords; i++) if (s_q.start[i] == ULONG_MAX) s_q.start[i] = m->words[i].frame;
    free(e);
}

static const void *s_ink_key;
static void box_words(uint32_t *out, const char *say, int shown, int all, const void *key)
{
    if (game_words(out, say, shown, 2, 25)) return;
    if (s_ink_scene != s_scene || s_ink_key != key || s_ink_shown != shown) {
        memset(s_ink, 0, sizeof s_ink);
        static uint8_t words[(W - 144) * (H / 4 - 24)];
        KunzLines l = kunz_text(words, W - 144, H / 4 - 24, 16, 52, false, strcmp(s_scene->font, "game") ? s_scene->font : "", say);
        if (shown < all) write_part(words, W - 144, H / 4 - 24, l, shown, all);
        s_ink_shown = shown;
        for (int y = 0; y < H / 4 - 24; y++) memcpy(s_ink + y * W + 72, words + y * (W - 144), W - 144);
        s_ink_scene = s_scene;
        s_ink_key = key;
    }
    for (int y = 0; y < H / 4; y++)
        for (int x = 0; x < W; x++) {
            uint32_t *d = &out[(H - H / 4 + y) * W + x];
            if (x >= 32 && x < W - 32 && y < H / 4 - 32) {
                bool edge = x < 38 || x >= W - 38 || y < 6 || y >= H / 4 - 38;
                blend(d, edge ? 0xFFFFFF : 0x000000, edge ? 255 : 208);
            }
            if (s_ink[y * W + x]) blend(d, 0xFFFFFF, s_ink[y * W + x]);
        }
}

static void draw_words(uint32_t *out, const EngMoment *m, unsigned long t)
{
    if (m->nwords) {
        const EngWords *w = words_now(m, t);
        static char text[2048];
        int sounds;
        if (!strcmp(s_scene->font, "game") && art_rom()) {             /* through the game's queue */
            int i = -1;
            queue_for(m);
            if (s_q.m != m) return;
            for (int k = 0; k < m->nwords; k++) if (s_q.start[k] <= t) i = k;
            if (i < 0) return;
            int words = s_q.wipe[i] ? i - 1 : i;
            if (words < 0 || s_q.wipe[words]) return;
            s_gone = 0;
            for (int c = 0; s_q.wipe[i] && c < Q_COLUMNS; c++) if (s_q.gone[i][c] <= t) s_gone |= 1u << c;
            if (written_as(&m->words[words], t, text, sizeof text, &sounds, (Written){ s_q.shown + s_q.base[words] }))
                game_words(out, text, 1 << 20, 2, 25);
            s_gone = 0;
            return;
        }
        if (!w || wipe_of(w)) return;
        int n = written(w, t, text, sizeof text, &sounds);
        if (s_trace > 1) fprintf(stderr, "scene: frame %lu words %d %d\n", reg_frame(), (int)(w - m->words) + 1, n);
        if (n) box_words(out, text, 1 << 20, 1 << 20, (const char *)w + n);
        return;
    }
    if (!m->say[0]) return;
    int all, shown = letters(m, &all);
    box_words(out, m->say, shown, all, (const char *)m + 1);
}

/* ---- the picture of a moment -------------------------------------------------------------- */

typedef struct { float x, y; int pose; bool right; } Stand;

/* Its picture `t` frames into a list of poses, each for its own frames or `every`. */
static int pose_at(const uint8_t *pose, const uint8_t *hold, int n, unsigned every, unsigned long t)
{
    unsigned long all = 0;
    if (!n) return -1;
    for (int i = 0; i < n; i++) all += hold && hold[i] ? hold[i] : every;
    if (!all) return pose[0];
    t %= all;
    for (int i = 0; i < n; i++) {
        unsigned d = hold && hold[i] ? hold[i] : every;
        if (t < d) return pose[i];
        t -= d;
    }
    return pose[n - 1];
}

/* A step `by`: the whole dots it has gone after `n` of its frames (the game moves a frame's dots in that frame). */
static float gone(const EngStep *s, int axis, unsigned long n) { return (float)eng_step_gone(s, axis, n); }
static void end_of(const EngStep *s, float *x, float *y)
{
    if (s->by) { *x = s->x + gone(s, 0, s->frames); *y = s->y + gone(s, 1, s->frames); }
    else { *x = s->x; *y = s->y; }
}

/* What an actor does, `t` frames after he began, in a moment of `length` frames. */
static Stand stand(const EngActor *a, unsigned long t, unsigned long length)
{
    if (!a->nsteps) {
        float k = length && t < length ? (float)t / (float)length : 1;
        return (Stand){ a->x + (a->to_x - a->x) * k, a->y + (a->to_y - a->y) * k, pose_at(a->pose, NULL, a->nposes, a->every, t), a->right };
    }
    unsigned long all = 0;
    for (int i = 0; i < a->nsteps; i++) all += a->step[i].frames;
    if (a->loop && all) t %= all;
    float x = a->x, y = a->y;
    const EngStep *s = a->step;
    for (int i = 1; i < a->nsteps && t >= s->frames; i++) { t -= s->frames; end_of(s, &x, &y); s++; }
    if (s->by) {
        unsigned long n = t < s->frames ? t + 1 : s->frames;
        return (Stand){ s->x + gone(s, 0, n), s->y + gone(s, 1, n), pose_at(s->pose, s->hold, s->nposes, s->every, t), s->right };
    }
    float k = t < s->frames ? (float)t / (float)s->frames : 1;
    return (Stand){ x + (s->x - x) * k, y + (s->y - y) * k, pose_at(s->pose, s->hold, s->nposes, s->every, t), s->right };
}

/* Whether actor i is on the picture `t` frames into the moment, and how long he has been. */
static bool seen(const EngActor *a, unsigned long t) { return t >= a->from && (!a->until || t < a->until); }

const uint32_t *kunz_scene_present(int *width, int *height)
{
    static uint32_t out[W * H];
    if (!s_scene) return NULL;
    const EngMoment *m = &s_scene->moment[s_moment];
    unsigned long t = reg_frame() - s_since;
    unsigned long length = frames(m);
    for (int i = 0; i < W * H; i++) out[i] = s_scene == &s_table ? s_table_px[i] : 0xFF000000u | m->colour;
    int shake = m->shake && t < length ? (t & 2 ? m->shake : -m->shake) * SCALE : 0;
    bool trace = s_trace > 1;
    for (int i = 0; i < m->nactors; i++) {
        const EngActor *a = &m->actor[i];
        if (!seen(a, t)) continue;
        Stand s = stand(a, reg_frame() - s_clock[i] - a->from, length);
        if (s_scene->grid) { s.x = floorf(s.x); s.y = floorf(s.y); }
        if (trace) fprintf(stderr, "scene: frame %lu actor %d at %g %g pose %d%s\n", reg_frame(), i + 1, s.x, s.y, s.pose, s.right ? " right" : "");
        float x = s.x * SCALE, y = s.y * SCALE + shake;
        if (a->picture[0]) {
            const Picture *p = picture(a->picture);
            if (p) draw_picture(out, p, a->steps, s.pose >= 0 ? s.pose : (int)(t / a->every % a->steps), x, y, a->size * SCALE / s_scene->detail, s.right);
        } else
            art_player(out, W, H, a->team, a->member - 1, s.pose > 0 ? s.pose : 0, s.right,
                       (int)x, (int)y, (int)(a->size * SCALE + 0.5f));
    }
    s_letters_ink = 0xFFFFFFFFu;                                 /* the last ink whose frame has come */
    for (int i = 0; i < m->ninks; i++) if (m->ink_from[i] <= t) s_letters_ink = 0xFF000000u | (m->ink[i] & 0xFFFFFFu);
    draw_caption(out, m);
    draw_words(out, m, t);
    if (m->fade_game) {                         /* in: black until the last 6 frames, then 3 steps of 2; out the other way */
        int level = 3;
        if (m->fade_in && t < m->fade) { unsigned long left = m->fade - t; level = left > 6 ? -1 : 3 - (int)((left + 1) / 2); }
        if (m->fade_out && !m->wait && t + m->fade >= length) { long u = (long)t - (long)(length - m->fade); int l = u >= 6 ? -1 : 2 - (int)(u / 2); if (l < level) level = l; }
        if (level < 3) game_fade(out, W * H, level);
    } else {
        unsigned dark = m->fade_in && t < m->fade ? (unsigned)(255 - 255 * t / m->fade) : 0;
        if (m->fade_out && !m->wait && t + m->fade > length) dark = (unsigned)(t >= length ? 255 : 255 * (t + m->fade - length) / m->fade);
        for (int i = 0; dark && i < W * H; i++) blend(&out[i], 0, dark);
    }
    *width = W;
    *height = H;
    return out;
}

/* ---- in the game's flow ---------------------------------------------------------------------- */

void kunz_scene_input(const uint8_t buttons[2])
{
    uint8_t now = buttons[0] | buttons[1];
    s_pressed |= now & (uint8_t)~s_pads;
    s_pads = now;
}

int kunz_scene_on(void) { return !s_scene ? 0 : s_scene == &s_table ? 2 : 1; }
const char *kunz_scene_song(void) { return s_scene ? s_scene->moment[s_moment].music : ""; }

/* The machine runs `target` when the hook returns 1, then comes back to what is on the stack. */
static void run_then(uint16_t target, uint8_t a)
{
    CycModRegs r;
    cyc_mod_regs(&r);
    cyc_mod_poke((uint16_t)(0x100 + r.s), (uint8_t)((target - 1) >> 8));
    cyc_mod_poke((uint16_t)(0x100 + (uint8_t)(r.s - 1)), (uint8_t)(target - 1));
    r.s = (uint8_t)(r.s - 2);
    r.a = a;
    cyc_mod_set_regs(&r);
}

/* Come back to the hook at `back` a frame later. 0F:F130 waits for one, which takes the NMI
 * (and so does music): it is turned on while the scene plays (0F:FED9), if the game had it off. */
static bool s_woken;
static int  s_tune = -1;                        /* a tune a cue asks for in this frame: the game's request runs first */
static void stay(uint16_t back)
{
    run_then(back, 0);
    run_then(0xF130, 0);
    if (!(cyc_cpu_ram()[0xE5] & 0x80)) { run_then(0xFED9, 0); s_woken = true; }
    if (s_tune >= 0) run_then(0xFA70, (uint8_t)s_tune);
    s_tune = -1;
}

static bool id_of(const char *v, long *id)
{
    char *end;
    *id = strtol(v, &end, 16);
    return *v && !*end && strlen(v) <= 2;
}

static void sound(const char *key)
{
    long id;
    if (eng_tune_by_key(key, false)) kunz_audio_sound(key, false);
    else if (id_of(key, &id) && kunz_audio_is_music((uint8_t)id)) s_tune = (int)id;    /* a tune: as the game asks for one, before the wait (stay) */
    else if (id_of(key, &id)) kunz_audio_play((uint8_t)id);
}

/* What is heard of the actors and the words in this frame. */
static void hear(const EngMoment *m)
{
    static unsigned long last;
    unsigned long now = reg_frame();
    if (now == last) return;
    last = now;
    unsigned long here = now - s_since;
    for (int i = 0; i < m->ncues; i++) if (m->cue[i].frame == here) sound(m->cue[i].key);
    if (m->nwords) {
        const EngWords *w = words_now(m, here);
        static char text[2048];
        int sounds = 0;
        if (w) written(w, here, text, sizeof text, &sounds);
        while (s_scene->letter_sound >= 0 && sounds-- > 0) kunz_audio_play((uint8_t)s_scene->letter_sound);
    }
    for (int i = 0; i < m->nactors; i++) {
        const EngActor *a = &m->actor[i];
        if (!seen(a, here)) continue;
        unsigned long t = now - s_clock[i] - a->from, all = 0;
        for (int k = 0; k < a->nsteps; k++) all += a->step[k].frames;
        if (a->loop && all) t %= all;
        for (int k = 0; k < a->nsteps; t -= a->step[k].frames, k++) {
            if (!t && a->step[k].sound[0]) sound(a->step[k].sound);
            if (t < a->step[k].frames) break;
        }
    }
    int all, n = letters(m, &all);
    if (!s_scene->letters || s_written || (now - s_since) % s_scene->letters || n > all || (now - s_since) / s_scene->letters >= (unsigned long)all) return;
    const char *c = m->say;
    for (; *c; c++) if ((*c & 0xC0) != 0x80 && !--n) break;
    if (*c != ' ' && *c != '\n' && strncmp(c, "\xE3\x80\x80", 3) && s_scene->letter_sound >= 0) kunz_audio_play((uint8_t)s_scene->letter_sound);
}

static void begin(int moment, uint16_t back)
{
    const EngMoment *m = &s_scene->moment[moment];
    unsigned long clock[ENG_MOMENT_ACTORS];
    long id;
    s_moment = moment;
    s_since = reg_frame();
    s_written = false;
    memcpy(clock, s_clock, sizeof clock);
    for (int i = 0; i < ENG_MOMENT_ACTORS; i++) s_clock[i] = moment && m->actor[i].on ? clock[m->actor[i].on - 1] : s_since;
    s_pressed = 0;
    s_trace = getenv("KUNZ_SCENE_TRACE") ? atoi(getenv("KUNZ_SCENE_TRACE")) : 0;
    if (s_trace) fprintf(stderr, "scene: frame %lu %s moment %d\n", reg_frame(), s_scene->key, moment + 1);
    sound(m->sound);
    hear(m);
    stay(back);
    if (m->music[0]) {                          /* 0F:FA70, the game's own request */
        uint8_t song = !strcmp(m->music, "none") ? 0 : eng_tune_by_key(m->music, true) ? SONG_ID : id_of(m->music, &id) ? (uint8_t)id : 0;
        const uint8_t *ram = cyc_cpu_ram();
        /* a story told in place of the game's own begins with the song the game has just begun for it: it goes on */
        if (!(moment == 0 && s_scene->replaces >= 0 && song && song != SONG_ID && ram[SND_MUSIC] == song && (ram[SND_FLAGS] & 0x02)))
            run_then(0xFA70, song);
    }
}

static bool s_leaving;
static int           s_telling = -1, s_told = -1;      /* the game's story being told by a content scene, and the last one */
static unsigned long s_told_at;
bool kunz_scene(const char *key, uint16_t back)
{
    if (!s_scene) {
        s_scene = s_leaving ? NULL : !strcmp(key, KUNZ_TABLE) ? &s_table : eng_scene_by_key(key);
        if (s_scene == &s_table) league_draw(s_table_px);
        s_leaving = false;
        if (!s_scene) return false;
        begin(0, back);
        return true;
    }
    const EngMoment *m = &s_scene->moment[s_moment];
    bool next = (s_pressed & 0xC0) != 0, end = (s_pressed & 0x10) != 0;
    int all;
    if (next && letters(m, &all) < all) { s_written = true; s_pressed = 0; next = false; }        /* first the rest of the words */
    next |= !m->wait && reg_frame() - s_since >= frames(m);
    if (m->forever) next = end = false;
    if (end || (next && s_moment + 1 == s_scene->nmoments)) {
        if (getenv("KUNZ_SCENE_TRACE")) fprintf(stderr, "scene: frame %lu %s over\n", reg_frame(), s_scene->key);
        s_scene = NULL;
        if (!s_woken) return false;
        s_woken = false;                        /* off again (0F:FEE5), then here for the last time */
        s_leaving = true;
        run_then(back, 0);
        run_then(0xFEE5, 0);
        return true;
    }
    if (next) begin(s_moment + 1, back);
    else { hear(m); stay(back); }
    return true;
}

void kunz_scene_state_loaded(void) { s_scene = NULL; s_woken = s_leaving = false; s_tune = -1; s_telling = s_told = -1; }

/* ---- the game's own stories, told by content scenes ------------------------------------------------- */

/* A content scene with `replaces = ID` is told when the game begins its story ID: at the scene routine's
 * entry (04:809E; 04:8030 at half time, 0F:FD31), before the game loads the story's cast ($0445 bit 7 clear).
 * The machine waits there as for any scene. When it is over the game's story is taken as ended ($0445 = 0,
 * what its last script byte does); the loops that end with their music (VS intros 11-1C, half times 03-0E)
 * are given the game's own request to stop it (0F:FA70 with 0), unless it is over already (the game stops it then). Until the game has gone on, it is not told
 * again, and the game's own is not run. */
static int on_story(uint16_t addr)
{
    if (cyc_mod_isolated()) return 0;
    const uint8_t *ram = cyc_cpu_ram();
    int id = ram[0x0445] & 0x7F;
    unsigned long now = reg_frame();
    if (s_telling >= 0) {
        const EngScene *sc = eng_scene_replacing(s_telling);
        if (sc && kunz_scene(sc->key, addr)) return 1;
        bool music = (s_telling >= 0x03 && s_telling <= 0x0E) || (s_telling >= 0x11 && s_telling <= 0x1C);
        if (s_trace) fprintf(stderr, "scene: frame %lu the game's story %02X told by %s\n", now, s_telling, sc ? sc->key : "?");
        s_told = s_telling;
        s_told_at = now;
        s_telling = -1;
        cyc_mod_poke(0x0445, 0);
        /* the game's loop steps its colours' fade (0E:CEAB) while its story runs; the machine waited here instead, so the fade
           it began is taken as done, as it is in the game by then ($06D8 bit 7, $06D9 = FF): the next fade begins from there */
        if (!(ram[0x06D8] & 0x81)) { cyc_mod_poke(0x06D9, 0xFF); cyc_mod_poke(0x06D8, ram[0x06D8] | 0x80); }
        if (s_told == 0x1D || s_told == 0x1E) cyc_mod_poke(0xDE, ram[0xDE] | 0x40);      /* what command 18 says */
        /* the routine's answer to the ending's loop (04:810D): carry set when 0F or 10 is over ($0446 CF or D0), else clear */
        CycModRegs r;
        cyc_mod_regs(&r);
        r.p = (uint8_t)((r.p & ~1u) | (ram[0x0446] == 0xCF || ram[0x0446] == 0xD0));
        cyc_mod_set_regs(&r);
        if (music && (ram[SND_FLAGS] & 0x02)) run_then(0xFA70, 0);         /* still on: the game's request ends it, and returns */
        return 1;
    }
    if (!id) return 0;
    if (id == s_told && now - s_told_at < 30) { s_told_at = now; return 1; }       /* its loop starts it again */
    if (ram[0x0445] & 0x80) return 0;
    const EngScene *sc = eng_scene_replacing(id);
    if (!sc || !kunz_scene(sc->key, addr)) return 0;
    s_telling = id;
    return 1;
}

bool kunz_scenes_dir(const char *dir)
{
    if (eng_scenes_load_dir(dir) < 0) return false;
    bool any = false;
    for (int id = 1; id <= 0x2B; id++) any |= eng_scene_replacing(id) != NULL;
    if (any && !(nes_mod_set_function_hook_enabled("kunz.story.run", 1) && nes_mod_set_function_hook_enabled("kunz.story.half", 1))) {
        fprintf(stderr, "scenes: the game's stories cannot be told in this build (kunz.story.run)\n");
        return false;
    }
    return true;
}

/* Everything a loaded scene names exists. */
bool kunz_scene_references(void)
{
    bool ok = true;
    const EngScene *s;
    for (int n = 0; (s = eng_scene_at(n)); n++)
        for (int i = 0; i < s->nmoments; i++) {
            const EngMoment *m = &s->moment[i];
            const char *missing = NULL, *what = "";
            long id;
            if (m->music[0] && strcmp(m->music, "none") && !eng_tune_by_key(m->music, true) && !id_of(m->music, &id)) missing = m->music, what = "song";
            if (m->sound[0] && !eng_tune_by_key(m->sound, false) && !id_of(m->sound, &id)) missing = m->sound, what = "sound";
            for (int c = 0; c < m->ncues; c++)
                if (!eng_tune_by_key(m->cue[c].key, false) && !id_of(m->cue[c].key, &id)) missing = m->cue[c].key, what = "sound";
            for (int a = 0; a < m->nactors; a++) {
                const EngActor *e = &m->actor[a];
                if (e->picture[0] && !picture(e->picture)) missing = e->picture, what = "picture";
                int poses = e->picture[0] ? e->steps : 42;
                for (int k = 0; k < e->nposes; k++) if (e->pose[k] >= poses) missing = e->picture[0] ? e->picture : e->team, what = "such pose of";
                for (int s = 0; s < e->nsteps; s++) {
                    const EngStep *p = &e->step[s];
                    for (int k = 0; k < p->nposes; k++) if (p->pose[k] >= poses) missing = e->picture[0] ? e->picture : e->team, what = "such pose of";
                    if (p->sound[0] && !eng_tune_by_key(p->sound, false) && !id_of(p->sound, &id)) missing = p->sound, what = "sound";
                }
                if (e->on && (!i || e->on > s->moment[i - 1].nactors)) missing = e->picture[0] ? e->picture : e->team, what = "actor before this one to go on as";
                const RegTeam *t = reg_by_key(e->team);
                if (!e->picture[0] && !(t ? e->member <= t->squad : id_of(e->team, &id) && id < REG_ORIG_TEAMS && e->member <= (id ? 6 : 10)))
                    missing = e->team, what = "player of team";
            }
            if (missing) { fprintf(stderr, "scenes: %s moment %d: no %s `%s`\n", s->key, i + 1, what, missing); ok = false; }
        }
    return ok;
}

static int on_start(uint16_t addr)
{
    if (!s_preview || cyc_mod_isolated()) return 0;
    if (kunz_scene(s_preview, addr)) return 1;
    s_preview = NULL;
    return 0;
}

bool kunz_scene_preview(const char *key)
{
    const EngScene *s = eng_scene_by_key(key);
    if (!s) { fprintf(stderr, "scenes: no scene `%s` loaded (give --content first)\n", key); return false; }
    s_preview = s->key;
    return nes_mod_set_function_hook_enabled("kunz.scene.start", 1);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_scenes(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_scenes_constructor)(void) = register_scenes;
#pragma comment(linker, "/include:register_scenes_constructor")
static void __cdecl register_scenes(void)
#else
static void register_scenes(void) __attribute__((constructor));
static void register_scenes(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.scene.start", 0xEAE6, on_start) ||
        !nes_mod_register_function_entry_plugin("kunz.story.run", 0x809E, on_story) ||
        !nes_mod_register_function_entry_plugin("kunz.story.half", 0x8030, on_story))
        fprintf(stderr, "kunz: scene registration failed\n");
}
