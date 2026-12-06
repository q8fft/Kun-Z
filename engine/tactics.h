/* tactics.h - team tactics: the zone flag (0C:8737) and the formation target
 * (0C:96D9), with their tables as data.
 *
 * Both routines read one stretch of bank 0C:
 *
 *   $97F4  formation: 6 slots x 5 ball-zone rows x { x lo, x hi, y lo, y hi }
 *          (x hi bit 7: take one of four targets of pool group y lo)
 *   $986C  pool: 3 groups x 4 targets x 4 bytes
 *   $989C  tactic class 0-2 per team
 *   $98A9  kickoff x offsets of classes 1-2 (16-byte stride, 6 signed words)
 *   $98C9  ball-x threshold per class and side (16 bits)
 *
 * The ports read that stretch as a window (EngTacticWindow) indexed exactly as
 * the 6502 code indexes it, so an original team runs on the ROM's window and
 * a content tactic on a copy with its own values in place: one code path,
 * shadow-verified against the ROM on original content.
 *
 * Content: content/tactics/<key>.tactic (format in content/tactics/README.md).
 */
#pragma once
#include "content.h"
#include "eng.h"

typedef struct { uint8_t b[ENG_TACTIC_WINDOW]; } EngTacticWindow;

/* The ROM's window (from the original pack). */
void eng_tactic_window_original(const EngContent *c, EngTacticWindow *w);

/* The class read from $989C,Y for `side` (0/1), as the machine uses it: the
 * registry's substitution sites 0C:8740 and 0C:974A sit right after that
 * load. NULL: the window's value. */
typedef uint8_t (*EngTacticClass)(void *user, uint8_t side, uint8_t window_class);

/* 0C:8737 with the machine's registers at entry ($19 = defending side):
 * $1A = 1 when the ball is in the side's zone; RAM and registers as at RTS. */
void eng_zone_flag(const EngTacticWindow *w, const EngBus *b, EngRegs *r, EngTacticClass k, void *user);

/* 0C:96D9 for slot $0034: the slot's formation target ($04A5/$04B1 x,
 * $04BD/$04C9 y) from the window, kickoff offset at a restart ($011D = $12),
 * mirrored for side 2 (x -> $400 - x), plus the game's random jitter
 * (0F:FEA9, 2-3 calls). */
void eng_formation_target(const EngTacticWindow *w, const EngBus *b, EngRegs *r, EngTacticClass k, void *user);

/* ---- content tactics ---------------------------------------------------- */

/* A role: where a slot goes while the ball is in its rows, instead of the
 * formation target. The game has none; the target is renewed on every tick. */
typedef enum { ENG_ROLE_NONE, ENG_ROLE_MARK, ENG_ROLE_BALL } EngRoleKind;
typedef struct {
    uint8_t kind, opponent;                         /* mark: opponent slot 0-5 */
    int16_t dx, dy;                                 /* pixels, dx towards the goal attacked */
    uint8_t first_row, last_row;
} EngRole;

typedef struct EngTactic {
    char     key[32];
    char     title[96];
    uint8_t  base;                                  /* original class the rest comes from */
    bool     has_zone, has_formation, has_kickoff;
    bool     has_pool[3];
    uint16_t zone[2];                               /* ball-x thresholds, side 1 / side 2 */
    uint8_t  formation[ENG_SLOTS][ENG_ZONE_ROWS][4];
    uint8_t  pool[ENG_POOL];
    int16_t  kickoff[ENG_SLOTS];
    bool     has_roles;
    EngRole  role[ENG_SLOTS];
    EngTacticWindow window;                         /* built by eng_tactics_bind */
} EngTactic;

/* The place match slot 0-11's role sends it to now (pitch coordinates, kept on
 * the field), from the live object positions. False: no role in this row. */
bool eng_role_target(const EngTactic *t, const uint8_t *ram, int slot, int *x, int *y);

/* Load content/tactics/*.tactic; returns the number loaded so far. */
int  eng_tactics_load_dir(const char *dir);
int  eng_tactics_count(void);
const EngTactic *eng_tactic(int index);
const EngTactic *eng_tactic_by_key(const char *key);
/* Build every tactic's window over the original pack: values a file does not
 * give are those of its base class (the formation and pool are shared by all
 * classes in the ROM). Every team reads as one class in the window: the base,
 * or class 1 for a base-0 file that gives kickoff offsets (class 0 has none). */
void eng_tactics_bind(const EngContent *c);
