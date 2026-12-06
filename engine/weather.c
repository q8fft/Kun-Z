/* weather.c - storms (weather.h). */
#include "weather.h"

#include <stdlib.h>

enum { BALL = 12, TICKS = 18, LOW = 0x46, HIGH = 0x16F };       /* ticks a second; the touchlines */

/* Pixels per tick / 256 by distance, 32 pixels a band: on the ground; in the air, or the ball. */
static const uint16_t PULL[4][2] = { { 0x100, 0x40 }, { 0xC0, 0x30 }, { 0xA0, 0x20 }, { 0x80, 0x10 } };

static int  rd(const EngBus *b, int a) { return eng_rd(b, (uint16_t)a); }
static int  pos(const EngBus *b, int lo, int hi, int x) { return (int16_t)(rd(b, lo + x) | rd(b, hi + x) << 8); }
static void put(const EngBus *b, int lo, int hi, int x, int v) { eng_wr(b, (uint16_t)(lo + x), (uint8_t)v); eng_wr(b, (uint16_t)(hi + x), (uint8_t)(v >> 8)); }

static unsigned rnd(EngStorm *s)
{
    s->seed = s->seed * 1664525u + 1013904223u;
    return s->seed >> 16;
}

static void pull(EngStorm *s, const EngBus *b, int i)
{
    static const int AXIS[2][2] = { { 0x43, 0x51 }, { 0x6D, 0x7B } };
    int d[2];
    for (int a = 0; a < 2; a++) d[a] = (a ? s->y : s->x) - pos(b, AXIS[a][0], AXIS[a][1], i);
    int far = abs(d[0]) > abs(d[1]) ? abs(d[0]) : abs(d[1]);
    if (far >= TORNADO_REACH) return;
    bool light = i == BALL || rd(b, 0x0439 + i) & 0x80;
    for (int a = 0; a < 2; a++) {
        if (!d[a]) continue;
        int go = (s->rest[i][a] += d[a] > 0 ? PULL[far / 32][light] : -PULL[far / 32][light]) / 256;
        s->rest[i][a] -= go * 256;
        if (go) put(b, AXIS[a][0], AXIS[a][1], i, pos(b, AXIS[a][0], AXIS[a][1], i) + go);
    }
}

static bool comes(EngStorm *s, uint8_t seconds) { return seconds && rnd(s) % (unsigned)(seconds * TICKS) == 0; }

bool eng_storm_tick(const EngWeather *w, EngStorm *s, const EngBus *b)
{
    if ((rd(b, 0x0329) & 0x7F) != 5) { s->kind = STORM_NONE; return false; }    /* only while the ball is in play */
    int cx = rd(b, 0xD5) | rd(b, 0xD6) << 8, cy = rd(b, 0xD7) | rd(b, 0xD8) << 8;
    if (!s->kind) {
        if (comes(s, w->tornado)) {
            *s = (EngStorm){ .kind = STORM_TORNADO, .seed = s->seed };
            s->x = cx + (int)(rnd(s) & 0xBF);
            s->y = cy + (int)(rnd(s) & 0xFF);
            s->vx = rnd(s) & 1 ? 1 : -1;
            s->vy = rnd(s) & 1 ? 2 : -2;
        } else if (comes(s, w->lightning)) {
            static const uint8_t PLACE[8][2] = { { 0x70, 0x68 }, { 0x70, 0x68 }, { 0x30, 0x98 }, { 0xB0, 0x98 },
                                                 { 0x30, 0x38 }, { 0xB0, 0x38 }, { 0x30, 0x98 }, { 0xB0, 0x98 } };
            unsigned p = rnd(s) & 7;
            *s = (EngStorm){ .kind = STORM_BOLT, .seed = s->seed, .x = cx + PLACE[p][0], .y = cy + PLACE[p][1] };
        }
        return false;
    }
    s->tick++;
    if (s->kind == STORM_BOLT) {
        if (s->tick >= BOLT_TICKS) s->kind = STORM_NONE;
        return s->tick == BOLT_WARNING;
    }
    s->x += s->vx;
    s->y += s->vy;
    if (s->y < LOW)  { s->y = LOW;  s->vy = -s->vy; }
    if (s->y > HIGH) { s->y = HIGH; s->vy = -s->vy; }
    if (s->tick >= TORNADO_TICKS || s->x < 0 || s->x >= 0x400) { s->kind = STORM_NONE; return false; }
    int ball = rd(b, 0x0408) & 0x7F;
    for (int i = 0; i < BALL + (ball == 5 || ball == 6); i++) pull(s, b, i);        /* a ball at somebody's feet goes with him */
    return false;
}
