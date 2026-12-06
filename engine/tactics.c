/* tactics.c - ports of 0C:8737 (zone flag) and 0C:96D9 (formation target),
 * and content tactics (tactics.h). */
#include "tactics.h"
#include "files.h"
#include "ai_decide.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(_MSC_VER)
#define strtok_s strtok_r
#endif

/* ---- 6502 helpers ----------------------------------------------------------- */

static uint8_t W(const EngTacticWindow *w, unsigned addr)
{
    unsigned i = addr - ENG_TACTIC_BASE;
    return i < ENG_TACTIC_WINDOW ? w->b[i] : 0;
}
static uint8_t lda(EngRegs *r, uint8_t v) { eng_nz(r, v); return v; }
static uint8_t asl(EngRegs *r, uint8_t a) { eng_set(r, ENG_C, (a & 0x80) != 0); a = (uint8_t)(a << 1); eng_nz(r, a); return a; }
static uint8_t and_(EngRegs *r, uint8_t a, uint8_t m) { return lda(r, (uint8_t)(a & m)); }
static uint8_t ora(EngRegs *r, uint8_t a, uint8_t m) { return lda(r, (uint8_t)(a | m)); }
static bool    carry(const EngRegs *r) { return (r->p & ENG_C) != 0; }

void eng_tactic_window_original(const EngContent *c, EngTacticWindow *w)
{
    memcpy(w->b, c->tactic_window, sizeof w->b);
}

/* ---- 0C:8737 ---------------------------------------------------------------- */

void eng_zone_flag(const EngTacticWindow *w, const EngBus *b, EngRegs *r, EngTacticClass k, void *user)
{
    uint8_t y = lda(r, eng_rd(b, 0x19));                               /* LDY $19 */
    uint8_t a = lda(r, eng_rd(b, (uint16_t)(0x0508 + y)));            /* LDA $0508,Y */
    y = lda(r, a);                                                     /* TAY */
    a = lda(r, W(w, 0x989Cu + y));                                    /* LDA $989C,Y */
    if (k) a = lda(r, k(user, eng_rd(b, 0x19), a));                   /* site 0C:8740 */
    a = asl(r, a); a = asl(r, a);
    y = lda(r, a);                                                     /* TAY */
    a = lda(r, 0x00);
    eng_wr(b, 0x1A, a);                                                /* STA $1A */
    a = lda(r, eng_rd(b, 0x19));                                       /* LDA $19; BEQ */
    if (a != 0) {
        y = lda(r, (uint8_t)(y + 1)); y = lda(r, (uint8_t)(y + 1));    /* INY INY */
        a = lda(r, eng_rd(b, 0x4F));
        eng_set(r, ENG_C, true);
        a = eng_sbc(r, a, W(w, 0x98C9u + y));
        a = lda(r, eng_rd(b, 0x5D));
        a = eng_sbc(r, a, W(w, 0x98CAu + y));
    } else {
        a = lda(r, W(w, 0x98C9u + y));
        eng_set(r, ENG_C, true);
        a = eng_sbc(r, a, eng_rd(b, 0x4F));
        a = lda(r, W(w, 0x98CAu + y));
        a = eng_sbc(r, a, eng_rd(b, 0x5D));
    }
    if (carry(r)) {                                                    /* BCC; INC $1A */
        uint8_t v = (uint8_t)(eng_rd(b, 0x1A) + 1);
        eng_wr(b, 0x1A, v);
        eng_nz(r, v);
    }
    r->a = a;
    r->y = y;
}

/* ---- 0C:96D9 ---------------------------------------------------------------- */

/* 0C:9797 / 0C:97C5: add the game's jitter to the 16-bit (lo, hi),X. */
static uint8_t jitter(const EngBus *b, EngRegs *r, uint8_t x, uint16_t lo, uint16_t hi)
{
    uint8_t a = eng_rng(b, r);                                         /* JSR $FEA9 */
    a = and_(r, a, 0x9F);
    if (a & 0x80) {                                                    /* BMI */
        a = and_(r, a, 0x1F);
        eng_wr(b, 0x19, a);
        a = lda(r, eng_rd(b, (uint16_t)(lo + x)));
        eng_set(r, ENG_C, true);
        a = eng_sbc(r, a, eng_rd(b, 0x19));
        eng_wr(b, (uint16_t)(lo + x), a);
        a = lda(r, eng_rd(b, (uint16_t)(hi + x)));
        a = eng_sbc(r, a, 0x00);
        eng_wr(b, (uint16_t)(hi + x), a);
    } else {
        eng_set(r, ENG_C, false);
        a = eng_adc(r, a, eng_rd(b, (uint16_t)(lo + x)));
        eng_wr(b, (uint16_t)(lo + x), a);
        a = lda(r, eng_rd(b, (uint16_t)(hi + x)));
        a = eng_adc(r, a, 0x00);
        eng_wr(b, (uint16_t)(hi + x), a);
    }
    return a;
}

void eng_formation_target(const EngTacticWindow *w, const EngBus *b, EngRegs *r, EngTacticClass k, void *user)
{
    uint8_t x = lda(r, eng_rd(b, 0x0034));                             /* LDX $0034 */
    r->x = x;
    uint8_t a = lda(r, x);                                             /* TXA */
    eng_cmp(r, a, 0x06);
    if (carry(r)) a = eng_sbc(r, a, 0x06);
    eng_wr(b, 0x19, a);
    a = asl(r, a); a = asl(r, a);
    a = eng_adc(r, a, eng_rd(b, 0x19));
    a = eng_adc(r, a, eng_rd(b, (uint16_t)(0x0141 + x)));
    a = asl(r, a); a = asl(r, a);
    uint8_t y = lda(r, a);                                             /* TAY */
    eng_wr(b, (uint16_t)(0x04A5 + x), lda(r, W(w, 0x97F4u + y)));
    eng_wr(b, (uint16_t)(0x04B1 + x), lda(r, W(w, 0x97F5u + y)));
    eng_wr(b, (uint16_t)(0x04BD + x), lda(r, W(w, 0x97F6u + y)));
    eng_wr(b, (uint16_t)(0x04C9 + x), lda(r, W(w, 0x97F7u + y)));
    a = lda(r, eng_rd(b, (uint16_t)(0x04B1 + x)));
    if (a & 0x80) {                                                    /* BPL $9737 */
        a = lda(r, eng_rd(b, (uint16_t)(0x04BD + x)));
        a = asl(r, a); a = asl(r, a); a = asl(r, a); a = asl(r, a);
        eng_wr(b, 0x19, a);
        a = eng_rng(b, r);
        a = and_(r, a, 0x03);
        a = asl(r, a); a = asl(r, a);
        a = ora(r, a, eng_rd(b, 0x19));
        y = lda(r, a);
        eng_wr(b, (uint16_t)(0x04A5 + x), lda(r, W(w, 0x986Cu + y)));
        eng_wr(b, (uint16_t)(0x04B1 + x), lda(r, W(w, 0x986Du + y)));
        eng_wr(b, (uint16_t)(0x04BD + x), lda(r, W(w, 0x986Eu + y)));
        eng_wr(b, (uint16_t)(0x04C9 + x), lda(r, W(w, 0x986Fu + y)));
    }
    a = lda(r, eng_rd(b, (uint16_t)(0x011D + x)));
    a = and_(r, a, 0x7F);
    eng_cmp(r, a, 0x12);
    if (a == 0x12) {                                                   /* BNE $9775 */
        x = lda(r, eng_rd(b, 0x0034));                                 /* JSR $8E31 */
        r->x = x;
        y = lda(r, 0x00);
        eng_cmp(r, x, 0x06);
        if (carry(r)) y = lda(r, 0x01);
        uint8_t side = y;
        a = lda(r, eng_rd(b, (uint16_t)(0x0508 + y)));
        y = lda(r, a);
        a = lda(r, W(w, 0x989Cu + y));
        if (k) a = lda(r, k(user, side, a));                           /* site 0C:974A */
        if (a != 0) {                                                  /* BEQ $9775 */
            eng_set(r, ENG_C, true);
            a = eng_sbc(r, a, 0x01);
            a = asl(r, a); a = asl(r, a); a = asl(r, a); a = asl(r, a);
            eng_wr(b, 0x19, a);
            a = lda(r, eng_rd(b, 0x0034));
            eng_cmp(r, a, 0x06);
            if (carry(r)) a = eng_sbc(r, a, 0x06);
            a = asl(r, a);
            a = eng_adc(r, a, eng_rd(b, 0x19));
            y = lda(r, a);
            a = lda(r, eng_rd(b, (uint16_t)(0x04A5 + x)));
            eng_set(r, ENG_C, false);
            a = eng_adc(r, a, W(w, 0x98A9u + y));
            eng_wr(b, (uint16_t)(0x04A5 + x), a);
            a = lda(r, eng_rd(b, (uint16_t)(0x04B1 + x)));
            a = eng_adc(r, a, W(w, 0x98AAu + y));
            eng_wr(b, (uint16_t)(0x04B1 + x), a);
        }
    }
    eng_cmp(r, x, 0x06);                                               /* CPX #$06; BCC $9797 */
    if (carry(r)) {                                                    /* side 2: x = $400 - x */
        a = lda(r, 0x00);
        eng_set(r, ENG_C, true);
        a = eng_sbc(r, a, eng_rd(b, (uint16_t)(0x04A5 + x)));
        eng_wr(b, 0x29, a);
        a = lda(r, 0x02);
        a = eng_sbc(r, a, eng_rd(b, (uint16_t)(0x04B1 + x)));
        eng_wr(b, 0x2A, a);
        a = lda(r, 0x00);
        eng_set(r, ENG_C, false);
        a = eng_adc(r, a, eng_rd(b, 0x29));
        eng_wr(b, (uint16_t)(0x04A5 + x), a);
        a = lda(r, 0x02);
        a = eng_adc(r, a, eng_rd(b, 0x2A));
        eng_wr(b, (uint16_t)(0x04B1 + x), a);
    }
    jitter(b, r, x, 0x04A5, 0x04B1);
    a = jitter(b, r, x, 0x04BD, 0x04C9);
    r->a = a;
    r->y = y;
}

/* ---- roles ------------------------------------------------------------------- */

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

bool eng_role_target(const EngTactic *t, const uint8_t *ram, int slot, int *x, int *y)
{
    const EngRole *r = &t->role[slot % 6];
    int row = ram[0x0141 + slot];
    if (r->kind == ENG_ROLE_NONE || row < r->first_row || row > r->last_row) return false;
    int o = r->kind == ENG_ROLE_BALL ? 12 : (slot < 6 ? 6 : 0) + r->opponent;       /* object: ball, or a player */
    int ox = ram[0x43 + o] | ram[0x51 + o] << 8, oy = ram[0x6D + o] | ram[0x7B + o] << 8;
    *x = clamp(slot < 6 ? ox + r->dx : ox - r->dx, 0x90, 0x370);
    *y = clamp(oy + r->dy, 0x90, 0x128);
    return true;
}

/* "mark N GAP [rows A-B]" / "ball DX DY [rows A-B]"; decimal. */
static bool parse_role(const char *v, EngRole *r)
{
    unsigned n, a = 0, c = ENG_ZONE_ROWS - 1;
    int gap, dx, dy, used = 0;
    char e;
    memset(r, 0, sizeof *r);
    if (sscanf(v, "mark %u %d%n", &n, &gap, &used) == 2 && n >= 1 && n <= 6 && gap >= 0 && gap <= 255) {
        r->kind = ENG_ROLE_MARK; r->opponent = (uint8_t)(n - 1); r->dx = (int16_t)-gap;
    } else if (sscanf(v, "ball %d %d%n", &dx, &dy, &used) == 2 && abs(dx) <= 512 && abs(dy) <= 255) {
        r->kind = ENG_ROLE_BALL; r->dx = (int16_t)dx; r->dy = (int16_t)dy;
    } else return false;
    v += used;
    while (isspace((unsigned char)*v)) v++;
    if (*v && (sscanf(v, "rows %u-%u%c", &a, &c, &e) != 2 || a > c || c >= ENG_ZONE_ROWS)) return false;
    r->first_row = (uint8_t)a; r->last_row = (uint8_t)c;
    return true;
}

/* ---- content tactics -------------------------------------------------------- */

#define MAX_TACTICS 64
static EngTactic s_tac[MAX_TACTICS];
static int       s_count;

int eng_tactics_count(void) { return s_count; }
const EngTactic *eng_tactic(int i) { return i >= 0 && i < s_count ? &s_tac[i] : NULL; }
const EngTactic *eng_tactic_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_tac[i].key, key)) return &s_tac[i];
    return NULL;
}

static bool in_range(const int *v, int n, int lo, int hi)
{
    for (int i = 0; i < n; i++) if (v[i] < lo || v[i] > hi) return false;
    return true;
}

/* One target: x (0-7FFF) and y (0-FFFF), hex. */
static bool parse_xy(const char *t, const char *u, uint8_t out[4])
{
    unsigned x, y;
    char e;
    if (!t || !u || sscanf(t, "%x%c", &x, &e) != 1 || sscanf(u, "%x%c", &y, &e) != 1 || x > 0x7FFF || y > 0xFFFF)
        return false;
    out[0] = (uint8_t)x; out[1] = (uint8_t)(x >> 8); out[2] = (uint8_t)y; out[3] = (uint8_t)(y >> 8);
    return true;
}

/* Four targets of a pool group. */
static bool parse_pool(char *v, uint8_t out[16])
{
    char *save = NULL;
    for (int i = 0; i < 4; i++) {
        char *t = strtok_s(i ? NULL : v, " \t", &save);
        char *u = strtok_s(NULL, " \t", &save);
        if (!parse_xy(t, u, &out[4 * i])) return false;
    }
    return strtok_s(NULL, " \t", &save) == NULL;
}

/* "x y" pairs (hex) or "pool N", five of them: one slot's targets by row. */
static bool parse_slot(char *v, uint8_t out[ENG_ZONE_ROWS][4])
{
    char *save = NULL;
    for (int row = 0; row < ENG_ZONE_ROWS; row++) {
        char *t = strtok_s(row ? NULL : v, " \t", &save);
        if (!t) return false;
        if (!strcmp(t, "pool")) {
            char *n = strtok_s(NULL, " \t", &save);
            unsigned g;
            if (!n || sscanf(n, "%u", &g) != 1 || g > 2) return false;
            out[row][0] = 0xFF; out[row][1] = 0xFF; out[row][2] = (uint8_t)g; out[row][3] = 0;
            continue;
        }
        if (!parse_xy(t, strtok_s(NULL, " \t", &save), out[row])) return false;
    }
    return strtok_s(NULL, " \t", &save) == NULL;
}

static bool load_file(const char *path, EngTactic *t)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    memset(t, 0, sizeof *t);
    bool ok = true, slot_seen[ENG_SLOTS] = { false };
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *eq = strchr(line, '=');
        if (!eq) { if (*eng_trim(line)) ok = false; continue; }
        *eq = 0;
        char *k = eng_trim(line), *v = eng_trim(eq + 1);
        unsigned a, c, n;
        int s[ENG_SLOTS];
        if (!strcmp(k, "key")) snprintf(t->key, sizeof t->key, "%s", v);
        else if (!strcmp(k, "title")) snprintf(t->title, sizeof t->title, "%s", v);
        else if (!strncmp(k, "role", 4) && sscanf(k + 4, "%u", &n) == 1 && n >= 1 && n <= ENG_SLOTS && parse_role(v, &t->role[n - 1])) t->has_roles = true;
        else if (!strcmp(k, "base") && sscanf(v, "%u", &a) == 1 && a < ENG_TACTICS) t->base = (uint8_t)a;
        else if (!strcmp(k, "zone") && sscanf(v, "%x %x", &a, &c) == 2 && a <= 0xFFFF && c <= 0xFFFF) {
            t->zone[0] = (uint16_t)a; t->zone[1] = (uint16_t)c; t->has_zone = true;
        } else if (!strncmp(k, "slot", 4) && sscanf(k + 4, "%u", &n) == 1 && n >= 1 && n <= ENG_SLOTS
                   && parse_slot(v, t->formation[n - 1])) {
            slot_seen[n - 1] = true;
        } else if (!strcmp(k, "kickoff") && sscanf(v, "%i %i %i %i %i %i", &s[0], &s[1], &s[2], &s[3], &s[4], &s[5]) == 6
                   && in_range(s, ENG_SLOTS, -0x8000, 0x7FFF)) {
            for (int i = 0; i < ENG_SLOTS; i++) t->kickoff[i] = (int16_t)s[i];
            t->has_kickoff = true;
        } else if (!strncmp(k, "pool", 4) && sscanf(k + 4, "%u", &n) == 1 && n <= 2 && parse_pool(v, &t->pool[16 * n])) {
            t->has_pool[n] = true;
        } else {
            fprintf(stderr, "tactics: %s: bad line '%s = %s'\n", path, k, v);
            ok = false;
        }
    }
    fclose(f);
    int slots = 0;
    for (int i = 0; i < ENG_SLOTS; i++) slots += slot_seen[i];
    if (slots && slots != ENG_SLOTS) { fprintf(stderr, "tactics: %s: give all six slots or none\n", path); ok = false; }
    t->has_formation = slots == ENG_SLOTS;
    if (!t->key[0]) { fprintf(stderr, "tactics: %s: no key\n", path); ok = false; }
    return ok;
}

static void add(const char *path)
{
    if (s_count >= MAX_TACTICS) { fprintf(stderr, "tactics: more than %d; %s skipped\n", MAX_TACTICS, path); return; }
    if (load_file(path, &s_tac[s_count])) s_count++;
    else fprintf(stderr, "tactics: %s not loaded\n", path);
}

int eng_tactics_load_dir(const char *dir)
{
    eng_each_file(dir, ".tactic", add);
    return s_count;
}

void eng_tactics_bind(const EngContent *c)
{
    for (int i = 0; i < s_count; i++) {
        EngTactic *t = &s_tac[i];
        EngTacticWindow *w = &t->window;
        eng_tactic_window_original(c, w);
        uint8_t base = t->base;
        /* The class every team has in this window: the base class, or class 1
         * when the file gives kickoff offsets to a base of class 0 (class 0
         * has none; the window's class-1 entries then carry the file's). */
        uint8_t k = base ? base : (t->has_kickoff ? 1 : 0);
        for (int team = 0; team < 0x100 && 0x989C - ENG_TACTIC_BASE + team < 0x98A9 - ENG_TACTIC_BASE; team++)
            w->b[0x989C - ENG_TACTIC_BASE + team] = k;
        uint16_t zone[2] = { c->zone_threshold[base][0], c->zone_threshold[base][1] };
        if (t->has_zone) { zone[0] = t->zone[0]; zone[1] = t->zone[1]; }
        for (int s = 0; s < 2; s++) {
            w->b[0x98C9 - ENG_TACTIC_BASE + 4 * k + 2 * s] = (uint8_t)zone[s];
            w->b[0x98CA - ENG_TACTIC_BASE + 4 * k + 2 * s] = (uint8_t)(zone[s] >> 8);
        }
        if (k) {
            for (int s = 0; s < ENG_SLOTS; s++) {
                int16_t v = t->has_kickoff ? t->kickoff[s] : base ? c->kickoff[base - 1][s] : 0;
                w->b[0x98A9 - ENG_TACTIC_BASE + 16 * (k - 1) + 2 * s] = (uint8_t)v;
                w->b[0x98AA - ENG_TACTIC_BASE + 16 * (k - 1) + 2 * s] = (uint8_t)((uint16_t)v >> 8);
            }
        }
        if (t->has_formation)
            memcpy(&w->b[0], t->formation, sizeof t->formation);
        for (int g = 0; g < 3; g++)
            if (t->has_pool[g]) memcpy(&w->b[0x986C - ENG_TACTIC_BASE + 16 * g], &t->pool[16 * g], 16);
    }
}
