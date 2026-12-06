/* team_art.c - registry teams' own player art, drawn by the presentation only.
 *
 * The machine draws its picture exactly
 * as the console does; this module never writes RAM, OAM, CIRAM, CHR or
 * registers. It installs a stock-width compositor (cyc_render.h) that
 * rebuilds the presented picture from the PPU's own background capture plus
 * the frame's OAM drawn by the NES rules, and on the way draws registry
 * players' pieces from the team's art (.team keys, content/teams/README.md
 * "Player art"):
 *
 *   heads       = <png>   24 wide, 8 per player (48 for six): a row of three 8x8 cells:
 *                         front left, front right, side head facing left
 *   portraits   = <png>   16 wide, 21 per player: his face in the status bar, any
 *                         colours, in place of the game's (06:8B78)
 *   sprites     = <png>   128 x 96: the shared sprite tiles 00-BF (16 a row),
 *                         redrawn for this team's players; a tile with no
 *                         opaque pixel keeps the game's
 *   kit_pattern = stripes|hoops <NES colour> <width>
 *                         the kit colour (sub-palette 1 / 3, colour 2) drawn
 *                         in two colours
 *
 * and in a [player N] section:
 *   frames      = <png>   his drawings of the game's 42 animation frames
 *                         (00-29), 7 cells a row, 6 rows; more
 *                         rows of 6 are further steps of every frame, shown in
 *                         turn (FRAME_STEP machine frames each). Cells are square
 *                         and of any size (64 or more): the player stands in the
 *                         middle, his soles at 9/16 of the height. An empty cell
 *                         keeps the game's drawing. Any colours; they follow the
 *                         console's depth and cover rules but not its limit of
 *                         eight pieces a line.
 *
 * Whose piece is it:
 *   heads    by tile (0E:DBB9): for match slot X of side s,
 *            m = $0451[X] & $0F gives the head tiles $BE+2m (cell 0), $BF+2m
 *            (cell 1), $DD+m (cell 2), with palette bit 1 = s.
 *   bodies   by draw-time attribution: observation-only entry hooks at
 *            0E:DA05 (object draw), 0E:D191 (end of the draw) and 0F:FECE (OAM
 *            DMA) record which object each OAM slot of the shown frame came
 *            from (player objects: $B3 = 0 side 1, 1 side 2).
 * Every piece keeps its own position, flips, priority and the 8-per-line
 * rule, so art moves, mirrors, animates and hides exactly as the game's.
 *
 * Colours: a pixel with alpha < 128 is transparent. In an indexed PNG,
 * palette entries 1-3 are the piece's own kit colours (the sprite
 * sub-palette, so `kit` / `clash_kit` keep working; in `frames`, 4-6 are those of
 * the player's second sub-palette) and entry 0 is transparent; `frames` keep every
 * other colour as it is, elsewhere every other pixel snaps to the nearest NES colour as the
 * runtime shows it (tools/art/nes_palette.py is the same rule).
 *
 * Proof hooks (tests/art_check.py):
 *   KUNZ_ART_CHECK=1  every frame end: rebuild without art and compare with
 *                     the machine's picture (must be equal); rebuild with art
 *                     and count changed pixels outside registry players'
 *                     pieces (must be 0); compare the attribution of every
 *                     head piece with its tile identity; summary at exit.
 */
#include "registry.h"
#include "cyc_core.h"
#include "cyc_render.h"
#include "cyc_video.h"
#include "mod_function_hooks.h"
#include "kunz_extras.h"
#include "techniques.h"
#include "ball.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "../../third_party/nesrecomp/runner/src/stb_image.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#define CELLS 3
#define SHARED_TILES 0xC0
/* Pixel codes after loading: 0-63 a NES colour, KIT|v (v 1-3) the piece's
 * sub-palette colour v, CLEAR transparent. Before snapping, RGB is kept. */
enum { CLEAR = 0xFF, KIT = 0x80, RGB_PENDING = 0x40 };

typedef struct {
    uint8_t  code[64];
    uint32_t rgb[64];
} Cell;

enum { FRAMES_X = 7, FRAMES_Y = 6, FRAMES = FRAMES_X * FRAMES_Y, FRAME_STEP = 6, MAX_STEPS = 16 };
typedef struct {                        /* a player's own drawings */
    uint32_t *px;                       /* 0 clear; 1-6 kit colour; else ARGB */
    int       w, cell, steps, foot;     /* the cell's row that stands on the ground */
    bool      used[FRAMES];             /* frames; a technique's phases */
    bool      rows;                     /* a row is a phase, its cells the steps (techniques, balls); else a sheet of frames */
} Frames;

enum { FACE_W = 16, FACE_H = 21 };

typedef struct {
    bool on, has_heads, has_sprites;
    Frames frames[REG_PLAYERS];
    uint32_t *faces;                                    /* 16 x 21 per player, or NULL */
    Cell head[REG_PLAYERS][CELLS];
    Cell tile[SHARED_TILES];
    bool tile_on[SHARED_TILES];
    uint8_t pattern, pattern_colour, pattern_width;     /* REG_PATTERN_* */
} TeamArt;

static TeamArt **s_art;                         /* by the team's index; NULL: no art of its own */
static int       s_art_n;
static const TeamArt s_none;
static const TeamArt *art_of(const RegTeam *t) { return t->index < s_art_n && s_art[t->index] ? s_art[t->index] : &s_none; }
static Frames   s_technique[ENG_MAX_TECHNIQUES];        /* their own poses */
static Frames   s_ball[ENG_MAX_BALLS];
static bool     s_snapped, s_check;
static uint32_t s_bg[256 * 240], s_canvas[256 * 240];

static struct {
    unsigned long frames, declined, rebuilt, differ, differ_px;   /* rebuild without art vs the machine */
    unsigned long art_frames, pieces, changed_px, outside_px;
    unsigned long attributed, misattributed;              /* head pieces: map vs tile identity */
} s_stat;

/* ---- loading ---------------------------------------------------------------------- */

/* PLTE (+ tRNS) of an indexed PNG, so that pixels can be given back their
 * palette index; n = 0 for any other PNG. */
static int png_palette(const char *path, uint8_t rgba[256][4])
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t sig[8], len[4], type[4];
    int n = 0, indexed = 0;
    if (fread(sig, 1, 8, f) != 8) { fclose(f); return 0; }
    while (fread(len, 1, 4, f) == 4 && fread(type, 1, 4, f) == 4) {
        uint32_t L = (uint32_t)len[0] << 24 | (uint32_t)len[1] << 16 | (uint32_t)len[2] << 8 | len[3];
        uint8_t *d = L ? malloc(L) : NULL;
        if (L && (!d || fread(d, 1, L, f) != L)) { free(d); break; }
        fseek(f, 4, SEEK_CUR);                          /* CRC */
        if (!memcmp(type, "IHDR", 4) && L >= 10) indexed = d[9] == 3;
        else if (!memcmp(type, "PLTE", 4)) {
            n = (int)(L / 3);
            for (int i = 0; i < n && i < 256; i++) { memcpy(rgba[i], d + 3 * i, 3); rgba[i][3] = 255; }
        } else if (!memcmp(type, "tRNS", 4))
            for (uint32_t i = 0; i < L && i < (uint32_t)n; i++) rgba[i][3] = d[i];
        free(d);
        if (!memcmp(type, "IEND", 4)) break;
    }
    fclose(f);
    return indexed ? n : 0;
}

/* Read a sheet of `cols` x `rows` 8x8 cells into cell[r * cols + c]. */
static bool load_sheet(const char *key, const char *path, int cols, int rows, Cell *cell, bool *any)
{
    int w, h, ch;
    unsigned char *px = stbi_load(path, &w, &h, &ch, 4);
    if (!px) { fprintf(stderr, "art: %s: cannot read %s (%s)\n", key, path, stbi_failure_reason()); return false; }
    if (w != 8 * cols || h != 8 * rows) {
        fprintf(stderr, "art: %s: %s is %dx%d; this sheet is %dx%d\n", key, path, w, h, 8 * cols, 8 * rows);
        stbi_image_free(px);
        return false;
    }
    uint8_t pal[256][4];
    int npal = png_palette(path, pal);
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            Cell *k = &cell[r * cols + c];
            bool opaque = false;
            for (int i = 0; i < 64; i++) {
                const unsigned char *p = px + 4 * ((8 * r + i / 8) * w + 8 * c + i % 8);
                int idx = -1;
                for (int e = 0; e < npal && idx < 0; e++)
                    if (!memcmp(pal[e], p, 4)) idx = e;
                k->rgb[i] = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
                if (p[3] < 128 || idx == 0) k->code[i] = CLEAR;
                else if (idx >= 1 && idx <= 3) k->code[i] = (uint8_t)(KIT | idx);
                else k->code[i] = RGB_PENDING;
                opaque |= k->code[i] != CLEAR;
            }
            if (any) any[r * cols + c] = opaque;
        }
    stbi_image_free(px);
    return true;
}

/* phases 0: a player's sheet of the game's frames; else a technique's, a row per phase. */
static bool load_frames(const char *key, const char *path, Frames *f, int phases)
{
    int w, h, ch;
    unsigned char *px = stbi_load(path, &w, &h, &ch, 4);
    if (!px) { fprintf(stderr, "art: %s: cannot read %s (%s)\n", key, path, stbi_failure_reason()); return false; }
    int cell = phases ? h / phases : w / FRAMES_X, rows = cell ? h / cell : 0;
    if (cell < 64 || w % cell || h % cell || !rows ||
        (phases ? w / cell > MAX_STEPS : w % FRAMES_X || rows % FRAMES_Y || rows / FRAMES_Y > MAX_STEPS)) {
        if (phases) fprintf(stderr, "art: %s: %s is %dx%d; a technique has %d rows of square cells of 64 pixels or more\n", key, path, w, h, phases);
        else fprintf(stderr, "art: %s: %s is %dx%d; frames are 7 x 6 square cells of 64 pixels or more\n", key, path, w, h);
        stbi_image_free(px);
        return false;
    }
    uint8_t pal[256][4];
    int npal = png_palette(path, pal);
    uint32_t *out = malloc((size_t)w * (size_t)h * sizeof *out);
    if (!out) { stbi_image_free(px); return false; }
    memset(f->used, 0, sizeof f->used);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const unsigned char *p = px + 4 * ((size_t)y * w + x);
            uint32_t v = 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
            for (uint32_t e = 0; e < 7 && (int)e < npal; e++)
                if (!memcmp(pal[e], p, 4)) { v = e; break; }
            if (p[3] < 128) v = 0;
            out[(size_t)y * w + x] = v;
            if (v) f->used[phases ? y / cell : y / cell % FRAMES_Y * FRAMES_X + x / cell] = true;
        }
    stbi_image_free(px);
    f->rows = phases != 0;
    f->px = out; f->w = w; f->cell = cell; f->foot = cell * 9 / 16; f->steps = phases ? w / cell : rows / FRAMES_Y;
    return true;
}

/* Any colours; nothing in it is a kit's. */
bool ball_art_load(const EngBall *b)
{
    if (!b->drawing[0]) return true;
    int i = 0, w, h;
    while (eng_ball_at(i) != b) i++;
    Frames *f = &s_ball[i];
    f->px = art_load_png(b->drawing, &w, &h);
    if (!f->px || w != 4 * h || h < 8 || h > 64) { fprintf(stderr, "art: ball %s: %s must be a row of 4 square cells of 8 to 64 pixels\n", b->key, b->drawing); return false; }
    for (int p = 0; p < w * h; p++) f->px[p] = f->px[p] >> 31 ? f->px[p] | 0xFF000000u : 0;
    f->w = w; f->cell = h; f->steps = 4; f->rows = true;
    f->foot = h - 3;                                    /* the game's ball reaches three rows below its place */
    return true;
}
static const Frames *match_ball(void)
{
    const EngBall *b = kunz_match_ball();
    int i = 0;
    while (b && eng_ball_at(i) != b) i++;
    return b && s_ball[i].px && reg_peek(0x052E) == 0x60 ? &s_ball[i] : NULL;
}

bool team_art_load(const RegTeam *t)
{
    if (t->index >= s_art_n) {
        TeamArt **more = realloc(s_art, (size_t)(t->index + 1) * sizeof *more);
        if (!more) return false;
        for (int i = s_art_n; i <= t->index; i++) more[i] = NULL;
        s_art = more;
        s_art_n = t->index + 1;
    }
    TeamArt *a = calloc(1, sizeof *a);
    if (!a) return false;
    for (int j = 0; j < REG_PLAYERS; j++) {
        const EngTechnique *q = t->player[j].technique;
        if (q && q->drawing[0]) {
            Frames *f = &s_technique[eng_technique_index(q)];
            if (!f->px && !load_frames(q->key, q->drawing, f, q->nphases)) return false;
            a->on = true;
        }
        if (!t->player[j].frames[0]) continue;
        if (!load_frames(t->key, t->player[j].frames, &a->frames[j], 0)) return false;
        a->on = true;
    }
    if (t->heads[0]) {
        if (!load_sheet(t->key, t->heads, CELLS, t->squad, &a->head[0][0], NULL)) return false;
        a->has_heads = true;
    }
    if (t->portraits[0]) {
        int w, h;
        a->faces = art_load_png(t->portraits, &w, &h);
        if (!a->faces || w != FACE_W || h != FACE_H * t->squad) {
            fprintf(stderr, "art: %s: portraits %s must be %d x %d\n", t->key, t->portraits, FACE_W, FACE_H * t->squad);
            return false;
        }
        a->on = true;
    }
    if (t->sprites[0]) {
        if (!load_sheet(t->key, t->sprites, 16, SHARED_TILES / 16, a->tile, a->tile_on)) return false;
        a->has_sprites = true;
    }
    a->pattern = t->pattern;
    a->pattern_colour = t->pattern_colour;
    a->pattern_width = t->pattern_width;
    a->on |= a->has_heads || a->has_sprites || a->pattern;
    if (a->on) s_art[t->index] = a;
    else free(a);
    return true;
}

/* Nearest usable NES colour (tools/art/nes_palette.py snap): $0D and the
 * duplicate blacks are skipped, the lowest value wins a tie. Done once, from
 * the runtime's own colours, on the first frame drawn. */
static uint8_t snap(uint32_t x, const uint32_t pal[64])
{
    long best = -1;
    int bv = 0x0F;
    for (int v = 0; v < 64; v++) {
        if (v == 0x0D || ((v & 0x0F) >= 0x0E && v != 0x0F)) continue;
        long dr = (long)((x >> 16) & 255) - (long)((pal[v] >> 16) & 255);
        long dg = (long)((x >> 8) & 255) - (long)((pal[v] >> 8) & 255);
        long db = (long)(x & 255) - (long)(pal[v] & 255);
        long d = dr * dr + dg * dg + db * db;
        if (best < 0 || d < best) { best = d; bv = v; }
    }
    return (uint8_t)bv;
}

static void snap_cell(Cell *k, const uint32_t pal[64])
{
    for (int i = 0; i < 64; i++)
        if (k->code[i] == RGB_PENDING) k->code[i] = snap(k->rgb[i], pal);
}

/* The nearest NES colour as the runtime shows it now (stadium_art.c). */
uint8_t art_snap(uint32_t rgb)
{
    uint32_t pal[64];
    for (int v = 0; v < 64; v++) pal[v] = cyc_render_color_value((uint8_t)v);
    return snap(rgb, pal);
}

/* A PNG as w x h ARGB (free() it), or NULL. */
uint32_t *art_load_png(const char *path, int *w, int *h)
{
    int ch;
    unsigned char *px = stbi_load(path, w, h, &ch, 4);
    if (!px) return NULL;
    size_t n = (size_t)*w * (size_t)*h;
    uint32_t *out = malloc(n * 4);
    for (size_t i = 0; out && i < n; i++)
        out[i] = (uint32_t)px[4 * i + 3] << 24 | (uint32_t)px[4 * i] << 16 | (uint32_t)px[4 * i + 1] << 8 | px[4 * i + 2];
    stbi_image_free(px);
    return out;
}

static void snap_all(void)
{
    uint32_t pal[64];
    for (int v = 0; v < 64; v++) pal[v] = cyc_render_color_value((uint8_t)v);
    for (int t = 0; t < s_art_n; t++) {
        if (!s_art[t]) continue;
        for (int j = 0; j < REG_PLAYERS; j++)
            for (int c = 0; c < CELLS; c++) snap_cell(&s_art[t]->head[j][c], pal);
        for (int i = 0; i < SHARED_TILES; i++) snap_cell(&s_art[t]->tile[i], pal);
    }
    s_snapped = true;
}

/* ---- draw-time attribution ----------------------------------------
 *
 * Which object every OAM slot of the displayed frame belongs to, observed as
 * the game draws (entry hooks that return 0: the game runs unchanged):
 *   0E:DA05  draws object $34 from the OAM cursor down: $0512, with $0300
 *            borrowing when the 64 slots are full. Shadows and markers come
 *            through here too, with $B3 = 3 (0E:DDA0).
 *   0E:D191  hides every slot below the cursor: the draw is over.
 *   0F:FECE  OAM DMA in the NMI: the slots as they are now (a draw still in
 *            progress tears, as on the console) are what the next picture
 *            shows.
 * The minimap markers (05:B7D4) are written before the first object, so the
 * slots above it belong to no object. */

typedef struct {
    uint8_t obj, kind, frame;                           /* obj 0xFF: none */
    bool    mirror;
    uint8_t step;                                       /* of the frame: machine frames / FRAME_STEP since it began */
    int16_t x, line;                                    /* where `frames` puts the middle and the anchor row */
    const Frames *own;                                  /* the poses of the technique he is doing, or NULL */
    uint8_t phase;
} Owner;
static struct { uint8_t frame; unsigned long since; } s_anim[14];
static Owner   s_build[64], s_shown[64];
static uint8_t s_bytes[64][4];                          /* a slot's OAM bytes when s_build was set */
static bool    s_open, s_first_seen, s_shown_valid;
static int     s_open_at, s_first_at;
static Owner   s_open_owner;

/* Men the console had no slots left for, the last one it began included (it stops in the
 * middle of him); the nearest are drawn last. `--sprites all` draws them under the others. */
typedef struct { uint8_t obj, row, frame; bool right; int16_t x, y; } Lost;
static struct { Lost man[12]; int n; } s_lost_build, s_lost_done, s_lost;

/* Everybody's place, the ball's too, when the game drew him or would have, had he been near: for
 * the parts of a wide picture the console does not draw. */
typedef struct { Owner o; uint8_t row, marks; bool up; int16_t z; int x, far; } Man;      /* x, far: on the pitch */
static struct { Man man[13]; unsigned seen; int view; } s_all_build, s_all;
typedef struct { int x, y, z, dx, dy, dz; unsigned long since; } Went;      /* his last place, and how far the one before was */
static Went s_went[13];

static int cursor16(void) { return (int)(int8_t)reg_peek(0x0300) * 256 + reg_peek(0x0512); }

/* Slots at byte offsets from, from-4, ... down to (not including) down_to. */
static void fill(Owner *map, int from, int down_to, Owner o)
{
    for (int c = from; c > down_to; c -= 4)
        if (c >= 0 && c < 256) {
            map[c / 4] = o;
            if (map == s_build)
                for (int b = 0; b < 4; b++) s_bytes[c / 4][b] = reg_peek((uint16_t)(0x0200 + c + b));
        }
}

static void close_open(int now)
{
    if (s_open) fill(s_build, s_open_at, now, s_open_owner);
    const Owner *o = &s_open_owner;
    if (s_open && now < 0 && o->obj < 12 && o->kind < 2 && o->frame < FRAMES && s_lost_build.n < 12)
        s_lost_build.man[s_lost_build.n++] = (Lost){ o->obj, reg_peek((uint16_t)(0x0451 + o->obj)), o->frame, o->mirror, o->x, o->line };
    s_open = false;
}

static int pos(uint16_t lo, uint16_t hi, uint8_t x) { return reg_peek((uint16_t)(lo + x)) | reg_peek((uint16_t)(hi + x)) << 8; }

static Owner owner(uint8_t x)
{
    uint8_t c0 = reg_peek((uint16_t)(0xC0 + x)), frame = c0 & 0x7F;
    if (reg_peek((uint16_t)(0xB3 + x)) < 3 && s_anim[x].frame != frame) { s_anim[x].frame = frame; s_anim[x].since = reg_frame(); }
    Owner o = { x, reg_peek((uint16_t)(0xB3 + x)), frame, (c0 & 0x80) != 0,
                (uint8_t)((reg_frame() - s_anim[x].since) / FRAME_STEP % 240),
                (int16_t)(kunz_length_x(pos(0x43, 0x51, x)) - kunz_length_camera()),
                (int16_t)(237 - (pos(0x6D, 0x7B, x) + pos(0x97, 0xA5, x) - pos(0xD7, 0xD8, 0))) };
    int phase, tick;
    const EngTechnique *q = kunz_technique_now(x, &phase, &tick);
    const Frames *f = q ? &s_technique[eng_technique_index(q)] : NULL;
    if (f && f->px && f->used[phase]) {
        o.own = f;
        o.phase = (uint8_t)phase;
        o.step = (uint8_t)(tick / 2);
    }
    if (x == 12 && o.kind == 2 && frame < 4 && (o.own = match_ball()) != NULL) {
        o.phase = 0;
        o.step = frame;
    }
    return o;
}

static void place(Owner o)
{
    uint8_t i = o.obj, marks = reg_peek((uint16_t)(0x0439 + i));
    int16_t z = (int16_t)pos(0x97, 0xA5, i);
    s_all_build.man[i] = (Man){ o, reg_peek((uint16_t)(0x0451 + i)), marks, i < 12 ? (marks & 0x80) != 0 : z != 0 && (reg_peek(0x0408) & 0x7F) >= 5,
                                z, kunz_length_x(pos(0x43, 0x51, i)), pos(0x6D, 0x7B, i) };
}

static int on_draw(uint16_t addr)
{
    (void)addr;
    int now = cursor16();
    close_open(now);
    uint8_t x = reg_peek(0x34);
    if (x < 14) {
        s_open_owner = owner(x);
        if (x < 13 && s_open_owner.kind < 3) { place(s_open_owner); s_all_build.seen |= 1u << x; }
        s_open_at = now;
        s_open = true;
    }
    if (!s_first_seen) { s_first_seen = true; s_first_at = now; }
    return 0;
}

static int on_hide(uint16_t addr)
{
    (void)addr;
    int now = cursor16();
    close_open(now);
    const Owner none = { 0xFF, 0xFF, 0xFF, false, 0, 0, 0, NULL, 0 };
    fill(s_build, now, -4, none);                               /* hidden by D191 */
    if (s_first_seen) fill(s_build, 252, s_first_at, none);     /* above the first object: markers */
    s_first_seen = false;
    s_lost_done = s_lost_build;
    s_lost_build.n = 0;
    for (uint8_t i = 0; i < 13; i++) {
        if (s_all_build.seen >> i & 1) continue;
        const Owner o = owner(i);
        const int up = (int16_t)(pos(0x6D, 0x7B, i) + pos(0x97, 0xA5, i) - pos(0xD7, 0xD8, 0));
        const bool near = abs(pos(0x43, 0x51, i) - pos(0xD5, 0xD6, 0) - 0x80) < 0xA0 && up >= 0 && up < 0x120;      /* the game draws those; not this one */
        if (!s_all_build.seen || near) s_all_build.man[i].o.kind = 0xFF; else place(o);
    }
    s_all_build.seen = 0;
    s_all_build.view = kunz_length_camera();
    return 0;
}

static int on_dma(uint16_t addr)
{
    (void)addr;
    memcpy(s_shown, s_build, sizeof s_shown);
    s_lost = s_lost_done;
    s_all = s_all_build;
    stadium_art_camera(s_all.view);
    for (int i = 0; i < 13; i++) {
        const Man *m = &s_all.man[i];
        Went *w = &s_went[i];
        if (m->x == w->x && m->far == w->y && m->z == w->z) continue;
        *w = (Went){ m->x, m->far, m->z, w->x - m->x, w->y - m->far, w->z - m->z, reg_frame() + 1 };     /* on the next picture */
        if (abs(w->dx) > 24 || abs(w->dy) > 24 || abs(w->dz) > 24) w->dx = w->dy = w->dz = 0;
    }
    if (s_open) {
        int now = cursor16();
        fill(s_shown, s_open_at, now, s_open_owner);
        /* 0E:DB47-DB89 writes a piece's bytes, then lowers $0512: the slot at
         * the cursor still holds its last owner's piece if its bytes are the
         * ones recorded then, and otherwise (part of) the open object's. */
        if (now >= 0 && now < 256) {
            bool same = true;
            for (int b = 0; b < 4; b++) same &= reg_peek((uint16_t)(0x0200 + now + b)) == s_bytes[now / 4][b];
            if (!same) s_shown[now / 4] = s_open_owner;
        }
    }
    s_shown_valid = true;
    return 0;
}

/* ---- what to draw this frame ------------------------------------------------------ */

typedef struct {
    const TeamArt *art;                        /* NULL: the side has no art */
    int8_t member[256], cell[256], slot[256];  /* head tiles -> player, cell, match slot */
} SideArt;

/* A side's art this frame, or art = NULL. Match only: the sprite banks
 * $052E-$0530 = 60 61 62 are the match set-up's (title,
 * lineup and scenes use others), and the side's team must have art. */
static void side_art(int s, SideArt *out)
{
    out->art = NULL;
    if (reg_peek(0x052E) != 0x60 || reg_peek(0x052F) != 0x61 || reg_peek(0x0530) != 0x62) return;
    const RegTeam *t = reg_by_id(reg_peek((uint16_t)(0x0508 + s)));
    if (!t || !art_of(t)->on) return;
    const TeamArt *a = art_of(t);
    memset(out->member, -1, sizeof out->member);
    if (a->has_heads)
        for (int i = 0; i < 6; i++) {
            int slot = 6 * s + i, j = reg_slot_member(t, slot);
            if (j < 0) continue;
            uint8_t m = reg_peek((uint16_t)(0x0451 + slot)) & 0x0F;
            uint8_t tiles[CELLS] = { (uint8_t)(0xBE + 2 * m), (uint8_t)(0xBF + 2 * m), (uint8_t)(0xDD + m) };
            if (!m) for (uint8_t c = 0; c < CELLS; c++) tiles[c] = c;        /* 0E:DBD3: he keeps the shared ones */
            for (int c = 0; c < CELLS; c++) {
                out->member[tiles[c]] = (int8_t)j; out->cell[tiles[c]] = (int8_t)c; out->slot[tiles[c]] = (int8_t)slot;
            }
        }
    out->art = a;
}

static bool frame_art(SideArt art[2])
{
    side_art(0, &art[0]);
    side_art(1, &art[1]);
    return art[0].art || art[1].art;
}

/* The art cell for OAM slot `i`, or NULL: a head cell by tile, or (attributed
 * to a player object of a side with art) a redrawn shared tile. *team is set
 * for every registry player's piece of a side with art (kit pattern). */
static const Cell *slot_art(const SideArt *art, int i, const uint8_t *e, const TeamArt **team)
{
    *team = NULL;
    const SideArt *sa = &art[(e[2] >> 1) & 1];
    if (sa->art && sa->art->has_heads && sa->member[e[1]] >= 0) {
        *team = sa->art;
        return &sa->art->head[sa->member[e[1]]][sa->cell[e[1]]];
    }
    if (!s_shown_valid) return NULL;
    const Owner *o = &s_shown[i];
    if (o->obj >= 12 || o->kind > 1 || !art[o->kind].art) return NULL;
    *team = art[o->kind].art;
    if (e[1] < SHARED_TILES && (*team)->tile_on[e[1]]) return &(*team)->tile[e[1]];
    return NULL;
}

/* The drawings OAM slot `i`'s player has for the frame he is in, or NULL. */
static const Frames *slot_frames(const SideArt *art, int i)
{
    const Owner *o = &s_shown[i];
    if (s_shown_valid && o->obj == 12 && o->own) return o->own;
    if (!s_shown_valid || o->obj >= 12 || o->kind > 1 || o->frame >= FRAMES || !art[o->kind].art) return NULL;
    if (o->own) return o->own;
    const RegTeam *t = reg_by_id(reg_peek((uint16_t)(0x0508 + o->kind)));
    int j = reg_slot_member(t, o->obj);
    const Frames *f = j >= 0 ? &art[o->kind].art->frames[j] : NULL;
    return f && f->px && f->used[o->frame] ? f : NULL;
}

/* Line y of a player's drawing, by the sprite rules: what is taken stays. */
static void draw_frames_line(uint32_t *out, uint8_t *own, uint8_t taken[256], const Frames *f, const Owner *o, int y, bool left8)
{
    int row = y - o->line + f->foot;
    if (row < 0 || row >= f->cell) return;
    int step = o->step % f->steps;
    int cx = f->rows ? step : o->frame % FRAMES_X, cy = f->rows ? o->phase : step * FRAMES_Y + o->frame / FRAMES_X;
    const uint32_t *src = f->px + (size_t)(cy * f->cell + row) * f->w + cx * f->cell;
    for (int c = 0; c < f->cell; c++) {
        uint32_t v = src[o->mirror ? f->cell - 1 - c : c];
        int x = o->x - f->cell / 2 + c;
        if (!v || x < (left8 ? 0 : 8) || x > 255 || taken[x]) continue;
        taken[x] = 1;
        if (own) own[y * 256 + x] = 1;
        out[y * 256 + x] = v < 7 ? cyc_render_color(16 + 8 * o->kind + (v > 3) * 4 + (v > 3 ? v - 3 : v)) : v;
    }
}

/* ---- smooth movement ---------------------------------------------------------------
 *
 * The game moves everything once a step: three frames at an even pace (pace.c). With
 * `--motion smooth` the picture goes from one step's places to the next one's over those
 * frames, the pitch under it as well, so it is at the game's places on the third. Only the
 * picture: the game does not know. People's and the ball's drawings keep their own timing. */
enum { STEP = 3, JUMP = 24, PITCH_LINES = 192, SPRITE_LINES = 193, PARTS = 6 };
typedef struct { int16_t x, y, on; } Place;
typedef struct { uint32_t pic[256 * PITCH_LINES]; int x, y; Place at[14][PARTS]; } Step;     /* x, y: the pitch's corner on the screen */
static bool s_smooth;
static Step s_step[2];
static int  s_now, s_age = STEP;                             /* the last step and its age */
static int  s_dx, s_dy, s_mx, s_my;                         /* how far the pitch and the men are from the game's places */
static unsigned long s_step_frame;

static int part(const Owner *o) { return o->kind < 3 ? o->kind : 3 + o->frame % 3; }        /* himself; his shadow, his number */

static bool far_off(int d) { return d > JUMP || d < -JUMP; }

/* How far from its place in the game an object's drawing is this frame. */
static void glide(const Owner *o, int *dx, int *dy)
{
    *dx = *dy = 0;
    if (s_age >= STEP || o->obj >= 14) return;
    const Step *a = &s_step[s_now ^ 1], *b = &s_step[s_now];
    const Place *p = &a->at[o->obj][part(o)], *q = &b->at[o->obj][part(o)];
    int x = p->on ? p->x - a->x - (q->x - b->x) : 0, y = p->on ? p->y - a->y - (q->y - b->y) : 0;
    if (far_off(x) || far_off(y)) x = y = 0;
    *dx = s_mx + x * (STEP - 1 - s_age) / STEP;
    *dy = s_my + y * (STEP - 1 - s_age) / STEP;
}

/* `out` is the pitch at the game's places; moves it to where the view is now. The game
 * scrolls a frame or two before it redraws everybody: the men's places say when a step begins. */
static void glide_view(uint32_t *out)
{
    static Place at[14][PARTS];
    static Step now;
    s_dx = s_dy = s_mx = s_my = 0;
    if (!s_smooth || !s_shown_valid || !stadium_art_screen(0, 0, &now.x, &now.y)) { s_age = STEP; return; }
    memset(at, 0, sizeof at);
    for (int i = 0; i < 64; i++) {
        const Owner *o = &s_shown[i];
        if (o->obj < 14) at[o->obj][part(o)] = (Place){ o->x, o->line, 1 };
    }
    memcpy(now.pic, out, sizeof now.pic);
    bool step = memcmp(at, s_step[s_now].at, sizeof at) != 0;
    if (step) {
        s_now ^= 1;
        s_age = 0;
        memcpy(s_step[s_now].at, at, sizeof at);
    } else if (reg_frame() != s_step_frame && s_age < STEP) s_age++;
    s_step_frame = reg_frame();
    Step *a = &s_step[s_now ^ 1], *b = &s_step[s_now];
    if (step || (b->x == now.x && b->y == now.y)) {
        b->x = now.x;
        b->y = now.y;
        memcpy(b->pic, now.pic, sizeof b->pic);
    }
    if (far_off(b->x - a->x) || far_off(b->y - a->y) || far_off(now.x - b->x) || far_off(now.y - b->y)) s_age = STEP;
    if (s_age >= STEP) return;
    s_mx = (a->x - b->x) * (STEP - 1 - s_age) / STEP;
    s_my = (a->y - b->y) * (STEP - 1 - s_age) / STEP;
    s_dx = s_mx + b->x - now.x;
    s_dy = s_my + b->y - now.y;
    if (!s_dx && !s_dy) return;
    const Step *from[3] = { &now, b, a };
    for (int r = 0; r < PITCH_LINES; r++)
        for (int c = 8; c < 256; c++)                       /* the console keeps the first eight columns */
            for (int i = 0; i < 3; i++) {
                int u = c - s_dx + from[i]->x - now.x, v = r - s_dy + from[i]->y - now.y;
                if (u < 8 || u > 255 || v < 0 || v >= PITCH_LINES) continue;        /* it did not see this place */
                out[r * 256 + c] = from[i]->pic[v * 256 + u];
                break;
            }
}

/* ---- the NES sprite pass ---------------------------------------------------------- */

/* Draw the frame's OAM over `out` (the background picture) by the console's
 * rules: per line the first 8 slots in index order whose rows cover it (with
 * `art` all of them, unless --sprites console); the
 * lowest slot with an opaque pixel owns it; it shows unless its behind bit
 * is set over an opaque background pixel; columns 0-7 only when $2001 bit 2
 * was set on that line. With `art`, registry players' pieces are drawn from
 * it. `own` (256x240 or NULL) gets 1 inside the box of every piece drawn
 * with art. Returns the number of such pieces whose first line was drawn. */
static bool hooks_on(void)
{
    return nes_mod_set_function_hook_enabled("kunz.art.draw", 1) && nes_mod_set_function_hook_enabled("kunz.art.hide", 1) &&
           nes_mod_set_function_hook_enabled("kunz.art.dma", 1);
}

bool kunz_places(void) { return hooks_on(); }           /* where everybody is when he is drawn */

bool kunz_motion(const char *how)
{
    s_smooth = !strcmp(how, "smooth");
    if (!s_smooth) return !strcmp(how, "steps");
    art_compositor_on();
    return hooks_on();
}

#ifdef KUNZ_WINDOWED
static bool s_all_sprites = true;
#else
static bool s_all_sprites;
#endif

bool kunz_sprites_all(void) { return s_all_sprites; }
bool kunz_motion_smooth(void) { return s_smooth; }

bool kunz_sprites(const char *how)
{
    s_all_sprites = !strcmp(how, "all");
    if (!s_all_sprites) return !strcmp(how, "console");
    art_compositor_on();
    return hooks_on();
}

static const uint8_t *s_rom;                            /* PRG, then CHR */
static uint8_t  prg(unsigned bank, unsigned a) { return s_rom[bank * 0x2000 + (a & 0x1FFF)]; }

static bool figure_ready(void)
{
    if (!s_rom) {
        size_t n = cyc_mod_copy_cart_payload(NULL, 0);
        uint8_t *rom = n >= 0x40000 ? malloc(n) : NULL;
        if (!rom || cyc_mod_copy_cart_payload(rom, n) != n) { free(rom); return false; }
        s_rom = rom;
    }
    if (!s_snapped) snap_all();
    return true;
}

const uint8_t *art_rom(void) { return figure_ready() ? s_rom : NULL; }

static bool match_sprites(void) { return reg_peek(0x052E) == 0x60 && reg_peek(0x052F) == 0x61 && reg_peek(0x0530) == 0x62; }

/* The console holds the heads of two teams at once for the pairings the game has (0E:D273); for
 * any other it has tile bank 0, and nobody has a face. Those pieces, the tiles from $C0 on, come
 * from the player's own team's bank, where he is one of $0A-$0F (he may be 1-6 here: 05:B0AA). */
static bool unpaired(void) { return match_sprites() && !reg_peek(0x0531) && figure_ready(); }

/* The ball is in every team's bank, but the looks of some special shots ($8E, $91, $8F and $95's
 * banana) only in the bank of the one team that has the shot; the console had them against no other. */
static uint8_t ball_bank(int frame, uint8_t bank)
{
    static const uint8_t TEAM[14] = { 0x08, 0x08, 0x0A, 0x0A, 0x0A, 0, 0, 0, 0, 0, 0x07, 0x07, 0x0C, 0x0C };
    uint8_t team = frame >= 0x16 && frame < 0x24 ? TEAM[frame - 0x16] : 0;
    return team || !bank ? prg(14, 0xD273 + (unsigned)team) : bank;
}
static bool ball_away(void)
{
    if (!s_shown_valid || !match_sprites() || !figure_ready()) return false;
    for (int i = 0; i < 64; i++)
        if (s_shown[i].obj == 12 && s_shown[i].kind == 2) return ball_bank(s_shown[i].frame, reg_peek(0x0531)) != reg_peek(0x0531);
    return false;
}

static const uint8_t *own_tile(const Owner *o, uint8_t tile)
{
    if (!s_shown_valid || tile < SHARED_TILES) return NULL;
    if (o->obj == 12) return s_rom + 0x20000 + ball_bank(o->kind == 2 ? o->frame : 0, reg_peek(0x0531)) * 0x400 + (tile & 0x3F) * 16;
    if (o->obj > 12 || o->kind > 1) return NULL;
    uint16_t at = (uint16_t)(0x0508 + o->kind);
    uint8_t m = reg_peek((uint16_t)(0x0451 + o->obj)), team = reg_team_view(at, reg_peek(at));
    if (team >= REG_ORIG_TEAMS) return NULL;
    if (m < 0x0A && tile < 0xED) tile = (uint8_t)(tile + (tile < 0xDE ? 18 : 9));        /* a head: two tiles and one */
    return s_rom + 0x20000 + prg(14, 0xD273 + (unsigned)team) * 0x400 + (tile & 0x3F) * 16;
}

static unsigned long draw_sprites(uint32_t *out, const SideArt *art, uint8_t *own)
{
    const uint8_t *oam = cyc_render_oam(), *bgop = cyc_frame_bg_opaque();
    unsigned long pieces = 0;
    const int most = art && s_all_sprites ? 64 : 8;
    const bool lone = art && unpaired(), away = art && ball_away();
    const Frames *frames[64] = { NULL };
    bool any = false;
    int top[64], left[64];
    Owner moved[64];
    if (art) for (int s = 0; s < 64; s++) any |= (frames[s] = slot_frames(art, s)) != NULL;
    for (int s = 0; s < 64; s++) {
        int dx = 0, dy = 0;
        moved[s] = s_shown[s];
        if (art && s_shown_valid && oam[4 * s] < 0xEF) glide(&s_shown[s], &dx, &dy);
        top[s] = oam[4 * s] + 1 + dy;
        left[s] = oam[4 * s + 3] + dx;
        moved[s].x = (int16_t)(moved[s].x + dx);
        moved[s].line = (int16_t)(moved[s].line + dy);
    }
    const int vx = art ? s_dx : 0, vy = art ? s_dy : 0;
    for (int y = 0; y < 240; y++) {
        uint8_t mask = cyc_render_line_mask(y);
        /* Sprites show only where enabled, and were chosen during the line
         * before: with rendering off there, line y has none. */
        if (!(mask & 0x10) || y == 0 || !(cyc_render_line_mask(y - 1) & 0x18)) continue;
        int tall = cyc_render_line_sprite16(y) ? 16 : 8;
        uint16_t table = cyc_render_line_sprite_table(y);
        int sel[64], n = 0;
        for (int s = 0; s < 64 && n < most; s++) {
            int r = y - top[s];
            if (r >= 0 && r < tall && (y < SPRITE_LINES || top[s] == oam[4 * s] + 1)) sel[n++] = s;
        }
        uint8_t taken[256] = { 0 };
        uint16_t drawn = 0;                             /* objects whose drawing is done on this line */
        int next = 0;                                   /* slots below this are past: drawings go in slot order too */
        for (int k = 0; k <= n; k++) {
            for (int to = k < n ? sel[k] : 63; any && next <= to; next++) {
                const Owner *o = &moved[next];
                if (!frames[next] || drawn >> o->obj & 1) continue;
                drawn |= (uint16_t)(1u << o->obj);
                if (y < 193) draw_frames_line(out, own, taken, frames[next], o, y, (mask & 0x04) != 0);     /* the HUD begins there */
            }
            if (k == n) break;
            const uint8_t *e = oam + 4 * sel[k];
            uint8_t tile = e[1], attr = e[2];
            int x0 = left[sel[k]], y0 = top[sel[k]], row = y - y0;
            if (attr & 0x80) row = tall - 1 - row;
            const TeamArt *team = NULL;
            const Cell *cell = art && tall == 8 ? slot_art(art, sel[k], e, &team) : NULL;
            bool pattern = team && team->pattern && !cell && (attr & 1);
            if (frames[sel[k]]) {                       /* his drawing stands in for this piece */
                for (int x = x0; own && x < x0 + 8 && x < 256; x++) own[y * 256 + x] = 1;
                pieces += y == y0;
                continue;
            }
            uint16_t pat;
            if (tall == 16) { pat = (uint16_t)(((tile & 1) ? 0x1000 : 0) + (tile & 0xFE) * 16 + (row >= 8 ? 16 : 0)); row &= 7; }
            else pat = (uint16_t)(table + tile * 16);
            const uint8_t *t = lone || (away && s_shown[sel[k]].obj == 12) ? own_tile(&s_shown[sel[k]], tile) : NULL;
            uint8_t lo = t ? t[row] : cyc_render_chr((uint16_t)(pat + row)), hi = t ? t[row + 8] : cyc_render_chr((uint16_t)(pat + row + 8));
            if ((cell || pattern) && y == y0) pieces++;
            for (int c = 0; c < 8; c++) {
                int x = x0 + c;
                if (x > 255) break;
                if (x < 0) continue;
                if ((cell || pattern) && own) own[y * 256 + x] = 1;
                if (x < 8 && !(mask & 0x04)) continue;
                if (taken[x]) continue;
                int col = (attr & 0x40) ? 7 - c : c;    /* column within the piece */
                uint32_t colour;
                if (cell) {
                    uint8_t code = cell->code[row * 8 + col];
                    if (code == CLEAR) continue;
                    colour = (code & KIT) ? cyc_render_color(16 + (attr & 3) * 4 + (code & 3))
                                          : cyc_render_color_value(code);
                } else {
                    int bit = 7 - col;
                    int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                    if (!v) continue;
                    if (pattern && v == 2 &&
                        (((team->pattern == REG_PATTERN_STRIPES ? col : row) / team->pattern_width) & 1))
                        colour = cyc_render_color_value(team->pattern_colour);
                    else colour = cyc_render_color(16 + (attr & 3) * 4 + v);
                }
                taken[x] = 1;
                if ((attr & 0x20) && y >= vy && y - vy < 240 && x >= vx && x - vx < 256 && bgop[(y - vy) * 256 + x - vx]) continue;
                out[y * 256 + x] = colour;
            }
        }
    }
    return pieces;
}

/* ---- a player outside a match (scenes.c) ------------------------------------------- */

typedef struct { uint32_t *out; int w, h, x, y, size; bool right; } Canvas;
static void dot(const Canvas *c, int dx, int dy, uint32_t colour)       /* from the soles' middle; art looks left */
{
    int x0 = c->x + (c->right ? -1 - dx : dx) * c->size, y0 = c->y + dy * c->size;
    for (int y = y0 < 0 ? 0 : y0; y < y0 + c->size && y < c->h; y++)
        for (int x = x0 < 0 ? 0 : x0; x < x0 + c->size && x < c->w; x++) c->out[y * c->w + x] = colour;
}

static uint8_t  meta(unsigned a) { return s_rom[0x10000 + (a - 0x8000)]; }      /* 8K banks 08 and 09 */
static unsigned meta16(unsigned a) { return meta(a) | (unsigned)meta(a + 1) << 8; }

typedef struct {
    const TeamArt *art;
    int member, team;                                   /* his row in the art; the original team he is drawn as */
    uint8_t head, kit[6], bank;                             /* the tiles from C0 up: 0, his own team's */
} Figure;

static void piece(const Canvas *c, const Figure *f, uint8_t tile, uint8_t attr, int dx, int dy)
{
    static const uint16_t FLAG3 = 1 << 4 | 1 << 7 | 1 << 9 | 1 << 2 | 1 << 6 | 1 << 11, FLAG7 = 1 << 2 | 1 << 6 | 1 << 11;   /* 0E:DD93 */
    const Cell *cell = NULL;
    if (tile < CELLS && f->art && f->art->has_heads) cell = &f->art->head[f->member][tile];
    else if (f->art && f->art->tile_on[tile % SHARED_TILES] && tile < SHARED_TILES) cell = &f->art->tile[tile];
    if (tile < 2 && f->head) tile = (uint8_t)(0xBE + 2 * f->head + tile);
    else if (tile == 2 && f->head) tile = (uint8_t)(0xDD + f->head);
    else if ((tile == 3 && FLAG3 >> f->team & 1) || (tile > 3 && tile < 8 && FLAG7 >> f->team & 1)) tile = (uint8_t)(tile + 0xEA);
    const uint8_t banks[4] = { 0x60, 0x61, 0x62, f->bank ? f->bank : prg(14, 0xD273 + (unsigned)f->team) };
    const uint8_t *t = s_rom + 0x20000 + banks[tile >> 6] * 0x400 + (tile & 0x3F) * 16;
    for (int i = 0; i < 64; i++) {
        int row = attr & 0x80 ? 7 - i / 8 : i / 8, col = attr & 0x40 ? 7 - i % 8 : i % 8;
        int v = (t[row] >> (7 - col) & 1) | (t[row + 8] >> (7 - col) & 1) << 1;
        uint8_t nes = 0;
        if (cell) {
            uint8_t code = cell->code[row * 8 + col];
            if (code == CLEAR) continue;
            if (code & KIT) v = code & 3; else { v = 4; nes = code; }
        }
        if (!v) continue;
        if (v < 4) nes = f->kit[3 * (attr & 1) + v - 1];
        if (f->art && f->art->pattern && !cell && v == 2 && attr & 1 &&
            (((f->art->pattern == REG_PATTERN_STRIPES ? col : row) / f->art->pattern_width) & 1)) nes = f->art->pattern_colour;
        dot(c, dx - 4 + i % 8, i / 8 - dy, cyc_render_color_value(nes));
    }
}

static void record(const Canvas *c, const Figure *f, unsigned p)
{
    uint8_t n;
    while ((n = meta(p)) != 0) {
        if (n == 0xFF) { record(c, f, meta16(p + 1)); p += 3; continue; }
        bool each = n == 0xFE;
        unsigned at = p + 1;                            /* one attribute, or a list of them */
        if (each) { n = meta(p + 1); at = meta16(p + 2); p += 2; }
        unsigned tiles = meta16(p + 2), place = meta16(p + 4);
        for (unsigned i = 0; i < n; i++)
            piece(c, f, meta(tiles + i), meta(at + (each ? i : 0)), (int8_t)meta(place + 2 * i), (int8_t)meta(place + 2 * i + 1));
        p += 6;
    }
}

static void draw_figure(const Canvas *c, const Figure *f, int frame)
{
    const Frames *own = f->art ? &f->art->frames[f->member] : NULL;
    if (own && own->px && own->used[frame]) {
        const uint32_t *px = own->px + (size_t)(frame / FRAMES_X) * own->cell * own->w + (size_t)(frame % FRAMES_X) * own->cell;
        for (int i = 0; i < own->cell * own->cell; i++) {
            uint32_t v = px[(size_t)(i / own->cell) * own->w + i % own->cell];
            if (v) dot(c, i % own->cell - own->cell / 2, i / own->cell - own->cell * 9 / 16, v < 7 ? cyc_render_color_value(f->kit[v - 1]) : v);
        }
    } else record(c, f, meta16(0x8032 + 2 * (unsigned)frame));
}

bool reg_orig_name(uint8_t team, char *out, size_t cap)
{
    if (team >= REG_ORIG_TEAMS || !figure_ready()) return false;
    uint8_t tiles[16];
    unsigned at = prg(6, 0x9E61 + 2u * team) | (unsigned)prg(6, 0x9E62 + 2u * team) << 8;       /* the lineup's panel, 06:9DB1 */
    for (unsigned i = 0; i < 16; i++) tiles[i] = prg(at + i < 0xA000 ? 6 : 7, at + i);
    return reg_kana_decode(tiles, tiles + 8, 8, out, cap) > 0;
}

/* Player `member` (from 0) of a team, a content key or an original team's id in hex, in one of
 * the game's animation frames, his soles at (x, y). */
void art_player(uint32_t *out, int w, int h, const char *team, int member, int frame, bool right, int x, int y, int size)
{
    if (!figure_ready()) return;
    const RegTeam *t = reg_by_key(team);
    Figure f = { NULL, member, t ? t->base : (int)strtol(team, NULL, 16), 0, { 0 } };
    unsigned kit = prg(14, 0xD032 + 2 * (unsigned)f.team) | (unsigned)prg(14, 0xD033 + 2 * (unsigned)f.team) << 8;
    for (unsigned i = 0; i < 6; i++) f.kit[i] = t ? t->kit[i] : prg(14, kit + i);
    f.head = (uint8_t)(f.team ? 0x0A + member % REG_LINEUP : member % 10);
    if (t) f.art = art_of(t);
    const Canvas c = { out, w, h, x, y, size, right };
    draw_figure(&c, &f, frame);
}

/* One of a side's players in the match now, `row` as $0451 has it, in the picture's own colours. */
void art_fielder(uint32_t *out, int side, int row, int frame, bool right, int x, int y)
{
    if (!figure_ready()) return;
    const RegTeam *t = reg_side_team(side);
    Figure f = { NULL, row, t ? t->base : cyc_cpu_ram()[0x0508 + side], 0, { 0 } };
    if (row & 0x80) f.member = row & 0x7F;
    else if (f.team) f.member = row >= 0x0A ? row - 0x0A : row - 1;
    if (f.member < 0 || f.member >= REG_PLAYERS || f.team >= REG_ORIG_TEAMS) return;
    f.head = (uint8_t)(f.team ? 0x0A + f.member % REG_LINEUP : f.member % 10);
    for (int i = 0; i < 6; i++) f.kit[i] = cyc_render_palette(0x11 + 8 * side + i + i / 3);
    if (t) {
        f.art = art_of(t);
        if (!(row & 0x80)) f.member = reg_row_player(cyc_cpu_ram(), side, f.member);
    }
    const Canvas c = { out, 256, SPRITE_LINES, x, y, 1, right };         /* the status bar begins there */
    draw_figure(&c, &f, frame);
}


/* A ball (kind 2), a shadow or a number (3), as the game draws it. */
static void thing(const Canvas *c, int kind, int frame)
{
    Figure f = { .bank = ball_bank(kind == 2 ? frame : 0, reg_peek(0x0531)) };      /* the pairings' balls differ in a few pixels */
    for (int i = 0; i < 6; i++) f.kit[i] = cyc_render_palette(0x11 + i + i / 3);
    record(c, &f, meta16(meta16(0x8020 + 2 * (unsigned)kind) + 2 * (unsigned)frame));
}

static int nearer(const void *a, const void *b) { return ((const Man *)b)->far - ((const Man *)a)->far; }

/* Everybody on a picture of the pitch `pan` columns further right. */
static void draw_all(uint32_t *out, int pan)
{
    Man men[13];
    if (!figure_ready()) return;
    memcpy(men, s_all.man, sizeof men);
    qsort(men, 13, sizeof men[0], nearer);
    for (Man *m = men; m < men + 13; m++) {
        Owner *o = &m->o;
        const Went *w = &s_went[o->obj % 13];
        const int age = (int)(reg_frame() - w->since), left = s_smooth && age >= 0 && age < STEP ? STEP - 1 - age : 0;
        if (o->kind > 2 || o->frame == 0x7F) continue;
        Canvas c = { out, 256, SPRITE_LINES, o->x - pan + s_mx + w->dx * left / STEP, o->line + m->z + s_my - w->dy * left / STEP, 1, false };
        if (c.x < -40 || c.x > 296) continue;
        if (m->up) thing(&c, 3, 0);
        c.y -= m->z + w->dz * left / STEP;
        if (o->kind < 2 && m->marks & 0x40) { Canvas n = c; n.y -= 0x22; thing(&n, 3, 1 + (m->marks & 1)); }
        const RegTeam *t = o->kind < 2 && !o->own && o->frame < FRAMES ? reg_side_team(o->kind) : NULL;
        const int j = t ? reg_slot_member(t, o->obj) : -1;
        if (j >= 0 && art_of(t)->frames[j].px && art_of(t)->frames[j].used[o->frame]) o->own = &art_of(t)->frames[j];
        o->x = (int16_t)c.x;
        o->line = (int16_t)c.y;
        if (o->own) for (int y = 0; y < SPRITE_LINES; y++) { uint8_t taken[256] = { 0 }; draw_frames_line(out, NULL, taken, o->own, o, y, true); }
        else if (o->kind == 2) { c.right = o->mirror; thing(&c, 2, o->frame); }
        else if (o->frame < FRAMES) art_fielder(out, o->kind, m->row, o->frame, o->mirror, c.x, c.y);
    }
}

/* ---- compositor and checks -------------------------------------------------------- */

/* Whether rendering stays on (or off) on every line of the frame. A line's
 * mask is the one it started with; when the game switches rendering during a
 * frame (scene changes), the dot it did so is not known here, so such a frame
 * is left to the native picture rather than rebuilt. */
static bool steady_frame(void)
{
    bool on = (cyc_render_line_mask(0) & 0x18) != 0;
    for (int y = 1; y < 240; y++)
        if (((cyc_render_line_mask(y) & 0x18) != 0) != on) return false;
    return true;
}

/* The status bar has four faces, two per side: rows 25-27 of the lower nametable,
 * columns 2 and 3, 6 and 7, ... (the first three lines are cut off). The middle row's first tile is 2 * id + 4, id being
 * the player's number among all the game's (05:B776). */
static void draw_faces(uint32_t *out, const SideArt art[2])
{
    const uint8_t *ram = cyc_cpu_ram();
    size_t len = 0;
    const uint8_t *ci = cyc_ppu_ciram(&len);
    for (int b = 0; b < 4 && len >= 0x800; b++) {
        int side = b >> 1, tile = ci[0x742 + 4 * b], id = ram[0x0540 + b] & 0x7F;
        if (!art[side].art || !art[side].art->faces || id == 0x7F || tile != 2 * id + 4) continue;
        int base = reg_team_view((uint16_t)(0x0508 + side), ram[0x0508 + side]);
        const RegTeam *t = reg_by_id(ram[0x0508 + side]);
        int m = base ? id - 0x0A - 6 * (base - 1) : id;
        int p = t && m >= 0 && m < REG_PLAYERS ? reg_row_player(ram, side, m) : -1;
        if (p < 0 || p >= t->squad) continue;
        for (int y = 186; y < 240; y++) {
            int row = cyc_render_line_scroll_y(y) - 443;
            if (row < 0 || row >= FACE_H) continue;
            for (int x = 0; x < FACE_W; x++) {
                uint32_t v = art[side].art->faces[(p * FACE_H + row) * FACE_W + x];
                if (v >> 31) out[y * 256 + 16 + 32 * b + x] = v | 0xFF000000u;
            }
        }
    }
}

/* With a wide view the console's first lines, which may still be those of the other edge, are
 * drawn from the ground as the parts beside them are. */
static bool s_wide;
static void top(uint32_t *out)
{
    static uint32_t ground[256 * 240];
    for (int y = 0; y < 8 && stadium_art_line(y); y++)
        if (y || stadium_art_ground(ground)) memcpy(out + y * 256, ground + y * 256, 256 * 4);
}

/* The console has no sprite that begins above the picture: men lose what hangs over its edge. */
static void edges(uint32_t *out)
{
    static uint32_t all[256 * 240];
    memcpy(all, out, sizeof all);
    draw_all(all, 0);
    for (int y = 0; y < SPRITE_LINES; y++)
        if (y < 8 || y >= SPRITE_LINES - 8) memcpy(out + y * 256 + 8, all + y * 256 + 8, 248 * 4);
}

static int picture(uint32_t *out)
{
    static SideArt art[2];
    if (!steady_frame()) return 0;
    if (!frame_art(art) && !unpaired() && !s_all_sprites && !s_smooth && !match_ball() && !ball_away() && !stadium_art_active() && !storms_active() && !kunz_crowd_active()) return 0;
    if (!s_snapped) snap_all();
    if (!cyc_render_background(out)) return 0;
    if (s_wide) top(out);
    stadium_art_draw(out);
    zones_draw(out);
    glide_view(out);
    draw_faces(out, art);
    stadium_art_shift(s_dx, s_dy);
    kunz_crowd_draw(out);
    if (s_all_sprites && match_sprites())
        for (int i = 0; i < s_lost.n; i++) {
            const Lost *m = &s_lost.man[i];
            art_fielder(out, m->obj >= 6, m->row, m->frame, m->right, m->x + s_mx, m->y + s_my);
        }
    if (s_all_sprites && match_sprites() && stadium_art_screen(0, 0, NULL, NULL)) edges(out);
    draw_sprites(out, art, NULL);
    storms_draw(out);
    stadium_art_shift(0, 0);
    return 1;
}

/* The pitch on both sides of the console's picture: its ground and everybody on it, from the
 * places the game has them at. The view stops at the pitch's ends; the status bar stays in the
 * middle. The console's outer columns may hold tiles of the other edge: they are drawn anew. */
static bool s_drawn;          /* the middle too: for tests/view_check.py */
enum { EDGE = 16, STRIP = 256 - 2 * EDGE };
static int wide(uint32_t *out, int width, int x0, const uint32_t *native)
{
    static uint32_t mid[256 * 240], strip[256 * 240];
    int cam;
    if (!match_sprites() || !stadium_art_screen(0, 0, &cam, NULL)) return 0;
    const int pitch = ENG_PITCH + kunz_length_more();
    const bool all = s_drawn || kunz_length_more();                     /* the console's picture is of the game's pitch */
    s_wide = true;
    int ok = picture(mid);
    s_wide = false;
    if (!ok) memcpy(mid, native, sizeof mid);
    int left = -cam - x0;
    left = left < 0 ? 0 : left > pitch - width ? pitch - width : left;
    int at = -cam - left;                                               /* where the console's picture stands in this one */
    for (int y = 0; y < 240; y++)
        if (stadium_art_line(y)) memcpy(out + y * width + at + EDGE, mid + y * 256 + EDGE, STRIP * 4);
        else if (y < 230) memcpy(out + y * width + x0 + 8, mid + y * 256 + 8, 248 * 4);       /* the rest of it is backdrop */
    for (int x = at + EDGE - (at + EDGE + STRIP - 1) / STRIP * STRIP; x < width; x += STRIP) {
        if (x == at + EDGE && !all) continue;                       /* columns x to x + STRIP - 1 */
        int pan = x - at - EDGE;
        stadium_art_shift(s_dx, s_dy);
        stadium_art_pan(pan);
        if (!stadium_art_ground(strip)) { stadium_art_pan(0); stadium_art_shift(0, 0); return 0; }
        stadium_art_draw(strip);
        zones_draw(strip);
        kunz_crowd_draw(strip);
        draw_all(strip, pan);
        storms_draw(strip);
        stadium_art_pan(0);
        stadium_art_shift(0, 0);
        for (int y = 0; y < 240; y++)
            for (int i = 0; i < STRIP && stadium_art_line(y); i++)
                if (x + i >= 0 && x + i < width) out[y * width + x + i] = strip[y * 256 + EDGE + i];
    }
    return 1;
}

bool kunz_view(const char *how)
{
    static const struct { const char *name; int mode; } VIEWS[] = {
        { "narrow", NES_VIDEO_STOCK }, { "wide", NES_VIDEO_16_9 }, { "21:9", NES_VIDEO_21_9 }, { "32:9", NES_VIDEO_32_9 },
        { "fit", NES_VIDEO_FIT }, { "drawn", NES_VIDEO_16_9 } };
    for (unsigned i = 0; i < sizeof VIEWS / sizeof VIEWS[0]; i++) {
        if (strcmp(how, VIEWS[i].name)) continue;
        s_drawn = !strcmp(how, "drawn");
        cyc_video_set_mode(VIEWS[i].mode);
        if (!VIEWS[i].mode) return true;
        art_compositor_on();
        return hooks_on();
    }
    return false;
}

static int compose(uint32_t *out, int width, int height, int native_x0, const uint32_t *native, void *user)
{
    (void)height; (void)user;
    return (width > 256 || kunz_length_more()) && wide(out, width, native_x0, native) ? 1 : width == 256 ? picture(out) : 0;
}

void team_art_frame_end(void)
{
    if (!s_check) return;
    s_stat.frames++;
    if (!cyc_render_background(s_bg)) return;
    if (!steady_frame()) { s_stat.declined++; return; }
    if (!s_snapped) snap_all();
    const uint32_t *native = cyc_frame_argb();
    memcpy(s_canvas, s_bg, sizeof s_canvas);
    draw_sprites(s_canvas, NULL, NULL);
    s_stat.rebuilt++;
    unsigned long d = 0;
    for (int i = 0; i < 256 * 240; i++) d += s_canvas[i] != native[i];
    if (d) {
        if (!s_stat.differ) {
            fprintf(stderr, "art: frame %lu: rebuild differs from the picture in %lu pixels\n", reg_frame(), d);
            for (int i = 0, n = 0; i < 256 * 240 && n < 20; i++)
                if (s_canvas[i] != native[i]) {
                    int y = i / 256;
                    fprintf(stderr, "  (%d,%d) rebuilt %08X picture %08X bg %08X mask %02X prev %02X\n", i % 256, y,
                            s_canvas[i], native[i], s_bg[i], cyc_render_line_mask(y), y ? cyc_render_line_mask(y - 1) : 0);
                    n++;
                }
        }
        s_stat.differ++; s_stat.differ_px += d;
    }
    static SideArt art[2];
    if (!frame_art(art)) return;
    static uint8_t own[256 * 240];
    memset(own, 0, sizeof own);
    memcpy(s_canvas, s_bg, sizeof s_canvas);
    s_stat.pieces += draw_sprites(s_canvas, art, own);
    s_stat.art_frames++;
    for (int i = 0; i < 256 * 240; i++)
        if (s_canvas[i] != native[i]) { if (own[i]) s_stat.changed_px++; else s_stat.outside_px++; }
    const uint8_t *oam = cyc_render_oam();
    for (int i = 0; i < 64; i++) {
        if (oam[4 * i] >= 0xEF) continue;
        int side = (oam[4 * i + 2] >> 1) & 1;
        const SideArt *sa = &art[side];
        if (!sa->art || !sa->art->has_heads || sa->member[oam[4 * i + 1]] < 0) continue;
        const Owner *o = &s_shown[i];
        if (s_shown_valid && o->obj == (uint8_t)sa->slot[oam[4 * i + 1]] && o->kind == side) s_stat.attributed++;
        else {
            if (s_stat.misattributed < 12)
                fprintf(stderr, "art: frame %lu: slot %d head of player %d attributed to object %02X kind %02X\n",
                        reg_frame(), i, sa->slot[oam[4 * i + 1]], o->obj, o->kind);
            s_stat.misattributed++;
        }
    }
}

static void report(void)
{
    printf("art: %lu frames, %lu left native (rendering switched mid-frame), %lu rebuilt, "
           "%lu differ from the machine's picture (%lu pixels); "
           "%lu frames with art, %lu art pieces, %lu pixels changed inside art pieces, %lu outside; "
           "attribution: %lu head slots agree, %lu do not\n",
           s_stat.frames, s_stat.declined, s_stat.rebuilt, s_stat.differ, s_stat.differ_px,
           s_stat.art_frames, s_stat.pieces, s_stat.changed_px, s_stat.outside_px,
           s_stat.attributed, s_stat.misattributed);
}

void art_compositor_on(void)
{
    cyc_render_capture_background(true);
    cyc_render_set_stock_compositing(true);
    cyc_render_set_compositor(compose, NULL);
}

bool team_art_enable(void)
{
    s_check = getenv("KUNZ_ART_CHECK") != NULL;
    art_compositor_on();
    static bool reported;
    if (s_check && !reported) { atexit(report); reported = true; }
    memset(s_build, 0xFF, sizeof s_build);
    return hooks_on();
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_team_art(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_team_art_constructor)(void) = register_team_art;
#pragma comment(linker, "/include:register_team_art_constructor")
static void __cdecl register_team_art(void)
#else
static void register_team_art(void) __attribute__((constructor));
static void register_team_art(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.art.draw", 0xDA05, on_draw) ||
        !nes_mod_register_function_entry_plugin("kunz.art.hide", 0xD191, on_hide) ||
        !nes_mod_register_function_entry_plugin("kunz.art.dma", 0xFECE, on_dma))
        fprintf(stderr, "kunz: team_art registration failed\n");
}
