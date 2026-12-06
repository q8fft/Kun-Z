/* kicks.c - ports of the pass routines and the .kick format (kicks.h). */
#include "kicks.h"
#include "files.h"
#include "motion.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { POINT = 13, STATE = 0x0408, SPEED = 0x036E, HEADING = 0x0361, OWNER = 0x032C,
       RECEIVER = 0x0129, ZONE = 0x0111, TIME = 0x0109, PHASE = 0x0329, WAY = 0x0100 };

typedef struct { const EngBus *b; EngRegs *r; } M;

static uint8_t rd(M m, unsigned a) { return eng_rd(m.b, (uint16_t)a); }
static void    wr(M m, unsigned a, uint8_t v) { eng_wr(m.b, (uint16_t)a, v); }
static void    lda(M m, uint8_t v) { m.r->a = v; eng_nz(m.r, v); }
static void    ldx(M m, uint8_t v) { m.r->x = v; eng_nz(m.r, v); }
static void    ldy(M m, uint8_t v) { m.r->y = v; eng_nz(m.r, v); }
static void    sta(M m, unsigned a) { wr(m, a, m.r->a); }
static void    put(M m, unsigned a, uint8_t v) { lda(m, v); sta(m, a); }
static void    carry(M m, bool on) { eng_set(m.r, ENG_C, on); }
static bool    is_carry(M m) { return m.r->p & ENG_C; }
static void    adc(M m, uint8_t v) { m.r->a = eng_adc(m.r, m.r->a, v); }
static void    sbc(M m, uint8_t v) { m.r->a = eng_sbc(m.r, m.r->a, v); }
static void    cmp(M m, uint8_t v) { eng_cmp(m.r, m.r->a, v); }

static void rol(M m, unsigned a)
{
    uint8_t v = rd(m, a), n = (uint8_t)(v << 1 | (is_carry(m) ? 1 : 0));
    carry(m, v & 0x80);
    wr(m, a, n);
    eng_nz(m.r, n);
}
static void ror(M m, unsigned a)
{
    uint8_t v = rd(m, a), n = (uint8_t)(v >> 1 | (is_carry(m) ? 0x80 : 0));
    carry(m, v & 1);
    wr(m, a, n);
    eng_nz(m.r, n);
}
static void shift_up(M m, unsigned a, int n) { for (int i = 0; i < n; i++) rol(m, a + (unsigned)i); }

/* BA63 ($29, 2 bytes), BAA1 ($19, 3), BABB ($1D, 3): the number's negative. */
static void negate(M m, unsigned a, int n)
{
    carry(m, false);
    for (int i = 0; i < n; i++) { lda(m, rd(m, a + (unsigned)i) ^ 0xFF); adc(m, i ? 0 : 1); sta(m, a + (unsigned)i); }
}

/* BAD5 (2 bytes) and BB2D (3): num = num / den, the rest in rem. Keeps X and Y. */
static void divide(M m, int n, unsigned num, unsigned den, unsigned rem, unsigned count)
{
    uint8_t x = m.r->x;
    lda(m, 0);
    for (int i = 0; i < n; i++) sta(m, rem + (unsigned)i);
    lda(m, rd(m, den) | rd(m, den + 1));
    if (!m.r->a) {
        for (int i = 0; i < n; i++) sta(m, num + (unsigned)i);
        lda(m, x);
        return;
    }
    int left = 8 * n;
    carry(m, false);
    do shift_up(m, num, n); while (--left && !is_carry(m));
    if (left) {
        wr(m, num, rd(m, num) | 1);
        for (wr(m, count, (uint8_t)++left); ; ) {
            shift_up(m, rem, n);
            uint8_t was[3] = { 0 };
            for (int i = 0; i < n; i++) { was[i] = rd(m, rem + (unsigned)i); if (n == 3) wr(m, rem + 3u + (unsigned)i, was[i]); }
            carry(m, true);
            for (int i = 0; i < n; i++) { lda(m, rd(m, rem + (unsigned)i)); sbc(m, i < 2 ? rd(m, den + (unsigned)i) : 0); sta(m, rem + (unsigned)i); }
            if (!is_carry(m)) {
                for (int i = 0; i < n; i++) wr(m, rem + (unsigned)i, was[i]);
                wr(m, num, (uint8_t)(rd(m, num) - 1));
            }
            wr(m, count, (uint8_t)--left);
            if (!left) break;
            carry(m, true);
            shift_up(m, num, n);
        }
    }
    lda(m, x);
}

/* BC50: $1D-$1F = $19-$1B times $23-$24. Keeps X and Y. */
static void multiply(M m)
{
    uint8_t x = m.r->x;
    for (unsigned i = 0; i < 3; i++) { wr(m, 0x20 + i, rd(m, 0x19 + i)); wr(m, 0x1D + i, 0); }
    bool over = false;
    while (!over && (rd(m, 0x23) | rd(m, 0x24))) {
        carry(m, false);
        ror(m, 0x24); ror(m, 0x23);
        if (is_carry(m)) {
            carry(m, false);
            for (unsigned i = 0; i < 3; i++) { lda(m, rd(m, 0x1D + i)); adc(m, rd(m, 0x20 + i)); sta(m, 0x1D + i); }
            if ((over = is_carry(m))) break;
        }
        carry(m, false);
        shift_up(m, 0x20, 3);
        over = is_carry(m);
    }
    lda(m, x);
    carry(m, over);
}

/* ---- the direction to an object ------------------------------------------------- */

/* B3EF: |there - here| on one axis; `sign` becomes 1 when it is the other way. */
static void distance(M m, unsigned there, unsigned here, unsigned out, unsigned sign)
{
    put(m, sign, 0);
    carry(m, true);
    lda(m, rd(m, there)); sbc(m, rd(m, here)); sta(m, out);
    lda(m, rd(m, there + 1)); sbc(m, rd(m, here + 1)); sta(m, out + 1);
    if (!(m.r->a & 0x80)) return;
    wr(m, out + 1, m.r->a ^ 0xFF);
    lda(m, rd(m, out) ^ 0xFF); adc(m, 1); sta(m, out);
    lda(m, rd(m, out + 1)); adc(m, 0); sta(m, out + 1);
    put(m, sign, 1);
}

bool eng_direction_to(const EngBus *b, EngRegs *r)
{
    M m = { b, r };
    uint8_t to = r->a, from = rd(m, 0x34), x = r->x, y = r->y;
    if (to > POINT || from > POINT) return false;
    wr(m, 0x04, to);
    static const uint8_t AXIS[4] = { 0x43, 0x51, 0x6D, 0x7B };
    uint8_t at[4];
    for (unsigned i = 0; i < 4; i++) at[i] = rd(m, AXIS[i] + (unsigned)to);
    for (unsigned i = 0; i < 4; i++) { wr(m, 0x29 + i, at[i]); wr(m, 0x2D + i, rd(m, AXIS[i] + (unsigned)from)); }
    distance(m, 0x29, 0x2D, 0x1D, 0x1C);
    distance(m, 0x2B, 0x2F, 0x1A, 0x19);
    uint8_t turn = (uint8_t)(rd(m, 0x19) << 1 | rd(m, 0x1C));
    bool wide = (rd(m, 0x1A) | rd(m, 0x1B) << 8) < (rd(m, 0x1D) | rd(m, 0x1E) << 8);
    if (wide) turn |= 4;
    wr(m, 0x20, turn);
    unsigned small = wide ? 0x1A : 0x1D, big = wide ? 0x1D : 0x1A;
    uint8_t n[2] = { rd(m, small), rd(m, small + 1) }, d[2] = { rd(m, big), rd(m, big + 1) };
    for (unsigned i = 0; i < 2; i++) { wr(m, 0x29 + i, n[i]); wr(m, 0x2B + i, d[i]); }
    for (int i = 0; i < 5; i++) { carry(m, false); shift_up(m, 0x29, 2); }
    uint8_t keep[2] = { rd(m, 0x2D), rd(m, 0x2E) };
    divide(m, 2, 0x29, 0x2B, 0x2D, 0x19);
    wr(m, 0x2D, keep[0]); wr(m, 0x2E, keep[1]);
    bool back = (turn ^ turn >> 1 ^ turn >> 2) & 1;     /* B513: the quotient counts back from the axis */
    lda(m, rd(m, 0x29));
    if (back) { lda(m, m.r->a ^ 0xFF); carry(m, false); adc(m, 1); }
    carry(m, false);
    adc(m, wide ? (turn & 1 ? 0xC0 : 0x40) : (turn & 2 ? 0x80 : 0x00));     /* B51B */
    for (unsigned i = 0; i < 4; i++) wr(m, 0x29 + i, at[i]);
    sta(m, 0x06);
    r->x = x; r->y = y;
    lda(m, r->a);
    return true;
}

/* ---- passes ----------------------------------------------------------------------- */

bool eng_kick_window_original(EngRomByte rom, void *user, EngKickWindow *w)
{
    for (unsigned i = 0; i < sizeof w->ahead; i++) w->ahead[i] = rom(user, 0x0D, (uint16_t)(0xB2E0 + i));
    return w->ahead[8] == 0x30 && w->ahead[24] == 0xD0;
}

static const uint8_t POINT_AT[4] = { 0x50, 0x5E, 0x7A, 0x88 };          /* slot 13: x, y */

static bool keeper(uint8_t x) { return x == 5 || x == 11; }

/* Slot 13 moves by the table's step for direction $0355,Y. */
static void ahead(const EngKickWindow *w, const EngKick *k, M m)
{
    uint8_t d = rd(m, 0x0355u + m.r->y);
    carry(m, d & 0x04);
    lda(m, d >> 3);
    ldy(m, m.r->a);
    for (unsigned i = 0; i < 4; i += 2) {
        uint8_t lo = w->ahead[m.r->y + i], hi = w->ahead[m.r->y + i + 1];
        if (k) { int v = (int16_t)(lo | hi << 8) * k->lead / 100; lo = (uint8_t)v; hi = (uint8_t)(v >> 8); }
        carry(m, false);
        lda(m, rd(m, POINT_AT[i])); adc(m, lo); sta(m, POINT_AT[i]);
        lda(m, rd(m, POINT_AT[i + 1])); adc(m, hi); sta(m, POINT_AT[i + 1]);
    }
}

bool eng_pass_target(const EngKickWindow *w, const EngKick *k, const EngBus *b, EngRegs *r)
{
    M m = { b, r };
    uint8_t x = r->x;
    if (x > 11 || rd(m, RECEIVER + (unsigned)x) > 11) return false;
    uint8_t to = rd(m, RECEIVER + (unsigned)x);
    ldy(m, to);
    static const uint8_t AXIS[4] = { 0x43, 0x51, 0x6D, 0x7B };
    for (unsigned i = 0; i < 4; i++) put(m, POINT_AT[i], rd(m, AXIS[i] + (unsigned)to));
    put(m, 0xB2, 0); sta(m, 0xA4);
    lda(m, to); cmp(m, rd(m, 0x34));
    bool lead = false;
    if (to == rd(m, 0x34)) {                                            /* to himself: ahead when he runs */
        lda(m, rd(m, 0x0445u + x));
        lead = m.r->a & 0x80;
    } else {
        uint8_t owner = rd(m, OWNER);
        eng_cmp(r, to, 5);
        if (to != 5) eng_cmp(r, to, 11);
        if (!keeper(to)) {
            lda(m, owner); cmp(m, 5);
            if (owner != 5) cmp(m, 11);
            if (!keeper(owner)) {
                lda(m, rd(m, 0x0348u + to));                            /* 8E31: X = $34, Y = its side */
                uint8_t facing = m.r->a, self = rd(m, 0x34);
                ldx(m, self); ldy(m, self >= 6);
                eng_cmp(r, self, 6);
                if (self >= 6) eng_nz(r, 1);
                uint8_t forward = self >= 6 ? 0x80 : 0x00;              /* B300 */
                r->a = facing; cmp(m, forward);
                if (facing == forward) {
                    ldy(m, rd(m, RECEIVER + (unsigned)r->x));
                    lda(m, rd(m, 0x03FCu + r->y)); lda(m, r->a & 0x7F);
                    uint8_t st = r->a;
                    cmp(m, 4);
                    if (st != 4) cmp(m, 2);
                    lead = st == 4 || st == 2;
                }
            }
        }
    }
    if (lead) ahead(w, k, m);
    for (unsigned i = 0; i < 4; i++) { lda(m, rd(m, POINT_AT[i])); sta(m, 0x0167 + i); }
    return true;
}

/* |slot 13 - player x| on one axis, below 128 pixels? */
static bool near(M m, unsigned lo, unsigned hi, unsigned axis)
{
    unsigned x = m.r->x;
    lda(m, rd(m, POINT_AT[axis])); carry(m, true); sbc(m, rd(m, lo + x)); sta(m, 0x29);
    lda(m, rd(m, POINT_AT[axis + 1])); sbc(m, rd(m, hi + x)); sta(m, 0x2A);
    if (m.r->a & 0x80) negate(m, 0x29, 2);
    lda(m, rd(m, 0x2A));
    if (m.r->a) return false;
    lda(m, rd(m, 0x29)); cmp(m, 0x80);
    return !is_carry(m);
}

bool eng_pass_way(const EngKick *k, const EngBus *b, EngRegs *r)
{
    M m = { b, r };
    uint8_t x = r->x;
    if (x > 11 || rd(m, RECEIVER + (unsigned)x) > 11) return false;
    uint8_t phase = rd(m, PHASE) & 0x7F, to = rd(m, RECEIVER + (unsigned)x), self = rd(m, 0x34);
    bool ground = false;
    lda(m, phase); cmp(m, 1);
    if (phase != 1) cmp(m, 2);
    if (phase != 1 && phase != 2) cmp(m, 3);
    if (phase >= 1 && phase <= 3) goto out;                             /* a set piece: in the air */
    lda(m, to); cmp(m, self);
    if (to == self) goto out;
    eng_cmp(r, x, 5);
    if (x == 5) goto out;
    eng_cmp(r, x, 11);
    if (x == 11) goto out;
    if (k && k->way != ENG_PASS_GAME) { ground = k->way == ENG_PASS_GROUND; carry(m, !ground); return true; }
    lda(m, rd(m, 0x03FCu + x)); lda(m, r->a & 0x7F); cmp(m, 0x18);
    if (r->a == 0x18) goto out;
    ldy(m, to);
    lda(m, rd(m, ZONE + (unsigned)to)); cmp(m, 2);
    if (is_carry(m)) goto out;
    ground = near(m, 0x43, 0x51, 0) && near(m, 0x6D, 0x7B, 2);
out:
    if (!ground) carry(m, true);
    return true;
}

/* A signed distance of three bytes as a speed for `time` ticks. */
static void speed_for(M m, unsigned way, unsigned lo, unsigned hi)
{
    for (unsigned i = 0; i < 3; i++) put(m, 0x19 + i, rd(m, way + i));
    if (m.r->a & 0x80) negate(m, 0x19, 3);
    divide(m, 3, 0x19, 0x29, 0x1C, 0x28);
    if (rd(m, way + 2) & 0x80) negate(m, 0x19, 3);
    lda(m, rd(m, 0x19)); sta(m, lo);
    lda(m, rd(m, 0x1A)); sta(m, hi);
}

/* The ball's place moves by what those speeds would miss the target by. */
static void settle(M m, unsigned vlo, unsigned vhi, unsigned sub, unsigned lo, unsigned hi)
{
    lda(m, rd(m, vlo)); sta(m, 0x29);
    lda(m, rd(m, vhi)); sta(m, 0x2A);
    if (m.r->a & 0x80) negate(m, 0x29, 2);
    put(m, 0x19, rd(m, 0x29)); put(m, 0x1A, rd(m, 0x2A)); put(m, 0x1B, 0);
    put(m, 0x23, rd(m, TIME)); put(m, 0x24, rd(m, TIME + 1));
    multiply(m);
    if (rd(m, vhi) & 0x80) negate(m, 0x1D, 3);
    const unsigned at[3] = { sub, lo, hi };
    carry(m, false);
    for (unsigned i = 0; i < 3; i++) { lda(m, rd(m, at[i])); adc(m, rd(m, 0x1D + i)); sta(m, 0x1D + i); }
    carry(m, true);
    for (unsigned i = 0; i < 3; i++) { lda(m, rd(m, at[i] + 1)); sbc(m, rd(m, 0x1D + i)); sta(m, 0x1D + i); }
    carry(m, false);
    for (unsigned i = 0; i < 3; i++) { lda(m, rd(m, at[i])); adc(m, rd(m, 0x1D + i)); sta(m, at[i]); }
}

static void longer(M m, uint8_t ticks, unsigned lo, unsigned hi)        /* $0109 = $29 = (lo,hi) + ticks */
{
    lda(m, rd(m, lo)); carry(m, false); adc(m, ticks); sta(m, TIME); sta(m, 0x29);
    lda(m, rd(m, hi)); adc(m, 0); sta(m, 0x2A); sta(m, TIME + 1);
}

bool eng_pass_flight(const EngKick *k, bool far, const EngBus *b, EngRegs *r)
{
    M m = { b, r };
    uint8_t state = rd(m, STATE) & 0x7F;
    if (state != 6 && state != 7) return false;
    if (rd(m, 0x34) > POINT || rd(m, OWNER) > 11 || rd(m, RECEIVER + (unsigned)rd(m, OWNER)) > 11) return false;
    if (k) wr(m, SPEED, eng_percent(rd(m, SPEED), k->speed));
    r->a = POINT;
    eng_direction_to(b, r);
    sta(m, HEADING); sta(m, 0x19);
    put(m, 0x1A, rd(m, SPEED));
    eng_direction_velocity(b, r);
    static const uint8_t FROM[3][3] = { { 0x41, 0x4F, 0x5D }, { 0x6B, 0x79, 0x87 }, { 0x95, 0xA3, 0xB1 } };
    for (unsigned axis = 0; axis < 3; axis++) {                         /* B96B: slot 13 - the ball */
        carry(m, true);
        for (unsigned i = 0; i < 3; i++) { lda(m, rd(m, FROM[axis][i] + 1u)); sbc(m, rd(m, FROM[axis][i])); sta(m, WAY + 3 * axis + i); }
    }
    /* how long: the longer way at its speed */
    uint8_t h = (uint8_t)(rd(m, HEADING) + 0x20);
    carry(m, false); lda(m, rd(m, HEADING)); adc(m, 0x20); sta(m, 0x19);
    if (h & 0x80) h ^= 0x80;
    ldx(m, h < 0x40 ? 3 : 0);
    for (unsigned i = 0; i < 3; i++) put(m, 0x19 + i, rd(m, WAY + r->x + i));
    if (r->a & 0x80) negate(m, 0x19, 3);
    if (r->x) { put(m, 0x29, rd(m, 0x2B)); put(m, 0x2A, rd(m, 0x2C)); }
    if (rd(m, 0x2A) & 0x80) negate(m, 0x29, 2);
    divide(m, 3, 0x19, 0x29, 0x1C, 0x28);
    ldy(m, (uint8_t)(state - 6));
    longer(m, k ? k->loft : state == 6 ? 0x10 : 0x08, 0x19, 0x1A);      /* B967 */
    if (state == 6) {
        uint8_t from = rd(m, OWNER), to = rd(m, RECEIVER + (unsigned)from);
        ldy(m, from);
        uint8_t more = 0x18;                                            /* to himself */
        if (to != from) {
            ldy(m, to);
            uint8_t zone = rd(m, ZONE + (unsigned)to);
            more = zone >= 3 && zone < 5 ? 0x06 : 0;                    /* in front of the goal: higher, for a header */
        }
        if (more) longer(m, more, TIME, TIME + 1);
    }
    if (k || far) {                                                     /* the flight's clock $0110 is one byte */
        unsigned t = rd(m, TIME) | (unsigned)rd(m, TIME + 1) << 8;
        t = t < 4 ? 4 : t > 255 ? 255 : t;
        wr(m, TIME, (uint8_t)t); wr(m, TIME + 1, 0); wr(m, 0x29, (uint8_t)t); wr(m, 0x2A, 0);
    }
    speed_for(m, WAY, 0x03A0, 0x03AD);
    speed_for(m, WAY + 3, 0x03BA, 0x03C7);
    settle(m, 0x03A0, 0x03AD, 0x41, 0x4F, 0x5D);
    settle(m, 0x03BA, 0x03C7, 0x6B, 0x79, 0x87);
    /* up for half the time, and to the target's height */
    put(m, 0x13, k ? eng_percent(0x60, k->gravity) : 0x60);
    put(m, 0x19, rd(m, TIME)); put(m, 0x1A, rd(m, TIME + 1));
    put(m, 0x29, rd(m, 0x19)); put(m, 0x2A, rd(m, 0x1A));
    put(m, 0x2B, rd(m, 0x13)); put(m, 0x2C, 0);
    eng_multiply(b, r);
    carry(m, false); ror(m, 0x2E); ror(m, 0x2D);
    lda(m, rd(m, 0x2D)); sta(m, 0x03D4);
    lda(m, rd(m, 0x2E)); sta(m, 0x03E1);
    put(m, 0x2B, rd(m, TIME)); put(m, 0x2C, rd(m, TIME + 1));
    lda(m, rd(m, 0x96)); carry(m, true); sbc(m, rd(m, 0x95)); sta(m, 0x29);
    lda(m, rd(m, 0xA4)); sbc(m, rd(m, 0xA3)); sta(m, 0x2A);
    bool climb = true;
    if (!is_carry(m)) { negate(m, 0x29, 2); divide(m, 2, 0x29, 0x2B, 0x2D, 0x19); negate(m, 0x29, 2); }
    else {
        lda(m, r->a | rd(m, 0x29));
        climb = r->a != 0;
        if (climb) divide(m, 2, 0x29, 0x2B, 0x2D, 0x19);
    }
    if (climb) {
        lda(m, rd(m, 0x03D4)); carry(m, false); adc(m, rd(m, 0x29)); sta(m, 0x03D4);
        lda(m, rd(m, 0x03E1)); adc(m, rd(m, 0x2A)); sta(m, 0x03E1);
    }
    put(m, 0x03EE, rd(m, 0x13));
    put(m, 0x03FB, 0);
    return true;
}

/* ---- players' own kicks --------------------------------------------------------------- */

uint8_t eng_percent(uint8_t v, unsigned percent)
{
    unsigned n = (v * percent + 50) / 100;
    return (uint8_t)(n < 1 ? 1 : n > 255 ? 255 : n);
}

int eng_kick_aim(const EngKick *k, const EngBus *b, int x)
{
    M m = { b, NULL };
    int side = x < 6 ? 6 : 0, best = -1;
    if (k->aim == ENG_AIM_KEEPER) return side + 5;
    if (k->aim != ENG_AIM_OPPONENT) return -1;
    long far = 0;
    for (int y = side; y < side + 5; y++) {
        if ((rd(m, 0x03FCu + (unsigned)y) & 0x7F) > 7) continue;        /* on his feet: a shot can hit him (09:B500); not under the kicker's */
        long dx = (rd(m, 0x43u + (unsigned)y) | rd(m, 0x51u + (unsigned)y) << 8) - (rd(m, 0x43u + (unsigned)x) | rd(m, 0x51u + (unsigned)x) << 8);
        long dy = (rd(m, 0x6Du + (unsigned)y) | rd(m, 0x7Bu + (unsigned)y) << 8) - (rd(m, 0x6Du + (unsigned)x) | rd(m, 0x7Bu + (unsigned)x) << 8);
        long d = dx * dx + dy * dy;
        if (d >= 32 * 32 && (best < 0 || d < far)) { best = y; far = d; }
    }
    return best;
}

static EngKick s_kick[ENG_MAX_KICKS];
static int     s_count;

const EngKick *eng_kick_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++) if (!strcmp(s_kick[i].key, key)) return &s_kick[i];
    return NULL;
}

static bool number(const char *v, long lo, long hi, long *out)
{
    char *end;
    *out = strtol(v, &end, 10);
    return end != v && !*end && *out >= lo && *out <= hi;
}

static bool word(const char *v, const char *const *names, int *out)
{
    for (int i = 0; names[i]; i++) if (!strcmp(v, names[i])) { *out = i; return true; }
    return false;
}

static bool set(EngKick *k, int part, const char *key, const char *v)
{
    static const char *const WAYS[] = { "game", "ground", "air", NULL }, *const AIMS[] = { "goal", "keeper", "opponent", NULL };
    long n = 0;
    int i = 0;
    if (!part) {
        bool is_key = !strcmp(key, "key");
        if (!is_key && strcmp(key, "title")) return false;
        size_t size = is_key ? sizeof k->key : sizeof k->title;
        if (!*v || strlen(v) >= size) return false;
        snprintf(is_key ? k->key : k->title, size, "%s", v);
        return true;
    }
    if (part == 2) { if (strcmp(key, "aim") || !word(v, AIMS, &i)) return false; k->aim = (EngAim)i; return true; }
    if (!strcmp(key, "way")) { if (!word(v, WAYS, &i)) return false; k->way = (EngPassWay)i; return true; }
    if (!strcmp(key, "speed")   && number(v, 10, 500, &n)) { k->speed = (uint16_t)n; return true; }
    if (!strcmp(key, "roll")    && number(v, 10, 500, &n)) { k->roll = (uint16_t)n; return true; }
    if (!strcmp(key, "gravity") && number(v, 10, 250, &n)) { k->gravity = (uint16_t)n; return true; }
    if (!strcmp(key, "loft")    && number(v, 0, 100, &n))  { k->loft = (uint8_t)n; return true; }
    if (!strcmp(key, "lead")    && number(v, 0, 500, &n))  { k->lead = (uint16_t)n; return true; }
    return false;
}

static bool load_file(const char *path, EngKick *k)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    *k = (EngKick){ .speed = 100, .roll = 100, .gravity = 100, .loft = 16, .lead = 100 };
    char line[256];
    int lineno = 0, part = 0;
    bool ok = true;
    while (ok && fgets(line, sizeof line, f)) {
        lineno++;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *t = eng_trim(line), *eq = strchr(t, '=');
        if (!*t) continue;
        if (*t == '[') { part = !strcmp(t, "[pass]") ? 1 : !strcmp(t, "[shot]") ? 2 : -1; ok = part > 0; continue; }
        if (!eq) { ok = false; break; }
        *eq = 0;
        ok = set(k, part, eng_trim(t), eng_trim(eq + 1));
    }
    fclose(f);
    if (!ok) fprintf(stderr, "kicks: %s line %d: not understood\n", path, lineno);
    else if (!k->key[0]) { fprintf(stderr, "kicks: %s: needs a key\n", path); ok = false; }
    else if (eng_kick_by_key(k->key)) { fprintf(stderr, "kicks: %s: key %s is taken\n", path, k->key); ok = false; }
    return ok;
}

static bool s_ok;
static void add(const char *path)
{
    if (s_count >= ENG_MAX_KICKS) { fprintf(stderr, "kicks: more than %d\n", ENG_MAX_KICKS); s_ok = false; }
    else if (load_file(path, &s_kick[s_count])) s_count++;
    else s_ok = false;
}

int eng_kicks_load_dir(const char *dir)
{
    s_ok = true;
    eng_each_file(dir, ".kick", add);
    return s_ok ? s_count : -1;
}
