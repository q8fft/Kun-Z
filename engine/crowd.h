/* crowd.h - sides of more than six: `players = 7-16` of a rules file.
 *
 * The game has room for six players a side, and a screen that shows a quarter of the
 * pitch. The engine keeps the others itself: each has a place of his own that moves with
 * the ball, and runs there. When one of them stands better for what the game wants of one
 * of its six, the two change places in the game's memory, where they are: nobody moves,
 * and the game goes on with the nearer man.
 */
#pragma once
#include "eng.h"

#define ENG_CROWD 10                    /* a side */

typedef struct {
    int16_t x, y;                       /* pitch pixels */
    uint8_t member, stamina;            /* $0451, $0184 of the game's slot */
    uint8_t row, full;                  /* the host's: who he is, when not a row of the lineup; stamina at the start */
    uint8_t left, running;
} EngMan;

typedef struct {
    uint8_t extra;                      /* men of each side, 0: none */
    int     more;                       /* a pitch of another length (length.h); places are true ones */
    int     in[2];                      /* walls: this much inside the touchlines, near and far */
    bool    placed;
    uint8_t rest[12];                   /* ticks before a slot may change again */
    EngMan  man[2][ENG_CROWD];
    bool  (*trade)(int slot, EngMan *m);        /* they change names the host's way; false: their rows */
    unsigned long swaps;
} EngCrowd;

/* One logic tick of a match. */
void eng_crowd_tick(EngCrowd *c, const EngBus *b);
