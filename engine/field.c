/* field.c - the lines and a content stadium's walls (field.h). */
#include "field.h"

#include <stdio.h>

const EngLines ENG_LINES = { 0x44, 0x70, 0 };
enum { BALL = 12, X_LO = 0x43, X_HI = 0x51, Y_LO = 0x6D, Y_HI = 0x7B, OUT = 0x19 };

static uint8_t rd(const EngBus *b, unsigned a) { return eng_rd(b, (uint16_t)a); }
static void    wr(const EngBus *b, unsigned a, uint8_t v) { eng_wr(b, (uint16_t)a, v); }

bool eng_walls_parse(const char *text, EngLines *f)
{
    unsigned keep, near_in = 0, far_in = 0;
    char more;
    int n = sscanf(text, "%u %u %u %c", &keep, &near_in, &far_in, &more);
    if ((n != 1 && n != 3) || keep < 10 || keep > 200 || near_in > ENG_WALL_IN_MAX || far_in > ENG_WALL_IN_MAX) return false;
    *f = (EngLines){ (uint8_t)(ENG_LINES.near_line + near_in), (uint8_t)(ENG_LINES.far_line - far_in), (uint8_t)keep };
    return true;
}

static void out(const EngBus *b, EngRegs *r, uint8_t flag)
{
    eng_set(r, ENG_C, r->x >= BALL);                            /* CPX */
    r->a = (uint8_t)(rd(b, OUT) | flag);
    eng_nz(r, r->a);
    wr(b, OUT, r->a);
}

bool eng_field_test(const EngLines *f, const EngBus *b, EngRegs *r)
{
    uint8_t x = r->x;
    if (x > BALL) return false;
    wr(b, OUT, 0);
    uint8_t y = rd(b, Y_LO + x);
    if (!rd(b, Y_HI + x)) {
        if (y < f->near_line) { if (x != BALL) wr(b, Y_LO + x, f->near_line); out(b, r, 1); }
    } else if (y >= f->far_line) { if (x != BALL) wr(b, Y_LO + x, (uint8_t)(f->far_line - 1)); out(b, r, 2); }
    uint8_t side = r->a = rd(b, X_HI + x);
    eng_nz(r, side);
    if (side) { eng_cmp(r, side, 3); if (side != 3) return true; }

    unsigned up = (unsigned)((rd(b, Y_LO + x) | rd(b, Y_HI + x) << 8) - 0x48) & 0xFFFF;
    unsigned line = (up >> 3) + (x == BALL ? 0x76 : 0x78);
    eng_set(r, ENG_V, false);
    if (side) {
        unsigned from = 0x0200 - line;                          /* subtracted from 2, then 2 added: the last ADC's flags count */
        eng_set(r, ENG_C, true);
        eng_sbc(r, 0, (uint8_t)line);
        eng_sbc(r, 2, (uint8_t)(line >> 8));
        eng_set(r, ENG_C, false);
        eng_adc(r, (uint8_t)from, 0);
        eng_adc(r, (uint8_t)(from >> 8), 2);
        line = (from + 0x0200) & 0xFFFF;
    }
    wr(b, 0x29, (uint8_t)line); wr(b, 0x2A, (uint8_t)(line >> 8));
    r->a = rd(b, X_LO + x);
    eng_cmp(r, r->a, (uint8_t)line);
    if (side ? r->a < (uint8_t)line : r->a >= (uint8_t)line) return true;
    if (x != BALL) wr(b, X_LO + x, (uint8_t)(line - (side ? 1 : 0)));
    out(b, r, side ? 8 : 4);
    return true;
}

void eng_walls_hold(const EngLines *f, const EngBus *b)
{
    if ((rd(b, 0x0329) & 0x7F) != 5) return;                    /* only while the ball is in play */
    uint8_t kept[3] = { rd(b, OUT), rd(b, 0x29), rd(b, 0x2A) };
    for (uint8_t x = 0; x < BALL; x++) { EngRegs r = { 0, x, 0, 0, 0 }; eng_field_test(f, b, &r); }
    wr(b, OUT, kept[0]); wr(b, 0x29, kept[1]); wr(b, 0x2A, kept[2]);
}

static int  word(const EngBus *b, unsigned lo, unsigned hi) { return (int16_t)(rd(b, lo) | rd(b, hi) << 8); }
static void put(const EngBus *b, unsigned lo, unsigned hi, int v) { wr(b, lo, (uint8_t)v); wr(b, hi, (uint8_t)(v >> 8)); }

bool eng_wall_bounce(const EngLines *f, const EngBus *b, uint8_t flags)
{
    uint8_t state = rd(b, 0x0408) & 0x7F;
    if (state == 0 || state == 2 || state == 3) return false;   /* placed, or in somebody's hands or at his feet */
    int y = word(b, Y_LO + BALL, Y_HI + BALL), line = ((y - 0x48) >> 3) + 0x76;
    if (flags & 1) put(b, Y_LO + BALL, Y_HI + BALL, f->near_line);
    if (flags & 2) put(b, Y_LO + BALL, Y_HI + BALL, 0x0100 + f->far_line - 1);
    if (flags & 4) put(b, X_LO + BALL, X_HI + BALL, line);
    if (flags & 8) put(b, X_LO + BALL, X_HI + BALL, 0x03FF - line);
    if (state == 1) return false;

    static const struct { uint16_t lo, hi; uint8_t in, turn; } AXIS[2] = {
        { 0x03A0, 0x03AD, 4, 0x00 }, { 0x03BA, 0x03C7, 1, 0x80 } };     /* along the pitch: -direction; across: $80 - direction */
    bool hit = false;
    for (int i = 0; i < 2; i++) {
        int v = word(b, AXIS[i].lo, AXIS[i].hi);
        if (!(flags & AXIS[i].in && v < 0) && !(flags & AXIS[i].in << 1 && v > 0)) continue;
        put(b, AXIS[i].lo, AXIS[i].hi, -v);
        wr(b, 0x0361, (uint8_t)(AXIS[i].turn - rd(b, 0x0361)));
        hit = true;
    }
    if (!hit) return false;
    for (int i = 0; i < 2; i++) put(b, AXIS[i].lo, AXIS[i].hi, word(b, AXIS[i].lo, AXIS[i].hi) * f->keep / 100);
    int speed = rd(b, 0x036E) * f->keep / 100;
    wr(b, 0x036E, (uint8_t)(speed > 0xFF ? 0xFF : speed));
    if (state == 8 || state == 9) {                             /* a shot is over, as off a post */
        put(b, 0x03EE, 0x03FB, 0x0060);
        put(b, 0x03D4, 0x03E1, 0x0200);
        wr(b, 0x0408, 5);
    }
    return true;
}
