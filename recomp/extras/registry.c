/* registry.c - content loading, team ids and the RAM read policy (registry.h).
 *
 * Content: DIR/*.team (format: content/teams/README.md). Teams are sorted by
 * key so ids do not depend on the directory listing order.
 */
#include "registry.h"
#include "files.h"
#include "cyc_core.h"
#include "kunz_extras.h"
#include "shots.h"
#include "ai_profile.h"
#include "moves.h"
#include "kicks.h"
#include "techniques.h"
#include "tactics.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>


/* A content key: letters, digits, '_' and '-', 1-31 characters. */
static bool key_ok(const char *v)
{
    size_t n = strlen(v);
    if (!n || n > 31) return false;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)v[i]) && v[i] != '_' && v[i] != '-') return false;
    return true;
}

static RegTeam **s_team;                       /* any number, each where it was made */
static int     s_count, s_cap;
static uint16_t s_holder[256];                 /* 1 + the index of the team holding an id, 0 none */
static unsigned long s_lent[256], s_lends;
static int     s_enabled;
static int     s_policy_on;
static unsigned long s_frame;
int reg_trace;

int            reg_count(void) { return s_count; }
const RegTeam *reg_team(int i) { return i >= 0 && i < s_count ? s_team[i] : NULL; }
unsigned long  reg_frame(void) { return s_frame; }

const RegTeam *reg_by_id(uint8_t id)
{
    return id >= REG_FIRST_ID && s_holder[id] ? s_team[s_holder[id] - 1] : NULL;
}

uint8_t reg_lend(const RegTeam *t)
{
    RegTeam *m = s_team[t->index];
    if (!m->id) {
        const uint8_t *ram = cyc_cpu_ram();
        int best = -1;
        for (int h = REG_FIRST_ID; h < 0x100; h++)
            if (!(ram && (ram[0x0508] == h || ram[0x0509] == h)) && (best < 0 || s_lent[h] < s_lent[best])) best = h;
        if (s_holder[best]) s_team[s_holder[best] - 1]->id = 0;
        s_holder[best] = (uint16_t)(m->index + 1);
        m->id = (uint8_t)best;
        REG_TRACE("id %02X lent to %s", best, m->key);
    }
    s_lent[m->id] = ++s_lends;
    return m->id;
}

const RegTeam *reg_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_team[i]->key, key)) return s_team[i];
    return NULL;
}

const RegTeam *reg_side_team_in(const uint8_t *ram, int side)
{
    return reg_by_id(ram[0x0508 + (side & 1)]);
}
const RegTeam *reg_side_team(int side) { return reg_side_team_in(cyc_cpu_ram(), side); }

static uint8_t s_pick[2][REG_PLAYERS];          /* [0]: the player in row m, XOR m: 0 = himself */
int  reg_pick(int side, int m) { return s_pick[side & 1][m] ^ m; }
void reg_reset_picks(int side) { memset(s_pick[side & 1], 0, sizeof s_pick[0]); }
void reg_set_pick(int side, int m, int player) { s_pick[side & 1][m] = (uint8_t)(player ^ m); }
void reg_swap_rows(int side, int a, int b)
{
    int pa = reg_pick(side, a), pb = reg_pick(side, b);
    s_pick[side & 1][a] = (uint8_t)(pb ^ a);
    s_pick[side & 1][b] = (uint8_t)(pa ^ b);
}
void reg_keep_picks(bool back)
{
    static uint8_t kept[sizeof s_pick];
    memcpy(back ? (void *)s_pick : kept, back ? kept : (void *)s_pick, sizeof s_pick);
}
void reg_bench_in(int side, int m, int rows, int squad)
{
    if (squad <= rows) return;
    int out = reg_pick(side, m);
    s_pick[side & 1][m] = (uint8_t)(reg_pick(side, rows) ^ m);
    for (int i = rows; i < squad; i++) s_pick[side & 1][i] = (uint8_t)((i + 1 < squad ? reg_pick(side, i + 1) : out) ^ i);
}

int reg_slot_member(const RegTeam *t, int slot) { return reg_slot_member_in(cyc_cpu_ram(), t, slot); }

int reg_slot_row(const uint8_t *ram, const RegTeam *t, int slot)
{
    if (!t || slot < 0 || slot > 11) return -1;
    uint8_t v = ram[0x0451 + slot];
    bool tour_own = slot < 6 && !(ram[0x00DD] & 0x80);         /* rows as they are, up to ten */
    int m = t->base == 0 || tour_own ? v : v >= 0x0A ? v - 0x0A : v - 1;   /* undo 05:B0AA */
    if (m < 0 || m >= (tour_own ? t->squad : REG_LINEUP)) return -1;
    return m;
}

int reg_slot_member_in(const uint8_t *ram, const RegTeam *t, int slot)
{
    int m = reg_slot_row(ram, t, slot);
    return m < 0 ? -1 : reg_row_player(ram, slot >= 6, m);
}

int reg_row_player(const uint8_t *ram, int side, int m)     /* a tournament opponent has no bench */
{
    return side && !(ram[0x00DD] & 0x80) ? m : reg_pick(side, m);
}

void reg_set_nz(CycModRegs *r, uint8_t v)
{
    r->p = (uint8_t)((r->p & ~0x82) | (v & 0x80) | (v ? 0 : 0x02));
}

uint8_t reg_glyph_tile(uint8_t glyph, int tx, int ty)
{
    if (glyph == 0x00) return 0x00;
    if (glyph == 0x1A) return ty != 1 ? 0x00 : tx == 0 ? 0x10 : 0x20;
    return (uint8_t)(reg_peek((uint16_t)(0x937E + glyph)) + tx + 0x10 * ty);
}

/* ---- content -------------------------------------------------------------- */

static int parse_hex_list(const char *s, uint8_t *out, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s && isspace((unsigned char)*s)) s++;
        if (!*s || *s == '#') break;
        char *end;
        unsigned long v = strtoul(s, &end, 16);
        if (end == s || v > 0xFF) return -1;
        out[n++] = (uint8_t)v;
        s = end;
    }
    return n;
}

static int glyphs_ok(const uint8_t *b, int n, int allow_blank)
{
    for (int i = 0; i < n; i++)
        if (b[i] > 0x1A || (!allow_blank && b[i] == 0)) return 0;
    return 1;
}

/* One signed hex byte: "06", "-02". */
static int parse_signed(const char *s, int8_t *out)
{
    int neg = *s == '-';
    uint8_t b;
    if (parse_hex_list(s + neg, &b, 1) != 1 || b > (neg ? 0x80 : 0x7F)) return 0;
    *out = (int8_t)(neg ? -(int)b : (int)b);
    return 1;
}

/* ---- kana --------------------------------------------------------- */

/* Code points of the 46 kana tiles 01-2E: a i u e o, ka.., sa.., ta.., na..,
 * ha.., ma.., ya yu yo, ra.., wa wo n. */
static const uint16_t KANA[46] = {
    0x3042, 0x3044, 0x3046, 0x3048, 0x304A, 0x304B, 0x304D, 0x304F, 0x3051, 0x3053,
    0x3055, 0x3057, 0x3059, 0x305B, 0x305D, 0x305F, 0x3061, 0x3064, 0x3066, 0x3068,
    0x306A, 0x306B, 0x306C, 0x306D, 0x306E, 0x306F, 0x3072, 0x3075, 0x3078, 0x307B,
    0x307E, 0x307F, 0x3080, 0x3081, 0x3082, 0x3084, 0x3086, 0x3088, 0x3089, 0x308A,
    0x308B, 0x308C, 0x308D, 0x308F, 0x3092, 0x3093,
};

static int kana_tile(uint32_t cp) { for (int i = 0; i < 46; i++) if (KANA[i] == cp) return i + 1; return 0; }

int reg_kana_decode(const uint8_t *marks, const uint8_t *kana, int n, char *out, size_t cap)
{
    size_t at = 0;
    for (int i = 0; i < n && at + 4 <= cap; i++) {
        static const uint16_t SMALL[5] = { 0x3083, 0x3085, 0x3087, 0, 0x3063 };         /* ya yu yo . tsu */
        uint8_t t = kana[i] > 0x40 ? (uint8_t)(kana[i] - 0x40) : kana[i];               /* katakana follow from 41 */
        unsigned cp = t >= 1 && t <= 46 ? KANA[t - 1] + (marks[i] == 0x38 ? 1u : marks[i] == 0x39 ? 2u : 0u)
                    : t >= 0x33 && t <= 0x37 ? SMALL[t - 0x33] : 0;
        if (!cp) continue;
        if (t != kana[i]) cp += 0x60;
        out[at++] = (char)(0xE0 | cp >> 12); out[at++] = (char)(0x80 | (cp >> 6 & 63)); out[at++] = (char)(0x80 | (cp & 63));
    }
    out[at] = 0;
    return (int)at / 3;
}

int reg_kana_encode(const char *s, uint8_t *row0, uint8_t *row1, int max)
{
    memset(row0, 0, (size_t)max);
    memset(row1, 0, (size_t)max);
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;
    while (*p) {
        uint32_t cp;
        if (*p < 0x80) cp = *p++;
        else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = (uint32_t)(*p & 0x1F) << 6 | (p[1] & 0x3F); p += 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = (uint32_t)(*p & 0x0F) << 12 | (uint32_t)(p[1] & 0x3F) << 6 | (p[2] & 0x3F); p += 3; }
        else return -1;
        if (cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;              /* katakana -> hiragana */
        if (n >= max) return -1;
        int t;
        if (cp == ' ' || cp == 0x3000) t = 0;
        else if ((t = kana_tile(cp)) != 0) ;
        else if ((t = kana_tile(cp - 1)) >= 0x06 && t <= 0x14) row0[n] = 0x38;      /* ga..do */
        else if ((t = kana_tile(cp - 1)) >= 0x1A && t <= 0x1E) row0[n] = 0x38;      /* ba..bo */
        else if ((t = kana_tile(cp - 2)) >= 0x1A && t <= 0x1E) row0[n] = 0x39;      /* pa..po */
        else return -1;
        row1[n++] = (uint8_t)t;
    }
    return n;
}

/* A key of a [player N] section. 1 = taken, 0 = unknown key or bad value. */
static int player_key(RegPlayer *p, const char *k, const char *v)
{
    uint8_t b;
    if (!strcmp(k, "speed")) {
        if (!parse_signed(v, &p->speed)) return 0;
        p->own |= OWN_SPEED; return 1;
    }
    if (!strcmp(k, "shot") && eng_shot_by_key(v)) {          /* a content shot (engine/shots.h) */
        p->shot = eng_shot_by_key(v)->id; p->own |= OWN_SHOT; return 1;
    }
    if (!strcmp(k, "ai") && eng_ai_profile_by_key(v)) {        /* a content AI profile (engine/ai_profile.h) */
        p->ai = eng_ai_profile_by_key(v)->cls; p->own |= OWN_AI; return 1;
    }
    if (!strcmp(k, "charge")) return (p->charge = eng_move_by_key(v)) != NULL;   /* a tackle of his own (engine/moves.h) */
    if (!strcmp(k, "slide"))  return (p->slide = eng_move_by_key(v)) != NULL;
    if (!strcmp(k, "kick"))   return (p->kick = eng_kick_by_key(v)) != NULL;       /* engine/kicks.h */
    if (!strcmp(k, "technique")) return (p->technique = eng_technique_by_key(v)) != NULL;
    if (!strcmp(k, "kana")) {
        if (reg_kana_encode(v, p->kana[0], p->kana[1], REG_KANA_PLAYER) <= 0) return 0;
        p->own |= OWN_KANA; return 1;
    }
    if (!strcmp(k, "display")) { snprintf(p->display, sizeof p->display, "%s", v); return *v && strlen(v) < sizeof p->display; }
    if (!strcmp(k, "trap")) {
        unsigned n;
        if (sscanf(v, "%u", &n) != 1 || n > 100) return 0;
        p->trap = (uint8_t)n; p->own |= OWN_TRAP; return 1;
    }
    if (!strcmp(k, "shot_step") && !strcmp(v, "any")) { p->shot_step = REG_ANY_STEP; p->own |= OWN_SHOT_STEP; return 1; }
    if (parse_hex_list(v, &b, 1) != 1) return 0;
    if (!strcmp(k, "reach"))          { if (b > 0x28) return 0; p->reach = b; p->own |= OWN_REACH; return 1; }
    if (!strcmp(k, "power"))          { if (b < 0x08 || b > 0x80) return 0; p->power = b; p->own |= OWN_POWER; return 1; }
    if (!strcmp(k, "curve"))          { if (!b || b > 0x08) return 0; p->curve = b; p->own |= OWN_CURVE; return 1; }
    if (!strcmp(k, "stamina"))        { p->stamina = b; p->own |= OWN_STAMINA; }
    else if (!strcmp(k, "shot"))      { if (b < 0x80 || b > 0x95) return 0; p->shot = b; p->own |= OWN_SHOT; }
    else if (!strcmp(k, "shot_step")) { p->shot_step = b; p->own |= OWN_SHOT_STEP; }
    else if (!strcmp(k, "ai"))        { if (b > 0x15) return 0; p->ai = b; p->own |= OWN_AI; }
    else return 0;
    return 1;
}

/* A file named in a .team file, relative to that file's folder. */
static void beside(const char *team_path, const char *name, char *out, size_t n)
{
    const char *sl = strrchr(team_path, '/'), *bs = strrchr(team_path, '\\');
    const char *end = sl > bs ? sl : bs;
    if (end) snprintf(out, n, "%.*s/%s", (int)(end - team_path), team_path, name);
    else snprintf(out, n, "%s", name);
}

/* kit_pattern = stripes|hoops <NES colour, hex> <width in pixels, 1-8> */
static int parse_pattern(const char *v, RegTeam *t)
{
    char kind[16];
    unsigned colour, width;
    if (sscanf(v, "%15s %x %u", kind, &colour, &width) != 3 || colour > 0x3F || width < 1 || width > 8) return 0;
    if (!strcmp(kind, "stripes")) t->pattern = REG_PATTERN_STRIPES;
    else if (!strcmp(kind, "hoops")) t->pattern = REG_PATTERN_HOOPS;
    else return 0;
    t->pattern_colour = (uint8_t)colour;
    t->pattern_width = (uint8_t)width;
    return 1;
}

static int load_team(const char *path, RegTeam *t)
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    memset(t, 0, sizeof *t);
    t->squad = REG_LINEUP;
    int have = 0;
    RegPlayer *section = NULL;                 /* inside [player N] */
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *open = strchr(line, '[');
        if (open) {
            int n;
            if (sscanf(open, "[player %d]", &n) == 1 && n >= 1 && n <= REG_PLAYERS) {
                section = &t->player[n - 1];
                if (n > t->squad) t->squad = (uint8_t)n;
            }
            else { fprintf(stderr, "teams: %s: unknown section %s", path, open); section = NULL; }
            continue;
        }
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        while (isspace((unsigned char)*k)) k++;
        for (char *e = k + strlen(k); e > k && isspace((unsigned char)e[-1]); ) *--e = 0;
        while (isspace((unsigned char)*v)) v++;
        for (char *e = v + strlen(v); e > v && isspace((unsigned char)e[-1]); ) *--e = 0;
        uint8_t b[16];
        int n;
        if (section) {
            if (!strcmp(k, "frames") && *v) { beside(path, v, section->frames, sizeof section->frames); continue; }
            if (!player_key(section, k, v)) fprintf(stderr, "teams: %s: bad player line '%s = %s'\n", path, k, v);
            continue;
        }
        if (!strcmp(k, "key")) { snprintf(t->key, sizeof t->key, "%s", v); have |= 1; }
        else if (!strcmp(k, "title")) snprintf(t->title, sizeof t->title, "%s", v);
        else if (!strcmp(k, "base") && parse_hex_list(v, b, 1) == 1 && b[0] < REG_ORIG_TEAMS) { t->base = b[0]; have |= 2; }
        else if (!strcmp(k, "name") && (n = parse_hex_list(v, b, REG_MAX_GLYPHS)) > 0 && glyphs_ok(b, n, 0)) {
            memcpy(t->glyphs, b, (size_t)n); t->nglyphs = (uint8_t)n; have |= 4;
        }
        else if (!strcmp(k, "short_name") && parse_hex_list(v, b, 3) == 3 && glyphs_ok(b, 3, 1)) {
            memcpy(t->short_name, b, 3); have |= 32;
        }
        else if (!strcmp(k, "kit") && parse_hex_list(v, b, 6) == 6) { memcpy(t->kit, b, 6); have |= 8; }
        else if (!strcmp(k, "clash_kit") && parse_hex_list(v, b, 6) == 6) { memcpy(t->clash_kit, b, 6); have |= 16; }
        else if (!strcmp(k, "heads") && *v) beside(path, v, t->heads, sizeof t->heads);
        else if (!strcmp(k, "display") && *v && strlen(v) < sizeof t->display) snprintf(t->display, sizeof t->display, "%s", v);
        else if (!strcmp(k, "goal_sound") && *v) snprintf(t->goal_sound, sizeof t->goal_sound, "%s", v);
        else if (!strcmp(k, "portraits") && *v) beside(path, v, t->portraits, sizeof t->portraits);
        else if (!strcmp(k, "sprites") && *v) beside(path, v, t->sprites, sizeof t->sprites);
        else if (!strcmp(k, "kit_pattern") && parse_pattern(v, t)) ;
        else if (!strcmp(k, "kana_name") && reg_kana_encode(v, t->kana_name[0], t->kana_name[1], REG_KANA_TEAM) > 0)
            t->has_kana_name = true;
        else if (!strcmp(k, "pressing") && parse_hex_list(v, b, 1) == 1) { t->pressing = b[0]; t->own |= OWN_PRESSING; }
        else if (!strcmp(k, "tactic") && strlen(v) <= 2 && parse_hex_list(v, b, 1) == 1 && b[0] <= 2) { t->tactic = b[0]; t->own |= OWN_TACTIC; }
        else if (!strcmp(k, "tactic") && key_ok(v)) snprintf(t->tactic_key, sizeof t->tactic_key, "%s", v);
        else fprintf(stderr, "teams: %s: bad line '%s = %s'\n", path, k, v);
    }
    fclose(f);
    static const char NAMELESS[] = "\xE3\x81\xAA\xE3\x81\xAA\xE3\x81\x97";        /* nanashi: what the game writes under a `display` */
    if (t->display[0] && !(have & 4)) { memset(t->glyphs, 0x1A, 4); t->nglyphs = 4; have |= 4; }
    if (t->display[0] && !t->has_kana_name) t->has_kana_name = reg_kana_encode(NAMELESS, t->kana_name[0], t->kana_name[1], REG_KANA_TEAM) > 0;
    for (RegPlayer *p = t->player; p < t->player + REG_PLAYERS; p++)
        if (p->display[0] && !(p->own & OWN_KANA) && reg_kana_encode(NAMELESS, p->kana[0], p->kana[1], REG_KANA_PLAYER) > 0) p->own |= OWN_KANA;
    if ((have & 15) != 15) {
        fprintf(stderr, "teams: %s: needs key, base, name and kit\n", path);
        return 0;
    }
    if (!(have & 16)) memcpy(t->clash_kit, t->kit, 6);
    if (!(have & 32)) {                       /* the game's own layout: A 00 B, or A B C */
        t->short_name[0] = t->glyphs[0];
        if (t->nglyphs >= 3) { t->short_name[1] = t->glyphs[1]; t->short_name[2] = t->glyphs[2]; }
        else if (t->nglyphs == 2) t->short_name[2] = t->glyphs[1];
    }
    return 1;
}

static int cmp_team(const void *a, const void *b) { return strcmp((*(RegTeam *const *)a)->key, (*(RegTeam *const *)b)->key); }

static void add_file(const char *path)
{
    if (s_count == s_cap) {
        RegTeam **more = realloc(s_team, (size_t)(s_cap ? 2 * s_cap : 64) * sizeof *more);
        if (!more) { fprintf(stderr, "teams: out of memory; %s skipped\n", path); return; }
        s_team = more;
        s_cap = s_cap ? 2 * s_cap : 64;
    }
    RegTeam *t = calloc(1, sizeof *t);
    if (t && load_team(path, t)) s_team[s_count++] = t;
    else free(t);
}

static void load_dir(const char *dir)
{
    int first = s_count;                    /* an earlier pack's teams keep their ids and places */
    eng_each_file(dir, ".team", add_file);
    qsort(s_team + first, (size_t)(s_count - first), sizeof s_team[0], cmp_team);
    for (int i = first; i < s_count; i++) {
        s_team[i]->index = i;
        if (reg_by_key(s_team[i]->key) != s_team[i])
            fprintf(stderr, "teams: duplicate key '%s'\n", s_team[i]->key);
        if (i < REG_HANDLES) {                          /* as before: the team's place is its id */
            s_team[i]->id = (uint8_t)(REG_FIRST_ID + i);
            s_holder[REG_FIRST_ID + i] = (uint16_t)(i + 1);
        }
    }
}

/* ---- RAM read policy -------------------------------------------------------- */

#define MAX_WINDOWS 16
typedef struct { uint16_t pc_lo, pc_hi, lo, hi; RegWindowFn fn; } Window;
static Window s_win[MAX_WINDOWS];
static int    s_nwin;

void reg_add_window(uint16_t pc_lo, uint16_t pc_hi, uint16_t lo, uint16_t hi, RegWindowFn fn)
{
    if (s_nwin < MAX_WINDOWS) s_win[s_nwin++] = (Window){ pc_lo, pc_hi, lo, hi, fn };
    else fprintf(stderr, "teams: too many RAM windows\n");
}

static uint8_t policy(uint16_t pc, uint16_t addr, uint8_t value)
{
    if (addr == 0x0508 || addr == 0x0509) return reg_team_view(addr, value);    /* unported readers */
    for (int i = 0; i < s_nwin; i++) {
        const Window *w = &s_win[i];
        if (pc >= w->pc_lo && pc < w->pc_hi && addr >= w->lo && addr < w->hi) return w->fn(addr);
    }
    return value;
}

uint8_t reg_team_view(uint16_t addr, uint8_t id)
{
    const RegTeam *t = s_policy_on ? reg_by_id(id) : NULL;
    return !t ? id : addr == 0x0508 && !(cyc_cpu_ram()[0x00DD] & 0x80) ? 0 : t->base;
}

void reg_update_policy(void)
{
    const uint8_t *ram = cyc_cpu_ram();
    int want = reg_by_id(ram[0x0508]) || reg_by_id(ram[0x0509]);
    if (want != s_policy_on) {
        cyc_mod_set_ram_read_hook(want ? policy : NULL);
        s_policy_on = want;
    }
}

void reg_windows_this_frame(void)
{
    if (!s_policy_on) cyc_mod_set_ram_read_hook(policy);
    s_policy_on = 1;
}

/* ---- module interface (kunz_extras.h) ---------------------------------------- */

const EngTactic *reg_side_tactic(const uint8_t *ram, int side)
{
    const RegTeam *t = reg_side_team_in(ram, side);
    return t && t->tactic_key[0] ? eng_tactic_by_key(t->tactic_key) : NULL;
}

bool kunz_teams_open(const char *dir)
{
    int first = s_count;
    load_dir(dir);
    if (s_count == first) { fprintf(stderr, "teams: no .team files in %s\n", dir); return false; }
    reg_trace = getenv("KUNZ_TEAMS_TRACE") != NULL;
    for (int i = first; i < s_count; i++)
        if (!team_art_load(s_team[i])) return false;
    for (int i = 0; i < s_count; i++)
        if (s_team[i]->tactic_key[0] && !eng_tactic_by_key(s_team[i]->tactic_key)) {
            fprintf(stderr, "teams: %s: no tactic `%s` loaded (content/tactics, give --content)\n",
                    s_team[i]->key, s_team[i]->tactic_key);
            return false;
        }
    for (int i = first; i < s_count; i++)            /* the lineup screen must be able to name everyone */
        for (int j = 0; s_team[i]->squad > REG_LINEUP && j < s_team[i]->squad; j++)
            if (!(s_team[i]->player[j].own & OWN_KANA)) {
                fprintf(stderr, "teams: %s: player %d needs `kana`: a team of more than %d names all of them\n", s_team[i]->key, j + 1, REG_LINEUP);
                return false;
            }
    if (!team_select_enable() || !team_match_enable() || !team_play_enable() || !team_art_enable()) return false;
    bool abilities = false, moves = false, techniques = false, kicks = false;
    for (int i = 0; i < s_count; i++)
        for (int j = 0; j < REG_PLAYERS; j++) abilities |= (s_team[i]->player[j].own & (OWN_REACH | OWN_POWER | OWN_TRAP | OWN_CURVE)) != 0;
    for (int i = 0; i < s_count; i++)
        for (int j = 0; j < REG_PLAYERS; j++) {
            techniques |= s_team[i]->player[j].technique != NULL;
            kicks |= s_team[i]->player[j].kick != NULL;
            moves |= s_team[i]->player[j].charge || s_team[i]->player[j].slide;
        }
    if (abilities && !abilities_enable()) return false;
    if ((moves || techniques) && !moves_enable()) return false;
    if (techniques && !techniques_enable()) return false;
    if (kicks && !kicks_enable()) return false;
    s_enabled = 1;
    return true;
}

void kunz_teams_frame_end(void)
{
    reg_update_policy();
    if (s_enabled) { team_play_frame_end(); team_art_frame_end(); abilities_frame_end(); }
    stadium_art_frame_end();
    s_frame++;
}

int kunz_teams_count(void) { return s_count; }

void kunz_teams_report(FILE *f)
{
    for (int i = 0; i < s_count; i++) {
        const RegTeam *t = s_team[i];
        fprintf(f, "team %s id=%02X base=%02X title=%s\n", t->key, t->id, t->base, t->title);
        fprintf(f, "  own: name (team list), short name %02X %02X %02X (score screen), kit, clash kit",
                t->short_name[0], t->short_name[1], t->short_name[2]);
        if (t->own & OWN_PRESSING) fprintf(f, ", pressing %02X", t->pressing);
        if (t->own & OWN_TACTIC) fprintf(f, ", tactic %d", t->tactic);
        fputc('\n', f);
        for (int j = 0; j < t->squad; j++) {
            const RegPlayer *p = &t->player[j];
            if (!p->own && !p->charge && !p->slide && !p->technique) continue;
            fprintf(f, "  player %d own:", j + 1);
            if (p->own & OWN_STAMINA) fprintf(f, " stamina %02X", p->stamina);
            if (p->own & OWN_SPEED) fprintf(f, " speed %+d", p->speed);
            if (p->own & OWN_SHOT) fprintf(f, " shot %02X", p->shot);
            if (p->own & OWN_SHOT_STEP) fprintf(f, " shot_step %02X", p->shot_step);
            if (p->own & OWN_AI) fprintf(f, " ai %02X", p->ai);
            if (p->own & OWN_REACH) fprintf(f, " reach %02X", p->reach);
            if (p->own & OWN_POWER) fprintf(f, " power %02X", p->power);
            if (p->own & OWN_TRAP) fprintf(f, " trap %u%%", p->trap);
            if (p->own & OWN_CURVE) fprintf(f, " curve %02X", p->curve);
            if (p->charge) fprintf(f, " charge %s", p->charge->key);
            if (p->technique) fprintf(f, " technique %s", p->technique->key);
            if (p->slide) fprintf(f, " slide %s", p->slide->key);
            fputc('\n', f);
        }
        fprintf(f, "  inherited from base %02X: every attribute not listed as own (players: class %s), "
                   "roster names, team-name panel, HUD plates, graphics, music, stadium hazard rule "
                   "\n", t->base, t->base ? "base+9" : "= member");
    }
    team_select_report(f);
}
