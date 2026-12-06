/* shots.h - special shots defined by content files.
 *
 * The 22 original special shots ($80-$95) are ROM code and
 * keep running as such. A content shot (content/shots/<key>.shot) gets id
 * $96 + n and is flown by this interpreter, through three owned entries the
 * recompiled machine calls for any special id:
 *   0D:AB3E  launch: $036E = the shot's speed
 *   0D:AC6F  each logic tick: the shot's current phase; returns the carry
 *            (1 = the ball holds this tick, 0 = it advances along $0361)
 *   0D:A9ED  the ball's sprite for the tick
 * What the ball does to the players it touches is the file's [hit] and
 * [keeper] sections (below; the game's own handling when they are absent).
 * Everything else the game does with a special ball (the launch sound, goals,
 * the pitch clamp) applies as it does to the originals, because they test
 * bit 7 of $017F only.
 *
 * File format (hex numbers; `#` starts a comment):
 *   key    = raijin            file id; teams name it in `shot = raijin`
 *   title  = Raijin Drive      for people
 *   base   = 84                start from an original shot: its speed and sprite row
 *   speed  = 40                launch speed ($036E): speed/8 px per tick
 *   sprite = 00                ball sprite row 00-16 of the original shots
 *   [phase 1] .. [phase 8]     run in order; a shot starts in phase 1
 *   sprite = 10                optional sprite row for this phase
 *   start  = vz 0600 g 00C0 count 00     set on entering the phase; also
 *                              vx V (forward), vy V, vy_in V (to the middle of
 *                              the pitch)
 *   dir    = forward           each tick: straight ahead for the last player who
 *                              touched the ball (as the game: a knocked opponent
 *                              sends the shot back)
 *   flip   = SHIFT             mirror the sprite while bit SHIFT of the counter is clear
 *   move   = yes | no          advance along the direction (C=0) or hold (C=1)
 *   wave   = y|z SHIFT PIXELS  field += ((count >> SHIFT) & 1) ? -PIXELS : +PIXELS
 *   add    = y|z|x SPEED       field += SPEED (signed, 1/256 px; e.g. -0080)
 *   fly    = yes               y += vy; x += vx
 *   bend   = x|y SPEED         vx (forward) or vy += SPEED
 *   fall   = yes               z += vz; vz -= g  (vz, g signed 1/256 px)
 *   count  = up | down | keep  the phase counter ($0190), each tick
 *   until  = count N | z_above N | z_ground | end_zone | never
 *   then   = phase N | aim T | speed +N | dir D | count N | sound N | hold | move
 *            aim T turns the ball toward T, with the game's own aim (0D:B3AB):
 *            goal = the opponents' goal (also written aim_goal); mate = the
 *            nearest team-mate of whoever touched the ball last ($032C), not
 *            himself nor his keeper; foe = the nearest opponent but the keeper;
 *            keeper = the opponents' keeper. Nearest: to the ball, in pixels
 *            (dx*dx + dy*dy), the lower slot on a tie; slots 0-5 one side,
 *            6-11 the other, keepers 5 and 11.
 * Lines run in the order: start (once), add/wave/fall in file order, count,
 * then the `until` test. When it passes, `then` runs its actions in a fixed
 * order whatever the order written: count, dir, aim, speed, phase (with
 * the new phase's start), and its hold/move (if any) replaces the phase's
 * `move` for that tick. content/shots/README.md is the format's reference.
 *
 * Players the ball touches in flight (bank 09's contact code;
 * the defaults are the game's handling of every special shot):
 *   [hit]
 *   player = knock | through   knock: the player falls (state $0B; $0A for a
 *                              player in an action state $12 and up, 09:BA94);
 *                              through: the ball passes him untouched
 *   ball   = continue | stop   continue: the shot flies on; stop: the player
 *                              meets it as an ordinary shot (the flight ends,
 *                              the ball drops loose)
 *   launch = 4                 a knocked player's rise: the game's base vz for
 *                              his fall (table 0D:A25F) times N (the game: 4)
 *   push   = 1                 his knock-back: the base vx times N (the game: 1)
 *   [keeper]
 *   save   = roll | always | never   the keeper's roll on a special ball
 *                              (decision types $19 and $1A of 05:AB00): roll as
 *                              the game; always: he gets to try the catch, as
 *                              for an ordinary ball; never: he is beaten
 */
#pragma once
#include "content.h"
#include "eng.h"

#define ENG_SHOT_FIRST_ID  0x96
#define ENG_MAX_SHOTS      32
#define ENG_SHOT_PHASES    8
#define ENG_SHOT_OPS       8

typedef enum { OP_WAVE, OP_ADD, OP_FALL, OP_FLY, OP_BEND } EngShotOpKind;
typedef enum { F_X, F_Y, F_Z } EngField;
typedef struct { uint8_t kind, field, shift; int16_t value; } EngShotOp;

typedef enum { UNTIL_NEVER, UNTIL_COUNT, UNTIL_Z_ABOVE, UNTIL_Z_GROUND, UNTIL_END_ZONE } EngUntil;
enum { THEN_PHASE = 1, THEN_AIM = 2, THEN_SPEED = 4, THEN_DIR = 8, THEN_COUNT = 16, THEN_HOLD = 32, THEN_MOVE = 64, THEN_SOUND = 128 };

typedef struct {
    bool     used;
    int16_t  sprite;                    /* -1: the shot's */
    int8_t   flip;                      /* -1: never; n: mirrored while bit n of the counter is clear */
    bool     start_vz, start_g, start_count, start_vx, start_vy, vy_in, forward;
    int16_t  vz, g, vx, vy;
    uint8_t  count0;
    bool     move;
    EngShotOp op[ENG_SHOT_OPS];
    uint8_t  nops;
    int8_t   count_step;                /* +1, -1, 0 */
    uint8_t  until;
    uint8_t  until_value;
    uint8_t  then;                      /* THEN_ bits */
    uint8_t  then_phase, then_dir, then_count, then_sound, then_aim;   /* then_aim: ENG_SHOT_AIM_ */
    int8_t   then_speed;
} EngShotPhase;

enum { ENG_SHOT_AIM_GOAL, ENG_SHOT_AIM_MATE, ENG_SHOT_AIM_FOE, ENG_SHOT_AIM_KEEPER };
enum { ENG_HIT_KNOCK, ENG_HIT_THROUGH };
enum { ENG_BALL_CONTINUE, ENG_BALL_STOP };
enum { ENG_SAVE_ROLL, ENG_SAVE_ALWAYS, ENG_SAVE_NEVER };
#define ENG_HIT_MAX_SCALE 8

typedef struct {
    uint8_t  player, ball, save;        /* ENG_HIT_, ENG_BALL_, ENG_SAVE_ */
    uint8_t  launch, push;              /* 0..ENG_HIT_MAX_SCALE; the game: 4, 1 */
} EngShotHit;

typedef struct {
    char     key[32], title[96];
    uint8_t  id;                        /* $96 + index */
    uint8_t  base;                      /* original shot whose speed and sprite row it starts from, or 0 */
    uint8_t  speed, sprite;
    bool     has_speed, has_sprite;
    EngShotPhase phase[ENG_SHOT_PHASES];
    EngShotHit hit;
    char     sound[32], hit_sound[32];  /* content sounds (music.h) for the launch and a knock, or "" */
} EngShot;

/* True when the shot's [hit] and [keeper] are the game's own handling. */
bool           eng_shot_hit_is_game(const EngShot *s);
/* The tail of the knock-down set-up (0D:A243) for player X knocked by this
 * shot: $0394/$03A1 (vx) and $03C8/$03D5 (vz) hold the base velocities of
 * his fall; scale them by push and launch (signed, clamped to 16 bits) and
 * clear the special-ball mark ($0445 bit 4) the ROM would have used for x4. */
void           eng_shot_knock(const EngShot *s, const EngBus *b, uint8_t x);
/* The keeper's roll result ($017E after 0F:C066; nonzero = beaten) as the
 * shot's [keeper] has it. */
uint8_t        eng_shot_keeper(const EngShot *s, uint8_t rolled);

/* Load every DIR/*.shot (sorted by key). Returns the number loaded; errors
 * go to stderr and skip the file. */
int            eng_shots_load_dir(const char *dir);
/* Load one file now, in place of the loaded shot with its key or as a new one; NULL (and
 * nothing changed) if it is not understood or there is no room. */
const EngShot *eng_shot_put(const char *path);
int            eng_shot_count(void);
const EngShot *eng_shot_by_id(uint8_t id);       /* NULL unless a content shot */
const EngShot *eng_shot_by_key(const char *key);
const EngShot *eng_shot(int index);

/* The host's part of a shot: aim (slot 13 already holds the point aimed at;
 * return the angle from the ball to it, the original 0D:B3AB) and play one of
 * the game's sounds (0F:FA70). `aimed`, if set, is told what an aim chose
 * (ENG_SHOT_AIM_ kind; the slot aimed at, or 12 for the goal): traces only. */
typedef struct {
    uint8_t (*aim)(void *user);
    void    (*sound)(void *user, uint8_t id);
    void     *user;
    void    (*aimed)(void *user, uint8_t kind, uint8_t slot);
} EngShotHost;

/* The slot `aim` with this ENG_SHOT_AIM_ kind would turn the ball to, from the
 * machine's present state; 12 for the goal. */
uint8_t        eng_shot_target(uint8_t kind, const EngBus *b);

/* 0D:AB3E for a content shot. */
void eng_shot_launch(const EngShot *s, const EngContent *c, const EngBus *b);
/* 0D:AC6F for a content shot: one logic tick; returns the carry. */
bool eng_shot_tick(const EngShot *s, const EngContent *c, const EngBus *b, const EngShotHost *host);
/* 0D:A9ED for a content shot (A = $017F at entry, as the original's). */
void eng_shot_sprite(const EngShot *s, const EngContent *c, const EngBus *b);
