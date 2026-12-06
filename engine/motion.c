/* motion.c - ports of the motion routines (motion.h). */
#include "motion.h"

enum { BALL = 12, OBJECTS = 13 };

static uint8_t rd(const EngBus *b, unsigned a) { return eng_rd(b, (uint16_t)a); }
static void    wr(const EngBus *b, unsigned a, uint8_t v) { eng_wr(b, (uint16_t)a, v); }
static void    sta(const EngBus *b, const EngRegs *r, unsigned a) { wr(b, a, r->a); }
static void    lda(EngRegs *r, uint8_t v) { r->a = v; eng_nz(r, v); }
static void    carry(EngRegs *r, bool on) { eng_set(r, ENG_C, on); }
static void    adc(EngRegs *r, uint8_t v) { r->a = eng_adc(r, r->a, v); }
static void    sbc(EngRegs *r, uint8_t v) { r->a = eng_sbc(r, r->a, v); }

/* ---- position += velocity ------------------------------------------------------- */

/* One axis: 24-bit position at sub/lo/hi (+ X) plus a signed 8.8 velocity. */
static void advance(const EngBus *b, EngRegs *r, unsigned sub, unsigned lo, unsigned hi, uint8_t vlo, uint8_t vhi)
{
    unsigned x = r->x;
    lda(r, vlo); carry(r, false); adc(r, rd(b, sub + x)); sta(b, r, sub + x);
    lda(r, vhi);
    uint8_t p = r->p;                                   /* PHP: the velocity's sign and the carry */
    adc(r, rd(b, lo + x)); sta(b, r, lo + x);
    lda(r, rd(b, hi + x)); adc(r, 0);
    r->p = p;
    if (vhi & 0x80) { carry(r, false); adc(r, 0xFF); }
    sta(b, r, hi + x);
}

static void drift(const EngBus *b, unsigned sub, unsigned lo, unsigned hi, unsigned x, int v)
{
    unsigned p = rd(b, sub + x) | (unsigned)rd(b, lo + x) << 8 | (unsigned)rd(b, hi + x) << 16;
    p += (unsigned)v;
    wr(b, sub + x, (uint8_t)p); wr(b, lo + x, (uint8_t)(p >> 8)); wr(b, hi + x, (uint8_t)(p >> 16));
}

bool eng_free_flight(const EngAir *air, const EngBus *b, EngRegs *r)
{
    uint8_t x = rd(b, 0x34);
    if (x >= OBJECTS) return false;
    if (x != BALL) air = NULL;
    r->x = x;
    if (air && (rd(b, 0x97 + x) | rd(b, 0xA5 + x))) {   /* off the ground when the tick starts */
        drift(b, 0x35, 0x43, 0x51, x, air->wind_x);
        drift(b, 0x5F, 0x6D, 0x7B, x, air->wind_y);
    }
    advance(b, r, 0x5F, 0x6D, 0x7B, rd(b, 0x03AE + x), rd(b, 0x03BB + x));
    advance(b, r, 0x89, 0x97, 0xA5, rd(b, 0x03C8 + x), rd(b, 0x03D5 + x));
    advance(b, r, 0x35, 0x43, 0x51, rd(b, 0x0394 + x), rd(b, 0x03A1 + x));
    unsigned g = rd(b, 0x03E2 + x) | (unsigned)rd(b, 0x03EF + x) << 8;
    if (air && !(g & 0x8000)) {
        g = g * air->gravity >> 8;
        if (g > 0x7FFF) g = 0x7FFF;
    }
    lda(r, rd(b, 0x03C8 + x)); carry(r, true); sbc(r, (uint8_t)g); sta(b, r, 0x03C8 + x);
    lda(r, rd(b, 0x03D5 + x)); sbc(r, (uint8_t)(g >> 8)); sta(b, r, 0x03D5 + x);
    return true;
}

/* ---- direction and speed -> velocity ----------------------------------------------- */

/* 0D:BBD0: $2D = $29 * $2B (16 bits, shift and add). Keeps X and Y. */
void eng_multiply(const EngBus *b, EngRegs *r)
{
    unsigned m = rd(b, 0x29) | (unsigned)rd(b, 0x2A) << 8;
    unsigned n = rd(b, 0x2B) | (unsigned)rd(b, 0x2C) << 8, sum = 0;
    wr(b, 0x2D, 0); wr(b, 0x2E, 0);
    bool overflow = false;
    while (m && !overflow) {
        bool bit = m & 1;
        m >>= 1;
        wr(b, 0x29, (uint8_t)m); wr(b, 0x2A, (uint8_t)(m >> 8));
        if (bit) {
            lda(r, (uint8_t)sum); carry(r, false); adc(r, (uint8_t)n);
            uint8_t lo = r->a;
            lda(r, (uint8_t)(sum >> 8)); adc(r, (uint8_t)(n >> 8));
            sum = lo | (unsigned)r->a << 8;
            wr(b, 0x2D, lo); wr(b, 0x2E, r->a);
            if (r->p & ENG_C) { overflow = true; break; }
        }
        overflow = (n & 0x8000) != 0;
        n = n << 1 & 0xFFFF;
        wr(b, 0x2B, (uint8_t)n); wr(b, 0x2C, (uint8_t)(n >> 8));
    }
    lda(r, r->x);
    carry(r, overflow);
}

void eng_direction_velocity(const EngBus *b, EngRegs *r)
{
    const EngRegs saved = *r;
    uint8_t dir = rd(b, 0x19), speed = rd(b, 0x1A);
    unsigned q = dir >> 5 & 3;                          /* which eighth of the half turn */
    unsigned c = q == 1 || q == 2;                      /* 09:B617: the axis that gets the fraction */
    wr(b, 0x1B + c, dir & 0x1F);
    if (q == 1 || q == 3) {                             /* it counts down */
        lda(r, 0x20); carry(r, true); sbc(r, rd(b, 0x1B + c)); sta(b, r, 0x1B + c);
    }
    wr(b, 0x1B + (c ^ 1), 0x20);                        /* the other is full */
    for (unsigned i = 0; i < 2; i++) {
        r->x = (uint8_t)i;
        wr(b, 0x2A, 0); wr(b, 0x2C, 0);
        wr(b, 0x29, rd(b, 0x1B + i)); wr(b, 0x2B, speed);
        eng_multiply(b, r);
        wr(b, 0x1D + 2 * i, rd(b, 0x2D)); wr(b, 0x1E + 2 * i, rd(b, 0x2E));
    }
    for (unsigned i = 4; i-- > 0; ) wr(b, 0x29 + i, rd(b, 0x1D + i));
    unsigned h = dir >> 6;
    const bool negative[2] = { h >= 2, h == 1 || h == 2 };
    for (unsigned i = 0; i < 2; i++) {
        if (!negative[i]) continue;
        lda(r, rd(b, 0x29 + 2 * i) ^ 0xFF); carry(r, false); adc(r, 1); sta(b, r, 0x29 + 2 * i);
        lda(r, rd(b, 0x2A + 2 * i) ^ 0xFF); adc(r, 0); sta(b, r, 0x2A + 2 * i);
    }
    carry(r, true);                                     /* CPX #$04 of the last turn */
    r->x = saved.x; r->y = saved.y;
    lda(r, saved.a);
}

bool eng_directed_run(const EngBus *b, EngRegs *r)
{
    uint8_t x = rd(b, 0x34);
    if (x >= OBJECTS) return false;
    r->x = x;
    lda(r, rd(b, 0x0355 + x)); sta(b, r, 0x19);
    lda(r, rd(b, 0x0362 + x)); sta(b, r, 0x1A);
    eng_direction_velocity(b, r);
    static const struct { uint16_t v, lo, hi; uint8_t sub, at, top; } AXIS[2] = {
        { 0x29, 0x0394, 0x03A1, 0x35, 0x43, 0x51 }, { 0x2B, 0x03AE, 0x03BB, 0x5F, 0x6D, 0x7B } };
    for (unsigned i = 0; i < 2; i++) {
        uint8_t lo = rd(b, AXIS[i].v), hi = rd(b, AXIS[i].v + 1u);
        wr(b, AXIS[i].lo + x, lo); wr(b, AXIS[i].hi + x, hi);
        advance(b, r, AXIS[i].sub, AXIS[i].at, AXIS[i].top, lo, hi);
    }
    return true;
}
