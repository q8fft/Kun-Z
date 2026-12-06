/* scene.h - stories told by content files (content/scenes/README.md).
 *
 * A scene is a list of moments, shown one after another. A moment says who is on
 * the picture, what they do and where, for how long, and what is said and heard.
 * This file only reads them; recomp/extras/scenes.c shows them.
 *
 * The game's own stories (studio/originals.js) are told in the same words; for them
 * a step can move by the game's rule (`by`), a pose can have its own length, a
 * moment can hold sounds and words at given frames, and an actor can come and go
 * within a moment (`from`, `until`).
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { ENG_MAX_SCENES = 256, ENG_SCENE_MOMENTS = 256, ENG_MOMENT_ACTORS = 24, ENG_ACTOR_POSES = 64, ENG_ACTOR_STEPS = 4096,
       ENG_MOMENT_CUES = 1024, ENG_WORDS = 512 };

typedef struct {                            /* one thing after another that an actor does */
    unsigned frames;
    float    x, y;                          /* where he is at its end */
    uint8_t  pose[ENG_ACTOR_POSES], hold[ENG_ACTOR_POSES], nposes, every;    /* his pictures in turn, each for hold[i] frames, or every */
    bool     right;
    bool     by;                            /* moves by the game's rule: after t+1 frames, (t+1) * num / den dots, whole */
    int16_t  num[2];
    uint8_t  den[2];
    uint8_t  per;                           /* it moves on every per-th frame, the first at once (0, 1: every frame) */
    uint16_t after;                         /* as if it had moved so many times before */
    char     sound[32];                     /* as it begins */
} EngStep;

typedef struct {
    char    picture[256];                   /* a PNG, or "": a player of a team */
    char    team[32];                       /* registry key, or an original team 00-0C (hex) */
    uint8_t member;                         /* 1.. */
    float   x, y, to_x, to_y;               /* NES pixels: a picture's top left corner, a player's soles */
    float   size;
    uint8_t steps;                          /* pictures side by side in the file, shown in turn */
    uint8_t pose[ENG_ACTOR_POSES], nposes;  /* the game's animation frames, in turn */
    uint8_t every;                          /* frames for each of them */
    bool    right;                          /* looks right */
    EngStep *step;                          /* what he does, one after another; none: he goes to to_x, to_y all the time */
    int      nsteps;
    bool     loop;                          /* and again from the first */
    uint8_t  on;                            /* goes on with what this actor (1..) of the moment before was doing, 0 none */
    unsigned from, until;                   /* seen from this frame of the moment, and before that one (0: to the end) */
} EngActor;

typedef struct { unsigned frame; char key[32]; } EngCue;               /* a sound at a frame of the moment */
typedef struct { unsigned frame; char *text; } EngWords;               /* words from a frame on: {/} a new line, {N} N frames' pause */

typedef struct {
    float    time;                          /* seconds */
    bool     wait;                          /* then until a button */
    bool     forever;                       /* `wait = forever`: no button ends it (the game's last story halts for good) */
    bool     fade_in, fade_out;
    bool     fade_game;                     /* as the game fades: the colours' brightness in steps of two frames */
    uint8_t  fade;                          /* frames */
    uint8_t  shake;                         /* pixels */
    uint32_t colour;                        /* behind everything */
    uint32_t ink[8];                        /* of the words in the game's letters, 0xRRGGBB | 1 << 24, each from ink_from[i]; */
    unsigned ink_from[8];                   /* none: white */
    uint8_t  ninks;
    char     say[512];                      /* UTF-8, '\n' between lines */
    char     caption[128];                  /* above, in the middle */
    char     music[32], sound[32];          /* content keys or the game's ids (hex); music "none" */
    int      nactors;
    EngActor actor[ENG_MOMENT_ACTORS];
    EngCue  *cue;                           /* sounds at frames */
    int      ncues;
    EngWords *words;                        /* words at frames, each in place of the ones before */
    int      nwords;
} EngMoment;

typedef struct EngScene {
    char       key[32], title[96], font[64];
    uint8_t    detail;                      /* picture pixels per NES pixel, 1-4 */
    uint8_t    letters;                     /* words are written, a letter every so many frames; 0 at once */
    int        letter_sound;                /* the sound each letter makes (the game's id), or -1: none */
    bool       grid;                        /* everybody moves by whole NES pixels */
    int        replaces;                    /* the game's own story it is told in place of (00-2B), or -1 */
    int        nmoments;
    EngMoment *moment;
} EngScene;

int             eng_scenes_load_dir(const char *dir);       /* how many are loaded, or -1 */
const EngScene *eng_scene_at(int i);                        /* NULL past the last */
const EngScene *eng_scene_by_key(const char *key);
const EngScene *eng_scene_replacing(int id);
long            eng_step_gone(const EngStep *s, int axis, unsigned long n);  /* a step `by`: dots gone after n of its frames */                /* the loaded one told in place of the game's story `id`, or NULL */
