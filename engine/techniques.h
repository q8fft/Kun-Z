/* techniques.h - players' own actions, defined by content files.
 *
 * The game's players run, kick, jump, charge and slide: 29 states of the machine at
 * 0C:9B75. A technique is a state of its own, run by the engine in that machine's
 * place: the player goes through the file's phases, each with a pose, a speed and
 * what it does to the others and to the ball. He starts it with SELECT, which the
 * game does not use in a match; CPU players start it by the file's `cpu` and `when`.
 * File format (decimal numbers; `#` starts a comment):
 *   key     = quake
 *   title   = Earthquake stomp      for people
 *   cost    = 6                     stamina it takes; he needs more than that
 *   wait    = 120                   ticks until he can do it again
 *   cpu     = 25                    chance in percent that a CPU player starts it, each
 *   when    = near 40               time he looks (every 16 ticks) while an opponent is
 *                                   within 40 px | ball 60: the loose ball is | carry: he
 *                                   has the ball | defend 40: the opponent with the ball is
 *   sound   = KEY                   a content sound as it starts
 *   drawing = file.png              poses of his own: a row per phase, square cells of 64
 *                                   pixels or more, shown in turn (as `frames`, content/teams)
 *   [phase]                         up to 8, in order
 *   ticks   = 12                    how long; with `land`: at least
 *   pose    = 5                     the game's animation frame, 0-41
 *   speed   = 24                    eighths of a pixel per tick, the way he goes
 *   steer   = yes                   he can turn on the way (the pad; a CPU player goes for his
 *                                   target); without it, only as the phase begins
 *   rise    = 6                     he jumps: pixels per tick as the phase begins
 *   land    = yes                   the phase lasts until he is on the ground again
 *   strike  = 40                    as it begins, opponents on their feet within 40 px
 *                                   go down...
 *   move    = bowling               ...as from this move (content/moves)
 *   pull    = 3                     a loose ball comes to him, 3 px per tick
 *   kick    = shot | pass           as it begins he kicks the ball he has (in the air: a
 *                                   volley), the pad aims as ever
 *   shot    = raijin                the special shot it is (content/shots, or an id of the
 *                                   game, 80-95); with `kick = shot`
 * content/techniques/README.md is the format's reference.
 */
#pragma once
#include "eng.h"

#define ENG_MAX_TECHNIQUES   64
#define ENG_TECHNIQUE_PHASES 8

enum { KICK_NONE, KICK_PASS, KICK_SHOT };
enum { WHEN_NEVER, WHEN_NEAR, WHEN_BALL, WHEN_CARRY, WHEN_DEFEND };

typedef struct {
    uint8_t ticks, pose, speed, rise, strike, pull;
    bool    steer, land;
    char    move_key[32];
    const struct EngMove *move;                 /* NULL: the game's own fall */
    uint8_t kick, shot;                         /* KICK_; special shot id, 0: an ordinary one */
    char    shot_key[32];
} EngTechniquePhase;

typedef struct EngTechnique {
    char    key[32], title[64], sound[32], drawing[512];
    uint8_t cost, cpu, when, range;
    uint16_t wait;
    uint8_t nphases;
    EngTechniquePhase phase[ENG_TECHNIQUE_PHASES];
} EngTechnique;

typedef struct {                                /* a player doing it */
    const EngTechnique *t;                      /* NULL: he is not */
    uint8_t  phase, tick;
    uint16_t wait;                              /* ticks until he can again */
} EngAct;

int  eng_techniques_load_dir(const char *dir);  /* all techniques loaded so far; -1: a file is wrong */
bool eng_techniques_references(void);           /* every move they name exists */
int  eng_technique_count(void);
const EngTechnique *eng_technique(int i);
int                 eng_technique_index(const EngTechnique *t);
const EngTechnique *eng_technique_by_key(const char *key);

/* Player x stands or runs, in open play, with the stamina and the rest for it. */
bool eng_technique_ready(const EngTechnique *t, const EngAct *a, const EngBus *b, int x);
/* The file's `when` holds for player x now. */
bool eng_technique_when(const EngTechnique *t, const EngBus *b, int x);
void eng_technique_start(const EngTechnique *t, EngAct *a, const EngBus *b, int x);
/* One tick of the state, instead of 0C:9B75; false: it is over (or somebody ended it)
 * and the game's machine has the player. `pad`: held buttons, or -1 for a CPU player.
 * *began: the phase that began in this tick, or NULL. */
bool eng_technique_tick(EngAct *a, const EngBus *b, int x, int pad, const EngTechniquePhase **began);
