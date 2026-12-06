/* ball.h - what the ball does this tick: the state machine 0D:A44C, whose
 * state is $0408 (bit 7 = the state has begun).
 *
 *   0 placed   1 free      2 a keeper holds it   3 at a player's feet
 *   4 rolling  5 bouncing  6 a pass in the air   7 thrown by a player
 *   8, 9 a shot: flown by the shots' own code (shots.h), not here
 *
 * The port does what the ROM does. A content ball (`EngBall`, the format is in
 * content/balls/README.md) changes the ground and the air it meets instead.
 */
#pragma once
#include "eng.h"
#include "ground.h"

#define ENG_BALL_CARRY 32

typedef struct {
    const EngGroundWindow *ground;
    uint8_t carry[ENG_BALL_CARRY];      /* 0D:A587: where the holder has it, by pose and side (words) */
    uint8_t toss[4];                    /* 0D:A8E9: where a throw leaves him */
} EngBallWindow;

bool eng_ball_window_original(EngRomByte rom, void *user, const EngGroundWindow *ground, EngBallWindow *w);

/* False (the caller runs the ROM) for a shot, a state or an owner outside the
 * game's, or a ground outside its six. `call` runs the two ROM routines the
 * machine needs: the aim 0D:B680 and a sound request 0F:FA70. */
bool eng_ball_turn(const EngBallWindow *w, const EngBus *b, EngRegs *r, EngCallRom call, void *user);

/* ---- content balls --------------------------------------------------------- */

#define ENG_MAX_BALLS 32

typedef struct EngBall {
    char     key[32], title[96];
    uint16_t weight, bounce, roll;      /* percent of the game's */
    char     drawing[512];              /* a row of 4 square cells, as it turns; or "" */
} EngBall;

int            eng_balls_load_dir(const char *dir);             /* -1: a file is wrong */
const EngBall *eng_ball_at(int i);
const EngBall *eng_ball_by_key(const char *key);
/* Pitch and air as this ball meets them. */
void           eng_ball_on(const EngBall *ball, EngStadium *s);
