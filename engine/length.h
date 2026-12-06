/* length.h - pitches longer or shorter than the game's.
 *
 * `length = PERCENT`: the game's own pitch is 1024 pixels long and its rules, formations and
 * zones know places on it, so those stay. The grass between each penalty area and the centre
 * circle is longer or shorter; both ends and the middle are the game's own. A place the game
 * knows (0-1023) and the one it really is at (0-width) are two names for one point:
 *
 *   while an object has its turn, whatever is near it stands at its true distance (a frame about
 *   the object), so it moves, strikes and carries the ball by the pixels it always did;
 *   distances, contacts, directions and passes see everybody at his true place.
 *
 * DESIGNED: neither game has them.
 */
#pragma once
#include "eng.h"

enum { ENG_PITCH = 1024, ENG_LENGTH_MIN = 75, ENG_LENGTH_MAX = 400, ENG_PLACES = 16 };

bool eng_length_parse(const char *text, int *more);     /* pixels more than the game's pitch, or fewer */
int  eng_length_true(int more, int x);                  /* in 1/256 pixels, both */
int  eng_length_game(int more, int x);
int  eng_length_column(int more, int x);                /* pixels: the column of the game's picture that is drawn there */

/* How places read while something runs: as the game knows them, all true, or true near one object. */
typedef enum { ENG_AS_GAME, ENG_AS_TRUE, ENG_ABOUT } EngView;
typedef struct {
    EngView view;
    int     game, real;                                 /* the object's place (ENG_ABOUT) */
    int     kept[ENG_PLACES], shown[ENG_PLACES];
} EngFrame;

int  eng_frame_true(int more, const EngFrame *f, int x);
int  eng_frame_show(int more, const EngFrame *f, int x);
/* Everybody's place, the ball's, the place aimed at and the landing point, from `outer` (NULL: the
 * game's) into `f`, and back: what did not change is put back as it was. */
void eng_frame_in(int more, const EngFrame *outer, EngFrame *f, const EngBus *b, EngView view, int object);
void eng_frame_out(int more, const EngFrame *outer, const EngFrame *f, const EngBus *b);
