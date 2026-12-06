/* zones.c - what a stadium's zones do (zones.h). */
#include "zones.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BALL = 12, STRIDE = 12 };        /* farther in a tick: he was put there (a kickoff, an exchange) */
static const int AXIS[2][2] = { { 0x43, 0x51 }, { 0x6D, 0x7B } };

static int  rd(const EngBus *b, int a) { return eng_rd(b, (uint16_t)a); }
static int  pos(const EngBus *b, int axis, int i) { return (int16_t)(rd(b, AXIS[axis][0] + i) | rd(b, AXIS[axis][1] + i) << 8); }
static void put(const EngBus *b, int lo, int hi, int v) { eng_wr(b, (uint16_t)lo, (uint8_t)v); eng_wr(b, (uint16_t)hi, (uint8_t)(v >> 8)); }

static bool hex(const char *s, int limit, int *out)
{
    char *end;
    long v = strtol(s, &end, 16);
    *out = (int)v;
    return end != s && !*end && v >= -limit && v <= limit;
}

bool eng_zone_parse(const char *text, EngZone *z)
{
    char t[7][12];
    int n = sscanf(text, "%11s %11s %11s %11s %11s %11s %11s", t[0], t[1], t[2], t[3], t[4], t[5], t[6]);
    if (n < 6 || !hex(t[0], 4 * 0x400, &z->x) || !hex(t[1], 0x200, &z->y) || !hex(t[2], 4 * 0x400, &z->w) || !hex(t[3], 0x200, &z->h)
        || z->x < 0 || z->y < 0 || z->w < 1 || z->h < 1) return false;
    z->b = 0;
    if (!strcmp(t[4], "belt")) { z->kind = ZONE_BELT; return n == 7 && hex(t[5], 0x400, &z->a) && hex(t[6], 0x400, &z->b); }
    if (!strcmp(t[4], "spring")) { z->kind = ZONE_SPRING; return n == 6 && hex(t[5], 0x800, &z->a) && z->a >= 0x100; }
    char *end;
    long v = strtol(t[5], &end, 10);
    z->kind = ZONE_SPEED; z->a = (int)v;
    return n == 6 && !strcmp(t[4], "speed") && !*end && v >= 0 && v <= 300;
}

static bool loose(const EngBus *b)
{
    int state = rd(b, 0x0408) & 0x7F;
    return state == 1 || state == 4 || state == 5;
}

bool eng_zones_tick(const EngZone *z, int n, EngZones *s, const EngBus *b)
{
    if ((rd(b, 0x0329) & 0x7F) != 5) { s->on = false; return false; }           /* only while the ball is in play */
    bool thrown = false;
    for (int i = 0; i <= BALL; i++) {
        int at[2] = { pos(b, 0, i), pos(b, 1, i) }, z_now = (int16_t)(rd(b, 0x97 + i) | rd(b, 0xA5 + i) << 8);
        bool ground = i == BALL ? loose(b) && z_now < 4 : !(rd(b, 0x0439 + i) & 0x80) && z_now <= 0;
        int go[2] = { 0, 0 };
        for (int k = 0; ground && k < n; k++) {
            if (at[0] < z[k].x || at[0] >= z[k].x + z[k].w || at[1] < z[k].y || at[1] >= z[k].y + z[k].h) continue;
            if (z[k].kind == ZONE_BELT) { go[0] += z[k].a; go[1] += z[k].b; }
            else if (z[k].kind == ZONE_SPEED) {
                for (int a = 0; s->on && a < 2; a++) {
                    int step = at[a] - s->was[i][a];
                    if (abs(step) <= STRIDE) go[a] += step * (z[k].a - 100) * 256 / 100;
                }
            } else if (i == BALL && !thrown) {
                thrown = true;
                eng_wr(b, 0x0408, 0x85);                                /* it bounces from here */
                eng_wr(b, 0x032D, 0x02);
                put(b, 0x03D4, 0x03E1, z[k].a);
                put(b, 0x03EE, 0x03FB, 0x60);                           /* the fall of a shot: what it had is its last flight's */
            }
        }
        for (int a = 0; a < 2; a++) {
            int whole = (s->rest[i][a] += go[a]) / 256;
            if (!go[a]) whole = s->rest[i][a] = 0;
            s->rest[i][a] -= whole * 256;
            if (whole) put(b, AXIS[a][0] + i, AXIS[a][1] + i, at[a] + whole);
            s->was[i][a] = at[a] + whole;
        }
    }
    s->on = true;
    return thrown;
}
