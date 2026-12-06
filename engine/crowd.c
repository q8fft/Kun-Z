/* crowd.c - sides of more than six (crowd.h). */
#include "crowd.h"
#include "length.h"

#include <stdlib.h>

enum { MIDDLE_X = 0x200, MIDDLE_Y = 0xE8, LEFT = 0x90, RIGHT = 0x370, LOW = 0x50, HIGH = 0x160,
       STEP = 3, NEAR = 10, GAIN = 48, REST = 36, PRESS = 72 };

/* Where a man belongs: from the ball's line towards the goal attacked, and from the middle. */
static const int16_t HOME[ENG_CROWD][2] = { { -190, 0 }, { 60, 80 }, { 60, -80 }, { -90, 100 }, { -90, -100 },
                                            { 170, 0 }, { -230, 70 }, { -230, -70 }, { 190, 100 }, { 190, -100 } };

static int  rd(const EngBus *b, int a) { return eng_rd(b, (uint16_t)a); }
static void wr(const EngBus *b, int a, int v) { eng_wr(b, (uint16_t)a, (uint8_t)v); }
static int  word(const EngBus *b, int lo, int hi, int x) { return (int16_t)(rd(b, lo + x) | rd(b, hi + x) << 8); }
static int  clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int  apart(int dx, int dy) { dx = abs(dx); dy = abs(dy); return dx > dy ? dx + dy / 2 : dy + dx / 2; }

static void home(const EngCrowd *c, const EngBus *b, int side, int k, bool kickoff, int *x, int *y)
{
    int way = side ? -1 : 1, ball = word(b, 0x43, 0x51, 12), more = c->more, middle = MIDDLE_X + more / 2;
    *x = clamp(middle + (ball - middle) * 3 / 4 + way * HOME[k][0] * (ENG_PITCH + more) / ENG_PITCH, LEFT, RIGHT + more);
    *y = clamp(MIDDLE_Y + HOME[k][1] + (word(b, 0x6D, 0x7B, 12) - MIDDLE_Y) / 4, LOW + c->in[0], HIGH - c->in[1]);
    if (kickoff && (*x - middle) * way > -32) *x = middle - way * (40 + 24 * k);       /* his own half */
}

static void walk(EngMan *m, int x, int y)
{
    int dx = x - m->x, dy = y - m->y;
    if (apart(dx, dy) < (m->running ? NEAR : 3 * NEAR)) { m->running = 0; return; }
    m->running++;
    if (!m->running) m->running = 1;
    if (abs(dx) > STEP) m->left = dx < 0;
    m->x = (int16_t)(m->x + clamp(dx, -STEP, STEP));
    m->y = (int16_t)(m->y + clamp(dy, -STEP, STEP));
}

/* A player of the game who may be another man from now on: on his feet, with nothing to
 * finish, nobody's captain and without the ball. */
static bool free_slot(const EngCrowd *c, const EngBus *b, int x)
{
    int state = rd(b, 0x03FC + x) & 0x7F;
    return !c->rest[x] && x % 6 != 5 && (state == 0 || state == 2 || state == 4) && !(rd(b, 0x0439 + x) & 0xC0) && rd(b, 0x032C) != x;
}

static void change(EngCrowd *c, const EngBus *b, int x, EngMan *m)
{
    EngMan old = { (int16_t)word(b, 0x43, 0x51, x), (int16_t)word(b, 0x6D, 0x7B, x), (uint8_t)rd(b, 0x0451 + x), (uint8_t)rd(b, 0x0184 + x),
                   m->row, m->full, rd(b, 0x0348 + x) >> 7 != 0, (rd(b, 0x03FC + x) & 0x7F) != 0 };
    wr(b, 0x43 + x, m->x); wr(b, 0x51 + x, m->x >> 8);
    wr(b, 0x6D + x, m->y); wr(b, 0x7B + x, m->y >> 8);
    if (m->row && c->trade(x, m)) old.member = m->member;
    else wr(b, 0x0451 + x, m->member);
    wr(b, 0x0184 + x, m->stamina);
    *m = old;
    c->rest[x] = REST;
    c->swaps++;
}

void eng_crowd_tick(EngCrowd *c, const EngBus *b)
{
    int phase = rd(b, 0x0329) & 0x7F;
    if (!c->extra) return;
    for (int x = 0; x < 12; x++) if (c->rest[x]) c->rest[x]--;
    if (phase == 0) {
        for (int i = 0; i < 2 * ENG_CROWD; i++) {
            int side = i / ENG_CROWD, k = i % ENG_CROWD, x, y, like = side * 6 + k % 5;
            if (k >= c->extra) continue;
            home(c, b, side, k, true, &x, &y);
            EngMan *m = &c->man[side][k];
            if (!c->placed) m->member = (uint8_t)rd(b, 0x0451 + like), m->stamina = m->full = (uint8_t)rd(b, 0x0184 + like), m->row = 0;
            m->x = (int16_t)x;
            m->y = (int16_t)y;
            m->left = (uint8_t)side;
            m->running = 0;
        }
        c->placed = true;
        return;
    }
    if (!c->placed) return;
    int bx = word(b, 0x43, 0x51, 12), by = word(b, 0x6D, 0x7B, 12), owner = rd(b, 0x032C), held = (rd(b, 0x0408) & 0x7F) == 3;
    for (int side = 0; side < 2; side++) {
        EngMan *best = NULL;
        int slot = -1, gain = GAIN;
        for (int k = 0; k < c->extra; k++) {
            EngMan *m = &c->man[side][k];
            int x, y, near = apart(m->x - bx, m->y - by);
            home(c, b, side, k, false, &x, &y);
            walk(m, x, y);
            if (phase != 5) continue;
            for (int i = side * 6; i < side * 6 + 5; i++) {
                if (!free_slot(c, b, i)) continue;
                int px = word(b, 0x43, 0x51, i), py = word(b, 0x6D, 0x7B, i), order = rd(b, 0x011D + i), won = 0;
                if (order >= 0x10 && order <= 0x13) {           /* on his way to a place: who is nearer to it? */
                    int tx = eng_length_true(c->more, word(b, 0x04A5, 0x04B1, i) * 256) / 256, ty = word(b, 0x04BD, 0x04C9, i);
                    won = apart(px - tx, py - ty) - apart(m->x - tx, m->y - ty);
                }
                if (near < PRESS && !(held && owner / 6 == side) && apart(px - bx, py - by) > 2 * PRESS)
                    won = 3 * GAIN + apart(px - bx, py - by) - near;        /* the ball is at his feet, and not his side's */
                if (won > gain) { gain = won; best = m; slot = i; }
            }
        }
        if (best) change(c, b, slot, best);
    }
}
