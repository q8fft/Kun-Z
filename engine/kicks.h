/* kicks.h - how a kicked ball leaves the player: ports of the game's passes, and
 * players' own kicks from content files.
 *
 *   0D:B3AB  the direction from object $0034 to object A
 *   0D:B24C  where a pass of player X goes: at his receiver $0129,X, or some way
 *            ahead of him when he runs
 *   0D:B1DD  does it go along the ground (carry clear) or through the air?
 *   0D:B680  the flight that lands there: time, speeds and climb
 *
 * With a NULL kick the ports are exactly the ROM routines. A team file gives a
 * player his own with `kick = KEY`; content/kicks/README.md is the format's
 * reference. What a file leaves out stays as the game has it.
 */
#pragma once
#include "content.h"
#include "eng.h"

#define ENG_MAX_KICKS 64

typedef enum { ENG_PASS_GAME, ENG_PASS_GROUND, ENG_PASS_AIR } EngPassWay;
typedef enum { ENG_AIM_GOAL, ENG_AIM_KEEPER, ENG_AIM_OPPONENT } EngAim;

typedef struct EngKick {
    char       key[32], title[64];
    EngPassWay way;
    EngAim     aim;                             /* of his ordinary and special shots */
    uint16_t   speed, roll, gravity, lead;      /* percent of the game's */
    uint8_t    loft;                            /* ticks in the air beyond what the way takes (the game: 16) */
} EngKick;

int            eng_kicks_load_dir(const char *dir);     /* all kicks loaded so far; -1: a file is wrong */
const EngKick *eng_kick_by_key(const char *key);

/* 0D:B2E0: the way ahead of a runner, by his direction; the bytes the code can read. */
typedef struct { uint8_t ahead[0x24]; } EngKickWindow;
bool eng_kick_window_original(EngRomByte rom, void *user, EngKickWindow *w);

/* Ports. False (nothing changed): an object or a ball state the game does not use here. */
bool eng_direction_to(const EngBus *b, EngRegs *r);
bool eng_pass_target(const EngKickWindow *w, const EngKick *k, const EngBus *b, EngRegs *r);
bool eng_pass_way(const EngKick *k, const EngBus *b, EngRegs *r);
bool eng_pass_flight(const EngKick *k, bool far, const EngBus *b, EngRegs *r);

/* The object player x shoots at, or -1: the goal, as the game aims. */
int     eng_kick_aim(const EngKick *k, const EngBus *b, int x);
uint8_t eng_percent(uint8_t v, unsigned percent);       /* 1 to 255 */
