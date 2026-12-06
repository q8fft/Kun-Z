/* length.c - pitches longer or shorter than the game's (length.h). */
#include "length.h"

#include <stdio.h>
#include <stdlib.h>

/* The two stretches of grass, each ZONE pixels long in the game. */
enum { FIRST = 256, SECOND = 544, ZONE = 224, NEAR = 255 * 256, POINT = 14 };

static int down(int a, int b) { return a >= 0 ? a / b : -((b - 1 - a) / b); }

bool eng_length_parse(const char *text, int *more)
{
    int n;
    char e;
    if (sscanf(text, "%d %c", &n, &e) != 1 || n < ENG_LENGTH_MIN || n > ENG_LENGTH_MAX) return false;
    *more = down((n - 100) * ENG_PITCH / 100 + 32, 64) * 64;            /* the grass is drawn in whole tiles */
    return true;
}

int eng_length_true(int more, int x)
{
    int zone = ZONE + more / 2;
    if (x < FIRST * 256) return x;
    if (x < (FIRST + ZONE) * 256) return FIRST * 256 + (x - FIRST * 256) * zone / ZONE;
    if (x < SECOND * 256) return x + more / 2 * 256;
    if (x < (SECOND + ZONE) * 256) return (SECOND + more / 2) * 256 + (x - SECOND * 256) * zone / ZONE;
    return x + more * 256;
}

int eng_length_game(int more, int x)
{
    int half = more / 2, zone = ZONE + half;
    if (x < FIRST * 256) return x;
    if (x < (FIRST + zone) * 256) return FIRST * 256 + (x - FIRST * 256) * ZONE / zone;
    if (x < (SECOND + half) * 256) return x - half * 256;
    if (x < (SECOND + half + zone) * 256) return SECOND * 256 + (x - (SECOND + half) * 256) * ZONE / zone;
    return x - more * 256;
}

/* Each half of a stretch begins at its end and repeats the game's grass from there. */
int eng_length_column(int more, int x)
{
    int half = more / 2, zone = ZONE + half;
    for (int i = 0, at = FIRST; i < 2; i++, at = SECOND) {
        int from = at + i * half;
        if (x < from) return x - i * half;
        if (x < from + zone / 2) return at + (x - from) % ZONE;
        if (x < from + zone) return at + ZONE - 1 - (from + zone - 1 - x) % ZONE;
    }
    return x - more;
}

int eng_frame_true(int more, const EngFrame *f, int x)
{
    if (!f || f->view == ENG_AS_GAME) return eng_length_true(more, x);
    if (f->view == ENG_AS_TRUE) return x;
    return abs(x - f->game) <= NEAR ? f->real + x - f->game : eng_length_true(more, x);
}

int eng_frame_show(int more, const EngFrame *f, int x)
{
    if (!f || f->view == ENG_AS_GAME) return eng_length_game(more, x);
    if (f->view == ENG_AS_TRUE) return x;
    int far = x - f->real, game = eng_length_game(more, x);
    if (abs(far) <= NEAR) return f->game + far;
    if (abs(game - f->game) <= NEAR) return f->game + (far < 0 ? -NEAR - 256 : NEAR + 256);       /* where the game would have it is too near */
    return game;
}

static uint16_t lo_of(int i) { return (uint16_t)(i < POINT ? 0x43 + i : 0x0167); }
static uint16_t hi_of(int i) { return (uint16_t)(i < POINT ? 0x51 + i : 0x0168); }

static int get(const EngBus *b, int i)
{
    int x = (int16_t)(eng_rd(b, lo_of(i)) | eng_rd(b, hi_of(i)) << 8) * 256;
    return i < POINT ? x + eng_rd(b, (uint16_t)(0x35 + i)) : x;
}

static void put(const EngBus *b, int i, int x)
{
    if (i < POINT) eng_wr(b, (uint16_t)(0x35 + i), (uint8_t)x);
    else x += 128;
    eng_wr(b, lo_of(i), (uint8_t)(x >> 8));
    eng_wr(b, hi_of(i), (uint8_t)(x >> 16));
}

void eng_frame_in(int more, const EngFrame *outer, EngFrame *f, const EngBus *b, EngView view, int object)
{
    f->view = view;
    if (view == ENG_ABOUT) {
        f->game = get(b, object);
        f->real = eng_frame_true(more, outer, f->game);
    }
    for (int i = 0; i <= POINT; i++) {
        f->kept[i] = get(b, i);
        put(b, i, eng_frame_show(more, f, eng_frame_true(more, outer, f->kept[i])));
        f->shown[i] = get(b, i);
    }
}

void eng_frame_out(int more, const EngFrame *outer, const EngFrame *f, const EngBus *b)
{
    for (int i = 0; i <= POINT; i++) {
        int x = get(b, i);
        put(b, i, x == f->shown[i] ? f->kept[i] : eng_frame_show(more, outer, eng_frame_true(more, f, x)));
    }
}
