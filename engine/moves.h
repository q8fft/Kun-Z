/* moves.h - players' own tackles, defined by content files.
 *
 * The game has one shoulder charge (player state $1A) and one slide ($1B), the
 * same for everyone (09:BCA2 tests them against the opponents, 09:BE0F decides
 * the outcome). A team file gives a player his own with
 * `charge = KEY` or `slide = KEY`; content/moves/<key>.move says what it does.
 * File format (decimal numbers; `#` starts a comment), every key optional but
 * the first; what is absent stays as the game has it:
 *   key    = bulldozer
 *   title  = Bulldozer Charge      for people
 *   damage = 12        stamina the victim loses (the game: charge 6, slide 3)
 *   fall   = always    the victim always goes down, and a charger never loses the
 *                      clash (the game: the weaker player falls from a charge, a
 *                      slide only trips a player with stamina left)
 *   launch = 4         how high a falling victim flies: the game's rise times N
 *   push   = 3         how far: the game's knock-back times N
 *   topple = yes       the flying victim knocks down every other field player he
 *                      hits, who do the same
 *   sound  = KEY       a content sound in place of the game's hit sound
 * content/moves/README.md is the format's reference.
 */
#pragma once
#include "eng.h"

#define ENG_MAX_MOVES 64

typedef struct EngMove {
    char key[32], title[64], sound[32];
    bool has_damage, fall_always, topple;
    uint8_t damage, launch, push;               /* launch, push: 1 = the game's */
} EngMove;

int            eng_moves_load_dir(const char *dir);     /* all moves loaded so far; -1: a file is wrong */
int            eng_move_count(void);
const EngMove *eng_move(int i);
const EngMove *eng_move_by_key(const char *key);
/* A 16-bit signed speed times n, kept in range. */
int16_t        eng_move_scale(int16_t v, uint8_t n);
