/* field.h - where the pitch ends.
 *
 *   05:B53B  object X against the lines: $19 = 1 near / 2 far touchline, 4 left / 8 right
 *            goal line (it leans: an eighth of the way up); players are put back on it
 *
 * A content stadium can have walls on the lines instead of throw-ins, corners and goal
 * kicks: `walls = KEEP [NEAR FAR]`, how much of its speed (percent) the ball keeps and how
 * many pixels the two long walls stand inside the touchlines. A ball comes off a wall as it
 * does off the game's goalposts (0D:AB63). DESIGNED: neither game has them.
 */
#pragma once
#include "eng.h"

#define ENG_WALL_IN_MAX 0x40            /* the kickoff places and the goalmouth begin right after */

typedef struct {
    uint8_t near_line, far_line;        /* $44, and $70 of the $0170 */
    uint8_t keep;                       /* percent; 0: no walls, the ball goes out */
} EngLines;

extern const EngLines ENG_LINES;        /* the game's */

bool eng_walls_parse(const char *text, EngLines *f);
bool eng_field_test(const EngLines *f, const EngBus *b, EngRegs *r);        /* 05:B53B */
/* Everybody inside the walls: the game lets some runs go past its lines. */
void eng_walls_hold(const EngLines *f, const EngBus *b);
/* The ball was found outside with these flags: back inside. True when it hit the wall. */
bool eng_wall_bounce(const EngLines *f, const EngBus *b, uint8_t flags);
