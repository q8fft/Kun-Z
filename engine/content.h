/* content.h - the engine's content database.
 *
 * One set of structures holds the original game's data and added content.
 * The original pack is decoded at start from the ROM the user supplies
 * (eng_content_load_original); nothing decoded from the ROM is ever written
 * to disk or to the repository. Added content (content/ files) fills the
 * same structures; the team registry (recomp/extras/registry.c) is the first
 * loader of added content and moves here system by system.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define ENG_AI_TYPES   29      /* decision types 00-1C */
#define ENG_CLASSES    22      /* character classes: 10 Nekketsu members + 12 opponent teams */
#define ENG_ORIG_TEAMS 13
#define ENG_ORIG_SHOTS 22      /* special shots $80-$95 */
#define ENG_BALL_ANIMS 23      /* ball sprite rows of the special shots, 0D:AA6F */
#define ENG_SLOTS      6       /* match slots per side */
#define ENG_ZONE_ROWS  5       /* ball-zone rows $0141 of the formation table */
#define ENG_TACTICS    3       /* the game's tactic classes ($989C) */
#define ENG_POOL       48      /* 0C:986C: 3 groups x 4 alternative targets x 4 bytes */
#define ENG_TACTIC_BASE   0x97F4   /* 0C: the stretch the tactic routines index */
#define ENG_TACTIC_WINDOW 0x110    /* $97F4-$9903 (tactics.h) */

/* Reads byte `addr` (CPU address in $8000-$BFFF) of 8 KiB PRG bank `bank`. */
typedef uint8_t (*EngRomByte)(void *user, unsigned bank, uint16_t addr);

typedef struct {
    /* AI decision roll 05:AB00. A type's outcome table for a class starts at
     * ptr + size * class in the decision stream; the walk may read past it
     * (stream semantics), so the stream keeps everything up to the end of
     * the 8 KiB window the routine reads from. */
    struct { uint16_t ptr; uint8_t size, useperm; } ai_type[ENG_AI_TYPES];
    uint8_t  ai_team_class[ENG_ORIG_TEAMS];   /* type 00: team t -> class [t] + 9 */
    uint16_t ai_stream_base;                  /* CPU address of ai_stream[0] */
    uint16_t ai_stream_len;
    uint8_t  ai_stream[0x2000];

    /* Special shots: ball sprite rows used by 0D:A9ED (length,
     * then up to 8 sprite ids per row) and the goal points a shot turns to
     * (0D:AD00: side 0 then side 1, x lo, x hi, y lo, y hi). */
    uint8_t  ball_anim_len[ENG_BALL_ANIMS];
    uint8_t  ball_anim[ENG_BALL_ANIMS][8];
    uint8_t  goal_point[2][4];
    uint8_t  shot_speed[ENG_ORIG_SHOTS];    /* launch speed of $80+n, 0D:AB4D */

    /* Tactics: the tactic class of each team
     * (0C:989C), the ball-x threshold per class and side (0C:98C9), the
     * formation target of each slot per ball-zone row (0C:97F4: x lo, x hi,
     * y lo, y hi; x hi bit 7 = take one of four targets of pool group y lo
     * at random), the pool (0C:986C), and the kickoff x offsets of classes
     * 1-2 per slot (0C:98A9, signed). */
    uint8_t  team_tactic[ENG_ORIG_TEAMS];
    uint16_t zone_threshold[ENG_TACTICS][2];
    uint8_t  formation[ENG_SLOTS][ENG_ZONE_ROWS][4];
    uint8_t  formation_pool[ENG_POOL];
    int16_t  kickoff[ENG_TACTICS - 1][ENG_SLOTS];
    uint8_t  tactic_window[ENG_TACTIC_WINDOW];  /* the bytes as the routines read them */
    bool     loaded;
} EngContent;

/* Fill the original pack from the ROM. False if the ROM does not look like
 * the reference ROM's layout (checked by the records' own consistency). */
bool eng_content_load_original(EngContent *c, EngRomByte rom, void *user);

/* Byte of the decision stream at CPU address `addr`; false outside it. */
static inline bool eng_ai_stream_byte(const EngContent *c, uint16_t addr, uint8_t *out)
{
    if (addr < c->ai_stream_base || addr - c->ai_stream_base >= c->ai_stream_len) return false;
    *out = c->ai_stream[addr - c->ai_stream_base];
    return true;
}
