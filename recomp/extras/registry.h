/* registry.h - the team registry shared by the team modules.
 *
 * Original teams keep ids $00-$0C and their ROM data. Registry team n (from
 * content/teams/*.team, sorted by key) gets id REG_FIRST_ID + n in
 * $0508/$0509. Each attribute of a registry team is either its own (a ported
 * reader supplies it) or inherited from its declared base team: unported
 * readers see the base team's id through a RAM read policy that is installed
 * only while a registry id is in RAM, so a run with original teams only is
 * the stock machine.
 *
 * Modules (each enables its own hook sites from reg_open):
 *   team_select.c  the practice/VS team list, any number of teams (paged)
 *   team_match.c   kit, clash kit, score-screen short name
 *   team_play.c    per-player and team gameplay attributes
 */
#pragma once
#include "cyc_mod.h"
#include "length.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define REG_FIRST_ID    0x0D
#define REG_HANDLES     (0x100 - REG_FIRST_ID)  /* team ids are one byte of the game's RAM: 243 of them;
                                                 any number of teams borrow them (reg_lend) */
#define REG_MAX_GLYPHS  8
#define REG_ORIG_TEAMS  13      /* ids $00-$0C */

/* A player of a registry team: lineup member j (0-5, row j+1 of the roster).
 * Each attribute is the player's own when its OWN_ bit is set; otherwise it is
 * inherited from the base team's class for that member (base 00: class j;
 * base t: class t+9, shared by all six, as in the original game). */
enum {
    OWN_STAMINA   = 1 << 0,    /* 05:B17A -> $0184,X at match setup */
    OWN_SPEED     = 1 << 1,    /* 0C:9FBD signed bonus added to $0362,X */
    OWN_SHOT      = 1 << 2,    /* 0D:B37C special shot id $80-$95 -> $017F */
    OWN_SHOT_STEP = 1 << 3,    /* 0D:B392 running step that gives it (human) */
    OWN_AI        = 1 << 4,    /* class whose decision tables 05:AB64 it uses */
    OWN_KANA      = 1 << 5,    /* name on the lineup screen (06:9DB1, team_names.c) */
    /* abilities the original game does not have (abilities.c) */
    OWN_REACH     = 1 << 6,    /* pixels */
    OWN_POWER     = 1 << 7,    /* speed of ordinary shots */
    OWN_TRAP      = 1 << 8,    /* percent */
    OWN_CURVE     = 1 << 9,    /* how far an ordinary shot of his turns each tick */
};
#define REG_KANA_PLAYER 5       /* kana per player name on the lineup screen */
#define REG_KANA_TEAM   8       /* kana in the team-name panel */
#define REG_LINEUP  6       /* players on the pitch, keeper included */
#define REG_ANY_STEP 0xFF    /* a shot_step no run has: every shot of his is the special one (0D:B358) */
#define REG_PLAYERS 24      /* players a team can have */
enum { REG_PATTERN_NONE, REG_PATTERN_STRIPES, REG_PATTERN_HOOPS };

typedef struct {
    uint16_t own;
    uint8_t reach, power, trap, curve;
    uint8_t stamina;
    int8_t  speed;
    uint8_t shot, shot_step;                   /* step: or REG_ANY_STEP */
    char    display[64];                       /* his name in any script, or "" (names.c) */
    char    frames[512];                       /* his own drawings (team_art.c), resolved path, or "" */
    const struct EngMove *charge, *slide;      /* his own tackles (engine/moves.h), or NULL */
    const struct EngKick *kick;                /* his own passes and aim (engine/kicks.h), or NULL */
    const struct EngTechnique *technique;      /* his own action (engine/techniques.h), or NULL */
    uint8_t ai;                                /* class 00-15, or a content profile (16+) */
    uint8_t kana[2][REG_KANA_PLAYER];          /* lineup name: dakuten row, kana row (tile ids) */
} RegPlayer;

enum {
    OWN_PRESSING = 1 << 0,     /* 0C:872A: CPU players sent to press in their zone */
    OWN_TACTIC   = 1 << 1,     /* 0C:989C: tactic class 0-2 (zones $98C9, formation $98A9) */
};

typedef struct {
    char    key[32];
    char    title[96];
    char    display[96];                       /* its name in any script, or "" (names.c) */
    uint8_t id, base;                          /* id: the one it holds now, 0 none (reg_lend) */
    int     index;                             /* its place in the registry, for good */
    uint8_t glyphs[REG_MAX_GLYPHS], nglyphs;   /* name in the game's kanji glyphs 01-1A */
    uint8_t short_name[3];                     /* score screen; 00 = blank block */
    uint8_t kit[6], clash_kit[6];              /* two sprite sub-palettes */
    uint8_t own;                               /* OWN_PRESSING, OWN_TACTIC */
    uint8_t pressing, tactic;
    char    tactic_key[32];                    /* content tactic (engine/tactics.h), or "" */
    bool    has_kana_name;                     /* own team-name panel on the lineup screen */
    uint8_t kana_name[2][REG_KANA_TEAM];       /* dakuten row, kana row (tile ids) */
    char    heads[512];                        /* heads sheet (team_art.c), resolved path, or "" */
    char    goal_sound[32];                    /* content sound when it scores, or "" */
    char    portraits[512];                    /* faces in the status bar (team_art.c), or "" */
    char    sprites[512];                      /* shared-tile sheet (team_art.c), or "" */
    uint8_t pattern, pattern_colour, pattern_width;   /* kit_pattern: REG_PATTERN_*, NES colour, pixels */
    RegPlayer player[REG_PLAYERS];
    uint8_t squad;                             /* players it has, at least REG_LINEUP */
} RegTeam;

/* Encode UTF-8 hiragana or katakana as the game's kana tiles:
 * row 1 gets 01-2E (あ..ん in gojuon order) or 00 for a space; row 0 above it
 * gets 38 (dakuten) or 39 (handakuten) or 00. Left-aligned, padded with 00.
 * Returns the number of kana, or -1 if a character has no tile or there are
 * more than `max`. */
int reg_kana_encode(const char *utf8, uint8_t *row0, uint8_t *row1, int max);

/* The registry team playing on side s (0, 1) right now, or NULL. */
const RegTeam *reg_side_team(int side);
/* Lineup member (0-5) in player slot x (0-11) of a registry team, from
 * $0451,X as 05:B0AA left it for the base team (+$0A or +1 for base != 00),
 * or -1. */
int reg_slot_member(const RegTeam *t, int slot);
/* The player behind row `m` of the lineup a side plays with now. */
int reg_row_player(const uint8_t *ram, int side, int m);
/* Which player of the squad stands in row `m` of a side's lineup: m itself until
 * the lineup screen changes it. reg_bench_in puts the first of the bench (who has
 * no row yet, with `rows` rows) there and sends the row's player to its end. */
int  reg_pick(int side, int m);
void reg_bench_in(int side, int m, int rows, int squad);
void reg_reset_picks(int side);
void reg_swap_rows(int side, int a, int b);
void reg_set_pick(int side, int m, int player);
void reg_keep_picks(bool back);                /* remember them all; or bring them back */
int  reg_slot_row(const uint8_t *ram, const RegTeam *t, int slot);     /* the lineup's row in a slot, or -1 */
/* The same, on a given CPU RAM image (2 KiB) instead of the live machine's. */
const RegTeam *reg_side_team_in(const uint8_t *ram, int side);
int reg_slot_member_in(const uint8_t *ram, const RegTeam *t, int slot);

int            reg_count(void);
const RegTeam *reg_team(int index);
const RegTeam *reg_by_id(uint8_t id);         /* NULL for an original id */
/* The id a team has in the game's RAM. The first 243 teams keep theirs; with more, a team
 * gets one when it is chosen, the one used longest ago and not on a side ($0508/$0509) now. */
uint8_t        reg_lend(const RegTeam *t);
const RegTeam *reg_by_key(const char *key);   /* NULL if no such team */

/* Machine access at a hook site (instruction boundary). */
static inline uint8_t reg_peek(uint16_t a) { return cyc_mod_peek(a); }
static inline void    reg_poke(uint16_t a, uint8_t v) { cyc_mod_poke(a, v); }
/* The same as an EngBus (engine/eng.h). */
static inline uint8_t reg_bus_rd(void *user, uint16_t a) { (void)user; return cyc_mod_peek(a); }
static inline void    reg_bus_wr(void *user, uint16_t a, uint8_t v) { (void)user; cyc_mod_poke(a, v); }
void reg_set_nz(CycModRegs *r, uint8_t v);

/* Tile (tx, ty in 0-2) of a kanji glyph's 3x3 block, by the game's rule
 * (06:9298): tile = $937E[glyph] + tx + $10*ty; glyph 00 is blank (tile 00);
 * glyph 1A (一) is 00 00 00 / 10 20 20 / 00 00 00, as both the score screen
 * routine and the static team list draw it. Bank 6 must be mapped at $8000. */
uint8_t reg_glyph_tile(uint8_t glyph, int tx, int ty);

/* RAM read windows: while the policy is installed, a read of [lo, hi) by an
 * instruction whose PC is in [pc_lo, pc_hi) returns fn(addr). Modules aim a
 * game pointer at such a window to hand a reader registry data; the window's
 * physical bytes are never used. */
typedef uint8_t (*RegWindowFn)(uint16_t addr);
void reg_add_window(uint16_t pc_lo, uint16_t pc_hi, uint16_t lo, uint16_t hi, RegWindowFn fn);
void reg_update_policy(void);
/* The team id an unported reader of $0508/$0509 sees right now: the base
 * team for a registry id while the policy is installed, else `id`. The player's
 * team in a tournament is team 00 to them, whoever plays it (tour_glue.c). */
uint8_t reg_team_view(uint16_t addr, uint8_t id);

/* Frames since start (counted at frame end) and the opt-in trace
 * (KUNZ_TEAMS_TRACE=1: one stderr line per hook that acts). */
unsigned long reg_frame(void);
extern int reg_trace;
#define REG_TRACE(...) do { if (reg_trace) { fprintf(stderr, "teams: frame %lu ", reg_frame()); \
                                            fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* A name the game has written, `tiles` at `at` in the nametable (w x h), is shown as
 * `text` while it stands there; NULL or "": as the game's. */
enum { NAMES_LIST = 0, NAMES_SCORE = 6, NAMES_TEAM = 8, NAMES_PLAYER = 10, NAMES_SLOTS = NAMES_PLAYER + 2 * 16 };
void bench_rested(void);                /* a match is set up: everybody has his own stamina again */
void names_round(int n);                /* the number on the card before a match; 0: the game's */
void names_put(int slot, size_t at, int w, int h, const uint8_t *tiles, const char *text);

/* Module entry points, called once from reg_open after content loaded. */
bool team_art_load(const RegTeam *t);
bool team_art_enable(void);
void team_art_frame_end(void);
bool team_select_enable(void);
bool team_match_enable(void);
bool team_play_enable(void);
bool abilities_enable(void);
bool moves_enable(void);
bool kicks_enable(void);                        /* engine_glue.c */
void moves_strike(int x, int range, const struct EngMove *m);   /* x knocks down the opponents around him */
bool techniques_enable(void);
void techniques_turn(void);
void abilities_frame_end(void);
void stadium_art_frame_end(void);
bool stadium_art_active(void);
void stadium_art_draw(uint32_t *out);
bool stadium_art_screen(int wx, int wy, int *x, int *y);
bool stadium_art_line(int y);                           /* the screen's row shows the pitch, not the status bar */
void stadium_art_shift(int x, int y);
void stadium_art_pan(int columns);
bool kunz_places(void);                                 /* team_art.c: follows where everybody is drawn */
void stadium_art_camera(int x);                         /* a pitch of another length: the view's column */
int  kunz_length_more(void);                            /* length_glue.c: the pitch's pixels more than the game's, 0 */
int  kunz_length_x(int x);                              /* where a place of the game's really is */
int  kunz_length_camera(void);
void kunz_length_begin(EngView view, int object);       /* until the end, places read so (engine/length.h) */
void kunz_length_end(void);
void kunz_length_point(void);
bool length_enable(void);
bool length_kicks_enable(void);                         /* engine_glue.c */
bool stadium_art_ground(uint32_t *out);                 /* the game's own ground, all of it */
const uint8_t *art_rom(void);                           /* PRG, then CHR; NULL without a ROM */
void storms_turn(void);                       /* storms.c */
bool storms_active(void);
void storms_draw(uint32_t *out);
void zones_draw(uint32_t *out);
void moves_lightning(int x, int y, int reach);
uint32_t *art_load_png(const char *path, int *w, int *h);
bool reg_orig_name(uint8_t team, char *out, size_t cap);       /* an original team's name, from the cartridge */
int  reg_kana_decode(const uint8_t *marks, const uint8_t *kana, int n, char *out, size_t cap);
void art_player(uint32_t *out, int w, int h, const char *team, int member, int frame, bool right, int x, int y, int size);
uint8_t art_snap(uint32_t rgb);
void art_fielder(uint32_t *out, int side, int row, int frame, bool right, int x, int y);      /* in the match now */
void art_compositor_on(void);
void reg_windows_this_frame(void);                 /* RAM windows until the frame's end, with or without a registry team */
void team_play_frame_end(void);
/* The class the AI decision roll uses for slot `slot` (05:AB3A), with CPU
 * RAM image `ram`: the registry player's own `ai` class (mapped through
 * $AB57 like a team when the decision type uses it, `useperm`), else
 * `rom_class`. */
uint8_t team_play_ai_class(const uint8_t *ram, uint8_t slot, uint8_t rom_class, uint8_t useperm);
/* The tactic class read at 0C:8740 / 0C:974A for `side` with CPU RAM image
 * `ram`: the registry team's own numeric `tactic`, else `rom_class`. */
uint8_t team_play_tactic_class(const uint8_t *ram, uint8_t side, uint8_t rom_class);
/* The content tactic of the team on `side` (`tactic = <key>`), or NULL. */
struct EngTactic;
const struct EngTactic *reg_side_tactic(const uint8_t *ram, int side);
void team_select_report(FILE *f);
