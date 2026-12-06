/* ground.c - ports of the ground-dependent routines and content stadiums
 * (ground.h). Each port follows its 6502 routine instruction by instruction. */
#include "ground.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- 6502 helpers ---------------------------------------------------------- */

static uint8_t lda(EngRegs *r, uint8_t v) { eng_nz(r, v); return v; }
static uint8_t asl(EngRegs *r, uint8_t a) { eng_set(r, ENG_C, (a & 0x80) != 0); a = (uint8_t)(a << 1); eng_nz(r, a); return a; }
static bool    carry(const EngRegs *r) { return (r->p & ENG_C) != 0; }
static void    sec(EngRegs *r) { eng_set(r, ENG_C, true); }
static void    clc(EngRegs *r) { eng_set(r, ENG_C, false); }
static uint8_t rd(const EngBus *b, unsigned a) { return eng_rd(b, (uint16_t)a); }
static void    wr(const EngBus *b, unsigned a, uint8_t v) { eng_wr(b, (uint16_t)a, v); }

/* BIT m: N, V from m, Z from A & m. */
static void bit(EngRegs *r, uint8_t m)
{
    eng_set(r, ENG_N, (m & 0x80) != 0);
    eng_set(r, ENG_V, (m & 0x40) != 0);
    eng_set(r, ENG_Z, (r->a & m) == 0);
}

/* 0D:BA63: ($29, $2A) = -($29, $2A). */
static void negate_29(const EngBus *b, EngRegs *r)
{
    uint8_t a = lda(r, rd(b, 0x29));
    a = lda(r, (uint8_t)(a ^ 0xFF));
    clc(r);
    a = eng_adc(r, a, 0x01);
    wr(b, 0x29, a);
    a = lda(r, rd(b, 0x2A));
    a = lda(r, (uint8_t)(a ^ 0xFF));
    a = eng_adc(r, a, 0x00);
    wr(b, 0x2A, a);
    r->a = a;
}

/* ---- the ROM's window -------------------------------------------------------- */

bool eng_ground_window_original(EngRomByte rom, void *user, EngGroundWindow *w)
{
    memset(w, 0, sizeof *w);
    for (unsigned g = 0; g < ENG_GROUNDS; g++) {
        w->player_decay[g] = rom(user, 0xC, (uint16_t)(0x9E2C + g));
        w->ball_decay[g] = rom(user, 0xD, (uint16_t)(0xA6A1 + g));
    }
    for (unsigned i = 0; i < sizeof w->friction; i++) w->friction[i] = rom(user, 0xD, (uint16_t)(0xA796 + i));
    for (unsigned i = 0; i < sizeof w->bounce; i++) w->bounce[i] = rom(user, 0xD, (uint16_t)(0xA7F3 + i));
    w->slide_ground = rom(user, 0xC, 0x9DEF);           /* CMP #imm operands */
    w->slide_speed = rom(user, 0xC, 0x9E00);
    w->stones_ground = rom(user, 0x5, 0xB3BE);
    if (rom(user, 0xD, 0xA2FE) != w->slide_ground) return false;
    memset(w->stones, 0xFF, sizeof w->stones);
    for (unsigned i = 0; i < ENG_STONES_MAX; i++) {
        uint8_t first = rom(user, 0x5, (uint16_t)(0xB4A8 + 4 * i));
        if (first == 0xFF) return true;
        for (unsigned k = 0; k < 4; k++) w->stones[4 * i + k] = rom(user, 0x5, (uint16_t)(0xB4A8 + 4 * i + k));
    }
    return false;                                       /* no terminator: not the expected ROM */
}

/* ---- 0C:9DE1 slide entry ------------------------------------------------------ */

bool eng_ground_slide(const EngGroundWindow *w, const EngBus *b, EngRegs *r)
{
    uint8_t x = r->x;
    uint8_t a = lda(r, rd(b, 0x0445 + x));
    a = lda(r, (uint8_t)(a | 0x20));
    a = lda(r, (uint8_t)(a & 0x3B));
    wr(b, 0x0445 + x, a);
    a = lda(r, rd(b, 0x0507));
    eng_cmp(r, a, w->slide_ground);
    if (a == w->slide_ground) {
        a = lda(r, rd(b, 0x03FC + x));
        a = lda(r, (uint8_t)(a & 0x7F));
        eng_cmp(r, a, 0x0C);
        bool go = a == 0x0C;
        if (!go) { eng_cmp(r, a, 0x09); go = a == 0x09; }
        if (go) {
            a = lda(r, w->slide_speed);
            wr(b, 0x0362 + x, a);
        }
    }
    r->a = a;
    return true;
}

/* ---- 0C:9E05 player slide decay ------------------------------------------------- */

bool eng_ground_player_decay(const EngGroundWindow *w, const EngBus *b, EngRegs *r)
{
    uint8_t x = r->x, y0 = r->y;
    uint8_t g = rd(b, 0x0507);
    if (g >= ENG_GROUNDS) return false;
    uint8_t a = lda(r, rd(b, 0x0445 + x));                  /* TYA; PHA; LDA $0445,X */
    a = lda(r, (uint8_t)(a & 0x20));
    if (a != 0) {
        lda(r, g);                                          /* LDY $0507 */
        a = lda(r, rd(b, 0x0362 + x));
        sec(r);
        a = eng_sbc(r, a, w->player_decay[g]);
        if (a & 0x80) a = lda(r, 0x00);                     /* BPL; LDA #0 */
        wr(b, 0x0362 + x, a);
        if (a == 0) {                                       /* BNE */
            a = lda(r, rd(b, 0x0445 + x));
            a = lda(r, (uint8_t)(a & 0xDF));
            wr(b, 0x0445 + x, a);
        }
    }
    r->a = lda(r, y0);                                      /* PLA; TAY */
    r->y = y0;
    return true;
}

/* ---- 0D:A716 / 0D:A756 ball friction ---------------------------------------------- */

bool eng_ground_friction(const EngGroundWindow *w, const EngBus *b, EngRegs *r, bool vy)
{
    unsigned lo = vy ? 0x03BA : 0x03A0, hi = vy ? 0x03C7 : 0x03AD;
    uint8_t g = rd(b, 0x0507);
    if (g >= 0x80) return false;
    unsigned idx = (unsigned)((uint8_t)(g << 1)) + rd(b, 0x19);
    if (idx > 0xFF || idx + 1 >= sizeof w->friction) return false;

    uint8_t a = lda(r, rd(b, lo));
    wr(b, 0x29, a);
    a = lda(r, rd(b, hi));
    wr(b, 0x2A, a);
    if (a & 0x80) negate_29(b, r);                          /* BPL; JSR $BA63 */
    a = lda(r, g);                                          /* LDA $0507; ASL; ADC $19; TAY */
    a = asl(r, a);
    a = eng_adc(r, a, rd(b, 0x19));
    uint8_t y = lda(r, a);
    a = lda(r, rd(b, 0x29));
    sec(r);
    a = eng_sbc(r, a, w->friction[y]);
    wr(b, 0x29, a);
    a = lda(r, rd(b, 0x2A));
    a = eng_sbc(r, a, w->friction[y + 1]);
    wr(b, 0x2A, a);
    if (!carry(r)) {
        a = lda(r, 0x00);
        wr(b, 0x29, a);
        wr(b, 0x2A, a);
    }
    r->a = a;
    bit(r, rd(b, hi));
    if (rd(b, hi) & 0x80) negate_29(b, r);
    a = lda(r, rd(b, 0x29));
    wr(b, lo, a);
    a = lda(r, rd(b, 0x2A));
    wr(b, hi, a);
    r->a = a;
    r->y = y;
    return true;
}

/* ---- 0D:A7AE bounce ------------------------------------------------------------------ */

bool eng_ground_bounce(const EngGroundWindow *w, const EngBus *b, EngRegs *r)
{
    uint8_t g = rd(b, 0x0507);
    if (g >= ENG_GROUNDS) return false;
    uint8_t a = lda(r, rd(b, 0x03D4));
    wr(b, 0x29, a);
    a = lda(r, rd(b, 0x03E1));
    wr(b, 0x2A, a);
    negate_29(b, r);
    a = lda(r, g);
    a = asl(r, a);
    uint8_t y = lda(r, a);
    a = lda(r, rd(b, 0x29));
    sec(r);
    a = eng_sbc(r, a, w->bounce[y]);
    wr(b, 0x03D4, a);
    a = lda(r, rd(b, 0x2A));
    a = eng_sbc(r, a, w->bounce[y + 1]);
    wr(b, 0x03E1, a);
    if (!carry(r)) {
        a = lda(r, 0x00);
        wr(b, 0x03D4, a); wr(b, 0x03E1, a); wr(b, 0x03EE, a); wr(b, 0x03FB, a);
    }
    a = lda(r, rd(b, 0x03E1));
    eng_cmp(r, a, 0x06);
    if (carry(r)) {
        a = lda(r, 0x05);
        wr(b, 0x03E1, a);
        a = lda(r, 0xFF);
        wr(b, 0x03D4, a);
    }
    r->a = a;
    r->y = y;
    return true;
}

/* ---- 05:B3BA stones ---------------------------------------------------------------------- */

#define L(i) (w->stones[(uint8_t)(i)])

bool eng_ground_stones(const EngGroundWindow *w, const EngBus *b, EngRegs *r, EngCallRom call, void *user)
{
    uint8_t a = lda(r, rd(b, 0x0507));
    eng_cmp(r, a, w->stones_ground);
    if (a != w->stones_ground) goto none;

    uint8_t x = lda(r, rd(b, 0x0034));                       /* LDX $0034 */
    r->x = x;
    clc(r);
    a = lda(r, rd(b, 0x43 + x));
    a = eng_sbc(r, a, rd(b, 0xD5));
    a = lda(r, rd(b, 0x51 + x));
    a = eng_sbc(r, a, rd(b, 0xD6));
    if (a != 0) goto none;
    a = lda(r, 0xFF);
    wr(b, 0x19, a);
    uint8_t y = r->y;
    for (;;) {
        /* B3D9 */
        uint8_t n = (uint8_t)(rd(b, 0x19) + 1);
        wr(b, 0x19, n);
        eng_nz(r, n);
        a = lda(r, 0x08);
        wr(b, 0x1A, a);
        a = lda(r, rd(b, 0x19));
        a = asl(r, a); a = asl(r, a);
        y = lda(r, a);
        r->y = y;
        a = lda(r, L(y));
        eng_cmp(r, a, 0xFF);
        if (a == 0xFF) goto none;
        wr(b, 0x1B, a);
        a = lda(r, (uint8_t)(a & 0x80));
        if (a != 0) {                                        /* ASL $1A */
            uint8_t v = rd(b, 0x1A);
            eng_set(r, ENG_C, (v & 0x80) != 0);
            v = (uint8_t)(v << 1);
            eng_nz(r, v);
            wr(b, 0x1A, v);
        }
        a = lda(r, rd(b, 0x1B));
        a = lda(r, (uint8_t)(a & 0x7F));
        wr(b, 0x1B, a);
        sec(r);
        a = lda(r, L(y + 1));
        a = eng_sbc(r, a, rd(b, 0xD5));
        wr(b, 0x28, a);
        a = lda(r, rd(b, 0x1B));
        a = eng_sbc(r, a, rd(b, 0xD6));
        if (a != 0) {                                        /* BEQ $B419 */
            if (!(a & 0x80)) goto none;                      /* BMI $B40F; JMP $B4A3 */
            eng_cmp(r, a, 0xFF);
            if (a != 0xFF) continue;
            a = lda(r, rd(b, 0x28));
            eng_cmp(r, a, 0xF0);
            if (!carry(r)) continue;
        }
        /* B419: x + 8 against the stone */
        clc(r);
        a = lda(r, rd(b, 0x43 + x));
        a = eng_adc(r, a, 0x08);
        wr(b, 0x23, a);
        a = lda(r, rd(b, 0x51 + x));
        a = eng_adc(r, a, 0x00);
        wr(b, 0x24, a);
        sec(r);
        a = lda(r, rd(b, 0x23));
        a = eng_sbc(r, a, L(y + 1));
        wr(b, 0x1E, a);
        a = lda(r, rd(b, 0x24));
        a = eng_sbc(r, a, rd(b, 0x1B));
        if (a != 0) continue;                                /* BNE $B3D9 */
        a = lda(r, rd(b, 0x1E));
        eng_cmp(r, a, rd(b, 0x1A));
        if (carry(r)) {
            /* B43D: x - 8 against the stone */
            sec(r);
            a = lda(r, rd(b, 0x43 + x));
            a = eng_sbc(r, a, 0x08);
            wr(b, 0x23, a);
            a = lda(r, rd(b, 0x51 + x));
            a = eng_sbc(r, a, 0x00);
            wr(b, 0x24, a);
            sec(r);
            a = lda(r, rd(b, 0x23));
            a = eng_sbc(r, a, L(y + 1));
            wr(b, 0x1E, a);
            a = lda(r, rd(b, 0x24));
            a = eng_sbc(r, a, rd(b, 0x1B));
            if (a == 0) {                                    /* BNE $B45E */
                a = lda(r, rd(b, 0x1E));
                eng_cmp(r, a, rd(b, 0x1A));
                if (carry(r)) continue;                      /* BCS $B495 */
            }
        }
        /* B45E: y against the stone */
        sec(r);
        a = lda(r, rd(b, 0x6D + x));
        a = eng_sbc(r, a, L(y + 3));
        wr(b, 0x1E, a);
        a = lda(r, rd(b, 0x7B + x));
        a = eng_sbc(r, a, L(y + 2));
        if (a != 0) continue;
        a = lda(r, rd(b, 0x1E));
        eng_cmp(r, a, 0x08);
        if (carry(r)) continue;
        clc(r);
        a = lda(r, rd(b, 0x6D + x));
        a = eng_adc(r, a, rd(b, 0x97 + x));
        wr(b, 0x1C, a);
        a = lda(r, rd(b, 0x7B + x));
        a = eng_adc(r, a, rd(b, 0xA5 + x));
        wr(b, 0x1D, a);
        sec(r);
        a = lda(r, rd(b, 0x1C));
        a = eng_sbc(r, a, L(y + 3));
        wr(b, 0x1E, a);
        a = lda(r, rd(b, 0x1D));
        a = eng_sbc(r, a, L(y + 2));
        if (a != 0) continue;
        a = lda(r, rd(b, 0x1E));
        eng_cmp(r, a, 0x08);
        if (carry(r)) continue;
        /* B498: a stone is hit */
        r->a = lda(r, 0x41);
        call(user, 0xC006, r);                               /* JSR $C006 (sound $41) */
        a = lda(r, rd(b, 0x19));
        a = lda(r, (uint8_t)(a | 0x80));
        wr(b, 0x19, a);
        r->a = a;
        return true;
    }
none:
    a = lda(r, 0x00);                                        /* B4A3 */
    wr(b, 0x19, a);
    r->a = a;
    return true;
}

#undef L

/* ---- content stadiums ------------------------------------------------------------------ */

#define MAX_STADIUMS 64
static EngStadium s_st[MAX_STADIUMS];
static int        s_count;

int eng_stadium_count(void) { return s_count; }
const EngStadium *eng_stadium_at(int i) { return i >= 0 && i < s_count ? &s_st[i] : NULL; }
const EngStadium *eng_stadium_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_st[i].key, key)) return &s_st[i];
    return NULL;
}

static bool hex16(const char *v, uint16_t *out)
{
    unsigned x;
    char e;
    if (sscanf(v, "%x%c", &x, &e) != 1 || x > 0xFFFF) return false;
    *out = (uint16_t)x;
    return true;
}

static bool yes_no(const char *v, bool *out)
{
    if (!strcmp(v, "yes")) { *out = true; return true; }
    if (!strcmp(v, "no")) { *out = false; return true; }
    return false;
}

static unsigned stone_x(const uint8_t s[4]) { return (unsigned)(s[0] & 0x7F) << 8 | s[1]; }

/* "x y" or "x y wide" (hex pitch coordinates; x 0-7FFF, y 0-FFFF). */
static bool parse_stone(const char *v, uint8_t out[4])
{
    unsigned x, y;
    char w[16] = "";
    int n = sscanf(v, "%x %x %15s", &x, &y, w);
    if (n < 2 || x > 0x7FFF || y > 0xFFFF || (n == 3 && strcmp(w, "wide"))) return false;
    out[0] = (uint8_t)((x >> 8) | (n == 3 ? 0x80 : 0));
    out[1] = (uint8_t)x;
    out[2] = (uint8_t)(y >> 8);
    out[3] = (uint8_t)y;
    return out[0] != 0xFF;
}

/* "x y": pixels per tick as signed 8.8 hex. */
static bool parse_wind(const char *v, EngAir *a)
{
    int t[2];
    char w[2][8], e;
    if (sscanf(v, "%7s %7s %c", w[0], w[1], &e) != 2) return false;
    for (int i = 0; i < 2; i++) {
        uint16_t u;
        if (!hex16(w[i] + (w[i][0] == '-'), &u) || u > 0x0400) return false;
        t[i] = w[i][0] == '-' ? -(int)u : u;
    }
    a->wind_x = (int16_t)t[0]; a->wind_y = (int16_t)t[1];
    return true;
}

/* Seven NES colours: the backdrop, then 3 + 3 for the ground's sub-palettes. */
static bool parse_palette(const char *v, uint8_t out[8])
{
    unsigned c[7];
    char e;
    if (sscanf(v, "%x %x %x %x %x %x %x %c", &c[0], &c[1], &c[2], &c[3], &c[4], &c[5], &c[6], &e) != 7) return false;
    for (int i = 0; i < 7; i++) if (c[i] > 0x3F) return false;
    out[0] = out[4] = (uint8_t)c[0];
    for (int i = 0; i < 3; i++) { out[1 + i] = (uint8_t)c[1 + i]; out[5 + i] = (uint8_t)c[4 + i]; }
    return true;
}

static bool load_file(const char *path, EngStadium *s)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    memset(s, 0, sizeof *s);
    s->slide_speed = 0x40;
    s->air.gravity = 0x0100;
    s->field = ENG_LINES;
    bool ok = true;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *eq = strchr(line, '=');
        if (!eq) { if (*eng_trim(line)) ok = false; continue; }
        *eq = 0;
        char *k = eng_trim(line), *v = eng_trim(eq + 1);
        unsigned u;
        uint16_t w16;
        if (!strcmp(k, "key")) snprintf(s->key, sizeof s->key, "%s", v);
        else if (!strcmp(k, "title")) snprintf(s->title, sizeof s->title, "%s", v);
        else if (!strcmp(k, "music")) snprintf(s->music, sizeof s->music, "%s", v);
        else if (!strcmp(k, "pitch") && *v) {           /* beside this file */
            const char *e = path;
            for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') e = p + 1;
            snprintf(s->pitch, sizeof s->pitch, "%.*s%s", (int)(e - path), path, v);
        } else if (!strcmp(k, "palette") && parse_palette(v, s->palette)) s->has_palette = true;
        else if (!strcmp(k, "base") && sscanf(v, "%u", &u) == 1 && u < ENG_GROUNDS) s->base = (uint8_t)u;
        else if (!strcmp(k, "player_decay") && hex16(v, &w16) && w16 <= 0xFF) { s->player_decay = (uint8_t)w16; s->has_player_decay = true; }
        else if (!strcmp(k, "ball_decay") && hex16(v, &w16) && w16 <= 0xFF) { s->ball_decay = (uint8_t)w16; s->has_ball_decay = true; }
        else if (!strcmp(k, "impact_friction") && hex16(v, &s->impact)) s->has_impact = true;
        else if (!strcmp(k, "roll_friction") && hex16(v, &s->roll)) s->has_roll = true;
        else if (!strcmp(k, "bounce") && hex16(v, &s->bounce)) s->has_bounce = true;
        else if (!strcmp(k, "gravity") && hex16(v, &w16) && w16 >= 0x40 && w16 <= 0x400) { s->air.gravity = w16; s->has_air = true; }
        else if (!strcmp(k, "wind") && parse_wind(v, &s->air)) s->has_air = true;
        else if (!strcmp(k, "zone") && s->nzones < ENG_MAX_ZONES && eng_zone_parse(v, &s->zone[s->nzones])) s->nzones++;
        else if (!strcmp(k, "walls") && eng_walls_parse(v, &s->field)) ;
        else if (!strcmp(k, "goal") && eng_goal_parse(v, &s->goal)) ;
        else if (!strcmp(k, "length") && eng_length_parse(v, &s->more)) ;
        else if (!strcmp(k, "tornado") && sscanf(v, "%u", &u) == 1 && u < 256) s->weather.tornado = (uint8_t)u;
        else if (!strcmp(k, "rain") && sscanf(v, "%u", &u) == 1 && u < 10) s->weather.rain = (uint8_t)u;
        else if (!strcmp(k, "lightning") && sscanf(v, "%u", &u) == 1 && u < 256) s->weather.lightning = (uint8_t)u;
        else if (!strcmp(k, "slide") && yes_no(v, &s->slide)) s->has_slide = true;
        else if (!strcmp(k, "slide_speed") && hex16(v, &w16) && w16 <= 0xFF) s->slide_speed = (uint8_t)w16;
        else if (!strcmp(k, "stones") && !strcmp(v, "none")) { s->has_stones = true; s->nstones = 0; }
        else if (!strcmp(k, "stone") && s->nstones < ENG_STONES_MAX && parse_stone(v, s->stone[s->nstones])) {
            s->has_stones = true;
            s->nstones++;
        } else {
            fprintf(stderr, "stadiums: %s: bad line '%s = %s'\n", path, k, v);
            ok = false;
        }
    }
    fclose(f);
    if (!s->key[0]) { fprintf(stderr, "stadiums: %s: no key\n", path); ok = false; }
    /* The game stops at the first stone right of the camera's page, so its
     * list runs left to right; keep the file's stones in that order. */
    for (int i = 1; i < s->nstones; i++)
        for (int j = i; j > 0 && stone_x(s->stone[j]) < stone_x(s->stone[j - 1]); j--) {
            uint8_t t[4];
            memcpy(t, s->stone[j], 4); memcpy(s->stone[j], s->stone[j - 1], 4); memcpy(s->stone[j - 1], t, 4);
        }
    return ok;
}

static void add(const char *path)
{
    if (s_count >= MAX_STADIUMS) { fprintf(stderr, "stadiums: more than %d; %s skipped\n", MAX_STADIUMS, path); return; }
    if (load_file(path, &s_st[s_count])) s_count++;
    else fprintf(stderr, "stadiums: %s not loaded\n", path);
}

int eng_stadiums_load_dir(const char *dir)
{
    eng_each_file(dir, ".stadium", add);
    return s_count;
}

void eng_stadiums_bind(const EngGroundWindow *rom)
{
    for (int i = 0; i < s_count; i++) {
        EngStadium *s = &s_st[i];
        EngGroundWindow *w = &s->window;
        *w = *rom;
        uint8_t g = s->base;
        if (s->has_player_decay) w->player_decay[g] = s->player_decay;
        if (s->has_ball_decay) w->ball_decay[g] = s->ball_decay;
        if (s->has_impact) { w->friction[2 * g] = (uint8_t)s->impact; w->friction[2 * g + 1] = (uint8_t)(s->impact >> 8); }
        if (s->has_roll) {
            w->friction[2 * g + 12] = (uint8_t)s->roll;
            w->friction[2 * g + 13] = (uint8_t)(s->roll >> 8);
        }
        if (s->has_bounce) { w->bounce[2 * g] = (uint8_t)s->bounce; w->bounce[2 * g + 1] = (uint8_t)(s->bounce >> 8); }
        if (s->has_slide) w->slide_ground = s->slide ? g : 0xFF;
        w->slide_speed = s->slide_speed;
        if (s->has_stones) {
            w->stones_ground = s->nstones ? g : 0xFF;
            memset(w->stones, 0xFF, sizeof w->stones);
            memcpy(w->stones, s->stone, 4 * (size_t)s->nstones);
        }
    }
}
