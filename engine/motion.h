/* motion.h - how the ball and the players move: ports of the game's routines.
 *
 *   0D:B573  free flight: object $0034 moves by its velocity, then its climb
 *            loses the gravity of this flight ($03E2/$03EF,X)
 *   0D:B523  directed run: velocity from direction $0355,X and speed $0362,X
 *   0D:B5DD  a direction ($19) and a speed ($1A) as a velocity ($29-$2C)
 *
 * A content stadium can have its own air (gravity and wind, `EngAir`), which
 * the game does not know; with NULL the port is exactly the ROM routine.
 */
#pragma once
#include "eng.h"

typedef struct {
    uint16_t gravity;               /* share of the game's, 8.8: $0100 = the same */
    int16_t  wind_x, wind_y;        /* drift of a ball in the air, 8.8 pixels per tick */
} EngAir;

/* False (nothing changed) for an object outside the arrays. */
bool eng_free_flight(const EngAir *air, const EngBus *b, EngRegs *r);       /* 0D:B573 */
bool eng_directed_run(const EngBus *b, EngRegs *r);                         /* 0D:B523 */
void eng_direction_velocity(const EngBus *b, EngRegs *r);                   /* 0D:B5DD */
void eng_multiply(const EngBus *b, EngRegs *r);                             /* 0D:BBD0: $2D = $29 * $2B */
