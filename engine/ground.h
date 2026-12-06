/* ground.h - the pitch: physics and hazards of the ground ($0507), as data.
 *
 * Every gameplay reader of the ground id $0507 indexes a
 * small ROM table or compares it with a constant:
 *
 *   0C:9DE1  slide entry: on ground 4 (ice) a player starting a run or a
 *            slide ($03FC state $0C or $09) gets speed $40       -> slide
 *   0C:9E05  player slide decay: $0362,X -= $9E2C[g], floor 0   -> player_decay
 *   0D:A67B  ball speed decay: $036E -= $A6A1[g], floor 0       -> ball_decay
 *   0D:A716  ball vx friction, 0D:A756 vy friction: |v| -= the word at
 *            $A796[2g + $19] ($19 = 0 on landing or impact, $0C rolling) -> impact/roll
 *   0D:A7AE  bounce: vz = -vz - $A7F3[2g] (16 bits), capped     -> bounce
 *   0D:A2FA  ice kick: speed += 2 x on ground 4                 -> slide
 *   05:B3BA  stones: on ground 5, object $0034 against the list $B4A8
 *            (x hi | wide flag, x lo, y hi, y lo; $FF ends it)  -> stones
 *
 * The ports read those tables through one window (EngGroundWindow) indexed
 * exactly as the 6502 code indexes them, so an original ground runs on the
 * ROM's window and a content stadium on a copy with its values in place of
 * its base ground's (shadow-checked on original content).
 * The look (palette `0E:D0B2`, map `0E:C8A6`, ambient script `06:8067`)
 * stays the base ground's.
 *
 * Content: content/stadiums/<key>.stadium (format in content/stadiums/README.md).
 */
#pragma once
#include "content.h"
#include "eng.h"
#include "motion.h"
#include "weather.h"
#include "zones.h"
#include "field.h"
#include "goal.h"
#include "length.h"

#define ENG_GROUNDS     6
#define ENG_STONES_MAX  63          /* records before the $FF the 8-bit index can reach */

typedef struct {
    uint8_t player_decay[ENG_GROUNDS];      /* 0C:9E2C */
    uint8_t ball_decay[ENG_GROUNDS];        /* 0D:A6A1 */
    uint8_t friction[4 * ENG_GROUNDS];      /* 0D:A796: impact words ($19 = 0), then rolling words ($A7A2) */
    uint8_t bounce[2 * ENG_GROUNDS];        /* 0D:A7F3 */
    uint8_t slide_ground;                   /* 0C:9DEE / 0D:A2FD CMP #$04 */
    uint8_t slide_speed;                    /* 0C:9DFF LDA #$40 */
    uint8_t stones_ground;                  /* 05:B3BD CMP #$05 */
    uint8_t stones[4 * (ENG_STONES_MAX + 1)];   /* 05:B4A8, $FF-terminated */
} EngGroundWindow;

/* The ROM's window, read from the cartridge (bank, CPU address). */
bool eng_ground_window_original(EngRomByte rom, void *user, EngGroundWindow *w);

/* A ROM subroutine a port must call (the stone hit's sound request 0E:C006
 * with A = $41): the callee runs it on the machine the port runs on and
 * updates r (A, flags, S as the callee leaves them). */
typedef void (*EngCallRom)(void *user, uint16_t addr, EngRegs *r);

/* Ports; registers at entry as the machine has them, at exit as at RTS.
 * Each returns false (nothing changed) when the ROM would index past a
 * table ($0507 > 5): the caller runs the ROM routine instead. */
bool eng_ground_slide(const EngGroundWindow *w, const EngBus *b, EngRegs *r);           /* 0C:9DE1 */
bool eng_ground_player_decay(const EngGroundWindow *w, const EngBus *b, EngRegs *r);    /* 0C:9E05 */
bool eng_ground_friction(const EngGroundWindow *w, const EngBus *b, EngRegs *r, bool vy);/* 0D:A716 / A756 */
bool eng_ground_bounce(const EngGroundWindow *w, const EngBus *b, EngRegs *r);          /* 0D:A7AE */
bool eng_ground_stones(const EngGroundWindow *w, const EngBus *b, EngRegs *r, EngCallRom call, void *user); /* 05:B3BA */

/* ---- content stadiums ---------------------------------------------------- */

typedef struct EngStadium {
    char     key[32];
    char     title[96];
    char     music[32];                     /* song for matches on it (music.h), or "" */
    uint8_t  base;                          /* original ground for the look and values not given */
    char     pitch[512];                    /* PNG of the ground (recomp/extras/stadium_art.c), or "" */
    bool     has_palette;
    uint8_t  palette[8];                    /* backdrop, sub-palette 1 colours, backdrop, sub-palette 2 colours */
    bool     has_air;
    EngWeather weather;                     /* storms (weather.h) */
    int      nzones;
    EngZone  zone[ENG_MAX_ZONES];           /* ground that does something (zones.h) */
    EngLines field;                         /* walls (field.h) */
    EngGoal  goal;                          /* goals of another size (goal.h) */
    int      more;                          /* a longer pitch, or a shorter one (length.h) */
    EngAir   air;                           /* gravity and wind (motion.h) */
    bool     has_player_decay, has_ball_decay, has_impact, has_roll, has_bounce, has_slide, has_stones;
    uint8_t  player_decay, ball_decay;
    uint16_t impact, roll, bounce;
    bool     slide;
    uint8_t  slide_speed;
    int      nstones;
    uint8_t  stone[ENG_STONES_MAX][4];      /* as the ROM stores them */
    EngGroundWindow window;                 /* built by eng_stadiums_bind */
} EngStadium;

int  eng_stadiums_load_dir(const char *dir);
int  eng_stadium_count(void);
const EngStadium *eng_stadium_at(int i);
const EngStadium *eng_stadium_by_key(const char *key);
/* Build every stadium's window over the ROM's (values not given are the base
 * ground's; `stones = none` empties the list). */
void eng_stadiums_bind(const EngGroundWindow *rom);
